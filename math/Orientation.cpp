#include "Orientation.h"

using namespace OriGine;

Orientation Orientation::Identity() {
    Orientation orientation;
    orientation.rot     = Quaternion::Identity();
    orientation.axis[0] = Vec3f(1, 0, 0);
    orientation.axis[1] = Vec3f(0, 1, 0);
    orientation.axis[2] = Vec3f(0, 0, 1);
    return orientation;
}

void Orientation::UpdateAxes() {
    rot = rot.normalize();

    Matrix4x4 m = MakeMatrix4x4::RotateQuaternion(rot);
    // 行ベクトル規約(v * M)なので、基底ベクトルの行き先は行列の「行」。列を取ると逆回転の軸になる
    axis[0] = Vec3(m[0][0], m[0][1], m[0][2]).normalize();
    axis[1] = Vec3(m[1][0], m[1][1], m[1][2]).normalize();
    axis[2] = Vec3(m[2][0], m[2][1], m[2][2]).normalize();
}
