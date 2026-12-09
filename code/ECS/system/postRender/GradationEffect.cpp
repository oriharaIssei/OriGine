#include "GradationEffect.h"
#include "component/renderer/ModelMeshRenderer.h"

/// engine
#include "Engine.h"
#include "asset/AssetSystem.h"

// component
#include "component/effect/post/GradationComponent.h"

// directX12
#include "directX12/DxDevice.h"
#include "directX12/RenderTexture.h"

using namespace OriGine;

/// <summary>
/// コンストラクタ
/// </summary>
GradationEffect::GradationEffect() : BasePostRenderingSystem() {}

/// <summary>
/// デストラクタ
/// </summary>
GradationEffect::~GradationEffect() {}

/// <summary>
/// 初期化
/// </summary>
void GradationEffect::Initialize() {
    // BasePostRenderingSystem::Initialize() を呼ばず、ここで dxCommand_ の生成とCreatePSOを直接行っている
    // (コマンドリスト種別を省略したオーバーロードを使う点のみ他のエフェクトと異なる)
    dxCommand_ = std::make_unique<DxCommand>();
    dxCommand_->Initialize("main", "main");
    CreatePSO();
}

/// <summary>
/// 終了処理
/// </summary>
void GradationEffect::Finalize() {
    if (dxCommand_) {
        dxCommand_.reset();
    }
    pso_ = nullptr;
}

/// <summary>
/// PSO作成
/// </summary>
void GradationEffect::CreatePSO() {
    ShaderManager* shaderManager = ShaderManager::GetInstance();
    shaderManager->LoadShader("FullScreen.VS");
    shaderManager->LoadShader("Gradation.PS", kShaderDirectory, L"ps_6_0");
    ShaderInformation shaderInfo{};
    shaderInfo.vsKey = "FullScreen.VS";
    shaderInfo.psKey = "Gradation.PS";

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
    D3D12_ROOT_PARAMETER rootParameter[3]    = {};
    D3D12_DESCRIPTOR_RANGE sceneViewRange[1] = {};
    sceneViewRange[0].BaseShaderRegister     = 0;
    sceneViewRange[0].NumDescriptors         = 1;
    // SRV を扱うように設定
    sceneViewRange[0].RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
    // offset を自動計算するように 設定
    sceneViewRange[0].OffsetInDescriptorsFromTableStart = D3D12_DESCRIPTOR_RANGE_OFFSET_APPEND;

    // RootParameter[0] = t0 (gSceneTexture)
    // DescriptorTable を使う
    rootParameter[0].ParameterType    = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    rootParameter[0].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    size_t sceneViewParamIdx          = shaderInfo.pushBackRootParameter(rootParameter[0]);
    shaderInfo.SetDescriptorRange2Parameter(sceneViewRange, 1, sceneViewParamIdx);
    // RootParameter[1] = b0 (gGradationParam / 中心・方向・スケール・べき乗・書き込みチャンネル・グラデ種別)
    // Gradation Parameter
    rootParameter[1].ParameterType    = D3D12_ROOT_PARAMETER_TYPE_CBV;
    rootParameter[1].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    shaderInfo.pushBackRootParameter(rootParameter[1]);
    // RootParameter[2] = b1 (gMaterial)。b0 と衝突しないよう ShaderRegister を明示的に 1 に設定
    // Material
    rootParameter[2].ParameterType             = D3D12_ROOT_PARAMETER_TYPE_CBV;
    rootParameter[2].ShaderVisibility          = D3D12_SHADER_VISIBILITY_PIXEL;
    rootParameter[2].Descriptor.ShaderRegister = 1;
    shaderInfo.pushBackRootParameter(rootParameter[2]);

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

    pso_ = shaderManager->CreatePso("GradationEffect", shaderInfo, Engine::GetInstance()->GetDxDevice()->device_);
}

/// <summary>
/// レンダリング開始処理
/// </summary>
void GradationEffect::RenderStart() {
    auto& commandList = dxCommand_->GetCommandList();

    // renderTarget_ を書き込み可能な状態へ遷移
    renderTarget_->PreDraw();

    /// ================================================
    /// pso Set
    /// ================================================
    commandList->SetPipelineState(pso_->pipelineState.Get());
    commandList->SetGraphicsRootSignature(pso_->rootSignature.Get());
    commandList->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);

    ID3D12DescriptorHeap* ppHeaps[] = {Engine::GetInstance()->GetSrvHeap()->GetHeap().Get()};
    commandList->SetDescriptorHeaps(1, ppHeaps);
}

/// <summary>
/// レンダリング処理
/// </summary>
void GradationEffect::Rendering() {
    auto& commandList = dxCommand_->GetCommandList();

    for (auto& data : activeRenderingData_) {
        // レンダリング開始処理
        RenderStart();

        auto& paramBuff   = data->GetParamBuff();
        auto& uvTransBuff = data->GetMaterialBuff();

        // RootParameter[0](t0)=現在のバックバッファ, [1](b0)=グラデーションパラメータ, [2](b1)=マテリアル
        commandList->SetGraphicsRootDescriptorTable(0, renderTarget_->GetBackBufferSrvHandle());
        paramBuff.SetForRootParameter(commandList, 1);
        uvTransBuff.SetForRootParameter(commandList, 2);

        // 描画
        commandList->DrawInstanced(6, 1, 0, 0);

        // レンダリング終了処理
        RenderEnd();
    }
    // 描画データのクリア
    activeRenderingData_.clear();
}

/// <summary>
/// レンダリング終了処理
/// </summary>
void GradationEffect::RenderEnd() {
    // renderTarget_ を読み取り可能な状態へ遷移
    renderTarget_->PostDraw();
}

/// <summary>
/// コンポーネントの割り当て
/// </summary>
/// <param name="_handle">エンティティ</param>
void GradationEffect::DispatchComponent(const EntityHandle& _handle) {
    auto effectParams = ToComponentSpan(GetComponent<GradationComponent>(_handle));

    if (effectParams.empty()) {
        return; // コンポーネントがない場合は何もしない
    }

    for (auto& param : effectParams) {
        if (!param.IsActive()) {
            continue;
        }

        int32_t materialIndex = param.GetMaterialIndex();
        auto& uvTransBuff     = param.GetMaterialBuff();
        // 添字はメッシュ番号。Material は子 Entity が持つので、Material が無いメッシュは既定のテクスチャ・色のまま描く
        Material* material = materialIndex >= 0 ? FindMeshMaterial(GetScene(), _handle, materialIndex) : nullptr;
        if (material) {
            material->UpdateUvMatrix();

            uvTransBuff.ConvertToBuffer(ColorAndUvTransform(material->color_, material->uvTransform_));
        }

        param.GetParamBuff().ConvertToBuffer();

        activeRenderingData_.emplace_back(&param);
    }
}

/// <summary>
/// ポストレンダリングをスキップするかどうか
/// </summary>
/// <returns>描画データがない場合は true</returns>
bool GradationEffect::ShouldSkipPostRender() const {
    return activeRenderingData_.empty();
}
