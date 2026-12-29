#pragma once

/// ECS
#include "component/BuildComponentMask.h"
#include "component/ComponentReflection.h"
#include "component/IComponent.h"
#include "entity/EntityRef.h"

/// math
#include "Matrix4x4.h"
#include "Quaternion.h"

/// DLL境界
#include "OriGineApi.h"

namespace OriGine {

class TransformHierarchy;

// Entity の姿勢。1つにまとめず分けるのは、走査するシステムが使う値だけをキャッシュに載せるため。
// 姿勢を持つ Entity は Scale / Rotate / Translate / Matrix の4つを必ず揃えて持つ

/// <summary>ローカルの拡大縮小</summary>
struct ORIGINE_API Scale
    : public IComponent {
    ORIGINE_COMPONENT();

    Vec3f value = {1.0f, 1.0f, 1.0f};
};

/// <summary>ローカルの回転(TransformSystem が毎回正規化して書き戻す)</summary>
struct ORIGINE_API Rotate
    : public IComponent {
    ORIGINE_COMPONENT();

    Quaternion value = {0.0f, 0.0f, 0.0f, 1.0f};
};

/// <summary>ローカルの平行移動</summary>
struct ORIGINE_API Translate
    : public IComponent {
    ORIGINE_COMPONENT();

    Vec3f value = {0.0f, 0.0f, 0.0f};
};

/// <summary>ワールド行列。TransformSystem が作る派生値</summary>
struct ORIGINE_API Matrix
    : public IComponent {
    ORIGINE_COMPONENT();

    ORIGINE_FIELD(no_save); // 毎フレーム TransformSystem で再計算されるため保存しない
    Matrix4x4 value = MakeMatrix4x4::Identity();

    Vec3f GetWorldTranslate() const { return value[3]; }
    Vec3f GetWorldScale() const {
        Vec3f worldScale;
        worldScale[X] = Vec3f::Length(value[0]);
        worldScale[Y] = Vec3f::Length(value[1]);
        worldScale[Z] = Vec3f::Length(value[2]);
        return worldScale;
    }
};

/// <summary>
/// 座標の親。親のいる Entity だけが持つ(親なしを Archetype 単位で選り分けるため)。
/// 書き換えは TransformHierarchy だけ: 深さごとの配列と食い違わないようにする。
/// 保存は SceneSerializer が親の EntityHandle に変換して行う
/// </summary>
struct ORIGINE_API Parent
    : public IComponent {
public:
    EntityRef GetRef() const { return ref_; }

private:
    friend class TransformHierarchy;
    EntityRef ref_;
};

/// <summary>姿勢を構成する4型の集合</summary>
inline const ComponentMask& PoseComponentMask() {
    static const ComponentMask mask = BuildComponentMask<Scale, Rotate, Translate, Matrix>();
    return mask;
}

template <>
inline constexpr bool kUsesDescriptorSerialization<Scale> = true;
template <>
inline constexpr bool kUsesDescriptorSerialization<Rotate> = true;
template <>
inline constexpr bool kUsesDescriptorSerialization<Translate> = true;
template <>
inline constexpr bool kUsesDescriptorSerialization<Matrix> = true;

} // namespace OriGine
