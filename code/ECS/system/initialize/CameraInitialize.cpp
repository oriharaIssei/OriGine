#include "CameraInitialize.h"

/// manager
#include "camera/CameraManager.h"

/// ECS
// components
#include "component/transform/CameraTransform.h"
#include "component/transform/Transform.h"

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
    // transformがあれば、同期
    Transform* transform = GetComponent<Transform>(GetEntityRef(_id));
    if (transform) {
        transform->rotate    = _cameraTransform.rotate;
        transform->translate = _cameraTransform.translate;
        transform->UpdateMatrix();
    }

    _cameraTransform.UpdateMatrix();
    CameraManager::GetInstance()->SetTransform(GetScene(), _cameraTransform);
    CameraManager::GetInstance()->DataConvertToBuffer(GetScene());

    // cameraAnimation

}
