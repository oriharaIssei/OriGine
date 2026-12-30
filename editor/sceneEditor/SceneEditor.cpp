#include "SceneEditor.h"
#include "ArchetypeArea.h"

#ifdef ORIGINE_EDITOR_ENABLED

/// engine
#include "input/InputManager.h"

/// ECS
// system
#include "system/SystemRunner.h"

/// editor
#include "editor/EditorController.h"

#include "editor/setting/SettingWindow.h"

#include "editor/sceneEditor/DevelopControlArea.h"
#include "editor/sceneEditor/EntityInspector.h"
#include "editor/sceneEditor/HierarchyArea.h"
#include "editor/sceneEditor/SceneEditorMenus.h"
#include "editor/sceneEditor/SceneViewArea.h"
#include "editor/sceneEditor/SystemInspector.h"

using namespace OriGine;

void SceneEditorWindow::Initialize() {
    InitializeScene();

    InitializeMenus();

    InitializeAreas();

    isMaximized_ = true; // 初期状態で最大化
}

void SceneEditorWindow::DrawGui() {
    if (isSceneChanged_) {
        LoadNextScene();
        isSceneChanged_ = false;
    } else {
        currentScene_->ExecuteDeleteEntities();
        Editor::Window::DrawGui();
    }
}
void SceneEditorWindow::LoadNextScene() {
    if (nextSceneName_.empty()) {
        LOG_ERROR("Next scene name is empty.");
        return;
    }
    FinalizeScene();
    FinalizeMenus();
    FinalizeAreas();

    OriGine::EditorController::GetInstance()->ClearCommandHistory();

    InitializeScene(nextSceneName_);
    InitializeMenus();
    InitializeAreas();

    editSceneName_.SetValue(currentScene_->GetName());
    GlobalVariables::GetInstance()->SaveFile("Settings", "SceneEditor");

    nextSceneName_ = "";
}

void SceneEditorWindow::Finalize() {
    editSceneName_.SetValue(currentScene_->GetName());

    FinalizeScene();

    FinalizeMenus();
    FinalizeAreas();

    GlobalVariables::GetInstance()->SaveFile("Settings", "SceneEditor");
}

void SceneEditorWindow::InitializeMenus() {
    // メニューの初期化
    auto fileMenu = std::make_unique<SceneEditorFileMenu>(this);
    AddMenu(std::move(fileMenu));
}

void SceneEditorWindow::InitializeAreas() {
    // エリアの初期化
    AddArea(std::make_unique<SceneViewArea>(this));
    AddArea(std::make_unique<HierarchyArea>(this));
    AddArea(std::make_unique<EntityInspectorArea>(this));
    AddArea(std::make_unique<SelectAddComponentArea>(this));
    AddArea(std::make_unique<ArchetypeEditorArea>(this));
    AddArea(std::make_unique<SystemInspectorArea>(this));
    AddArea(std::make_unique<DevelopControlArea>(this));
}

void SceneEditorWindow::InitializeScene(const std::string& _sceneName) {
    currentScene_ = std::make_unique<Scene>(_sceneName, Engine::GetInstance()->GetChunkAllocator());
    // エディタでもシステムは毎フレーム動くので、ゲームと同じく入力を渡す(渡さないと入力を読むシステムが落ちる)
    InputManager* input = InputManager::GetInstance();
    currentScene_->SetInputDevices(input->GetKeyboard(), input->GetMouse(), input->GetGamePad());
    currentScene_->Initialize();
}

void SceneEditorWindow::InitializeScene() {
    InitializeScene(editSceneName_);
}

void SceneEditorWindow::FinalizeMenus() {
    if (menus_.empty()) {
        return;
    }
    // メニューの終了処理
    for (auto& [name, menu] : menus_) {
        menu->Finalize();
    }
    menus_.clear();
}

