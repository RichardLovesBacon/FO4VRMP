#pragma once

#include <optional>
#include <string>
#include <vector>

#include "net/Protocol.h"

namespace fo4vrmp
{
    /**
     * Draws over the VR view what shows where the other players are and what they do: a flash at the gun and a streak
     * for each of their shots, their names above their heads, and a marker for each, seen through walls and from afar,
     * with how far they are. The framework's overlay layers draw it: the shots and name tags behind the world (hidden
     * by walls), the markers over it.
     * Game thread only.
     */
    class PlayerOverlay
    {
    public:
        // Another player in the same place, and where their head is
        struct Tag
        {
            std::string name;
            net::Vec3 head;
        };

        struct Settings
        {
            bool shots = true;
            bool nameTags = true;
            bool markers = true;
        };

        // A shot of another player's, drawn from `showAtMs`: as late as their character moves, so it comes from its gun
        void addShot(const net::Muzzle& muzzle, std::uint64_t showAtMs);

        // Draws this frame's: `viewer` is the player's head, none while the player isn't in the world
        void update(std::uint64_t nowMs, const std::optional<net::Vec3>& viewer, const std::vector<Tag>& tags, const Settings& settings);

        // Forget the shots not drawn yet, as when the link drops
        void clear();

    private:
        struct Shot
        {
            net::Muzzle muzzle;
            std::uint64_t startMs = 0;
        };

        std::vector<Shot> _shots;
        bool _drawing = false;
    };
}
