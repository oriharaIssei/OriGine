#pragma once

/// stl
#include <vector>

/// test
#include "test/TestRunner.h"

namespace OriGine::Test {

/// <summary>
/// 座標の親子(TransformHierarchy / TransformSystem)のテストケース列を返す。
/// Scene は InitializeECS だけ(GPU なし)。型の登録は起動時に済んでいる前提
/// </summary>
std::vector<TestCaseEntry> MakeTransformTestCases();

} // namespace OriGine::Test
