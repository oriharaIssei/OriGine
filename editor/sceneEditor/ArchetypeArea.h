#pragma once

#ifdef ORIGINE_EDITOR_ENABLED

/// parent
#include "editor/IEditor.h"

/// stl
#include <string>
#include <vector>

class SceneEditorWindow;

/// <summary>
/// ArcheType(名前を付けた型の組み合わせ)を作る・編集するウィンドウ。
/// 扱うのはファイルでシーンではないので、ここの操作は undo の履歴に積まない
/// </summary>
class ArchetypeEditorArea
    : public Editor::Area {
public:
    ArchetypeEditorArea(SceneEditorWindow* _window);
    ~ArchetypeEditorArea() override = default;

    void Initialize() override;
    void DrawGui() override;

    /// <summary>開いて、保存済みの一覧を読み直す</summary>
    void Open();

private:
    void Save();
    void Load(const ::std::string& _name);

    ::std::string archetypeName_;
    ::std::string search_;
    ::std::vector<::std::string> selected_; // 選んだ型名。姿勢の型は Translate 1つで代表する
    ::std::vector<::std::string> saved_; // 保存済みの ArcheType
    ::std::string loadedName_; // 読み込んだ(または保存した)名前。これと違う既存の名前への保存は確認する
    ::std::string confirmName_; // 上書きの確認待ちの名前
    ::std::string status_;
};

#endif // ORIGINE_EDITOR_ENABLED
