#pragma once

#ifdef ORIGINE_EDITOR_ENABLED

/// parent
#include "editor/IEditor.h"

/// stl
#include <list>
#include <string>
#include <vector>

/// ECS
#include "component/IComponent.h"
#include "component/transform/TransformComponents.h"
#include "system/ISystem.h"
#include "system/SystemCategory.h"

/// externals
#include <nlohmann/json.hpp>

/// Forward declarations
class EntityInspectorArea;
class SelectAddComponentArea;
class SceneEditorWindow;

namespace OriGine {
class Scene;
}

// ==========================================
// EntityInspectorArea Commands
// ==========================================

/// <summary>
/// 編集中のエンティティを変更するコマンド
/// </summary>
class ChangeEditEntityCommand
    : public IEditCommand {
public:
    ChangeEditEntityCommand(EntityInspectorArea* _inspectorArea, const OriGine::EntityHandle& _toHandle, const OriGine::EntityHandle& _fromHandle);
    ~ChangeEditEntityCommand() override = default;
    /// <summary>画面の状態を変えるだけなので履歴に積まない</summary>
    bool IsUndoable() const override { return false; }

    void Execute() override;
    void Undo() override;

private:
    EntityInspectorArea* inspectorArea_ = nullptr;
    OriGine::EntityHandle toHandle_     = OriGine::EntityHandle();
    OriGine::EntityHandle fromHandle_   = OriGine::EntityHandle();
};

// ==========================================
// EntityInformationRegion Commands
// ==========================================

/// <summary>
/// Entityのユニーク性を変更するコマンド
/// </summary>
class ChangeEntityUniquenessCommand
    : public IEditCommand {
public:
    ChangeEntityUniquenessCommand(EntityInspectorArea* _inspectorArea, const OriGine::EntityHandle& _entityHandle, bool _oldValue)
        : inspectorArea_(_inspectorArea), entityHandle_(_entityHandle), oldValue_(_oldValue), newValue_(!oldValue_) {}
    ~ChangeEntityUniquenessCommand() override = default;
    void Execute() override;
    void Undo() override;

private:
    EntityInspectorArea* inspectorArea_ = nullptr;
    OriGine::EntityHandle entityHandle_ = OriGine::EntityHandle();
    bool oldValue_                      = false;
    bool newValue_                      = true;
};

/// <summary>
/// Entityを保存対象にするか変更するコマンド
/// </summary>
class ChangeEntityShouldSaveCommand
    : public IEditCommand {
public:
    ChangeEntityShouldSaveCommand(EntityInspectorArea* _inspectorArea, const OriGine::EntityHandle& _entityHandle, bool _oldValue)
        : inspectorArea_(_inspectorArea), entityHandle_(_entityHandle), oldValue_(_oldValue), newValue_(!oldValue_) {}
    ~ChangeEntityShouldSaveCommand() override = default;
    void Execute() override;
    void Undo() override;

private:
    EntityInspectorArea* inspectorArea_ = nullptr;
    OriGine::EntityHandle entityHandle_ = OriGine::EntityHandle();
    bool oldValue_                      = false;
    bool newValue_                      = true;
};

/// <summary>
/// 座標の親を付け替えるコマンド(見た目の位置は保つ)
/// </summary>
class ChangeParentCommand
    : public IEditCommand {
public:
    /// <param name="_newParent">無効なハンドルなら親なしにする</param>
    ChangeParentCommand(EntityInspectorArea* _inspectorArea, const OriGine::EntityHandle& _child, const OriGine::EntityHandle& _newParent);
    ~ChangeParentCommand() override = default;
    void Execute() override;
    void Undo() override;

private:
    EntityInspectorArea* inspectorArea_ = nullptr;
    OriGine::EntityHandle child_;
    OriGine::EntityHandle newParent_;
    OriGine::EntityHandle oldParent_;
    // 行列からの分解では元の値に正確には戻らないので、Undo 用に変更前のローカル値を持つ
    OriGine::Vec3f oldScale_;
    OriGine::Quaternion oldRotate_;
    OriGine::Vec3f oldTranslate_;
};

