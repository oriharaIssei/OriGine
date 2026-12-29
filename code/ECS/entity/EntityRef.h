#pragma once

/// stl
#include <cstdint>
#include <functional>

namespace OriGine {

/// <summary>
/// 世代付きの Entity 参照(8B のトリビアル型)。
/// index_ は EntityRepository 内のスロット番号(EntityId と同じ意味)、generation_ はそのスロットが
/// 空いた回数。スロットは再利用されるので index_ だけでは古い参照を見分けられないが、
/// 削除のたびに世代が進むため、世代が食い違う参照は「すでに別の Entity のもの」と判定できる。
/// EntityHandle(uuid)と違い、ハッシュ引きなしに records_[index_] を直接引ける。
/// </summary>
struct EntityRef {
    static constexpr uint32_t kInvalidIndex = 0xFFFFFFFFu; // kInvalidEntityID と同じ値(Entity.h を include しないためここで持つ)

    uint32_t index_      = kInvalidIndex;
    uint32_t generation_ = 0;

    /// <summary>index が無効値でないか。生存しているかは EntityRepository::IsAlive で確認する</summary>
    constexpr bool IsValid() const { return index_ != kInvalidIndex; }

    constexpr bool operator==(const EntityRef& _rhs) const = default;
};

} // namespace OriGine

template <>
struct std::hash<OriGine::EntityRef> {
    size_t operator()(const OriGine::EntityRef& _r) const noexcept {
        return std::hash<uint64_t>{}((static_cast<uint64_t>(_r.generation_) << 32) | _r.index_);
    }
};
