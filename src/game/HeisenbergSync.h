#pragma once

#include <array>
#include <cstdint>
#include <mutex>
#include <optional>
#include <unordered_map>
#include <vector>

#include "net/Session.h"

namespace fo4vrmp
{
    class WorldSync;

    /**
     * Works with Heisenberg (Physical Interactions VR, Heisenberg_F4VR.dll), which lets the player pick things up with
     * their hands, stash them by putting them on their body, and put them down or throw them.
     *
     * - An object stashed by hand counts as picked up, through WorldSync, even if Heisenberg added it to the inventory
     *   without the usual container event. When the event comes too, WorldSync sends the pickup only once.
     * - A world object put down or thrown by hand is moved to where it came to rest in the other game too (RefMoved).
 * - While a hand holds a world object the other game also has, where it is goes to the other game several times a
 *   second (HeldObjects), which holds its copy there, so it is seen in the other player's hand.
     *
     * Without Heisenberg it does nothing. Uses only Heisenberg's public API (revision 1): the grabbed, dropped and
     * stashed callbacks. Game thread only (Heisenberg calls its callbacks on the game's main thread).
     */
    class HeisenbergSync
    {
    public:
        // Looks for Heisenberg and registers the callbacks; call once the game's data is loaded
        void init();

        bool available() const
        {
            return _available;
        }

        // Sends what the player's hands did since the last frame
        void update(net::Session& session, WorldSync& world, std::uint64_t nowMs);

        // The other player put `moved.ref` down by hand: moved there here too
        void applyRemote(const net::RefMoved& moved);

        // What player `from` holds by hand now
        void applyRemote(net::PlayerId from, const net::HeldObjects& held, std::uint64_t nowMs);
        // Each frame: holds the objects in the other players' hands where they last were
        void driveRemote(std::uint64_t nowMs);
        // Player `player` left: what they held is let go
        void forget(net::PlayerId player);

        // Forget objects not yet at rest, as on a new link or a load
        void clear();

    private:
        void sendHeld(net::Session& session, const std::array<RE::TESFormID, 2>& held, std::uint64_t nowMs);

        static void onGrabbed(bool isLeft, RE::TESObjectREFR* ref);
        static void onDropped(bool isLeft, RE::TESObjectREFR* ref);
        static void onStashed(bool isLeft, RE::TESForm* form);

        // An object let go by hand, watched until it stops moving
        struct Settling
        {
            net::Vec3 lastPos;
            std::uint64_t startMs = 0;
            std::uint64_t stillSinceMs = 0;
        };

        bool _available = false;

        // filled by the callbacks, read by update()
        std::mutex _lock;
        std::array<RE::TESFormID, 2> _held{}; // left, right
        std::vector<RE::TESFormID> _dropped;
        std::vector<RE::TESFormID> _stashed;

        std::unordered_map<RE::TESFormID, Settling> _settling;

        // what the player holds, sent
        std::uint64_t _nextHeldSendMs = 0;
        int _emptySendsLeft = 0;

        // what the other player holds: the copy here, and where it is to be
        struct RemoteHeld
        {
            RE::TESFormID local = 0;
            net::Vec3 pos;
            net::Vec3 angle;
        };

        struct RemoteHands
        {
            std::array<std::optional<RemoteHeld>, 2> held; // left, right
            std::uint64_t lastMs = 0;
        };

        std::unordered_map<net::PlayerId, RemoteHands> _remoteHands;
        void driveHands(RemoteHands& hands);

        bool _firstHeldLogged = false;
        bool _firstRemoteHeldLogged = false;
        bool _missingHeldLogged = false;
        bool _firstStashLogged = false;
        bool _firstMoveLogged = false;
    };
}
