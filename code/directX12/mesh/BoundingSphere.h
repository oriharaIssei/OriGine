#pragma once

/// stl
#include <algorithm>
#include <cmath>

/// math
#include "Matrix4x4.h"
#include "Vector3.h"

namespace OriGine {

/// <summary>
/// メッシュを包む球。AABB ではなく球なのは、回転しても作り直しが要らず、視錐台との判定が平面ごとに内積1回で済むため。
/// radius が負のときは「大きさ不明」を表し、カリングの対象にしない(誤って消すより描くほうを選ぶ)
/// </summary>
struct BoundingSphere {
    Vec3f center = {0.f, 0.f, 0.f};
    float radius = -1.f;

    bool IsKnown() const { return radius >= 0.f; }

    /// <summary>
    /// アフィン行列で変換した図形全体を包む球を返す。
    /// 親の非一様スケールと回転が重なると基底ベクトルが直交しなくなり(せん断)、「一番長い基底」では半径が足りない。
    /// 伸び率の上限は M * M^T の行の絶対値和(Gershgorin)で押さえる。直交していれば一番長い基底と一致する
    /// </summary>
    BoundingSphere Transformed(const Matrix4x4& _matrix) const {
        if (!IsKnown()) {
            return *this;
        }
        BoundingSphere result;
        for (int column = 0; column < 3; ++column) {
            result.center[column] = center[X] * _matrix[0][column] + center[Y] * _matrix[1][column] + center[Z] * _matrix[2][column] + _matrix[3][column];
        }
        auto rowDot = [&_matrix](int _a, int _b) {
            return _matrix[_a][0] * _matrix[_b][0] + _matrix[_a][1] * _matrix[_b][1] + _matrix[_a][2] * _matrix[_b][2];
        };
        const float xy = std::fabs(rowDot(0, 1));
        const float yz = std::fabs(rowDot(1, 2));
        const float zx = std::fabs(rowDot(2, 0));
        const float scaleSq = (std::max)({rowDot(0, 0) + xy + zx, rowDot(1, 1) + xy + yz, rowDot(2, 2) + yz + zx});
        result.radius = radius * std::sqrt(scaleSq);
        return result;
    }

    /// <summary>2つの球を包む球を返す。どちらかが不明なら不明</summary>
    static BoundingSphere Merge(const BoundingSphere& _a, const BoundingSphere& _b) {
        if (!_a.IsKnown() || !_b.IsKnown()) {
            return {};
        }
        const Vec3f diff(_b.center - _a.center);
        const float distance = diff.length();
        if (distance + _b.radius <= _a.radius) {
            return _a;
        }
        if (distance + _a.radius <= _b.radius) {
            return _b;
        }
        BoundingSphere result;
        result.radius = (distance + _a.radius + _b.radius) * 0.5f;
        result.center = Vec3f(_a.center + diff * ((result.radius - _a.radius) / distance));
        return result;
    }

    /// <summary>頂点列(先頭に pos を持つ型)を包む球を作る。中心は AABB の中心(最小の球ではないが、作るのが1回の走査で済む)</summary>
    template <typename VertexList>
    static BoundingSphere FromVertices(const VertexList& _vertices) {
        if (_vertices.empty()) {
            return {};
        }
        Vec3f low(_vertices[0].pos[X], _vertices[0].pos[Y], _vertices[0].pos[Z]);
        Vec3f high = low;
        for (const auto& vertex : _vertices) {
            for (int axis = 0; axis < 3; ++axis) {
                low[axis]  = (std::min)(low[axis], vertex.pos[axis]);
                high[axis] = (std::max)(high[axis], vertex.pos[axis]);
            }
        }
        BoundingSphere result;
        result.center  = Vec3f((low + high) * 0.5f);
        float radiusSq = 0.f;
        for (const auto& vertex : _vertices) {
            radiusSq = (std::max)(radiusSq, Vec3f(Vec3f(vertex.pos[X], vertex.pos[Y], vertex.pos[Z]) - result.center).lengthSq());
        }
        result.radius = std::sqrt(radiusSq);
        return result;
    }
};

} // namespace OriGine
