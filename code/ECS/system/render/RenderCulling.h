#pragma once

/// engine
#include "camera/CameraManager.h"
#include "camera/Frustum.h"
#include "model/LodSelector.h"

/// ECS
#include "component/ComponentRepository.h"
#include "component/renderer/ModelMeshRenderer.h"
#include "component/renderer/primitive/BoxRenderer.h"
#include "component/renderer/primitive/CylinderRenderer.h"
#include "component/renderer/primitive/PlaneRenderer.h"
#include "component/renderer/primitive/RingRenderer.h"
#include "component/renderer/primitive/SphereRenderer.h"
#include "component/transform/TransformComponents.h"
#include "system/QuerySystem.h"

namespace OriGine::RenderCulling {

/// <summary>視錐台カリングを行うか。「切っても絵が変わらない」ことをテストで確かめるための切り替え</summary>
inline bool isEnabled = true;

/// <summary>1 スレッドで処理する最小の行数。1体が数十 ns なので、これより少ないと分ける手間のほうが高い</summary>
inline constexpr uint32_t kMinParallelRows = 512;

/// <summary>レンダラーが個別に描く形を包む、ワールド空間の球を求める</summary>
template <typename Renderer>
BoundingSphere CalculateWorldBounds(Renderer& _renderer, const Matrix4x4& _world) {
    auto localOf = [](const EmbeddedTransform& _transform) {
        return MakeMatrix4x4::Affine(_transform.scale, _transform.rotate, _transform.translate);
    };
    const auto& meshes = *_renderer.GetMeshGroup();
    BoundingSphere result;
    if constexpr (std::is_same_v<Renderer, ModelMeshRenderer>) {
        for (size_t i = 0; i < meshes.size(); ++i) {
            const BoundingSphere mesh = meshes[i].GetBounds().Transformed(localOf(_renderer.GetTransform(static_cast<int32_t>(i))));
            result = i == 0 ? mesh : BoundingSphere::Merge(result, mesh);
        }
    } else if (!meshes.empty()) {
        result = meshes[0].GetBounds().Transformed(localOf(_renderer.GetTransformBuff().openData_));
    }
    return result.Transformed(_world);
}

/// <summary>
/// 条件に合う全レンダラーについて、画面に入る可能性があるかを調べて各レンダラーに記録する。
/// Matrix を持たないものは対象外(描画側が常に描く)
/// </summary>
/// <param name="_isOnGpu">レンダラーを受け取り、まとめて描く(GPU が判定する)なら true を返す</param>
template <typename WithList, typename WithoutList, typename IsOnGpu>
void UpdateVisibility(Scene* _scene, ComponentRepository& _repo, IsOnGpu&& _isOnGpu) {
    const Frustum frustum(CameraManager::GetInstance()->GetTransform(_scene));
    auto update = [&]<typename Renderer>() {
        QueryDetail::ParallelForEachRowFiltered<WithList, WithoutList, Renderer, Matrix>(_repo, kMinParallelRows,
            [&](EntityId, Renderer& _renderer, Matrix& _matrix) {
                if (_isOnGpu(_renderer)) {
                    return;
                }
                const BoundingSphere bounds = CalculateWorldBounds(_renderer, _matrix.value);
                _renderer.SetVisible(!isEnabled || frustum.Intersects(bounds));
                if constexpr (std::is_same_v<Renderer, ModelMeshRenderer>) {
                    // 画面外でも決める。影を落とす形(レイトレ)にも同じ段を使うため
                    const ModelMeshData* model = _renderer.GetModelData();
                    _renderer.SetLod(model && bounds.IsKnown() ? SelectLod(frustum.ProjectedSize(bounds), _renderer.GetLod(), model->lodSwitchSizes) : 0);
                }
            });
    };
    update.template operator()<ModelMeshRenderer>();
    update.template operator()<PlaneRenderer>();
    update.template operator()<RingRenderer>();
    update.template operator()<BoxRenderer>();
    update.template operator()<SphereRenderer>();
    update.template operator()<CylinderRenderer>();
}

} // namespace OriGine::RenderCulling
