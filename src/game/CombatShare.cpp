#include "CombatShare.h"

#include <cmath>

#include "core/game/GameUtils.h"
#include "core/game/PlayerNodes.h"

namespace fo4vrmp
{
    namespace
    {
        constexpr std::uint64_t CHECK_MS = 1000;
        // an enemy is set on someone at most this often
        constexpr std::uint64_t RETARGET_AFTER_MS = 6000;
        // an enemy fighting this player turns on a character nearer to it than this share of the player's distance
        constexpr float NEARER_SHARE = 0.6f;
        // an enemy not fighting yet starts on a character this near (about 11 m)
        constexpr float START_DISTANCE = 800.0f;

        float distance(const RE::Actor* a, const RE::Actor* b)
        {
            const auto& p = a->data.location;
            const auto& q = b->data.location;
            return std::sqrt((p.x - q.x) * (p.x - q.x) + (p.y - q.y) * (p.y - q.y) + (p.z - q.z) * (p.z - q.z));
        }
    }

    void CombatShare::update(const std::uint64_t nowMs, const actors::StandIns& standIns)
    {
        if (nowMs < _nextCheckMs) {
            return;
        }
        _nextCheckMs = nowMs + CHECK_MS;
        const auto player = game::getPlayer();
        if (!player || standIns.empty()) {
            return;
        }

        actors::forEachNearby([&](RE::Actor* enemy) {
            if (enemy->IsDead(false) || !enemy->GetHostileToActor(player)) {
                return;
            }
            const auto id = enemy->GetFormID();
            if (const auto it = _setAtMs.find(id); it != _setAtMs.end() && nowMs - it->second < RETARGET_AFTER_MS) {
                return;
            }

            RE::Actor* nearest = nullptr;
            float nearestDistance = 0.0f;
            for (const auto& [playerId, standIn] : standIns) {
                if (!standIn || standIn->IsDead(false)) {
                    continue;
                }
                const float d = distance(enemy, standIn);
                if (!nearest || d < nearestDistance) {
                    nearest = standIn;
                    nearestDistance = d;
                }
            }
            if (!nearest) {
                return;
            }

            if (enemy->IsInActiveCombat()) {
                const auto target = enemy->currentCombatTarget.get();
                // only one on this player is turned: one on a character already, or on someone else, is left be
                if (target.get() != player || nearestDistance >= NEARER_SHARE * distance(enemy, player)) {
                    return;
                }
                ++_turned;
            } else {
                if (nearestDistance > START_DISTANCE) {
                    return;
                }
                ++_started;
            }
            game::callPapyrusMethod(enemy, "StartCombat", nearest, false);
            _setAtMs[id] = nowMs;
        });

        if (nowMs >= _nextSummaryMs) {
            _nextSummaryMs = nowMs + 30000;
            if (_turned || _started) {
                logger::info("CombatShare: in the last 30 s: {} enemies fighting you turned on another player's nearer character, {} started on one",
                    _turned,
                    _started);
            }
            _turned = 0;
            _started = 0;
            // enemies long gone aren't kept
            std::erase_if(_setAtMs, [&](const auto& entry) { return nowMs - entry.second > 60000; });
        }
    }

    void CombatShare::clear()
    {
        _setAtMs.clear();
    }
}
