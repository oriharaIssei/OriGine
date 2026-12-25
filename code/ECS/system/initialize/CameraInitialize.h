#pragma once

#include "system/QuerySystem.h"
#include "component/transform/CameraTransform.h"

namespace OriGine {

/// <summary>
/// シーン初期化時にカメラを指定したCameraTransformで初期化するシステム
/// </summary>
class CameraInitialize
    : public QuerySystem<CameraInitialize, CameraTransform> {
public:
    CameraInitialize();
    ~CameraInitialize() override;

    /// <summary>
    /// 初期化
    /// </summary>
    void Initialize() override;

    /// <summary>
    /// 終了処理
    /// </summary>
    void Finalize() override;

    /// <summary>
    /// 1行分(CameraTransform)のカメラ初期化。
    /// QuerySystem(CRTP)から静的に呼ばれるので public かつ非 virtual。Rotate / Translate は持っていれば同期する(任意)。
    /// </summary>
    void UpdateEntity(EntityId _id, CameraTransform& _cameraTransform);
};

} // namespace OriGine
