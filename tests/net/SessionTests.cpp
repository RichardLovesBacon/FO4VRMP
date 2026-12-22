#include <chrono>
#include <functional>
#include <thread>

#include "TestHelpers.h"
#include "net/Session.h"

using namespace fo4vrmp::net;
using namespace fo4vrmp::net::test;

// Real ENet links over this machine's loopback, on a port unlikely to be in use

namespace
{
    constexpr std::uint16_t TEST_PORT = 47960;

    // Polls both sessions until `done` is true, for up to 3 seconds; returns whether it got there
    bool pumpUntil(Session& a, Session& b, std::vector<Session::Event>& aEvents, std::vector<Session::Event>& bEvents, const std::function<bool()>& done)
    {
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(3);
        while (std::chrono::steady_clock::now() < deadline) {
            for (auto& e : a.poll()) {
                aEvents.push_back(std::move(e));
            }
            for (auto& e : b.poll()) {
                bEvents.push_back(std::move(e));
            }
            if (done()) {
                return true;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
        return false;
    }

    template <typename T>
    const T* find(const std::vector<Session::Event>& events)
    {
        for (const auto& e : events) {
            if (const auto* t = std::get_if<T>(&e)) {
                return t;
            }
        }
        return nullptr;
    }
}

TEST_CASE("Session: host and join link up, trade names and poses, and see the other leave")
{
    Session host;
    Session join;
    std::string error;
    REQUIRE(host.start({ .mode = Session::Mode::Host, .port = TEST_PORT, .name = "Hosty" }, error));
    REQUIRE(join.start({ .mode = Session::Mode::Join, .address = "127.0.0.1", .port = TEST_PORT, .name = "Joiny" }, error));

    std::vector<Session::Event> hostEvents;
    std::vector<Session::Event> joinEvents;
    REQUIRE(pumpUntil(host, join, hostEvents, joinEvents, [&] {
        return host.isConnected() && join.isConnected();
    }));
    REQUIRE(find<Session::Connected>(hostEvents)->name == "Joiny");
    REQUIRE(find<Session::Connected>(joinEvents)->name == "Hosty");

    const PoseFrame sent = poseAt(1, 1234, 42.0f, 0x3C);
    join.sendPose(sent);
    REQUIRE(pumpUntil(host, join, hostEvents, joinEvents, [&] {
        return find<Session::PoseReceived>(hostEvents) != nullptr;
    }));
    REQUIRE(find<Session::PoseReceived>(hostEvents)->frame == sent);

    const ActorDamage damage{ { "Fallout4.esm", 0x1234 }, 25.0f };
    const ActorKilled killed{ { "Fallout4.esm", 0x1234 } };
    host.sendActorDamage(damage);
    host.sendActorKilled(killed);
    REQUIRE(pumpUntil(host, join, hostEvents, joinEvents, [&] {
        return find<ActorKilled>(joinEvents) != nullptr;
    }));
    REQUIRE(find<ActorDamage>(joinEvents) != nullptr);
    REQUIRE(*find<ActorDamage>(joinEvents) == damage);
    REQUIRE(*find<ActorKilled>(joinEvents) == killed);

    const RefPickedUp picked{ { "Fallout4.esm", 0x22 } };
    const ContainerItems items{ { "Fallout4.esm", 0x33 }, { "Fallout4.esm", 0x0F }, -10 };
    const RefActivated door{ { "Fallout4.esm", 0x44 } };
    const RefUnlocked unlocked{ { "Fallout4.esm", 0x55 } };
    join.sendWorld(picked);
    join.sendWorld(items);
    join.sendWorld(door);
    join.sendWorld(unlocked);
    REQUIRE(pumpUntil(host, join, hostEvents, joinEvents, [&] {
        return find<RefUnlocked>(hostEvents) != nullptr;
    }));
    REQUIRE(*find<RefPickedUp>(hostEvents) == picked);
    REQUIRE(*find<ContainerItems>(hostEvents) == items);
    REQUIRE(*find<RefActivated>(hostEvents) == door);
    REQUIRE(*find<RefUnlocked>(hostEvents) == unlocked);

    const ActorStates states{ 99, 0x3C, { { { "Fallout4.esm", 0x66 }, { 1.0f, 2.0f, 3.0f }, 0.25f, 120.0f, ActorState::WEAPON_DRAWN } } };
    const ActorSpawned spawned{ 0xFF000123, { "Fallout4.esm", 0x77 }, { 4.0f, 5.0f, 6.0f }, 1.0f };
    host.sendActorStates(states);
    host.sendActorSpawned(spawned);
    host.sendPlayerDamage({ 7.5f });
    REQUIRE(pumpUntil(host, join, hostEvents, joinEvents, [&] {
        return find<ActorStates>(joinEvents) != nullptr && find<PlayerDamage>(joinEvents) != nullptr;
    }));
    REQUIRE(*find<ActorStates>(joinEvents) == states);
    REQUIRE(*find<ActorSpawned>(joinEvents) == spawned);
    REQUIRE(*find<PlayerDamage>(joinEvents) == PlayerDamage{ 7.5f });

    const BuildPlaced placed{ { std::string(BUILT_BY_SENDER), 0xFF000900 }, { "Fallout4.esm", 0x1234 }, { 1.0f, 2.0f, 3.0f }, { 0.0f, 0.0f, 0.5f } };
    const BuildMoved moved{ { std::string(BUILT_BY_RECEIVER), 0xFF000901 }, { 4.0f, 5.0f, 6.0f }, { 0.0f, 0.0f, 1.0f } };
    const BuildRemoved removed{ { "Fallout4.esm", 0x4321 } };
    join.sendBuild(placed);
    join.sendBuild(moved);
    join.sendBuild(removed);
    const RefMoved byHand{ { "Fallout4.esm", 0x0001F2A3 }, { 7.0f, 8.0f, 9.0f }, { 0.0f, 0.5f, 0.0f } };
    join.sendRefMoved(byHand);
    const HeldObjects held{ std::nullopt, HeldObject{ { "Fallout4.esm", 0x0001F2A3 }, { 1.0f, 2.0f, 3.0f }, { 0.0f, 0.0f, 0.25f } } };
    join.sendHeldObjects(held);
    REQUIRE(pumpUntil(host, join, hostEvents, joinEvents, [&] {
        return find<BuildRemoved>(hostEvents) != nullptr && find<RefMoved>(hostEvents) != nullptr && find<HeldObjects>(hostEvents) != nullptr;
    }));
    REQUIRE(*find<RefMoved>(hostEvents) == byHand);
    REQUIRE(*find<HeldObjects>(hostEvents) == held);
    REQUIRE(*find<BuildPlaced>(hostEvents) == placed);
    REQUIRE(*find<BuildMoved>(hostEvents) == moved);
    REQUIRE(*find<BuildRemoved>(hostEvents) == removed);

    const PlayerGear gear{ { { "Fallout4.esm", 0x1EED7 } }, true };
    host.sendPlayerGear(gear);
    host.sendPlayerFired({ 2, FormRef{ "Fallout4.esm", 0x00123456 } });
    REQUIRE(pumpUntil(host, join, hostEvents, joinEvents, [&] {
        return find<PlayerFired>(joinEvents) != nullptr;
    }));
    REQUIRE(*find<PlayerGear>(joinEvents) == gear);
    REQUIRE(*find<PlayerFired>(joinEvents) == PlayerFired{ 2, FormRef{ "Fallout4.esm", 0x00123456 } });

    const ItemDropped dropped{ { std::string(BUILT_BY_SENDER), 0xFF000ABC }, { "Fallout4.esm", 0x59B02 }, 3, { 1.0f, 2.0f, 3.0f } };
    const WorldClock clock{ 13.5f, FormRef{ "Fallout4.esm", 0x1F0EA } };
    const ObjectHit hit{ { "Fallout4.esm", 0x0001F2A3 }, 18.5f };
    host.sendItemDropped(dropped);
    host.sendWorldClock(clock);
    host.sendObjectHit(hit);
    REQUIRE(pumpUntil(host, join, hostEvents, joinEvents, [&] {
        return find<WorldClock>(joinEvents) != nullptr && find<ObjectHit>(joinEvents) != nullptr;
    }));
    REQUIRE(*find<ObjectHit>(joinEvents) == hit);
    REQUIRE(*find<ItemDropped>(joinEvents) == dropped);
    REQUIRE(*find<WorldClock>(joinEvents) == clock);

    const PlayerTalking talking{ FormRef{ "Fallout4.esm", 0x2F1E } };
    join.sendPlayerTalking(talking);
    REQUIRE(pumpUntil(host, join, hostEvents, joinEvents, [&] {
        return find<PlayerTalking>(hostEvents) != nullptr;
    }));
    REQUIRE(*find<PlayerTalking>(hostEvents) == talking);

    join.stop();
    REQUIRE_FALSE(join.isRunning());
    REQUIRE(pumpUntil(host, join, hostEvents, joinEvents, [&] {
        return find<Session::Disconnected>(hostEvents) != nullptr;
    }));
    REQUIRE_FALSE(host.isConnected());
}

TEST_CASE("Session: two hosts can't share a port")
{
    Session first;
    Session second;
    std::string error;
    REQUIRE(first.start({ .mode = Session::Mode::Host, .port = TEST_PORT + 1 }, error));
    REQUIRE_FALSE(second.start({ .mode = Session::Mode::Host, .port = TEST_PORT + 1 }, error));
    REQUIRE_FALSE(error.empty());
}

TEST_CASE("Session: sending while not linked does nothing")
{
    Session session;
    session.sendPose(poseAt(0, 0, 0.0f));
    REQUIRE(session.poll().empty());
    REQUIRE_FALSE(session.isConnected());
}
