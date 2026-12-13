#include "TexturedMeshRenderSystemWithoutRaytracing.h"

/// engine
#include "Engine.h"
// directX12Object
#include "directX12/DxDevice.h"
// module
#include "camera/CameraManager.h"
#include "asset/AssetSystem.h"

/// ECS
// component
#include "component/material/light/LightManager.h"
#include "component/renderer/ModelMeshRenderer.h"
#include "component/renderer/NoRaytracingTag.h"
#include "component/renderer/OverlayTag.h"
#include "component/renderer/primitive/base/PrimitiveMeshRendererBase.h"
#include "component/renderer/SkyboxRenderer.h"
// primitives
#include "component/renderer/primitive/BoxRenderer.h"
#include "component/renderer/primitive/CylinderRenderer.h"
#include "component/renderer/primitive/PlaneRenderer.h"
#include "component/renderer/primitive/RingRenderer.h"
#include "component/renderer/primitive/SphereRenderer.h"

using namespace OriGine;

namespace {
static const std::string kShaderName = "Object3dTextureColor";
}

/// <summary>
/// コンストラクタ
/// </summary>
TexturedMeshRenderSystemWithoutRaytracing::TexturedMeshRenderSystemWithoutRaytracing() : BaseRenderSystem() {}
/// <summary>
/// デストラクタ
/// </summary>
TexturedMeshRenderSystemWithoutRaytracing::~TexturedMeshRenderSystemWithoutRaytracing() {};

/// <summary>
/// 初期化
/// </summary>
void TexturedMeshRenderSystemWithoutRaytracing::Initialize() {
    BaseRenderSystem::Initialize();
}

/// <summary>
/// レンダラー(ModelMeshRenderer / プリミティブ各種)を持つ全 Entity について、各レンダラーを
/// カリング有無×ブレンドモードの2次元バケット(activeModelMeshRenderer_ / activePrimitiveMeshRenderer_)に
/// 振り分けて溜める。同じPSOで描けるものをまとめておくことで、描画時(RenderingBy)のPSO切り替え回数を減らす。
/// Transformの親設定と行列更新もここで済ませ、描画ループ内では定数バッファをバインドするだけで済むようにしている
/// </summary>
void TexturedMeshRenderSystemWithoutRaytracing::DispatchRenderers() {
    // レイトレに載せない(NoRaytracingTag)メッシュだけを描く。OverlayTag 付きは Overlay 側が描くので除く
    DispatchRenderersFiltered<QueryDetail::With<NoRaytracingTag>, QueryDetail::Without<OverlayTag>>();
}

