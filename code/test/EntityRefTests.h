#pragma once

/// test
#include "test/TestRunner.h"

namespace OriGine::Test {

/// <summary>
/// 世代付き参照(EntityRef)のテストケース列を返す。Scene や DirectX12 は使わない。
/// 「削除 -> 同スロット再利用」で古い参照が検出できること、世代が削除ごとに進むこと、
/// 無効値・範囲外でも安全に nullptr / false になることを確認する。
/// </summary>
std::vector<TestCaseEntry> MakeEntityRefTestCases();

} // namespace OriGine::Test
