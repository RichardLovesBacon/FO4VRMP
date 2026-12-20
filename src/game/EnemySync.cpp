#include "EnemySync.h"

#include <format>

#include "core/game/Console.h"
#include "core/game/PlayerNodes.h"
#include "game/FormRefs.h"

namespace fo4vrmp
{
    namespace
    {
        // Fallout4.esm's Health actor value
        constexpr RE::TESFormID HEALTH_AV_FORM_ID = 0x000002D4;
        // more actors than this in the high process list means it isn't read right: don't trust it
        constexpr std::uint32_t MAX_HIGH_ACTORS = 1000;
        // how often the host sends where its actors are
        constexpr std::uint64_t POSITIONS_INTERVAL_MS = 200;
        constexpr float RADIANS_TO_DEGREES = 57.2957795f;

        const RE::ActorValueInfo* healthAV()
        {
            static const RE::ActorValueInfo* health = [] {
                const auto form = RE::TESForm::GetFormByID(HEALTH_AV_FORM_ID);
                const auto av = form ? form->As<RE::ActorValueInfo>() : nullptr;
                if (!av) {
                    logger::error("EnemySync: no Health actor value ({:08X}), so no health is shared", HEALTH_AV_FORM_ID);
                }
                return av;
            }();
            return health;
        }

        using forms::describe;
    }

    void EnemySync::update(net::Session& session, const std::uint64_t nowMs, const std::optional<std::uint32_t> hostSpaceId)
    {
        const auto health = healthAV();
        const auto processLists = RE::ProcessLists::GetSingleton();
        const auto player = game::getPlayer();
        if (!health || !processLists || !player) {
            return;
        }

        const auto& handles = processLists->highActorHandles;
        if (handles.size() > MAX_HIGH_ACTORS) {
            return;
        }
        int unshared = 0;
        const bool sendPositions = hostSpaceId && nowMs >= _nextPositionsMs;
        std::vector<net::ActorPosition> positions;
        for (const auto& handle : handles) {
            const auto actorPtr = handle.get();
            const auto actor = actorPtr.get();
            if (!actor || actor == player || !actor->Get3D()) {
                continue;
            }
            const auto ref = refOf(actor);
            if (!ref) {
                // spawned by this game as it ran: the other game has its own, or none
                if (!actor->IsDead(false)) {
                    ++unshared;
                }
                continue;
            }

            const float now = actor->GetActorValue(*health);
            const bool dead = actor->IsDead(false);
            if (sendPositions && !dead) {
                const auto& location = actor->data.location;
                positions.push_back({ *ref, { location.x, location.y, location.z }, actor->data.angle.z });
            }
            for (const auto& report : _health.observe(actor->GetFormID(), now, dead, nowMs)) {
                if (const auto* damage = std::get_if<net::SharedHealth::Damage>(&report)) {
                    logger::debug("EnemySync: {} lost {:.1f} health here", describe(*ref), damage->amount);
                    session.sendActorDamage({ *ref, damage->amount });
                } else {
                    logger::info("EnemySync: {} died here", describe(*ref));
                    session.sendActorKilled({ *ref });
                }
                ++_sent;
            }
        }

        if (sendPositions) {
            _nextPositionsMs = nowMs + POSITIONS_INTERVAL_MS;
            for (std::size_t first = 0; first < positions.size(); first += net::MAX_ACTOR_POSITIONS) {
                net::ActorPositions packet{ *hostSpaceId, {} };
                const auto last = std::min(positions.size(), first + net::MAX_ACTOR_POSITIONS);
                packet.actors.assign(positions.begin() + static_cast<std::ptrdiff_t>(first), positions.begin() + static_cast<std::ptrdiff_t>(last));
                session.sendActorPositions(packet);
            }
        }

        if (nowMs >= _nextPruneMs) {
            _nextPruneMs = nowMs + 5000;
            _health.prune(nowMs);
            _drift.prune(nowMs);
        }
        if (nowMs >= _nextSummaryMs) {
            _nextSummaryMs = nowMs + 30000;
            if (_sent || _applied || _moved || unshared) {
                logger::info(
                    "EnemySync: {} reports sent and {} applied, {} actors moved to the host's place in the last 30 s; {} actors tracked; {} living "
                    "actors near you were spawned by this game and aren't shared",
                    _sent,
                    _applied,
                    _moved,
                    _health.size(),
                    unshared);
            }
            _sent = 0;
            _applied = 0;
            _moved = 0;
        }
    }

    /**
     * Takes the damage off the actor with the console's DamageActorValue, which skips armor and resistances: the
     * other game already applied those. The console runs it a little later, which SharedHealth allows for.
     */
    void EnemySync::applyRemote(const net::ActorDamage& damage, const std::uint64_t nowMs)
    {
        const auto actor = findLoaded(damage.actor);
        if (!actor || actor->IsDead(false)) {
            return;
        }
        logger::debug("EnemySync: {} hurt by {:.1f} by the other player", describe(damage.actor), damage.amount);
        _health.applyingRemoteDamage(actor->GetFormID(), damage.amount, nowMs);
        game::console::executeCommand(std::format("{:08X}.DamageActorValue Health {:.2f}", actor->GetFormID(), damage.amount));
        ++_applied;
    }

    void EnemySync::applyRemote(const net::ActorKilled& killed)
    {
        const auto actor = findLoaded(killed.actor);
        if (!actor || actor->IsDead(false)) {
            return;
        }
        logger::info("EnemySync: {} killed by the other player", describe(killed.actor));
        _health.applyingRemoteKill(actor->GetFormID());
        game::console::executeCommand(std::format("{:08X}.Kill", actor->GetFormID()));
        ++_applied;
    }

    /**
     * Moves an actor with the console's SetPosition and SetAngle, which also move its character controller, so its
     * own movement goes on from the new place. Dead actors are left where they fell.
     */
    void EnemySync::applyRemote(const net::ActorPositions& positions, const std::optional<std::uint32_t> localSpaceId, const std::uint64_t nowMs)
    {
        if (!localSpaceId || *localSpaceId != positions.spaceId) {
            return;
        }
        for (const auto& remote : positions.actors) {
            const auto actor = findLoaded(remote.ref);
            if (!actor || actor->IsDead(false)) {
                continue;
            }
            const auto& location = actor->data.location;
            if (!_drift.shouldMove(actor->GetFormID(), { location.x, location.y, location.z }, remote.pos, nowMs)) {
                continue;
            }
            logger::debug("EnemySync: moving {} to the host's place ({:.0f}, {:.0f}, {:.0f})", describe(remote.ref), remote.pos.x, remote.pos.y, remote.pos.z);
            const auto id = actor->GetFormID();
            game::console::executeCommand(std::format("{:08X}.SetPosition X {:.1f}", id, remote.pos.x));
            game::console::executeCommand(std::format("{:08X}.SetPosition Y {:.1f}", id, remote.pos.y));
            game::console::executeCommand(std::format("{:08X}.SetPosition Z {:.1f}", id, remote.pos.z));
            game::console::executeCommand(std::format("{:08X}.SetAngle Z {:.1f}", id, remote.heading * RADIANS_TO_DEGREES));
            ++_moved;
        }
    }

    void EnemySync::clear()
    {
        _health.clear();
        _drift.clear();
    }

    std::optional<net::FormRef> EnemySync::refOf(const RE::Actor* actor)
    {
        return forms::refOf(actor->GetFormID());
    }

    RE::Actor* EnemySync::findLoaded(const net::FormRef& ref)
    {
        const auto object = forms::lookupLoadedRef(ref);
        return object ? object->As<RE::Actor>() : nullptr;
    }
}
