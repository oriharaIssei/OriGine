#include "CollisionCheckSystem.h"

/// stl
#include <algorithm>
#include <cfloat>
#include <type_traits>
#include <utility>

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
#include "system/collision/CollisionSweep.h"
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
/// _mask を持つ全 Archetype の全 Chunk に _fn(archetype, chunk, worker) を呼ぶ。Chunk 単位で全スレッドに手分けする
/// </summary>
template <typename Fn>
void ParallelForEachChunk(ComponentRepository& _repo, const ComponentMask& _mask, Fn&& _fn) {
    _repo.ForEachArchetype(_mask, [&](Archetype& _archetype) {
        const uint32_t minChunks = 1024 / (std::max)(_archetype.chunkCapacity_, 1u); // 1024 行までは分けない
        JobSystem::GetInstance()->ParallelFor(static_cast<uint32_t>(_archetype.chunks_.size()), minChunks, [&](uint32_t _begin, uint32_t _end, uint32_t _worker) {
            for (uint32_t i = _begin; i < _end; ++i) {
                _fn(_archetype, _archetype.chunks_[i], _worker);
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
    ParallelForEachChunk(*_scene->GetComponentRepositoryRef(), _mask, [&](Archetype& _archetype, Chunk* _chunk, uint32_t _worker) {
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
            _fn(colliders[i], ids[i], matrices ? &matrices[i].value : nullptr, worldRotate, _worker);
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
    corrections_.resize(capacity, Vec3f(0.f, 0.f, 0.f));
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
    ParallelForEachChunk(*repo, collPushbackInfoMask, [&](Archetype& _archetype, Chunk* _chunk, uint32_t) {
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
    workerBuffers_.resize(jobs->GetThreadCount());
    for (WorkerBuffer& buffer : workerBuffers_) {
        buffer.touched.clear();
        buffer.pairs.clear();
        buffer.candidateCount = 0;
    }
    forAllColliders([&](auto& _collider, EntityId _id, const Matrix4x4* _world, const Quaternion* _worldRotate, uint32_t _worker) {
        _collider.SetParent(_world, _worldRotate);
        _collider.StartCollision();
        if (_collider.HasPreviousCollision()) {
            workerBuffers_[_worker].touched.push_back(&_collider);
        }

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

    // 動く物体は前フレームの位置まで箱を広げる。今の位置だけで絞り込むと、1フレームで通り抜けた相手が候補に残らない
    static const ComponentMask bodyMask = BuildComponentMask<Rigidbody>();
    ParallelForEachChunk(*repo, bodyMask, [&](Archetype& _archetype, Chunk* _chunk, uint32_t) {
        const Rigidbody* bodies = reinterpret_cast<const Rigidbody*>(_chunk->buffer_ + _archetype.componentOffsets_[GetComponentTypeId<Rigidbody>()]);
        auto ids                = _archetype.GetEntityIds(_chunk);
        for (uint32_t i = 0; i < _chunk->entityCount_; ++i) {
            EntityAABBAccum& acc = aabbScratch_[ids[i]];
            if (!acc.hasCollider || !bodies[i].IsActive()) {
                continue; // 止めた Rigidbody の RealVelocity には、止める前の値が残っている
            }
            colliderRefs_[ids[i]].body = &bodies[i];
            const Vec3f& moved         = bodies[i].GetRealVelocity();
            for (int axis = X; axis <= Z; ++axis) {
                acc.minPoint[axis] -= (std::max)(moved[axis], 0.f);
                acc.maxPoint[axis] -= (std::min)(moved[axis], 0.f);
            }
        }
    });

    // SpatialHash への登録は EntityId の順。走査したスレッドや順番によらず、毎フレーム同じ並びになる
    {
    PROFILE_SCOPE("Collision.Insert");
    // 区間ごとに登録する数を数えて書き込む先頭を決めてから、全区間を同時に埋める
    constexpr EntityId kBlockSize = 1024;
    const uint32_t blockCount     = (capacity + kBlockSize - 1) / kBlockSize;
    const auto isInserted         = [](const EntityAABBAccum& _acc) {
        return _acc.hasCollider && (_acc.maxPoint - _acc.minPoint).lengthSq() > 0.0f;
    };
    insertOffsets_.resize(blockCount);
    jobs->ParallelFor(blockCount, 1, [&](uint32_t _begin, uint32_t _end, uint32_t) {
        for (uint32_t block = _begin; block < _end; ++block) {
            const auto first      = aabbScratch_.begin() + block * kBlockSize;
            const auto last       = aabbScratch_.begin() + (std::min)((block + 1) * kBlockSize, capacity);
            insertOffsets_[block] = static_cast<uint32_t>(std::count_if(first, last, isInserted));
        }
    });
    uint32_t insertedCount = 0;
    for (uint32_t& offset : insertOffsets_) {
        insertedCount += std::exchange(offset, insertedCount);
    }
    insertedIds_.resize(insertedCount);
    insertedBounds_.resize(insertedCount);
    spatialHash_.Resize(insertedCount);
    jobs->ParallelFor(blockCount, 1, [&](uint32_t _begin, uint32_t _end, uint32_t) {
        for (uint32_t block = _begin; block < _end; ++block) {
            uint32_t slot = insertOffsets_[block];
            for (EntityId id = block * kBlockSize; id < (std::min)((block + 1) * kBlockSize, capacity); ++id) {
                const EntityAABBAccum& acc = aabbScratch_[id];
                if (!isInserted(acc)) {
                    continue;
                }
                Bounds::AABB entityAABB;
                entityAABB.center   = (acc.minPoint + acc.maxPoint) * 0.5f;
                entityAABB.halfSize = (acc.maxPoint - acc.minPoint) * 0.5f;
                spatialHash_.SetItem(slot, entityAABB);
                // 中心 ± 半径の丸めで、ぎりぎり触れているペアを捨てないための余白[m]
                constexpr float kSlack = 0.001f;
                const Vec3f slack(kSlack, kSlack, kSlack);
                insertedBounds_[slot] = {acc.minPoint - slack, acc.maxPoint + slack};
                insertedIds_[slot]    = id;
                ++slot;
            }
        }
    });
    }

    // 同じセルにいて、包含AABBも重なっているペアだけを残す。候補の大半はここで落ちるので、
    // 候補を一度配列に書き出さずにその場で調べる
    {
    PROFILE_SCOPE("Collision.Pairs"); // 並べ替えは中の Collision.Sort に分かれる
    spatialHash_.Build();

    const uint32_t cellCount = spatialHash_.GetCellCount();
    // 少数が狭い所に固まることもあるので、分けるかどうかはセルの数ではなく登録数で決める
    // ponytail: 1 つのセルは 1 スレッドが受け持つ。1 セルに数千体集まって偏るなら、セルを小さくする
    constexpr size_t kParallelItems = 256;
    const uint32_t minCells         = insertedIds_.size() < kParallelItems ? cellCount : 1;
    jobs->ParallelFor(cellCount, minCells, [&](uint32_t _begin, uint32_t _end, uint32_t _worker) {
        WorkerBuffer& buffer    = workerBuffers_[_worker];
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
    for (const WorkerBuffer& buffer : workerBuffers_) {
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
    // ハンドルは Entity 本体にある。登録時に全員ぶん読むとキャッシュミスが並ぶので、残ったペアの分だけここで引く
    const auto& entities = entityRepo->GetEntities();
    const auto checkPair = [&](uint32_t _index) {
        const EntityId a = insertedIds_[collisionPairs_[_index].first];
        const EntityId b = insertedIds_[collisionPairs_[_index].second];
        CheckEntityPair(a, b, entities[a].GetHandle(), entities[b].GetHandle());
    };
    const uint32_t pairCount = static_cast<uint32_t>(collisionPairs_.size());

    // 高速に動いて触れたペアを、触れた順に片付ける。壁が2枚並んでいるとき、手前で止まった後の動きで
    // 奥を調べ直さないと、届いていないはずの奥の壁からも押し戻されて位置が狂う
    sweptPairs_.clear();
    for (uint32_t i = 0; i < pairCount; ++i) {
        if (const float time = FindContactTime(insertedIds_[collisionPairs_[i].first], insertedIds_[collisionPairs_[i].second]); time <= 1.f) {
            sweptPairs_.emplace_back(time, i);
        }
    }
    std::sort(sweptPairs_.begin(), sweptPairs_.end());
    for (const auto& [time, index] : sweptPairs_) {
        checkPair(index);
        collisionPairs_[index].second = collisionPairs_[index].first; // 済みの印(自分自身とのペアは元々無い)
    }
    for (uint32_t i = 0; i < pairCount; ++i) {
        if (collisionPairs_[i].first != collisionPairs_[i].second) {
            checkPair(i);
        }
    }
    for (const EntityId id : correctedIds_) {
        corrections_[id] = Vec3f(0.f, 0.f, 0.f);
    }
    correctedIds_.clear();
    }

    // 衝突判定の記録終了処理。前フレームに誰かと当たっていたコライダーだけでよいので、
    // 全コライダーをメモリから読み直さず、開始処理で控えた分だけを回る
    for (const WorkerBuffer& buffer : workerBuffers_) {
        for (ICollider* collider : buffer.touched) {
            collider->EndCollision();
        }
    }
}

/// <summary>
/// 終了処理
/// </summary>
void CollisionCheckSystem::Finalize() {}

Vec3f CollisionCheckSystem::GetMoved(EntityId _id) const {
    const Rigidbody* body = colliderRefs_[_id].body;
    return body ? Vec3f(body->GetRealVelocity() + corrections_[_id]) : corrections_[_id];
}

namespace {

/// <summary>連続判定の対象か。Ray は元から長さがあり、動きで通り抜けることが無いので除く</summary>
template <typename Shape>
constexpr bool kIsSweepable = !std::is_same_v<std::remove_cvref_t<Shape>, Bounds::Ray>;

/// <summary>
/// 2つの Entity が持つコライダーの全組み合わせのうち、判定の対象になるものに _fn(colliderA, colliderB) を呼ぶ
/// </summary>
template <typename Refs, typename Fn>
void ForEachColliderPair(const Refs& _a, const Refs& _b, Fn&& _fn) {
    const auto visitB = [&](auto* _colliderA) {
        if (!_colliderA || !_colliderA->IsActive()) {
            return;
        }
        const auto visit = [&](auto* _colliderB) {
            // CanCollideWith でカテゴリによる絞り込みを行う
            if (_colliderB && _colliderB->IsActive() && _colliderA->CanCollideWith(*_colliderB)) {
                _fn(*_colliderA, *_colliderB);
            }
        };
        visit(_b.aabb);
        visit(_b.sphere);
        visit(_b.obb);
        visit(_b.capsule);
        visit(_b.segment);
        visit(_b.ray);
    };
    visitB(_a.aabb);
    visitB(_a.sphere);
    visitB(_a.obb);
    visitB(_a.capsule);
    visitB(_a.segment);
    visitB(_a.ray);
}

/// <summary>
/// B から見て _moved だけ動いてきた A が、B に最初に触れる時刻。動きが小さい、触れない、または離れていくところなら false。
/// _a は動いた後の位置
/// </summary>
template <typename ShapeA, typename ShapeB>
bool Sweep(Scene* _scene, const ShapeA& _a, const ShapeB& _b, const Vec3f& _moved, float& _outTime) {
    using namespace CollisionSweep;
    if (IsSlow(_a, _b, _moved)) {
        return false;
    }
    const auto overlaps = [&](const ShapeA& _posed) { return CheckCollisionPair<>(_scene, EntityRef{}, EntityRef{}, _posed, _b, nullptr, nullptr); };
    if (!FindFirstContact(_a, _b, _moved, overlaps, _outTime)) {
        return false;
    }
    // 前フレームから触れていて離れていくところなら、当たりではない。触れた位置での押し戻しの向きで見分ける
    // 床に乗った箱のように、ちょうど接しているだけだと向きが出ないので、その時は 1mm ずつ進めて見直す
    const float nudge = 1e-3f / _moved.length();
    for (int i = 0; i < 3; ++i) {
        const float time = (std::min)(_outTime + nudge * static_cast<float>(i), 1.f);
        CollisionPushBackInfo infoA, infoB;
        infoA.SetPushBackType(CollisionPushBackType::PushBack);
        infoB.SetPushBackType(CollisionPushBackType::PushBack);
        CheckCollisionPair<>(_scene, EntityRef{}, EntityRef{}, Translated(_a, _moved * (time - 1.f)), _b, &infoA, &infoB);
        const CollisionPushBackInfo::Info* info = infoA.FindCollisionInfo(EntityRef{});
        if (info && info->collVec.lengthSq() > 0.f) {
            _outTime = time;
            return info->collVec.dot(_moved) < 0.f;
        }
    }
    return _outTime > 0.f; // 線分のように押し戻しを出さない形。始めから触れていた分は当たりとしない
}

/// <summary>
/// 触れた時刻の位置で当たりを登録し、そこから先に進んでしまった分も押し戻しに足す。
/// 足すのは面に向かう成分だけなので、面に沿った動きは残る(壁に沿って滑る)
/// </summary>
/// <param name="_aAtContact">触れた時刻の A の形</param>
/// <param name="_overshoot">触れた後に進んだ量(B から見た A)</param>
/// <param name="_correctionA">A がこの押し戻しで動く予定の量を足す先</param>
template <typename Refs, typename ShapeA, typename ShapeB>
void HitAtContact(Scene* _scene, EntityRef _aRef, EntityRef _bRef, Refs& _a, Refs& _b, const ShapeA& _aAtContact, const ShapeB& _shapeB, const Vec3f& _overshoot, Vec3f& _correctionA, Vec3f& _correctionB) {
    // 同じ相手と別のコライダーですでに当たっていれば、その押し戻しに足し合わせる
    const auto previousOf = [](CollisionPushBackInfo* _info, EntityRef _other) {
        const CollisionPushBackInfo::Info* info = _info ? _info->FindCollisionInfo(_other) : nullptr;
        return info ? info->collVec : Vec3f(0.f, 0.f, 0.f);
    };
    const Vec3f previousA = previousOf(_a.pushBack, _bRef);
    const Vec3f previousB = previousOf(_b.pushBack, _aRef);

    CheckCollisionPair<>(_scene, _aRef, _bRef, _aAtContact, _shapeB, _a.pushBack, _b.pushBack);
    if (!_a.pushBack || !_b.pushBack) {
        return; // 押し戻しの設定が無い。当たったことだけを使う
    }
    // 押し戻される側かどうかは、相手の設定で決まる
    const bool pushesA = _b.pushBack->GetPushBackType() != CollisionPushBackType::None;
    const bool pushesB = _a.pushBack->GetPushBackType() != CollisionPushBackType::None;
    CollisionPushBackInfo::Info* infoA = _a.pushBack->FindCollisionInfo(_bRef);
    CollisionPushBackInfo::Info* infoB = _b.pushBack->FindCollisionInfo(_aRef);
    if (!infoA || !infoB || (!pushesA && !pushesB)) {
        return;
    }
    const Vec3f normal = infoA->collVec.normalize();
    const float share  = pushesA && pushesB ? 0.5f : 1.f; // どちらも押し戻されるなら半分ずつ
    const Vec3f back   = normal * ((std::max)(-_overshoot.dot(normal), 0.f) * share);
    if (pushesA) {
        const Vec3f push = infoA->collVec + back;
        _correctionA += push;
        infoA->collVec = previousA + push;
    }
    if (pushesB) {
        const Vec3f push = infoB->collVec - back;
        _correctionB += push;
        infoB->collVec = previousB + push;
    }
}

} // namespace

float CollisionCheckSystem::FindContactTime(EntityId _aId, EntityId _bId) {
    const EntityColliderRefs& a = colliderRefs_[_aId];
    const EntityColliderRefs& b = colliderRefs_[_bId];
    float first                 = FLT_MAX;
    if (!a.body && !b.body) {
        return first;
    }
    const Vec3f moved = GetMoved(_aId) - GetMoved(_bId);
    ForEachColliderPair(a, b, [&](auto& _colliderA, auto& _colliderB) {
        if constexpr (kIsSweepable<decltype(_colliderA.GetWorldShape())> && kIsSweepable<decltype(_colliderB.GetWorldShape())>) {
            if (float time = 0.f; Sweep(GetScene(), _colliderA.GetWorldShape(), _colliderB.GetWorldShape(), moved, time)) {
                first = (std::min)(first, time);
            }
        }
    });
    return first;
}

/// <summary>
/// エンティティペア間の衝突判定を行う
/// </summary>
void CollisionCheckSystem::CheckEntityPair(EntityId _aId, EntityId _bId, const EntityHandle& _aEntity, const EntityHandle& _bEntity) {
    Scene* scene = GetScene();
    // uuid ではなく世代付きの参照を渡す(押し戻しで相手の Rigidbody を引くとき、uuid だと組ごとにハッシュ検索になる)
    const EntityRef aRef = GetEntityRef(_aId);
    const EntityRef bRef = GetEntityRef(_bId);

    // Update で埋めたポインタ表を引くだけ(ハッシュ検索や Archetype 検索は行わない)
    EntityColliderRefs& a = colliderRefs_[_aId];
    EntityColliderRefs& b = colliderRefs_[_bId];

    ForEachColliderPair(a, b, [&](auto& _colliderA, auto& _colliderB) {
        const auto& shapeA = _colliderA.GetWorldShape();
        const auto& shapeB = _colliderB.GetWorldShape();
        bool isHit         = false;
        if constexpr (kIsSweepable<decltype(shapeA)> && kIsSweepable<decltype(shapeB)>) {
            const Vec3f moved  = GetMoved(_aId) - GetMoved(_bId);
            const Vec3f offset = corrections_[_aId] - corrections_[_bId];
            const auto current = CollisionSweep::Translated(shapeA, offset);
            if (float time = 0.f; Sweep(scene, current, shapeB, moved, time)) {
                isHit = true;
                HitAtContact(scene, aRef, bRef, a, b, CollisionSweep::Translated(current, moved * (time - 1.f)), shapeB, moved * (1.f - time), corrections_[_aId], corrections_[_bId]);
                correctedIds_.push_back(_aId);
                correctedIds_.push_back(_bId);
            } else {
                isHit = CheckCollisionPair<>(scene, aRef, bRef, current, shapeB, a.pushBack, b.pushBack);
            }
        } else {
            isHit = CheckCollisionPair<>(scene, aRef, bRef, shapeA, shapeB, a.pushBack, b.pushBack);
        }
        if (isHit) {
            // 「今フレームこの相手と衝突した」という状態を記録する(EndCollisionでの前フレーム比較に使う)
            _colliderA.SetCollisionState(_bEntity);
            _colliderB.SetCollisionState(_aEntity);
            PROFILE_COUNT("Collision.Hits");
        }
    });
}
