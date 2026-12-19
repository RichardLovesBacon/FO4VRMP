#include "TestHelpers.h"
#include <numbers>

#include "net/FakePeerScript.h"

using namespace fo4vrmp::net;
using namespace fo4vrmp::net::test;

TEST_CASE("FakePeerScript: walks the circle around the real player, in the same place")
{
    PoseFrame anchor = poseAt(0, 0, 0.0f, 0x3C);
    anchor.body.pos = { 1000.0f, -500.0f, 64.0f };
    const FakePeerSettings settings{ .radius = 150.0f, .lapSeconds = 20.0f };

    for (const double seconds : { 0.0, 3.0, 7.5, 12.0, 19.9 }) {
        const PoseFrame f = fakePeerPose(anchor, seconds, 4, 99, settings);
        REQUIRE(f.spaceId == 0x3C);
        REQUIRE(f.seq == 4);
        REQUIRE(f.senderTimeMs == 99);
        REQUIRE_THAT(length(f.body.pos - anchor.body.pos), WithinAbs(150.0, 1e-2));
        REQUIRE(f.body.pos.z == anchor.body.pos.z);
        // the head is above the feet
        REQUIRE_THAT(f.head.pos.z - f.body.pos.z, WithinAbs(settings.eyeHeight, 1e-3));
    }

    requireNear(fakePeerPose(anchor, 0.0, 0, 0, settings).body.pos, { 1150.0f, -500.0f, 64.0f });
    requireNear(fakePeerPose(anchor, 5.0, 0, 0, settings).body.pos, { 1000.0f, -350.0f, 64.0f }, 1e-2f);
}

TEST_CASE("FakePeerScript: faces along its path")
{
    const PoseFrame anchor = poseAt(0, 0, 0.0f);
    const FakePeerSettings settings;
    const PoseFrame a = fakePeerPose(anchor, 1.0, 0, 0, settings);
    const PoseFrame b = fakePeerPose(anchor, 1.01, 0, 0, settings);
    const Vec3 step = b.body.pos - a.body.pos;
    const Vec3 forward = rotate(a.body.rot, { 0.0f, 1.0f, 0.0f });
    REQUIRE_THAT(dot(forward, step) / length(step), WithinAbs(1.0, 1e-3));
}

TEST_CASE("FakePeerScript: the right hand waves")
{
    const PoseFrame anchor = poseAt(0, 0, 0.0f);
    const FakePeerSettings settings{ .lapSeconds = 1e9f };  // stand still to watch the hand
    const Vec3 a = fakePeerPose(anchor, 0.375, 0, 0, settings).rightHand.pos;
    const Vec3 b = fakePeerPose(anchor, 1.125, 0, 0, settings).rightHand.pos;
    REQUIRE(length(a - b) > 20.0f);
}

TEST_CASE("FakePeerScript: the mirror stands in front of the player, facing them")
{
    PoseFrame self = poseAt(3, 500, 0.0f, 0x3C);
    self.body = { { 100.0f, 200.0f, 10.0f }, quatFromHeading(std::numbers::pi_v<float> / 2) };  // facing +X
    self.head = { { 105.0f, 200.0f, 130.0f }, self.body.rot };                                    // a little ahead of the feet
    self.rightHand = { { 110.0f, 180.0f, 90.0f }, self.body.rot };                                // to the right (-Y facing +X)

    const PoseFrame m = mirrorPose(self, 140.0f);
    REQUIRE(m.spaceId == self.spaceId);
    REQUIRE(m.seq == self.seq);
    requireNear(m.body.pos, { 240.0f, 200.0f, 10.0f });
    // it faces back, -X
    requireNear(rotate(m.body.rot, { 0.0f, 1.0f, 0.0f }), { -1.0f, 0.0f, 0.0f });
    // its head is a little ahead of its feet, toward the player
    requireNear(m.head.pos, { 235.0f, 200.0f, 130.0f });
    // its right hand is on its own right: +Y, facing -X
    requireNear(m.rightHand.pos, { 230.0f, 220.0f, 90.0f });
}