/// <summary>
/// Entityの名前を変更するコマンド
/// </summary>
class ChangeEntityNameCommand
    : public IEditCommand {
public:
    ChangeEntityNameCommand(EntityInspectorArea* _inspectorArea, const OriGine::EntityHandle& _entityHandle, const ::std::string& _newName);
    ~ChangeEntityNameCommand() override = default;
    void Execute() override;
    void Undo() override;

private:
    void RefreshNameField(const ::std::string& _name);

    EntityInspectorArea* inspectorArea_ = nullptr;
    OriGine::EntityHandle entityHandle_ = OriGine::EntityHandle();
    ::std::string oldName_;
    ::std::string newName_;
};

/// <summary>
/// 座標の親子1組と、そのときの子の親基準の値。親を失うと値がワールド値に書き換わるので、一緒に控える
/// </summary>
struct TransformLink {
    OriGine::EntityHandle child, parent;
    OriGine::Vec3f scale;
    OriGine::Quaternion rotate;
    OriGine::Vec3f translate;
};

/// <summary>
/// Entityを削除するコマンド
/// </summary>
class DeleteEntityCommand
    : public IEditCommand {
public:
    DeleteEntityCommand(EntityInspectorArea* _parentArea, const OriGine::EntityHandle& _entityHandle);
    ~DeleteEntityCommand() override = default;
    void Execute() override;
    void Undo() override;

private:
    EntityInspectorArea* parentArea_ = nullptr;
    OriGine::EntityHandle entityHandle_;

    // 以下は Execute のたびに控え直す。どれも entityData_ 1体の JSON だけからは戻らない
    nlohmann::json entityData_; // 本体と、親の "Children" に入らない(保存しない)寿命の子孫
    ::std::vector<::std::pair<OriGine::EntityHandle, OriGine::EntityHandle>> lifeLinks_; // {子, 寿命の親}
    ::std::vector<OriGine::EntityHandle> unsaved_; // 保存しない設定は JSON に無い
    ::std::vector<TransformLink> transformLinks_; // 消える範囲の外に残る座標の子
};

// ==========================================
// EntityComponentRegion Commands
// ==========================================

/// <summary>
/// EntityのComponentを削除するコマンド
/// </summary>
class RemoveComponentFromEditListCommand
    : public IEditCommand {
public:
    /// <param name="_componentTypeNames">まとめて外す型。undo 1回で全部戻る(Transform の4型)</param>
    RemoveComponentFromEditListCommand(EntityInspectorArea* _parentArea, const ::std::vector<::std::string>& _componentTypeNames);
    ~RemoveComponentFromEditListCommand() override = default;
    void Execute() override;
    void Undo() override;

private:
    EntityInspectorArea* parentArea_ = nullptr;
    ::std::vector<::std::string> componentTypeNames_;
    // 選択は履歴に無いので、undo の時点の編集中の Entity が同じとは限らない。作ったときの対象を控える
    OriGine::EntityHandle entityHandle_;
    ::std::vector<nlohmann::json> componentData_; // componentTypeNames_ と同じ順
    // 姿勢の型を外すと自分と子が座標の親なしになる。Execute のたびに控え直す
    ::std::vector<TransformLink> transformLinks_;
};

// ==========================================
// SelectAddComponentArea Commands
// ==========================================

/// <summary>
/// 追加するComponentを追加するコマンド
/// </summary>
class AddComponentTypeNamesCommand
    : public IEditCommand {
public:
    AddComponentTypeNamesCommand(SelectAddComponentArea* _parentArea, const ::std::string& _componentTypeName)
        : parentArea_(_parentArea), componentTypeName_(_componentTypeName) {}
    ~AddComponentTypeNamesCommand() override = default;
    /// <summary>画面の状態を変えるだけなので履歴に積まない</summary>
    bool IsUndoable() const override { return false; }
    void Execute() override;
    void Undo() override;

private:
    SelectAddComponentArea* parentArea_ = nullptr;
    ::std::string componentTypeName_;
};

