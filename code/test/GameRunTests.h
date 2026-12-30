#pragma once

/// test
#include "test/TestRunner.h"

namespace OriGine::Test {

/// <summary>
/// ゲームの exe が保存済みシーンを動かすときに通る経路(SceneManager)のテストケース列を返す。
/// - シーンを読み込んで複数フレーム動かせること、ChangeScene が次の Update で切り替わること
/// - 存在しないシーン名・壊れた JSON・未初期化の SceneManager で落ちないこと
/// - カメラ(CameraTransform + CameraInitialize)が保存・読み込みでき、画面の縦横比に合うこと
/// </summary>
std::vector<TestCaseEntry> MakeGameRunTestCases();

} // namespace OriGine::Test
