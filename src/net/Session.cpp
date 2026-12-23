#include "net/Session.h"

#include <array>
#include <chrono>
#include <enet/enet.h>
#include <map>

namespace fo4vrmp::net
{
    namespace
    {
        constexpr std::uint8_t RELIABLE_CHANNEL = 0; // Hello, Bye, what happened to actors and the world
        constexpr std::uint8_t POSE_CHANNEL = 1; // poses: unreliable and sequenced, so a late one is dropped
        constexpr std::uint8_t ACTORS_CHANNEL = 2; // the host's actor states: unreliable and sequenced, as poses
        constexpr std::uint8_t HELD_CHANNEL = 3; // what the player holds by hand: unreliable and sequenced, as poses
        constexpr std::size_t CHANNEL_COUNT = 4;
        constexpr std::uint32_t PEER_TIMEOUT_MS = 60000;
        constexpr auto RECONNECT_INTERVAL = std::chrono::seconds(3);

        // why the host turned a player away, as the data of its disconnect
        constexpr std::uint32_t REFUSED_FULL = 1;
        constexpr std::uint32_t REFUSED_NAME = 2;
        // the player joined again from another game (as after a crash, before the old link timed out): the old link goes
        constexpr std::uint32_t REPLACED = 3;

        // enet_initialize is process-wide: count the sessions using it
        int g_enetUsers = 0;

        bool acquireEnet()
        {
            if (g_enetUsers == 0 && enet_initialize() != 0) {
                return false;
            }
            ++g_enetUsers;
            return true;
        }

        void releaseEnet()
        {
            if (--g_enetUsers == 0) {
                enet_deinitialize();
            }
        }

        void sendBytes(ENetPeer* peer, std::uint8_t channel, std::span<const std::uint8_t> bytes, bool reliable)
        {
            ENetPacket* p = enet_packet_create(bytes.data(), bytes.size(), reliable ? ENET_PACKET_FLAG_RELIABLE : 0);
            if (enet_peer_send(peer, channel, p) != 0) {
                enet_packet_destroy(p);
            }
        }

        // The packets that only the host sends, about who is in the game: never relayed, never taken from a player
        bool isControl(const Packet& packet)
        {
            return std::holds_alternative<Hello>(packet) || std::holds_alternative<Bye>(packet) || std::holds_alternative<Welcome>(packet) ||
                   std::holds_alternative<PlayerJoined>(packet) || std::holds_alternative<PlayerLeft>(packet);
        }

        // A game packet as the event it makes
        void pushPacket(std::vector<Session::Received>& events, const PlayerId from, const Packet& packet)
        {
            if (const auto* pose = std::get_if<PoseFrame>(&packet)) {
                events.push_back({ from, Session::PoseReceived{ *pose } });
                return;
            }
            std::visit(
                [&]<typename T>(const T& p) {
                    if constexpr (std::is_constructible_v<Session::Event, T> && !std::is_same_v<T, PoseFrame>) {
                        events.push_back({ from, Session::Event{ p } });
                    }
                },
                packet);
        }
    }

    struct Session::Impl
    {
        // a player linked to us: for the host, each player who joined, by number; for a player who joins, the host
        struct Player
        {
            ENetPeer* peer = nullptr;
            bool hello = false; // said hello with our version
            std::string name;
        };

        Config config;
        ENetHost* host = nullptr;
        std::array<Player, MAX_PLAYERS> players{}; // the host: by number (0, the host itself, unused)

        // a player who joins: the link to the host, our number once welcomed, and the other players there
        Player server;
        bool welcomed = false;
        PlayerId self = HOST_PLAYER;
        std::map<PlayerId, std::string> others;
        bool stopRetrying = false; // turned away, or the host runs another version
        std::chrono::steady_clock::time_point nextConnectAttempt{};

        bool isHost() const
        {
            return config.mode == Mode::Host;
        }

