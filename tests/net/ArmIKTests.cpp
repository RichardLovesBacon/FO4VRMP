#include "TestHelpers.h"
#include "net/ArmIK.h"

using namespace fo4vrmp::net;
using namespace fo4vrmp::net::test;

TEST_CASE("ArmIK: the elbow keeps both bone lengths when the target is in reach")
{
    const Vec3 shoulder{ 0, 0, 100 };
    const Vec3 pole{ 0, -50, 50 };  // behind and below
    for (const Vec3 target : { Vec3{ 30, 20, 80 }, Vec3{ 0, 40, 100 }, Vec3{ -10, 10, 60 } }) {
        const Vec3 elbow = solveElbow(shoulder, 30.0f, 28.0f, target, pole);
        REQUIRE_THAT(length(elbow - shoulder), WithinAbs(30.0, 1e-2));
        REQUIRE_THAT(length(target - elbow), WithinAbs(28.0, 1e-2));
    }
}

TEST_CASE("ArmIK: the elbow bends toward the pole")
{
    const Vec3 shoulder{ 0, 0, 0 };
    const Vec3 target{ 0, 40, 0 };
    REQUIRE(solveElbow(shoulder, 30.0f, 30.0f, target, { 0, 20, -100 }).z < -1.0f);
    REQUIRE(solveElbow(shoulder, 30.0f, 30.0f, target, { 0, 20, 100 }).z > 1.0f);
}

TEST_CASE("ArmIK: out of reach, the arm points straight at the target")
{
    const Vec3 elbow = solveElbow({ 0, 0, 0 }, 30.0f, 30.0f, { 0, 200, 0 }, { 0, 0, -10 });
    requireNear(elbow, { 0, 30, 0 }, 0.5f);
}

TEST_CASE("ArmIK: a target on the shoulder or under the pole still gives a finite elbow")
{
    for (const Vec3 e : { solveElbow({ 0, 0, 0 }, 30.0f, 25.0f, { 0, 0, 0 }, { 0, 0, -1 }), solveElbow({ 0, 0, 0 }, 30.0f, 25.0f, { 0, 0, -40 }, { 0, 0, -100 }) }) {
        REQUIRE(std::isfinite(e.x));
        REQUIRE(std::isfinite(e.y));
        REQUIRE(std::isfinite(e.z));
        REQUIRE_THAT(length(e), WithinAbs(30.0, 1e-2));
    }
}
