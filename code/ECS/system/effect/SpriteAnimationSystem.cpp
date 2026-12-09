#include "SpriteAnimationSystem.h"

/// engine
#include "Engine.h"
#define ENGINE_ECS
#include "EngineInclude.h"
// component
#include "component/animation/SpriteAnimation.h"
#include "component/renderer/Sprite.h"

using namespace OriGine;

SpriteAnimationSystem::SpriteAnimationSystem() : ISystem(SystemCategory::Effect) {}

/// <summary>
/// デストラクタ
/// </summary>
SpriteAnimationSystem::~SpriteAnimationSystem() {}

/// <summary>
/// 初期化処理
/// </summary>
void SpriteAnimationSystem::Initialize() {}

/// <summary>
/// 終了処理
/// </summary>
void SpriteAnimationSystem::Finalize() {}

/// <summary>
/// 各エンティティのスプライトアニメーションを更新する
/// </summary>
/// <param name="_handle">対象のエンティティハンドル</param>
void SpriteAnimationSystem::UpdateEntity(const EntityHandle& _handle) {
    auto spriteAnimations = ToComponentSpan(GetComponent<SpriteAnimation>(_handle));
    auto spriteRenderers   = ToComponentSpan(GetComponent<SpriteRenderer>(_handle));

    if (spriteAnimations.empty() || spriteRenderers.empty()) {
        return; // コンポーネントが存在しない場合は何もしない
    }
    // DeltaTimerを取得
    const float deltaTime = Engine::GetInstance()->GetDeltaTimer()->GetScaledDeltaTime("Effect");
    for (auto& spriteAnimation : spriteAnimations) {
        // 対応するSpriteRendererコンポーネントを取得
        // 対象 Entity が未設定、または消えている(旧データの ComponentHandle は Entity として引けない)ときは、この Entity の SpriteRenderer を使う
        EntityHandle spriteOwner = spriteAnimation.GetSpriteComponentHandle();
        if (!spriteOwner.IsValid() || !GetScene()->GetEntityRepository()->IsAlive(spriteOwner)) {
            spriteOwner = _handle;
        }
        SpriteRenderer* spriteRenderer = GetComponent<SpriteRenderer>(spriteOwner);
        if (!spriteRenderer) {
            // インデックスが範囲外の場合、またはコンポーネントが見つからない場合はスキップ
            continue;
        }
        // スプライトアニメーションの更新
        spriteAnimation.UpdateSpriteAnimation(deltaTime, spriteRenderer);
    }
}