        void connect()
        {
            ENetAddress address{};
            if (enet_address_set_host(&address, config.address.c_str()) != 0) {
                return;
            }
            address.port = config.port;
            server = {};
            server.peer = enet_host_connect(host, &address, CHANNEL_COUNT, 0);
            nextConnectAttempt = std::chrono::steady_clock::now() + RECONNECT_INTERVAL;
        }

        void sendControl(ENetPeer* peer, const Packet& packet)
        {
            sendBytes(peer, RELIABLE_CHANNEL, encode(packet, self), true);
        }

        // ---- host

        void onConnect(ENetPeer* peer, std::vector<Received>&)
        {
            // the game doesn't run the mod during a loading screen, so the link goes unserviced for as long as one
            // lasts: a peer is dropped only after PEER_TIMEOUT_MS of silence. A player who quits says Bye.
            enet_peer_timeout(peer, 0, PEER_TIMEOUT_MS, PEER_TIMEOUT_MS);
            if (!isHost()) {
                server.peer = peer;
                sendControl(peer, Hello{ PROTOCOL_VERSION, config.name });
                return;
            }
            for (PlayerId id = 1; id < MAX_PLAYERS; ++id) {
                if (!players[id].peer) {
                    players[id] = { peer, false, {} };
                    peer->data = reinterpret_cast<void*>(static_cast<std::uintptr_t>(id)); // NOLINT(performance-no-int-to-ptr)
                    sendControl(peer, Hello{ PROTOCOL_VERSION, config.name });
                    return;
                }
            }
            enet_peer_disconnect(peer, REFUSED_FULL);
        }

        PlayerId idOf(const ENetPeer* peer) const
        {
            const auto id = static_cast<PlayerId>(reinterpret_cast<std::uintptr_t>(peer->data));
            return id < MAX_PLAYERS && players[id].peer == peer ? id : HOST_PLAYER;
        }

        // A player the host has is gone: the others hear they left
        void dropPlayer(const PlayerId id, std::vector<Received>& events, std::string reason)
        {
            auto& player = players[id];
            const bool wasIn = player.hello;
            player = {};
            if (!wasIn) {
                return;
            }
            events.push_back({ id, Disconnected{ std::move(reason) } });
            for (PlayerId other = 1; other < MAX_PLAYERS; ++other) {
                if (players[other].peer && players[other].hello) {
                    sendControl(players[other].peer, PlayerLeft{ id });
                }
            }
        }

        void hostReceive(ENetPeer* from, const ENetPacket* packet, std::uint8_t channel, std::vector<Received>& events)
        {
            const PlayerId id = idOf(from);
            if (id == HOST_PLAYER) {
                return;
            }
            auto& player = players[id];
            const std::span<const std::uint8_t> bytes{ packet->data, packet->dataLength };
            const auto decoded = decode(bytes);
            if (!decoded) {
                return;
            }
            if (const auto* hello = std::get_if<Hello>(&*decoded)) {
                if (hello->protocolVersion != PROTOCOL_VERSION) {
                    events.push_back({ id, VersionMismatch{ hello->protocolVersion } });
                    enet_peer_disconnect(from, 0);
                    return;
                }
                if (player.hello) {
                    return;
                }
                if (hello->name == config.name) {
                    enet_peer_disconnect(from, REFUSED_NAME);
                    return;
                }
                // a player of that name already in: the same one, back after their game crashed or reloaded, whose old
                // link hasn't timed out yet. The old link goes, and its game, if it still runs, stops coming back.
                for (PlayerId other = 1; other < MAX_PLAYERS; ++other) {
                    if (other != id && players[other].hello && players[other].name == hello->name) {
                        enet_peer_disconnect(players[other].peer, REPLACED);
                        dropPlayer(other, events, "joined again");
                    }
                }
                player.hello = true;
                player.name = hello->name;
                sendControl(from, Welcome{ id });
                for (PlayerId other = 1; other < MAX_PLAYERS; ++other) {
                    if (other != id && players[other].peer && players[other].hello) {
                        sendControl(from, PlayerJoined{ other, players[other].name });
                        sendControl(players[other].peer, PlayerJoined{ id, player.name });
                    }
                }
                events.push_back({ id, Connected{ player.name } });
                return;
            }
            if (!player.hello) {
                return;
            }
            if (std::holds_alternative<Bye>(*decoded)) {
                enet_peer_disconnect(from, 0);
                dropPlayer(id, events, "left the game");
                return;
            }
            if (isControl(*decoded)) {
                return;
            }
            // passed on to the other players, marked as theirs
            std::vector<std::uint8_t> relayed(bytes.begin(), bytes.end());
            setSender(relayed, id);
            const bool reliable = (packet->flags & ENET_PACKET_FLAG_RELIABLE) != 0;
            for (PlayerId other = 1; other < MAX_PLAYERS; ++other) {
                if (other != id && players[other].peer && players[other].hello) {
                    sendBytes(players[other].peer, channel, relayed, reliable);
                }
            }
            pushPacket(events, id, *decoded);
        }

