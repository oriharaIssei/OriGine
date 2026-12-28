#include "TexturedMeshRenderSystem.h"
#include "SkyboxRender.h"
#include "profiler/GpuTimer.h"

/// stl
#include <algorithm>
#include <mutex>
#include <typeinfo>

/// engine
#include "Engine.h"
#include "scene/Scene.h"
// asset
#include "asset/TextureAsset.h"
// directX12Object
#include "directX12/DxDevice.h"
// module
#include "camera/CameraManager.h"
#include "camera/Frustum.h"
#include "profiler/Profiler.h"
#include "system/render/RenderCulling.h"
#include "asset/AssetSystem.h"

/// ECS
// entity
#include "entity/Entity.h"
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
// レイトレ経路で描くのはタグ無しの Entity だけ。NoRaytracingTag は WithoutRaytracing 側、OverlayTag は Overlay 側が描くので、
// ここで除かないと同じメッシュを複数のシステムが二重に描く
using kExcluded = QueryDetail::Without<OverlayTag, NoRaytracingTag>;
} // namespace

namespace {
static const std::string kVSName = "Object3dTextureColor.VS";
static const std::string kPSName = "Object3dTextureColorWithRaytracing.PS";
}

/// <summary>
/// コンストラクタ
/// </summary>
TexturedMeshRenderSystem::TexturedMeshRenderSystem() : BaseRenderSystem() {}
/// <summary>
/// デストラクタ
/// </summary>
TexturedMeshRenderSystem::~TexturedMeshRenderSystem() {};

/// <summary>
/// 初期化
/// </summary>
void TexturedMeshRenderSystem::Initialize() {
    BaseRenderSystem::Initialize();
    instancedMeshManager_.Initialize();
}

/// <summary>
/// 毎フレームの更新処理。同一モデル数の集計、
/// レンダラーの振り分け、レイトレーシングシーン/インスタンシングバッファの更新、描画までを一括して行う
/// </summary>
void OriGine::TexturedMeshRenderSystem::Update() {
    PROFILE_SCOPE("Render.Total");
    ComponentRepository& repo = *GetComponentRepository();
    instancedMeshManager_.BeginFrame();

    // 同じモデルを使うレンダラーの数を先に数える。まとめて描く価値があるか(kAutoInstanceThreshold 以上か)を ShouldInstance が見る
    QueryDetail::ForEachRowFiltered<QueryDetail::With<>, kExcluded, ModelMeshRenderer>(repo, [this](EntityId, ModelMeshRenderer& _renderer) {
        ModelMeshData* modelData = _renderer.GetModelData();
        if (modelData && !_renderer.IsForceNonInstanced() && modelData->rendererCount++ == 0) {
            countedModels_.push_back(modelData);
        }
    });

    // まとめて描く物の判定は GPU が行うので、ここでは個別に描く物だけを調べる
    {
        PROFILE_SCOPE("Render.Culling");
        RenderCulling::UpdateVisibility<QueryDetail::With<>, kExcluded>(GetScene(), repo, [this]<typename Renderer>(const Renderer& _renderer) {
            if constexpr (std::is_same_v<Renderer, ModelMeshRenderer>) {
                return ShouldInstance(_renderer);
            } else {
                return _renderer.IsInstancing();
            }
        });
    }

    // レンダラー登録
    {
        PROFILE_SCOPE("Render.Dispatch");
        DispatchRenderers();
    }
    for (ModelMeshData* model : countedModels_) {
        model->rendererCount = 0;
    }
    countedModels_.clear();

    // レンダリングスキップ判定
    if (ShouldSkipRender()) {
        return;
    }

    ID3D12GraphicsCommandList6* commandList = dxCommand_->GetCommandList().Get();
    // 変わった物の転送と、カリング・LOD・描画の引数作り
    {
        PROFILE_SCOPE("Render.Instances");
        PROFILE_GPU_SCOPE(commandList, "GpuNs.Culling");
        const Frustum frustum(CameraManager::GetInstance()->GetTransform(GetScene()));
        instancedMeshManager_.RecordCulling(commandList, frustum, RenderCulling::isEnabled, GetScene()->GetRaytracingSceneRef());
    }
    // RaytracingSceneの更新。影の形は LOD に合わせるので、カリングの後に行う
    ///! TODO: シーン側で更新するべき
    // だけど、メッシュのTransformをここで更新しているので、暫定対応としておく
    {
        PROFILE_SCOPE("Render.Raytracing");
        PROFILE_GPU_SCOPE(commandList, "GpuNs.Raytracing");
        GetScene()->UpdateRaytracingScene(&instancedMeshManager_);
    }

    // レンダリング実行
    PROFILE_SCOPE("Render.Record");
    PROFILE_GPU_SCOPE(commandList, "GpuNs.Draw");
    Rendering();
}

