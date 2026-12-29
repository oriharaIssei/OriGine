#include "CameraInitialize.h"

/// manager
#include "camera/CameraManager.h"

/// ECS
// components
#include "component/transform/CameraTransform.h"
#include "component/transform/TransformComponents.h"

using namespace OriGine;

CameraInitialize::CameraInitialize() : QuerySystem(SystemCategory::Initialize) {}
CameraInitialize::~CameraInitialize() {}

/// <summary>
/// 初期化
/// </summary>
void CameraInitialize::Initialize() {}

/// <summary>
/// 終了処理
/// </summary>
void CameraInitialize::Finalize() {}

/// <summary>
/// エンティティの更新（カメラの初期化）
/// </summary>
/// <param name="_id">対象のEntityId</param>
/// <param name="_cameraTransform">対象のCameraTransform</param>
void CameraInitialize::UpdateEntity(EntityId _id, CameraTransform& _cameraTransform) {
    // Entity の姿勢があれば、同期(行列は TransformSystem が作る)
    const EntityRef ref  = GetEntityRef(_id);
    Rotate* rotate       = GetComponent<Rotate>(ref);
    Translate* translate = GetComponent<Translate>(ref);
    if (rotate && translate) {
        rotate->value    = _cameraTransform.rotate;
        translate->value = _cameraTransform.translate;
    }

    _cameraTransform.UpdateMatrix();
    CameraManager::GetInstance()->SetTransform(GetScene(), _cameraTransform);
    CameraManager::GetInstance()->DataConvertToBuffer(GetScene());

    // cameraAnimation

}
