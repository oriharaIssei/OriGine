#pragma once

/// test
#include "test/TestRunner.h"

namespace OriGine::Test {

/// <summary>
/// 描画の選別(視錐台カリング、LOD、カメラ相対の計算)のテストケース列を返す。
/// 判定の式は愚直な計算と、最終結果は実際に描いた画像どうしと比べる
/// </summary>
std::vector<TestCaseEntry> MakeRenderTestCases();

} // namespace OriGine::Test
