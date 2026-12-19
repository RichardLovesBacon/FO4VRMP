#pragma once

// Between the game's types and the plain-std pose types of src/net.

#include "net/MathTypes.h"

namespace fo4vrmp::convert
{
    inline net::Vec3 toNet(const RE::NiPoint3& p)
    {
        return { p.x, p.y, p.z };
    }

    inline RE::NiPoint3 toGame(const net::Vec3& v)
    {
        return { v.x, v.y, v.z };
    }

    // A NiMatrix3 holds the transpose of the matrix that rotates a column vector: a node's world rotation is
    // local * parent, and a point goes to world as parent.rotate.Transpose() * p (MatrixUtils::localToWorldPoint). The
    // pose types use the column-vector form, so it is transposed on the way in and out.
    inline net::Quat toNet(const RE::NiMatrix3& m)
    {
        net::Mat3 c{};
        for (std::size_t r = 0; r < 3; ++r) {
            for (std::size_t k = 0; k < 3; ++k) {
                c[r][k] = m.entry[k][r];
            }
        }
        return net::quatFromMat3(c);
    }

    inline RE::NiMatrix3 toGame(const net::Quat& q)
    {
        const net::Mat3 c = net::mat3FromQuat(q);
        RE::NiMatrix3 m;
        m.MakeIdentity();
        for (std::size_t r = 0; r < 3; ++r) {
            for (std::size_t k = 0; k < 3; ++k) {
                m.entry[k][r] = c[r][k];
            }
        }
        return m;
    }

    inline net::Transform toNet(const RE::NiTransform& t)
    {
        return { toNet(t.translate), toNet(t.rotate) };
    }
}
