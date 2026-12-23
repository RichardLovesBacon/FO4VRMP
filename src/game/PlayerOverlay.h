#pragma once

#include <optional>
#include <string>
#include <vector>

#include "net/Protocol.h"

namespace fo4vrmp
{
    // How a shot looks: the gun's projectile and muzzle flash, as the game describes them
    struct ShotLook
    {
        struct Rgb
        {
            std::uint8_t r = 255;
            std::uint8_t g = 230;
            std::uint8_t b = 150;
        };

        Rgb flash{ 255, 190, 80 };  // the muzzle flash's light
        Rgb bolt{ 255, 230, 150 };  // the projectile's own light; a bullet with none is a faint tracer
        bool glows = false;         // the projectile has a light of its own (a laser, plasma): drawn brighter, wider
        float speed = 0.0f;         // game units a second; fast ones (bullets, lasers) are drawn as a streak at once
        float range = 4000.0f;      // how far it is drawn
        int pellets = 1;            // a shotgun's: each its own streak, spread a little
        std::uint64_t flashMs = 60;
    };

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

        using ShotLook = fo4vrmp::ShotLook;

        // A shot of another player's, drawn from `showAtMs`: as late as their character moves, so it comes from its gun
        void addShot(const net::Muzzle& muzzle, std::uint64_t showAtMs, const ShotLook& look = {});

        // Draws this frame's: `viewer` is the player's head, none while the player isn't in the world
        void update(std::uint64_t nowMs, const std::optional<net::Vec3>& viewer, const std::vector<Tag>& tags, const Settings& settings);

        // Forget the shots not drawn yet, as when the link drops
        void clear();

    private:
        struct Shot
        {
            net::Muzzle muzzle;
            std::uint64_t startMs = 0;
            ShotLook look;
            std::uint64_t lastsMs = 0; // from startMs, till the last of it is gone
            std::uint32_t seed = 0;    // the pellets' spread
        };

        std::vector<Shot> _shots;
        bool _drawing = false;
    };
}
