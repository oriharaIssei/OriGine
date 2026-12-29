#pragma once

/// stl
#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstdint>

/// math
#include "math/bounds/AABB.h"
#include "math/bounds/Capsule.h"
#include "math/bounds/OBB.h"
#include "math/bounds/Segment.h"
#include "math/bounds/Sphere.h"
#include "math/MathEnv.h"
#include "math/Vector3.h"

namespace OriGine {

/// <summary>
/// 連続衝突判定(1フレームで通り抜けた相手を見つける)の部品。
/// 形の組み合わせごとに式を作らず、「その時刻の位置で重なっているか」だけを材料に、最初に触れる時刻を探す。
/// 1フレームの間の動きは直線とみなし、回転は終わりの向きのまま扱う
/// </summary>
namespace CollisionSweep {

/// <summary>_shape を _offset だけ平行移動したもの</summary>
inline Bounds::Sphere Translated(Bounds::Sphere _shape, const Vec3f& _offset) {
    _shape.center_ += _offset;
    return _shape;
}
inline Bounds::AABB Translated(Bounds::AABB _shape, const Vec3f& _offset) {
    _shape.center += _offset;
    return _shape;
}
inline Bounds::OBB Translated(Bounds::OBB _shape, const Vec3f& _offset) {
    _shape.center_ += _offset;
    return _shape;
}
inline Bounds::Segment Translated(Bounds::Segment _shape, const Vec3f& _offset) {
    _shape.start += _offset;
    _shape.end += _offset;
    return _shape;
}
inline Bounds::Capsule Translated(Bounds::Capsule _shape, const Vec3f& _offset) {
    _shape.segment = Translated(_shape.segment, _offset);
    return _shape;
}

/// <summary>中に入る最大の球の半径。これより細かく刻めば、すり抜ける前に必ず重なりが見つかる</summary>
inline float InnerRadius(const Bounds::Sphere& _shape) { return _shape.radius_; }
inline float InnerRadius(const Bounds::AABB& _shape) { return (std::min)({_shape.halfSize[X], _shape.halfSize[Y], _shape.halfSize[Z]}); }
inline float InnerRadius(const Bounds::OBB& _shape) { return (std::min)({_shape.halfSize_[X], _shape.halfSize_[Y], _shape.halfSize_[Z]}); }
inline float InnerRadius(const Bounds::Segment&) { return 0.f; }
inline float InnerRadius(const Bounds::Capsule& _shape) { return _shape.radius; }

/// <summary>形を包む軸平行の箱</summary>
inline Bounds::AABB Enclose(const Bounds::Sphere& _shape) { return {_shape.center_, Vec3f(_shape.radius_, _shape.radius_, _shape.radius_)}; }
inline Bounds::AABB Enclose(const Bounds::AABB& _shape) { return _shape; }
inline Bounds::AABB Enclose(const Bounds::OBB& _shape) {
    Bounds::AABB box(_shape.center_, Vec3f(0.f, 0.f, 0.f));
    for (int axis = X; axis <= Z; ++axis) {
        for (int i = 0; i < 3; ++i) {
            box.halfSize[axis] += std::fabs(_shape.orientations_.axis[i][axis]) * _shape.halfSize_[i];
        }
    }
    return box;
}
inline Bounds::AABB Enclose(const Bounds::Segment& _shape) {
    Bounds::AABB box(_shape.Center(), Vec3f(0.f, 0.f, 0.f));
    for (int axis = X; axis <= Z; ++axis) {
        box.halfSize[axis] = std::fabs(_shape.end[axis] - _shape.start[axis]) * 0.5f;
    }
    return box;
}
inline Bounds::AABB Enclose(const Bounds::Capsule& _shape) {
    Bounds::AABB box = Enclose(_shape.segment);
    box.halfSize += Vec3f(_shape.radius, _shape.radius, _shape.radius);
    return box;
}

/// <summary>
/// 1フレームの動きが厚みに比べて小さく、終わりの位置だけ見れば足りるか
/// </summary>
template <typename ShapeA, typename ShapeB>
inline bool IsSlow(const ShapeA& _a, const ShapeB& _b, const Vec3f& _moved) {
    const float inner = InnerRadius(_a) + InnerRadius(_b);
    return _moved.lengthSq() <= inner * inner;
}

/// <summary>
/// 最初に触れる時刻を探す
/// </summary>
/// <param name="_a">終わりの位置の A</param>
/// <param name="_b">終わりの位置の B(動かない側とみなす)</param>
/// <param name="_moved">B から見た A の、この1フレームの移動量</param>
/// <param name="_overlaps">_overlaps(時刻 t の A) が B と重なっているか</param>
/// <param name="_outTime">触れた時刻(0 = 前フレームの位置、1 = 今の位置)。わずかに重なっている側を返す</param>
/// <returns>触れたか</returns>
template <typename ShapeA, typename ShapeB, typename Overlaps>
inline bool FindFirstContact(const ShapeA& _a, const ShapeB& _b, const Vec3f& _moved, Overlaps&& _overlaps, float& _outTime) {
    // 包む箱どうしが重なっている時間帯。形そのものはこの外では触れない
    const Bounds::AABB boxA = Enclose(_a);
    const Bounds::AABB boxB = Enclose(_b);
    float enter             = 0.f;
    float leave             = 1.f;
    for (int axis = X; axis <= Z; ++axis) {
        const float reach = boxA.halfSize[axis] + boxB.halfSize[axis];
        const float start = boxA.center[axis] - _moved[axis] - boxB.center[axis];
        if (std::fabs(_moved[axis]) < kEpsilon) {
            if (std::fabs(start) > reach) {
                return false;
            }
            continue;
        }
        const float t1 = (-reach - start) / _moved[axis];
        const float t2 = (reach - start) / _moved[axis];
        enter          = (std::max)(enter, (std::min)(t1, t2));
        leave          = (std::min)(leave, (std::max)(t1, t2));
    }
    if (enter > leave) {
        return false;
    }

    const auto overlapsAt = [&](float _t) { return _overlaps(Translated(_a, _moved * (_t - 1.f))); };

    // 厚みの半分ずつ進めて、最初に重なる刻みを見つける
    // ponytail: 上限つき。厚みが箱の対角の 1/500 を下回る形(長い針を斜めに当てるなど)は見落としうる。
    // 必要になったら、最短距離ぶんずつ進める方法(conservative advancement)に替える
    constexpr int kMaxSteps = 512;
    const float step        = (std::max)((InnerRadius(_a) + InnerRadius(_b)) * 0.5f, FLT_MIN); // 線分どうしは厚みが 0
    const float distance    = _moved.length() * (leave - enter);
    const int steps         = step * kMaxSteps > distance ? static_cast<int>(distance / step) + 1 : kMaxSteps;
    float miss              = enter;
    float hit               = -1.f;
    for (int i = 0; i <= steps; ++i) {
        const float t = enter + (leave - enter) * (static_cast<float>(i) / static_cast<float>(steps));
        if (overlapsAt(t)) {
            hit = t;
            break;
        }
        miss = t;
    }
    if (hit < 0.f) {
        return false;
    }

    // 触れる瞬間まで絞る。深く重なった位置のままだと、法線が横や裏側の面を向くことがある
    constexpr int kRefineCount = 12;
    for (int i = 0; i < kRefineCount && hit > miss; ++i) {
        const float middle = (miss + hit) * 0.5f;
        (overlapsAt(middle) ? hit : miss) = middle;
    }
    _outTime = hit;
    return true;
}

} // namespace CollisionSweep

} // namespace OriGine
