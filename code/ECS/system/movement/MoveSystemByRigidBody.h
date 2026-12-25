#pragma once
// parent
#include "system/QuerySystem.h"
#include "component/physics/Rigidbody.h"
#include "component/transform/TransformComponents.h"

/// util
#include "util/globalVariables/SerializedField.h"

/// DLL境界
#include "OriGineApi.h"

namespace OriGine {

/// <summary>
/// Rigidbodyコンポーネントによる物理挙動（移動・加速度・速度）をTranslateに反映するシステム
/// </summary>
class ORIGINE_API MoveSystemByRigidBody
    : public QuerySystem<MoveSystemByRigidBody, Translate, Rigidbody> {
public:
    /// <summary>
    /// コンストラクタ
    /// </summary>
    MoveSystemByRigidBody();

    /// <summary>
    /// デストラクタ
    /// </summary>
    ~MoveSystemByRigidBody();

    /// <summary>
    /// 初期化処理
    /// </summary>
    void Initialize() override;

    /// <summary>
    /// 終了処理
    /// </summary>
    void Finalize() override;

    /// <summary>
    /// 親なしと親ありを Archetype 単位で分けて走査する。
    /// 移動量を親基準に直す処理は親ありにしか要らず、行ごとの分岐を親なしの走査に入れないため
    /// </summary>
    void Update() override;

    /// <summary>
    /// 1行分(Translate + Rigidbody)の物理移動を計算し、Translateを更新する(親なし用)
    /// </summary>
    void UpdateEntity(EntityId _id, Translate& _translate, Rigidbody& _rigidbody);

protected:
    /// <summary>
    /// Rigidbody を1フレーム進め、ワールド基準の移動量を返す(非アクティブなら 0)
    /// </summary>
    Vec3f Advance(const Translate& _translate, Rigidbody& _rigidbody);

    /// <summary>
    /// 重力加速度の設定値
    /// </summary>
    SerializedField<float> gravity_ = SerializedField<float>("Settings", "Physics", "Gravity");
};

} // namespace OriGine