/// <summary>
/// DispatchRenderers の本体。描く Entity の条件(タグ)だけを差し替えられるように、条件を型引数で受ける。
/// 条件を実行時の引数にしないのは、Archetype の判定マスクを型から static に1度だけ作る ForEachRowFiltered の形を保つため
/// </summary>
template <typename WithList, typename WithoutList>
void TexturedMeshRenderSystemWithoutRaytracing::DispatchRenderersFiltered() {
    ComponentRepository& repo = *GetComponentRepository();

    // 所有 Entity の Transform を最新にして返す。従来は Entity ごとに1回だったが、
    // レンダラー型ごとの走査になったので型ごとに呼ぶ(同じ値を書き直すだけで結果は変わらない)
    auto prepareEntityTransform = [this](EntityId _id) -> Transform* {
        Transform* entityTransform = GetComponent<Transform>(GetEntityRef(_id));
        if (entityTransform) {
            entityTransform->UpdateMatrix();
        }
        return entityTransform;
    };

    //==============================
    // ModelMeshRenderer の振り分け
    //==============================
    QueryDetail::ForEachRowFiltered<WithList, WithoutList, ModelMeshRenderer>(repo, [&](EntityId _id, ModelMeshRenderer& renderer) {
        Transform* entityTransform = prepareEntityTransform(_id);
        if (renderer.GetMeshGroup()->empty() || !renderer.IsRender()) {
            return;
        }

        for (int32_t i = 0; i < static_cast<int32_t>(renderer.GetMeshGroup()->size()); ++i) {
            ///==============================
            /// Transformの更新 (meshごと)
            ///==============================
            // メッシュ単位のTransformを所有EntityのTransformにぶら下げ(親が未設定の場合のみ)、
            // 描画時にはこの結果(ConvertToBuffer済みのバッファ)をバインドするだけで済むようにする
            auto& transform = renderer.GetTransformBuff(i);

            if (transform->parent == nullptr) {
                transform->parent = entityTransform;
            }

            transform->UpdateMatrix();
            transform.ConvertToBuffer();
        }

        ///==============================
        /// push_back
        ///==============================
        // カリング有無×ブレンドモードのバケットに積む。同じ組み合わせは同じPSOで描画できるため、
        // RenderingBy側でバケットごとにまとめて描画することでPSO切り替えを最小限にできる
        BlendMode blendMode = renderer.GetCurrentBlend();
        int32_t blendIndex  = static_cast<int32_t>(blendMode);
        int32_t isCulling   = renderer.IsCulling() ? 1 : 0;
        activeModelMeshRenderer_[isCulling][blendIndex].push_back(&renderer);
    
    });

    //==============================
    // Primitive の振り分け
    //==============================
    // 種類ごとにコンポーネント型が異なるが、振り分け方は共通のため1つの汎用ラムダにまとめている
    auto dispatchPrimitive = [&](EntityId _id, auto& renderer) {
        Transform* entityTransform = prepareEntityTransform(_id);
        if (!renderer.IsRender()) {
            return;
        }

        ///==============================
        /// Transformの更新
        ///==============================
        // 親が未設定の場合のみ所有EntityのTransformにぶら下げ、描画ループ内での更新を避ける
        auto& transform = renderer.GetTransformBuff();

        if (transform->parent == nullptr) {
            transform->parent = entityTransform;
        }

        transform->UpdateMatrix();
        transform.ConvertToBuffer();

        // カリング有無×ブレンドモードのバケットに積む(ModelMeshRendererと同じ狙い)
        BlendMode blendMode = renderer.GetCurrentBlend();
        int32_t blendIndex  = static_cast<int32_t>(blendMode);
        int32_t isCulling   = renderer.IsCulling() ? 1 : 0;
        activePrimitiveMeshRenderer_[isCulling][blendIndex].push_back(&renderer);
    
    };

    QueryDetail::ForEachRowFiltered<WithList, WithoutList, PlaneRenderer>(repo, dispatchPrimitive);
    QueryDetail::ForEachRowFiltered<WithList, WithoutList, RingRenderer>(repo, dispatchPrimitive);
    QueryDetail::ForEachRowFiltered<WithList, WithoutList, BoxRenderer>(repo, dispatchPrimitive);
    QueryDetail::ForEachRowFiltered<WithList, WithoutList, SphereRenderer>(repo, dispatchPrimitive);
    QueryDetail::ForEachRowFiltered<WithList, WithoutList, CylinderRenderer>(repo, dispatchPrimitive);
}

// Overlay(OverlayRenderSystem.cpp)からも呼ぶため、使う組み合わせをここで実体化する
template void TexturedMeshRenderSystemWithoutRaytracing::DispatchRenderersFiltered<QueryDetail::With<NoRaytracingTag>, QueryDetail::Without<OverlayTag>>();
template void TexturedMeshRenderSystemWithoutRaytracing::DispatchRenderersFiltered<QueryDetail::With<OverlayTag>, QueryDetail::Without<>>();

