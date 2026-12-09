#include "RadialBlurEffect.h"

/// engine
#include "Engine.h"

// component
#include "component/effect/post/RadialBlurParam.h"

// directX12
#include "directX12/DxDevice.h"
#include "directX12/RenderTexture.h"

using namespace OriGine;

/// <summary>
/// コンストラクタ
/// </summary>
RadialBlurEffect::RadialBlurEffect() : BasePostRenderingSystem() {}

/// <summary>
/// デストラクタ
/// </summary>
RadialBlurEffect::~RadialBlurEffect() {}

/// <summary>
/// 初期化
/// </summary>
void RadialBlurEffect::Initialize() {
    BasePostRenderingSystem::Initialize();
}

/// <summary>
/// 終了処理
/// </summary>
void RadialBlurEffect::Finalize() {
    BasePostRenderingSystem::Finalize();
    pso_ = nullptr;
}

/// <summary>
/// PSO作成
/// </summary>
void RadialBlurEffect::CreatePSO() {
    ShaderManager* shaderManager = ShaderManager::GetInstance();
    shaderManager->LoadShader("FullScreen.VS");
    shaderManager->LoadShader("RadialBlur.PS", kShaderDirectory, L"ps_6_0");
    ShaderInformation shaderInfo{};
    shaderInfo.vsKey = "FullScreen.VS";
    shaderInfo.psKey = "RadialBlur.PS";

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

    // RootParameter[0] = t0 (gTexture / ブラー適用前のシーンテクスチャ)
    // DescriptorTable を使う
    rootParameter[0].ParameterType    = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    rootParameter[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    size_t rootParameterIndex         = shaderInfo.pushBackRootParameter(rootParameter[0]);
    shaderInfo.SetDescriptorRange2Parameter(descriptorRange, 1, rootParameterIndex);

    // RootParameter[1] = b0 (gRadialBlurParams / ブラー中心 center と 減衰幅 kBulerWidth)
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

    pso_ = shaderManager->CreatePso("RadialBlurEffect", shaderInfo, Engine::GetInstance()->GetDxDevice()->device_);
}

/// <summary>
/// レンダリング開始処理
/// </summary>
void RadialBlurEffect::RenderStart() {
    auto& commandList = dxCommand_->GetCommandList();

    // renderTarget_ はダブルバッファ構成。PreDraw() でフロントバッファを書き込み対象にし、
    // DrawTexture() で直前のバックバッファ内容をブリットしてから、このあとブラー用PSOへ切り替える
    renderTarget_->PreDraw();
    renderTarget_->DrawTexture();

    // 描画設定

    commandList->SetPipelineState(pso_->pipelineState.Get());
    commandList->SetGraphicsRootSignature(pso_->rootSignature.Get());

    commandList->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);

    ID3D12DescriptorHeap* ppHeaps[] = {Engine::GetInstance()->GetSrvHeap()->GetHeap().Get()};
    commandList->SetDescriptorHeaps(1, ppHeaps);

    // RootParameter[0](t0)に現在のバックバッファ(DrawTexture後の内容)をバインド
    commandList->SetGraphicsRootDescriptorTable(0, renderTarget_->GetBackBufferSrvHandle());
}

/// <summary>
/// レンダリング処理
/// </summary>
void RadialBlurEffect::Rendering() {
    for (auto& param : activeRadialBlurParams_) {

        RenderStart();

        // RootParameter[1](b0)にブラー中心・幅を送る
        // NOTE: RenderStart() 内の DrawTexture() はここでバインドした RadialBlur 用 PSO/
        //       RootParameter[0] を設定するより前に、renderTarget_ 自身の別PSOで描画してしまっている。
        //       このあとに RadialBlur.PS を使う DrawInstanced 呼び出しが見当たらず、
        //       ブラーパラメータをセットしても実際にはブラーシェーダーが実行されていないように見える。
        //       ロジック修正は本コメント付与作業の対象外のため変更していない。要レビュー。
        param->GetConstantBuffer().SetForRootParameter(dxCommand_->GetCommandList(), 1);

        RenderEnd();
    }

    activeRadialBlurParams_.clear();
}

/// <summary>
/// レンダリング終了処理
/// </summary>
void RadialBlurEffect::RenderEnd() {
    // フロントバッファを読み取り可能な状態へ遷移し、フロント/バックのインデックスを入れ替える
    renderTarget_->PostDraw();
}

/// <summary>
/// コンポーネントの割り当て
/// </summary>
/// <param name="_handle">エンティティ</param>
void RadialBlurEffect::DispatchComponent(const EntityHandle& _handle) {
    auto components = ToComponentSpan(GetComponent<RadialBlurParam>(_handle));
    if (components.empty()) {
        return;
    }

    // アクティブなコンポーネントだけ登録する
    for (auto& component : components) {
        if (!component.IsActive()) {
            continue;
        }
        component.GetConstantBuffer().ConvertToBuffer();
        activeRadialBlurParams_.emplace_back(&component);
    }
}

/// <summary>
/// ポストレンダリングをスキップするかどうか
/// </summary>
/// <returns>描画データがない場合は true</returns>
bool RadialBlurEffect::ShouldSkipPostRender() const {
    return activeRadialBlurParams_.empty();
}
