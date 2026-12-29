#pragma once

/// stl
#include <string>

/// externals
#include <nlohmann/json.hpp>

/// ECS
#include "entity/EntityHandle.h"

/// math
#include "Matrix4x4.h"
#include "Quaternion.h"

/// DLL境界
#include "OriGineApi.h"

namespace OriGine {

class Scene;

/// <summary>
/// コンポーネントや定数バッファが内部に持つ Transform。
/// Entity のコンポーネントである Transform と分けているのは、そちらを分割しても内部用途を巻き込まないため。
/// 親へのポインタは持たない(Chunk 内の要素は移動するので、持ち主の行列は更新のたびに引数で受け取る)
/// </summary>
struct ORIGINE_API EmbeddedTransform {
    Vec3f scale        = {1.0f, 1.0f, 1.0f};
    Quaternion rotate  = {0.0f, 0.0f, 0.0f, 1.0f};
    Vec3f translate    = {0.0f, 0.0f, 0.0f};
    Matrix4x4 worldMat = MakeMatrix4x4::Identity();

    /// <summary>scale/rotate/translate から worldMat を再構築する</summary>
    /// <param name="_parentWorld">持ち主のワールド行列。nullptr なら親なし</param>
    void UpdateMatrix(const Matrix4x4* _parentWorld = nullptr);
    /// <summary>ワールド回転。行列から分解すると値がずれるので、親の回転をクォータニオンのまま受け取る</summary>
    /// <param name="_parentRotate">持ち主の回転。nullptr なら親なし</param>
    Quaternion CalculateWorldRotate(const Quaternion* _parentRotate) const;
    /// <summary>エディタ上で scale/rotate/translate を編集するGUIを描画する</summary>
    void Edit(Scene* _scene, const EntityHandle& _entity, const std::string& _parentLabel);

    Vec3f GetWorldScale() const {
        Vec3f worldScale;
        worldScale[X] = Vec3f::Length(worldMat[0]);
        worldScale[Y] = Vec3f::Length(worldMat[1]);
        worldScale[Z] = Vec3f::Length(worldMat[2]);
        return worldScale;
    }

    struct ConstantBuffer {
        Matrix4x4 world;
        ConstantBuffer& operator=(const EmbeddedTransform& _transform) {
            world = _transform.worldMat;
            return *this;
        }
    };
};

// 保存形式は Transform と同じキーにする(既存のシーンをそのまま読めるようにする)
inline void from_json(const nlohmann::json& _j, EmbeddedTransform& _transform) {
    _j.at("scale").get_to(_transform.scale);
    _j.at("rotate").get_to(_transform.rotate);
    _j.at("translate").get_to(_transform.translate);
}

inline void to_json(nlohmann::json& _j, const EmbeddedTransform& _transform) {
    _j = nlohmann::json{{"scale", _transform.scale}, {"rotate", _transform.rotate}, {"translate", _transform.translate}};
}

} // namespace OriGine
