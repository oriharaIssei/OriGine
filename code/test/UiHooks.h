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

} // namespace OriGine::Test

#endif
