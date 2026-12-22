#include "net/Session.h"

#include <chrono>
#include <enet/enet.h>

namespace fo4vrmp::net
{
    namespace
    {
        constexpr std::uint8_t RELIABLE_CHANNEL = 0; // Hello, Bye, what happened to actors
        constexpr std::uint8_t POSE_CHANNEL = 1; // poses: unreliable and sequenced, so a late one is dropped
        constexpr std::uint8_t ACTORS_CHANNEL = 2; // the host's actor states: unreliable and sequenced, as poses
        constexpr std::uint8_t HELD_CHANNEL = 3; // what the player holds by hand: unreliable and sequenced, as poses
        constexpr std::size_t CHANNEL_COUNT = 4;
        constexpr std::uint32_t PEER_TIMEOUT_MS = 60000;
        constexpr auto RECONNECT_INTERVAL = std::chrono::seconds(3);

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

        void send(ENetPeer* peer, std::uint8_t channel, const Packet& packet, std::uint32_t flags)
        {
            const auto bytes = encode(packet);
            ENetPacket* p = enet_packet_create(bytes.data(), bytes.size(), flags);
            if (enet_peer_send(peer, channel, p) != 0) {
                enet_packet_destroy(p);
            }
        }
    }

    struct Session::Impl
    {
        Config config;
        ENetHost* host = nullptr;
        ENetPeer* peer = nullptr; // the other player's link, once it is up
        bool helloReceived = false;
        bool versionMismatch = false; // a Join stops retrying a host that runs another version
        std::chrono::steady_clock::time_point nextConnectAttempt{};

        void connect()
        {
            ENetAddress address{};
            if (enet_address_set_host(&address, config.address.c_str()) != 0) {
                return;
            }
            address.port = config.port;
            peer = enet_host_connect(host, &address, CHANNEL_COUNT, 0);
            nextConnectAttempt = std::chrono::steady_clock::now() + RECONNECT_INTERVAL;
        }

        void dropPeer(std::vector<Event>& events, std::string reason)
        {
            const bool wasConnected = helloReceived;
            peer = nullptr;
            helloReceived = false;
            if (wasConnected) {
                events.push_back(Disconnected{ std::move(reason) });
            }
        }

        void handlePacket(ENetPeer* from, const ENetPacket* packet, std::vector<Event>& events)
        {
            const auto decoded = decode({ packet->data, packet->dataLength });
            if (!decoded || from != peer) {
                return;
            }
            if (const auto* hello = std::get_if<Hello>(&*decoded)) {
                if (hello->protocolVersion != PROTOCOL_VERSION) {
                    events.push_back(VersionMismatch{ hello->protocolVersion });
                    versionMismatch = true;
                    enet_peer_disconnect(from, 0);
                    return;
                }
                if (!helloReceived) {
                    helloReceived = true;
                    events.push_back(Connected{ hello->name });
                }
            } else if (const auto* pose = std::get_if<PoseFrame>(&*decoded)) {
                if (helloReceived) {
                    events.push_back(PoseReceived{ *pose });
                }
            } else if (std::holds_alternative<Bye>(*decoded)) {
                enet_peer_disconnect(from, 0);
                dropPeer(events, "the other player left");
            } else if (helloReceived) {
                // the actor and world packets: handed on as they are
                std::visit(
                    [&events]<typename T>(const T& p) {
                        if constexpr (std::is_constructible_v<Event, T> && !std::is_same_v<T, Hello> && !std::is_same_v<T, PoseFrame>) {
                            events.push_back(p);
                        }
                    },
                    *decoded);
            }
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
        _impl->versionMismatch = false;
        if (config.mode == Mode::Host) {
            ENetAddress address{};
            address.host = ENET_HOST_ANY;
            address.port = config.port;
            _impl->host = enet_host_create(&address, 1, CHANNEL_COUNT, 0, 0);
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
        if (_impl->peer) {
            send(_impl->peer, RELIABLE_CHANNEL, Bye{}, ENET_PACKET_FLAG_RELIABLE);
            enet_peer_disconnect_later(_impl->peer, 0);
            enet_host_flush(_impl->host);
        }
        enet_host_destroy(_impl->host);
        _impl->host = nullptr;
        _impl->peer = nullptr;
        _impl->helloReceived = false;
        releaseEnet();
    }

    auto Session::poll() -> std::vector<Event>
    {
        std::vector<Event> events;
        if (!_impl->host) {
            return events;
        }

        ENetEvent event;
        while (_impl->host && enet_host_service(_impl->host, &event, 0) > 0) {
            switch (event.type) {
            case ENET_EVENT_TYPE_CONNECT:
                if (_impl->peer && _impl->peer != event.peer) {
                    enet_peer_disconnect(event.peer, 0); // a host takes one player
                    break;
                }
                _impl->peer = event.peer;
                // the game doesn't run the mod during a loading screen, so the link goes unserviced for as long as one
                // lasts: a peer is dropped only after PEER_TIMEOUT_MS of silence. A player who quits says Bye.
                enet_peer_timeout(event.peer, 0, PEER_TIMEOUT_MS, PEER_TIMEOUT_MS);
                send(event.peer, RELIABLE_CHANNEL, Hello{ PROTOCOL_VERSION, _impl->config.name }, ENET_PACKET_FLAG_RELIABLE);
                break;
            case ENET_EVENT_TYPE_RECEIVE:
                _impl->handlePacket(event.peer, event.packet, events);
                enet_packet_destroy(event.packet);
                break;
            case ENET_EVENT_TYPE_DISCONNECT:
                if (event.peer == _impl->peer) {
                    _impl->dropPeer(events, "the link to the other player was lost");
                }
                break;
            default:
                break;
            }
        }

        if (_impl->config.mode == Mode::Join && !_impl->peer && !_impl->versionMismatch && std::chrono::steady_clock::now() >= _impl->nextConnectAttempt) {
            _impl->connect();
        }
        return events;
    }

    void Session::sendPose(const PoseFrame& frame)
    {
        if (isConnected()) {
            send(_impl->peer, POSE_CHANNEL, frame, 0);
        }
    }

    void Session::sendReliable(const Packet& packet)
    {
        if (isConnected()) {
            send(_impl->peer, RELIABLE_CHANNEL, packet, ENET_PACKET_FLAG_RELIABLE);
        }
    }

    void Session::sendActorStates(const ActorStates& states)
    {
        if (isConnected()) {
            send(_impl->peer, ACTORS_CHANNEL, states, 0);
        }
    }

    void Session::sendActorSpawned(const ActorSpawned& spawned)
    {
        sendReliable(spawned);
    }

    void Session::sendPlayerDamage(const PlayerDamage& damage)
    {
        sendReliable(damage);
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
        if (isConnected()) {
            send(_impl->peer, HELD_CHANNEL, held, 0);
        }
    }

    void Session::sendObjectHit(const ObjectHit& hit)
    {
        sendReliable(hit);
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
        return _impl->peer && _impl->helloReceived;
    }
}
