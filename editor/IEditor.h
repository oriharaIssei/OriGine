#pragma once

#ifdef ORIGINE_EDITOR_ENABLED

/// stl
#include <algorithm>
#include <concepts>
#include <functional>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

/// editor
#include <imgui/imgui.h>
// logger
#include "logger/Logger.h"

/// util
#include "util/DiffValue.h"

/// ECS
#include "component/ComponentTypeId.h"
#include "entity/EntityHandle.h"

/// math
#include <Vector2.h>

/// DLL境界
#include "OriGineApi.h"

namespace Editor {
// Blenderを参考
// https://colorful-pico.net/introduction-to-addon-development-in-blender/2.7/html/chapter_99/00_Glossary.html
// https://docs.blender.org/manual/ja/dev/interface/window_system/index.html

/// <summary>
/// GuiWindowの最小単位.ボタンやテキストフィールドなどのUI要素を持つところ.
/// </summary>
class Region {
public:
    Region(const std::string& _name) : name_(_name) {}
    virtual ~Region() {}
    virtual void Initialize() = 0;
    virtual void DrawGui()    = 0;
    virtual void Finalize()   = 0;

protected:
    std::string name_;

public:
    const std::string& GetName() const { return name_; }
    void SetName(const std::string& name) { name_ = name; }
};

/// <summary>
/// MenuItem.メニューの項目を表す.
/// </summary>
class MenuItem {
public:
    MenuItem(const std::string& _name) : name_(_name) {}
    virtual ~MenuItem()       = default;
    virtual void Initialize() = 0;
    virtual void DrawGui()    = 0;
    virtual void Finalize()   = 0;

protected:
    std::string name_           = "Unknown"; // MenuItemの名前
    DiffValue<bool> isSelected_ = false; // MenuItemが開いているかどうか
public:
    const std::string& GetName() const { return name_; }
    void SetName(const std::string& name) { name_ = name; }

    DiffValue<bool> isSelected() const { return isSelected_; }
    DiffValue<bool>& isSelected() { return isSelected_; }

    void SetSelected(bool _selected, bool _sync = false) {
        isSelected_.Set(_selected);
        if (_sync) {
            isSelected_.Sync();
        }
    }
};

/// <summary>
/// Menu.メニューアイテムのコンテナ.
/// </summary>
class Menu {
public:
    Menu(const std::string& _name) : name_(_name) {}
    virtual ~Menu() {}

    virtual void Initialize() = 0;
    virtual void DrawGui();
    virtual void Finalize();

protected:
    std::string name_          = "Unknown"; // Menuの名前
    DiffValue<bool> isOpen_    = false; // Menuが開いているかどうか
    DiffValue<bool> isFocused_ = false; // Menuがフォーカスされているかどうか
    std::unordered_map<std::string, std::shared_ptr<MenuItem>> menuItems_; // Menuに含まれるMenuItem
public:
    const std::string& GetName() const { return name_; }
    void SetName(const std::string& name) { name_ = name; }

    DiffValue<bool> IsOpen() const { return isOpen_; }
    DiffValue<bool>& IsOpenRef() { return isOpen_; }
    void SetOpen(bool open, bool sync = false) {
        isOpen_.Set(open);
        if (sync) {
            isOpen_.Sync();
        }
    }

    DiffValue<bool> IsFocused() const { return isFocused_; }
    void SetFocused(bool focused, bool sync = false) {
        isFocused_.Set(focused);
        if (sync) {
            isFocused_.Sync();
        }
    }

    const std::unordered_map<std::string, std::shared_ptr<MenuItem>>& GetMenuItems() const { return menuItems_; }
    std::unordered_map<std::string, std::shared_ptr<MenuItem>>& GetMenuItemsRef() { return menuItems_; }
    void AddMenuItem(std::shared_ptr<MenuItem> item, bool _isInit = true) {
        if (!item) {
            return; // nullptrチェック
        }
        if (menuItems_.find(item->GetName()) != menuItems_.end()) {
            LOG_INFO("MenuItem with name '{}' already exists in this menu.", item->GetName());
            return;
        }

        if (_isInit) {
            item->Initialize();
        }

        menuItems_[item->GetName()] = item;
    }
};

/// <summary>
/// View,特定の空間を表示するクラス.
/// </summary>
class Area {
public:
    Area(const std::string& _name) : name_(_name) {}
    virtual ~Area() {}

