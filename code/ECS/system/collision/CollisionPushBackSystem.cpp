#include "CollisionPushBackSystem.h"

/// ecs
#include "component/collision/CollisionPushBackInfo.h"
#include "component/physics/Rigidbody.h"
#include "component/transform/TransformComponents.h"
#include "scene/Scene.h"
#include "system/transform/TransformHierarchy.h"

#include "logger/Logger.h"

using namespace OriGine;

/// <summary>
/// 初期化
/// </summary>
void CollisionPushBackSystem::Initialize() {}

/// <summary>
/// 終了処理
/// </summary>
void CollisionPushBackSystem::Finalize() {}

/// <summary>
/// エンティティの押し戻し処理を行う
/// </summary>
/// <param name="_id">対象のEntityId</param>
/// <param name="_pushBackInfo">対象のCollisionPushBackInfo</param>
/// <param name="_translate">対象のTranslate</param>
void CollisionPushBackSystem::UpdateEntity(EntityId _id, CollisionPushBackInfo& _pushBackInfo, Translate& _translate) {
    if (_pushBackInfo.GetCollisionInfoMap().empty()) {
        return;
    }
    Vec3f pushBackSum = Vec3f(0.f, 0.f, 0.f);

    // PushBack処理
    for (auto& [entityID, info] : _pushBackInfo.GetCollisionInfoMap()) {

        switch (info.pushBackType) {
        case CollisionPushBackType::PushBack: {
            // ここでは単純に法線方向に押し戻す
            pushBackSum += info.collVec;

            break;
        }
        case CollisionPushBackType::Reflect: {
            pushBackSum += info.collVec;

            Rigidbody* rigidbody      = GetComponent<Rigidbody>(GetEntityRef(_id));
            Rigidbody* otherRigidbody = GetComponent<Rigidbody>(EntityHandle(entityID));

            if (rigidbody) {
                Vec3f velocity = rigidbody->GetVelocity();
                Vec3f normal   = info.collVec.normalize();

                float restitution = rigidbody->GetRestitution();
                if (otherRigidbody) {
                    restitution = std::max(restitution, otherRigidbody->GetRestitution());
                }

                velocity = Reflect(velocity, normal, restitution);

                rigidbody->SetVelocity(velocity);
            }
            break;
        }
        default:
            break;
        }
    }

    // 押し戻し量はワールド基準。親がいる行だけ親基準に直る
    _translate.value += GetScene()->GetTransformHierarchy()->ToParentSpace(GetEntityRef(_id), pushBackSum);
}
