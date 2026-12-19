#pragma once

#include <optional>

#include "net/Protocol.h"

namespace fo4vrmp
{
    /**
     * The character that stands in for the other player: an NPC placed in the world, moved to their feet each frame,
     * with its head and arms turned toward their headset and controllers.
     * Game thread only.
     */
    class RemoteAvatar
    {
    public:
        struct Settings
        {
            std::string basePlugin = "Fallout4.esm";
            std::uint32_t baseFormId = 0x7;
            bool driveBones = true;
        };

        // Show the other player at `pose`, placing the NPC first if needed; with nothing, remove the NPC
        void update(const std::optional<net::PoseFrame>& pose, const Settings& settings);

        // Remove the NPC from the world
        void despawn();

        // Drop the NPC without touching it: its world is gone, as after a load
        void forget();

        bool isSpawned() const;

    private:
        RE::Actor* getActor() const;
        RE::Actor* spawn(const net::PoseFrame& pose, const Settings& settings);
        static void placeBody(RE::Actor* actor, const net::PoseFrame& pose);
        static void driveHead(RE::NiAVObject* root, const net::PoseFrame& pose);
        static void driveArm(RE::NiAVObject* root, const net::PoseFrame& pose, bool right);

        RE::ObjectRefHandle _handle;
        // the base form the last failed placement used, so its error is logged once
        std::optional<std::pair<std::string, std::uint32_t>> _failedBase;
    };
}
