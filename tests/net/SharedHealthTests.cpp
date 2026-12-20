#include <catch2/catch_approx.hpp>

#include "TestHelpers.h"
#include "net/SharedHealth.h"

using namespace fo4vrmp::net;

namespace
{
    using Damage = SharedHealth::Damage;
    using Killed = SharedHealth::Killed;
    using Reports = std::vector<SharedHealth::Report>;
}

TEST_CASE("SharedHealth: the first sighting reports nothing, a later drop is reported as damage")
{
    SharedHealth health;
    REQUIRE(health.observe(1, 100.0f, false, 0).empty());
    REQUIRE(health.observe(1, 100.0f, false, 16).empty());
    REQUIRE(health.observe(1, 70.0f, false, 32) == Reports{ Damage{ 1, 30.0f } });
    REQUIRE(health.observe(1, 70.0f, false, 48).empty());
}

TEST_CASE("SharedHealth: healing is not reported, and the drop after it counts from the healed health")
{
    SharedHealth health;
    health.observe(1, 50.0f, false, 0);
    REQUIRE(health.observe(1, 80.0f, false, 16).empty());
    REQUIRE(health.observe(1, 60.0f, false, 32) == Reports{ Damage{ 1, 20.0f } });
}

TEST_CASE("SharedHealth: small drops add up until they are worth sending")
{
    SharedHealth health({ .minDamage = 1.0f });
    health.observe(1, 100.0f, false, 0);
    REQUIRE(health.observe(1, 99.6f, false, 16).empty());
    const auto reports = health.observe(1, 99.0f, false, 32);
    REQUIRE(reports.size() == 1);
    REQUIRE(std::get<Damage>(reports[0]).amount == Catch::Approx(1.0f));
}

TEST_CASE("SharedHealth: damage from the other player is not sent back")
{
    SharedHealth health;
    health.observe(1, 100.0f, false, 0);
    health.applyingRemoteDamage(1, 25.0f, 10);
    REQUIRE(health.observe(1, 100.0f, false, 16).empty()); // the game hasn't applied it yet
    REQUIRE(health.observe(1, 75.0f, false, 32).empty());
}

TEST_CASE("SharedHealth: the local player's damage in the same frame as the other's is still sent")
{
    SharedHealth health;
    health.observe(1, 100.0f, false, 0);
    health.applyingRemoteDamage(1, 25.0f, 10);
    REQUIRE(health.observe(1, 65.0f, false, 16) == Reports{ Damage{ 1, 10.0f } });
}

TEST_CASE("SharedHealth: damage from the other player that never shows is dropped after a while")
{
    SharedHealth health({ .pendingMs = 1000 });
    health.observe(1, 100.0f, false, 0);
    health.applyingRemoteDamage(1, 25.0f, 0); // the actor was out of reach, say
    REQUIRE(health.observe(1, 100.0f, false, 1500).empty());
    REQUIRE(health.observe(1, 80.0f, false, 1516) == Reports{ Damage{ 1, 20.0f } });
}

TEST_CASE("SharedHealth: a death is reported once, with the damage that caused it")
{
    SharedHealth health;
    health.observe(1, 40.0f, false, 0);
    REQUIRE(health.observe(1, 0.0f, true, 16) == Reports{ Damage{ 1, 40.0f }, Killed{ 1 } });
    REQUIRE(health.observe(1, 0.0f, true, 32).empty());
    REQUIRE(health.observe(1, -20.0f, true, 48).empty()); // damage to a body isn't news
}

TEST_CASE("SharedHealth: a death the other player reported is not sent back, nor the health it took")
{
    SharedHealth health;
    health.observe(1, 40.0f, false, 0);
    health.applyingRemoteKill(1);
    REQUIRE(health.observe(1, 0.0f, true, 16).empty());
}

TEST_CASE("SharedHealth: a kill the other player reported that takes a few frames to happen is not sent back")
{
    SharedHealth health;
    health.observe(1, 40.0f, false, 0);
    health.applyingRemoteKill(1);
    REQUIRE(health.observe(1, 40.0f, false, 16).empty()); // the console hasn't run the kill yet
    REQUIRE(health.observe(1, 40.0f, false, 32).empty());
    REQUIRE(health.observe(1, 0.0f, true, 48).empty());
}

TEST_CASE("SharedHealth: an actor first seen dead reports nothing")
{
    SharedHealth health;
    REQUIRE(health.observe(1, 0.0f, true, 0).empty());
    REQUIRE(health.observe(1, 0.0f, true, 16).empty());
}

TEST_CASE("SharedHealth: an actor alive again can die again, and that death is reported")
{
    SharedHealth health;
    health.observe(1, 40.0f, false, 0);
    health.applyingRemoteKill(1);
    health.observe(1, 0.0f, true, 16);
    health.observe(1, 100.0f, false, 32);
    REQUIRE(health.observe(1, 0.0f, true, 48) == Reports{ Damage{ 1, 100.0f }, Killed{ 1 } });
}

TEST_CASE("SharedHealth: actors are tracked apart")
{
    SharedHealth health;
    health.observe(1, 100.0f, false, 0);
    health.observe(2, 100.0f, false, 0);
    health.applyingRemoteDamage(1, 30.0f, 0);
    REQUIRE(health.observe(1, 70.0f, false, 16).empty());
    REQUIRE(health.observe(2, 70.0f, false, 16) == Reports{ Damage{ 2, 30.0f } });
}

TEST_CASE("SharedHealth: actors not seen for a while are forgotten")
{
    SharedHealth health({ .forgetMs = 1000 });
    health.observe(1, 100.0f, false, 0);
    health.observe(2, 100.0f, false, 900);
    health.prune(1500);
    REQUIRE(health.size() == 1);
    // forgotten, so seen afresh: its next sighting only sets its health
    REQUIRE(health.observe(1, 50.0f, false, 1600).empty());
}
