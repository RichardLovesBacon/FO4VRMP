#include "ActorSync.h"

#include <cmath>
#include <format>

#include "core/game/Console.h"
#include "core/game/PlayerNodes.h"
#include "game/FormRefs.h"
#include "game/GameActors.h"
#include "game/SpawnedActors.h"

namespace fo4vrmp
{
    namespace
    {
        constexpr std::uint64_t STATES_INTERVAL_MS = 100;
        constexpr std::uint64_t SPAWN_RESEND_MS = 5000;

        using forms::describe;

        bool isSpawned(const RE::TESFormID formId)
        {
            return (formId >> 24) == 0xFF;
        }
    }

    // ---- host

    void ActorSync::updateHost(net::Session& session, const std::uint64_t nowMs, const std::uint32_t spaceId, RE::Actor* avatar)
    {
        // the joining player's character: what it loses is theirs, and it is healed so it never dies
        if (const auto health = actors::healthAV(); health && avatar) {
            if (avatar->GetFormID() != _avatarId) {
                _avatarId = avatar->GetFormID();
                _avatarHealth.reset();
            }
            const float now = avatar->GetActorValue(*health);
            if (_avatarHealth && *_avatarHealth - now >= 0.5f) {
                const float lost = *_avatarHealth - now;
                logger::debug("ActorSync: the other player's character was hurt by {:.1f}", lost);
                session.sendPlayerDamage({ lost });
                game::console::executeCommand(std::format("{:08X}.RestoreActorValue Health {:.2f}", avatar->GetFormID(), lost));
            } else {
                _avatarHealth = now;
            }
        }

        if (nowMs < _nextStatesMs) {
            return;
        }
        _nextStatesMs = nowMs + STATES_INTERVAL_MS;

        const auto& spawned = SpawnedActors::get();
        std::vector<net::ActorState> states;
        actors::forEachNearby(avatar, [&](RE::Actor* actor) {
            if (actor->IsDead(false)) {
                return;
            }
            const auto ref = spawned.refOf(actor);
            if (!ref) {
                return;
            }
            const auto formId = actor->GetFormID();
            const auto& location = actor->data.location;

            // a spawned actor is sent first as a spawn, and again now and then in case the other game missed it
            if (isSpawned(formId)) {
                auto& sentMs = _spawnSentMs[formId];
                if (sentMs == 0 || nowMs - sentMs >= SPAWN_RESEND_MS) {
                    const auto base = spawnBaseOf(actor);
                    if (!base) {
                        return;
                    }
                    sentMs = nowMs;
                    session.sendActorSpawned({ formId, *base, { location.x, location.y, location.z }, actor->data.angle.z });
                }
            }

            // speed over the ground, from where it was at the last send
            auto& seen = _seen[formId];
            if (seen.timeMs != 0 && nowMs > seen.timeMs) {
                const float dx = location.x - seen.x;
                const float dy = location.y - seen.y;
                seen.speed = std::sqrt(dx * dx + dy * dy) * 1000.0f / static_cast<float>(nowMs - seen.timeMs);
            }
            seen.x = location.x;
            seen.y = location.y;
            seen.timeMs = nowMs;

            const std::uint8_t flags = actor->GetWeaponMagicDrawn() ? net::ActorState::WEAPON_DRAWN : 0;
            states.push_back({ *ref, { location.x, location.y, location.z }, actor->data.angle.z, seen.speed, flags });
        });

        for (std::size_t first = 0; first < states.size(); first += net::MAX_ACTOR_STATES) {
            net::ActorStates packet{ static_cast<std::uint32_t>(nowMs), spaceId, {} };
            const auto last = std::min(states.size(), first + net::MAX_ACTOR_STATES);
            packet.actors.assign(states.begin() + static_cast<std::ptrdiff_t>(first), states.begin() + static_cast<std::ptrdiff_t>(last));
            session.sendActorStates(packet);
        }

        std::erase_if(_seen, [&](const auto& entry) {
            return nowMs - entry.second.timeMs > 30000;
        });
        std::erase_if(_spawnSentMs, [&](const auto& entry) {
            return nowMs - entry.second > 60000;
        });
    }

