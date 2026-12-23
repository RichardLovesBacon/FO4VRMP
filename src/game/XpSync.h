#pragma once

#include <atomic>

#include "net/Session.h"
#include "net/XpMeter.h"

namespace fo4vrmp
{
    /**
     * Shares the XP for kills: the XP the player's own game gives for a kill of theirs is sent, and each other game
     * gives its player the same with the game's own RewardPlayerXP.
     *
     * The player's kills come from the game's death events (the killer is the player); their XP is what the player's
     * Experience actor value rises by about then (XpMeter).
     * Game thread only, but for the event sink.
     */
    class XpSync : public RE::BSTEventSink<RE::TESDeathEvent>
    {
    public:
        // Starts listening to the game's death events, if the Address Library has their source; call once the game's data is loaded
        void registerSink();

        // Sends the XP of the player's kills once it is known
        void update(net::Session& session, std::uint64_t nowMs);

        // Another player got XP for a kill: this player gets it too
        void applyRemote(const net::PlayerXP& xp, const std::string& from, std::uint64_t nowMs);

        // Forget what was being measured, as after a load
        void clear();

        RE::BSEventNotifyControl ProcessEvent(const RE::TESDeathEvent& event, RE::BSTEventSource<RE::TESDeathEvent>*) override;

    private:
        net::XpMeter _meter;
        std::atomic<int> _kills = 0; // the player's kills the sink saw, not yet given to the meter
        bool _sinkRegistered = false;
        bool _noXpLogged = false;
        int _killsSeen = 0;
        int _sent = 0;
        std::uint32_t _sentXp = 0;
        std::uint32_t _gotXp = 0;
        std::uint64_t _nextSummaryMs = 0;
    };
}
