#pragma once

// The scripted player that the fakepeer tool plays, so the mod can be tested with one headset: it walks in a circle
// around the real player, facing along its path, and waves its right hand. Plain std, unit-tested on any machine.

#include <cstdint>

#include "net/Protocol.h"

namespace fo4vrmp::net
{
    struct FakePeerSettings
    {
        float radius = 150.0f;        // game units from the real player, about 2 m
        float lapSeconds = 20.0f;     // one walk around the circle
        float eyeHeight = 120.0f;     // the headset above the feet
        float waveSeconds = 1.5f;     // one wave of the right hand
    };

    // The fake player's pose `seconds` after it started, around `anchor`, the real player's latest pose: it takes its
    // place (spaceId) from the anchor, so it is always where the real player is
    PoseFrame fakePeerPose(const PoseFrame& anchor, double seconds, std::uint32_t seq, std::uint32_t timeMs, const FakePeerSettings& settings = {});

    // The "mirror" test's pose: `self` moved `distance` in front of the player and turned to face them, so the player
    // sees their own head and hands move, with no network
    PoseFrame mirrorPose(const PoseFrame& self, float distance);
}
