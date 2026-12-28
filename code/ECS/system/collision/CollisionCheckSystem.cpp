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
#include "job/JobSystem.h"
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
/// _mask を持つ全 Archetype の全 Chunk に _fn(archetype, chunk) を呼ぶ。Chunk 単位で全スレッドに手分けする
/// </summary>
template <typename Fn>
void ParallelForEachChunk(ComponentRepository& _repo, const ComponentMask& _mask, Fn&& _fn) {
    _repo.ForEachArchetype(_mask, [&](Archetype& _archetype) {
        constexpr uint32_t kMinChunks = 2;
        JobSystem::GetInstance()->ParallelFor(static_cast<uint32_t>(_archetype.chunks_.size()), kMinChunks, [&](uint32_t _begin, uint32_t _end, uint32_t) {
            for (uint32_t i = _begin; i < _end; ++i) {
                _fn(_archetype, _archetype.chunks_[i]);
            }
        });
    });
}

/// <summary>
/// コライダー型 T を持つ全 Entity に _fn を呼ぶ(対象はコンポーネントで決まり、entities_ の登録には依存しない)。
/// 姿勢を持たない Archetype には nullptr を渡す(コライダーのローカル座標がそのままワールド座標になる)。
/// 複数のスレッドから呼ばれるので、_fn が書いてよいのは渡されたコライダーと、その EntityId の欄だけ
/// (1 Entity に同じ型は1個なので、同じ欄を2つのスレッドが同時に書くことはない)。
/// </summary>
template <typename T, typename Fn>
void ForEachTargetCollider(Scene* _scene, const ComponentMask& _mask, Fn&& _fn) {
    const ComponentTypeId typeId   = GetComponentTypeId<T>();
    const ComponentTypeId matrixId = GetComponentTypeId<Matrix>();
    const ComponentTypeId rotateId = GetComponentTypeId<Rotate>();
    const ComponentTypeId parentId = GetComponentTypeId<Parent>();
    const EntityRepository* entityRepo   = _scene->GetEntityRepository();
    const TransformHierarchy* hierarchy = _scene->GetTransformHierarchy();
    ParallelForEachChunk(*_scene->GetComponentRepositoryRef(), _mask, [&](Archetype& _archetype, Chunk* _chunk) {
        const bool hasPose   = (_archetype.componentMask_ & PoseComponentMask()) == PoseComponentMask();
        const bool hasParent = _archetype.componentMask_.test(parentId);
        T* colliders         = reinterpret_cast<T*>(_chunk->buffer_ + _archetype.componentOffsets_[typeId]);
        Matrix* matrices     = hasPose ? reinterpret_cast<Matrix*>(_chunk->buffer_ + _archetype.componentOffsets_[matrixId]) : nullptr;
        Rotate* rotates      = hasPose ? reinterpret_cast<Rotate*>(_chunk->buffer_ + _archetype.componentOffsets_[rotateId]) : nullptr;
        auto ids             = _archetype.GetEntityIds(_chunk);
        for (uint32_t i = 0; i < _chunk->entityCount_; ++i) {
            const Quaternion* worldRotate = nullptr;
            if (hasPose) {
                // 親なしは Rotate がそのままワールド回転。親ありは TransformSystem が合成した値を引く
                worldRotate = hasParent ? hierarchy->GetWorldRotate(entityRepo->GetRef(ids[i])) : &rotates[i].value;
            }
            _fn(colliders[i], ids[i], matrices ? &matrices[i].value : nullptr, worldRotate);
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

    JobSystem* jobs               = JobSystem::GetInstance();
    ComponentRepository* repo     = GetScene()->GetComponentRepositoryRef();
    EntityRepository* entityRepo  = GetScene()->GetEntityRepositoryRef();

    // EntityId 添字の作業表。毎フレーム作り直すが容量は保持され、確保は起きない
    const uint32_t capacity = static_cast<uint32_t>(entityRepo->GetCapacity());
    aabbScratch_.resize(capacity);
    colliderRefs_.resize(capacity);
    jobs->ParallelFor(capacity, 4096, [&](uint32_t _begin, uint32_t _end, uint32_t) {
        std::fill(aabbScratch_.begin() + _begin, aabbScratch_.begin() + _end, EntityAABBAccum{});
        std::fill(colliderRefs_.begin() + _begin, colliderRefs_.begin() + _end, EntityColliderRefs{});
    });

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
    ParallelForEachChunk(*repo, collPushbackInfoMask, [&](Archetype& _archetype, Chunk* _chunk) {
        const ComponentTypeId id     = GetComponentTypeId<CollisionPushBackInfo>();
        CollisionPushBackInfo* infos = reinterpret_cast<CollisionPushBackInfo*>(_chunk->buffer_ + _archetype.componentOffsets_[id]);
        auto ids                     = _archetype.GetEntityIds(_chunk);
        for (uint32_t i = 0; i < _chunk->entityCount_; ++i) {
            infos[i].ClearInfo();
            colliderRefs_[ids[i]].pushBack = &infos[i];
        }
    });

    // 衝突判定の記録開始処理 + エンティティ単位の包含AABBの合成
    // 各コライダーのワールドAABBをmin/maxの更新という形で合成し、エンティティが持つ全コライダーを
    // 包含する1つのAABBを作る(ブロードフェーズ登録用)。型ごとに走査するため、Entity ごとの結果は
    // EntityId 添字の作業領域に溜める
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
    ParallelForEachChunk(*repo, movingSphereMask, [&](Archetype& _archetype, Chunk* _chunk) {
        const Rigidbody* bodies = reinterpret_cast<const Rigidbody*>(_chunk->buffer_ + _archetype.componentOffsets_[GetComponentTypeId<Rigidbody>()]);
        auto ids                = _archetype.GetEntityIds(_chunk);
        for (uint32_t i = 0; i < _chunk->entityCount_; ++i) {
            EntityAABBAccum& acc = aabbScratch_[ids[i]];
            const Vec3f& moved   = bodies[i].GetRealVelocity();
            for (int axis = X; axis <= Z; ++axis) {
                acc.minPoint[axis] -= (std::max)(moved[axis], 0.f);
                acc.maxPoint[axis] -= (std::min)(moved[axis], 0.f);
            }
        }
    });

    // SpatialHash への登録は EntityId の順。走査したスレッドや順番によらず、毎フレーム同じ並びになる
    const auto& entities = entityRepo->GetEntities();
    {
    PROFILE_SCOPE("Collision.Insert");
    insertedIds_.clear();
    for (EntityId id = 0; id < capacity; ++id) {
        const EntityAABBAccum& acc = aabbScratch_[id];
        if (acc.hasCollider && (acc.maxPoint - acc.minPoint).lengthSq() > 0.0f) {
            insertedIds_.push_back(id);
        }
    }
    const uint32_t insertedCount = static_cast<uint32_t>(insertedIds_.size());
    spatialHash_.Resize(insertedCount);
    insertedBounds_.resize(insertedCount);
    jobs->ParallelFor(insertedCount, 512, [&](uint32_t _begin, uint32_t _end, uint32_t) {
        for (uint32_t i = _begin; i < _end; ++i) {
            const EntityAABBAccum& acc = aabbScratch_[insertedIds_[i]];
            Bounds::AABB entityAABB;
            entityAABB.center   = (acc.minPoint + acc.maxPoint) * 0.5f;
            entityAABB.halfSize = (acc.maxPoint - acc.minPoint) * 0.5f;
            spatialHash_.SetItem(i, entities[insertedIds_[i]].GetHandle(), entityAABB);
            // 中心 ± 半径の丸めで、ぎりぎり触れているペアを捨てないための余白[m]
            constexpr float kSlack = 0.001f;
            const Vec3f slack(kSlack, kSlack, kSlack);
            insertedBounds_[i] = {acc.minPoint - slack, acc.maxPoint + slack};
        }
    });
    }

    // 同じセルにいて、包含AABBも重なっているペアだけを残す。候補の大半はここで落ちるので、
    // 候補を一度配列に書き出さずにその場で調べる
    {
    PROFILE_SCOPE("Collision.Pairs"); // 並べ替えは中の Collision.Sort に分かれる
    spatialHash_.Build();

    pairBuffers_.resize(jobs->GetThreadCount());
    for (PairBuffer& buffer : pairBuffers_) {
        buffer.pairs.clear();
        buffer.candidateCount = 0;
    }
    const uint32_t cellCount = spatialHash_.GetCellCount();
    // 少数が狭い所に固まることもあるので、分けるかどうかはセルの数ではなく登録数で決める
    // ponytail: 1 つのセルは 1 スレッドが受け持つ。1 セルに数千体集まって偏るなら、セルを小さくする
    constexpr size_t kParallelItems = 256;
    const uint32_t minCells         = insertedIds_.size() < kParallelItems ? cellCount : 1;
    jobs->ParallelFor(cellCount, minCells, [&](uint32_t _begin, uint32_t _end, uint32_t _worker) {
        PairBuffer& buffer      = pairBuffers_[_worker];
        uint64_t candidateCount = 0; // 1 組ごとに共有の配列へ書かないよう、手元で数えてから足す
        spatialHash_.ForEachPair(_begin, _end, [&](uint32_t _a, uint32_t _b) {
            ++candidateCount;
            if (insertedBounds_[_a].Overlaps(insertedBounds_[_b])) {
                buffer.pairs.emplace_back(_a, _b);
            }
        });
        buffer.candidateCount += candidateCount;
    });

    // どのスレッドがどのセルを取ったかは毎回変わるので、並べ直して判定の順番を固定する
    collisionPairs_.clear();
    [[maybe_unused]] uint64_t candidateCount = 0;
    for (const PairBuffer& buffer : pairBuffers_) {
        collisionPairs_.insert(collisionPairs_.end(), buffer.pairs.begin(), buffer.pairs.end());
        candidateCount += buffer.candidateCount;
    }
    std::sort(collisionPairs_.begin(), collisionPairs_.end());
    PROFILE_COUNT_ADD("Collision.CandidatePairs", candidateCount);
    }

    // 残ったペアの形状どうしを判定する。
    // 1 スレッドなのは、当たると両方のコライダーと押し戻し情報の表に書くため(同じ Entity が複数のペアに出てくる)
    {
    PROFILE_SCOPE("Collision.Narrow");
    for (const auto& [a, b] : collisionPairs_) {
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
