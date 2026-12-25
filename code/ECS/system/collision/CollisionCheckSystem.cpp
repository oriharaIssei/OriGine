#include "CollisionCheckSystem.h"

/// stl
#include <algorithm>
#include <cfloat>
#include <type_traits>

/// util
#include "util/globalVariables/GlobalVariables.h"

/// ECS
// component
#include "component/collision/collider/base/Collider.h"
#include "component/collision/CollisionPushBackInfo.h"
#include "component/physics/Rigidbody.h"
#include "component/transform/TransformComponents.h"
// shape
#include "component/BuildComponentMask.h"
#include "profiler/CallCounter.h"
#include "profiler/Profiler.h"
#include "component/collision/collider/AABBCollider.h"
#include "component/collision/collider/CapsuleCollider.h"
#include "component/collision/collider/OBBCollider.h"
#include "component/collision/collider/RayCollider.h"
#include "component/collision/collider/SegmentCollider.h"
#include "component/collision/collider/SphereCollider.h"

// func
#include "system/collision/CollisionCheckPairFunc.h"
#include "system/transform/TransformHierarchy.h"

using namespace OriGine;

/// <summary>
/// コンストラクタ
/// </summary>
CollisionCheckSystem::CollisionCheckSystem()
    : ISystem(SystemCategory::Collision) {}

/// <summary>
/// デストラクタ
/// </summary>
CollisionCheckSystem::~CollisionCheckSystem() {}

/// <summary>
/// 初期化処理
/// </summary>
void CollisionCheckSystem::Initialize() {
    // GlobalVariablesからCellSizeを読み込み
    GlobalVariables* gv = GlobalVariables::GetInstance();
    float cellSize      = *gv->AddValue<float>("Settings", "Collision", "SpatialHashCellSize");
    if (cellSize > 0.0f) {
        spatialHash_.SetCellSize(cellSize);
    }
}

namespace {

/// <summary>
/// コライダー型 T を持つ全 Entity に _fn を呼ぶ(対象はコンポーネントで決まり、entities_ の登録には依存しない)。
/// 姿勢を持たない Archetype には nullptr を渡す(コライダーのローカル座標がそのままワールド座標になる)。
/// </summary>
template <typename T, typename Fn>
void ForEachTargetCollider(Scene* _scene, const ComponentMask& _mask, Fn&& _fn) {
    const ComponentTypeId typeId   = GetComponentTypeId<T>();
    const ComponentTypeId matrixId = GetComponentTypeId<Matrix>();
    const ComponentTypeId rotateId = GetComponentTypeId<Rotate>();
    const ComponentTypeId parentId = GetComponentTypeId<Parent>();
    const EntityRepository* entityRepo   = _scene->GetEntityRepository();
    const TransformHierarchy* hierarchy = _scene->GetTransformHierarchy();
    _scene->GetComponentRepositoryRef()->ForEachArchetype(_mask, [&](Archetype& _archetype) {
        const bool hasPose   = (_archetype.componentMask_ & PoseComponentMask()) == PoseComponentMask();
        const bool hasParent = _archetype.componentMask_.test(parentId);
        for (Chunk* chunk : _archetype.chunks_) {
            T* colliders        = reinterpret_cast<T*>(chunk->buffer_ + _archetype.componentOffsets_[typeId]);
            Matrix* matrices    = hasPose ? reinterpret_cast<Matrix*>(chunk->buffer_ + _archetype.componentOffsets_[matrixId]) : nullptr;
            Rotate* rotates     = hasPose ? reinterpret_cast<Rotate*>(chunk->buffer_ + _archetype.componentOffsets_[rotateId]) : nullptr;
            auto ids            = _archetype.GetEntityIds(chunk);
            for (uint32_t i = 0; i < chunk->entityCount_; ++i) {
                const Quaternion* worldRotate = nullptr;
                if (hasPose) {
                    // 親なしは Rotate がそのままワールド回転。親ありは TransformSystem が合成した値を引く
                    worldRotate = hasParent ? hierarchy->GetWorldRotate(entityRepo->GetRef(ids[i])) : &rotates[i].value;
                }
                _fn(colliders[i], ids[i], matrices ? &matrices[i].value : nullptr, worldRotate);
            }
        }
    });
}

} // namespace

