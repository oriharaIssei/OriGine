#pragma once

/// stl
#include <vector>

/// test
#include "test/TestRunner.h"

namespace OriGine::Test {

/// <summary>
/// 登録済みの全コンポーネントが、Chunk 内の移動(ComponentInfo::move_)でヒープの中身をコピーせず引き継ぐことを確かめる。
/// 空のデストラクタ宣言が1つ混ざるだけで暗黙のムーブが消え、黙ってコピーに落ちるのを検出する
/// </summary>
std::vector<TestCaseEntry> MakeComponentMoveTestCases();

} // namespace OriGine::Test