template <typename Renderer, typename SourceOf, typename Dispatch>
void TexturedMeshRenderSystem::SyncRenderers(SourceOf&& _sourceOf, Dispatch&& _dispatch) {
    struct Rest {
        EntityId id;
        Renderer* renderer;
        const Matrix4x4* world;
    };
    std::vector<Rest> rest;
    std::mutex mutex;

    // 1体が数十 ns なので、少ないうちは分けない
    constexpr uint32_t kMinParallelRows = 512;
    ComponentRepository& repo           = *GetComponentRepository();
    auto sync                           = [&](EntityId _id, Renderer& _renderer, const Matrix4x4* _world) {
        InstancedMeshManager::Source source;
        source.owner = GetEntityRef(_id);
        source.world = _world;
        if (_sourceOf(_renderer, source) && instancedMeshManager_.SyncUnchanged(_renderer.GetInstanceHandle(), source, [&](uint32_t _part) { return PartSourceOf(source.owner, _renderer, _part); })) {
            return;
        }
        std::lock_guard lock(mutex);
        rest.push_back({_id, &_renderer, _world});
    };
    QueryDetail::ParallelForEachRowFiltered<QueryDetail::With<>, kExcluded, Renderer, Matrix>(repo, kMinParallelRows, [&](EntityId _id, Renderer& _renderer, Matrix& _matrix) { sync(_id, _renderer, &_matrix.value); });
    QueryDetail::ForEachRowFiltered<QueryDetail::With<>, QueryDetail::Without<OverlayTag, NoRaytracingTag, Matrix>, Renderer>(repo, [&](EntityId _id, Renderer& _renderer) { sync(_id, _renderer, nullptr); });

    // スレッドの進み方で並びが変わらないように揃える(半透明は描く順で絵が変わる)
    std::sort(rest.begin(), rest.end(), [](const Rest& _a, const Rest& _b) { return _a.id < _b.id; });
    for (const Rest& row : rest) {
        InstancedMeshManager::Source source;
        source.owner = GetEntityRef(row.id);
        source.world = row.world;
        if (_sourceOf(*row.renderer, source) || (source.model = SharedModelOf(*row.renderer)) != nullptr) {
            row.renderer->SetInstanceHandle(instancedMeshManager_.SyncChanged(row.renderer->GetInstanceHandle(), source, [&](uint32_t _part) { return PartSourceOf(source.owner, *row.renderer, _part); }));
            continue;
        }
        // 個別に描く。まとめて描いていた頃の番号は、このフレームに写されないので RemoveUnsynced が外す
        row.renderer->SetInstanceHandle(InstanceHandle{});
        if (row.renderer->IsRender() && (!row.world || row.renderer->IsVisible())) {
            _dispatch(*row.renderer, row.world);
        }
    }
}

/// <summary>まとめて描くプリミティブの、型ごとに共有する形。個別に描くものなら nullptr</summary>
template <typename Renderer>
ModelMeshData* TexturedMeshRenderSystem::SharedModelOf(Renderer& _renderer) {
    if constexpr (std::is_same_v<Renderer, ModelMeshRenderer>) {
        return nullptr;
    } else {
        return _renderer.IsInstancing() ? instancedMeshManager_.GetOrCreatePrimitiveTemplate(typeid(_renderer).name(), [&_renderer](TextureColorMesh* _mesh) { _renderer.CreateMesh(_mesh); }) : nullptr;
    }
}

InstancedMeshManager::PartSource TexturedMeshRenderSystem::PartSourceOf(EntityRef, const ModelMeshRenderer& _renderer, uint32_t _part) {
    InstancedMeshManager::PartSource part;
    if (static_cast<int32_t>(_part) < _renderer.GetMeshGroupSize()) {
        part.material     = _renderer.FindMaterial(GetScene(), static_cast<int32_t>(_part)); // メッシュごとの子 Entity の Material
        part.textureIndex = _renderer.GetTextureIndex(static_cast<int32_t>(_part));
    }
    return part;
}

InstancedMeshManager::PartSource TexturedMeshRenderSystem::PartSourceOf(EntityRef _owner, const PrimitiveMeshRendererBase& _renderer, uint32_t) {
    return {GetComponent<Material>(_owner), _renderer.GetTextureIndex(), &_renderer.GetTransformBuff().openData_};
}