    virtual void Initialize() {};
    virtual void DrawGui();
    virtual void Finalize();

protected:
    void UpdateFocusAndOpenState();

protected:
    std::string name_        = "Unknown";
    OriGine::Vec2f areaSize_ = OriGine::Vec2f(1280.f, 720.f); // Areaのサイズ

    DiffValue<bool> isOpen_    = true; // Areaが開いているかどうか
    DiffValue<bool> isFocused_ = false; // Areaがフォーカスされているかどうか

    std::unordered_map<std::string, std::shared_ptr<Region>> regions_; // Areaに含まれるRegion
public:
    const std::string& GetName() const { return name_; }
    void SetName(const std::string& name) { name_ = name; }

    const DiffValue<bool>& IsOpen() const { return isOpen_; }
    void SetOpen(bool _open, bool _sync = false) {
        isOpen_.Set(_open);
        if (_sync) {
            isOpen_.Sync();
        }
    }
    const DiffValue<bool>& IsFocused() const { return isFocused_; }
    void SetFocused(bool _focused, bool _sync = false) {
        isFocused_.Set(_focused);
        if (_sync) {
            isFocused_.Sync();
        }
    }

    const OriGine::Vec2f& GetAreaSize() const { return areaSize_; }
    void SetAreaSize(const OriGine::Vec2f& size) { areaSize_ = size; }

    std::unordered_map<std::string, std::shared_ptr<Region>>& GetRegions() { return regions_; }
    void AddRegion(std::shared_ptr<Region> region, bool _isInit = true) {
        if (!region) {
            return; // nullptrチェック
        }
        if (regions_.find(region->GetName()) != regions_.end()) {
            LOG_INFO("Region with name '{}' already exists in this area.", region->GetName());
            return;
        }
        if (_isInit) {
            region->Initialize();
        }
        regions_[region->GetName()] = region;
    }
    void RemoveRegion(const std::string& regionName) {
        auto it = regions_.find(regionName);
        if (it != regions_.end()) {
            regions_.erase(it);
        } else {
            LOG_INFO("Region with name '{}' not found in this area.", regionName);
        }
    }
    void ClearRegions() {
        regions_.clear();
    }
};

/// <summary>
/// Window.1画面の単位.
/// </summary>
class ORIGINE_API Window {
public:
    Window(const std::string& _title)
        : title_(_title) {}
    virtual ~Window() {};

    virtual void Initialize() = 0;
    virtual void DrawGui();
    virtual void Finalize();

    void WindowOpenMessage();
    void WindowCloseMessage();

protected:
    void UpdateFocusAndOpenState();

protected:
    std::string title_;
    DiffValue<bool> isOpen_    = true;
    DiffValue<bool> isFocused_ = false; // Windowがフォーカスされているかどうか

    bool initializedDockSpace_ = false; // DockSpaceの初期化が完了しているかどうか

    /// Window
    ImGuiWindowFlags windowFlags_ =
        ImGuiWindowFlags_MenuBar | ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoNavFocus;
    ImGuiDockNodeFlags dockFlags_ = ImGuiDockNodeFlags_None; // DockSpaceのフラグ

    OriGine::Vec2f windowSize_ = OriGine::Vec2f(1280.f, 720.f); // Windowのサイズ
    OriGine::Vec2f windowPos_  = OriGine::Vec2f(0.f, 0.f); // Windowの位置
    bool isMaximized_          = false; // Windowが最大化されているかどうか
    bool isMinimized_          = false; // Windowが最小化されているかどうか

    std::unordered_map<std::string, std::shared_ptr<Area>> areas_; // Windowに含まれるArea
    std::unordered_map<std::string, std::shared_ptr<Menu>> menus_; // Windowに含まれるMenu
public:
    const std::string& GetTitle() const { return title_; }
    void SetTitle(const std::string& title) { title_ = title; }
    bool IsOpen() const { return isOpen_.Current(); }
    DiffValue<bool>& IsOpenRef() { return isOpen_; }
    void SetOpen(bool open, bool sync = false) {
        isOpen_ = open;
        if (sync) {
            isOpen_.Sync();
        }
    }

    bool IsFocused() const { return isFocused_.Current(); }
    DiffValue<bool>& IsFocusedRef() { return isFocused_; }
    void SetFocused(bool focused, bool sync = false) {
        isFocused_.Set(focused);
        if (sync) {
            isFocused_.Sync();
        }
    }