        // ---- a player who joins

        // The link to the host is gone, and with it every other player
        void dropServer(std::vector<Received>& events, const std::string& reason)
        {
            if (welcomed) {
                for (const auto& [id, name] : others) {
                    events.push_back({ id, Disconnected{ reason } });
                }
                events.push_back({ HOST_PLAYER, Disconnected{ reason } });
            }
            server = {};
            welcomed = false;
            self = HOST_PLAYER;
            others.clear();
        }

        void joinReceive(ENetPeer* from, const ENetPacket* packet, std::vector<Received>& events)
        {
            const std::span<const std::uint8_t> bytes{ packet->data, packet->dataLength };
            const auto decoded = decode(bytes);
            if (!decoded || from != server.peer) {
                return;
            }
            if (const auto* hello = std::get_if<Hello>(&*decoded)) {
                if (hello->protocolVersion != PROTOCOL_VERSION) {
                    events.push_back({ HOST_PLAYER, VersionMismatch{ hello->protocolVersion } });
                    stopRetrying = true;
                    enet_peer_disconnect(from, 0);
                    return;
                }
                server.hello = true;
                server.name = hello->name;
                return;
            }
            if (!server.hello) {
                return;
            }
            if (const auto* welcome = std::get_if<Welcome>(&*decoded)) {
                if (!welcomed) {
                    welcomed = true;
                    self = welcome->you;
                    events.push_back({ HOST_PLAYER, Connected{ server.name } });
                }
                return;
            }
            if (!welcomed) {
                return;
            }
            if (const auto* joined = std::get_if<PlayerJoined>(&*decoded)) {
                if (joined->player != HOST_PLAYER && joined->player != self && !others.contains(joined->player)) {
                    others[joined->player] = joined->name;
                    events.push_back({ joined->player, Connected{ joined->name } });
                }
                return;
            }
            if (const auto* left = std::get_if<PlayerLeft>(&*decoded)) {
                if (others.erase(left->player) > 0) {
                    events.push_back({ left->player, Disconnected{ "left the game" } });
                }
                return;
            }
            if (std::holds_alternative<Bye>(*decoded)) {
                enet_peer_disconnect(from, 0);
                dropServer(events, "the host left");
                return;
            }
            const auto sender = senderOf(bytes);
            if (!sender || *sender == self || (*sender != HOST_PLAYER && !others.contains(*sender))) {
                return;
            }
            pushPacket(events, *sender, *decoded);
        }

        void joinDisconnect(const ENetEvent& event, std::vector<Received>& events)
        {
            if (event.peer != server.peer) {
                return;
            }
            if (event.data == REFUSED_FULL || event.data == REFUSED_NAME || event.data == REPLACED) {
                stopRetrying = true;
                const char* full = "the game is full";
                const char* replaced = "you joined again from another game";
                events.push_back({ HOST_PLAYER,
                    Refused{ event.data == REFUSED_FULL ? full
                             : event.data == REPLACED   ? replaced
                                                        : "the host has your name, '" + config.name + "': choose another" } });
            }
            dropServer(events, "the link to the host was lost");
        }
    };

