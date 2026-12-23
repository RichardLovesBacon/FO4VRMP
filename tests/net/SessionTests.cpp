#include <chrono>
#include <functional>
#include <memory>
#include <optional>
#include <thread>

#include "TestHelpers.h"
#include "net/Session.h"

using namespace fo4vrmp::net;
using namespace fo4vrmp::net::test;

// Real ENet links over this machine's loopback, on a port unlikely to be in use

namespace
{
    constexpr std::uint16_t TEST_PORT = 47960;

    using Events = std::vector<Session::Received>;

    // Polls each session until `done` is true, for up to 3 seconds; returns whether it got there
    bool pumpAll(const std::vector<std::pair<Session*, Events*>>& sessions, const std::function<bool()>& done)
    {
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(3);
        while (std::chrono::steady_clock::now() < deadline) {
            for (const auto& [session, events] : sessions) {
                for (auto& e : session->poll()) {
                    events->push_back(std::move(e));
                }
            }
            if (done()) {
                return true;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
        return false;
    }

    bool pumpUntil(Session& a, Session& b, Events& aEvents, Events& bEvents, const std::function<bool()>& done)
    {
        return pumpAll({ { &a, &aEvents }, { &b, &bEvents } }, done);
    }

    // The first event of type T, from `from` when given
    template <typename T>
    const T* find(const Events& events, std::optional<PlayerId> from = std::nullopt)
    {
        for (const auto& e : events) {
            if (const auto* t = std::get_if<T>(&e.event); t && (!from || e.from == *from)) {
                return t;
            }
        }
        return nullptr;
    }

    template <typename T>
    std::size_t count(const Events& events)
    {
        std::size_t n = 0;
        for (const auto& e : events) {
            n += std::holds_alternative<T>(e.event) ? 1 : 0;
        }
        return n;
    }
}

TEST_CASE("Session: host and join link up, trade names and poses, and see the other leave")
{
    Session host;
    Session join;
    std::string error;
    REQUIRE(host.start({ .mode = Session::Mode::Host, .port = TEST_PORT, .name = "Hosty" }, error));
    REQUIRE(join.start({ .mode = Session::Mode::Join, .address = "127.0.0.1", .port = TEST_PORT, .name = "Joiny" }, error));

    Events hostEvents;
    Events joinEvents;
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
    host.sendPlayerDamage(join.self(), { 7.5f });
    REQUIRE(pumpUntil(host, join, hostEvents, joinEvents, [&] {
        return find<ActorStates>(joinEvents) != nullptr && find<PlayerDamage>(joinEvents) != nullptr;
    }));
    REQUIRE(*find<ActorStates>(joinEvents) == states);
    REQUIRE(*find<ActorSpawned>(joinEvents) == spawned);
    REQUIRE(*find<PlayerDamage>(joinEvents) == PlayerDamage{ 7.5f });

    const BuildPlaced placed{ { "#Hosty", 0xFF000900 }, { "Fallout4.esm", 0x1234 }, { 1.0f, 2.0f, 3.0f }, { 0.0f, 0.0f, 0.5f } };
    const BuildMoved moved{ { "#Joiny", 0xFF000901 }, { 4.0f, 5.0f, 6.0f }, { 0.0f, 0.0f, 1.0f } };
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

    const ItemDropped dropped{ { "#Hosty", 0xFF000ABC }, { "Fallout4.esm", 0x59B02 }, 3, { 1.0f, 2.0f, 3.0f } };
    const WorldClock clock{ 13.5f, FormRef{ "Fallout4.esm", 0x1F0EA } };
    const ObjectHit hit{ { "Fallout4.esm", 0x0001F2A3 }, 18.5f };
    host.sendItemDropped(dropped);
    host.sendWorldClock(clock);
    host.sendObjectHit(hit);
    host.sendPlayerXP({ 12 });
    host.sendQuestStage({ { "Fallout4.esm", 0x0001EDAE }, 30 });
    host.sendPlayerDied();
    REQUIRE(pumpUntil(host, join, hostEvents, joinEvents, [&] {
        return find<WorldClock>(joinEvents) != nullptr && find<ObjectHit>(joinEvents) != nullptr && find<PlayerXP>(joinEvents) != nullptr &&
               find<QuestStage>(joinEvents) != nullptr && find<PlayerDied>(joinEvents) != nullptr;
    }));
    REQUIRE(*find<ObjectHit>(joinEvents) == hit);
    REQUIRE(*find<PlayerXP>(joinEvents) == PlayerXP{ 12 });
    REQUIRE(*find<ItemDropped>(joinEvents) == dropped);
    REQUIRE(*find<WorldClock>(joinEvents) == clock);

    const PlayerTalking talking{ FormRef{ "Fallout4.esm", 0x2F1E } };
    join.sendPlayerTalking(talking);
    REQUIRE(pumpUntil(host, join, hostEvents, joinEvents, [&] {
        return find<PlayerTalking>(hostEvents) != nullptr;
    }));
    REQUIRE(*find<PlayerTalking>(hostEvents) == talking);

    host.sendPluginList({ { "Fallout4.esm", "DLCRobot.esm" } });
    REQUIRE(pumpUntil(host, join, hostEvents, joinEvents, [&] {
        return find<PluginList>(joinEvents) != nullptr;
    }));
    REQUIRE(*find<PluginList>(joinEvents) == PluginList{ { "Fallout4.esm", "DLCRobot.esm" } });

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

TEST_CASE("Session: three players: the host relays each one's packets to the others, marked as theirs")
{
    Session host;
    Session a;
    Session b;
    std::string error;
    const auto port = static_cast<std::uint16_t>(TEST_PORT + 2);
    REQUIRE(host.start({ .mode = Session::Mode::Host, .port = port, .name = "Hosty" }, error));
    REQUIRE(a.start({ .mode = Session::Mode::Join, .address = "127.0.0.1", .port = port, .name = "Ay" }, error));
    Events hostEvents;
    Events aEvents;
    Events bEvents;
    const std::vector<std::pair<Session*, Events*>> all{ { &host, &hostEvents }, { &a, &aEvents }, { &b, &bEvents } };
    REQUIRE(pumpAll(all, [&] {
        return a.isConnected();
    }));
    REQUIRE(b.start({ .mode = Session::Mode::Join, .address = "127.0.0.1", .port = port, .name = "Bee" }, error));
    REQUIRE(pumpAll(all, [&] {
        return host.otherPlayers() == 2 && a.otherPlayers() == 2 && b.otherPlayers() == 2;
    }));
    REQUIRE(a.self() != HOST_PLAYER);
    REQUIRE(b.self() != HOST_PLAYER);
    REQUIRE(a.self() != b.self());

    // each hears of the others by name, under their numbers
    REQUIRE(find<Session::Connected>(hostEvents, a.self())->name == "Ay");
    REQUIRE(find<Session::Connected>(hostEvents, b.self())->name == "Bee");
    REQUIRE(find<Session::Connected>(aEvents, HOST_PLAYER)->name == "Hosty");
    REQUIRE(find<Session::Connected>(aEvents, b.self())->name == "Bee");
    REQUIRE(find<Session::Connected>(bEvents, HOST_PLAYER)->name == "Hosty");
    REQUIRE(find<Session::Connected>(bEvents, a.self())->name == "Ay");

    // a player's pose and world packets reach the host and the other player, as theirs
    const PoseFrame aPose = poseAt(1, 100, 1.0f, 0x3C);
    const RefPickedUp picked{ { "Fallout4.esm", 0x22 } };
    a.sendPose(aPose);
    a.sendWorld(picked);
    REQUIRE(pumpAll(all, [&] {
        return find<RefPickedUp>(bEvents) && find<RefPickedUp>(hostEvents) && find<Session::PoseReceived>(bEvents) && find<Session::PoseReceived>(hostEvents);
    }));
    REQUIRE(find<Session::PoseReceived>(bEvents, a.self())->frame == aPose);
    REQUIRE(find<Session::PoseReceived>(hostEvents, a.self())->frame == aPose);
    REQUIRE(*find<RefPickedUp>(bEvents, a.self()) == picked);
    REQUIRE(*find<RefPickedUp>(hostEvents, a.self()) == picked);
    REQUIRE_FALSE(find<RefPickedUp>(aEvents)); // not sent back

    // the host's packets reach both; its damage to one player's character only that player
    const ActorKilled killed{ { "Fallout4.esm", 0x1234 } };
    host.sendActorKilled(killed);
    host.sendPlayerDamage(b.self(), { 3.0f });
    REQUIRE(pumpAll(all, [&] {
        return find<ActorKilled>(aEvents) && find<ActorKilled>(bEvents) && find<PlayerDamage>(bEvents);
    }));
    REQUIRE(*find<ActorKilled>(aEvents, HOST_PLAYER) == killed);
    REQUIRE(*find<PlayerDamage>(bEvents, HOST_PLAYER) == PlayerDamage{ 3.0f });
    REQUIRE_FALSE(find<PlayerDamage>(aEvents));

    // one leaving: the others hear it, and the rest stay linked
    const auto bId = b.self();
    b.stop();
    REQUIRE(pumpAll(all, [&] {
        return find<Session::Disconnected>(aEvents, bId) && find<Session::Disconnected>(hostEvents, bId);
    }));
    REQUIRE(a.isConnected());
    REQUIRE(a.otherPlayers() == 1);
    REQUIRE(host.otherPlayers() == 1);

    // the host leaving takes everyone with it
    host.stop();
    REQUIRE(pumpAll(all, [&] {
        return find<Session::Disconnected>(aEvents, HOST_PLAYER) != nullptr;
    }));
    REQUIRE_FALSE(a.isConnected());
}

TEST_CASE("Session: a player who joins again under their name takes the place of their old link")
{
    Session host;
    Session old;
    Session again;
    std::string error;
    const auto port = static_cast<std::uint16_t>(TEST_PORT + 5);
    REQUIRE(host.start({ .mode = Session::Mode::Host, .port = port, .name = "Hosty" }, error));
    REQUIRE(old.start({ .mode = Session::Mode::Join, .address = "127.0.0.1", .port = port, .name = "SJ" }, error));
    Events hostEvents;
    Events oldEvents;
    Events againEvents;
    const std::vector<std::pair<Session*, Events*>> all{ { &host, &hostEvents }, { &old, &oldEvents }, { &again, &againEvents } };
    REQUIRE(pumpAll(all, [&] {
        return old.isConnected();
    }));
    const auto oldId = old.self();

    // the old game still holds its link, as one that crashed does until it times out
    REQUIRE(again.start({ .mode = Session::Mode::Join, .address = "127.0.0.1", .port = port, .name = "SJ" }, error));
    REQUIRE(pumpAll(all, [&] {
        return again.isConnected() && find<Session::Refused>(oldEvents) != nullptr;
    }));
    REQUIRE(find<Session::Disconnected>(hostEvents, oldId)->reason == "joined again");
    REQUIRE(host.otherPlayers() == 1);
    REQUIRE_FALSE(old.isConnected());

    // the old game doesn't come back to take its place again
    REQUIRE_FALSE(pumpAll(all, [&] {
        return !again.isConnected() || old.isConnected();
    }));
}

TEST_CASE("Session: a player with the host's name is turned away")
{
    Session host;
    Session twin;
    std::string error;
    const auto port = static_cast<std::uint16_t>(TEST_PORT + 3);
    REQUIRE(host.start({ .mode = Session::Mode::Host, .port = port, .name = "Same" }, error));
    REQUIRE(twin.start({ .mode = Session::Mode::Join, .address = "127.0.0.1", .port = port, .name = "Same" }, error));
    Events hostEvents;
    Events twinEvents;
    REQUIRE(pumpUntil(host, twin, hostEvents, twinEvents, [&] {
        return find<Session::Refused>(twinEvents) != nullptr;
    }));
    REQUIRE_FALSE(twin.isConnected());
    REQUIRE_FALSE(host.isConnected());
    REQUIRE(count<Session::Connected>(hostEvents) == 0);
}

TEST_CASE("Session: a game full of players turns the next one away")
{
    Session host;
    std::vector<std::unique_ptr<Session>> joiners;
    std::vector<Events> events(MAX_PLAYERS);
    Events hostEvents;
    std::string error;
    const auto port = static_cast<std::uint16_t>(TEST_PORT + 4);
    REQUIRE(host.start({ .mode = Session::Mode::Host, .port = port, .name = "Host" }, error));
    std::vector<std::pair<Session*, Events*>> all{ { &host, &hostEvents } };
    for (std::size_t i = 0; i < MAX_PLAYERS; ++i) {
        joiners.push_back(std::make_unique<Session>());
        REQUIRE(joiners.back()->start({ .mode = Session::Mode::Join, .address = "127.0.0.1", .port = port, .name = "P" + std::to_string(i) }, error));
        all.emplace_back(joiners.back().get(), &events[i]);
        // one at a time, so the last is the one too many
        REQUIRE(pumpAll(all, [&] {
            return joiners.back()->isConnected() || find<Session::Refused>(events[i]) != nullptr;
        }));
    }
    REQUIRE(host.otherPlayers() == MAX_PLAYERS - 1);
    REQUIRE(find<Session::Refused>(events[MAX_PLAYERS - 1]) != nullptr);
    REQUIRE_FALSE(joiners.back()->isConnected());
}
