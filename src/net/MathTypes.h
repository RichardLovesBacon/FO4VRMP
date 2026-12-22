#pragma once

// Plain-std math for poses: no F4SE or CommonLibF4, so it is unit-tested on any machine.
// Positions are in game units (1 unit is about 1.43 cm), in the game's world space (Z up).

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <optional>

namespace fo4vrmp::net
{
    struct Vec3
    {
        float x = 0.0f;
        float y = 0.0f;
        float z = 0.0f;

        friend Vec3 operator+(const Vec3& a, const Vec3& b)
        {
            return { a.x + b.x, a.y + b.y, a.z + b.z };
        }

        friend Vec3 operator-(const Vec3& a, const Vec3& b)
        {
            return { a.x - b.x, a.y - b.y, a.z - b.z };
        }

        friend Vec3 operator*(const Vec3& a, float s)
        {
            return { a.x * s, a.y * s, a.z * s };
        }

        friend bool operator==(const Vec3&, const Vec3&) = default;
    };

    // A unit quaternion, (x, y, z) the vector part and w the scalar part
    struct Quat
    {
        float x = 0.0f;
        float y = 0.0f;
        float z = 0.0f;
        float w = 1.0f;

        friend bool operator==(const Quat&, const Quat&) = default;
    };

    // A 3x3 rotation matrix, rows of a matrix that rotates column vectors (v' = M * v), as NiMatrix3 stores it
    using Mat3 = std::array<std::array<float, 3>, 3>;

    struct Transform
    {
        Vec3 pos;
        Quat rot;

        friend bool operator==(const Transform&, const Transform&) = default;
    };

    inline float dot(const Vec3& a, const Vec3& b)
    {
        return a.x * b.x + a.y * b.y + a.z * b.z;
    }

    inline Vec3 cross(const Vec3& a, const Vec3& b)
    {
        return { a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x };
    }

    inline float length(const Vec3& v)
    {
        return std::sqrt(dot(v, v));
    }

    inline Vec3 lerp(const Vec3& a, const Vec3& b, float t)
    {
        return a + (b - a) * t;
    }

    inline float dot(const Quat& a, const Quat& b)
    {
        return a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w;
    }

    inline Quat normalize(const Quat& q)
    {
        const float len = std::sqrt(dot(q, q));
        if (len < 1e-8f) {
            return {};
        }
        return { q.x / len, q.y / len, q.z / len, q.w / len };
    }

    // Normalized lerp along the shorter arc: close enough to slerp for the small steps between two network frames
    inline Quat nlerp(const Quat& a, Quat b, float t)
    {
        if (dot(a, b) < 0.0f) {
            b = { -b.x, -b.y, -b.z, -b.w };
        }
        return normalize({ a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t, a.w + (b.w - a.w) * t });
    }

    inline Transform lerp(const Transform& a, const Transform& b, float t)
    {
        return { lerp(a.pos, b.pos, t), nlerp(a.rot, b.rot, t) };
    }

    inline Quat quatFromMat3(const Mat3& m)
    {
        Quat q;
        const float trace = m[0][0] + m[1][1] + m[2][2];
        if (trace > 0.0f) {
            const float s = std::sqrt(trace + 1.0f) * 2.0f;
            q.w = 0.25f * s;
            q.x = (m[2][1] - m[1][2]) / s;
            q.y = (m[0][2] - m[2][0]) / s;
            q.z = (m[1][0] - m[0][1]) / s;
        } else if (m[0][0] > m[1][1] && m[0][0] > m[2][2]) {
            const float s = std::sqrt(1.0f + m[0][0] - m[1][1] - m[2][2]) * 2.0f;
            q.w = (m[2][1] - m[1][2]) / s;
            q.x = 0.25f * s;
            q.y = (m[0][1] + m[1][0]) / s;
            q.z = (m[0][2] + m[2][0]) / s;
        } else if (m[1][1] > m[2][2]) {
            const float s = std::sqrt(1.0f + m[1][1] - m[0][0] - m[2][2]) * 2.0f;
            q.w = (m[0][2] - m[2][0]) / s;
            q.x = (m[0][1] + m[1][0]) / s;
            q.y = 0.25f * s;
            q.z = (m[1][2] + m[2][1]) / s;
        } else {
            const float s = std::sqrt(1.0f + m[2][2] - m[0][0] - m[1][1]) * 2.0f;
            q.w = (m[1][0] - m[0][1]) / s;
            q.x = (m[0][2] + m[2][0]) / s;
            q.y = (m[1][2] + m[2][1]) / s;
            q.z = 0.25f * s;
        }
        return normalize(q);
    }

    inline Mat3 mat3FromQuat(const Quat& qIn)
    {
        const Quat q = normalize(qIn);
        const float xx = q.x * q.x, yy = q.y * q.y, zz = q.z * q.z;
        const float xy = q.x * q.y, xz = q.x * q.z, yz = q.y * q.z;
        const float wx = q.w * q.x, wy = q.w * q.y, wz = q.w * q.z;
        return {
            { { 1 - 2 * (yy + zz), 2 * (xy - wz), 2 * (xz + wy) }, { 2 * (xy + wz), 1 - 2 * (xx + zz), 2 * (yz - wx) }, { 2 * (xz - wy), 2 * (yz + wx), 1 - 2 * (xx + yy) } }
        };
    }

