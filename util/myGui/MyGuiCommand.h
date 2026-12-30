/**
 * @file MyGuiCommand.h
 * @brief ImGuiのコマンド対応ラッパー関数（テンプレート実装）
 *
 * Undo/Redo機能を提供するコマンド付きGUIラッパー。
 * DragGuiCommand, SlideGuiCommand, InputGuiCommand, ColorEditGuiCommand等。
 */
#pragma once

#ifdef ORIGINE_EDITOR_ENABLED

/// stl
#include <functional>
#include <memory>
#include <string>

/// engine
#include "editor/EditorController.h"
#include "editor/IEditor.h"

/// myGui
#include "MyGuiBase.h"

/// <summary>
/// 部品を描き、操作が終わった時に「操作前の値に戻して SetterCommand を積む」までの共通部分
/// </summary>
/// <param name="_widget">value を直接書き換える部品を描く処理</param>
template <typename T, typename Widget>
bool CommandOnEditEnd(GuiValuePool<T>& _pool, const std::string& _label, T& _value, const std::function<void(T*)>& _afterFunc, Widget&& _widget) {
    // Slider や色の選択は押したフレームで値が変わるので、部品を描く前の値を控える
    const T before    = _value;
    const bool result = _widget();

    if (::ImGui::IsItemActive()) {
        _pool.SetValue(_label, before);
    } else if (::ImGui::IsItemDeactivatedAfterEdit()) {
        const T newValue = _value;
        _value           = _pool.hasValue(_label) ? _pool.popValue(_label) : before;
        OriGine::EditorController::GetInstance()->PushCommand(std::make_unique<SetterCommand<T>>(&_value, newValue, _afterFunc));
        return true;
    }

    return result;
}

//==============================================================================
// DragGuiCommand - スカラー値用（Undo/Redo対応）
//==============================================================================

/// <summary>
/// ::ImGui::Drag を型Tに対応させたコマンド付き(Undo/Redoを可能にするための)ラッパー
/// </summary>
template <typename T>
bool DragGuiCommand(const std::string& label, T& value, float speed = 0.1f, T min = T(), T max = T(), const char* format = "%.3f", std::function<void(T*)> afterFunc = nullptr) {
    static GuiValuePool<T> valuePool;

    return CommandOnEditEnd(valuePool, label, value, afterFunc, [&] { return DragGui(label, value, speed, min, max, format); });
}

//==============================================================================
// DragGuiVectorCommand - N次元ベクトル用（Undo/Redo対応）
//==============================================================================

/// <summary>
/// ::ImGui::Drag を型TのN次元ベクトルに対応させたコマンド付き(Undo/Redoを可能にするための)ラッパー
/// </summary>
template <int N, typename T>
bool DragGuiVectorCommand(const std::string& label, OriGine::Vector<N, T>& value, float speed = 0.01f, T min = T(), T max = T(), const char* format = "%.3f", std::function<void(OriGine::Vector<N, T>*)> afterFunc = nullptr) {
    static GuiValuePool<OriGine::Vector<N, T>> valuePool;

    return CommandOnEditEnd(valuePool, label, value, afterFunc, [&] { return DragVectorGui(label, value, speed, min, max, format); });
}

//==============================================================================
// SlideGuiCommand - スカラー値用（Undo/Redo対応）
//==============================================================================

/// <summary>
/// ::ImGui::Slider を型Tに対応させたコマンド付き(Undo/Redoを可能にするための)ラッパー
/// </summary>
template <typename T>
bool SlideGuiCommand(const std::string& label, T& value, T min = T(), T max = T(), const char* format = "%.3f", std::function<void(T*)> afterFunc = nullptr) {
    static GuiValuePool<T> valuePool;

    return CommandOnEditEnd(valuePool, label, value, afterFunc, [&] { return SlideGui(label, value, min, max, format); });
}

//==============================================================================
// SlideVectorCommand - N次元ベクトル用（Undo/Redo対応）
//==============================================================================

/// <summary>
/// ::ImGui::Slider を型TのN次元ベクトルに対応させたコマンド付き(Undo/Redoを可能にするための)ラッパー
/// </summary>
template <typename T, int N>
bool SlideVectorCommand(const std::string& label, OriGine::Vector<N, T>& value, T min = T(), T max = T(), const char* format = "%.3f", std::function<void(OriGine::Vector<N, T>*)> afterFunc = nullptr) {
    static GuiValuePool<OriGine::Vector<N, T>> valuePool;

    return CommandOnEditEnd(valuePool, label, value, afterFunc, [&] { return SlideVectorGui(label, value, min, max, format); });
}

//==============================================================================
// InputGuiCommand - スカラー値用（Undo/Redo対応）
//==============================================================================

/// <summary>
/// ::ImGui::Input を型Tに対応させたコマンド付き(Undo/Redoを可能にするための)ラッパー
/// </summary>
template <typename T>
bool InputGuiCommand(const std::string& label, T& value, const char* format = "%.3f", std::function<void(T*)> afterFunc = nullptr) {
    static GuiValuePool<T> valuePool;

    return CommandOnEditEnd(valuePool, label, value, afterFunc, [&] { return InputGui(label, value, format); });
}

//==============================================================================
// InputVectorGuiCommand - N次元ベクトル用（Undo/Redo対応）
//==============================================================================

/// <summary>
/// ::ImGui::Input を型TのN次元ベクトルに対応させたコマンド付き(Undo/Redoを可能にするための)ラッパー
/// </summary>
template <typename T, int N>
bool InputVectorGuiCommand(const std::string& label, OriGine::Vector<N, T>& value, const char* format = "%.3f", std::function<void(OriGine::Vector<N, T>*)> afterFunc = nullptr) {
    static GuiValuePool<OriGine::Vector<N, T>> valuePool;

    return CommandOnEditEnd(valuePool, label, value, afterFunc, [&] { return InputVectorGui(label, value, format); });
}

//==============================================================================
// ColorEditGuiCommand - 3または4次元ベクトル用（Undo/Redo対応）
//==============================================================================

/// <summary>
/// ::ImGui::ColorEdit を型Nの3または4次元ベクトルに対応させたコマンド付き(Undo/Redoを可能にするための)ラッパー
/// </summary>
template <int N>
bool ColorEditGuiCommand(const std::string& label, OriGine::Vector<N, float>& value, ImGuiColorEditFlags colorEditFlags = 0, std::function<void(OriGine::Vector<N, float>*)> afterFunc = nullptr) {
    static_assert(N == 3 || N == 4, "ColorEditGuiCommand only supports 3 or 4 components (RGB or RGBA).");

    static GuiValuePool<OriGine::Vector<N, float>> valuePool;

    return CommandOnEditEnd(valuePool, label, value, afterFunc, [&] { return ColorEditGui<N>(label, value, colorEditFlags); });
}

#endif // _DEBUG
