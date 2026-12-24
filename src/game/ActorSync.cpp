#include "ActorSync.h"

#include <cmath>
#include <cstring>
#include <format>

#include "core/game/Console.h"
#include "core/game/GameUtils.h"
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
        constexpr std::uint64_t SHOT_SOUND_MS = 300;
        // the player's base NPC (Fallout4.esm), which the players' characters are copies of
        constexpr RE::TESFormID PLAYER_BASE_FORM_ID = 0x7;
        // an actor on here but not loaded is moved to the host's place for it when that is this near the player (about 115 m),
        // tried again this often while it still isn't loaded
        constexpr float BRING_RANGE = 8192.0f;
        constexpr std::uint64_t BRING_RETRY_MS = 3000;
        constexpr int LOG_FIRST_BROUGHT = 10;

        // Whether the actor is firing its gun: its gun state, which CommonLibF4's ActorState lays out for flat only
        // in a build for both, read as Fallout4VR.exe has it (bits 15-18 of the word at 0x0C, by its setter's mask
        // 0x78000), or bits 14-17 on flat
        bool isFiring(const RE::Actor* actor)
        {
            std::uint32_t flags = 0;
            std::memcpy(&flags, reinterpret_cast<const std::byte*>(static_cast<const RE::ActorState*>(actor)) + 0x0C, sizeof(flags));
            const auto gunState = static_cast<RE::GUN_STATE>((flags >> (REL::Module::IsVR() ? 15 : 14)) & 0xF);
            return gunState == RE::GUN_STATE::kFire || gunState == RE::GUN_STATE::kFireSighted;
        }

        const RE::BSFixedString& speedVariable()
        {
            static const RE::BSFixedString name{ "Speed" };
            return name;
        }

        const RE::BSFixedString& directionVariable()
        {
            static const RE::BSFixedString name{ "Direction" };
            return name;
        }

        using forms::describe;

        bool isSpawned(const RE::TESFormID formId)
        {
            return (formId >> 24) == 0xFF;
        }
    }

    // ---- host

    void ActorSync::updateHost(net::Session& session, const std::uint64_t nowMs, const std::uint32_t spaceId, const actors::StandIns& standIns)
    {
        // each joined player's character: what it loses is theirs, and it is healed so it never dies
        const auto health = actors::healthAV();
        for (const auto& [player, standIn] : standIns) {
            if (!health || !standIn) {
                continue;
            }
            auto& seen = _standInHealth[player];
            if (standIn->GetFormID() != seen.actor) {
                seen = { standIn->GetFormID(), std::nullopt };
            }
            const float now = standIn->GetActorValue(*health);
            if (seen.health && *seen.health - now >= 0.5f) {
                const float lost = *seen.health - now;
                logger::debug("ActorSync: player {}'s character was hurt by {:.1f}", player, lost);
                session.sendPlayerDamage(player, { lost });
                game::console::executeCommand(std::format("{:08X}.RestoreActorValue Health {:.2f}", standIn->GetFormID(), lost));
            } else {
                seen.health = now;
            }
        }

        if (nowMs < _nextStatesMs) {
            return;
        }
        _nextStatesMs = nowMs + STATES_INTERVAL_MS;

        const auto& spawned = SpawnedActors::get();
        std::vector<net::ActorState> states;
        actors::forEachNearby([&](RE::Actor* actor) {
            // nor a character of a player: one just taken out (for a save) isn't a stand-in any more, but was still
            // sent as a spawned actor, and the joining game copied its own player's character
            const auto npcBase = actor->GetObjectReference();
            if (actor->IsDead(false) || actor->IsDisabled() || (npcBase && npcBase->GetFormID() == PLAYER_BASE_FORM_ID)) {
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

            std::uint8_t flags = actor->GetWeaponMagicDrawn() ? net::ActorState::WEAPON_DRAWN : 0;
            if (isFiring(actor)) {
                flags |= net::ActorState::FIRING;
                ++_firingSent;
            }
            // the motion its animation runs on, as the game set it; else the one worked out from its moves
            float speed = seen.speed;
            float direction = 0.0f;
            float graphSpeed = 0.0f;
            float graphDirection = 0.0f;
            if (actor->GetGraphVariableImplFloat(speedVariable(), graphSpeed) && std::isfinite(graphSpeed)) {
                speed = graphSpeed;
                flags |= net::ActorState::GRAPH_MOTION;
                if (actor->GetGraphVariableImplFloat(directionVariable(), graphDirection) && std::isfinite(graphDirection)) {
                    direction = graphDirection;
                }
                ++_graphMotionSent;
            } else {
                ++_computedMotionSent;
            }
            net::ActorState state{ *ref, { location.x, location.y, location.z }, actor->data.angle.z, speed, flags };
            state.direction = direction;
            states.push_back(state);
        });

        for (std::size_t first = 0; first < states.size(); first += net::MAX_ACTOR_STATES) {
            net::ActorStates packet{ static_cast<std::uint32_t>(nowMs), spaceId, {} };
            const auto last = std::min(states.size(), first + net::MAX_ACTOR_STATES);
            packet.actors.assign(states.begin() + static_cast<std::ptrdiff_t>(first), states.begin() + static_cast<std::ptrdiff_t>(last));
            session.sendActorStates(packet);
        }

        if (nowMs >= _nextHostSummaryMs) {
            _nextHostSummaryMs = nowMs + 30000;
            if (_graphMotionSent || _computedMotionSent) {
                logger::info("ActorSync: sent actor motion {} times from their animation's Speed, {} times worked out from their moves; {} of them firing",
                    _graphMotionSent,
                    _computedMotionSent,
                    _firingSent);
            }
            _firingSent = 0;
            _graphMotionSent = 0;
            _computedMotionSent = 0;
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
            puppet.direction = state.direction;
            puppet.flags = state.flags;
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
        const auto handle = RE::ScriptUtil::PlaceAtMeFunctionBase(player, static_cast<RE::TESObject*>(form), 1, position, angle, 1.0f, false, false);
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

    void ActorSync::updateJoin(const std::uint64_t nowMs, const std::optional<std::uint32_t> spaceId)
    {
        auto& map = SpawnedActors::get();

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
            // one the game has off here but the host's has on, such as an ambush the host set off: turned on, once,
            // so both see it. Spawned actors are left to the copies.
            if (actor && actor->IsDisabled() && !actor->IsDead(false) && (actor->GetFormID() >> 24) != 0xFF && !puppet.turnedOn) {
                puppet.turnedOn = true;
                actors::show(actor);
                ++_turnedOn;
                continue;
            }
            // on and alive here, but not loaded: in this game it is somewhere else (its own AI took it, or the save had
            // it elsewhere), so the host's fight with it isn't seen here. Moved to where the host's game has it, when
            // that is near this player: its body then loads with the place around it.
            if (actor && !actor->Get3D() && !actor->IsDisabled() && !actor->IsDead(false) && nowMs >= puppet.nextBringMs) {
                puppet.nextBringMs = nowMs + BRING_RETRY_MS;
                const auto player = game::getPlayer();
                const auto& to = pose->body.pos;
                const auto from = player ? player->data.location : RE::NiPoint3{};
                const float dx = to.x - from.x;
                const float dy = to.y - from.y;
                const float dz = to.z - from.z;
                if (player && dx * dx + dy * dy + dz * dz < BRING_RANGE * BRING_RANGE) {
                    game::callPapyrusMethod(actor, "MoveTo", static_cast<RE::TESObjectREFR*>(player), dx, dy, dz, false);
                    ++_broughtHere;
                    if (_broughtLogged < LOG_FIRST_BROUGHT) {
                        ++_broughtLogged;
                        logger::info("ActorSync: {} is on here but wasn't loaded where the host's game has it: moved there, {:.0f} from you",
                            describe(puppet.ref),
                            std::sqrt(dx * dx + dy * dy + dz * dz));
                    }
                }
                continue;
            }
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

            // walking, not sliding: its animation is given the host's motion, and told when it starts and stops
            const bool wasMoving = puppet.walk.moving();
            const bool taken = actors::driveWalk(actor, puppet.speed, puppet.direction, puppet.walk, nowMs);
            if (puppet.walk.moving() != wasMoving) {
                ++(taken ? _moveEventsTaken : _moveEventsRefused);
            }

            const bool weaponOut = (puppet.flags & net::ActorState::WEAPON_DRAWN) != 0;
            if (puppet.weaponOut != weaponOut && actor->GetWeaponMagicDrawn() != weaponOut) {
                actor->DrawWeaponMagicHands(weaponOut);
            }
            puppet.weaponOut = weaponOut;

            // its gunfire heard, at most every SHOT_SOUND_MS while the host's has it firing
            if ((puppet.flags & net::ActorState::FIRING) != 0 && nowMs >= puppet.nextShotSoundMs) {
                puppet.nextShotSoundMs = nowMs + SHOT_SOUND_MS;
                if (const auto sound = actors::attackSoundOf(actor)) {
                    game::callPapyrusMethod(sound, "Play", static_cast<RE::TESObjectREFR*>(actor));
                    ++_shotSounds;
                } else if (!_noShotSoundLogged) {
                    _noShotSoundLogged = true;
                    logger::info("ActorSync: {:08X} fires in the host's game, but its weapon here has no attack sound", actor->GetFormID());
                }
            }
        }

        // the joining game's own spawned actors aren't in the host's game: hidden, as the host's are copied
        if (nowMs >= _nextHideMs && spaceId) {
            _nextHideMs = nowMs + 1000;
            int hiddenNow = 0;
            actors::forEachNearby([&](RE::Actor* actor) {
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
                logger::info(
                    "ActorSync: walk animations: {} start/stop events taken, {} refused; after the animation update their Speed was kept {} "
                    "times, overwritten by the game {} times",
                    _moveEventsTaken,
                    _moveEventsRefused,
                    _speedKept,
                    _speedOverwritten);
                logger::info("ActorSync: {} gunshots of the host's actors sounded", _shotSounds);
            }
            if (_turnedOn) {
                logger::info("ActorSync: turned on {} actors that were off here but on in the host's game", _turnedOn);
            }
            if (_broughtHere) {
                logger::info("ActorSync: moved {} actors that weren't loaded here to where the host's game has them", _broughtHere);
            }
            _turnedOn = 0;
            _broughtHere = 0;
            _shotSounds = 0;
            _copiesMade = 0;
            _moveEventsTaken = 0;
            _moveEventsRefused = 0;
            _speedKept = 0;
            _speedOverwritten = 0;
        }
    }

    void ActorSync::afterAnimation()
    {
        const auto& map = SpawnedActors::get();
        for (const auto& [key, puppet] : _puppets) {
            if (!puppet.restrained || !puppet.actor) {
                continue;
            }
            const auto actor = map.lookup(puppet.ref);
            if (!actor || actor->GetFormID() != puppet.actor || !actor->Get3D()) {
                continue;
            }
            float speed = 0.0f;
            if (actor->GetGraphVariableImplFloat(speedVariable(), speed)) {
                if (std::abs(speed - puppet.speed) < 1.0f) {
                    ++_speedKept;
                } else {
                    ++_speedOverwritten;
                }
            }
            actor->SetGraphVariableFloat(speedVariable(), puppet.speed);
            actor->SetGraphVariableFloat(directionVariable(), puppet.direction);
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
        _standInHealth.clear();
    }

    void ActorSync::forget()
    {
        _puppets.clear();
        SpawnedActors::get().clear();
        _hidden.clear();
        _seen.clear();
        _spawnSentMs.clear();
        _standInHealth.clear();
    }
}
