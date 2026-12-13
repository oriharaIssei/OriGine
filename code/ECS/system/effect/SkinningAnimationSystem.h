#pragma once
#include "system/QuerySystem.h"
#include "component/animation/SkinningAnimationComponent.h"

/// stl
#include <memory>

namespace OriGine {
//// 前方宣言
/// engine
// directX12Object
struct PipelineStateObj;
class DxCommand;

/// <summary>
/// SkinningAnimation を再生するシステム
/// </summary>
class SkinningAnimationSystem
    : public QuerySystem<SkinningAnimationSystem, SkinningAnimationComponent> {
public:
    /// <summary>
    /// コンストラクタ
    /// </summary>
    SkinningAnimationSystem();

    /// <summary>
    /// デストラクタ
    /// </summary>
    ~SkinningAnimationSystem() override;

    /// <summary>
    /// 初期化
    /// </summary>
    void Initialize() override;

    /// <summary>
    /// 終了処理
    /// </summary>
    void Finalize() override;

    /// <summary>
    /// 1行分(SkinningAnimationComponent)のスキニングアニメーションを更新する。
    /// QuerySystem(CRTP)から静的に呼ばれるので public かつ非 virtual。
    /// 同じ Entity の ModelMeshRenderer は GetComponent で引く(再生中だけ必要で、無ければログを出す従来の挙動を保つため Ts には入れない)。
    /// </summary>
    void UpdateEntity(EntityId _id, SkinningAnimationComponent& _animationComponent);

protected:
    /// <summary>
    /// PSOを生成する
    /// </summary>
    void CreatePSO();

    /// <summary>
    /// コンピュートシェーダーを開始する
    /// </summary>
    void StartCS();

    /// <summary>
    /// コンピュートシェーダーを実行する
    /// </summary>
    void ExecuteCS();

private:
    std::unique_ptr<DxCommand> dxCommand_ = nullptr;
    PipelineStateObj* pso_                = nullptr;

    // rootParameter indices
    const int32_t kOutputVertexBufferIndex_        = 0;
    const int32_t kInputVertexBufferIndex_         = 1;
    const int32_t kMatrixPaletteBufferIndex_       = 2;
    const int32_t kVertexInfluenceBufferIndex_     = 3;
    const int32_t kSkinningInformationBufferIndex_ = 4;
};

} // namespace OriGine