/// <summary>
/// 指定されたブレンドモード×カリング設定のバケットに溜められたレンダラーだけを描画する。
/// DispatchRendererで振り分けたバケットを、Rendering()側がブレンドモード×カリングの
/// 全組み合わせについて呼び出すことで、同じPSOで描けるものをまとめて描画する
/// </summary>
/// <param name="_blendMode">描画するブレンドモード</param>
/// <param name="_isCulling">描画するカリング設定</param>
void TexturedMeshRenderSystemWithoutRaytracing::RenderingBy(BlendMode _blendMode, bool _isCulling) {
    int32_t cullingIndex = _isCulling ? 1 : 0;
    int32_t blendIndex   = static_cast<int32_t>(_blendMode);

    auto& activeModelMeshRenderers     = activeModelMeshRenderer_[cullingIndex][blendIndex];
    auto& activePrimitiveMeshRenderers = activePrimitiveMeshRenderer_[cullingIndex][blendIndex];

    // 対象バケットが空ならStartRender(PSO切り替えを伴う)ごとスキップし、無駄な描画コマンドを積まないようにする
    bool isSkip = activeModelMeshRenderers.empty() && activePrimitiveMeshRenderers.empty();
    if (isSkip) {
        return;
    }

    auto& commandList = dxCommand_->GetCommandList();
    // StartRenderはcurrentCulling_/currentBlendMode_を見て対応するPSOを選ぶため、
    // 呼び出す前に「今から描画する設定」としてここで反映しておく
    currentCulling_   = _isCulling;
    currentBlendMode_ = _blendMode;

    StartRender();

    // model
    if (!activeModelMeshRenderers.empty()) {
        for (auto& renderer : activeModelMeshRenderers) {
            RenderModelMesh(commandList, renderer);
        }
        // バケットはフレーム単位の一時リストであり、次フレームのDispatchRendererで再構築されるためここでクリアする
        activeModelMeshRenderers.clear();
    }
    // primitive
    if (!activePrimitiveMeshRenderers.empty()) {
        for (auto& renderer : activePrimitiveMeshRenderers) {
            RenderPrimitiveMesh(commandList, renderer);
        }
        // 同上、次フレームのDispatchRendererで再構築されるためクリアする
        activePrimitiveMeshRenderers.clear();
    }
}

/// <summary>
/// 全てのバケット(カリング有無×ブレンドモードの組み合わせ全て)が空であれば、
/// 描画処理自体を丸ごとスキップするための早期リターン判定
/// </summary>
bool TexturedMeshRenderSystemWithoutRaytracing::ShouldSkipRender() const {
    for (size_t isCulling = 0; isCulling < 2; ++isCulling) {
        for (size_t blendIndex = 0; blendIndex < kBlendNum; ++blendIndex) {
            if (!activeModelMeshRenderer_[isCulling][blendIndex].empty() || !activePrimitiveMeshRenderer_[isCulling][blendIndex].empty()) {
                return false;
            }
        }
    }
    return true;
}

/// <summary>
/// 終了処理
/// </summary>
void TexturedMeshRenderSystemWithoutRaytracing::Finalize() {
    dxCommand_->Finalize();
}

