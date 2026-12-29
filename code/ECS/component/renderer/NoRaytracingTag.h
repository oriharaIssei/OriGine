#pragma once
#include <nlohmann/json.hpp>

#include "component/IComponent.h"

namespace OriGine {

/// <summary>
/// レイトレーシングに載せないメッシュを示すタグ(フィールドなし)。
/// 付いた Entity の Model / Primitive レンダラーは TexturedMeshRenderSystem(レイトレ経路)ではなく
/// TexturedMeshRenderSystemWithoutRaytracing が描く。
/// 以前は entities_ への登録でどちらのシステムが描くかを選んでいたが、登録を廃止したため、
/// 「どちらの経路で描くか」をタグで表す。タグ無しはレイトレ経路(従来の既定)
/// </summary>
struct NoRaytracingTag
    : public IComponent {
public:
    NoRaytracingTag() = default;
    ~NoRaytracingTag() = default;
};

// フィールドが無いので保存する中身も無い。ReflectionCodeGen はフィールド0個の型を拒否する(typo 検出のため)ので、
// ディスクリプタ経由にはせず空オブジェクトを読み書きする手書きの変換にしてある
inline void to_json(nlohmann::json& _j, const NoRaytracingTag&) { _j = nlohmann::json::object(); }
inline void from_json(const nlohmann::json&, NoRaytracingTag&) {}

} // namespace OriGine
