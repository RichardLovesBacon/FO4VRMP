#include "net/FakePeerScript.h"

#include <cmath>
#include <numbers>

namespace fo4vrmp::net
{
    PoseFrame fakePeerPose(const PoseFrame& anchor, double seconds, std::uint32_t seq, std::uint32_t timeMs, const FakePeerSettings& settings)
    {
        constexpr double TWO_PI = 2.0 * std::numbers::pi;
        const double angle = std::fmod(seconds / settings.lapSeconds, 1.0) * TWO_PI;

        PoseFrame f;
        f.seq = seq;
        f.senderTimeMs = timeMs;
        f.spaceId = anchor.spaceId;

        // around the circle counterclockwise seen from above; walking that way, the path's direction is the radius
        // turned a quarter left, (-sin, cos)
        const Vec3 center = anchor.body.pos;
        const float c = static_cast<float>(std::cos(angle));
        const float s = static_cast<float>(std::sin(angle));
        f.body.pos = { center.x + settings.radius * c, center.y + settings.radius * s, center.z };
        const float heading = std::atan2(-s, c); // facing (-sin, cos): heading atan2(x, y)
        f.body.rot = quatFromHeading(heading);

        // body-local offsets: x to the right, y forward, z up
        const auto place = [&](Vec3 local) {
            return f.body.pos + rotate(f.body.rot, local);
        };

        f.head = { place({ 0.0f, 5.0f, settings.eyeHeight }), f.body.rot };

        // the left hand hangs at the side; the right one waves above the shoulder, side to side
        f.leftHand = { place({ -22.0f, 8.0f, 75.0f }), f.body.rot };
        const float wave = static_cast<float>(std::sin(seconds / settings.waveSeconds * TWO_PI));
        f.rightHand = { place({ 25.0f + 12.0f * wave, 15.0f, settings.eyeHeight + 15.0f }), f.body.rot };
        return f;
    }

    PoseFrame mirrorPose(const PoseFrame& self, float distance)
    {
        // turn every part half a turn about the vertical line through the player's feet, then step it forward:
        // the copy stands `distance` in front, facing back at the player
        const Quat turn = quatFromYaw(std::numbers::pi_v<float>);
        const Vec3 feet = self.body.pos;
        const Vec3 front = feet + rotate(self.body.rot, { 0.0f, distance, 0.0f });
        const auto move = [&](const Transform& t) {
            return Transform{ front + rotate(turn, t.pos - feet), turn * t.rot };
        };

        PoseFrame f = self;
        f.body = move(self.body);
        f.head = move(self.head);
        f.leftHand = move(self.leftHand);
        f.rightHand = move(self.rightHand);
        return f;
    }
}
