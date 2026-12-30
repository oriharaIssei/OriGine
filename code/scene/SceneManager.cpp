#include "SceneManager.h"

// Interface
#include "scene/Scene.h"
#include "scene/SceneJsonRegistry.h"

/// stl
#include <format>

/// engine
#include "Engine.h"
#include "logger/Logger.h"
#include "winApp/WinApp.h"
// input
#include "input/GamepadInput.h"
#include "input/InputManager.h"
#include "input/KeyboardInput.h"
#include "input/MouseInput.h"

#define ENGINE_INPUT
#define RESOURCE_DIRECTORY
#define DELTA_TIME
#include "EngineInclude.h"
// ecs
#include "entity/Entity.h"
#include "system/ISystem.h"
#include "system/SystemRunner.h"

// directX12Object
#include "directX12/RenderTexture.h"
// module
#include "camera/CameraManager.h"
#include "editor/EditorController.h"
#include "asset/AssetSystem.h"
// util
#include "myFileSystem/MyFileSystem.h"

/// math
#include "math/Vector2.h"
#include "math/Vector4.h"

using namespace OriGine;

namespace {
::std::string SceneFilePath(const ::std::string& _sceneName) {
    return kApplicationResourceDirectory + '/' + ::std::string(kSceneJsonFolder) + '/' + _sceneName + ".json";
}
} // namespace

#pragma region "SceneManager"

SceneManager::SceneManager() {}
SceneManager::~SceneManager() {}

/// <summary>
/// シーンマネージャーの初期化. 最初のシーンを生成し、入力デバイスの紐付けを行う.
/// </summary>
/// <param name="_startScene">最初にロードするシーン名</param>
/// <param name="_keyInput">キーボード入力へのポインタ</param>
/// <param name="_mouseInput">マウス入力へのポインタ</param>
/// <param name="_padInput">ゲームパッド入力へのポインタ</param>
/// <param name="_chunkAllocator">ChunkAllocatorへのポインタ</param>
void SceneManager::Initialize(const ::std::string& _startScene, KeyboardInput* _keyInput, MouseInput* _mouseInput, GamepadInput* _padInput,ChunkAllocator* _chunkAllocator) {
    // 入力デバイスの設定。各シーンに引き継がれる
    keyInput_   = _keyInput;
    mouseInput_ = _mouseInput;
    padInput_   = _padInput;
	// ECSのChunkAllocatorを設定。各シーンに引き継がれる
	chunkAllocator_ = _chunkAllocator;

#ifdef _DEVELOP
    // 開発環境ではシーンファイルの変更を監視し、自動リロードを可能にする。
    // 読み込んでいる間の保存を取りこぼさないよう、読み込みより先に始める
    fileWatcher_ = ::std::make_unique<FileWatcher>(SceneFilePath(_startScene));
    fileWatcher_->Start();
#endif // _DEVELOP

    // シーンの初期化。指定された名前で Scene インスタンスを生成
    currentScene_ = ::std::make_unique<Scene>(_startScene, chunkAllocator_);
    // シーンに入力デバイスをセット
    currentScene_->SetInputDevices(keyInput_, mouseInput_, padInput_);
    // シーンの内部初期化 (ECS、システム、外部データのロード)
    currentScene_->Initialize();
    // 描画先バッファを現在のウィンドウサイズに合わせる
    currentScene_->GetSceneView()->Resize(Engine::GetInstance()->GetWinApp()->GetWindowSize());
    // シーン側にマネージャーへの参照を渡す
    currentScene_->SetSceneManager(this);
}

void SceneManager::Initialize(const ::std::string& _startScene) {
    InputManager* input = InputManager::GetInstance();
    Initialize(_startScene, input->GetKeyboard(), input->GetMouse(), input->GetGamePad(), Engine::GetInstance()->GetChunkAllocator());
}

/// <summary>
/// デフォルトのスタートアップシーンを使用して初期化する.
/// </summary>
void SceneManager::Initialize(KeyboardInput* _keyInput, MouseInput* _mouseInput, GamepadInput* _padInput, ChunkAllocator* _chunkAllocator) {
    this->Initialize(startupSceneName_, _keyInput, _mouseInput, _padInput, _chunkAllocator);
}

/// <summary>
/// 終了処理.
/// </summary>
void SceneManager::Finalize() {
#ifdef _DEVELOP
    if (fileWatcher_) {
        fileWatcher_->Stop();
        fileWatcher_.reset();
    }
#endif // _DEVELOP

    // シーンは GPU リソースを持つので、Engine::Finalize より前にここで片付ける
    if (currentScene_) {
        currentScene_->Finalize();
        currentScene_.reset();
    }
    isChangeScene_ = false;
}

