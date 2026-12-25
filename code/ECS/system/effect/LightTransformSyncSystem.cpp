#include "LightTransformSyncSystem.h"

/// ECS
#include "system/QuerySystem.h"
// component
#include "component/material/light/PointLight.h"
#include "component/material/light/SpotLight.h"
#include "component/transform/TransformComponents.h"
#include "scene/Scene.h"
#include "system/transform/TransformHierarchy.h"

using namespace OriGine;

void LightTransformSyncSystem::Update() {
    // PointLight の位置をワールド行列から同期
    QueryDetail::ForEachRow<PointLight, Matrix>(*GetComponentRepository(), [](EntityId, PointLight& _light, Matrix& _matrix) {
        if (_light.targetTransformIndex < 0) {
            return;
        }
        _light.pos = _matrix.GetWorldTranslate();
    });

    // SpotLight の位置・方向をワールド姿勢から同期
    const TransformHierarchy* hierarchy = GetScene()->GetTransformHierarchy();
    QueryDetail::ForEachRow<SpotLight, Matrix>(*GetComponentRepository(), [this, hierarchy](EntityId _id, SpotLight& _light, Matrix& _matrix) {
        if (_light.targetTransformIndex < 0) {
            return;
        }
        _light.pos = _matrix.GetWorldTranslate();
        if (const Quaternion* rotate = hierarchy->GetWorldRotate(GetEntityRef(_id))) {
            _light.direction = Vec3f::Normalize(rotate->RotateVector(axisZ));
        }
    });
}
