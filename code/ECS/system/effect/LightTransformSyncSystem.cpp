#include "LightTransformSyncSystem.h"

/// ECS
#include "system/QuerySystem.h"
// component
#include "component/material/light/PointLight.h"
#include "component/material/light/SpotLight.h"
#include "component/transform/Transform.h"

using namespace OriGine;

void LightTransformSyncSystem::Update() {
    // PointLight の位置を Transform から同期
    QueryDetail::ForEachRow<PointLight, Transform>(*GetComponentRepository(), [](EntityId, PointLight& _light, Transform& _transform) {
        if (_light.targetTransformIndex < 0) {
            return;
        }
        _light.pos = _transform.GetWorldTranslate();
    });

    // SpotLight の位置・方向を Transform から同期
    QueryDetail::ForEachRow<SpotLight, Transform>(*GetComponentRepository(), [](EntityId, SpotLight& _light, Transform& _transform) {
        if (_light.targetTransformIndex < 0) {
            return;
        }
        _light.pos       = _transform.GetWorldTranslate();
        _light.direction = Vec3f::Normalize(_transform.FrontVector());
    });
}
