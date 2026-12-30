#pragma once

/// stl
#include <vector>

/// test
#include "test/TestRunner.h"

namespace OriGine::Test {

/// <summary>
/// 保存した ArcheType(ArchetypeAsset)と、そこからの Entity 生成(Scene::CreateEntityFromArchetype)のテストケース列を返す。
/// ファイルは generated/ の下に書き、ユーザーの application/resource には触れない
/// </summary>
std::vector<TestCaseEntry> MakeArchetypeAssetTestCases();

} // namespace OriGine::Test