/// <summary>
/// PSOの作成
/// </summary>
void TexturedMeshRenderSystemWithoutRaytracing::CreatePSO() {
    const std::string kPsoKey        = "TextureMesh_";
    const std::string kCullingPsoKey = "CullingTextureMesh_";

    ShaderManager* shaderManager = ShaderManager::GetInstance();
    DxDevice* dxDevice           = Engine::GetInstance()->GetDxDevice();

    // 登録されているかどうかをチェック
    if (shaderManager->IsRegisteredPipelineStateObj(kPsoKey + kBlendModeStr[0])) {
        bool isAllRegistered = true;
        for (size_t i = 0; i < kBlendNum; ++i) {
            if (!psoByBlendMode_[0][i] || !psoByBlendMode_[1][i]) {
                isAllRegistered = false;
                continue;
            }
            psoByBlendMode_[0][i] = shaderManager->GetPipelineStateObj(kPsoKey + kBlendModeStr[i]);
            psoByBlendMode_[1][i] = shaderManager->GetPipelineStateObj(kCullingPsoKey + kBlendModeStr[i]);
        }

        //! TODO : 自動化
        transformBufferIndex_          = 0;
        cameraBufferIndex_             = 1;
        materialBufferIndex_           = 2;
        directionalLightBufferIndex_   = 3;
        pointLightBufferIndex_         = 4;
        spotLightBufferIndex_          = 5;
        lightCountBufferIndex_         = 6;
        textureBufferIndex_            = 7;
        environmentTextureBufferIndex_ = 8;

        // すべて登録されていれば return
        if (isAllRegistered) {
            return;
        }
    }

    ///=================================================
    /// shader読み込み
    ///=================================================
    shaderManager->LoadShader(kShaderName + ".VS");
    shaderManager->LoadShader(kShaderName + ".PS", kShaderDirectory, L"ps_6_0");

    ///=================================================
    /// shader情報の設定
    ///=================================================
    ShaderInfo texShaderInfo{};
    texShaderInfo.vsKey = kShaderName + ".VS";
    texShaderInfo.psKey = kShaderName + ".PS";

#pragma region "RootParameter"
    D3D12_ROOT_PARAMETER rootParameter[9]{};
    // Transform ... 0
    rootParameter[0].ParameterType             = D3D12_ROOT_PARAMETER_TYPE_CBV;
    rootParameter[0].ShaderVisibility          = D3D12_SHADER_VISIBILITY_VERTEX;
    rootParameter[0].Descriptor.ShaderRegister = 0;
    transformBufferIndex_                      = (int32_t)texShaderInfo.pushBackRootParameter(rootParameter[0]);
    // CameraTransform ... 1
    rootParameter[1].ParameterType             = D3D12_ROOT_PARAMETER_TYPE_CBV;
    rootParameter[1].ShaderVisibility          = D3D12_SHADER_VISIBILITY_ALL;
    rootParameter[1].Descriptor.ShaderRegister = 2;
    cameraBufferIndex_                         = (int32_t)texShaderInfo.pushBackRootParameter(rootParameter[1]);
    // Material ... 2
    rootParameter[2].ParameterType             = D3D12_ROOT_PARAMETER_TYPE_CBV;
    rootParameter[2].ShaderVisibility          = D3D12_SHADER_VISIBILITY_PIXEL;
    rootParameter[2].Descriptor.ShaderRegister = 0;
    materialBufferIndex_                       = (int32_t)texShaderInfo.pushBackRootParameter(rootParameter[2]);

    rootParameter[3].ParameterType             = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    rootParameter[3].ShaderVisibility          = D3D12_SHADER_VISIBILITY_PIXEL;
    rootParameter[3].Descriptor.ShaderRegister = 1; // t1 register for DirectionalLight StructuredBuffer
    directionalLightBufferIndex_               = (int32_t)texShaderInfo.pushBackRootParameter(rootParameter[3]);

    // PointLight ... 4 (StructuredBuffer)
    rootParameter[4].ParameterType             = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    rootParameter[4].ShaderVisibility          = D3D12_SHADER_VISIBILITY_PIXEL;
    rootParameter[4].Descriptor.ShaderRegister = 3; // t3 register for PointLight StructuredBuffer
    pointLightBufferIndex_                     = (int32_t)texShaderInfo.pushBackRootParameter(rootParameter[4]);

    // SpotLight ... 5 (StructuredBuffer)
    rootParameter[5].ParameterType             = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    rootParameter[5].ShaderVisibility          = D3D12_SHADER_VISIBILITY_PIXEL;
    rootParameter[5].Descriptor.ShaderRegister = 4; // t4 register for SpotLight StructuredBuffer
    spotLightBufferIndex_                      = (int32_t)texShaderInfo.pushBackRootParameter(rootParameter[5]);

    // lightCounts ... 6
    rootParameter[6].ParameterType             = D3D12_ROOT_PARAMETER_TYPE_CBV;
    rootParameter[6].ShaderVisibility          = D3D12_SHADER_VISIBILITY_PIXEL;
    rootParameter[6].Descriptor.ShaderRegister = 5;
    lightCountBufferIndex_                     = (int32_t)texShaderInfo.pushBackRootParameter(rootParameter[6]);

    // Texture ... 7
    // DescriptorTable を使う
    rootParameter[7].ParameterType    = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    rootParameter[7].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    textureBufferIndex_               = (int32_t)texShaderInfo.pushBackRootParameter(rootParameter[7]);
    // 環境テクスチャ ... 8
    // DescriptorTable を使う
    rootParameter[8].ParameterType    = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    rootParameter[8].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    environmentTextureBufferIndex_    = (int32_t)texShaderInfo.pushBackRootParameter(rootParameter[8]);

    D3D12_DESCRIPTOR_RANGE textureRange[1] = {};
    textureRange[0].BaseShaderRegister     = 0;
    textureRange[0].NumDescriptors         = 1;
    // SRV を扱うように設定
    textureRange[0].RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
    // offset を自動計算するように 設定
    textureRange[0].OffsetInDescriptorsFromTableStart = D3D12_DESCRIPTOR_RANGE_OFFSET_APPEND;

    D3D12_DESCRIPTOR_RANGE environmentTextureRange[1] = {};
    environmentTextureRange[0].BaseShaderRegister     = 1;
    environmentTextureRange[0].NumDescriptors         = 1;
    // SRV を扱うように設定
    environmentTextureRange[0].RangeType = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
    // offset を自動計算するように 設定
    environmentTextureRange[0].OffsetInDescriptorsFromTableStart = D3D12_DESCRIPTOR_RANGE_OFFSET_APPEND;

    D3D12_DESCRIPTOR_RANGE directionalLightRange[1]            = {};
    directionalLightRange[0].BaseShaderRegister                = 2;
    directionalLightRange[0].NumDescriptors                    = 1;
    directionalLightRange[0].RangeType                         = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
    directionalLightRange[0].OffsetInDescriptorsFromTableStart = D3D12_DESCRIPTOR_RANGE_OFFSET_APPEND;

    D3D12_DESCRIPTOR_RANGE pointLightRange[1]            = {};
    pointLightRange[0].BaseShaderRegister                = 3;
    pointLightRange[0].NumDescriptors                    = 1;
    pointLightRange[0].RangeType                         = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
    pointLightRange[0].OffsetInDescriptorsFromTableStart = D3D12_DESCRIPTOR_RANGE_OFFSET_APPEND;

    D3D12_DESCRIPTOR_RANGE spotLightRange[1]            = {};
    spotLightRange[0].BaseShaderRegister                = 4;
    spotLightRange[0].NumDescriptors                    = 1;
    spotLightRange[0].RangeType                         = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
    spotLightRange[0].OffsetInDescriptorsFromTableStart = D3D12_DESCRIPTOR_RANGE_OFFSET_APPEND;

    texShaderInfo.SetDescriptorRange2Parameter(textureRange, 1, textureBufferIndex_);
    texShaderInfo.SetDescriptorRange2Parameter(environmentTextureRange, 1, environmentTextureBufferIndex_);

    texShaderInfo.SetDescriptorRange2Parameter(directionalLightRange, 1, directionalLightBufferIndex_);
    texShaderInfo.SetDescriptorRange2Parameter(pointLightRange, 1, pointLightBufferIndex_);
    texShaderInfo.SetDescriptorRange2Parameter(spotLightRange, 1, spotLightBufferIndex_);
#pragma endregion

    ///=================================================
    /// Sampler
    D3D12_STATIC_SAMPLER_DESC staticSampler = {};
    staticSampler.Filter                    = D3D12_FILTER_MIN_MAG_MIP_LINEAR; // バイナリニアフィルタ
    // 0 ~ 1 の間をリピート
    staticSampler.AddressU = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
    staticSampler.AddressV = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
    staticSampler.AddressW = D3D12_TEXTURE_ADDRESS_MODE_WRAP;

    staticSampler.ComparisonFunc   = D3D12_COMPARISON_FUNC_NEVER;
    staticSampler.MinLOD           = 0;
    staticSampler.MaxLOD           = D3D12_FLOAT32_MAX;
    staticSampler.ShaderRegister   = 0;
    staticSampler.ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    texShaderInfo.pushBackSamplerDesc(staticSampler);
    /// Sampler
    ///=================================================

#pragma region "InputElement"
    D3D12_INPUT_ELEMENT_DESC inputElementDesc = {};
    inputElementDesc.SemanticName             = "POSITION"; /*Semantics*/
    inputElementDesc.SemanticIndex            = 0; /*Semanticsの横に書いてある数字(今回はPOSITION0なので 0 )*/
    inputElementDesc.Format                   = DXGI_FORMAT_R32G32B32A32_FLOAT; // float 4
    inputElementDesc.AlignedByteOffset        = D3D12_APPEND_ALIGNED_ELEMENT;
    texShaderInfo.pushBackInputElementDesc(inputElementDesc);

    inputElementDesc.SemanticName      = "TEXCOORD"; /*Semantics*/
    inputElementDesc.SemanticIndex     = 0;
    inputElementDesc.Format            = DXGI_FORMAT_R32G32_FLOAT;
    inputElementDesc.AlignedByteOffset = D3D12_APPEND_ALIGNED_ELEMENT;
    texShaderInfo.pushBackInputElementDesc(inputElementDesc);

    inputElementDesc.SemanticName      = "NORMAL"; /*Semantics*/
    inputElementDesc.SemanticIndex     = 0;
    inputElementDesc.Format            = DXGI_FORMAT_R32G32B32_FLOAT;
    inputElementDesc.AlignedByteOffset = D3D12_APPEND_ALIGNED_ELEMENT;
    texShaderInfo.pushBackInputElementDesc(inputElementDesc);

    inputElementDesc.SemanticName      = "COLOR"; /*Semantics*/
    inputElementDesc.SemanticIndex     = 0; /*Semanticsの横に書いてある数字(今回はPOSITION0なので 0 )*/
    inputElementDesc.Format            = DXGI_FORMAT_R32G32B32A32_FLOAT; // float 4
    inputElementDesc.AlignedByteOffset = D3D12_APPEND_ALIGNED_ELEMENT;
    texShaderInfo.pushBackInputElementDesc(inputElementDesc);

#pragma endregion

    ///=================================================
    /// BlendMode ごとの Psoを作成
    ///=================================================

    // カリングなし
    texShaderInfo.changeCullMode(D3D12_CULL_MODE_NONE);
    for (size_t i = 0; i < kBlendNum; ++i) {
        BlendMode blend = static_cast<BlendMode>(i);
        if (psoByBlendMode_[0][i] != nullptr) {
            continue;
        }
        texShaderInfo.blendMode_ = blend;
        psoByBlendMode_[0][i]    = shaderManager->CreatePso(kPsoKey + kBlendModeStr[i], texShaderInfo, dxDevice->device_);
    }

    // カリングあり
    texShaderInfo.changeCullMode(D3D12_CULL_MODE_BACK);
    for (size_t i = 0; i < kBlendNum; ++i) {
        BlendMode blend = static_cast<BlendMode>(i);
        if (psoByBlendMode_[1][i] != nullptr) {
            continue;
        }
        texShaderInfo.blendMode_ = blend;
        psoByBlendMode_[1][i]    = shaderManager->CreatePso(kCullingPsoKey + kBlendModeStr[i], texShaderInfo, dxDevice->device_);
    }
}

