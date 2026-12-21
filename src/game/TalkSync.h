#pragma once

#include <optional>
#include <string>

#include "net/Session.h"

namespace fo4vrmp
{
    /**
     * Shares who each player is in a conversation with: the other player gets a notification, and the host's game,
     * which runs the characters, turns the one the joining player talks to toward their stand-in. The joining game's
     * characters follow the host's, so it is turned in both. What is said isn't shared.
     *
     * The character is only turned, never held: a save made meanwhile would keep it held.
     * Game thread only.
     */
    class TalkSync
    {
    public:
        // Checks the game addresses it needs; call once the game's data is loaded
        void init();

        // Tells the other player when a conversation of this one starts or ends
        void updateLocal(net::Session& session, std::uint64_t nowMs);

        // The host: turns the character the other player talks to toward `avatar`, their stand-in here
        void updateHost(std::uint64_t nowMs, const RE::Actor* avatar);

        void applyRemote(const net::PlayerTalking& talking, const std::string& peerName);

        // Forget both sides and send this one's again, as on a new link or a load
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

        // remote
        std::optional<net::FormRef> _remotePartner;
        std::optional<net::Vec3> _lastPos;
        std::uint64_t _lastTurnMs = 0;
    };
}