    ImGuiWindowFlags GetWindowFlags() const { return windowFlags_; }
    void SetWindowFlags(ImGuiWindowFlags flags) { windowFlags_ = flags; }
    void AddWindowFlags(ImGuiWindowFlags flags) { windowFlags_ |= flags; }
    void RemoveWindowFlags(ImGuiWindowFlags flags) { windowFlags_ &= ~flags; }
    ImGuiDockNodeFlags GetDockFlags() const { return dockFlags_; }
    void SetDockFlags(ImGuiDockNodeFlags flags) { dockFlags_ = flags; }
    void AddDockFlags(ImGuiDockNodeFlags flags) { dockFlags_ |= flags; }
    void RemoveDockFlags(ImGuiDockNodeFlags flags) { dockFlags_ &= ~flags; }

    const OriGine::Vec2f& GetWindowSize() const { return windowSize_; }
    const OriGine::Vec2f& GetWindowPos() const { return windowPos_; }

    const std::unordered_map<std::string, std::shared_ptr<Area>>& GetAreas() const { return areas_; }
    std::unordered_map<std::string, std::shared_ptr<Area>>& GetAreasRef() { return areas_; }
    std::shared_ptr<Area> GetArea(const std::string& areaName) const {
        auto it = areas_.find(areaName);
        if (it != areas_.end()) {
            return it->second;
        }
        LOG_INFO("Area with name '{}' not found in this window.", areaName);
        return nullptr;
    }
    void AddArea(std::shared_ptr<Area> area, bool _isInit = true) {
        if (!area) {
            return; // nullptrチェック
        }
        if (areas_.find(area->GetName()) != areas_.end()) {
            LOG_INFO("Area with name '{}' already exists in this window.", area->GetName());
            return;
        }

        if (_isInit) {
            area->Initialize();
        }

        areas_[area->GetName()] = area;
    }
    void RemoveArea(const std::string& areaName) {
        auto it = areas_.find(areaName);
        if (it != areas_.end()) {
            areas_.erase(it);
        } else {
            LOG_INFO("Area with name '{}' not found in this window.", areaName);
        }
    }
    void ClearAreas() {
        areas_.clear();
    }

    const std::unordered_map<std::string, std::shared_ptr<Menu>>& GetMenus() const { return menus_; }
    std::unordered_map<std::string, std::shared_ptr<Menu>>& GetMenusRef() { return menus_; }
    void AddMenu(std::shared_ptr<Menu> menu, bool _isInit = true) {
        if (!menu) {
            return; // nullptrチェック
        }
        if (menus_.find(menu->GetName()) != menus_.end()) {
            LOG_WARN("Menu with name '{}' already exists in this window.", menu->GetName());
            return;
        }
        if (_isInit) {
            menu->Initialize();
        }
        menus_[menu->GetName()] = menu;
    }
    void ClearMenus() {
        menus_.clear();
    }
};

};

namespace OriGine {
class Scene;
}

/// <summary>
/// コマンドの編集対象。Chunk 内の Component は、型の追加・削除や他の Entity の削除で動くので、
/// 生ポインタを Undo まで持つと別の Entity を書き換える。Component の中を指すポインタは
/// (Entity, 型, オフセット) で覚えて、使うたびに引き直す。
/// それ以外(エディタの設定値や、Component が持つ vector の要素など)は生ポインタのまま扱う
/// </summary>
class ORIGINE_API EditTarget {
public:
    /// <summary>編集中のシーンの Component を指しているか調べて覚える</summary>
    explicit EditTarget(void* _target);
    EditTarget(void* _target, OriGine::Scene* _scene);

    /// <returns>今のアドレス。Entity か Component がもう無ければ nullptr</returns>
    void* Get() const;
    void* Get(OriGine::Scene* _scene) const;

private:
    void* raw_ = nullptr;
    OriGine::EntityHandle owner_;
    OriGine::ComponentTypeId typeId_ = OriGine::kInvalidComponentTypeId; // 無効なら raw_ をそのまま使う
    size_t offset_                   = 0;
};

OriGine::Vec2f ConvertMouseToGuiWindow(const OriGine::Vec2f& _mousePos, const OriGine::Vec2f& _guiWindowLT, const ImVec2& _guiWindowSize, const OriGine::Vec2f& _originalResolution);

template <typename EditorWindowClass>
concept EditorWindow = std::derived_from<EditorWindowClass, Editor::Window>;

