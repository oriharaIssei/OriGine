#pragma once

/// test
#include "test/TestRunner.h"

namespace OriGine::Test {

/// <summary>
/// 連続衝突判定(すり抜け対策)のテストケース列を返す。
/// 全ての形の組み合わせで高速な物体が相手を通り抜けないこと、当たらないはずのものに当たらないことを確認する。
/// </summary>
std::vector<TestCaseEntry> MakeSweptCollisionTestCases();

} // namespace OriGine::Test
