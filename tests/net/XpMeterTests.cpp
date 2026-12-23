#include "TestHelpers.h"
#include "net/XpMeter.h"

using namespace fo4vrmp::net;

TEST_CASE("XpMeter: a rise after a kill is sent once its time is up")
{
    XpMeter meter;
    REQUIRE_FALSE(meter.sample(0, 100.0f));
    meter.onKill(10);
    REQUIRE_FALSE(meter.sample(20, 112.0f));
    REQUIRE_FALSE(meter.sample(1000, 112.0f));
    REQUIRE(meter.sample(1600, 112.0f) == 12u);
    REQUIRE_FALSE(meter.sample(1700, 112.0f));
}

TEST_CASE("XpMeter: a rise just before the kill is the kill's, an older one isn't")
{
    XpMeter meter;
    meter.sample(0, 100.0f);
    meter.sample(100, 105.0f); // a lock picked, long before
    meter.sample(2000, 105.0f);
    meter.sample(2100, 115.0f); // the kill's, the frame before the death
    meter.onKill(2200);
    REQUIRE(meter.sample(3800, 115.0f) == 10u);
}

TEST_CASE("XpMeter: rises with no kill are not sent")
{
    XpMeter meter;
    meter.sample(0, 100.0f);
    REQUIRE_FALSE(meter.sample(16, 150.0f));
    REQUIRE_FALSE(meter.sample(5000, 150.0f));
}

TEST_CASE("XpMeter: a kill that gave nothing sends nothing")
{
    XpMeter meter;
    meter.sample(0, 100.0f);
    meter.onKill(10);
    REQUIRE_FALSE(meter.sample(2000, 100.0f));
}

TEST_CASE("XpMeter: kills close together are sent together")
{
    XpMeter meter;
    meter.sample(0, 100.0f);
    meter.onKill(10);
    meter.sample(20, 110.0f);
    meter.onKill(500);
    meter.sample(520, 118.0f);
    REQUIRE_FALSE(meter.sample(1600, 118.0f));
    REQUIRE(meter.sample(2000, 118.0f) == 18u);
}

TEST_CASE("XpMeter: XP from another player's kill is not sent back")
{
    XpMeter meter;
    meter.sample(0, 100.0f);
    meter.applyingRemote(20, 10);
    meter.onKill(15);
    meter.sample(30, 120.0f); // the other player's
    meter.sample(40, 127.0f); // this player's
    REQUIRE(meter.sample(1600, 127.0f) == 7u);
}

TEST_CASE("XpMeter: XP from another player that never shows stops being held")
{
    XpMeter meter;
    meter.sample(0, 100.0f);
    meter.applyingRemote(20, 0);
    meter.sample(6000, 100.0f);
    meter.onKill(6010);
    meter.sample(6020, 110.0f);
    REQUIRE(meter.sample(8000, 110.0f) == 10u);
}

TEST_CASE("XpMeter: XP going down is not a rise")
{
    XpMeter meter;
    meter.sample(0, 100.0f);
    meter.onKill(10);
    meter.sample(20, 0.0f);
    meter.sample(30, 5.0f);
    REQUIRE(meter.sample(1600, 5.0f) == 5u);
}
