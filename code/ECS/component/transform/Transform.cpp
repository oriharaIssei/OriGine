#include "Transform.h"

/// engine
#include <Engine.h>

#ifdef ORIGINE_EDITOR_ENABLED
// camera
#include "camera/CameraManager.h"

/// gui
#include "mygui/MyGui.h"
#include <imgui/ImGuizmo/ImGuizmo.h>
#endif // _DEBUG

using namespace OriGine;

Transform::Transform() {}

void Transform::Initialize(Scene* /*_scene*/, const EntityHandle& /*_entity*/) {
    this->UpdateMatrix();
}

void Transform::UpdateMatrix() {
    // 回転の合成やGUIでの直接編集を繰り返すとクォータニオンの長さが1からずれ、
    // 行列に変換した際に意図しない拡大縮小が混ざる。毎回正規化して単位長を保つ
    rotate   = Quaternion::Normalize(rotate);
    worldMat = MakeMatrix4x4::Affine(scale, rotate, translate);
}

void Transform::Edit(Scene* /*_scene*/, const EntityHandle& /*_entity*/, [[maybe_unused]] const std::string& _parentLabel) {
#ifdef ORIGINE_EDITOR_ENABLED

    // --------------------------- scale --------------------------- //
    DragGuiVectorCommand<3, float>("Scale##" + _parentLabel, this->scale, 0.01f, {}, {}, "%.3f", [this](Vector<3, float>* /*_s*/) { this->UpdateMatrix(); });
    // --------------------------- rotate --------------------------- //
    DragGuiVectorCommand<4, float>("Rotate##" + _parentLabel, this->rotate, 0.01f, {}, {}, "%.3f", [this](Vector<4, float>* _r) { *_r = Quaternion::Normalize(*_r);this->UpdateMatrix(); });
    this->rotate = Quaternion::Normalize(this->rotate);
    // --------------------------- translate --------------------------- //
    DragGuiVectorCommand<3, float>("Translate##" + _parentLabel, this->translate, 0.01f, {}, {}, "%.3f", [this](Vector<3, float>* /*_t*/) { this->UpdateMatrix(); });

    this->UpdateMatrix();

#endif // _DEBUG
}

Vec3f OriGine::Transform::FrontVector() const {
    return rotate.RotateVector(axisZ);
}

Vec3f OriGine::Transform::RightVector() const {
    return rotate.RotateVector(axisX);
}

Vec3f OriGine::Transform::UpVector() const {
    return rotate.RotateVector(axisY);
}
