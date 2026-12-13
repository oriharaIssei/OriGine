#pragma once
#include "system/QuerySystem.h"

#include "component/collision/CollisionPushBackInfo.h"
#include "component/transform/Transform.h"

namespace OriGine {

/// <summary>
/// 衝突判定後に押し戻し処理を行うシステム
/// </summary>
class CollisionPushBackSystem
    : public QuerySystem<CollisionPushBackSystem, CollisionPushBackInfo, Transform> {
public:
    /// <summary>
    /// コンストラクタ
    /// </summary>
    CollisionPushBackSystem()
        : QuerySystem(SystemCategory::Collision) {}

    /// <summary>
    /// デストラクタ
    /// </summary>
    ~CollisionPushBackSystem() {}

    /// <summary>
    /// 初期化
    /// </summary>
    void Initialize() override;

    /// <summary>
    /// 終了処理
    /// </summary>
    void Finalize() override;

    /// <summary>
    /// 1行分(CollisionPushBackInfo + Transform)の押し戻し処理を行う。
    /// QuerySystem(CRTP)から静的に呼ばれるので public かつ非 virtual。
    /// </summary>
    void UpdateEntity(EntityId _id, CollisionPushBackInfo& _pushBackInfo, Transform& _transform);
};

} // namespace OriGine
