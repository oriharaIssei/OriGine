#include "EmbeddedTransform.h"

#ifdef ORIGINE_EDITOR_ENABLED
/// gui
#include "mygui/MyGui.h"
#endif // _DEBUG

using namespace OriGine;

void EmbeddedTransform::UpdateMatrix(const Matrix4x4* _parentWorld) {
    // コライダーやメッシュの多くは持ち主からずらしていない。その場合は持ち主の行列そのものになるので計算を省く
    if (scale == Vec3f(1.f, 1.f, 1.f) && translate == Vec3f(0.f, 0.f, 0.f)
        && rotate[X] == 0.f && rotate[Y] == 0.f && rotate[Z] == 0.f && rotate[W] == 1.f) {
        worldMat = _parentWorld ? *_parentWorld : MakeMatrix4x4::Identity();
        return;
    }
    // Transform::UpdateMatrix と同じ順序。長さが1からずれたクォータニオンは拡大縮小が混ざるので毎回正規化する
    rotate   = Quaternion::Normalize(rotate);
    worldMat = MakeMatrix4x4::Affine(scale, rotate, translate);
    if (_parentWorld) {
        // 行ベクトル(v * M)規約なので、ローカル変換の後に親の変換を掛ける
        worldMat *= *_parentWorld;
    }
}

Quaternion EmbeddedTransform::CalculateWorldRotate(const Quaternion* _parentRotate) const {
    if (_parentRotate) {
        return Quaternion::Normalize(Quaternion::Normalize(*_parentRotate) * rotate);
    }
    return Quaternion::Normalize(rotate);
}

void EmbeddedTransform::Edit(Scene* /*_scene*/, const EntityHandle& /*_entity*/, [[maybe_unused]] const std::string& _parentLabel) {
#ifdef ORIGINE_EDITOR_ENABLED
    // ここで作る worldMat は親なし。親を掛けた値は次の更新(描画・衝突判定)で作り直される
    DragGuiVectorCommand<3, float>("Scale##" + _parentLabel, this->scale, 0.01f, {}, {}, "%.3f", [this](Vector<3, float>* /*_s*/) { this->UpdateMatrix(); });
    DragGuiVectorCommand<4, float>("Rotate##" + _parentLabel, this->rotate, 0.01f, {}, {}, "%.3f", [this](Vector<4, float>* _r) { *_r = Quaternion::Normalize(*_r);this->UpdateMatrix(); });
    this->rotate = Quaternion::Normalize(this->rotate);
    DragGuiVectorCommand<3, float>("Translate##" + _parentLabel, this->translate, 0.01f, {}, {}, "%.3f", [this](Vector<3, float>* /*_t*/) { this->UpdateMatrix(); });

    this->UpdateMatrix();
#endif // _DEBUG
}
