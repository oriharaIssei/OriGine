#include "VignetteEffect.h"

/// engine

#include "Engine.h"
#include "scene/SceneManager.h"

// component
#include "component/effect/post/VignetteParam.h"

// directX12
#include "directX12/DxDevice.h"
#include "directX12/RenderTexture.h"

using namespace OriGine;

/// <summary>
/// コンストラクタ
/// </summary>
VignetteEffect::VignetteEffect() : BasePostRenderingSystem() {}

/// <summary>
/// デストラクタ
/// </summary>
VignetteEffect::~VignetteEffect() {}

/// <summary>
/// 初期化
/// </summary>
void VignetteEffect::Initialize() {
    // BasePostRenderingSystem::Initialize() を呼ばず、ここで dxCommand_ の生成とCreatePSOを直接行っている
    dxCommand_ = std::make_unique<DxCommand>();
    dxCommand_->Initialize("main", "main");
    CreatePSO();
}

/// <summary>
/// 終了処理
/// </summary>
void VignetteEffect::Finalize() {
    if (dxCommand_) {
        dxCommand_->Finalize();
        dxCommand_.reset();
    }
    pso_ = nullptr;
}

/// <summary>
/// PSO作成
/// </summary>
void VignetteEffect::CreatePSO() {
    ShaderManager* shaderManager = ShaderManager::GetInstance();
    shaderManager->LoadShader("FullScreen.VS");
    shaderManager->LoadShader("Vignette.PS", kShaderDirectory, L"ps_6_0");
    ShaderInformation shaderInfo{};
    shaderInfo.vsKey = "FullScreen.VS";
    shaderInfo.psKey = "Vignette.PS";

    ///================================================
    /// Sampler の設定
    ///================================================
    D3D12_STATIC_SAMPLER_DESC sampler = {};
    sampler.Filter                    = D3D12_FILTER_MIN_MAG_MIP_LINEAR; // バイナリニアフィルタ
    // 0 ~ 1 の間をリピート
    sampler.AddressU = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
    sampler.AddressV = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
    sampler.AddressW = D3D12_TEXTURE_ADDRESS_MODE_WRAP;

    sampler.ComparisonFunc   = D3D12_COMPARISON_FUNC_NEVER;
    sampler.MinLOD           = 0;
    sampler.MaxLOD           = D3D12_FLOAT32_MAX;
    sampler.ShaderRegister   = 0;
    sampler.ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    shaderInfo.pushBackSamplerDesc(sampler);

    ///================================================
    /// RootParameter の設定
    ///================================================
    // Texture だけ
    D3D12_ROOT_PARAMETER rootParameter[2]     = {};
    D3D12_DESCRIPTOR_RANGE descriptorRange[1] = {};
    descriptorRange[0].BaseShaderRegister     = 0;
    descriptorRange[0].NumDescriptors         = 1;
    // SRV を扱うように設定
    descriptorRange[0].RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
    // offset を自動計算するように 設定
    descriptorRange[0].OffsetInDescriptorsFromTableStart = D3D12_DESCRIPTOR_RANGE_OFFSET_APPEND;

    // RootParameter[0] = t0 (gTexture / ヴィネットをかける前のシーン)
    // DescriptorTable を使う
    rootParameter[0].ParameterType    = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    rootParameter[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    size_t rootParameterIndex         = shaderInfo.pushBackRootParameter(rootParameter[0]);
    shaderInfo.SetDescriptorRange2Parameter(descriptorRange, 1, rootParameterIndex);

    // RootParameter[1] = b0 (gVignetteParams / 縁の色・強さscale・べき乗pow)
    // ShaderRegister を明示していないため既定値の 0 が使われる
    rootParameter[1].ParameterType    = D3D12_ROOT_PARAMETER_TYPE_CBV;
    rootParameter[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    shaderInfo.pushBackRootParameter(rootParameter[1]);

    ///================================================
    /// InputElement の設定
    ///================================================

    // 特に使わない

    ///================================================
    /// depthStencil の設定
    ///================================================
    D3D12_DEPTH_STENCIL_DESC depthStencilDesc{};
    depthStencilDesc.DepthEnable = false;
    shaderInfo.SetDepthStencilDesc(depthStencilDesc);

    pso_ = shaderManager->CreatePso("VignetteEffect", shaderInfo, Engine::GetInstance()->GetDxDevice()->device_);
}

/// <summary>
/// レンダリング開始処理
/// </summary>
void VignetteEffect::RenderStart() {
    auto& commandList = dxCommand_->GetCommandList();

    // renderTarget_ を書き込み可能な状態へ遷移。
    // 他のエフェクトと異なり SetDescriptorHeaps をここで呼んでいないが、
    // PreDraw() の内部で SRV ヒープのバインドを行っているため問題ない
    renderTarget_->PreDraw();

    /// ================================================
    /// pso Set
    /// ================================================
    commandList->SetPipelineState(pso_->pipelineState.Get());
    commandList->SetGraphicsRootSignature(pso_->rootSignature.Get());
    commandList->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
}

/// <summary>
/// レンダリング処理
/// </summary>
void VignetteEffect::Rendering() {
    auto& commandList = dxCommand_->GetCommandList();

    for (auto& param : activeParams_) {
        // 描画開始
        RenderStart();

        // 描画処理
        // RootParameter[0](t0)に現在のバックバッファ、[1](b0)にヴィネットパラメータを送る。
        // Vignette.PS.hlsl は UV(0~1)の x*(1-x) と y*(1-y) の積(画面中心で最大、四辺で0になる放物線状の値)を
        // scale倍・pow乗してから0~1にクランプし、その値でシーン色と縁の色を lerp することで
        // 画面端が暗く(あるいは指定色に)なるヴィネットを表現している
        commandList->SetGraphicsRootDescriptorTable(0, renderTarget_->GetBackBufferSrvHandle());
        param->GetVignetteBuffer().SetForRootParameter(commandList, 1);
        commandList->DrawInstanced(6, 1, 0, 0);

        // 描画終了
        RenderEnd();
    }

    // 使用したパラメータをクリア
    activeParams_.clear();
}

/// <summary>
/// レンダリング終了処理
/// </summary>
void VignetteEffect::RenderEnd() {
    // renderTarget_ を読み取り可能な状態へ遷移
    renderTarget_->PostDraw();
}

/// <summary>
/// コンポーネントの割り当て
/// </summary>
/// <param name="_handle">エンティティ</param>
void VignetteEffect::DispatchComponent(const EntityHandle& _handle) {
    auto vignetteParams = ToComponentSpan(GetComponent<VignetteParam>(_handle));

    if (vignetteParams.empty()) {
        return;
    }

    for (auto& param : vignetteParams) {
        param.GetVignetteBuffer().ConvertToBuffer();
        activeParams_.push_back(&param);
    }
}

/// <summary>
/// ポストレンダリングをスキップするかどうか
/// </summary>
/// <returns>描画データがない場合は true</returns>
bool VignetteEffect::ShouldSkipPostRender() const {
    return activeParams_.empty();
}
