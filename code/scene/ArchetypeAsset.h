#pragma once

/// stl
#include <string>
#include <vector>

/// ECS
#include "component/IComponent.h"

/// DLL境界
#include "OriGineApi.h"

/// <summary>
/// ArcheType のファイル(名前を付けたコンポーネントの型の組み合わせ。値は持たない)の読み書き。
/// Archetype クラス(Chunk の置き場)や ComponentRepository::RegisterArchetype とは役割が違う。
/// あちらは Scene ごとのメモリ上の置き場を C++ の型で先に作る仕組みで、こちらはエディタで作って保存する定義。
/// 生成すると mask から同じ置き場が引かれるので、置き場の名前表は使わず、二重に登録もしない
/// </summary>
namespace OriGine::ArchetypeAsset {

/// <summary>保存先(既定は application/resource/archetypes)。テストがユーザーのファイルに触れないために差し替える</summary>
ORIGINE_API void SetDirectory(const std::string& _directory);

/// <summary>ファイル名にできる名前か。空、パス区切り、".."、Windows の禁止文字と予約名は拒む</summary>
ORIGINE_API bool IsValidName(const std::string& _name);

ORIGINE_API bool Exists(const std::string& _name);

/// <summary>読み込める ArcheType の名前(名前順)。壊れたファイルはログを出して除く</summary>
ORIGINE_API std::vector<std::string> ListNames();

/// <summary>型の集合を返す。姿勢の型は4型に揃える。使えないファイルは空を返す(ログを出し、例外は出さない)</summary>
ORIGINE_API ComponentMask Load(const std::string& _name);

/// <summary>保存する。名前や型が不正、型が空、書けない場合は false。同名は上書きする(確認は呼ぶ側)</summary>
ORIGINE_API bool Save(const std::string& _name, const std::vector<std::string>& _typeNames);

} // namespace OriGine::ArchetypeAsset
