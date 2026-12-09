#pragma once

/// test
#include "test/TestRunner.h"

namespace OriGine::Test {

/// <summary>
/// 「Material はメッシュごとの子 Entity」設計(ステップ2後半)のテストケース列を返す。GPU は使わない
/// (Scene は ECS 部分(InitializeECS)だけを起こし、モデルファイルは読み込まない)。
/// - Entity の親子関係(循環の拒否、削除時の後始末)と、Scene の削除で子が一緒に消えること
/// - ModelMeshRenderer + 子 Entity の Material の 保存 -> 読み込み(UseSaved / GenerateNew)で、子と対応が復元されること
/// - 旧形式 JSON(同型 ModelMeshRenderer / Material / SpriteRenderer の配列)が、型内配列と子 Entity に変換されること
/// - MeshHandle が {EntityHandle, meshIndex} をキーに引けること
/// </summary>
std::vector<TestCaseEntry> MakeModelHierarchyTestCases();

} // namespace OriGine::Test
