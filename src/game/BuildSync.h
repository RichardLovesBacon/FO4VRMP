#pragma once

#include <mutex>
#include <unordered_map>
#include <vector>

#include "net/Session.h"

namespace fo4vrmp
{
    /**
     * Shares settlement building: what one player builds at a workshop is placed in the other's game, and what they
     * move, scrap or store there is moved or removed in both. A thing built in one game is a copy in the other, so
     * each game keeps which of its things copy which of the other's, in its save (the co-save), to know them again
     * after a load.
     *
     * A copy is only a placed object: it isn't part of the other game's settlement, so it doesn't count for food,
     * water, beds or defense there, and the components it took come only out of the builder's workshop.
     *
     * The game's workshop events are queued as they come and handled in update.
     * Game thread only, but for the event sinks.
     */
    class BuildSync : public RE::BSTEventSink<RE::Workshop::ItemPlacedEvent>,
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

        // Forget what was queued, as on a new link
        void clearQueue();
        // Forget the copies too, as before a load
        void clear();

        // The copies, as pairs of the other game's form ID and this game's, kept in the save
        std::vector<std::pair<std::uint32_t, std::uint32_t>> copies() const;
        void addCopy(std::uint32_t remoteId, RE::TESFormID localId);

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
        // The shared name of this game's `ref`, or none for one the other game can't know
        std::optional<net::FormRef> nameOf(RE::TESFormID ref) const;
        // This game's reference the other game named so, or null
        RE::TESObjectREFR* resolve(const net::FormRef& ref) const;
        void forgetCopy(RE::TESFormID localId);

        bool _sinksRegistered = false;
        std::mutex _queueLock;
        std::vector<Change> _changes;

        std::unordered_map<std::uint32_t, RE::TESFormID> _remoteToLocal;
        std::unordered_map<RE::TESFormID, std::uint32_t> _localToRemote;
    };
}
