#pragma once

// The network link to the other player, over ENet (UDP): one player hosts on a port and the other joins by address.
// Phase 1 links two players: a host takes one peer. Not thread-safe: make every call from one thread, the game's.

#include <cstdint>
#include <memory>
#include <string>
#include <variant>
#include <vector>

#include "net/Protocol.h"

namespace fo4vrmp::net
{
    inline constexpr std::uint16_t DEFAULT_PORT = 27960;

    class Session
    {
    public:
        enum class Mode
        {
            Host,
            Join,
        };

        struct Config
        {
            Mode mode = Mode::Host;
            std::string address = "127.0.0.1"; // Join: the host's address or name
            std::uint16_t port = DEFAULT_PORT; // Host: the port to listen on; Join: the host's port
            std::string name = "Player"; // our name, shown to the other player
        };

        // The other player said hello, with a matching protocol version
        struct Connected
        {
            std::string name;
        };

        struct Disconnected
        {
            std::string reason;
        };

        struct PoseReceived
        {
            PoseFrame frame;
        };

        // The other player runs another version of the mod; the link is dropped
        struct VersionMismatch
        {
            std::uint8_t theirVersion = 0;
        };

        // The other player's game reports what happened to actors (ActorDamage, ActorKilled) and what its player did to
        // the world (RefPickedUp, ContainerItems, RefActivated, RefUnlocked), and from the host, its actors (ActorStates,
        // ActorSpawned) and the hurt our character there took (PlayerDamage)
        using Event = std::variant<Connected, Disconnected, PoseReceived, VersionMismatch, ActorDamage, ActorKilled, RefPickedUp, ContainerItems, RefActivated, RefUnlocked,
            ActorStates, ActorSpawned, PlayerDamage, BuildPlaced, BuildMoved, BuildRemoved, PlayerGear, PlayerFired, ItemDropped, WorldClock, PlayerTalking, RefMoved, HeldObjects,
            ObjectHit>;

        Session();
        ~Session();
        Session(const Session&) = delete;
        Session& operator=(const Session&) = delete;

        // Starts hosting or joining. False, with `error` set, when ENet can't start or the port is taken. A Join keeps
        // trying to reach the host every few seconds until it does, and again after the link drops.
        bool start(const Config& config, std::string& error);

        // Says goodbye to the other player and closes the link; safe to call when not started
        void stop();

        // Handles the network's news without waiting: call once a frame. Returns what happened since the last call.
        std::vector<Event> poll();

        // Sends our pose, unreliably: a lost one is replaced by the next. Does nothing while not connected.
        void sendPose(const PoseFrame& frame);

        // Sends the state of the actors around the host, unreliably: a lost packet is replaced by the next
        void sendActorStates(const ActorStates& states);

        // Sends what happened to an actor or the world, reliably and in order: one of the packets an Event can carry,
        // from ActorDamage on. Does nothing while not connected.
        void sendActorDamage(const ActorDamage& damage);
        void sendActorKilled(const ActorKilled& killed);
        void sendWorld(const RefPickedUp& picked);
        void sendWorld(const ContainerItems& items);
        void sendWorld(const RefActivated& activated);
        void sendWorld(const RefUnlocked& unlocked);
        void sendActorSpawned(const ActorSpawned& spawned);
        void sendPlayerDamage(const PlayerDamage& damage);
        // What this player built, moved, or scrapped at a workshop
        void sendBuild(const BuildPlaced& placed);
        void sendBuild(const BuildMoved& moved);
        void sendBuild(const BuildRemoved& removed);
        // What this player wears and holds, and their shots
        void sendPlayerGear(const PlayerGear& gear);
        void sendPlayerFired(const PlayerFired& fired);
        void sendItemDropped(const ItemDropped& dropped);
        void sendWorldClock(const WorldClock& clock);
        void sendPlayerTalking(const PlayerTalking& talking);
        void sendRefMoved(const RefMoved& moved);
        // unreliable, on a channel of its own: a late one is dropped
        void sendHeldObjects(const HeldObjects& held);
        void sendObjectHit(const ObjectHit& hit);

        bool isRunning() const;
        // A link is up and the other player has said hello
        bool isConnected() const;

    private:
        void sendReliable(const Packet& packet);

        struct Impl;
        std::unique_ptr<Impl> _impl;
    };
}
