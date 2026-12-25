#include "IEditor.h"

#ifdef ORIGINE_EDITOR_ENABLED
#include "EditorController.h"
#include "component/ComponentInfoRegistry.h"
#include "scene/Scene.h"
#include "sceneEditor/SceneEditor.h"
#include "imGuiManager/ImGuiManager.h"
#include <imgui/imgui_internal.h>

using namespace OriGine;

void Editor::Menu::DrawGui() {
    for (auto& [name, item] : menuItems_) {
        if (!item) {
            continue;
        }
        item->DrawGui();
    }
}

void Editor::Area::DrawGui() {
    bool isOpen = isOpen_.Current();

    if (!isOpen) {
        isOpen_.Set(isOpen);
        isFocused_.Set(ImGui::IsWindowFocused());
        UpdateFocusAndOpenState();
        return; // ウィンドウが開いていない場合はここで終了
    }

    if (ImGui::Begin(name_.c_str(), &isOpen)) {
        areaSize_ = ImGui::GetContentRegionAvail();

        // regions_ 描画
        for (auto& [name, region] : regions_) {
            if (region) {
                ImGui::BeginGroup();
                region->DrawGui();
                ImGui::EndGroup();
            }
        }
    }

    isOpen_.Set(isOpen);
    isFocused_.Set(ImGui::IsWindowFocused());
    UpdateFocusAndOpenState();
    ImGui::End();
}

void Editor::Area::Finalize() {
    for (auto& [name, region] : regions_) {
        region->Finalize();
        region.reset();
    }
}

void Editor::Area::UpdateFocusAndOpenState() {
    if (isOpen_.IsChanged()) {
        if (isOpen_.IsTrigger()) {
            auto command = std::make_unique<WindowOpenCommand>(&isOpen_, true);
            OriGine::EditorController::GetInstance()->PushCommand(std::move(command));
        } else if (isOpen_.IsRelease()) {
            auto command = std::make_unique<WindowOpenCommand>(&isOpen_, false);
            OriGine::EditorController::GetInstance()->PushCommand(std::move(command));
        }
    }
}

void Editor::Window::UpdateFocusAndOpenState() {
    if (isFocused_.IsChanged()) {
        if (isFocused_.IsTrigger()) {
            auto command = std::make_unique<WindowFocusCommand>(title_, &isFocused_, true);
            OriGine::EditorController::GetInstance()->PushCommand(std::move(command));
        } else if (isFocused_.IsRelease()) {
            auto command = std::make_unique<WindowFocusCommand>(title_, &isFocused_, false);
            OriGine::EditorController::GetInstance()->PushCommand(std::move(command));
        }
    }
    if (isOpen_.IsChanged()) {
        if (isOpen_.IsTrigger()) {
            auto command = std::make_unique<WindowOpenCommand>(&isOpen_, true);
            OriGine::EditorController::GetInstance()->PushCommand(std::move(command));
        } else if (isOpen_.IsRelease()) {
            auto command = std::make_unique<WindowOpenCommand>(&isOpen_, false);
            OriGine::EditorController::GetInstance()->PushCommand(std::move(command));
        }
    }
}

void Editor::Window::DrawGui() {
    ///=================================================================================================
    // Main DockSpace Window
    ///=================================================================================================

    ImGuiViewport* viewport = ImGui::GetMainViewport();
    if (isMaximized_) {
        ImGui::SetNextWindowPos(viewport->Pos);
        ImGui::SetNextWindowSize(viewport->Size);
    }

    ImGui::SetNextWindowViewport(viewport->ID);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
    ImGui::PopStyleVar(2);

    bool isOpen = isOpen_.Current();
    if (!isOpen) {
        return; // ウィンドウが開いていない場合はここで終了
    }

    if (ImGui::Begin(title_.c_str(), &isOpen, windowFlags_)) {

        windowPos_  = ImGui::GetWindowPos();
        windowSize_ = ImGui::GetWindowSize();

        // 固有のDockSpace ID
        ImGuiID dockspaceID = ImGui::GetID((title_ + "_DockSpace").c_str());

        ImGui::DockSpace(dockspaceID, ImVec2(0, 0), dockFlags_);

        // メニュー
        if (ImGui::BeginMenuBar()) {
            for (auto& [name, menu] : menus_) {
                if (menu && ImGui::BeginMenu(name.c_str())) {
                    menu->SetOpen(true);
                    menu->DrawGui();
                    ImGui::EndMenu();
                }
            }
            ImGui::EndMenuBar();
        }

        // 子ウィンドウ描画
        for (auto& [name, area] : areas_) {
            if (area) {
                // 子ウィンドウに親DockSpace IDを渡す
                area->DrawGui();
            }
        }
    }

    isOpen_.Set(isOpen);
    isFocused_.Set(ImGui::IsWindowFocused());
    UpdateFocusAndOpenState();

    ImGui::End();
}

void Editor::Window::Finalize() {
    // エリアの終了処理
    for (auto& [name, area] : areas_) {
        area->Finalize();
    }
    areas_.clear();

    // メニューの終了処理
    for (auto& [name, menu] : menus_) {
        menu->Finalize();
    }
    menus_.clear();
}

