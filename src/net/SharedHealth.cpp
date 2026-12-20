#include "net/SharedHealth.h"

#include <algorithm>

namespace fo4vrmp::net
{
    auto SharedHealth::observe(const std::uint32_t id, const float health, const bool dead, const std::uint64_t nowMs) -> std::vector<Report>
    {
        std::vector<Report> reports;
        Actor& actor = _actors[id];
        actor.lastSeenMs = nowMs;

        if (!actor.seen) {
            actor.seen = true;
            actor.lastHealth = health;
            actor.dead = dead;
            return reports;
        }

        if (actor.pending > 0.0f && nowMs - actor.pendingSinceMs > _settings.pendingMs) {
            actor.pending = 0.0f;
        }

        const float drop = actor.lastHealth - health;
        actor.lastHealth = health;
        // the health a kill from the other player takes is theirs too
        const bool remoteDeath = dead && !actor.dead && actor.remoteKill;
        if (drop > 0.0f && !actor.dead && !remoteDeath) {
            const float absorbed = std::min(drop, actor.pending);
            actor.pending -= absorbed;
            actor.unsent += drop - absorbed;
            if (actor.unsent >= _settings.minDamage) {
                reports.emplace_back(Damage{ id, actor.unsent });
                actor.unsent = 0.0f;
            }
        }

        if (dead && !actor.dead) {
            if (!actor.remoteKill) {
                reports.emplace_back(Killed{ id });
            }
            actor.unsent = 0.0f;
            actor.pending = 0.0f;
        }
        if (!dead && actor.dead) {
            // alive again, as after a resurrect: a later death is its own. (Alive and not yet dead, a kill the other
            // player reported is still on its way: the console runs it a frame or so later.)
            actor.remoteKill = false;
        }
        actor.dead = dead;
        return reports;
    }

    void SharedHealth::applyingRemoteDamage(const std::uint32_t id, const float amount, const std::uint64_t nowMs)
    {
        if (amount <= 0.0f) {
            return;
        }
        Actor& actor = _actors[id];
        actor.pending += amount;
        actor.pendingSinceMs = nowMs;
        actor.lastSeenMs = std::max(actor.lastSeenMs, nowMs);
    }

    void SharedHealth::applyingRemoteKill(const std::uint32_t id)
    {
        _actors[id].remoteKill = true;
    }

    void SharedHealth::prune(const std::uint64_t nowMs)
    {
        std::erase_if(_actors, [&](const auto& entry) {
            return nowMs - entry.second.lastSeenMs > _settings.forgetMs;
        });
    }

    void SharedHealth::clear()
    {
        _actors.clear();
    }

    std::size_t SharedHealth::size() const
    {
        return _actors.size();
    }
}
