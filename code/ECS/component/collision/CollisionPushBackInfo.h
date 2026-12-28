#pragma once

#include "component/IComponent.h"
#include "entity/EntityRef.h"
/// stl
#include <unordered_map>
/// math
#include <math/Vector3.h>

/// DLL境界
#include "OriGineApi.h"

namespace OriGine {

/// <summary>
/// 衝突発生時にエンティティへどう反応させるかを表す種別。
/// </summary>
enum class CollisionPushBackType {
    None     = 0,
    PushBack = 1, // 衝突時に押し戻す
    Reflect  = 2, // 衝突時に反射する

    Count
};
/// <summary>
/// CollisionPushBackType を表示用の文字列に変換する。
/// </summary>
/// <param name="_type">変換対象の種別</param>
/// <returns>種別名の文字列</returns>
ORIGINE_API const char* GetCollisionPushBackTypeName(CollisionPushBackType _type);

/// <summary>
/// 衝突時の押し戻し挙動と、エンティティごとの衝突情報を保持するコンポーネント。
/// </summary>
class ORIGINE_API CollisionPushBackInfo
    : public IComponent {
    friend ORIGINE_API void to_json(nlohmann::json& _j, const CollisionPushBackInfo& _comp);
    friend ORIGINE_API void from_json(const nlohmann::json& _j, CollisionPushBackInfo& _comp);

public:
    void Initialize(Scene* /*_scene*/, const EntityHandle& /*_entity*/) {}
    void Finalize();

    void Edit(Scene* _scene, const EntityHandle& _entity, const std::string& _parentLabel);

    /// <summary>
    /// 蓄積した衝突情報をすべて破棄する。
    /// </summary>
    void ClearInfo();

public:
    /// <summary>
    /// 1件の衝突で発生した押し戻し情報。
    /// </summary>
    struct Info {
        CollisionPushBackType pushBackType; // この衝突に適用する挙動
        Vec3f collVec; // 衝突ベクトル
        Vec3f collFaceNormal; // 衝突面の法線ベクトル
        Vec3f collPoint; // 衝突点
    };

private:
    CollisionPushBackType pushBackType_ = CollisionPushBackType::None; // 衝突時の挙動
    std::unordered_map<EntityRef, Info> collisionInfoMap_; // 衝突相手エンティティごとの衝突情報

public:
    CollisionPushBackType GetPushBackType() const { return pushBackType_; }
    void SetPushBackType(CollisionPushBackType _type) { pushBackType_ = _type; }

    const std::unordered_map<EntityRef, Info>& GetCollisionInfoMap() const { return collisionInfoMap_; }
    void SetCollisionInfoMap(const std::unordered_map<EntityRef, Info>& _map) { collisionInfoMap_ = _map; }
    void AddCollisionInfo(EntityRef _other, const Info& _info) {
        collisionInfoMap_[_other] = _info;
    }
    /// <summary>_other との衝突情報。無ければ nullptr</summary>
    Info* FindCollisionInfo(EntityRef _other) {
        const auto itr = collisionInfoMap_.find(_other);
        return itr == collisionInfoMap_.end() ? nullptr : &itr->second;
    }
};

} // namespace OriGine