    Session::Session()
        : _impl(std::make_unique<Impl>())
    {}

    Session::~Session()
    {
        stop();
    }

    bool Session::start(const Config& config, std::string& error)
    {
        stop();
        if (!acquireEnet()) {
            error = "ENet failed to start";
            return false;
        }

        _impl->config = config;
        _impl->stopRetrying = false;
        if (config.mode == Mode::Host) {
            ENetAddress address{};
            address.host = ENET_HOST_ANY;
            address.port = config.port;
            // one more than the game takes, so the one too many hears it is full
            _impl->host = enet_host_create(&address, MAX_PLAYERS, CHANNEL_COUNT, 0, 0);
            if (!_impl->host) {
                error = "can't listen on port " + std::to_string(config.port) + ": is another program using it?";
            }
        } else {
            _impl->host = enet_host_create(nullptr, 1, CHANNEL_COUNT, 0, 0);
            if (!_impl->host) {
                error = "can't open a network socket";
            } else {
                _impl->connect();
            }
        }

        if (!_impl->host) {
            releaseEnet();
            return false;
        }
        return true;
    }

    void Session::stop()
    {
        if (!_impl->host) {
            return;
        }
        const auto bye = encode(Bye{}, _impl->self);
        for (auto* player : { &_impl->server, &_impl->players[1], &_impl->players[2], &_impl->players[3] }) {
            if (player->peer) {
                sendBytes(player->peer, RELIABLE_CHANNEL, bye, true);
                enet_peer_disconnect_later(player->peer, 0);
            }
        }
        enet_host_flush(_impl->host);
        enet_host_destroy(_impl->host);
        _impl->host = nullptr;
        _impl->players = {};
        _impl->server = {};
        _impl->welcomed = false;
        _impl->self = HOST_PLAYER;
        _impl->others.clear();
        releaseEnet();
    }

    auto Session::poll() -> std::vector<Received>
    {
        std::vector<Received> events;
        if (!_impl->host) {
            return events;
        }

        ENetEvent event;
        while (_impl->host && enet_host_service(_impl->host, &event, 0) > 0) {
            switch (event.type) {
            case ENET_EVENT_TYPE_CONNECT:
                _impl->onConnect(event.peer, events);
                break;
            case ENET_EVENT_TYPE_RECEIVE:
                if (_impl->isHost()) {
                    _impl->hostReceive(event.peer, event.packet, event.channelID, events);
                } else {
                    _impl->joinReceive(event.peer, event.packet, events);
                }
                enet_packet_destroy(event.packet);
                break;
            case ENET_EVENT_TYPE_DISCONNECT:
                if (_impl->isHost()) {
                    if (const auto id = _impl->idOf(event.peer); id != HOST_PLAYER) {
                        _impl->dropPlayer(id, events, "the link to them was lost");
                    }
                } else {
                    _impl->joinDisconnect(event, events);
                }
                break;
            default:
                break;
            }
        }

        if (!_impl->isHost() && !_impl->server.peer && !_impl->stopRetrying && std::chrono::steady_clock::now() >= _impl->nextConnectAttempt) {
            _impl->connect();
        }
        return events;
    }

    void Session::sendToOthers(const Packet& packet, const std::uint8_t channel, const bool reliable)
    {
        if (!isConnected()) {
            return;
        }
        const auto bytes = encode(packet, _impl->self);
        if (!_impl->isHost()) {
            sendBytes(_impl->server.peer, channel, bytes, reliable);
            return;
        }
        for (PlayerId id = 1; id < MAX_PLAYERS; ++id) {
            const auto& player = _impl->players[id];
            if (player.peer && player.hello) {
                sendBytes(player.peer, channel, bytes, reliable);
            }
        }
    }

