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
            // its AI turned off, rather than restrained: a restrained character's game keeps setting its walk
            // animation's Speed back to 0, so it slides. Off by default: with its AI off, it wasn't seen at all
            bool aiOff = false;
        };

        // Show the other player at `pose`, placing the NPC first if needed; with nothing, remove the NPC. The bones
        // are bent toward the pose by applyBones.
        void update(const std::optional<net::PoseFrame>& pose, const Settings& settings);

        // Bend the head and arms toward the last pose given to update, and refresh the skeleton's bone array, which is
        // what the skin is drawn from. Call it after the game's animation update in the frame, which would undo it.
        void applyBones();

        // Remove the NPC from the world
        void despawn();

        // Drop the NPC without touching it: its world is gone, as after a load
        void forget();

        // Removes copies of the avatars' NPC near the player that aren't a player's character now (actors::isStandIn):
        // ones left by an earlier link, or in a save made while linked. Only actors the game placed at run time (form
        // IDs FFxxxxxx) are touched.
        static void removeStrays(const Settings& settings);

        bool isSpawned() const;

        // The NPC, while it is in the world
        RE::Actor* getActor() const;

    private:
        RE::Actor* spawn(const net::PoseFrame& pose, const Settings& settings);
        static void placeBody(RE::Actor* actor, const net::PoseFrame& pose);
        // moves it to the player when it has had no body for a while near them (left in another cell), or places it again
        void bringIfBodiless(RE::Actor* actor, const net::PoseFrame& pose);
        void driveWalk(RE::Actor* actor, const net::PoseFrame& pose);
        static void driveHead(RE::NiAVObject* root, const net::PoseFrame& pose);
        static void driveArm(RE::NiAVObject* root, const net::PoseFrame& pose, bool right);
        bool refreshBoneTree(RE::NiAVObject* root, const RE::NiAVObject* someBone);

        RE::ObjectRefHandle _handle;
        // the base form the last failed placement used, so its error is logged once
        std::optional<std::pair<std::string, std::uint32_t>> _failedBase;
        // the pose applyBones bends the bones toward; none when bones aren't driven
        std::optional<net::PoseFrame> _bonePose;
        // whether the NPC's bone tree was found, logged once a placement
        std::optional<bool> _boneTreeFound;
        // its motion, worked out from the poses, for its walk animation
        std::optional<net::PoseFrame> _lastPose;
        float _speed = 0.0f;
        float _direction = 0.0f;
        net::WalkGate _walk;
        // how its walk went, logged every 30 s: whether the game kept the Speed given to its animation
        int _walkEvents = 0;
        int _speedKept = 0;
        int _speedOverwritten = 0;
        float _topSpeed = 0.0f;
        std::uint64_t _nextWalkLogMs = 0;
        // since when it has had no body, when to move it to the player next, and how often it was
        std::uint64_t _noBodySinceMs = 0;
        std::uint64_t _nextBringMs = 0;
        int _bringTries = 0;
    };
}
