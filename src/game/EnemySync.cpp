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

    void EnemySync::update(net::Session& session, const std::uint64_t nowMs)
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

        if (nowMs >= _nextPruneMs) {
            _nextPruneMs = nowMs + 5000;
            _health.prune(nowMs);
        }
        if (nowMs >= _nextSummaryMs) {
            _nextSummaryMs = nowMs + 30000;
            if (_sent || _applied || unshared) {
                logger::info(
                    "EnemySync: {} reports sent and {} applied in the last 30 s; {} actors tracked; {} living actors near you were spawned by "
                    "this game and aren't shared",
                    _sent,
                    _applied,
                    _health.size(),
                    unshared);
            }
            _sent = 0;
            _applied = 0;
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

    void EnemySync::clear()
    {
        _health.clear();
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
