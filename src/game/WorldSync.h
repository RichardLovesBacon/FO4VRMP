#pragma once

#include <atomic>
#include <mutex>
#include <unordered_map>
#include <vector>

#include "net/EchoGuard.h"
#include "net/Session.h"

namespace fo4vrmp
{
    /**
     * Shares what the player does to the world with the other player's game: an item picked up off the ground goes
     * from both worlds, items taken from or put in a container (a body's too) are taken or put in both, a door opened
     * or closed opens or closes in both, a plant harvested is harvested in both, and a lock picked is unlocked in both. Only forms both games have count: ones
     * placed by a plugin (forms::refOf). Load doors are left alone, as using one moves the player.
     *
     * The game's events (container changed, activate) are queued as they come and handled in update.
     * Game thread only, but for the event sinks.
     */
    class WorldSync : public RE::BSTEventSink<RE::TESContainerChangedEvent>, public RE::BSTEventSink<RE::TESActivateEvent>
    {
    public:
        // Starts listening to the game's events; call once the game's data is loaded
        void registerSinks();

        // Sends the other player what the player did since the last frame
        void update(net::Session& session, std::uint64_t nowMs);

        // What the other player's game reports
        void applyRemote(const net::RefPickedUp& picked);
        void applyRemote(const net::ContainerItems& items);
        // `avatar` is the other player's character here, which harvests plants for them; null when it isn't in the world
        void applyRemote(const net::RefActivated& activated, std::uint64_t nowMs, RE::Actor* avatar);
        void applyRemote(const net::RefUnlocked& unlocked);
        void applyRemote(const net::ItemDropped& dropped);

        // The player took `formId`, an item lying in the world, by some other way than the game's events (such as by
        // hand, with Heisenberg): sent as a pickup, unless it was sent already
        void sharePickup(net::Session& session, RE::TESFormID formId, std::uint64_t nowMs)
        {
            sendPickup(session, formId, nowMs);
        }

        // Forget what was queued and known, as after a load or a new link
        void clear();

        RE::BSEventNotifyControl ProcessEvent(const RE::TESContainerChangedEvent& event, RE::BSTEventSource<RE::TESContainerChangedEvent>*) override;
        RE::BSEventNotifyControl ProcessEvent(const RE::TESActivateEvent& event, RE::BSTEventSource<RE::TESActivateEvent>*) override;

    private:
        struct ContainerChange
        {
            RE::TESFormID oldContainer = 0;
            RE::TESFormID newContainer = 0;
            RE::TESFormID item = 0;
            std::int32_t count = 0;
            RE::TESFormID reference = 0;
        };

        void handle(net::Session& session, const ContainerChange& change, std::uint64_t nowMs);
        void sendPickup(net::Session& session, RE::TESFormID formId, std::uint64_t nowMs);
        void sendDrop(net::Session& session, const ContainerChange& change);
        void handleActivated(net::Session& session, RE::TESFormID formId, std::uint64_t nowMs);
        static bool isLocked(RE::TESObjectREFR* ref);

        std::mutex _queueLock;
        bool _dropWithoutRefLogged = false;
        std::vector<ContainerChange> _containerChanges;
        std::vector<RE::TESFormID> _activated; // activated by the player
        bool _sinksRegistered = false;
        // whether any container or activate event came at all, logged once each: a silent log otherwise can't tell
        // "nothing to share happened" from "the events don't come"
        std::atomic<bool> _containerEventSeen = false;
        std::atomic<bool> _activateEventSeen = false;
        bool _containerEventLogged = false;
        bool _activateEventLogged = false;

        // the lock state of each reference the player activated, as last seen, to see when they pick it
        std::unordered_map<RE::TESFormID, bool> _knownLocked;
        // pickups sent lately, so one seen both as an activation and as a container change is sent once
        std::unordered_map<RE::TESFormID, std::uint64_t> _sentPickups;
        net::EchoGuard _activateEchoes;
    };
}
