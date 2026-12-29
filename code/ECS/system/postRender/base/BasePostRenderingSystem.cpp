#include "BasePostRenderingSystem.h"

/// engine
#include "scene/Scene.h"

using namespace OriGine;

BasePostRenderingSystem::BasePostRenderingSystem(int32_t _priority) : ISystem(SystemCategory::PostRender, _priority) {}
BasePostRenderingSystem::~BasePostRenderingSystem() {}

/// <summary>
/// 初期化
/// </summary>
void BasePostRenderingSystem::Initialize() {
    dxCommand_ = std::make_unique<DxCommand>();
    dxCommand_->Initialize("main", "main", D3D12_COMMAND_LIST_TYPE_DIRECT);
    CreatePSO();
}

/// <summary>
/// 更新処理
/// </summary>
void BasePostRenderingSystem::Update() {
    // renderTargetがnullなら sceneのsceneViewをセットする
    if (renderTarget_ == nullptr) {
        renderTarget_ = GetScene()->GetSceneView();
    }

    // コンポーネントの登録
    DispatchComponents();

    // ポストレンダリングスキップ判定
    if (ShouldSkipPostRender()) {
        return;
    }

    // レンダリング実行
    Rendering();
}

/// <summary>
/// 終了処理
/// </summary>
void BasePostRenderingSystem::Finalize() {
    if (dxCommand_) {
        dxCommand_->Finalize();
        dxCommand_.reset();
    }
}