/// <summary>
/// ライトの情報を更新してバインドする
/// </summary>
void TexturedMeshRenderSystemWithoutRaytracing::LightUpdate() {

    auto* lightManager = LightManager::GetInstance();

    lightManager->ClearLights();

    {
        ForEachComponent<DirectionalLight>([&](const EntityHandle&, DirectionalLight& light) {
            if (light.isActive) {
                lightManager->PushDirectionalLight(light);
            }
        });
    }

    {
        ForEachComponent<PointLight>([&](const EntityHandle&, PointLight& light) {
            if (light.isActive) {
                lightManager->PushPointLight(light);
            }
        });
    }

    {
        ForEachComponent<SpotLight>([&](const EntityHandle&, SpotLight& light) {
            if (light.isActive) {
                lightManager->PushSpotLight(light);
            }
        });
    }

    LightManager::GetInstance()->Update();
}

/// <summary>
/// 現在のカリング設定・ブレンドモード(currentCulling_/currentBlendMode_)に対応するPSOを選択してバインドし、
/// カメラ・ライト・環境テクスチャなど、このフレームの描画に共通して必要なバッファを設定する
/// </summary>
void TexturedMeshRenderSystemWithoutRaytracing::StartRender() {
    Microsoft::WRL::ComPtr<ID3D12GraphicsCommandList> commandList = dxCommand_->GetCommandList();

    int32_t cullingIndex = currentCulling_ ? 1 : 0;
    int32_t blendIndex   = static_cast<int32_t>(currentBlendMode_);

    // PSOとRootSignatureの設定(パラメーターを設定するため,とりあえずPSOをセット)
    // currentCulling_/currentBlendMode_はRenderingBy側で描画対象のバケットに合わせて設定済みのため、
    // ここではその組み合わせに対応するPSOを選ぶだけでよい
    commandList->SetGraphicsRootSignature(psoByBlendMode_[cullingIndex][blendIndex]->rootSignature.Get());
    commandList->SetPipelineState(psoByBlendMode_[cullingIndex][blendIndex]->pipelineState.Get());
    commandList->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);

    ID3D12DescriptorHeap* ppHeaps[] = {Engine::GetInstance()->GetSrvHeap()->GetHeap().Get()};
    commandList->SetDescriptorHeaps(1, ppHeaps);

    // Cameraのセット
    CameraManager* cameraManager = CameraManager::GetInstance();
    cameraManager->DataConvertToBuffer(GetScene());
    cameraManager->SetBufferForRootParameter(GetScene(), commandList, cameraBufferIndex_);

    // Lightのセット
    LightUpdate();
    LightManager::GetInstance()->SetForRootParameter(
        commandList, lightCountBufferIndex_, directionalLightBufferIndex_, pointLightBufferIndex_, spotLightBufferIndex_);

    /// 環境テクスチャ
    // Skyboxが存在しないシーンでは環境マップ用テクスチャを取得できないため、その場合はここで処理を打ち切る
    EntityHandle skyboxEntity = GetUniqueEntity("Skybox");
    if (!skyboxEntity.IsValid()) {
        return;
    }
    SkyboxRenderer* skybox = GetComponent<SkyboxRenderer>(skyboxEntity);
    commandList->SetGraphicsRootDescriptorTable(
        environmentTextureBufferIndex_,
        AssetSystem::GetInstance()->GetManager<TextureAsset>()->GetAsset(skybox->GetTextureIndex()).srv.GetGpuHandle());
}

