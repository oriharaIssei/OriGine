#include "benchmark/BenchmarkSceneBuilder.h"

/// stl
#include <random>

/// ECS
#include "component/collision/collider/SphereCollider.h"
#include "component/physics/Rigidbody.h"
#include "component/transform/TransformComponents.h"
#include "scene/Scene.h"
#include "system/ISystem.h"

/// math
#include "Vector3.h"

/// externals
#include "logger/Logger.h"

using namespace OriGine;

namespace OriGine::Benchmark {

namespace {

constexpr int32_t kMovementPriority  = 0; // Movementカテゴリ内の優先順位(ベンチでは1システムのみなので0で十分)
constexpr int32_t kCollisionPriority = 0; // Collisionカテゴリ内の優先順位

// ベンチ用エンティティの初期速度の最大値[unit/s]。
// 大きすぎるとextentで意図した密度が数フレームで崩れてしまうため、小さく抑える。
constexpr float kMaxInitialSpeed = 2.0f;

// 未登録のカテゴリ(ビット 0)のままだと CanCollideWith が全ペアを弾き、形状どうしの判定が計測に入らない。
// CollisionCategoryManager から取らないのは、設定ファイルのマスク編集でベンチの負荷が変わるのを避けるため
constexpr uint32_t kBenchmarkCategoryBits = 1u;

} // namespace

void BuildBenchmarkScene(Scene* _scene, const BenchmarkConfig& _config) {
    if (!_scene) {
        LOG_ERROR("BuildBenchmarkScene: scene is null.");
        return;
    }

    // CollisionCheckSystem::CheckEntityPair の負荷を再現するために必要な2システムを登録する
    _scene->RegisterSystem("MoveSystemByRigidBody", kMovementPriority, true);
    _scene->RegisterSystem("CollisionCheckSystem", kCollisionPriority, true);

    auto moveSystem      = _scene->GetSystem("MoveSystemByRigidBody");
    auto collisionSystem = _scene->GetSystem("CollisionCheckSystem");
    if (!moveSystem || !collisionSystem) {
        LOG_ERROR("BuildBenchmarkScene: failed to register required systems (MoveSystemByRigidBody / CollisionCheckSystem).");
        return;
    }

    // 決定性を担保するため std::mt19937 を固定シードで使用する。
    // std::random_device や時刻を混ぜると実行のたびにシーンが変わり、前後比較ベンチとして意味を失うため絶対に行わない。
    std::mt19937 rng(_config.seed);
    const float halfExtent = _config.extent * 0.5f;
    std::uniform_real_distribution<float> posDist(-halfExtent, halfExtent);
    std::uniform_real_distribution<float> velDist(-kMaxInitialSpeed, kMaxInitialSpeed);

    for (uint32_t i = 0; i < _config.entityCount; ++i) {
        EntityHandle handle = _scene->CreateEntity("BenchmarkEntity", false);

        // 型ごとに逐次 AddComponent すると Archetype 間の移動が型の数だけ起きる。型の集合を先に決めて1回で配置する
        _scene->AddComponents<Scale, Rotate, Translate, Matrix, Rigidbody, SphereCollider>(handle);

        Translate* translate = _scene->GetComponent<Translate>(handle);
        if (translate) {
            translate->value = Vec3f(posDist(rng), posDist(rng), posDist(rng));
        }

        Rigidbody* rigidbody = _scene->GetComponent<Rigidbody>(handle);
        if (rigidbody) {
            rigidbody->SetVelocity(Vec3f(velDist(rng), velDist(rng), velDist(rng)));
        }

        SphereCollider* sphere = _scene->GetComponent<SphereCollider>(handle);
        if (sphere) {
            sphere->SetLocalRadius(_config.radius);
            sphere->SetCollisionCategory(CollisionCategory("Benchmark", kBenchmarkCategoryBits));
        }
    }

    LOG_INFO("BuildBenchmarkScene: generated {} entities (extent={}, radius={}, seed={}).",
        _config.entityCount, _config.extent, _config.radius, _config.seed);
}

} // namespace OriGine::Benchmark
