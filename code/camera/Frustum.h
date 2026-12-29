#pragma once

/// microsoft
#include <xmmintrin.h>

/// stl
#include <cmath>

/// engine
#include "component/transform/CameraTransform.h"
#include "directX12/mesh/BoundingSphere.h"

namespace OriGine {

/// <summary>
/// 視錐台。6平面を成分ごとに並べ(SoA)、球との判定を4平面ずつまとめて行う。
/// 平面はカメラを原点とした座標で持つ。原点から 10km 離れた場所では、平面の定数項が大きくなって桁落ちするため
/// </summary>
class Frustum {
public:
    explicit Frustum(const CameraTransform& _camera) {
        cameraPos_ = _camera.translate;
        projectionScale_ = _camera.projectionMat[1][1];
        const Matrix4x4 clip = _camera.GetViewRotation() * _camera.projectionMat;

        // -w <= x <= w、-w <= y <= w、0 <= z <= w をそのまま平面にする(clip = v * M なので列どうしの和と差)。
        // 4 の倍数に揃えるため、最後の2枠には far を重ねて入れる
        alignas(16) float planes[4][8];
        for (int plane = 0; plane < 8; ++plane) {
            const int axis   = (std::min)(plane / 2, 2);
            const float sign = plane % 2 == 0 ? 1.f : -1.f;
            float value[4];
            for (int row = 0; row < 4; ++row) {
                value[row] = plane == 4 ? clip[row][2] : clip[row][3] + sign * clip[row][axis];
            }
            const float inverseLength = 1.f / std::sqrt(value[0] * value[0] + value[1] * value[1] + value[2] * value[2]);
            for (int row = 0; row < 4; ++row) {
                planes[row][plane] = value[row] * inverseLength;
            }
            // far は行列から取り出さない。w - z は 1 に近い数どうしの差で、2km 先の平面が数十 cm ずれる
            if (plane > 4) {
                for (int row = 0; row < 3; ++row) {
                    planes[row][plane] = -planes[row][4];
                }
                planes[3][plane] = _camera.farZ;
            }
        }
        for (int row = 0; row < 4; ++row) {
            planes_[row][0] = _mm_load_ps(&planes[row][0]);
            planes_[row][1] = _mm_load_ps(&planes[row][4]);
        }
    }

    const Vec3f& GetCameraPos() const { return cameraPos_; }
    float GetProjectionScale() const { return projectionScale_; }
    /// <summary>平面(カメラ相対、内側が正)。0〜5: 左右下上、near、far</summary>
    Vec4f GetPlane(int _index) const {
        Vec4f plane;
        for (int row = 0; row < 4; ++row) {
            alignas(16) float values[4];
            _mm_store_ps(values, planes_[row][_index / 4]);
            plane[row] = values[_index % 4];
        }
        return plane;
    }

    /// <summary>
    /// 球の画面上の大きさ(画面の高さに対する直径の割合)。奥行きではなくカメラからの距離で割る。
    /// 奥行きで割ると、同じ場所で首を振っただけで LOD が変わってしまう
    /// </summary>
    float ProjectedSize(const BoundingSphere& _sphere) const {
        const float distance = Vec3f(_sphere.center - cameraPos_).length();
        return _sphere.radius * projectionScale_ / (std::max)(distance, _sphere.radius);
    }

    /// <summary>
    /// 球が視錐台に触れている可能性があるか。平面ごとの判定なので、角の外側にある球は「触れている」と答えることがある
    /// (描かなくてよいものを描くだけで、見えるものを消すことはない)
    /// </summary>
    bool Intersects(const BoundingSphere& _sphere) const {
        if (!_sphere.IsKnown()) {
            return true;
        }
        const __m128 x         = _mm_set1_ps(_sphere.center.v[0] - cameraPos_.v[0]);
        const __m128 y         = _mm_set1_ps(_sphere.center.v[1] - cameraPos_.v[1]);
        const __m128 z         = _mm_set1_ps(_sphere.center.v[2] - cameraPos_.v[2]);
        const __m128 minusR    = _mm_set1_ps(-_sphere.radius);
        auto outside = [&](int _half) {
            const __m128 distance = _mm_add_ps(
                _mm_add_ps(_mm_mul_ps(x, planes_[0][_half]), _mm_mul_ps(y, planes_[1][_half])),
                _mm_add_ps(_mm_mul_ps(z, planes_[2][_half]), planes_[3][_half]));
            return _mm_cmplt_ps(distance, minusR);
        };
        return _mm_movemask_ps(_mm_or_ps(outside(0), outside(1))) == 0;
    }

private:
    __m128 planes_[4][2]; // [x, y, z, 定数項][前半4平面, 後半4平面]
    Vec3f cameraPos_;
    float projectionScale_ = 1.f; // 1 / tan(縦の画角 / 2)
};

} // namespace OriGine
