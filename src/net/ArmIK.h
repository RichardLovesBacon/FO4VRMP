#pragma once

// Two-bone inverse kinematics: where to put an elbow so a hand reaches a target, for drawing the other player's arms
// from where their controllers are. Plain std, unit-tested on any machine. (It lives with the network code as that is
// the plain-std library; it has nothing to do with the network.)

#include "net/MathTypes.h"

namespace fo4vrmp::net
{
    // The elbow's position for a shoulder at `shoulder`, bones `upperLength` and `lowerLength` long, reaching for
    // `target`. The elbow bends toward `pole` (a point, such as one behind and below the shoulder). A target out of
    // reach gives a straight arm pointing at it; one closer than the bones allow, the arm folded as far as it goes.
    Vec3 solveElbow(const Vec3& shoulder, float upperLength, float lowerLength, const Vec3& target, const Vec3& pole);
}
