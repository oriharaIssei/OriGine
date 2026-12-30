#pragma once

#ifdef ORIGINE_EDITOR_ENABLED

/// parent
#include "editor/IEditor.h"

/// stl
#include <array>
#include <string>
#include <unordered_map>
#include <vector>

/// ECS
// component
#include "component/IComponent.h"
// system
#include "system/ISystem.h"
#include "system/SystemCategory.h"

/// externals
#include <nlohmann/json.hpp>

/// editor
class SceneEditorWindow;

/// Forward declarations for commands
class ChangeEditEntityCommand;
class ChangeEntityUniquenessCommand;
class ChangeEntityShouldSaveCommand;
class ChangeEntityNameCommand;
class DeleteEntityCommand;
class RemoveComponentFromEditListCommand;
class AddComponentTypeNamesCommand;
class RemoveComponentTypeNamesCommand;
class ClearComponentTypeNamesCommand;
class SetComponentTargetEntitiesCommand;
class ClearComponentTargetEntitiesCommand;

/// <summary>
/// Entity の Inspectorエリア
/// </summary>
class EntityInspectorArea
    : public Editor::Area {
    // コマンドクラスへのfriend宣言
    friend class ::ChangeEditEntityCommand;
    friend class ::ChangeEntityUniquenessCommand;
    friend class ::ChangeEntityShouldSaveCommand;
    friend class ::ChangeEntityNameCommand;
    friend class ::DeleteEntityCommand;
    friend class ::RemoveComponentFromEditListCommand;

public:
    EntityInspectorArea(SceneEditorWindow* _window);
    ~EntityInspectorArea() override;
    void Initialize() override;
    // void DrawGui() override;
    void Finalize() override;

protected:
    SceneEditorWindow* parentWindow_ = nullptr; // 親ウィンドウへのポインタ

    // 編集中のエンティティデータ
    OriGine::EntityHandle editEntityHandle_ = OriGine::EntityHandle(); // 編集中のエンティティID
    ::std::string editEntityName_           = ""; // 編集中のエンティティ名

public:
    SceneEditorWindow* GetParentWindow() const {
        return parentWindow_;
    }
    OriGine::EntityHandle GetEditEntityHandle() const {
        return editEntityHandle_;
    }
    void SetEditEntityHandle(OriGine::EntityHandle _handle) {
        editEntityHandle_ = _handle;
    }

    const ::std::string& GetEditEntityName() const {
        return editEntityName_;
    }
    ::std::string& GetEditEntityNameRef() {
        return editEntityName_;
    }
    void SetEditEntityName(const ::std::string& _name) {
        editEntityName_ = _name;
    }
};

/// <summary>
/// Entityの基本情報を表示・編集するエリア
/// </summary>
class EntityInformationRegion
    : public Editor::Region {
public:
    EntityInformationRegion(EntityInspectorArea* _parent);
    ~EntityInformationRegion() override;

    void Initialize() override;
    void DrawGui() override;
    void Finalize() override;

private:
    EntityInspectorArea* parentArea_ = nullptr; // 親エリアへのポインタ
};

/// <summary>
/// EntityのComponentを表示・編集するエリア
/// </summary>
class EntityComponentRegion
    : public Editor::Region {
public:
    EntityComponentRegion(EntityInspectorArea* _parent);
    ~EntityComponentRegion() override;
    void Initialize() override;
    void DrawGui() override;
    void Finalize() override;

    /// <summary>Rotation の欄に表示している角度(度)。スクリプトの確認用(部品のフックは値を返さない)</summary>
    const OriGine::Vec3f& GetEulerDegrees() const { return eulerDegrees_; }

private:
    /// <summary>姿勢の4型をまとめた「Transform」の見出しを描く。表示だけで、データは4型のまま</summary>
    void DrawTransform(OriGine::Scene* _scene, const OriGine::EntityHandle& _handle, const ::std::string& _idSuffix);

    EntityInspectorArea* parentArea_ = nullptr; // 親エリアへのポインタ

    // 入力中の角度(度)の控え。毎フレーム Quaternion から求め直すと、90度付近や180度超えで
    // 打った値が別の組み合わせに化けるので、回転が変わっていない間はこちらを表示する
    OriGine::EntityHandle eulerOwner_;
    OriGine::Vec3f eulerDegrees_{};
};

/// <summary>
/// 追加できる型を選択行で並べる(+ Add Component と ArcheType の画面で共通)。
/// 姿勢の4型は「Transform」1行にまとめ、型名は Translate で受け渡す(1つあれば4型に揃う)。
/// Parent は SetParent でしか付けられないので出さない
/// </summary>
/// <returns>クリックされた行の型名。無ければ空</returns>
::std::string DrawComponentTypeRows(const ::std::string& _search, const ::std::vector<::std::string>& _selected);

/// <summary>
/// Entityに追加する Componentを 選択するエリア
/// </summary>
class SelectAddComponentArea
    : public Editor::Area {
    // コマンドクラスへのfriend宣言
    friend class ::AddComponentTypeNamesCommand;
    friend class ::RemoveComponentTypeNamesCommand;
    friend class ::ClearComponentTypeNamesCommand;
    friend class ::SetComponentTargetEntitiesCommand;
    friend class ::ClearComponentTargetEntitiesCommand;

public:
    SelectAddComponentArea(SceneEditorWindow* _parentWindow);
    ~SelectAddComponentArea();

    void Initialize();
    void DrawGui();
    void Finalize();

protected:
    /// ==========================================
    /// Region
    /// ==========================================

    /// <summary>
    /// Entityに追加するComponentのリストを表示するRegion
    /// </summary>
    class ComponentListRegion
        : public Editor::Region {
    public:
        ComponentListRegion(SelectAddComponentArea* _parentArea);
        ~ComponentListRegion();

        void Initialize();
        void DrawGui();
        void Finalize();

    private:
        SelectAddComponentArea* parentArea_ = nullptr;
        ::std::string searchBuff_           = "";
    };

private:
    SceneEditorWindow* parentWindow_ = nullptr;
    ::std::list<OriGine::EntityHandle> targetEntityHandles_;
    ::std::vector<::std::string> componentTypeNames_;

public:
    void ClearTarget() { targetEntityHandles_.clear(); }
    void SetTargets(const ::std::list<OriGine::EntityHandle>& _targets);

    // アクセサメソッド
    const ::std::list<OriGine::EntityHandle>& GetTargetEntityHandles() const { return targetEntityHandles_; }
    void SetTargetEntityHandles(const ::std::list<OriGine::EntityHandle>& _handles) { targetEntityHandles_ = _handles; }
    const ::std::vector<::std::string>& GetComponentTypeNames() const { return componentTypeNames_; }
    void SetComponentTypeNames(const ::std::vector<::std::string>& _names) { componentTypeNames_ = _names; }
    void AddComponentTypeName(const ::std::string& _name) { componentTypeNames_.push_back(_name); }
    void RemoveComponentTypeName(const ::std::string& _name);
    void ClearComponentTypeNames() { componentTypeNames_.clear(); }
};

#endif // _DEBUG