/// <summary>
/// メッシュを描画する
/// </summary>
void TexturedMeshRenderSystemWithoutRaytracing::RenderingMesh(
    Microsoft::WRL::ComPtr<ID3D12GraphicsCommandList> _commandList,
    const TextureColorMesh& _mesh,
    IConstantBuffer<Transform>& _transformBuff,
    IConstantBuffer<Material>& _materialBuff,
    D3D12_GPU_DESCRIPTOR_HANDLE _textureHandle) const {
    // ============================= テクスチャの設定 ============================= //

    _commandList->SetGraphicsRootDescriptorTable(
        textureBufferIndex_,
        _textureHandle);

    // ============================= Viewのセット ============================= //
    _commandList->IASetVertexBuffers(0, 1, &_mesh.GetVBView());
    _commandList->IASetIndexBuffer(&_mesh.GetIBView());

    // ============================= Transformのセット ============================= //
    _transformBuff->UpdateMatrix();
    _transformBuff.ConvertToBuffer();
    _transformBuff.SetForRootParameter(_commandList, transformBufferIndex_);

    // ============================= Materialのセット ============================= //
    _materialBuff->UpdateUvMatrix();
    _materialBuff.ConvertToBuffer();
    _materialBuff.SetForRootParameter(_commandList, materialBufferIndex_);

    // ============================= 描画 ============================= //
    _commandList->DrawIndexedInstanced(UINT(_mesh.GetIndexSize()), 1, 0, 0, 0);
}