/// <summary>
/// 全体の衝突判定更新
/// </summary>
void CollisionCheckSystem::Update() {
    static const ComponentMask aabbMask             = BuildComponentMask<AABBCollider>();
    static const ComponentMask sphereMask           = BuildComponentMask<SphereCollider>();
    static const ComponentMask obbMask              = BuildComponentMask<OBBCollider>();
    static const ComponentMask capsuleMask          = BuildComponentMask<CapsuleCollider>();
    static const ComponentMask segmentMask          = BuildComponentMask<SegmentCollider>();
    static const ComponentMask rayMask              = BuildComponentMask<RayCollider>();
    static const ComponentMask collPushbackInfoMask = BuildComponentMask<CollisionPushBackInfo>();

    // SpatialHashをクリア
    spatialHash_.Clear();
    insertedIds_.clear();
    insertedBounds_.clear();
    orderedIds_.clear();

    ComponentRepository* repo     = GetScene()->GetComponentRepositoryRef();
    EntityRepository* entityRepo  = GetScene()->GetEntityRepositoryRef();

    // EntityId 添字の作業表。毎フレーム assign するが容量は保持され、確保は起きない
    const size_t capacity = entityRepo->GetCapacity();
    aabbScratch_.assign(capacity, EntityAABBAccum{});
    colliderRefs_.assign(capacity, EntityColliderRefs{});

    // 6 種のコライダーに同じ処理を適用する
    auto forAllColliders = [&](auto&& _fn) {
        ForEachTargetCollider<AABBCollider>(GetScene(), aabbMask, _fn);
        ForEachTargetCollider<SphereCollider>(GetScene(), sphereMask, _fn);
        ForEachTargetCollider<OBBCollider>(GetScene(), obbMask, _fn);
        ForEachTargetCollider<CapsuleCollider>(GetScene(), capsuleMask, _fn);
        ForEachTargetCollider<SegmentCollider>(GetScene(), segmentMask, _fn);
        ForEachTargetCollider<RayCollider>(GetScene(), rayMask, _fn);
    };

    // 押し戻し情報のクリア
    repo->ForEachArchetype(collPushbackInfoMask, [&](Archetype& _archetype) {
        const ComponentTypeId id = GetComponentTypeId<CollisionPushBackInfo>();
        for (Chunk* chunk : _archetype.chunks_) {
            CollisionPushBackInfo* infos = reinterpret_cast<CollisionPushBackInfo*>(chunk->buffer_ + _archetype.componentOffsets_[id]);
            auto ids                     = _archetype.GetEntityIds(chunk);
            for (uint32_t i = 0; i < chunk->entityCount_; ++i) {
                infos[i].ClearInfo();
                colliderRefs_[ids[i]].pushBack = &infos[i];
            }
        }
    });

    // 衝突判定の記録開始処理 + エンティティ単位の包含AABBの合成
    // 各コライダーのワールドAABBをmin/maxの更新という形で合成し、エンティティが持つ全コライダーを
    // 包含する1つのAABBを作る(ブロードフェーズ登録用)。型ごとに走査するため、Entity ごとの結果は
    // EntityId 添字の作業領域に溜め、有効になった順(Archetype 走査順)に orderedIds_ へ記録する
    {
    PROFILE_SCOPE("Collision.WorldShape");
    forAllColliders([&](auto& _collider, EntityId _id, const Matrix4x4* _world, const Quaternion* _worldRotate) {
        _collider.SetParent(_world, _worldRotate);
        _collider.StartCollision();

        // 型ごとのポインタ表に登録(CheckEntityPair が GetComponent を引き直さずに済むように)
        using ColliderT = std::remove_reference_t<decltype(_collider)>;
        if constexpr (std::is_same_v<ColliderT, AABBCollider>) {
            colliderRefs_[_id].aabb = &_collider;
        } else if constexpr (std::is_same_v<ColliderT, SphereCollider>) {
            colliderRefs_[_id].sphere = &_collider;
        } else if constexpr (std::is_same_v<ColliderT, OBBCollider>) {
            colliderRefs_[_id].obb = &_collider;
        } else if constexpr (std::is_same_v<ColliderT, CapsuleCollider>) {
            colliderRefs_[_id].capsule = &_collider;
        } else if constexpr (std::is_same_v<ColliderT, SegmentCollider>) {
            colliderRefs_[_id].segment = &_collider;
        } else if constexpr (std::is_same_v<ColliderT, RayCollider>) {
            colliderRefs_[_id].ray = &_collider;
        }

        if (!_collider.IsActive()) {
            return;
        }
        const Bounds::AABB aabb = _collider.ToWorldAABB();
        if (aabb.halfSize.lengthSq() <= 0.0f) {
            return;
        }
        EntityAABBAccum& acc = aabbScratch_[_id];
        const Vec3f aabbMin  = aabb.center - aabb.halfSize;
        const Vec3f aabbMax  = aabb.center + aabb.halfSize;
        if (!acc.hasCollider) {
            acc.hasCollider = true;
            orderedIds_.push_back(_id);
            acc.minPoint    = aabbMin;
            acc.maxPoint    = aabbMax;
            return;
        }
        for (int axis = X; axis <= Z; ++axis) {
            acc.minPoint[axis] = (std::min)(acc.minPoint[axis], aabbMin[axis]);
            acc.maxPoint[axis] = (std::max)(acc.maxPoint[axis], aabbMax[axis]);
        }
    });
    }

    // 動く球は前フレームの位置まで箱を広げる。AABB との判定は移動線分で行うので、
    // 今の位置だけで絞り込むと、1フレームで通り抜けた相手が候補に残らない
    static const ComponentMask movingSphereMask = BuildComponentMask<Rigidbody, SphereCollider>();
    repo->ForEachArchetype(movingSphereMask, [&](Archetype& _archetype) {
        for (Chunk* chunk : _archetype.chunks_) {
            const Rigidbody* bodies = reinterpret_cast<const Rigidbody*>(chunk->buffer_ + _archetype.componentOffsets_[GetComponentTypeId<Rigidbody>()]);
            auto ids                = _archetype.GetEntityIds(chunk);
            for (uint32_t i = 0; i < chunk->entityCount_; ++i) {
                EntityAABBAccum& acc = aabbScratch_[ids[i]];
                const Vec3f& moved   = bodies[i].GetRealVelocity();
                for (int axis = X; axis <= Z; ++axis) {
                    acc.minPoint[axis] -= (std::max)(moved[axis], 0.f);
                    acc.maxPoint[axis] -= (std::min)(moved[axis], 0.f);
                }
            }
        }
    });

    // SpatialHash への登録は orderedIds_ の順(Archetype 走査順なので Entity 構成が同じなら毎フレーム同じ)
    const auto& entities = entityRepo->GetEntities();
    {
    PROFILE_SCOPE("Collision.Insert");
    for (EntityId id : orderedIds_) {
        const EntityAABBAccum& acc = aabbScratch_[id];
        Bounds::AABB entityAABB;
        entityAABB.center   = (acc.minPoint + acc.maxPoint) * 0.5f;
        entityAABB.halfSize = (acc.maxPoint - acc.minPoint) * 0.5f;
        if (entityAABB.halfSize.lengthSq() > 0.0f) {
            spatialHash_.Insert(entities[id].GetHandle(), entityAABB);
            insertedIds_.push_back(id);
            // 中心 ± 半径の丸めで、ぎりぎり触れているペアを捨てないための余白[m]
            constexpr float kSlack = 0.001f;
            const Vec3f slack(kSlack, kSlack, kSlack);
            insertedBounds_.push_back({acc.minPoint - slack, acc.maxPoint + slack});
        }
    }
    }

    // SpatialHashから衝突候補ペアを取得
    {
    PROFILE_SCOPE("Collision.Pairs"); // 並べ替えは中の Collision.Sort に分かれる
    spatialHash_.GetAllPairsIndexed(collisionPairs_);
    }

    PROFILE_COUNT_ADD("Collision.CandidatePairs", collisionPairs_.size());

    // 衝突候補ペアのみ判定
    {
    PROFILE_SCOPE("Collision.Narrow");
    for (const auto& [a, b] : collisionPairs_) {
        if (!insertedBounds_[a].Overlaps(insertedBounds_[b])) {
            continue;
        }
        CheckEntityPair(insertedIds_[a], insertedIds_[b], spatialHash_.GetHandle(a), spatialHash_.GetHandle(b));
    }
    }

    // 衝突判定の記録終了処理
    forAllColliders([](auto& _collider, EntityId, const Matrix4x4*, const Quaternion*) {
        _collider.EndCollision();
    });
}

