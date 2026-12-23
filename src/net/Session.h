#pragma once

// The network link between the players, over ENet (UDP): one player hosts on a port and the others join it by address,
// up to MAX_PLAYERS in all. The host relays what each player sends to the others, marked with who sent it, so every
// game hears from every other. Not thread-safe: make every call from one thread, the game's.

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
            std::string name = "Player"; // our name, shown to the other players: each player's must be their own
        };

        // A player is in the game with us, with a matching protocol version: for a player who joins, the host first
        // and then each other player there
        struct Connected
        {
            std::string name;
        };

        // A player left the game, or the link to them (for a player who joins, to the host and so to everyone) went
        struct Disconnected
        {
            std::string reason;
        };

        struct PoseReceived
        {
            PoseFrame frame;
        };

        // The other side runs another version of the mod; the link is dropped
        struct VersionMismatch
        {
            std::uint8_t theirVersion = 0;
        };

        // The host turned us away (the game is full, or a player there has our name); a Join stops trying again
        struct Refused
        {
            std::string reason;
        };

        // What the other players' games report: what happened to actors (ActorDamage, ActorKilled), what their player
        // did to the world (RefPickedUp, ContainerItems, RefActivated, RefUnlocked and on), and from the host, its
        // actors (ActorStates, ActorSpawned) and the hurt our character there took (PlayerDamage)
        using Event = std::variant<Connected, Disconnected, PoseReceived, VersionMismatch, Refused, ActorDamage, ActorKilled, RefPickedUp, ContainerItems, RefActivated,
            RefUnlocked, ActorStates, ActorSpawned, PlayerDamage, BuildPlaced, BuildMoved, BuildRemoved, PlayerGear, PlayerFired, ItemDropped, WorldClock, PlayerTalking, RefMoved,
            HeldObjects, ObjectHit, PlayerXP, QuestStage, PlayerDied, PluginList>;

        // An event and the player it is about or came from
        struct Received
        {
            PlayerId from = HOST_PLAYER;
            Event event;
        };

        Session();
        ~Session();
        Session(const Session&) = delete;
        Session& operator=(const Session&) = delete;

        // Starts hosting or joining. False, with `error` set, when ENet can't start or the port is taken. A Join keeps
        // trying to reach the host every few seconds until it does, and again after the link drops.
        bool start(const Config& config, std::string& error);

        // Says goodbye to the other players and closes the link; safe to call when not started
        void stop();

        // Handles the network's news without waiting: call once a frame. Returns what happened since the last call.
        std::vector<Received> poll();

        // Sends our pose, unreliably: a lost one is replaced by the next. Does nothing while not connected.
        void sendPose(const PoseFrame& frame);

        // Sends the state of the actors around the host, unreliably: a lost packet is replaced by the next
        void sendActorStates(const ActorStates& states);

        // Sends what happened to an actor or the world, reliably and in order, to every other player (from a player
        // who joined, through the host). Does nothing while not connected.
        void sendActorDamage(const ActorDamage& damage);
        void sendActorKilled(const ActorKilled& killed);
        void sendWorld(const RefPickedUp& picked);
        void sendWorld(const ContainerItems& items);
        void sendWorld(const RefActivated& activated);
        void sendWorld(const RefUnlocked& unlocked);
        void sendActorSpawned(const ActorSpawned& spawned);
        // The host: to player `to` only, whose character in the host's game was hurt
        void sendPlayerDamage(PlayerId to, const PlayerDamage& damage);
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
        void sendPlayerXP(const PlayerXP& xp);
        void sendQuestStage(const QuestStage& stage);
        void sendPlayerDied();
        void sendPluginList(const PluginList& list);

        bool isRunning() const;
        // In a game with at least one other player: the host has a player who said hello, a player who joined was
        // welcomed by the host
        bool isConnected() const;
        // Our number in the game: HOST_PLAYER for the host, the host's choice for a player who joined (once welcomed)
        PlayerId self() const;
        // How many other players are in the game with us
        std::size_t otherPlayers() const;

    private:
        void sendToOthers(const Packet& packet, std::uint8_t channel, bool reliable);
        void sendReliable(const Packet& packet);

        struct Impl;
        std::unique_ptr<Impl> _impl;
    };
}