template <typename EditorAreaClass>
concept EditorArea = std::derived_from<EditorAreaClass, Editor::Area>;

template <typename EditorMenuClass>
concept EditorMenu = std::derived_from<EditorMenuClass, Editor::Menu>;

#pragma region DefaultCommand

/// <summary>
/// エディタ用コマンドのインターフェース
/// </summary>
class IEditCommand {
public:
    IEditCommand() {}
    virtual ~IEditCommand() {}

    /// @brief コマンド実行
    virtual void Execute() = 0;

    /// @brief コマンドの取り消し
    virtual void Undo() { Execute(); };

    /// <summary>
    /// undo の履歴に積むか。選択やウィンドウの操作のように中身を変えないものは false にする
    /// (実行はするが、履歴にも redo の列にも触らない)
    /// </summary>
    virtual bool IsUndoable() const { return true; }
};

/// <summary>
/// 複数のコマンドをまとめて実行・管理するクラス
/// </summary>
class CommandCombo
    : public IEditCommand {
public:
    CommandCombo() {}
    ~CommandCombo() {}

    void Execute() {
        for (auto& command : commands_) {
            command->Execute();
        }
        if (funcOnAfterCommand_) {
            funcOnAfterCommand_();
        }
    }
    void Undo() {
        for (auto& command : commands_) {
            command->Undo();
        }
        if (funcOnAfterCommand_) {
            funcOnAfterCommand_();
        }
    }

private:
    std::vector<std::shared_ptr<IEditCommand>> commands_;
    std::function<void()> funcOnAfterCommand_;
    std::function<void()> funcOnAfterUndoCommand_;

public:
    void AddCommand(std::shared_ptr<IEditCommand> command) {
        if (!command) {
            return; // nullptrチェック
        }
        commands_.emplace_back(command);
    }
    void SetFuncOnAfterCommand(std::function<void()> func, bool _syncFuncOnAfterUndoCommand = false) {
        funcOnAfterCommand_ = func;
        if (_syncFuncOnAfterUndoCommand) {
            funcOnAfterUndoCommand_ = func;
        }
    }
    void SetFuncOnAfterUndoCommand(std::function<void()> func) {
        funcOnAfterUndoCommand_ = func;
    }
};

/// <summary>
/// 値を設定するコマンド
/// </summary>
template <typename T>
class SetterCommand
    : public IEditCommand {
public:
    SetterCommand(T* _target, const T& _to, std::function<void(T*)> _funcOnAfterExecute = nullptr, bool _syncFuncOnAfter = true, std::function<void(T*)> _funcOnAfterUndo = nullptr)
        : funcOnAfterExecute_(_funcOnAfterExecute), target_(_target), to(_to) {
        if (_syncFuncOnAfter) {
            funcOnAfterUndoExecute_ = _funcOnAfterExecute;
        } else {
            funcOnAfterUndoExecute_ = _funcOnAfterUndo;
        }
        from = _target ? *_target : T(); // 初期値を設定
    }
    SetterCommand(T* _target, const T& _to, const T& _from, std::function<void(T*)> _funcOnAfterExecute = nullptr, bool _syncFuncOnAfter = true, std::function<void(T*)> _funcOnAfterUndo = nullptr)
        : funcOnAfterExecute_(_funcOnAfterExecute), target_(_target), to(_to), from(_from) {
        if (_syncFuncOnAfter) {
            funcOnAfterUndoExecute_ = _funcOnAfterExecute;
        } else {
            funcOnAfterUndoExecute_ = _funcOnAfterUndo;
        }
    }

    void Execute() override {
        T* target = static_cast<T*>(target_.Get());
        if (!target) {
            return;
        }
        *target = to;

        if (funcOnAfterExecute_) {
            funcOnAfterExecute_(target);
        }
    }
    void Undo() override {
        T* target = static_cast<T*>(target_.Get());
        if (!target) {
            return;
        }
        *target = from;
        if (funcOnAfterUndoExecute_) {
            funcOnAfterUndoExecute_(target);
        }
    }

private:
    std::function<void(T*)> funcOnAfterExecute_;
    std::function<void(T*)> funcOnAfterUndoExecute_;
    EditTarget target_;
    T to;
    T from;
};

template <typename T>
concept HasPushBack = requires(T a, typename T::value_type v) {
    { a.push_back(v) };
};
template <typename T>
concept HasPushFront = requires(T a, typename T::value_type v) {
    { a.push_front(v) };
};

