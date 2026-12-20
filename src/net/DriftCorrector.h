#pragma once

// When to move an actor back to where the host has it: once it has drifted far enough to notice, and not more often
// than once in a while each, so an actor walking on its own isn't snapped every frame. Plain std, unit-tested.

#include <cstdint>
#include <unordered_map>

#include "net/MathTypes.h"

namespace fo4vrmp::net
{
    class DriftCorrector
    {
    public:
        struct Settings
        {
            float minDrift = 150.0f; // about 2 m: closer is left to the actor's own movement
            std::uint32_t minIntervalMs = 1000; // the least time between two moves of one actor
            std::uint32_t forgetMs = 30000; // an actor not checked for this long is forgotten
        };

        DriftCorrector() = default;

        explicit DriftCorrector(const Settings& settings)
            : _settings(settings)
        {}

        // Whether to move actor `id` from `local` to `remote` now; a yes counts as the move done
        bool shouldMove(std::uint64_t id, const Vec3& local, const Vec3& remote, std::uint64_t nowMs)
        {
            auto& actor = _actors[id];
            actor.lastCheckMs = nowMs;
            if (length(remote - local) < _settings.minDrift) {
                return false;
            }
            if (actor.moved && nowMs - actor.lastMoveMs < _settings.minIntervalMs) {
                return false;
            }
            actor.moved = true;
            actor.lastMoveMs = nowMs;
            return true;
        }

        void prune(std::uint64_t nowMs)
        {
            std::erase_if(_actors, [&](const auto& entry) {
                return nowMs - entry.second.lastCheckMs > _settings.forgetMs;
            });
        }

        void clear()
        {
            _actors.clear();
        }

        std::size_t size() const
        {
            return _actors.size();
        }

    private:
        struct Actor
        {
            bool moved = false;
            std::uint64_t lastMoveMs = 0;
            std::uint64_t lastCheckMs = 0;
        };

        Settings _settings;
        std::unordered_map<std::uint64_t, Actor> _actors;
    };
}
