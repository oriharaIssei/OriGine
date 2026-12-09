#include "TransformRateAnimationWorkSystem.h"

/// engine
#include "Engine.h"

/// ECS
// component
#include "component/animation/TransformRateAnimation.h"
#include "component/transform/Transform.h"

using namespace OriGine;

/// <summary>
/// 各エンティティの速度・加速度アニメーションを更新する
/// </summary>
/// <param name="_handle">対象のエンティティハンドル</param>
void TransformRateAnimationWorkSystem::UpdateEntity(const EntityHandle& _handle) {
    auto animations = ToComponentSpan(GetComponent<TransformRateAnimation>(_handle));
    if (animations.empty()) {
        return;
    }

    const float deltaTime = Engine::GetInstance()->GetDeltaTimer()->GetScaledDeltaTime("Effect");

    for (auto& rateAnim : animations) {
        auto trans = GetComponent<Transform>(_handle);
        rateAnim.Update(deltaTime, trans);
    }
}
