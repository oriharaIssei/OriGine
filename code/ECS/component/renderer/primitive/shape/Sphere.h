#pragma once

#include "component/renderer/primitive/base/IPrimitive.h"

/// stl
#include <format>
#include <string>

namespace OriGine {
namespace Primitive {

/// <summary>
/// Sphere(球)のPrimitiveクラス
/// </summary>
struct Sphere
    : public IPrimitive {
public:
    Sphere() : IPrimitive(PrimitiveType::Sphere) {}
    ~Sphere() override {}
    void CreateMesh(TextureColorMesh* _mesh) override;
    /// <summary>形を決める全パラメータ。同じ文字列なら CreateMesh は同じ形を作る</summary>
    std::string ShapeKey() const { return std::format("{} {} {}", radius_, divisionLatitude_, divisionLongitude_); }

public:
    float radius_               = 1.0f; // 半径
    // 緯度はtheta=0~piの半周、経度はphi=0~2piの一周分をカバーするため、
    // 見た目の分割間隔を揃える目的でdivisionLongitude_をdivisionLatitude_の2倍にしている
    uint32_t divisionLatitude_  = 8; // 緯度分割数
    uint32_t divisionLongitude_ = 16; // 経度分割数
};

} // namespace Primitive
} // namespace OriGine
