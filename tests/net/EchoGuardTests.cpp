#include "TestHelpers.h"
#include "net/EchoGuard.h"

using namespace fo4vrmp::net;

TEST_CASE("EchoGuard: nothing expected, nothing is an echo")
{
    EchoGuard guard;
    REQUIRE_FALSE(guard.isEcho(1, 0));
}

TEST_CASE("EchoGuard: an expected change's first report is the echo, the next is the player's")
{
    EchoGuard guard;
    guard.expect(1, 100);
    REQUIRE(guard.isEcho(1, 150));
    REQUIRE_FALSE(guard.isEcho(1, 200));
}

TEST_CASE("EchoGuard: two expected changes swallow two reports")
{
    EchoGuard guard;
    guard.expect(1, 0);
    guard.expect(1, 10);
    REQUIRE(guard.isEcho(1, 20));
    REQUIRE(guard.isEcho(1, 30));
    REQUIRE_FALSE(guard.isEcho(1, 40));
}

TEST_CASE("EchoGuard: keys are kept apart")
{
    EchoGuard guard;
    guard.expect(1, 0);
    REQUIRE_FALSE(guard.isEcho(2, 10));
    REQUIRE(guard.isEcho(1, 10));
}

TEST_CASE("EchoGuard: an echo that never came is forgotten after the window")
{
    EchoGuard guard(1000);
    guard.expect(1, 0);
    REQUIRE_FALSE(guard.isEcho(1, 1500));
    REQUIRE_FALSE(guard.isEcho(1, 1600));
}
