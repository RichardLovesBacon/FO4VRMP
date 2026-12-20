#pragma once

#include <optional>
#include <unordered_set>

#include "net/DriftCorrector.h"
#include "net/Session.h"
#include "net/SharedHealth.h"

namespace fo4vrmp
{
    /**
     * Shares what happens to the actors around the player with the other player's game: health an actor loses here is
     * taken off the same actor there, and an actor that dies here dies there. Both games keep moving their own
     * actors, but the host also sends where its actors are, and the other game moves any of its copies that drift away
 * back to the host's place. An actor is shared when both games have it: one placed by a plugin, named by the plugin's file name and
     * its form ID in it. Actors the game spawns as it goes (form IDs FFxxxxxx) differ between the games and aren't.
     * Game thread only.
     */
    class EnemySync
    {
    public:
        // Reads the actors near the player and sends the other player what happened to them since the last frame. The
        // host gives `hostSpaceId`, its place (PoseFrame::spaceId): it also sends where its actors are.
        void update(net::Session& session, std::uint64_t nowMs, std::optional<std::uint32_t> hostSpaceId);

        // What the other player's game reports
        void applyRemote(const net::ActorDamage& damage, std::uint64_t nowMs);
        void applyRemote(const net::ActorKilled& killed);
        // Moves the actors that drifted from where the host has them; only while in the host's place, `localSpaceId`
        void applyRemote(const net::ActorPositions& positions, std::optional<std::uint32_t> localSpaceId, std::uint64_t nowMs);

        // Forget every actor, as after a load or a new link: the next sighting of each only notes its health
        void clear();

    private:
        static std::optional<net::FormRef> refOf(const RE::Actor* actor);
        // The actor a report names, or null with why it isn't there logged once a while per actor
        RE::Actor* findForReport(const net::FormRef& ref, std::string_view what);
        void checkMoveProbe(std::uint64_t nowMs);
        static RE::Actor* findLoaded(const net::FormRef& ref);

        net::SharedHealth _health;
        net::DriftCorrector _drift;
        std::uint64_t _nextPositionsMs = 0;
        int _moved = 0;

        // the first move is checked a second later: did the actor get there, and what did the console say
        struct MoveProbe
        {
            RE::TESFormID actor = 0;
            net::Vec3 target;
            std::uint64_t consoleAfter = 0;
            std::uint64_t checkAtMs = 0;
        };

        std::optional<MoveProbe> _moveProbe;
        bool _moveProbed = false;
        // actors whose report couldn't be applied, logged once each per summary
        std::unordered_set<RE::TESFormID> _unappliedLogged;
        std::unordered_set<std::string> _missingLogged;
        std::uint64_t _nextPruneMs = 0;
        // how many reports were sent and applied, logged once in a while
        int _sent = 0;
        int _applied = 0;
        std::uint64_t _nextSummaryMs = 0;
    };
}