    // A rotation of `radians` about the world Z (up) axis
    inline Quat quatFromYaw(float radians)
    {
        return { 0.0f, 0.0f, std::sin(radians * 0.5f), std::cos(radians * 0.5f) };
    }

    // The game's heading (TESObjectREFR angle.z) as a rotation: 0 faces +Y (north) and it grows clockwise seen from
    // above, so a heading h faces (sin h, cos h) and is a yaw of -h
    inline Quat quatFromHeading(float heading)
    {
        return quatFromYaw(-heading);
    }

    inline Vec3 rotate(const Quat& q, const Vec3& v)
    {
        const Mat3 m = mat3FromQuat(q);
        return { m[0][0] * v.x + m[0][1] * v.y + m[0][2] * v.z, m[1][0] * v.x + m[1][1] * v.y + m[1][2] * v.z, m[2][0] * v.x + m[2][1] * v.y + m[2][2] * v.z };
    }

    // The heading a rotation faces: where it turns +Y, flattened onto the ground
    inline float headingFromQuat(const Quat& q)
    {
        const Vec3 forward = rotate(q, { 0.0f, 1.0f, 0.0f });
        return std::atan2(forward.x, forward.y);
    }

    // `heading` turned toward `target` the shorter way round, by at most `maxStep` (all radians); within -pi to pi
    inline float turnToward(const float heading, const float target, const float maxStep)
    {
        constexpr float TWO_PI = 6.28318530718f;
        const float delta = std::remainder(target - heading, TWO_PI);
        return std::remainder(heading + std::clamp(delta, -maxStep, maxStep), TWO_PI);
    }

    inline Vec3 normalize(const Vec3& v)
    {
        const float len = length(v);
        return len < 1e-8f ? Vec3{} : v * (1.0f / len);
    }

    inline Quat operator*(const Quat& a, const Quat& b)
    {
        return { a.w * b.x + a.x * b.w + a.y * b.z - a.z * b.y,
            a.w * b.y - a.x * b.z + a.y * b.w + a.z * b.x,
            a.w * b.z + a.x * b.y - a.y * b.x + a.z * b.w,
            a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z };
    }

    inline Quat conjugate(const Quat& q)
    {
        return { -q.x, -q.y, -q.z, q.w };
    }

    // The shortest rotation that turns direction `from` into direction `to`
    inline Quat rotationBetween(const Vec3& fromDir, const Vec3& toDir)
    {
        const Vec3 a = normalize(fromDir);
        const Vec3 b = normalize(toDir);
        const float d = dot(a, b);
        if (d < -0.999999f) {
            // opposite: half a turn about any axis square to `a`
            Vec3 axis = cross({ 1.0f, 0.0f, 0.0f }, a);
            if (length(axis) < 1e-4f) {
                axis = cross({ 0.0f, 1.0f, 0.0f }, a);
            }
            axis = normalize(axis);
            return { axis.x, axis.y, axis.z, 0.0f };
        }
        const Vec3 c = cross(a, b);
        return normalize({ c.x, c.y, c.z, 1.0f + d });
    }

    inline Mat3 operator*(const Mat3& a, const Mat3& b)
    {
        Mat3 out{};
        for (int r = 0; r < 3; ++r) {
            for (int c = 0; c < 3; ++c) {
                out[r][c] = a[r][0] * b[0][c] + a[r][1] * b[1][c] + a[r][2] * b[2][c];
            }
        }
        return out;
    }

    /**
     * Whether a character the mod moves walks or stands, from how fast it goes: it starts walking above START_SPEED and
     * stops only once it has been slower than STOP_SPEED for STOP_AFTER_MS. Between the two it keeps what it does, so
     * a speed that wavers about one value doesn't start and stop its walk over and over.
     */
    class WalkGate
    {
    public:
        static constexpr float START_SPEED = 25.0f; // game units a second
        static constexpr float STOP_SPEED = 10.0f;
        static constexpr std::uint64_t STOP_AFTER_MS = 300;

        // Takes the speed at `nowMs`; true when walking or standing changed, then moving() says which
        bool update(const float speed, const std::uint64_t nowMs)
        {
            if (!_moving) {
                if (speed > START_SPEED) {
                    _moving = true;
                    _slowSinceMs.reset();
                    return true;
                }
                return false;
            }
            if (speed >= STOP_SPEED) {
                _slowSinceMs.reset();
                return false;
            }
            // a clock that went back (a pose from before the last) starts the wait again
            if (!_slowSinceMs || nowMs < *_slowSinceMs) {
                _slowSinceMs = nowMs;
            }
            if (nowMs - *_slowSinceMs >= STOP_AFTER_MS) {
                _moving = false;
                _slowSinceMs.reset();
                return true;
            }
            return false;
        }

        bool moving() const
        {
            return _moving;
        }

        void reset()
        {
            _moving = false;
            _slowSinceMs.reset();
        }

    private:
        bool _moving = false;
        std::optional<std::uint64_t> _slowSinceMs;
    };

    inline Mat3 transpose(const Mat3& m)
    {
        return { { { m[0][0], m[1][0], m[2][0] }, { m[0][1], m[1][1], m[2][1] }, { m[0][2], m[1][2], m[2][2] } } };
    }
}