/// <summary>
/// レンダラー(ModelMeshRenderer / プリミティブ各種)を持つ全 Entity を、
/// まとめて描く経路と個別に描く経路(カリング×ブレンドモード別バケット)のどちらかへ振り分ける
/// </summary>
void TexturedMeshRenderSystem::DispatchRenderers() {
    SyncRenderers<ModelMeshRenderer>(
        [this](const ModelMeshRenderer& _renderer, InstancedMeshManager::Source& _source) {
            if (_renderer.GetMeshGroupSize() == 0 || !ShouldInstance(_renderer)) {
                return false;
            }
            _source.model     = _renderer.GetModelData();
            _source.blendMode = _renderer.GetCurrentBlend();
            _source.isCulling = _renderer.IsCulling();
            _source.isEnabled = _renderer.IsRender();
            return true;
        },
        [this](ModelMeshRenderer& _renderer, const Matrix4x4* _world) {
            if (_renderer.GetMeshGroupSize() == 0) {
                return;
            }
            for (int32_t i = 0; i < _renderer.GetMeshGroupSize(); ++i) {
                auto& transform = _renderer.GetTransformBuff(i);
                transform->UpdateMatrix(_world);
                transform.ConvertToBuffer();
            }
            activeModelMeshRenderer_[_renderer.IsCulling() ? 1 : 0][static_cast<int32_t>(_renderer.GetCurrentBlend())].push_back(&_renderer);
        });

    auto syncPrimitive = [this]<typename Renderer>() {
        SyncRenderers<Renderer>(
            [](const Renderer& _renderer, InstancedMeshManager::Source& _source) {
                _source.model     = _renderer.GetInstanceHandle().group; // 初めてなら無い。SharedModelOf が作る
                _source.blendMode = _renderer.GetCurrentBlend();
                _source.isCulling = _renderer.IsCulling();
                _source.isEnabled = _renderer.IsRender();
                return _renderer.IsInstancing() && _source.model != nullptr;
            },
            [this](Renderer& _renderer, const Matrix4x4* _world) {
                auto& transform = _renderer.GetTransformBuff();
                transform->UpdateMatrix(_world);
                transform.ConvertToBuffer();
                activePrimitiveMeshRenderer_[_renderer.IsCulling() ? 1 : 0][static_cast<int32_t>(_renderer.GetCurrentBlend())].push_back(&_renderer);
            });
    };
    syncPrimitive.template operator()<PlaneRenderer>();
    syncPrimitive.template operator()<RingRenderer>();
    syncPrimitive.template operator()<BoxRenderer>();
    syncPrimitive.template operator()<SphereRenderer>();
    syncPrimitive.template operator()<CylinderRenderer>();

    instancedMeshManager_.RemoveUnsynced();
}

bool TexturedMeshRenderSystem::ShouldInstance(const ModelMeshRenderer& _renderer) const {
    // 少数しかいないモデルは、まとめても描画の回数があまり減らない
    return _renderer.GetModelData() && !_renderer.IsForceNonInstanced() && _renderer.GetModelData()->rendererCount >= kAutoInstanceThreshold;
}

