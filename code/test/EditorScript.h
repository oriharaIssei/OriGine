#pragma once

/// stl
#include <string>
#include <vector>

/// test
#include "test/TestRunner.h"

/// DLL境界
#include "OriGineApi.h"

namespace OriGine::Test {

/// <summary>
/// "--editor-script=ファイル" があれば、エディタを命令列で操作して true を返す。"--editor-script=help" は命令の一覧を出す。
/// エディタのメインループと同じ順のフレームを自分で回すので、EditorController::Initialize の後に呼ぶこと
/// </summary>
ORIGINE_API bool RunCliEditorScriptIfRequested(const std::vector<std::string>& _commandLines);

/// <summary>直近の実行の終了コード(0=成功, 1=失敗)</summary>
ORIGINE_API int GetEditorScriptExitCode();

/// <summary>engine/resource/EditorTests/*.txt を1件ずつ別プロセスで実行するスイート。エディタ以外では0件</summary>
std::vector<TestCaseEntry> MakeEditorTestCases();

} // namespace OriGine::Test