/// <summary>
/// メッシュを描画する (マテリアルバッファをSimpleConstantBufferで渡す版)
/// </summary>
void TexturedMeshRenderSystemWithoutRaytracing::RenderingMesh(
    Microsoft::WRL::ComPtr<ID3D12GraphicsCommandList> _commandList,
    const TextureColorMesh& _mesh,
    IConstantBuffer<Transform>& _transformBuff,
    SimpleConstantBuffer<Material>& _materialBuff,
    D3D12_GPU_DESCRIPTOR_HANDLE _textureHandle) const {
    // ============================= テクスチャの設定 ============================= //

    _commandList->SetGraphicsRootDescriptorTable(
        textureBufferIndex_,
        _textureHandle);

    // ============================= Viewのセット ============================= //
    _commandList->IASetVertexBuffers(0, 1, &_mesh.GetVBView());
    _commandList->IASetIndexBuffer(&_mesh.GetIBView());

    // ============================= Transformのセット ============================= //
    _transformBuff->UpdateMatrix();
    _transformBuff.ConvertToBuffer();
    _transformBuff.SetForRootParameter(_commandList, transformBufferIndex_);

    // ============================= Materialのセット ============================= //
    _materialBuff.SetForRootParameter(_commandList, materialBufferIndex_);

    // ============================= 描画 ============================= //
    _commandList->DrawIndexedInstanced(UINT(_mesh.GetIndexSize()), 1, 0, 0, 0);
}

