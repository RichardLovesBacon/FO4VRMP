#pragma once

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <cmath>

#include "net/Protocol.h"

namespace fo4vrmp::net::test
{
    using Catch::Matchers::WithinAbs;

    inline void requireNear(const Vec3& a, const Vec3& b, float eps = 1e-4f)
    {
        REQUIRE_THAT(a.x, WithinAbs(b.x, eps));
        REQUIRE_THAT(a.y, WithinAbs(b.y, eps));
        REQUIRE_THAT(a.z, WithinAbs(b.z, eps));
    }

    // The same rotation: q and -q are
    inline void requireSameRotation(const Quat& a, const Quat& b, float eps = 1e-5f)
    {
        REQUIRE_THAT(std::abs(dot(a, b)), WithinAbs(1.0, eps));
    }

    // A pose with its body at x along the X axis, for tests that follow one number through
    inline PoseFrame poseAt(std::uint32_t seq, std::uint32_t timeMs, float x, std::uint32_t spaceId = 7)
    {
        PoseFrame f;
        f.seq = seq;
        f.senderTimeMs = timeMs;
        f.spaceId = spaceId;
        f.body.pos = { x, 0.0f, 0.0f };
        f.head.pos = { x, 0.0f, 120.0f };
        f.leftHand.pos = { x - 20.0f, 0.0f, 80.0f };
        f.rightHand.pos = { x + 20.0f, 0.0f, 80.0f };
        return f;
    }
}
