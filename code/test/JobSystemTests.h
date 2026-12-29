#pragma once

/// test
#include "test/TestRunner.h"

namespace OriGine::Test {

/// <summary>
/// ジョブシステムのテストケース列を返す。範囲が漏れも重なりもなく配られること、
/// スレッド数を変えてもシーンの更新結果がビット単位で同じこと、並列処理中の構造変更を検出できることを確認する。
/// </summary>
std::vector<TestCaseEntry> MakeJobSystemTestCases();

} // namespace OriGine::Test