/// <summary>
/// 終了処理
/// </summary>
void CollisionCheckSystem::Finalize() {}

/// <summary>
/// エンティティペア間の衝突判定を行う
/// </summary>
void CollisionCheckSystem::CheckEntityPair(EntityId _aId, EntityId _bId, const EntityHandle& _aEntity, const EntityHandle& _bEntity) {
    Scene* currentScene = GetScene();
    // 判定の中で Rigidbody を引くので、uuid ではなく世代付きの参照を渡す(uuid だと組ごとにハッシュ検索になる)
    const EntityRef aRef = GetEntityRef(_aId);
    const EntityRef bRef = GetEntityRef(_bId);

    // Update で埋めたポインタ表を引くだけ(ハッシュ検索や Archetype 検索は行わない)
    const EntityColliderRefs& aRefs = colliderRefs_[_aId];
    const EntityColliderRefs& bRefs = colliderRefs_[_bId];

    auto aCollPushbackInfo        = aRefs.pushBack;
    auto aEntityAabbColliders    = ToComponentSpan(aRefs.aabb);
    auto aEntitySphereColliders  = ToComponentSpan(aRefs.sphere);
    auto aEntityObbColliders     = ToComponentSpan(aRefs.obb);
    auto aEntityCapsuleColliders = ToComponentSpan(aRefs.capsule);
    auto aEntitySegmentColliders = ToComponentSpan(aRefs.segment);
    auto aEntityRayColliders     = ToComponentSpan(aRefs.ray);

    auto bCollPushbackInfo        = bRefs.pushBack;
    auto bEntityAabbColliders    = ToComponentSpan(bRefs.aabb);
    auto bEntitySphereColliders  = ToComponentSpan(bRefs.sphere);
    auto bEntityObbColliders     = ToComponentSpan(bRefs.obb);
    auto bEntityCapsuleColliders = ToComponentSpan(bRefs.capsule);
    auto bEntitySegmentColliders = ToComponentSpan(bRefs.segment);
    auto bEntityRayColliders     = ToComponentSpan(bRefs.ray);

    // 2つの形状リスト間で総当たり判定を行う共通処理
    // CanCollideWithでレイヤー等によるフィルタを行い、当たった場合は各コライダーへ
    // 「今フレームこの相手と衝突した」という状態を記録する(EndCollisionでの前フレーム比較に使う)
    auto checkCollisions = [&](
                               const EntityHandle& aEntity,
                               const EntityHandle& bEntity,
                               auto& listA,
                               auto& listB,
                               CollisionPushBackInfo* _aInfo,
                               CollisionPushBackInfo* _bInfo) {
        for (auto& colliderA : listA) {
            if (!colliderA.IsActive()) {
                continue;
            }
            for (auto& colliderB : listB) {
                if (!colliderB.IsActive()) {
                    continue;
                }
                if (!colliderA.CanCollideWith(colliderB)) {
                    continue;
                }
                if (CheckCollisionPair<>(currentScene, aRef, bRef, colliderA.GetWorldShape(), colliderB.GetWorldShape(), _aInfo, _bInfo)) {
                    colliderA.SetCollisionState(bEntity);
                    colliderB.SetCollisionState(aEntity);
                    PROFILE_COUNT("Collision.Hits");
                }
            }
        }
    };

    // AABB vs All
    if (!aEntityAabbColliders.empty()) {
        if (!bEntityAabbColliders.empty()) {
            checkCollisions(_aEntity, _bEntity, aEntityAabbColliders, bEntityAabbColliders, aCollPushbackInfo, bCollPushbackInfo);
        }
        if (!bEntitySphereColliders.empty()) {
            checkCollisions(_aEntity, _bEntity, aEntityAabbColliders, bEntitySphereColliders, aCollPushbackInfo, bCollPushbackInfo);
        }
        if (!bEntityObbColliders.empty()) {
            checkCollisions(_aEntity, _bEntity, aEntityAabbColliders, bEntityObbColliders, aCollPushbackInfo, bCollPushbackInfo);
        }
        if (!bEntityCapsuleColliders.empty()) {
            checkCollisions(_aEntity, _bEntity, aEntityAabbColliders, bEntityCapsuleColliders, aCollPushbackInfo, bCollPushbackInfo);
        }
        if (!bEntitySegmentColliders.empty()) {
            checkCollisions(_aEntity, _bEntity, aEntityAabbColliders, bEntitySegmentColliders, aCollPushbackInfo, bCollPushbackInfo);
        }
        if (!bEntityRayColliders.empty()) {
            checkCollisions(_aEntity, _bEntity, aEntityAabbColliders, bEntityRayColliders, aCollPushbackInfo, bCollPushbackInfo);
        }
    }
    // Sphere vs All
    if (!aEntitySphereColliders.empty()) {
        if (!bEntityAabbColliders.empty()) {
            checkCollisions(_aEntity, _bEntity, aEntitySphereColliders, bEntityAabbColliders, aCollPushbackInfo, bCollPushbackInfo);
        }
        if (!bEntitySphereColliders.empty()) {
            checkCollisions(_aEntity, _bEntity, aEntitySphereColliders, bEntitySphereColliders, aCollPushbackInfo, bCollPushbackInfo);
        }
        if (!bEntityObbColliders.empty()) {
            checkCollisions(_aEntity, _bEntity, aEntitySphereColliders, bEntityObbColliders, aCollPushbackInfo, bCollPushbackInfo);
        }
        if (!bEntityCapsuleColliders.empty()) {
            checkCollisions(_aEntity, _bEntity, aEntitySphereColliders, bEntityCapsuleColliders, aCollPushbackInfo, bCollPushbackInfo);
        }
        if (!bEntitySegmentColliders.empty()) {
            checkCollisions(_aEntity, _bEntity, aEntitySphereColliders, bEntitySegmentColliders, aCollPushbackInfo, bCollPushbackInfo);
        }
        if (!bEntityRayColliders.empty()) {
            checkCollisions(_aEntity, _bEntity, aEntitySphereColliders, bEntityRayColliders, aCollPushbackInfo, bCollPushbackInfo);
        }
    }
    // OBB vs All
    if (!aEntityObbColliders.empty()) {
        if (!bEntityAabbColliders.empty()) {
            checkCollisions(_aEntity, _bEntity, aEntityObbColliders, bEntityAabbColliders, aCollPushbackInfo, bCollPushbackInfo);
        }
        if (!bEntitySphereColliders.empty()) {
            checkCollisions(_aEntity, _bEntity, aEntityObbColliders, bEntitySphereColliders, aCollPushbackInfo, bCollPushbackInfo);
        }
        if (!bEntityObbColliders.empty()) {
            checkCollisions(_aEntity, _bEntity, aEntityObbColliders, bEntityObbColliders, aCollPushbackInfo, bCollPushbackInfo);
        }
        if (!bEntityCapsuleColliders.empty()) {
            checkCollisions(_aEntity, _bEntity, aEntityObbColliders, bEntityCapsuleColliders, aCollPushbackInfo, bCollPushbackInfo);
        }
        if (!bEntitySegmentColliders.empty()) {
            checkCollisions(_aEntity, _bEntity, aEntityObbColliders, bEntitySegmentColliders, aCollPushbackInfo, bCollPushbackInfo);
        }
        if (!bEntityRayColliders.empty()) {
            checkCollisions(_aEntity, _bEntity, aEntityObbColliders, bEntityRayColliders, aCollPushbackInfo, bCollPushbackInfo);
        }
    }
    // Capsule vs All
    if (!aEntityCapsuleColliders.empty()) {
        if (!bEntityAabbColliders.empty()) {
            checkCollisions(_aEntity, _bEntity, aEntityCapsuleColliders, bEntityAabbColliders, aCollPushbackInfo, bCollPushbackInfo);
        }
        if (!bEntitySphereColliders.empty()) {
            checkCollisions(_aEntity, _bEntity, aEntityCapsuleColliders, bEntitySphereColliders, aCollPushbackInfo, bCollPushbackInfo);
        }
        if (!bEntityObbColliders.empty()) {
            checkCollisions(_aEntity, _bEntity, aEntityCapsuleColliders, bEntityObbColliders, aCollPushbackInfo, bCollPushbackInfo);
        }
        if (!bEntityCapsuleColliders.empty()) {
            checkCollisions(_aEntity, _bEntity, aEntityCapsuleColliders, bEntityCapsuleColliders, aCollPushbackInfo, bCollPushbackInfo);
        }
        if (!bEntitySegmentColliders.empty()) {
            checkCollisions(_aEntity, _bEntity, aEntityCapsuleColliders, bEntitySegmentColliders, aCollPushbackInfo, bCollPushbackInfo);
        }
        if (!bEntityRayColliders.empty()) {
            checkCollisions(_aEntity, _bEntity, aEntityCapsuleColliders, bEntityRayColliders, aCollPushbackInfo, bCollPushbackInfo);
        }
    }
    // Segment vs All
    if (!aEntitySegmentColliders.empty()) {
        if (!bEntityAabbColliders.empty()) {
            checkCollisions(_aEntity, _bEntity, aEntitySegmentColliders, bEntityAabbColliders, aCollPushbackInfo, bCollPushbackInfo);
        }
        if (!bEntitySphereColliders.empty()) {
            checkCollisions(_aEntity, _bEntity, aEntitySegmentColliders, bEntitySphereColliders, aCollPushbackInfo, bCollPushbackInfo);
        }
        if (!bEntityObbColliders.empty()) {
            checkCollisions(_aEntity, _bEntity, aEntitySegmentColliders, bEntityObbColliders, aCollPushbackInfo, bCollPushbackInfo);
        }
        if (!bEntityCapsuleColliders.empty()) {
            checkCollisions(_aEntity, _bEntity, aEntitySegmentColliders, bEntityCapsuleColliders, aCollPushbackInfo, bCollPushbackInfo);
        }
        if (!bEntitySegmentColliders.empty()) {
            checkCollisions(_aEntity, _bEntity, aEntitySegmentColliders, bEntitySegmentColliders, aCollPushbackInfo, bCollPushbackInfo);
        }
        if (!bEntityRayColliders.empty()) {
            checkCollisions(_aEntity, _bEntity, aEntitySegmentColliders, bEntityRayColliders, aCollPushbackInfo, bCollPushbackInfo);
        }
    }
    // Ray vs All
    if (!aEntityRayColliders.empty()) {
        if (!bEntityAabbColliders.empty()) {
            checkCollisions(_aEntity, _bEntity, aEntityRayColliders, bEntityAabbColliders, aCollPushbackInfo, bCollPushbackInfo);
        }
        if (!bEntitySphereColliders.empty()) {
            checkCollisions(_aEntity, _bEntity, aEntityRayColliders, bEntitySphereColliders, aCollPushbackInfo, bCollPushbackInfo);
        }
        if (!bEntityObbColliders.empty()) {
            checkCollisions(_aEntity, _bEntity, aEntityRayColliders, bEntityObbColliders, aCollPushbackInfo, bCollPushbackInfo);
        }
        if (!bEntityCapsuleColliders.empty()) {
            checkCollisions(_aEntity, _bEntity, aEntityRayColliders, bEntityCapsuleColliders, aCollPushbackInfo, bCollPushbackInfo);
        }
        if (!bEntitySegmentColliders.empty()) {
            checkCollisions(_aEntity, _bEntity, aEntityRayColliders, bEntitySegmentColliders, aCollPushbackInfo, bCollPushbackInfo);
        }
        if (!bEntityRayColliders.empty()) {
            checkCollisions(_aEntity, _bEntity, aEntityRayColliders, bEntityRayColliders, aCollPushbackInfo, bCollPushbackInfo);
        }
    }
}
