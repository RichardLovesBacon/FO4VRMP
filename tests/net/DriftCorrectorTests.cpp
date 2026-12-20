#include "TestHelpers.h"
#include "net/DriftCorrector.h"

using namespace fo4vrmp::net;

TEST_CASE("DriftCorrector: a small drift is left alone, a big one is moved")
{
    DriftCorrector drift({ .minDrift = 150.0f });
    REQUIRE_FALSE(drift.shouldMove(1, { 0, 0, 0 }, { 100, 0, 0 }, 0));
    REQUIRE(drift.shouldMove(1, { 0, 0, 0 }, { 0, 200, 0 }, 16));
}

TEST_CASE("DriftCorrector: an actor is moved at most once a while")
{
    DriftCorrector drift({ .minDrift = 150.0f, .minIntervalMs = 1000 });
    REQUIRE(drift.shouldMove(1, { 0, 0, 0 }, { 500, 0, 0 }, 0));
    REQUIRE_FALSE(drift.shouldMove(1, { 0, 0, 0 }, { 500, 0, 0 }, 500));
    REQUIRE(drift.shouldMove(1, { 0, 0, 0 }, { 500, 0, 0 }, 1000));
}

TEST_CASE("DriftCorrector: actors are moved apart")
{
    DriftCorrector drift({ .minDrift = 150.0f, .minIntervalMs = 1000 });
    REQUIRE(drift.shouldMove(1, { 0, 0, 0 }, { 500, 0, 0 }, 0));
    REQUIRE(drift.shouldMove(2, { 0, 0, 0 }, { 500, 0, 0 }, 100));
}

TEST_CASE("DriftCorrector: height counts too")
{
    DriftCorrector drift({ .minDrift = 150.0f });
    REQUIRE(drift.shouldMove(1, { 0, 0, 0 }, { 0, 0, 300 }, 0));
}

TEST_CASE("DriftCorrector: actors not checked for a while are forgotten")
{
    DriftCorrector drift({ .forgetMs = 1000 });
    drift.shouldMove(1, { 0, 0, 0 }, { 0, 0, 0 }, 0);
    drift.shouldMove(2, { 0, 0, 0 }, { 0, 0, 0 }, 900);
    drift.prune(1500);
    REQUIRE(drift.size() == 1);
}
