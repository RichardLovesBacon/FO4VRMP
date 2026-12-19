#pragma once

#include <optional>

#include "net/Session.h"
#include "net/SharedHealth.h"

namespace fo4vrmp
{
    /**
     * Shares what happens to the actors around the player with the other player's game: health an actor loses here is
     * taken off the same actor there, and an actor that dies here dies there. Both games keep moving their own
     * actors. An actor is shared when both games have it: one placed by a plugin, named by the plugin's file name and
     * its form ID in it. Actors the game spawns as it goes (form IDs FFxxxxxx) differ between the games and aren't.
     * Game thread only.
     */
    class EnemySync
    {
    public:
        // Reads the actors near the player and sends the other player what happened to them since the last frame
        void update(net::Session& session, std::uint64_t nowMs);

        // What the other player's game reports
        void applyRemote(const net::ActorDamage& damage, std::uint64_t nowMs);
        void applyRemote(const net::ActorKilled& killed);

        // Forget every actor, as after a load or a new link: the next sighting of each only notes its health
        void clear();

    private:
        static std::optional<net::ActorRef> refOf(const RE::Actor* actor);
        static RE::Actor* findLoaded(const net::ActorRef& ref);

        net::SharedHealth _health;
        std::uint64_t _nextPruneMs = 0;
        // how many reports were sent and applied, logged once in a while
        int _sent = 0;
        int _applied = 0;
        std::uint64_t _nextSummaryMs = 0;
    };
}