    /**
     * What a spawned actor was made from: its NPC when that came from a plugin, else the leveled list it was rolled
     * from (the joining game rolls its own, so the copy may differ in looks and gear), else the first template.
     */
    std::optional<net::FormRef> ActorSync::spawnBaseOf(RE::Actor* actor)
    {
        const auto base = actor->GetObjectReference();
        if (base && !isSpawned(base->GetFormID())) {
            return forms::refOf(base->GetFormID());
        }
        if (!actor->extraList) {
            return std::nullopt;
        }
        const auto leveled = actor->extraList->GetByType<RE::ExtraLeveledCreature>();
        if (!leveled) {
            return std::nullopt;
        }
        if (leveled->originalBase && !isSpawned(leveled->originalBase->GetFormID())) {
            return forms::refOf(leveled->originalBase->GetFormID());
        }
        if (leveled->templates[0] && !isSpawned(leveled->templates[0]->GetFormID())) {
            return forms::refOf(leveled->templates[0]->GetFormID());
        }
        return std::nullopt;
    }

    // ---- joining game

    void ActorSync::applyRemote(const net::ActorStates& states, const std::uint64_t nowMs)
    {
        for (const auto& state : states.actors) {
            auto& puppet = _puppets[describe(state.ref)];
            net::PoseFrame frame;
            frame.seq = states.senderTimeMs;
            frame.senderTimeMs = states.senderTimeMs;
            frame.spaceId = states.spaceId;
            frame.body = { state.pos, net::quatFromHeading(state.heading) };
            puppet.poses.push(frame, nowMs);
            puppet.speed = state.speed;
            puppet.ref = state.ref;
        }
    }

    void ActorSync::applyRemote(const net::ActorSpawned& spawned, const std::optional<std::uint32_t> spaceId)
    {
        auto& map = SpawnedActors::get();
        if (const auto local = map.copyOf(spawned.hostFormId)) {
            const auto form = RE::TESForm::GetFormByID(local);
            const auto actor = form ? form->As<RE::Actor>() : nullptr;
            if (actor && !actor->IsDisabled() && !actor->IsDeleted()) {
                return;
            }
            map.removeCopy(spawned.hostFormId);
        }
        if (!spaceId) {
            return;
        }
        spawnCopy(spawned);
    }

    RE::Actor* ActorSync::spawnCopy(const net::ActorSpawned& spawned)
    {
        const auto player = game::getPlayer();
        const auto form = forms::lookup(spawned.base);
        const bool placeable = form && (form->GetFormType() == RE::ENUM_FORM_ID::kNPC_ || form->GetFormType() == RE::ENUM_FORM_ID::kLVLN);
        if (!player || !placeable) {
            logger::info("ActorSync: can't copy the host's {:08X}: no NPC or leveled list {} here", spawned.hostFormId, describe(spawned.base));
            return nullptr;
        }
        auto position = RE::NiPoint3{ spawned.pos.x, spawned.pos.y, spawned.pos.z };
        auto angle = RE::NiPoint3{ 0.0f, 0.0f, spawned.heading };
        const auto handle = RE::ScriptUtil::PlaceAtMeFunctionBase(player, static_cast<RE::TESObject*>(form),
            1, position, angle, 1.0f, false, false);
        const auto ref = handle.get();
        const auto actor = ref ? ref->As<RE::Actor>() : nullptr;
        if (!actor) {
            logger::info("ActorSync: placing a copy of the host's {:08X} ({}) failed", spawned.hostFormId, describe(spawned.base));
            return nullptr;
        }
        actor->SetRestrained(true);
        SpawnedActors::get().addCopy(spawned.hostFormId, actor->GetFormID());
        ++_copiesMade;
        logger::info("ActorSync: copied the host's {:08X} ({}) as {:08X}", spawned.hostFormId, describe(spawned.base), actor->GetFormID());
        return actor;
    }

