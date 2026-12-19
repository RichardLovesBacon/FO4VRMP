#pragma once

// Which changes to the actors around the player to tell the other player about, so an enemy hurt or killed in one game
// is hurt or killed in the other. Plain std, unit-tested on any machine; the game side reads the actors' health and
// applies what the other player sends.
//
// Each game reports the health its actors lose, whatever the cause, except the damage it applied because the other
// player reported it: that is held as pending and taken off the next drop, so it isn't sent back.

#include <cstdint>
#include <unordered_map>
#include <variant>
#include <vector>

namespace fo4vrmp::net
{
    class SharedHealth
    {
    public:
        struct Settings
        {
            float minDamage = 0.5f; // smaller drops are kept until they add up to this
            std::uint32_t pendingMs = 3000; // how long damage from the other player waits to show as a drop
            std::uint32_t forgetMs = 30000; // an actor not seen for this long is forgotten
        };

        // The local game hurt the actor by `amount` since it was last reported
        struct Damage
        {
            std::uint32_t id = 0;
            float amount = 0.0f;

            friend bool operator==(const Damage&, const Damage&) = default;
        };

        // The actor died in the local game, not from a kill the other player reported
        struct Killed
        {
            std::uint32_t id = 0;

            friend bool operator==(const Killed&, const Killed&) = default;
        };

        using Report = std::variant<Damage, Killed>;

        SharedHealth() = default;

        explicit SharedHealth(const Settings& settings)
            : _settings(settings)
        {}

        // An actor as the game has it now, `id` being any number that names it (its form ID). Returns what to tell
        // the other player. The first sighting of an actor reports nothing: it only sets where its health starts.
        std::vector<Report> observe(std::uint32_t id, float health, bool dead, std::uint64_t nowMs);

        // The other player hurt the actor and the game is applying it: the drop it makes isn't reported
        void applyingRemoteDamage(std::uint32_t id, float amount, std::uint64_t nowMs);

        // The other player's game says the actor died and the game is killing it: its death isn't reported
        void applyingRemoteKill(std::uint32_t id);

        // Forgets actors not observed for Settings::forgetMs
        void prune(std::uint64_t nowMs);

        void clear();
        std::size_t size() const;

    private:
        struct Actor
        {
            bool seen = false; // observed at least once: lastHealth means something
            float lastHealth = 0.0f;
            bool dead = false;
            float unsent = 0.0f; // damage under minDamage, kept to add to the next
            float pending = 0.0f; // damage from the other player not yet seen as a drop
            std::uint64_t pendingSinceMs = 0;
            bool remoteKill = false;
            std::uint64_t lastSeenMs = 0;
        };

        Settings _settings;
        std::unordered_map<std::uint32_t, Actor> _actors;
    };
}
