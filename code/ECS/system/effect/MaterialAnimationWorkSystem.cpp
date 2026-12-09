#include "MaterialAnimationWorkSystem.h"

/// engine
#include "Engine.h"

/// ECS
#include "component/animation/MaterialAnimation.h"
#include "component/material/Material.h"
#include "component/renderer/ModelMeshRenderer.h"

using namespace OriGine;

/// <summary>
/// 各エンティティのマテリアルアニメーションを更新する
/// </summary>
/// <param name="_handle">対象のエンティティハンドル</param>
void MaterialAnimationWorkSystem::UpdateEntity(const EntityHandle& _handle) {
    auto materialAnimations = ToComponentSpan(GetComponent<MaterialAnimation>(_handle));
    if (materialAnimations.empty()) {
        return;
    }
    const float deltaTime = Engine::GetInstance()->GetDeltaTimer()->GetScaledDeltaTime("Effect");

    for (auto& materialAnimation : materialAnimations) {
        int32_t materialIndex = materialAnimation.GetMaterialIndex();
        if (materialIndex < 0) {
            continue;
        }
        // 添字はメッシュ番号。Material はメッシュごとの子 Entity が持つので、ModelMeshRenderer 経由で引く
        auto material = FindMeshMaterial(GetScene(), _handle, materialIndex);
        materialAnimation.Update(deltaTime, material);
    }
}
