#pragma once
#include <nlohmann/json.hpp>

#include "component/IComponent.h"

namespace OriGine {

/// <summary>
/// オーバーレイ描画の対象を示すタグ(フィールドなし)。
/// 付いた Entity の Model / Primitive レンダラーは OverlayRenderSystem だけが深度テスト無しで描く。
/// 以前は ISystem::entities_ への明示登録で「Overlay で描く Entity」を選んでいたが、登録を廃止して
/// 対象をコンポーネントで決める方式にしたため、その区別をタグで持つ。
/// タグは Archetype の mask に現れる(= Archetype 単位で絞れる)ので、描画システムは行ごとの判定をしない
/// </summary>
struct OverlayTag
    : public IComponent {
public:
    OverlayTag() = default;
    ~OverlayTag() = default;
};

// フィールドが無いので保存する中身も無い。ReflectionCodeGen はフィールド0個の型を拒否する(typo 検出のため)ので、
// ディスクリプタ経由にはせず空オブジェクトを読み書きする手書きの変換にしてある
inline void to_json(nlohmann::json& _j, const OverlayTag&) { _j = nlohmann::json::object(); }
inline void from_json(const nlohmann::json&, OverlayTag&) {}

} // namespace OriGine