/// <summary>
/// 指定されたブレンドモード×カリング設定について、非インスタンス描画とインスタンシング描画の両方を行う
/// </summary>
/// <param name="_blendMode">描画するブレンドモード</param>
/// <param name="_isCulling">描画するカリング設定</param>
void TexturedMeshRenderSystem::RenderingBy(BlendMode _blendMode, bool _isCulling) {
    int32_t cullingIndex = _isCulling ? 1 : 0;
    int32_t blendIndex   = static_cast<int32_t>(_blendMode);

    auto& activeModelMeshRenderers     = activeModelMeshRenderer_[cullingIndex][blendIndex];
    auto& activePrimitiveMeshRenderers = activePrimitiveMeshRenderer_[cullingIndex][blendIndex];

    bool hasNonInstanced = !activeModelMeshRenderers.empty() || !activePrimitiveMeshRenderers.empty();
    bool hasInstanced    = instancedMeshManager_.HasInstancesFor(_blendMode, _isCulling);

    if (!hasNonInstanced && !hasInstanced) {
        return;
    }

    auto& commandList = dxCommand_->GetCommandList();
    currentCulling_   = _isCulling;
    currentBlendMode_ = _blendMode;

    // 非インスタンス描画
    if (hasNonInstanced) {
        StartRender();

        // model
        for (auto& renderer : activeModelMeshRenderers) {
            RenderModelMesh(commandList, renderer);
        }
        activeModelMeshRenderers.clear();

        // primitive
        for (auto& renderer : activePrimitiveMeshRenderers) {
            RenderPrimitiveMesh(commandList, renderer);
        }
        activePrimitiveMeshRenderers.clear();
    }

    // インスタンシング描画（該当する BlendMode / Culling のみ）
    if (hasInstanced) {
        // インスタンシング用 PSO に切り替え
        commandList->SetGraphicsRootSignature(instancedPsoByBlendMode_[cullingIndex][blendIndex]->rootSignature.Get());
        commandList->SetPipelineState(instancedPsoByBlendMode_[cullingIndex][blendIndex]->pipelineState.Get());
        commandList->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);

        ID3D12DescriptorHeap* ppHeaps[] = {Engine::GetInstance()->GetSrvHeap()->GetHeap().Get()};
        commandList->SetDescriptorHeaps(1, ppHeaps);

        // Camera
        CameraManager* cameraManager = CameraManager::GetInstance();
        cameraManager->SetBufferForRootParameter(GetScene(), commandList, cameraBufferIndex_);

        // Light
        LightManager::GetInstance()->SetForRootParameter(
            commandList, lightCountBufferIndex_, directionalLightBufferIndex_, pointLightBufferIndex_, spotLightBufferIndex_);

        // RaytracingScene
        if (!GetScene()->GetRaytracingScene()->IsEmpty()) {
            commandList->SetGraphicsRootShaderResourceView(raytracingSceneBufferIndex_, GetScene()->GetRaytracingSceneRef()->GetTlasResource()->GetGPUVirtualAddress());
        }

        // 環境テクスチャ
        commandList->SetGraphicsRootDescriptorTable(environmentTextureBufferIndex_, GetEnvironmentTexture(GetScene()));

        // インスタンシング描画
        // テクスチャは描画ごとに番号で引くので、ヒープの先頭を渡す
        commandList->SetGraphicsRootDescriptorTable(textureBufferIndex_, ppHeaps[0]->GetGPUDescriptorHandleForHeapStart());
        instancedMeshManager_.Render(
            commandList.Get(),
            *instancedPsoByBlendMode_[cullingIndex][blendIndex],
            instancedTransformBufferIndex_,
            instancedMaterialBufferIndex_,
            instancedOffsetBufferIndex_,
            _blendMode,
            _isCulling);
    }
}

/// <summary>
/// レンダリングをスキップするかどうかを判定する
/// </summary>
/// <returns>true = 描画対象なし / false = 描画対象あり</returns>
bool TexturedMeshRenderSystem::ShouldSkipRender() const {
    // インスタンシング描画がある場合はスキップしない
    if (!instancedMeshManager_.IsEmpty()) {
        return false;
    }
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
void TexturedMeshRenderSystem::Finalize() {
    for (auto& activeRendererByCulling : activeModelMeshRenderer_) {
        for (auto& activeRenderers : activeRendererByCulling) {
            activeRenderers.clear();
        }
    }
    for (auto& activeRendererByCulling : activePrimitiveMeshRenderer_) {
        for (auto& activeRenderers : activeRendererByCulling) {
            activeRenderers.clear();
        }
    }

    instancedMeshManager_.Finalize();
    dxCommand_->Finalize();
}

/// <summary>
/// パイプラインステートオブジェクト（PSO）を作成する（非インスタンス描画用。インスタンシング用はCreateInstancedPSOで別途作成）
/// </summary>
void TexturedMeshRenderSystem::CreatePSO() {
    const std::string kPsoKey        = "TextureMeshWithRaytracing_";
    const std::string kCullingPsoKey = "CullingTextureMeshWithRaytracing_";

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
        raytracingSceneBufferIndex_    = 9;

        // すべて登録されていれば return
        if (isAllRegistered) {
            return;
        }
    }

    ///=================================================
    /// shader読み込み
    ///=================================================
    shaderManager->LoadShader(kVSName);
    shaderManager->LoadShader(kPSName, kShaderDirectory, L"ps_6_5");

    ///=================================================
    /// shader情報の設定
    ///=================================================
    ShaderInfo texShaderInfo{};
    texShaderInfo.vsKey = kVSName;
    texShaderInfo.psKey = kPSName;

#pragma region "RootParameter"
    D3D12_ROOT_PARAMETER rootParameter[10]{};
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

    rootParameter[3].ParameterType    = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    rootParameter[3].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    directionalLightBufferIndex_      = (int32_t)texShaderInfo.pushBackRootParameter(rootParameter[3]);

    // PointLight ... 4 (StructuredBuffer)
    rootParameter[4].ParameterType    = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    rootParameter[4].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    pointLightBufferIndex_            = static_cast<int32_t>(texShaderInfo.pushBackRootParameter(rootParameter[4]));

    // SpotLight ... 5 (StructuredBuffer)
    rootParameter[5].ParameterType    = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    rootParameter[5].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    spotLightBufferIndex_             = static_cast<int32_t>(texShaderInfo.pushBackRootParameter(rootParameter[5]));

    // lightCounts ... 6
    rootParameter[6].ParameterType             = D3D12_ROOT_PARAMETER_TYPE_CBV;
    rootParameter[6].ShaderVisibility          = D3D12_SHADER_VISIBILITY_PIXEL;
    rootParameter[6].Descriptor.ShaderRegister = 5;
    lightCountBufferIndex_                     = static_cast<int32_t>(texShaderInfo.pushBackRootParameter(rootParameter[6]));

    // Texture ... 7
    // DescriptorTable を使う
    rootParameter[7].ParameterType    = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    rootParameter[7].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    textureBufferIndex_               = static_cast<int32_t>(texShaderInfo.pushBackRootParameter(rootParameter[7]));
    // 環境テクスチャ ... 8
    // DescriptorTable を使う
    rootParameter[8].ParameterType    = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    rootParameter[8].ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    environmentTextureBufferIndex_    = static_cast<int32_t>(texShaderInfo.pushBackRootParameter(rootParameter[8]));

    // raytracingScene ... 9
    rootParameter[9].ParameterType             = D3D12_ROOT_PARAMETER_TYPE_SRV;
    rootParameter[9].ShaderVisibility          = D3D12_SHADER_VISIBILITY_PIXEL;
    rootParameter[9].Descriptor.ShaderRegister = 5; // t5
    rootParameter[9].Descriptor.RegisterSpace  = 0;
    raytracingSceneBufferIndex_                = static_cast<int32_t>(texShaderInfo.pushBackRootParameter(rootParameter[9]));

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

    // インスタンシング用 PSO の作成
    CreateInstancedPSO();
}