/// <summary>
/// ModelMeshRendererを描画する
/// </summary>
void TexturedMeshRenderSystemWithoutRaytracing::RenderModelMesh(Microsoft::WRL::ComPtr<ID3D12GraphicsCommandList> _commandList, ModelMeshRenderer* _renderer) {
    // メッシュ単位(index)でテクスチャ・Transform・マテリアルが個別に管理されているため、
    // メッシュごとに1回ずつ描画コマンドを積む
    uint32_t index = 0;

    auto& meshGroup = _renderer->GetMeshGroup();
    for (auto& mesh : *meshGroup) {
        D3D12_GPU_DESCRIPTOR_HANDLE textureHandle       = AssetSystem::GetInstance()->GetManager<TextureAsset>()->GetAsset(_renderer->GetTextureIndex(index)).srv.GetGpuHandle();
        const IConstantBuffer<Transform>& meshTransform = _renderer->GetTransformBuff(index);
        auto& materialBuff                              = _renderer->GetMaterialBuff(index);
        Material* material                              = nullptr;

        // ============================= Viewのセット ============================= //
        _commandList->IASetVertexBuffers(0, 1, &mesh.GetVBView());
        _commandList->IASetIndexBuffer(&mesh.GetIBView());

        // ============================= Transformのセット ============================= //
        meshTransform.ConvertToBuffer();
        meshTransform.SetForRootParameter(_commandList, transformBufferIndex_);

        // ============================= Materialのセット ============================= //
        material = _renderer->FindMaterial(GetScene(), static_cast<int32_t>(index)); // メッシュごとの子 Entity の Material
        if (material) {
            material->UpdateUvMatrix();
            materialBuff.ConvertToBuffer(*material);

            if (material->hasCustomTexture()) {
                textureHandle = material->GetCustomTexture()->srv_.GetGpuHandle();
            }
        }

        materialBuff.SetForRootParameter(_commandList, materialBufferIndex_);

        // ============================= テクスチャの設定 ============================= //

        _commandList->SetGraphicsRootDescriptorTable(
            textureBufferIndex_, textureHandle);

        // ============================= 描画 ============================= //
        _commandList->DrawIndexedInstanced(UINT(mesh.GetIndexSize()), 1, 0, 0, 0);

        ++index;
    }
}

/// <summary>
/// PrimitiveMeshRendererを描画する
/// </summary>
void TexturedMeshRenderSystemWithoutRaytracing::RenderPrimitiveMesh(
    Microsoft::WRL::ComPtr<ID3D12GraphicsCommandList> _commandList,
    PrimitiveMeshRendererBase* _renderer) {

    for (const auto& mesh : *_renderer->GetMeshGroup()) {
        D3D12_GPU_DESCRIPTOR_HANDLE textureHandle = AssetSystem::GetInstance()->GetManager<TextureAsset>()->GetAsset(_renderer->GetTextureIndex()).srv.GetGpuHandle();

        auto& materialBuff    = _renderer->GetMaterialBuff();
        Material* material    = nullptr;
        int32_t materialIndex = _renderer->GetMaterialIndex();
        // ============================= Materialのセット ============================= //
        if (materialIndex >= 0) {
            material = GetComponent<Material>(_renderer->GetHostEntityHandle()); // プリミティブはメッシュ1つなので、Entity 自身の Material を使う(旧 materialIndex は同型複数の添字で、1 Entity 1個になって不要)
            if (material) {
                material->UpdateUvMatrix();
                materialBuff.ConvertToBuffer(*material);

                if (material->hasCustomTexture()) {
                    textureHandle = material->GetCustomTexture()->srv_.GetGpuHandle();
                }
            }
        }

        this->RenderingMesh(
            _commandList,
            mesh,
            _renderer->GetTransformBuff(),
            _renderer->GetMaterialBuff(),
            textureHandle);
    }
}