    void ActorSync::updateJoin(const std::uint64_t nowMs, const std::optional<std::uint32_t> spaceId, const RE::Actor* avatar)
    {
        auto& map = SpawnedActors::get();
        static const RE::BSFixedString SPEED{ "Speed" };

        for (auto it = _puppets.begin(); it != _puppets.end();) {
            auto& puppet = it->second;
            const auto pose = puppet.poses.sample(nowMs);
            if (!pose) {
                // the host doesn't have it near any more: it goes back to its own AI, a copy goes away
                releasePuppet(puppet);
                it = _puppets.erase(it);
                continue;
            }
            ++it;
            if (!spaceId || pose->spaceId != *spaceId) {
                continue;
            }
            const auto actor = map.lookup(puppet.ref);
            if (!actor || !actor->Get3D()) {
                continue;
            }
            if (actor->IsDead(false)) {
                if (puppet.restrained) {
                    actor->SetRestrained(false);
                    puppet.restrained = false;
                }
                continue;
            }
            if (!puppet.restrained || puppet.actor != actor->GetFormID()) {
                actor->SetRestrained(true);
                puppet.restrained = true;
                puppet.actor = actor->GetFormID();
            }
            actor->data.location.x = pose->body.pos.x;
            actor->data.location.y = pose->body.pos.y;
            actor->data.location.z = pose->body.pos.z;
            actor->data.angle.z = net::headingFromQuat(pose->body.rot);
            actor->Update3DPosition(true);
            actor->SetGraphVariableFloat(SPEED, puppet.speed);
        }

        // the joining game's own spawned actors aren't in the host's game: hidden, as the host's are copied
        if (nowMs >= _nextHideMs && spaceId) {
            _nextHideMs = nowMs + 1000;
            int hiddenNow = 0;
            actors::forEachNearby(avatar, [&](RE::Actor* actor) {
                const auto formId = actor->GetFormID();
                if (!isSpawned(formId) || map.isCopy(formId) || actor->IsDead(false) || actor->IsDisabled()) {
                    return;
                }
                actors::hide(actor);
                _hidden.insert(formId);
                ++hiddenNow;
            });
            if (hiddenNow) {
                logger::info("ActorSync: hid {} actors this game spawned that the host's game doesn't have", hiddenNow);
            }
        }

        if (nowMs >= _nextSummaryMs) {
            _nextSummaryMs = nowMs + 30000;
            if (!_puppets.empty() || _copiesMade) {
                logger::info("ActorSync: {} actors follow the host's game; {} copies of its spawned actors made in the last 30 s", _puppets.size(), _copiesMade);
            }
            _copiesMade = 0;
        }
    }

    void ActorSync::applyRemote(const net::PlayerDamage& damage)
    {
        logger::debug("ActorSync: hurt by {:.1f} in the host's game", damage.amount);
        game::console::executeCommand(std::format("player.DamageActorValue Health {:.2f}", damage.amount));
    }

    void ActorSync::releasePuppet(Puppet& puppet)
    {
        auto& map = SpawnedActors::get();
        if (puppet.actor) {
            const auto form = RE::TESForm::GetFormByID(puppet.actor);
            const auto actor = form ? form->As<RE::Actor>() : nullptr;
            if (actor && map.isCopy(puppet.actor)) {
                actors::remove(actor);
            } else if (actor && puppet.restrained) {
                actor->SetRestrained(false);
            }
        }
        if (net::isSpawnedActorRef(puppet.ref)) {
            const auto hostId = puppet.ref.localId;
            if (const auto local = map.copyOf(hostId)) {
                const auto form = RE::TESForm::GetFormByID(local);
                if (const auto actor = form ? form->As<RE::Actor>() : nullptr) {
                    actors::remove(actor);
                }
                map.removeCopy(hostId);
            }
        }
        puppet.restrained = false;
    }

    void ActorSync::release()
    {
        for (auto& [key, puppet] : _puppets) {
            releasePuppet(puppet);
        }
        _puppets.clear();
        // copies that never got a state
        for (const auto& [hostId, local] : std::unordered_map(SpawnedActors::get().copies())) {
            const auto form = RE::TESForm::GetFormByID(local);
            if (const auto actor = form ? form->As<RE::Actor>() : nullptr) {
                actors::remove(actor);
            }
        }
        SpawnedActors::get().clear();
        // the joining game's own spawned actors come back
        for (const auto formId : _hidden) {
            const auto form = RE::TESForm::GetFormByID(formId);
            if (const auto actor = form ? form->As<RE::Actor>() : nullptr) {
                actors::show(actor);
            }
        }
        _hidden.clear();
        _seen.clear();
        _spawnSentMs.clear();
        _avatarHealth.reset();
    }

    void ActorSync::forget()
    {
        _puppets.clear();
        SpawnedActors::get().clear();
        _hidden.clear();
        _seen.clear();
        _spawnSentMs.clear();
        _avatarHealth.reset();
    }
}