/// <summary>
/// 追加するComponentを削除するコマンド
/// </summary>
class RemoveComponentTypeNamesCommand
    : public IEditCommand {
public:
    RemoveComponentTypeNamesCommand(SelectAddComponentArea* _parentArea, const ::std::string& _componentTypeName)
        : parentArea_(_parentArea), componentTypeName_(_componentTypeName) {}
    ~RemoveComponentTypeNamesCommand() override = default;
    /// <summary>画面の状態を変えるだけなので履歴に積まない</summary>
    bool IsUndoable() const override { return false; }
    void Execute() override;
    void Undo() override;

private:
    SelectAddComponentArea* parentArea_ = nullptr;
    ::std::string componentTypeName_;
};

/// <summary>
/// 追加するComponentを全て取り消すコマンド
/// </summary>
class ClearComponentTypeNamesCommand
    : public IEditCommand {
public:
    ClearComponentTypeNamesCommand(SelectAddComponentArea* _parentArea)
        : parentArea_(_parentArea) {}
    ~ClearComponentTypeNamesCommand() override = default;
    /// <summary>画面の状態を変えるだけなので履歴に積まない</summary>
    bool IsUndoable() const override { return false; }

    void Execute() override;
    void Undo() override;

private:
    SelectAddComponentArea* parentArea_ = nullptr;
    ::std::vector<::std::string> componentTypeNames_;
};

/// <summary>
/// コンポーネントを追加する対象のエンティティを設定するコマンド
/// </summary>
class SetComponentTargetEntitiesCommand
    : public IEditCommand {
public:
    SetComponentTargetEntitiesCommand(SelectAddComponentArea* _parentArea, const ::std::list<OriGine::EntityHandle>& _targets);
    ~SetComponentTargetEntitiesCommand() override = default;
    /// <summary>画面の状態を変えるだけなので履歴に積まない</summary>
    bool IsUndoable() const override { return false; }
    void Execute() override;
    void Undo() override;

private:
    SelectAddComponentArea* parentArea_ = nullptr;
    ::std::list<OriGine::EntityHandle> targetEntityHandles_;
    ::std::list<OriGine::EntityHandle> previousTargetEntityHandles_;
};

/// <summary>
/// コンポーネントを追加する対象のエンティティをクリアするコマンド
/// </summary>
class ClearComponentTargetEntitiesCommand
    : public IEditCommand {
public:
    ClearComponentTargetEntitiesCommand(SelectAddComponentArea* _parentArea);
    ~ClearComponentTargetEntitiesCommand() override = default;
    /// <summary>画面の状態を変えるだけなので履歴に積まない</summary>
    bool IsUndoable() const override { return false; }
    void Execute() override;
    void Undo() override;

private:
    SelectAddComponentArea* parentArea_ = nullptr;
    ::std::list<OriGine::EntityHandle> previousTargetEntityHandles_;
};

// ==========================================
// Standalone Commands
// ==========================================

/// <summary>
/// エンティティからコンポーネントを削除するコマンド
/// </summary>
class RemoveComponentForEntityCommand
    : public IEditCommand {
public:
    RemoveComponentForEntityCommand(OriGine::Scene* _scene, const ::std::string& _componentTypeName, const OriGine::EntityHandle& _entityHandle);
    ~RemoveComponentForEntityCommand() override = default;
    void Execute() override;
    void Undo() override;

private:
    OriGine::Scene* scene_ = nullptr;
    ::std::string componentTypeName_;
    OriGine::EntityHandle entityHandle_ = OriGine::EntityHandle();
    nlohmann::json componentData_;
};

#endif // _DEBUG
