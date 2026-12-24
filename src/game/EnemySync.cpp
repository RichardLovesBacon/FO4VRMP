#include "EnemySync.h"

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
        using forms::describe;
    }

    void EnemySync::update(net::Session& session, const std::uint64_t nowMs)
    {
        const auto health = actors::healthAV();
        if (!health) {
            return;
        }
        const auto& spawned = SpawnedActors::get();
        int unshared = 0;
        actors::forEachNearby([&](RE::Actor* actor) {
            const auto ref = spawned.refOf(actor);
            const bool dead = actor->IsDead(false);
            if (!ref) {
                if (!dead) {
                    ++unshared;
                }
                return;
            }
            const float now = actor->GetActorValue(*health);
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
        });

        if (nowMs >= _nextPruneMs) {
            _nextPruneMs = nowMs + 5000;
            _health.prune(nowMs);
        }
        if (nowMs >= _nextSummaryMs) {
            _nextSummaryMs = nowMs + 30000;
            if (_sent || _applied || unshared) {
                logger::info("EnemySync: {} reports sent and {} applied in the last 30 s; {} actors tracked; {} living actors near you aren't shared",
                    _sent,
                    _applied,
                    _health.size(),
                    unshared);
            }
            _sent = 0;
            _applied = 0;
            _unappliedLogged.clear();
        }
    }

    /**
     * Takes the damage off the actor with the console's DamageActorValue, which skips armor and resistances: the
     * other game already applied those. The console runs it a little later, which SharedHealth allows for.
     */
    void EnemySync::applyRemote(const net::ActorDamage& damage, const std::uint64_t nowMs)
    {
        const auto actor = findForReport(damage.actor, "hurt");
        if (!actor) {
            return;
        }
        logger::debug("EnemySync: {} hurt by {:.1f} by the other player", describe(damage.actor), damage.amount);
        _health.applyingRemoteDamage(actor->GetFormID(), damage.amount, nowMs);
        game::console::executeCommand(std::format("{:08X}.DamageActorValue Health {:.2f}", actor->GetFormID(), damage.amount));
        ++_applied;
    }

    void EnemySync::applyRemote(const net::ActorKilled& killed)
    {
        const auto actor = findForReport(killed.actor, "killed");
        if (!actor) {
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
        _turnOnTried.clear();
    }

    /**
     * An actor the other player's game reports on that isn't here to take it: not in this game at all (another save,
     * other plugins, or a spawned actor not copied yet), not loaded (far away, or in another place), or already dead.
     * Each is logged once a summary, as a sign the two games aren't in step.
     */
    RE::Actor* EnemySync::findForReport(const net::FormRef& ref, const std::string_view what)
    {
        const auto actor = SpawnedActors::get().lookup(ref);
        // off here but on in their game, such as an ambush only they set off: turned on so both see it. A kill is
        // applied as well (the console runs the two in turn); damage waits for its body to load.
        const char* why = nullptr;
        if (actor && actor->IsDisabled() && !actor->IsDead(false) && (actor->GetFormID() >> 24) != 0xFF) {
            if (_turnOnTried.insert(actor->GetFormID()).second) {
                logger::info("EnemySync: {} {} by the other player was off here: turned on", describe(ref), what);
                actors::show(actor);
                return what == std::string_view{ "killed" } ? actor : nullptr;
            }
            why = "stays off here (kept off by what turns it on: its enable parent, or a quest running only in their game)";
        } else if (!actor) {
            why = "isn't in this game (another save, or other plugins?)";
        } else if (!actor->Get3D()) {
            why = "isn't loaded here";
        } else if (actor->IsDead(false)) {
            why = "is already dead here";
        }
        if (why) {
            if (_unappliedLogged.insert(describe(ref)).second) {
                logger::info("EnemySync: {} {} by the other player, but it {}", describe(ref), what, why);
            }
            return nullptr;
        }
        return actor;
    }
}
