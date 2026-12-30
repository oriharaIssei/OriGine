#pragma once

/// stl
#include <cstddef>

/// engine
// ecs
#include "ComponentTypeId.h"

/// external
#include <nlohmann/json_fwd.hpp>

namespace OriGine{

struct EntityHandle;
class Scene;

/// <summary>
/// Componentの型情報
/// </summary>
struct ComponentInfo{
	ComponentTypeId typeId_;
	size_t size_;		// sizeof(T)
	size_t  alignment_;	// alignof(T)

	// 生メモリ上で構築・破棄・移動するための関数ポインタ
	void (*construct_)(void* _ptr);
	void (*destruct_)(void* _ptr)noexcept;
	void (*move_)(void* _dst,void* _src)noexcept; // dst(未構築の生メモリ)へsrcをムーブ構築する。呼び出し側がその後 src に destruct_ を呼ぶ

	// ここから下は「型を知らない呼び出し側(シーンのロード、型名指定の追加)」が使う。
	// nullptr 可(その操作を持たない型、またはテスト用の最小 Info)。
	// Archetype 内部の move_/destruct_ は finalize_ を呼ばない。移動で二重 Finalize になるため、
	// finalize_ は「Entity が消える/型が外れる」時だけ ComponentRepository / Scene が明示的に呼ぶ。
	void (*initialize_)(void* _ptr,Scene* _scene,const EntityHandle& _entity) = nullptr;
	void (*finalize_)(void* _ptr) = nullptr;
	void (*toJson_)(const void* _ptr,nlohmann::json& _out) = nullptr;
	void (*fromJson_)(const nlohmann::json& _in,void* _ptr) = nullptr; // 既に構築済みの _ptr へ、JSON にあるフィールドだけ上書きする

	// アプリ側で定義した型か。型ディスクリプタを持てないので、インスペクタは JSON を使って値を編集する
	bool isAppType_ = false;
};

}
