#pragma once

/// parent
#include "system/ISystem.h"

/// stl
#include <vector>

/// collision
#include "SpatialHash.h"

/// DLL境界
#include "OriGineApi.h"

namespace OriGine {

class AABBCollider;
class SphereCollider;
class OBBCollider;
class CapsuleCollider;
class SegmentCollider;
class RayCollider;
class CollisionPushBackInfo;
class ICollider;
class Rigidbody;

/// <summary>
/// 衝突判定システム
/// </summary>
class ORIGINE_API CollisionCheckSystem
    : public ISystem {
public:
    /// <summary>
    /// コンストラクタ
    /// </summary>
    CollisionCheckSystem();

    /// <summary>
    /// デストラクタ
    /// </summary>
    ~CollisionCheckSystem();

    /// <summary>
    /// 初期化
    /// </summary>
    void Initialize() override;

    /// <summary>
    /// 全体の衝突判定更新
    /// </summary>
    void Update() override;

    /// <summary>
    /// 終了処理
    /// </summary>
    void Finalize() override;

protected:
    /// <summary>
    /// エンティティペア間の衝突判定を行う。1フレームの動きが大きければ、最初に触れた時刻まで戻して判定する
    /// </summary>
    /// <param name="_aId">Aの EntityId(colliderRefs_ の添字)</param>
    /// <param name="_bId">Bの EntityId(colliderRefs_ の添字)</param>
    void CheckEntityPair(EntityId _aId, EntityId _bId, const EntityHandle& _aEntity, const EntityHandle& _bEntity);

    /// <summary>
    /// このペアが最初に触れる時刻(0〜1)。動きが小さい、または通り道で触れないなら 1 より大きい値
    /// </summary>
    float FindContactTime(EntityId _aId, EntityId _bId);

protected:
    /// <summary>
    /// Entity ごとのコンポーネントへのポインタ表(1 Entity に同じ型は1個なので、ポインタ or null で足りる)。
    /// 候補ペアごとに GetComponent を12回引くのをやめ、Update の Chunk 走査で一度だけ埋める。
    /// Update 中は構造変更(Add/Remove)をしないので、Chunk 内のポインタは安定している
    /// </summary>
    struct EntityColliderRefs {
        AABBCollider* aabb               = nullptr;
        SphereCollider* sphere           = nullptr;
        OBBCollider* obb                 = nullptr;
        CapsuleCollider* capsule         = nullptr;
        SegmentCollider* segment         = nullptr;
        RayCollider* ray                 = nullptr;
        CollisionPushBackInfo* pushBack  = nullptr;
        const Rigidbody* body            = nullptr;
    };
    // 毎フレーム全 Entity 分を消すので、キャッシュライン1本に収める(80 バイトだと 5 万体で衝突全体が 1 割遅くなった)
    static_assert(sizeof(EntityColliderRefs) == 64);

    /// <summary>この1フレームで動いた量(移動システムによる分と、確定した押し戻しの分)</summary>
    Vec3f GetMoved(EntityId _id) const;

    /// <summary>
    /// Entity ごとの包含AABBの作業領域(コライダー型ごとの走査結果を合成する)
    /// </summary>
    struct EntityAABBAccum {
        bool hasCollider = false;
        Vec3f minPoint{};
        Vec3f maxPoint{};
    };

    /// <summary>
    /// 空間ハッシュ
    /// </summary>
    SpatialHash spatialHash_;

    /// <summary>
    /// 包含AABBが重なっているペア(SpatialHash への登録順の添字)
    /// </summary>
    std::vector<std::pair<uint32_t, uint32_t>> collisionPairs_;

    /// <summary>
    /// 高速に動いて触れたペア(触れた時刻, collisionPairs_ の添字)
    /// </summary>
    std::vector<std::pair<float, uint32_t>> sweptPairs_;

    /// <summary>
    /// スレッドごとの書き込み先。
    /// padding は、隣のスレッドの vector の管理情報と同じキャッシュラインに載せないため(フォルスシェアリング対策)
    /// </summary>
    struct WorkerBuffer {
        std::vector<ICollider*> touched; // 前フレームに誰かと当たっていたコライダー(終了処理が要るもの)
        std::vector<std::pair<uint32_t, uint32_t>> pairs;
        uint64_t candidateCount = 0; // AABB で落とす前の候補の数(計測用)
        char padding[64]{};
    };
    std::vector<WorkerBuffer> workerBuffers_;

    /// <summary>
    /// EntityId の区間ごとの、SpatialHash への登録先の先頭
    /// </summary>
    std::vector<uint32_t> insertOffsets_;

    /// <summary>
    /// SpatialHash への登録順の添字 → EntityId
    /// </summary>
    std::vector<EntityId> insertedIds_;

    /// <summary>
    /// SpatialHash への登録順の添字 → 包含AABB(丸め誤差のぶん広げてある)。
    /// 候補ペアの大半は離れているので、コライダーを触る前にこの詰まった配列だけで捨てる
    /// </summary>
    struct EntityBounds {
        Vec3f minPoint{};
        Vec3f maxPoint{};

        bool Overlaps(const EntityBounds& _other) const {
            return minPoint[X] <= _other.maxPoint[X] && _other.minPoint[X] <= maxPoint[X]
                && minPoint[Y] <= _other.maxPoint[Y] && _other.minPoint[Y] <= maxPoint[Y]
                && minPoint[Z] <= _other.maxPoint[Z] && _other.minPoint[Z] <= maxPoint[Z];
        }
    };
    std::vector<EntityBounds> insertedBounds_;

    /// <summary>
    /// EntityId 添字のコンポーネントポインタ表。毎フレーム作り直すが容量は保持する
    /// </summary>
    std::vector<EntityColliderRefs> colliderRefs_;

    /// <summary>
    /// 高速な衝突を解決して、この後の押し戻しで動く予定の量(EntityId 添字)。同じ Entity の残りの判定は、動いた後の位置で行う。
    /// 書いた欄だけを correctedIds_ に控えて消すので、フレームの始めは常に全て 0
    /// </summary>
    std::vector<Vec3f> corrections_;
    std::vector<EntityId> correctedIds_;

    /// <summary>
    /// EntityId 添字の包含AABB作業領域
    /// </summary>
    std::vector<EntityAABBAccum> aabbScratch_;
};

} // namespace OriGine
