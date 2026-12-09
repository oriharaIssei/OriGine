#pragma once

#include "component/IComponent.h"
#include "component/ComponentReflection.h"

#include <cstddef>
#include <string>

namespace OriGine {

/// <summary>
/// 同じ Entity の TextComponent のテキストを、1 文字ずつ表示する
/// （タイプライター演出）ためのコンポーネント。
/// 全文は TextComponent.text が保持し、本コンポーネントは「何文字見せるか」を制御する。
/// 実際の反映（TextComponent.visibleCharCount の更新）は TextStreamSystem が行う。
/// </summary>
class TextStreamComponent
	: public IComponent {
public:
	ORIGINE_COMPONENT();

	TextStreamComponent()           = default;
	~TextStreamComponent() = default;

	void Initialize(Scene* _scene, const EntityHandle& _owner);
	void Finalize();
	void Edit(Scene* _scene, const EntityHandle& _owner, const std::string& _parentLabel);

	/// <summary>再生（一時停止からの再開）。</summary>
	void Play() { playing = true; }
	/// <summary>一時停止。</summary>
	void Pause() { playing = false; }
	/// <summary>先頭に巻き戻す（次フレームから再度 1 文字ずつ表示）。</summary>
	void Reset();
	/// <summary>末尾まで一気に表示する。</summary>
	void Skip();

	bool IsFinished() const { return finished; }
	bool IsPlaying() const { return playing; }

	// --- 設定値（保存対象） ---
	float charsPerSecond = 30.0f;  ///< 1 秒あたりの表示文字数（コードポイント単位）
	float startDelay     = 0.0f;   ///< 表示開始までの遅延（秒）
	bool loop            = false;  ///< 完了後に先頭から繰り返す
	bool playing         = true;   ///< 再生中か

	// --- ランタイム状態（保存しない・TextStreamSystem.cpp が全て書き込むため編集不可） ---
	ORIGINE_FIELD(no_save, read_only);
	float revealed     = 0.0f;          ///< これまでに表示したコードポイント数（小数）
	ORIGINE_FIELD(no_save, read_only);
	float elapsedDelay = 0.0f;          ///< 経過した開始遅延
	ORIGINE_FIELD(no_save, read_only);
	bool finished      = false;         ///< 末尾まで表示済みか
	ORIGINE_FIELD(no_save, read_only);
	int lastApplied    = -1;            ///< 直近で TextComponent に設定した visibleCharCount
	ORIGINE_FIELD(no_save, read_only);
	size_t textHash    = 0;             ///< TextComponent.text の変化検出用ハッシュ
};

// D-1: 保存対象フィールドに Opaque が無いため、表経由でシリアライズする。
// 手書きの to_json/from_json は D-4 で削除済み(ComponentInfo の toJson_/fromJson_ 経由以外の呼び出しが
// 無いことを確認済み。docs/todo.html Phase 3 D-4 参照)。
template <>
inline constexpr bool kUsesDescriptorSerialization<TextStreamComponent> = true;

} // namespace OriGine
