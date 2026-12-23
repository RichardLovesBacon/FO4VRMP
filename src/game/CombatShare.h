#pragma once

#include <unordered_map>

#include "game/GameActors.h"

namespace fo4vrmp
{
    /**
     * The host's game: enemies fight the other players' characters too, not only this player. The characters aren't
     * in the player's faction (that crashed Heisenberg), so the game doesn't set enemies on them by itself: an enemy
     * fighting this player is turned on a character much nearer to it, and one not fighting yet that comes close to
     * a character starts on it. The characters' hurt is the other player's (ActorSync sends it).
     *
     * Game thread only.
     */
    class CombatShare
    {
    public:
        void update(std::uint64_t nowMs, const actors::StandIns& standIns);
        void clear();

    private:
        // when each enemy was last set on someone: not again before a while, so it doesn't flip between targets
        std::unordered_map<RE::TESFormID, std::uint64_t> _setAtMs;
        std::uint64_t _nextCheckMs = 0;
        std::uint64_t _nextSummaryMs = 0;
        int _turned = 0;
        int _started = 0;
    };
}