    void Session::sendPose(const PoseFrame& frame)
    {
        sendToOthers(frame, POSE_CHANNEL, false);
    }

    void Session::sendReliable(const Packet& packet)
    {
        sendToOthers(packet, RELIABLE_CHANNEL, true);
    }

    void Session::sendActorStates(const ActorStates& states)
    {
        sendToOthers(states, ACTORS_CHANNEL, false);
    }

    void Session::sendActorSpawned(const ActorSpawned& spawned)
    {
        sendReliable(spawned);
    }

    void Session::sendPlayerDamage(const PlayerId to, const PlayerDamage& damage)
    {
        if (_impl->config.mode != Mode::Host) {
            return;
        }
        const auto& player = _impl->players[to < MAX_PLAYERS ? to : 0];
        if (to != HOST_PLAYER && to < MAX_PLAYERS && player.peer && player.hello) {
            sendBytes(player.peer, RELIABLE_CHANNEL, encode(damage, HOST_PLAYER), true);
        }
    }

    void Session::sendBuild(const BuildPlaced& placed)
    {
        sendReliable(placed);
    }

    void Session::sendBuild(const BuildMoved& moved)
    {
        sendReliable(moved);
    }

    void Session::sendBuild(const BuildRemoved& removed)
    {
        sendReliable(removed);
    }

    void Session::sendPlayerGear(const PlayerGear& gear)
    {
        sendReliable(gear);
    }

    void Session::sendPlayerFired(const PlayerFired& fired)
    {
        sendReliable(fired);
    }

    void Session::sendItemDropped(const ItemDropped& dropped)
    {
        sendReliable(dropped);
    }

    void Session::sendWorldClock(const WorldClock& clock)
    {
        sendReliable(clock);
    }

    void Session::sendPlayerTalking(const PlayerTalking& talking)
    {
        sendReliable(talking);
    }

    void Session::sendRefMoved(const RefMoved& moved)
    {
        sendReliable(moved);
    }

    void Session::sendHeldObjects(const HeldObjects& held)
    {
        sendToOthers(held, HELD_CHANNEL, false);
    }

    void Session::sendObjectHit(const ObjectHit& hit)
    {
        sendReliable(hit);
    }

    void Session::sendPlayerXP(const PlayerXP& xp)
    {
        sendReliable(xp);
    }

    void Session::sendQuestStage(const QuestStage& stage)
    {
        sendReliable(stage);
    }

    void Session::sendPlayerDied()
    {
        sendReliable(PlayerDied{});
    }

    void Session::sendPluginList(const PluginList& list)
    {
        sendReliable(list);
    }

    void Session::sendActorDamage(const ActorDamage& damage)
    {
        sendReliable(damage);
    }

    void Session::sendActorKilled(const ActorKilled& killed)
    {
        sendReliable(killed);
    }

    void Session::sendWorld(const RefPickedUp& picked)
    {
        sendReliable(picked);
    }

    void Session::sendWorld(const ContainerItems& items)
    {
        sendReliable(items);
    }

    void Session::sendWorld(const RefActivated& activated)
    {
        sendReliable(activated);
    }

    void Session::sendWorld(const RefUnlocked& unlocked)
    {
        sendReliable(unlocked);
    }

    bool Session::isRunning() const
    {
        return _impl->host != nullptr;
    }

    bool Session::isConnected() const
    {
        return otherPlayers() > 0;
    }

    PlayerId Session::self() const
    {
        return _impl->self;
    }

    std::size_t Session::otherPlayers() const
    {
        if (!_impl->isHost()) {
            return _impl->welcomed ? 1 + _impl->others.size() : 0;
        }
        std::size_t count = 0;
        for (PlayerId id = 1; id < MAX_PLAYERS; ++id) {
            count += _impl->players[id].peer && _impl->players[id].hello ? 1 : 0;
        }
        return count;
    }
}
