#pragma once

#include <mutex>
#include <unordered_map>
#include <vector>

#include "net/Session.h"

namespace fo4vrmp
{
    // Puts `ref` at `pos`, turned by `angle` (radians), with console commands, which move its collision too
    void moveRefByConsole(const RE::TESObjectREFR* ref, const net::Vec3& pos, const net::Vec3& angle);

    /**
     * Shares settlement building: what one player builds at a workshop is placed in the other's game, and what they
     * move, scrap or store there is moved or removed in both. A thing built in one game is a copy in the other,
     * kept in CopiedRefs.
     *
     * A copy is only a placed object: it isn't part of the other game's settlement, so it doesn't count for food,
     * water, beds or defense there, and the components it took come only out of the builder's workshop.
     *
     * The game's workshop events are queued as they come and handled in update.
     * Game thread only, but for the event sinks.
     */
    class BuildSync :
        public RE::BSTEventSink<RE::Workshop::ItemPlacedEvent>,
        public RE::BSTEventSink<RE::Workshop::ItemMovedEvent>,
        public RE::BSTEventSink<RE::Workshop::ItemDestroyedEvent>
    {
    public:
        // Starts listening to the game's workshop events; call once the game's data is loaded
        void registerSinks();

        // Sends the other player what the player built since the last frame
        void update(net::Session& session);

        void applyRemote(const net::BuildPlaced& placed);
        void applyRemote(const net::BuildMoved& moved);
        void applyRemote(const net::BuildRemoved& removed);

        // Forget what was queued, as on a new link or a load
        void clearQueue();

        RE::BSEventNotifyControl ProcessEvent(const RE::Workshop::ItemPlacedEvent& event, RE::BSTEventSource<RE::Workshop::ItemPlacedEvent>*) override;
        RE::BSEventNotifyControl ProcessEvent(const RE::Workshop::ItemMovedEvent& event, RE::BSTEventSource<RE::Workshop::ItemMovedEvent>*) override;
        RE::BSEventNotifyControl ProcessEvent(const RE::Workshop::ItemDestroyedEvent& event, RE::BSTEventSource<RE::Workshop::ItemDestroyedEvent>*) override;

    private:
        enum class Kind : std::uint8_t
        {
            Placed,
            Moved,
            Removed
        };

        struct Change
        {
            Kind kind;
            RE::TESFormID ref = 0;
            RE::TESFormID base = 0;
            net::Vec3 pos;
            net::Vec3 angle;
        };

        void queue(Kind kind, const RE::TESObjectREFR* ref);
        bool _sinksRegistered = false;
        std::mutex _queueLock;
        std::vector<Change> _changes;
    };
}
