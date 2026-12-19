#include "net/ArmIK.h"

#include <algorithm>

namespace fo4vrmp::net
{
    Vec3 solveElbow(const Vec3& shoulder, float upperLength, float lowerLength, const Vec3& target, const Vec3& pole)
    {
        const Vec3 toTarget = target - shoulder;
        const float distance = length(toTarget);
        // a target on the shoulder has no direction: reach down
        const Vec3 dir = distance < 1e-4f ? Vec3{ 0.0f, 0.0f, -1.0f } : toTarget * (1.0f / distance);

        // the reach the bones can make: between fully folded and fully straight
        const float minReach = std::abs(upperLength - lowerLength) + 1e-3f;
        const float maxReach = upperLength + lowerLength - 1e-3f;
        const float reach = std::clamp(distance, minReach, maxReach);

        // law of cosines: the elbow's distance along the shoulder-target line, and off it
        const float along = (upperLength * upperLength - lowerLength * lowerLength + reach * reach) / (2.0f * reach);
        const float off = std::sqrt(std::max(0.0f, upperLength * upperLength - along * along));

        // the bend direction: toward the pole, square to the reach line
        Vec3 bend = pole - shoulder;
        bend = bend - dir * dot(bend, dir);
        if (length(bend) < 1e-4f) {
            bend = cross(dir, { 0.0f, 0.0f, 1.0f });
            if (length(bend) < 1e-4f) {
                bend = cross(dir, { 1.0f, 0.0f, 0.0f });
            }
        }
        bend = normalize(bend);

        return shoulder + dir * along + bend * off;
    }
}
