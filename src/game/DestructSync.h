#pragma once

#include <atomic>
#include <mutex>
#include <unordered_map>

#include "net/Session.h"

namespace fo4vrmp
{
    /**
     * Shares the player's hits on objects that can be destroyed (cars, barrels and other things that burn or blow up):
     * each hit is sent with its damage, and the other game does the same damage to its copy with the game's own
     * DamageObject, so it goes through the same stages, and blows up there too. What the blast then does follows in
     * each game by itself, as it does for its first hit.
     *
     * The game's hit events are queued as they come and sent in update, a frame's hits on one object as one.
     * Game thread only, but for the event sink.
     */
    class DestructSync : public RE::BSTEventSink<RE::TESHitEvent>
    {
    public:
        // Starts listening to the game's hit events; call once the game's data is loaded
        void registerSink();

        // Sends the player's hits since the last frame
        void update(net::Session& session);

        // The other player hit an object: the same damage here
        void applyRemote(const net::ObjectHit& hit);

        // Forget the hits queued, as after a load or a new link
        void clear();

        RE::BSEventNotifyControl ProcessEvent(const RE::TESHitEvent& event, RE::BSTEventSource<RE::TESHitEvent>*) override;

    private:
        std::mutex _lock;
        std::unordered_map<RE::TESFormID, float> _hits; // object hit, damage
        bool _sinkRegistered = false;
        bool _firstSentLogged = false;
        bool _firstAppliedLogged = false;
        bool _missingLogged = false;
        int _sent = 0;
        int _applied = 0;
    };
}
