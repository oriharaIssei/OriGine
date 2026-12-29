#pragma once

/// stl
#include <concepts>
#include <string>

/// ECS
// entity
#include "entity/EntityHandle.h"
// component
#include "component/ComponentTypeId.h"

/// externals
#include <nlohmann/json.hpp>

/// utility
#include <util/nameof.h>

/// DLL境界
#include "OriGineApi.h"

namespace OriGine {
/// 前方宣言
class Entity;
class Scene;

/// <summary>
/// 全てのコンポーネントの基底クラス。IsComponent concept の判定対象としてのみ存在し、状態は持たない。
/// 以前は ComponentHandle(uuid 16byte)を持っていたが、コンポーネントは (EntityHandle, 型) で引く設計になり
/// 個体を識別する必要が無くなったため削除した(全コンポーネントの sizeof が 16byte 以内で縮む)。
/// Initialize/Finalize/Edit は非仮想メンバとして派生クラス側にだけ実体を持ち、ComponentInfo の関数ポインタ経由で呼ばれる。
/// </summary>
class ORIGINE_API IComponent {
public:
    IComponent();
    ~IComponent();

    // ユーザー宣言のデストラクタがあると暗黙のムーブが消え、派生型の is_nothrow_move_constructible が
    // 基底のコピー経由の判定になり ComponentRegistry の static_assert に落ちるため、明示的に noexcept で default にする。
    // Archetype は Chunk 内で move_ を使うので、ここが noexcept でないと型の登録自体ができない。
    IComponent(const IComponent&) noexcept            = default;
    IComponent(IComponent&&) noexcept                 = default;
    IComponent& operator=(const IComponent&) noexcept = default;
    IComponent& operator=(IComponent&&) noexcept      = default;
};

/// <summary>
/// コンポーネントを継承しているかどうかを判定する
/// </summary>
template <typename componentType>
concept IsComponent = std::derived_from<std::remove_cvref_t<componentType>,IComponent>;

} // namespace OriGine