/// <summary>
/// 現在のシーンの更新処理.
/// 開発時はファイルの変更をチェックし、変更があればシーンをリロードする.
/// </summary>
void SceneManager::Update() {
    if (!currentScene_) {
        return;
    }
#ifdef _DEVELOP
    if (fileWatcher_->isChanged()) {
        // レジストリには古い内容が残っているので、ファイルを読み直してから作り直す(ホットリロード)。
        // 読めない間(書き込み途中、壊れた JSON)は今のシーンを続け、読めるまで繰り返す
        const ::std::string name = currentScene_->GetName();
        if (!SceneJsonRegistry::GetInstance()->LoadScene(name, kApplicationResourceDirectory + '/' + ::std::string(kSceneJsonFolder))) {
            fileWatcher_->Retry();
        } else if (!isChangeScene_) {
            this->ChangeScene(name);
        }
    }
#endif // _DEVELOP

    // 予約はここで実行する。前のフレームの GPU の完了待ちが済んでいて、システムがどの Entity も走査していない
    if (isChangeScene_) {
        ExecuteSceneChange();
    }

    currentScene_->Update();
}

/// <summary>
/// 現在のシーンの描画コマンド実行.
/// </summary>
void SceneManager::Render() {
    if (!currentScene_) {
        return;
    }

    // 画面の大きさに合わせる。深度バッファはスワップチェーンと一緒に作り直されるので、
    // リサイズがまだ反映されていない(非アクティブで Engine::BeginFrame が後回しにした)間は変えない
    WinApp* window          = Engine::GetInstance()->GetWinApp();
    RenderTexture* sceneView = currentScene_->GetSceneView();
    const Vec2f& windowSize  = window->GetWindowSize();
    if (!window->isReSized() && windowSize[X] >= 1.f && windowSize[Y] >= 1.f) {
        sceneView->Resize(windowSize);
    }

    CameraManager* cameraManager = CameraManager::GetInstance();
    CameraTransform camera       = cameraManager->GetTransform(currentScene_.get());
    const float aspectRatio      = sceneView->GetTextureSize()[X] / sceneView->GetTextureSize()[Y];
    if (camera.aspectRatio != aspectRatio) {
        camera.aspectRatio = aspectRatio;
        camera.UpdateMatrix();
        cameraManager->SetTransform(currentScene_.get(), camera);
        cameraManager->DataConvertToBuffer(currentScene_.get());
    }

    currentScene_->Render();
}

/// <summary>
/// 描いたシーンをバックバッファ全体へ写す. Engine::ScreenPreDraw と ScreenPostDraw の間で呼ぶ.
/// </summary>
void SceneManager::DrawSceneViewToScreen() {
    if (currentScene_) {
        // 読み出しも書き込みも sRGB のビューなので、画素の値はそのまま写る
        currentScene_->GetSceneView()->DrawTexture();
    }
}

/// <summary>
/// 現在アクティブなシーンの名前を取得する.
/// </summary>
const ::std::string& SceneManager::GetCurrentSceneName() const { return currentScene_->GetName(); }

/// <summary>
/// 次のフレームで指定されたシーンに切り替えるように予約する.
/// </summary>
/// <param name="_name">遷移先のシーン名</param>
void SceneManager::ChangeScene(const ::std::string& _name) {
    changingSceneName_ = _name;
    isChangeScene_     = true;
}

/// <summary>
/// 予約されていたシーン切り替えを実際に実行する.
/// 現在のシーンを終了 (Finalize) し、新しいシーンを構築・初期化する.
/// </summary>
void SceneManager::ExecuteSceneChange() {
    LOG_TRACE("SceneChange\n PreviousScene : [ {} ] \n NextScene : [ {} ]", currentScene_->GetName(), changingSceneName_);

#ifdef _DEVELOP
    // 開発時は監視対象のファイルを新シーンのものに差し替える。同じシーンの作り直しでは差し替えない
    // (作り直している間の保存を取りこぼす)
    if (const ::std::string path = SceneFilePath(changingSceneName_); fileWatcher_->GetFilePath() != path) {
        fileWatcher_->Stop();
        fileWatcher_->SetFilePath(path);
        fileWatcher_->Start();
    }
#endif // _DEVELOP

    // 現行シーンの解放
    currentScene_->Finalize();
    currentScene_.reset();

    // 新シーンの生成
    currentScene_ = ::std::make_unique<Scene>(changingSceneName_, chunkAllocator_);

    // 入力デバイスの継承設定
    currentScene_->SetInputDevices(keyInput_, mouseInput_, padInput_);
    // 新シーンの初期構築
    currentScene_->Initialize();
    // 新シーンのレンダーターゲットを現在の画面解像度に最適化
    currentScene_->GetSceneView()->Resize(Engine::GetInstance()->GetWinApp()->GetWindowSize());
    // シーンマネージャーへの逆参照をセット
    currentScene_->SetSceneManager(this);

    // 切り替えフラグを下ろす
    isChangeScene_ = false;
}
#pragma endregion