/// <summary>
/// ライトの情報を更新してバインドする
/// </summary>
void TexturedMeshRenderSystem::LightUpdate() {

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
/// 現在のカリング設定・ブレンドモードに対応するPSOを選択してバインドし、
/// カメラ・ライト・レイトレーシングシーン・環境テクスチャなど描画に共通して必要なバッファを設定する
/// </summary>
void TexturedMeshRenderSystem::StartRender() {
    Microsoft::WRL::ComPtr<ID3D12GraphicsCommandList> commandList = dxCommand_->GetCommandList();

    int32_t cullingIndex = currentCulling_ ? 1 : 0;
    int32_t blendIndex   = static_cast<int32_t>(currentBlendMode_);

    // PSOとRootSignatureの設定(パラメーターを設定するため,とりあえずPSOをセット)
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

    // RaytracingSceneのセット
    if (!GetScene()->GetRaytracingScene()->IsEmpty()) {
        commandList->SetGraphicsRootShaderResourceView(raytracingSceneBufferIndex_, GetScene()->GetRaytracingSceneRef()->GetTlasResource()->GetGPUVirtualAddress());
    }

    /// 環境テクスチャ
    commandList->SetGraphicsRootDescriptorTable(environmentTextureBufferIndex_, GetEnvironmentTexture(GetScene()));
}

/// <summary>
/// メッシュを描画する
/// </summary>
void TexturedMeshRenderSystem::RenderingMesh(
    Microsoft::WRL::ComPtr<ID3D12GraphicsCommandList> _commandList,
    const TextureColorMesh& _mesh,
    IConstantBuffer<EmbeddedTransform>& _transformBuff,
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
    // worldMat は DispatchRenderers で親の行列込みで確定済み(ここで作り直すと親が落ちる)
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
void TexturedMeshRenderSystem::RenderingMesh(
    Microsoft::WRL::ComPtr<ID3D12GraphicsCommandList> _commandList,
    const TextureColorMesh& _mesh,
    IConstantBuffer<EmbeddedTransform>& _transformBuff,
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
    // worldMat は DispatchRenderers で親の行列込みで確定済み(ここで作り直すと親が落ちる)
    _transformBuff.ConvertToBuffer();
    _transformBuff.SetForRootParameter(_commandList, transformBufferIndex_);

    // ============================= Materialのセット ============================= //
    _materialBuff.SetForRootParameter(_commandList, materialBufferIndex_);

    // ============================= 描画 ============================= //
    _commandList->DrawIndexedInstanced(UINT(_mesh.GetIndexSize()), 1, 0, 0, 0);
}

/// <summary>
/// ModelMeshRendererを個別描画パスで描画する(インスタンシング対象外のもの)
/// </summary>
void TexturedMeshRenderSystem::RenderModelMesh(Microsoft::WRL::ComPtr<ID3D12GraphicsCommandList> _commandList, ModelMeshRenderer* _renderer) {
    // メッシュ単位(index)でテクスチャ・Transform・マテリアルが個別に管理されているため、
    // メッシュごとに1回ずつ描画コマンドを積む
    uint32_t index = 0;

    auto& meshGroup = _renderer->GetMeshGroup();
    for (size_t meshIndex = 0; meshIndex < meshGroup->size(); ++meshIndex) {
        const TextureColorMesh& mesh = _renderer->GetLodMesh(meshIndex);
        D3D12_GPU_DESCRIPTOR_HANDLE textureHandle       = AssetSystem::GetInstance()->GetManager<TextureAsset>()->GetAsset(_renderer->GetTextureIndex(index)).srv.GetGpuHandle();
        const IConstantBuffer<EmbeddedTransform>& meshTransform = _renderer->GetTransformBuff(index);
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
/// PrimitiveMeshRendererを個別描画パスで描画する(インスタンシング対象外のもの)
/// </summary>
void TexturedMeshRenderSystem::RenderPrimitiveMesh(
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

//==============================================================================
// TexturedMeshRenderSystem - Instanced PSO
//==============================================================================

/// <summary>
/// インスタンシング描画用のパイプラインステートオブジェクト(PSO)を作成する。
/// 通常描画用(CreatePSO)とはVS/PSが異なり、Transform/Materialを個別の定数バッファではなく
/// StructuredBuffer(構造化バッファ)としてまとめて渡し、頂点シェーダ側でSV_InstanceIDに応じて
/// 該当インデックスの要素を読み出すことで、1回のDrawIndexedInstanced呼び出しで多数のインスタンスを描画する
/// </summary>
void TexturedMeshRenderSystem::CreateInstancedPSO() {
    const std::string kInstancedVSName = "Object3dTextureColorInstanced.VS";
    const std::string kInstancedPSName = "Object3dTextureColorInstancedWithRaytracing.PS";
    const std::string kInstancedPsoKey         = "InstancedTextureMeshWithRaytracing_";
    const std::string kInstancedCullingPsoKey   = "CullingInstancedTextureMeshWithRaytracing_";

    ShaderManager* shaderManager = ShaderManager::GetInstance();
    DxDevice* dxDevice           = Engine::GetInstance()->GetDxDevice();

    // 登録済みチェック
    if (shaderManager->IsRegisteredPipelineStateObj(kInstancedPsoKey + kBlendModeStr[0])) {
        bool isAllRegistered = true;
        for (size_t i = 0; i < kBlendNum; ++i) {
            if (!instancedPsoByBlendMode_[0][i] || !instancedPsoByBlendMode_[1][i]) {
                isAllRegistered = false;
                continue;
            }
            instancedPsoByBlendMode_[0][i] = shaderManager->GetPipelineStateObj(kInstancedPsoKey + kBlendModeStr[i]);
            instancedPsoByBlendMode_[1][i] = shaderManager->GetPipelineStateObj(kInstancedCullingPsoKey + kBlendModeStr[i]);
        }

        // インスタンシング用ルートパラメータインデックスを設定
        instancedTransformBufferIndex_ = 0;
        instancedMaterialBufferIndex_  = 2;
        instancedOffsetBufferIndex_    = 10;

        if (isAllRegistered) {
            return;
        }
    }

    ///=================================================
    /// shader読み込み
    ///=================================================
    shaderManager->LoadShader(kInstancedVSName);
    shaderManager->LoadShader(kInstancedPSName, kShaderDirectory, L"ps_6_5");

    ///=================================================
    /// shader情報の設定
    ///=================================================
    ShaderInfo shaderInfo{};
    shaderInfo.vsKey = kInstancedVSName;
    shaderInfo.psKey = kInstancedPSName;

#pragma region "RootParameter"
    D3D12_ROOT_PARAMETER rootParameter[11]{};

    // [0] 描く物の列 (SRV t6)
    rootParameter[0].ParameterType             = D3D12_ROOT_PARAMETER_TYPE_SRV;
    rootParameter[0].ShaderVisibility          = D3D12_SHADER_VISIBILITY_VERTEX;
    rootParameter[0].Descriptor.ShaderRegister = 6;
    instancedTransformBufferIndex_    = static_cast<int32_t>(shaderInfo.pushBackRootParameter(rootParameter[0]));

    // [1] Camera/ViewProjection (CBV b2)
    // NOTE: 共有パラメータのインデックスは非インスタンスPSOと同じ順序で配置されている.
    //       共有メンバ変数は上書きせず、ローカル変数で受ける.
    rootParameter[1].ParameterType             = D3D12_ROOT_PARAMETER_TYPE_CBV;
    rootParameter[1].ShaderVisibility          = D3D12_SHADER_VISIBILITY_ALL;
    rootParameter[1].Descriptor.ShaderRegister = 2;
    [[maybe_unused]] int32_t instCameraIdx     = static_cast<int32_t>(shaderInfo.pushBackRootParameter(rootParameter[1]));

    // [2] Material StructuredBuffer (SRV t7)
    rootParameter[2].ParameterType             = D3D12_ROOT_PARAMETER_TYPE_SRV;
    rootParameter[2].ShaderVisibility          = D3D12_SHADER_VISIBILITY_PIXEL;
    rootParameter[2].Descriptor.ShaderRegister = 7;
    instancedMaterialBufferIndex_     = static_cast<int32_t>(shaderInfo.pushBackRootParameter(rootParameter[2]));

    // [3] DirectionalLight (DescriptorTable)
    rootParameter[3].ParameterType             = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    rootParameter[3].ShaderVisibility          = D3D12_SHADER_VISIBILITY_PIXEL;
    [[maybe_unused]] int32_t instDirLightIdx   = static_cast<int32_t>(shaderInfo.pushBackRootParameter(rootParameter[3]));

    // [4] PointLight (DescriptorTable)
    rootParameter[4].ParameterType              = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    rootParameter[4].ShaderVisibility           = D3D12_SHADER_VISIBILITY_PIXEL;
    [[maybe_unused]] int32_t instPointLightIdx  = static_cast<int32_t>(shaderInfo.pushBackRootParameter(rootParameter[4]));

    // [5] SpotLight (DescriptorTable)
    rootParameter[5].ParameterType              = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    rootParameter[5].ShaderVisibility           = D3D12_SHADER_VISIBILITY_PIXEL;
    [[maybe_unused]] int32_t instSpotLightIdx   = static_cast<int32_t>(shaderInfo.pushBackRootParameter(rootParameter[5]));

    // [6] LightCounts (CBV b5)
    rootParameter[6].ParameterType             = D3D12_ROOT_PARAMETER_TYPE_CBV;
    rootParameter[6].ShaderVisibility          = D3D12_SHADER_VISIBILITY_PIXEL;
    rootParameter[6].Descriptor.ShaderRegister = 5;
    [[maybe_unused]] int32_t instLightCountIdx = static_cast<int32_t>(shaderInfo.pushBackRootParameter(rootParameter[6]));

    // [7] Texture (DescriptorTable, SRV t0)
    rootParameter[7].ParameterType             = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    rootParameter[7].ShaderVisibility          = D3D12_SHADER_VISIBILITY_PIXEL;
    [[maybe_unused]] int32_t instTextureIdx    = static_cast<int32_t>(shaderInfo.pushBackRootParameter(rootParameter[7]));

    // [8] Environment Texture (DescriptorTable, SRV t1)
    rootParameter[8].ParameterType             = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    rootParameter[8].ShaderVisibility          = D3D12_SHADER_VISIBILITY_PIXEL;
    [[maybe_unused]] int32_t instEnvTexIdx     = static_cast<int32_t>(shaderInfo.pushBackRootParameter(rootParameter[8]));

    // [9] RaytracingScene (SRV t5)
    rootParameter[9].ParameterType             = D3D12_ROOT_PARAMETER_TYPE_SRV;
    rootParameter[9].ShaderVisibility          = D3D12_SHADER_VISIBILITY_PIXEL;
    rootParameter[9].Descriptor.ShaderRegister = 5; // t5
    rootParameter[9].Descriptor.RegisterSpace  = 0;
    [[maybe_unused]] int32_t instRaytracingIdx = static_cast<int32_t>(shaderInfo.pushBackRootParameter(rootParameter[9]));

    // [10] 描く物の列の開始位置と、テクスチャの番号 (Root Constants, b6)。ExecuteIndirect が描画ごとに書き換える
    rootParameter[10].ParameterType            = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
    rootParameter[10].ShaderVisibility         = D3D12_SHADER_VISIBILITY_ALL;
    rootParameter[10].Constants.ShaderRegister = 6; // b6
    rootParameter[10].Constants.RegisterSpace  = 0;
    rootParameter[10].Constants.Num32BitValues = 2;
    instancedOffsetBufferIndex_                = static_cast<int32_t>(shaderInfo.pushBackRootParameter(rootParameter[10]));

    // DescriptorRange 定義
    // Texture (t0, space1)。ヒープ全体を1つの配列として見せる
    D3D12_DESCRIPTOR_RANGE textureRange[1]            = {};
    textureRange[0].BaseShaderRegister                = 0;
    textureRange[0].RegisterSpace                     = 1;
    textureRange[0].NumDescriptors                    = UINT_MAX;
    textureRange[0].RangeType                         = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
    textureRange[0].OffsetInDescriptorsFromTableStart = D3D12_DESCRIPTOR_RANGE_OFFSET_APPEND;

    // Environment Texture (t1)
    D3D12_DESCRIPTOR_RANGE environmentTextureRange[1]            = {};
    environmentTextureRange[0].BaseShaderRegister                = 1;
    environmentTextureRange[0].NumDescriptors                    = 1;
    environmentTextureRange[0].RangeType                         = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
    environmentTextureRange[0].OffsetInDescriptorsFromTableStart = D3D12_DESCRIPTOR_RANGE_OFFSET_APPEND;

    // Light SRVs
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

    // DescriptorRange をルートパラメータに紐付け
    shaderInfo.SetDescriptorRange2Parameter(textureRange, 1, textureBufferIndex_);
    shaderInfo.SetDescriptorRange2Parameter(environmentTextureRange, 1, environmentTextureBufferIndex_);
    shaderInfo.SetDescriptorRange2Parameter(directionalLightRange, 1, directionalLightBufferIndex_);
    shaderInfo.SetDescriptorRange2Parameter(pointLightRange, 1, pointLightBufferIndex_);
    shaderInfo.SetDescriptorRange2Parameter(spotLightRange, 1, spotLightBufferIndex_);
#pragma endregion

    ///=================================================
    /// Sampler
    D3D12_STATIC_SAMPLER_DESC staticSampler = {};
    staticSampler.Filter                    = D3D12_FILTER_MIN_MAG_MIP_LINEAR;
    staticSampler.AddressU = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
    staticSampler.AddressV = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
    staticSampler.AddressW = D3D12_TEXTURE_ADDRESS_MODE_WRAP;
    staticSampler.ComparisonFunc   = D3D12_COMPARISON_FUNC_NEVER;
    staticSampler.MinLOD           = 0;
    staticSampler.MaxLOD           = D3D12_FLOAT32_MAX;
    staticSampler.ShaderRegister   = 0;
    staticSampler.ShaderVisibility = D3D12_SHADER_VISIBILITY_PIXEL;
    shaderInfo.pushBackSamplerDesc(staticSampler);

#pragma region "InputElement"
    D3D12_INPUT_ELEMENT_DESC inputElementDesc = {};
    inputElementDesc.SemanticName             = "POSITION";
    inputElementDesc.SemanticIndex            = 0;
    inputElementDesc.Format                   = DXGI_FORMAT_R32G32B32A32_FLOAT;
    inputElementDesc.AlignedByteOffset        = D3D12_APPEND_ALIGNED_ELEMENT;
    shaderInfo.pushBackInputElementDesc(inputElementDesc);

    inputElementDesc.SemanticName      = "TEXCOORD";
    inputElementDesc.SemanticIndex     = 0;
    inputElementDesc.Format            = DXGI_FORMAT_R32G32_FLOAT;
    inputElementDesc.AlignedByteOffset = D3D12_APPEND_ALIGNED_ELEMENT;
    shaderInfo.pushBackInputElementDesc(inputElementDesc);

    inputElementDesc.SemanticName      = "NORMAL";
    inputElementDesc.SemanticIndex     = 0;
    inputElementDesc.Format            = DXGI_FORMAT_R32G32B32_FLOAT;
    inputElementDesc.AlignedByteOffset = D3D12_APPEND_ALIGNED_ELEMENT;
    shaderInfo.pushBackInputElementDesc(inputElementDesc);

    inputElementDesc.SemanticName      = "COLOR";
    inputElementDesc.SemanticIndex     = 0;
    inputElementDesc.Format            = DXGI_FORMAT_R32G32B32A32_FLOAT;
    inputElementDesc.AlignedByteOffset = D3D12_APPEND_ALIGNED_ELEMENT;
    shaderInfo.pushBackInputElementDesc(inputElementDesc);
#pragma endregion

    ///=================================================
    /// BlendMode ごとの PSO を作成
    ///=================================================

    // カリングなし
    shaderInfo.changeCullMode(D3D12_CULL_MODE_NONE);
    for (size_t i = 0; i < kBlendNum; ++i) {
        if (instancedPsoByBlendMode_[0][i] != nullptr) {
            continue;
        }
        shaderInfo.blendMode_          = static_cast<BlendMode>(i);
        instancedPsoByBlendMode_[0][i] = shaderManager->CreatePso(kInstancedPsoKey + kBlendModeStr[i], shaderInfo, dxDevice->device_);
    }

    // カリングあり
    shaderInfo.changeCullMode(D3D12_CULL_MODE_BACK);
    for (size_t i = 0; i < kBlendNum; ++i) {
        if (instancedPsoByBlendMode_[1][i] != nullptr) {
            continue;
        }
        shaderInfo.blendMode_          = static_cast<BlendMode>(i);
        instancedPsoByBlendMode_[1][i] = shaderManager->CreatePso(kInstancedCullingPsoKey + kBlendModeStr[i], shaderInfo, dxDevice->device_);
    }
}
