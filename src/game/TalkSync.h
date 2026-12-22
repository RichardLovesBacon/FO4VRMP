#pragma once

#include <map>
#include <optional>
#include <string>

#include "game/GameActors.h"
#include "net/Session.h"

namespace fo4vrmp
{
    /**
     * Shares who each player is in a conversation with: the other players get a notification, and the host's game,
     * which runs the characters, turns the one a joined player talks to toward their stand-in. The joining games'
     * characters follow the host's, so it is turned in all of them. What is said isn't shared.
     *
     * The character is only turned, never held: a save made meanwhile would keep it held.
     * Game thread only.
     */
    class TalkSync
    {
    public:
        // Checks the game addresses it needs; call once the game's data is loaded
        void init();

        // Tells the other players when a conversation of this one starts or ends
        void updateLocal(net::Session& session, std::uint64_t nowMs);

        // The host: turns the character each other player talks to toward their stand-in here
        void updateHost(std::uint64_t nowMs, const actors::StandIns& standIns);

        // Player `from`, named `name`, is talking to someone, or no one
        void applyRemote(net::PlayerId from, const net::PlayerTalking& talking, const std::string& name);
        // Player `player` left
        void forget(net::PlayerId player);

        // Forget every side and send this one's again, as on a new link or a load
        void clear();

    private:
        std::string nameOf(RE::Actor* actor) const;

        bool _available = false;
        bool _haveNames = false;
        bool _haveSetHeading = false;

        // local
        std::optional<net::PlayerTalking> _sent;
        std::optional<net::FormRef> _partner;
        std::uint64_t _lastOpenMs = 0;

        // the other players
        struct Remote
        {
            std::optional<net::FormRef> partner;
            std::optional<net::Vec3> lastPos;
        };

        std::map<net::PlayerId, Remote> _remote;
        std::uint64_t _lastTurnMs = 0;
    };
}
