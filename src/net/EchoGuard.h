#pragma once

// Tells the game's own reaction to a change the other player reported from a change of the local player's: applying
// "the other player opened this door" makes the local game report that the player opened it. Before applying one,
// expect() it; the next local report of the same thing within `windowMs` is taken as the echo and not sent.
// Plain std, unit-tested on any machine.

#include <cstdint>
#include <unordered_map>

namespace fo4vrmp::net
{
    class EchoGuard
    {
    public:
        explicit EchoGuard(std::uint32_t windowMs = 2000)
            : _windowMs(windowMs)
        {}

        // A change to `key` from the other player is being applied: its echo is due
        void expect(std::uint64_t key, std::uint64_t nowMs)
        {
            ++_expected[key].count;
            _expected[key].sinceMs = nowMs;
        }

        // The local game reports a change to `key`: true when it is an expected echo, which is used up
        bool isEcho(std::uint64_t key, std::uint64_t nowMs)
        {
            const auto it = _expected.find(key);
            if (it == _expected.end()) {
                return false;
            }
            const bool fresh = nowMs - it->second.sinceMs <= _windowMs;
            if (!fresh) {
                _expected.erase(it);
                return false;
            }
            if (--it->second.count == 0) {
                _expected.erase(it);
            }
            return true;
        }

        void clear()
        {
            _expected.clear();
        }

    private:
        struct Expected
        {
            int count = 0;
            std::uint64_t sinceMs = 0;
        };

        std::uint32_t _windowMs;
        std::unordered_map<std::uint64_t, Expected> _expected;
    };
}
