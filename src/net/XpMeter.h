#pragma once

// How much XP the player got for their kills, to give the other players the same. Plain std, unit-tested on any
// machine; the game side reads the player's XP each frame and tells it of the player's kills.
//
// The game gives a kill's XP about when the death happens, a frame before or after it: what the XP rises by from a
// short while before a kill to a short while after it is that kill's. XP given because another player reported a kill
// is held as pending and taken off the next rises, so it isn't sent back.

#include <cstdint>
#include <deque>
#include <optional>

namespace fo4vrmp::net
{
    class XpMeter
    {
    public:
        struct Settings
        {
            std::uint32_t beforeMs = 500; // a rise this long before a kill is the kill's
            std::uint32_t afterMs = 1500; // and a rise this long after it
            std::uint32_t pendingMs = 5000; // how long XP from another player waits to show as a rise
        };

        XpMeter() = default;

        explicit XpMeter(const Settings& settings)
            : _settings(settings)
        {}

        // The player killed something
        void onKill(std::uint64_t nowMs);

        // XP from another player's kill is being given: the rise it makes isn't the player's
        void applyingRemote(std::uint32_t amount, std::uint64_t nowMs);

        // The player's XP now, each frame: the XP of the player's kills once their time is up, whole points
        std::optional<std::uint32_t> sample(std::uint64_t nowMs, float xp);

        // Forget everything, as after a load
        void clear();

    private:
        struct Rise
        {
            std::uint64_t atMs = 0;
            float amount = 0.0f;
        };

        Settings _settings;
        std::optional<float> _last;
        std::deque<Rise> _recent; // the player's own rises, not yet a kill's
        std::uint64_t _windowEndMs = 0; // 0: no kill being measured
        float _gained = 0.0f;
        float _pending = 0.0f;
        std::uint64_t _pendingUntilMs = 0;
    };
}
