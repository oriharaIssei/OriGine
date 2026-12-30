#pragma once

#ifdef ORIGINE_EDITOR_ENABLED

/// stl
#include <string>

/// DLL境界
#include "OriGineApi.h"

namespace OriGine::Test {

/// <summary>
/// DragFloat3 などの要素は ImGui にラベルを持たないので、ウィジェットを描く直前にラベルと要素の ID を控える。
/// エディタのスクリプト実行中以外は何もしない
/// </summary>
struct ORIGINE_API VectorWidgetRecorder {
    VectorWidgetRecorder(const std::string& _label, int _size, bool _isColor = false);
};

/// <summary>
/// OS のファイル選択の画面はスクリプトで操作できないので、次に開く画面の答えを先に置く
/// </summary>
ORIGINE_API void AnswerNextFileDialog(const std::string& _directory, const std::string& _filename);
/// <summary>置いてある答えを取り出す。無ければ false(本物の画面を開く)</summary>
ORIGINE_API bool TakeFileDialogAnswer(std::string& _directory, std::string& _filename);

} // namespace OriGine::Test

#endif
