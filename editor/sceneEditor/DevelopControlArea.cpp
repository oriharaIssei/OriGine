#include "DevelopControlArea.h"

#ifdef ORIGINE_EDITOR_ENABLED

/// stl
#include <filesystem>
#include <format>
#include <thread>

/// engine
#include "scene/Scene.h"
#include "winApp/WinApp.h"

/// editor
#include "editor/sceneEditor/SceneEditor.h"

/// util
#include "util/nameof.h"
#include "util/StringUtil.h"

using namespace OriGine;

namespace {

/// <summary>このエディタと同じ構成のゲームを、終了を待たずに起動する</summary>
void RunGame(const std::string& _sceneName) {
    wchar_t self[MAX_PATH]{};
    GetModuleFileNameW(nullptr, self, MAX_PATH);
    // アプリの exe は <名前>Editor.exe と <名前>Game.exe の組なので、自分の名前から決める(名前を決め打ちしない)
    std::wstring name = std::filesystem::path(self).stem().wstring();
    if (name.ends_with(L"Editor")) {
        name.resize(name.size() - 6);
    }
    const std::filesystem::path exe = std::filesystem::path(self).replace_filename(name + L"Game.exe");
    // パスとシーン名に空白があっても1つの引数になるように引用符で囲む
    std::wstring command = L"\"" + exe.wstring() + L"\" -s \"" + ConvertString(_sceneName) + L"\"";

    STARTUPINFOW startup{sizeof(startup)};
    PROCESS_INFORMATION process{};
    if (!CreateProcessW(exe.c_str(), command.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &startup, &process)) {
        LOG_ERROR("ゲームを起動できない。 error: {} path: {}", GetLastError(), ConvertString(exe.wstring()));
        return;
    }
    LOG_INFO("ゲームを起動した。 pid: {} scene: {}", process.dwProcessId, _sceneName);
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
}

} // namespace

DevelopControlArea::DevelopControlArea(SceneEditorWindow* _parentWindow)
    : Editor::Area(nameof<DevelopControlArea>()), parentWindow_(_parentWindow) {}
DevelopControlArea::~DevelopControlArea() {
    // ビルドスレッドが完了するまで待機
    WaitForBuildThread();
}

void DevelopControlArea::WaitForBuildThread() {
    shouldCancelBuild_ = true;
    if (buildThread_.joinable()) {
        buildThread_.join();
    }
    shouldCancelBuild_ = false;
}

void DevelopControlArea::Initialize() {
    AddRegion(std::make_shared<ControlRegion>(this));
}

DevelopControlArea::ControlRegion::ControlRegion(DevelopControlArea* _parentArea)
    : Editor::Region(nameof<ControlRegion>()), parentArea_(_parentArea) {}

DevelopControlArea::ControlRegion::~ControlRegion() {}

void DevelopControlArea::ControlRegion::Initialize() {}

void DevelopControlArea::ControlRegion::DrawGui() {

    if (ImGui::Button("Build Develop") && !parentArea_->isBuilding_) {
        auto* currentScene = parentArea_->GetParentWindow()->GetCurrentScene();
        if (!currentScene) {
            LOG_ERROR("No current scene found.");
            return;
        }
        /// ==========================================
        // Build
        /// ==========================================
        // ビルドコマンドの作成
        std::string buildCommand =
            parentArea_->buildTool_ + " "
            + parentArea_->projectName_
            + " /p:Configuration=" + parentArea_->configuration
            + " /p:Platform=" + parentArea_->platform;
        LOG_DEBUG("Executing build command: {}", buildCommand);

        // buildThread を立てる(Build中もエディターを操作できるように)
        // 前のビルドスレッドが完了している場合は join
        if (parentArea_->buildThread_.joinable()) {
            parentArea_->buildThread_.join();
        }
        parentArea_->isBuilding_        = true;
        parentArea_->shouldCancelBuild_ = false;
        parentArea_->buildThread_       = std::thread([this, cmd = std::move(buildCommand)]() {
            RunProcessAndWait(cmd);
            parentArea_->isBuilding_ = false;
        });
    }

    ImGui::SameLine();

    if (ImGui::Button("Run") && !parentArea_->isBuilding_) {
        if (auto* currentScene = parentArea_->GetParentWindow()->GetCurrentScene()) {
            RunGame(currentScene->GetName());
        }
    }
    ImGui::SameLine();
    // ゲームは保存されたファイルを読むので、編集中の内容は反映されない
    ImGui::TextDisabled("(保存済みのシーンを実行)");
}
void DevelopControlArea::ControlRegion::Finalize() {}

#endif // _DEBUG