void Editor::Window::WindowOpenMessage() {
    auto command = std::make_unique<WindowOpenCommand>(&isOpen_, true);
    OriGine::EditorController::GetInstance()->PushCommand(std::move(command));
}

void Editor::Window::WindowCloseMessage() {
    auto command = std::make_unique<WindowOpenCommand>(&isOpen_, false);
    OriGine::EditorController::GetInstance()->PushCommand(std::move(command));
}

void Editor::Menu::Finalize() {
    for (auto& [name, item] : menuItems_) {
        item->Finalize();
        item.reset();
    }
}

namespace {
Scene* GetEditingScene() {
    auto* window = OriGine::EditorController::GetInstance()->GetWindow<SceneEditorWindow>();
    return window ? window->GetCurrentScene() : nullptr;
}
} // namespace

EditTarget::EditTarget(void* _target) : EditTarget(_target, GetEditingScene()) {}

EditTarget::EditTarget(void* _target, Scene* _scene) : raw_(_target) {
    if (!_target || !_scene) {
        return;
    }
    // 全 Chunk を見るが、コマンドを作るとき(ユーザーの操作1回)だけなので十分軽い
    const std::byte* address = static_cast<const std::byte*>(_target);
    _scene->GetComponentRepositoryRef()->ForEachArchetype(ComponentMask{}, [&](Archetype& _archetype) {
        for (Chunk* chunk : _archetype.chunks_) {
            if (address < chunk->buffer_ || address >= chunk->buffer_ + kChunkSize) {
                continue;
            }
            const size_t position = static_cast<size_t>(address - chunk->buffer_);
            for (ComponentTypeId typeId = 0; typeId < kMaxComponentTypes; ++typeId) {
                if (!_archetype.componentMask_.test(typeId)) {
                    continue;
                }
                const size_t begin = _archetype.componentOffsets_[typeId];
                const size_t size  = ComponentInfoRegistry::GetComponentInfo(typeId).size_;
                if (position < begin || position >= begin + size * chunk->entityCount_) {
                    continue;
                }
                const EntityId id = _archetype.GetEntityIds(chunk)[(position - begin) / size];
                owner_            = _scene->GetEntityRepository()->GetEntities()[id].GetHandle();
                typeId_           = typeId;
                offset_           = (position - begin) % size;
            }
        }
    });
}

void* EditTarget::Get() const {
    return Get(GetEditingScene());
}

void* EditTarget::Get(Scene* _scene) const {
    if (typeId_ == kInvalidComponentTypeId) {
        return raw_;
    }
    if (!_scene || !_scene->GetEntity(owner_)) {
        return nullptr;
    }
    void* component = _scene->GetComponentRaw(owner_, typeId_);
    return component ? static_cast<std::byte*>(component) + offset_ : nullptr;
}

Vec2f ConvertMouseToGuiWindow(const Vec2f& _mousePos, const Vec2f& _guiWindowLT, const ImVec2& _guiWindowSize, const Vec2f& _originalResolution) {
    // SceneView 内での相対的なマウス座標を計算
    Vec2f relative = _mousePos - _guiWindowLT;

    // SceneView のスケールを計算
    float scaleX = _originalResolution[X] / _guiWindowSize[X];
    float scaleY = _originalResolution[Y] / _guiWindowSize[Y];

    // ゲーム内の座標に変換
    Vec2f gamePos;
    gamePos[X] = relative[X] * scaleX;
    gamePos[Y] = relative[Y] * scaleY;

    return gamePos;
}

WindowOpenCommand::WindowOpenCommand(
    DiffValue<bool>* _windowOpenState, bool _to)
    : windowOpenState_(_windowOpenState), to_(_to) {}
WindowOpenCommand::~WindowOpenCommand() {}

void WindowOpenCommand::Execute() {
    if (!windowOpenState_) {
        LOG_ERROR("WindowOpenCommand: Window is null.");
        return;
    }
    windowOpenState_->Set(to_);
    windowOpenState_->Sync();
}

void WindowOpenCommand::Undo() {
    if (!windowOpenState_) {
        LOG_ERROR("WindowOpenCommand: Window is null.");
        return;
    }
    windowOpenState_->Set(!to_);
    windowOpenState_->Sync();
}

WindowFocusCommand::WindowFocusCommand(
    const std::string& _windowName, DiffValue<bool>* _windowOpenState, bool _to)
    : windowName_(_windowName), windowOpenState_(_windowOpenState), to_(_to) {
}
WindowFocusCommand::~WindowFocusCommand() {}

void WindowFocusCommand::Execute() {
    if (!windowOpenState_) {
        LOG_ERROR("WindowFocusCommand: Window is null.");
        return;
    }
    // ウィンドウのフォーカス状態を設定
    windowOpenState_->Set(to_);
    windowOpenState_->Sync();
}

void WindowFocusCommand::Undo() {
    if (!windowOpenState_) {
        LOG_ERROR("WindowFocusCommand: Window is null.");
        return;
    }
    // ウィンドウのフォーカス状態を元に戻す
    windowOpenState_->Set(!to_);
    windowOpenState_->Sync();
}

#endif // _DEBUG
