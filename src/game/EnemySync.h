#pragma once

#include <optional>
#include <string>
#include <unordered_set>

#include "net/Session.h"
#include "net/SharedHealth.h"

namespace fo4vrmp
{
    /**
     * Shares what happens to the actors around the player with the other player's game: health an actor loses here is
     * taken off the same actor there, and an actor that dies here dies there. An actor is shared when both games have
     * it: one placed by a plugin, or one the host's game spawned and the joining game copied (SpawnedActors).
     * Where the actors are is ActorSync's.
     * Game thread only.
     */
    class EnemySync
    {
    public:
        // Reads the actors near the player and sends the other player what happened to them since the last frame.
        // The other players' characters here aren't shared.
        void update(net::Session& session, std::uint64_t nowMs);

        // What the other player's game reports
        void applyRemote(const net::ActorDamage& damage, std::uint64_t nowMs);
        void applyRemote(const net::ActorKilled& killed);

        // Forget every actor, as after a load or a new link: the next sighting of each only notes its health
        void clear();

    private:
        // The actor a report names, or null with why it isn't there logged once a while per actor
        RE::Actor* findForReport(const net::FormRef& ref, std::string_view what);

        net::SharedHealth _health;
        std::uint64_t _nextPruneMs = 0;
        // how many reports were sent and applied, logged once in a while
        int _sent = 0;
        int _applied = 0;
        std::uint64_t _nextSummaryMs = 0;
        // reports that couldn't be applied, logged once each per summary
        std::unordered_set<std::string> _unappliedLogged;
        // actors turned on here once because the other player's game had them: one still off later stays off, kept
        // off by what turns it on (its enable parent, or a quest running only in their game)
        std::unordered_set<RE::TESFormID> _turnOnTried;
    };
}
