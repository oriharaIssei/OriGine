#pragma once

/// ECS
// entity
#include "entity/EntityHandle.h"

/// math
#include <cstdint>

namespace OriGine {

/// <summary>
/// MeshRenderer コンポーネント内の特定のサブメッシュを指し示すための識別子.
/// MeshRenderer は複数のメッシュを保持するため、持ち主の Entity のハンドルとメッシュインデックスのペアで管理する
/// (ComponentHandle の廃止に伴い変更。確定した設計: 持ち主キーは {EntityHandle, meshIndex}。
///  1 Entity に載せるレンダラは1種類という前提で、同じ Entity に ModelMeshRenderer と BoxRenderer などを
///  併せて載せるとキーが衝突する。複数モデルは ModelMeshRenderer の型内配列(meshGroup_ を連結した meshIndex)で表すので、
///  モデルが複数でも衝突しない)
/// </summary>
struct MeshHandle {
    /// <summary>MeshRenderer コンポーネントを持つ Entity のハンドル</summary>
    EntityHandle handle = {};
    /// <summary>MeshRenderer 内のメッシュインデックス</summary>
    uint32_t meshIndex = 0;

    /// <summary>一致比較（合成比較）</summary>
    bool operator==(const MeshHandle&) const = default;
};

} // namespace OriGine

namespace std {

/// <summary>
/// OriGine::MeshHandle を std::unordered_map 等のキーとして使用するためのハッシュ関数定義.
/// </summary>
template <>
struct hash<OriGine::MeshHandle> {
    std::size_t operator()(const OriGine::MeshHandle& h) const noexcept {
        constexpr size_t kHashCombine64 = 0x9e3779b97f4a7c15ULL;
        std::size_t seed                = 0;

        seed ^= std::hash<OriGine::EntityHandle>{}(h.handle)
                + kHashCombine64
                + (seed << 6)
                + (seed >> 2);

        seed ^= std::hash<uint32_t>{}(h.meshIndex)
                + kHashCombine64
                + (seed << 6)
                + (seed >> 2);

        return seed;
    }
};

}
