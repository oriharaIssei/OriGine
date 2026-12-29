#pragma once

/// stl
#include <vector>

/// test
#include "test/TestRunner.h"

namespace OriGine::Test {

/// <summary>
/// Archetype / Chunk / ChunkAllocator と、EntityRecord 更新の窓口
/// (ComponentRepository::AddEntityToArchetype / RemoveEntityFromArchetype)のテストケース列を返す。
/// Scene や DirectX12 デバイスは使わない(ChunkAllocator は小さい数で自前に作る)。
/// コンポーネントはこのテスト内で定義した型(std::string を持つ非トリビアル型を含む)で、
/// 破棄回数の収支(生存数)で「リーク・二重破棄が無いこと」を検査する。
/// </summary>
std::vector<TestCaseEntry> MakeArchetypeTestCases();

} // namespace OriGine::Test
