#pragma once

#include "component/renderer/primitive/base/IPrimitive.h"

/// stl
#include <format>
#include <string>

namespace OriGine {
namespace Primitive {

/// <summary>
/// Ring(環)のPrimitiveクラス
/// </summary>
struct Ring
    : public IPrimitive {
public:
    Ring() : IPrimitive(PrimitiveType::Ring) {}
    ~Ring() override {}

    void CreateMesh(TextureColorMesh* _mesh) override;
    /// <summary>形を決める全パラメータ。同じ文字列なら CreateMesh は同じ形を作る</summary>
    std::string ShapeKey() const { return std::format("{} {} {}", division_, outerRadius_, innerRadius_); }

public:
    uint32_t division_ = 16; // 円周方向の分割数

    // outerRadius_ > innerRadius_ であることが前提(CreateMesh側での大小関係チェックは無い)。
    // 逆転させると面が裏返って見えたり自己交差した形状になる
    float outerRadius_ = 1.f; // 外径
    float innerRadius_ = 0.5f; // 内径
};

} // namespace Primitive
} // namespace OriGine