void SceneEditorWindow::FinalizeAreas() {
    if (areas_.empty()) {
        return;
    }
    // エリアの終了処理
    for (auto& [name, area] : areas_) {
        area->Finalize();
    }
    areas_.clear();
}

void SceneEditorWindow::FinalizeScene() {
    if (!currentScene_) {
        return;
    }
    currentScene_->Finalize();
}

void AddComponentCommand::Execute() {
    auto sceneEditorWindow = OriGine::EditorController::GetInstance()->GetWindow<SceneEditorWindow>();
    auto currentScene      = sceneEditorWindow->GetCurrentScene();

    added_.clear();
    for (auto entityId : entityHandles_) {
        Entity* entity = currentScene->GetEntityRepositoryRef()->GetEntity(entityId);
        if (!entity) {
            LOG_ERROR("Entity with Handle : {} not found.", uuids::to_string(entityId.uuid));
            return;
        }

        // 追加先は対象として渡されたエンティティ。以前は編集中のエンティティへ追加しており、
        // 複数選択で同じエンティティに重複して付く一方、Undo は entityId 側から外そうとして食い違っていた。
        // 1 Entity につき同じ型は1個なので、既に持っている Entity への追加は失敗する(Undo の対象にもしない)。
        const ComponentMask before = currentScene->GetComponentMask(entityId);
        if (!currentScene->AddComponent(componentTypeName_, entityId)) {
            LOG_ERROR("Failed to add component '{}'. \n ", componentTypeName_);
            continue;
        }
        added_.emplace_back(entityId, currentScene->GetComponentMask(entityId) & ~before);
    }
}

void AddComponentCommand::Undo() {
    auto sceneEditorWindow = OriGine::EditorController::GetInstance()->GetWindow<SceneEditorWindow>();
    auto currentScene      = sceneEditorWindow->GetCurrentScene();

    for (const auto& [entityId, addedMask] : added_) {
        Entity* entity = currentScene->GetEntityRepositoryRef()->GetEntity(entityId);
        if (!entity) {
            LOG_ERROR("Entity with Handle : {} not found.", uuids::to_string(entityId.uuid));
            return;
        }
        // Execute で足した分を外す
        for (ComponentTypeId typeId = 0; typeId < kMaxComponentTypes; ++typeId) {
            if (addedMask.test(typeId) && !currentScene->RemoveComponentById(typeId, entityId)) {
                LOG_ERROR("AddComponentCommand::Undo: '{}' has no component to remove.", componentTypeName_);
            }
        }
    }
    added_.clear();
}

void RemoveComponentCommand::Execute() {
    auto sceneEditorWindow = OriGine::EditorController::GetInstance()->GetWindow<SceneEditorWindow>();
    auto currentScene      = sceneEditorWindow->GetCurrentScene();

    Entity* entity = currentScene->GetEntityRepositoryRef()->GetEntity(entityHandle_);
    if (!entity) {
        LOG_ERROR("Entity with Handle : {} not found.", uuids::to_string(entityHandle_.uuid));
        return;
    }
    // コンポーネントの削除
    currentScene->RemoveComponent(componentTypeName_, entityHandle_);
}

void RemoveComponentCommand::Undo() {
    auto sceneEditorWindow = OriGine::EditorController::GetInstance()->GetWindow<SceneEditorWindow>();
    auto currentScene      = sceneEditorWindow->GetCurrentScene();

    Entity* entity = currentScene->GetEntityRepositoryRef()->GetEntity(entityHandle_);
    if (!entity) {
        LOG_ERROR("Entity with Handle : {} not found.", uuids::to_string(entityHandle_.uuid));
        return;
    }

    // コンポーネントの追加(以前は編集中のエンティティ(editEntityHandle)へ足しており、削除した Entity と食い違っていたので、削除した Entity へ戻す)
    if (!currentScene->AddComponent(componentTypeName_, entityHandle_)) {
        LOG_ERROR("Failed to add component '{}'. \n ", componentTypeName_);
        return;
    }
}

#endif
