#pragma once

#include "system/QuerySystem.h"
#include "component/effect/particle/emitter/ParticleSystem.h"

namespace OriGine {

/// <summary>
/// ParticleSystem の動作を管理するシステム
/// </summary>
class ParticleSystemWorkSystem
    : public QuerySystem<ParticleSystemWorkSystem, ParticleSystem> {
public:
    /// <summary>
    /// コンストラクタ
    /// </summary>
    ParticleSystemWorkSystem() : QuerySystem(SystemCategory::Effect) {}

    /// <summary>
    /// デストラクタ
    /// </summary>
    ~ParticleSystemWorkSystem() {}

    /// <summary>
    /// 初期化
    /// </summary>
    void Initialize() override;

    /// <summary>
    /// 終了処理
    /// </summary>
    void Finalize() override;

    /// <summary>
    /// 1行分(ParticleSystem)のエミッターを更新する。
    /// QuerySystem(CRTP)から静的に呼ばれるので public かつ非 virtual。
    /// </summary>
    void UpdateEntity(EntityId _id, ParticleSystem& _emitter);
};

} // namespace OriGine
