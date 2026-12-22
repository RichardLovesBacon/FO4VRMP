#include <numbers>

#include "TestHelpers.h"
#include "net/MathTypes.h"

using namespace fo4vrmp::net;
using namespace fo4vrmp::net::test;

namespace
{
    constexpr float PI = std::numbers::pi_v<float>;
}

TEST_CASE("MathTypes: a rotation survives quaternion to matrix and back")
{
    const float half = 85.0f * PI / 180.0f;
    for (const Quat q : { quatFromYaw(0.3f), Quat{ std::sin(half), 0.0f, 0.0f, std::cos(half) }, Quat{ 0.0f, 1.0f, 0.0f, 0.0f }, normalize({ 0.2f, -0.5f, 0.7f, 0.1f }) }) {
        requireSameRotation(quatFromMat3(mat3FromQuat(q)), q);
    }
}

TEST_CASE("MathTypes: a yaw turns counterclockwise seen from above")
{
    requireNear(rotate(quatFromYaw(PI / 2), { 1.0f, 0.0f, 0.0f }), { 0.0f, 1.0f, 0.0f });
}

TEST_CASE("MathTypes: a heading faces (sin h, cos h), growing clockwise from +Y")
{
    requireNear(rotate(quatFromHeading(0.0f), { 0.0f, 1.0f, 0.0f }), { 0.0f, 1.0f, 0.0f });
    requireNear(rotate(quatFromHeading(PI / 2), { 0.0f, 1.0f, 0.0f }), { 1.0f, 0.0f, 0.0f });

    for (const float h : { -2.5f, -1.0f, 0.0f, 0.7f, 3.0f }) {
        REQUIRE_THAT(headingFromQuat(quatFromHeading(h)), WithinAbs(h, 1e-5));
    }
}

TEST_CASE("MathTypes: nlerp goes from a to b along the shorter arc")
{
    const Quat a = quatFromYaw(0.0f);
    const Quat b = quatFromYaw(1.0f);
    requireSameRotation(nlerp(a, b, 0.0f), a);
    requireSameRotation(nlerp(a, b, 1.0f), b);
    requireSameRotation(nlerp(a, b, 0.5f), quatFromYaw(0.5f));

    // -q is the same rotation as q, so halfway between them is still q
    const Quat q = quatFromYaw(0.5f);
    requireSameRotation(nlerp(q, { -q.x, -q.y, -q.z, -q.w }, 0.5f), q);
}

TEST_CASE("MathTypes: lerp of positions")
{
    requireNear(lerp(Vec3{ 0, 0, 0 }, Vec3{ 10, 20, 30 }, 0.25f), { 2.5f, 5.0f, 7.5f });
}

TEST_CASE("MathTypes: rotationBetween turns one direction into the other")
{
    for (const auto& [from, to] : { std::pair{ Vec3{ 1, 0, 0 }, Vec3{ 0, 1, 0 } },
             std::pair{ Vec3{ 1, 2, 3 }, Vec3{ -3, 0.5f, 2 } },
             std::pair{ Vec3{ 0, 0, 1 }, Vec3{ 0, 0, -1 } },
             std::pair{ Vec3{ 1, 0, 0 }, Vec3{ -1, 0, 0 } },
             std::pair{ Vec3{ 0, 1, 0 }, Vec3{ 0, 2, 0 } } }) {
        requireNear(rotate(rotationBetween(from, to), normalize(from)), normalize(to));
    }
}

TEST_CASE("MathTypes: quaternion product applies the right one first, and matches the matrix product")
{
    const Quat a = quatFromYaw(0.7f);
    const Quat b = rotationBetween({ 0, 0, 1 }, { 1, 0, 0 });
    const Vec3 v{ 0.3f, -1.0f, 2.0f };
    requireNear(rotate(a * b, v), rotate(a, rotate(b, v)));
    requireSameRotation(quatFromMat3(mat3FromQuat(a) * mat3FromQuat(b)), a * b);
    requireNear(rotate(conjugate(a), rotate(a, v)), v);
    requireSameRotation(quatFromMat3(transpose(mat3FromQuat(a))), conjugate(a));
}

TEST_CASE("WalkGate: a speed that wavers between stop and start doesn't restart the walk")
{
    WalkGate walk;
    REQUIRE_FALSE(walk.update(20.0f, 0)); // under the start speed: still standing
    REQUIRE(walk.update(30.0f, 10));
    REQUIRE(walk.moving());
    // between the two speeds, and below the stop speed for less than the wait, it keeps walking
    REQUIRE_FALSE(walk.update(15.0f, 20));
    REQUIRE_FALSE(walk.update(5.0f, 30));
    REQUIRE_FALSE(walk.update(5.0f, 30 + WalkGate::STOP_AFTER_MS - 1));
    REQUIRE_FALSE(walk.update(12.0f, 400)); // back over the stop speed: the wait starts over
    REQUIRE_FALSE(walk.update(5.0f, 500));
    REQUIRE(walk.moving());
    REQUIRE(walk.update(5.0f, 500 + WalkGate::STOP_AFTER_MS));
    REQUIRE_FALSE(walk.moving());
}

TEST_CASE("WalkGate: a clock that goes back starts the wait to stop again")
{
    WalkGate walk;
    REQUIRE(walk.update(40.0f, 1000));
    REQUIRE_FALSE(walk.update(0.0f, 1000));
    REQUIRE_FALSE(walk.update(0.0f, 900));
    REQUIRE_FALSE(walk.update(0.0f, 900 + WalkGate::STOP_AFTER_MS - 1));
    REQUIRE(walk.update(0.0f, 900 + WalkGate::STOP_AFTER_MS));
}