template <typename T>
concept HasClear = requires(T a) {
    { a.clear() };
};
template <typename T>
concept HasErase = requires(T a, typename T::iterator it) {
    { a.erase(it) };
};

template <typename Container>
    requires HasPushBack<Container>
/// <summary>
/// コンテナに要素を追加するコマンド
/// </summary>
class AddElementCommand : public IEditCommand {
public:
    using ContainerType = Container;
    using Iterator      = typename Container::iterator;
    using ValueType     = typename Container::value_type;

    AddElementCommand(Container* container, const ValueType& value)
        : container_(container), value_(value) {}

    void Execute() override {
        container_->push_back(value_);
    }

    void Undo() override {
        if (!container_->empty()) {
            container_->pop_back();
        }
    }

private:
    Container* container_;
    ValueType value_;
};

// erase対応コンテナ用コマンド
template <typename Container>
    requires HasErase<Container>
/// <summary>
/// コンテナから要素を削除するコマンド
/// </summary>
class EraseElementCommand : public IEditCommand {
public:
    using ContainerType = Container;
    using Iterator      = typename Container::iterator;

    EraseElementCommand(Container* container, Iterator it)
        : container_(container), it_(it) {}

    void Execute() override {
        if (container_ && it_ != container_->end()) {
            backup_ = *it_;
            it_     = container_->erase(it_);
        }
    }

    void Undo() override {
        it_ = container_->insert(it_, backup_);
    }

private:
    Container* container_;
    Iterator it_;
    typename Container::value_type backup_;
};

template <typename Container>
/// <summary>
/// コンテナをソートするコマンド
/// </summary>
class SortCommand : public IEditCommand {
public:
    using ValueType = typename Container::value_type;
    using Compare   = std::function<bool(const ValueType&, const ValueType&)>;

    SortCommand(Container* container, Compare comp)
        : container_(container), comp_(comp) {}

    void Execute() override {
        // 元の順序を保存
        backup_.assign(container_->begin(), container_->end());
        std::sort(container_->begin(), container_->end(), comp_);
    }

    void Undo() override {
        // 元の順序に戻す
        if (container_) {
            container_->assign(backup_.begin(), backup_.end());
        }
    }

private:
    Container* container_;
    Compare comp_;
    std::vector<ValueType> backup_;
};

template <typename Container>
    requires HasClear<Container>
/// <summary>
/// コンテナをクリアするコマンド
/// </summary>
class ClearCommand : public IEditCommand {
public:
    using ValueType = typename Container::value_type;

    ClearCommand(Container* container)
        : container_(container) {}
    void Execute() override {
        // 元の順序を保存
        backup_.assign(container_->begin(), container_->end());
        container_->clear();
    }
    void Undo() override {
        // 元の順序に戻す
        if (container_) {
            container_->assign(backup_.begin(), backup_.end());
        }
    }

private:
    Container* container_;
    std::vector<typename Container::value_type> backup_;
};

/// <summary>
/// ウィンドウを開くコマンド
/// </summary>
class WindowOpenCommand
    : public IEditCommand {
public:
    WindowOpenCommand(DiffValue<bool>* _windowOpenState, bool _to = true);
    ~WindowOpenCommand() override;
    /// <summary>画面の状態を変えるだけなので履歴に積まない</summary>
    bool IsUndoable() const override { return false; }

    void Execute() override;
    void Undo() override;

private:
    DiffValue<bool>* windowOpenState_ = nullptr; // 開くウィンドウの状態へのポインタ

    bool to_ = true; // 開いた後の状態
};

/// <summary>
/// ウィンドウをフォーカスするコマンド
/// </summary>
class WindowFocusCommand
    : public IEditCommand {
public:
    WindowFocusCommand(const std::string& _windowName, DiffValue<bool>* _windowOpenState, bool _to = true);
    ~WindowFocusCommand() override;
    /// <summary>画面の状態を変えるだけなので履歴に積まない</summary>
    bool IsUndoable() const override { return false; }
    void Execute() override;
    void Undo() override;

private:
    std::string windowName_;
    DiffValue<bool>* windowOpenState_ = nullptr; // 開くウィンドウの状態へのポインタ

    bool to_ = true; // フォーカス後の状態
};
#pragma endregion DefaultCommand

#endif // _DEBUG
