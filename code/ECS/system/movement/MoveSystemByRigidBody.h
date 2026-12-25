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
    /// 1行分(Translate + Rigidbody)の物理移動を計算し、Translateを更新する。
    /// QuerySystem(CRTP)から静的に呼ばれるので public かつ非 virtual。
    /// </summary>
    void UpdateEntity(EntityId _id, Translate& _translate, Rigidbody& _rigidbody);

protected:
    /// <summary>
    /// 重力加速度の設定値
    /// </summary>
    SerializedField<float> gravity_ = SerializedField<float>("Settings", "Physics", "Gravity");
};

} // namespace OriGine
