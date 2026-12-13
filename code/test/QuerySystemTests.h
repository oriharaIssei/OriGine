#pragma once

/// stl
#include <vector>

/// test
#include "test/TestRunner.h"

namespace OriGine::Test {

/// <summary>
/// QuerySystem の走査本体(QueryDetail::ForEachRow)の照合スイート。
/// 「マスクに合う全 Entity をちょうど1回ずつ」「複数 Archetype・複数 Chunk をまたいでも」
/// 「渡される参照が正しい Entity のコンポーネントである」ことを、Scene なしで確かめる。
/// </summary>
std::vector<TestCaseEntry> MakeQuerySystemTestCases();

} // namespace OriGine::Test
