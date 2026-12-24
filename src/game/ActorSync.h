#pragma once

#include <optional>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "game/GameActors.h"
#include "net/PoseBuffer.h"
#include "net/Session.h"

namespace fo4vrmp
{
    /**
     * Makes the host's game the one that runs the actors around the two players.
     *
     * The host sends the state of every actor near it ten times a second (where it is, which way it faces, how fast it
     * moves), and each actor its game spawned as it ran, for the joining game to copy. Its game's enemies fight the
     * joining player's character there; the health that character loses is sent to the joining player, and given back
     * to the character so it never dies.
     *
     * The joining game turns those actors into puppets: AI off (restrained), placed every frame where the host has
     * them, smoothed over a short delay as the other player's body is. It copies the host's spawned actors and hides
     * the ones it spawned itself, which the host doesn't have. Damage and deaths are EnemySync's, as for any actor.
     * Game thread only.
     */
    class ActorSync
    {
    public:
        // The host: sends its actors. `standIns` are the characters of the players who joined, which aren't sent and
        // whose health is each one's player's.
        void updateHost(net::Session& session, std::uint64_t nowMs, std::uint32_t spaceId, const actors::StandIns& standIns);

        // The joining game: moves the puppets. The other players' characters are left alone.
        void updateJoin(std::uint64_t nowMs, std::optional<std::uint32_t> spaceId);

        // The joining game, after the frame's animation update: reads back whether the puppets' animation kept the
        // motion given, for the log, and gives it again for the next frame's update
        void afterAnimation();

        // What the host sends
        void applyRemote(const net::ActorStates& states, std::uint64_t nowMs);
        void applyRemote(const net::ActorSpawned& spawned, std::optional<std::uint32_t> spaceId);
        static void applyRemote(const net::PlayerDamage& damage);

        // Let every puppet go and remove the copies, as when the link drops
        void release();
        // Forget everything without touching the world, as after a load: its actors are gone
        void forget();

    private:
        struct Puppet
        {
            net::PoseBuffer poses{ { .delayMs = 150, .staleMs = 5000, .capacity = 64 } };
            net::FormRef ref;
            float speed = 0.0f;
            float direction = 0.0f;
            std::uint8_t flags = 0;
            net::WalkGate walk; // what its animation was told: walking or standing
            std::optional<bool> weaponOut; // the weapon state last asked of it
            std::uint64_t nextShotSoundMs = 0;
            bool restrained = false;
            RE::TESFormID actor = 0; // the actor it was restrained on
            bool turnedOn = false; // it was off (disabled) here while the host's game had it, and was turned on
            std::uint64_t nextBringMs = 0; // when it may next be brought to where the host's game has it
        };

        void releasePuppet(Puppet& puppet);
        RE::Actor* spawnCopy(const net::ActorSpawned& spawned);
        static std::optional<net::FormRef> spawnBaseOf(RE::Actor* actor);

        // host
        struct Seen
        {
            float x = 0.0f;
            float y = 0.0f;
            std::uint64_t timeMs = 0;
            float speed = 0.0f;
        };

        std::unordered_map<RE::TESFormID, Seen> _seen;
        std::unordered_map<RE::TESFormID, std::uint64_t> _spawnSentMs;
        std::uint64_t _nextStatesMs = 0;

        // each joined player's character, and its health as last seen
        struct StandInHealth
        {
            RE::TESFormID actor = 0;
            std::optional<float> health;
        };

        std::unordered_map<net::PlayerId, StandInHealth> _standInHealth;

        // joining game
        std::unordered_map<std::string, Puppet> _puppets; // by forms::describe of the host's name
        std::unordered_set<RE::TESFormID> _hidden; // the joining game's own spawned actors, disabled
        std::uint64_t _nextHideMs = 0;
        int _copiesMade = 0;
        int _turnedOn = 0; // actors turned on in the last 30 s because the host's game has them
        int _broughtHere = 0; // actors moved here in the last 30 s: on and alive, but not loaded where the host has them
        int _broughtLogged = 0;
        // for the log: how the puppets' animations took the motion given
        int _moveEventsTaken = 0;
        int _moveEventsRefused = 0;
        int _speedKept = 0;
        int _speedOverwritten = 0;
        int _graphMotionSent = 0;
        int _computedMotionSent = 0;
        int _firingSent = 0;
        int _shotSounds = 0;
        bool _noShotSoundLogged = false;
        std::uint64_t _nextHostSummaryMs = 0;
        std::uint64_t _nextSummaryMs = 0;
    };
}
