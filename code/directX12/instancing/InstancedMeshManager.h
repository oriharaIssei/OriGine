#pragma once

/// stl
#include <array>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

/// engine
#include "directX12/BlendMode.h"
#include "directX12/instancing/InstanceHandle.h"
#include "directX12/instancing/MirroredBuffer.h"
#include "directX12/PipelineStateObj.h"

/// ECS
#include "component/material/Material.h"
#include "component/transform/EmbeddedTransform.h"
#include "entity/EntityHandle.h"
#include "entity/EntityRef.h"

/// model
#include "model/Model.h"

namespace OriGine {

class Frustum;
class RaytracingScene;

/// <summary>シェーダと共有する型。resource/Shader/GpuCulling.hlsli と対で、並びを変えるときは両方直す</summary>
namespace GpuDriven {

inline constexpr uint32_t kBlockSize      = 256;
inline constexpr uint32_t kBlockWords     = 8;
inline constexpr uint32_t kInvalid        = 0xFFFFFFFFu;
inline constexpr uint32_t kMaxLodSwitches = 7;
inline constexpr uint32_t kStateVisible   = 0x80000000u;
inline constexpr uint32_t kFlagEnabled    = 1;
inline constexpr uint32_t kFlagNeverCull  = 2;

struct Instance {
    Vec3f center;
    float radius       = -1.f;
    uint32_t model     = 0;
    uint32_t flags     = 0;
    uint32_t maxLod    = 0;
    uint32_t padding   = 0;
};
struct Model {
    float switchSizes[kMaxLodSwitches] = {};
    uint32_t switchCount               = 0;
    uint32_t impostorLod               = kInvalid;
    uint32_t lodMeshCount              = 1;
    uint32_t padding[2]                = {};
};
struct Part {
    Matrix4x4 local;
    uint32_t instance   = 0;
    uint32_t blas       = 0;
    uint32_t padding[2] = {};
};
struct Candidate {
    uint32_t part     = kInvalid;
    uint32_t instance = 0;
    uint32_t lod      = 0;
};
struct Slot {
    uint32_t firstBlock = 0;
    uint32_t blockCount = 0;
};
struct DrawItem {
    Matrix4x4 world;
    uint32_t material;
    int32_t cell;
};
struct DrawCommand {
    D3D12_VERTEX_BUFFER_VIEW vertexBuffer;
    D3D12_INDEX_BUFFER_VIEW indexBuffer;
    uint32_t start;
    uint32_t textureIndex;
    D3D12_DRAW_INDEXED_ARGUMENTS draw;
    uint32_t padding;
};
struct Constants {
    float planes[6][4];
    Vec3f cameraPos;
    float projectionScale;
    uint32_t instanceCount;
    uint32_t partCount;
    uint32_t blockCount;
    uint32_t slotCount;
    uint32_t cullingEnabled;
};
static_assert(sizeof(Instance) == 32 && sizeof(Model) == 48 && sizeof(Part) == 80 && sizeof(DrawItem) == 72 && sizeof(DrawCommand) == 64);
static_assert(sizeof(OriGine::Material::ConstantBuffer) == 116);

} // namespace GpuDriven

/// <summary>
/// 同じモデルをまとめて描く(インスタンス描画)。1体ごとの情報を GPU に置いたままにし、
/// カリング・LOD の選択・描画の引数作りを Compute シェーダで行い、ExecuteIndirect で描く。
/// CPU は「変わったものを送る」だけなので、動かない物はコストがほぼ 0 になる
/// </summary>
/// <remarks>
/// 1フレームの流れ: SyncUnchanged(全員、並列可)→ 答えが false のものだけ SyncChanged(1スレッド)→ RecordCulling → Render
/// </remarks>
class InstancedMeshManager {
public:
    /// <summary>1体の中のメッシュ1つについて、レンダラーの今の設定</summary>
    struct PartSource {
        const Material* material       = nullptr; // 無ければモデル既定のまま
        size_t textureIndex            = 0;
        const EmbeddedTransform* local = nullptr; // 無ければモデルのノードの変換
    };
    /// <summary>1体について、レンダラーの今の設定</summary>
    struct Source {
        EntityRef owner;
        ModelMeshData* model   = nullptr;
        const Matrix4x4* world = nullptr; // 無ければ単位行列で、カリングもしない
        BlendMode blendMode    = BlendMode::Alpha;
        bool isCulling         = true;
        bool isEnabled         = true;
    };

    InstancedMeshManager()  = default;
    ~InstancedMeshManager() = default;

    void Initialize();
    void Finalize();

    /// <summary>フレームの始まり。前のフレームに GPU が描いた数を CallCounter へ足す</summary>
    void BeginFrame();

    /// <summary>
    /// 描画のまとめ方が変わらない範囲の変化(位置・色など)だけを写す。別々の Entity なら複数スレッドから呼んでよい。
    /// 初めての Entity や、テクスチャ・ブレンドが変わったときは何もせず false を返す
    /// </summary>
    /// <param name="_partOf">メッシュの番号を受け取り PartSource を返す</param>
    template <typename PartOf>
    bool SyncUnchanged(const InstanceHandle& _handle, const Source& _source, PartOf&& _partOf);

    /// <summary>まとめ方が変わる変化も含めて写す。必要なら番号を割り当て、それを返す。1スレッドで呼ぶこと</summary>
    template <typename PartOf>
    InstanceHandle SyncChanged(const InstanceHandle& _handle, const Source& _source, PartOf&& _partOf);

    /// <summary>このフレームに写されなかったもの(消えた、描き方が変わった)を外す。全員を写した後に呼ぶ</summary>
    void RemoveUnsynced();

    bool Owns(const InstanceHandle& _handle, EntityRef _owner) const {
        return _handle.group && _handle.id < instances_.size() && instances_[_handle.id].owner == _owner && instances_[_handle.id].model == _handle.group;
    }
    /// <summary>この番号が使われているか(持ち主までは確かめない)</summary>
    bool IsUsed(const InstanceHandle& _handle) const { return _handle.group && _handle.id < instances_.size() && instances_[_handle.id].model == _handle.group; }
    bool IsEmpty() const { return aliveCount_ == 0; }

    /// <summary>変わった所の転送と、カリングの計算を積む。描画の前に1回呼ぶ</summary>
    /// <param name="_raytracingScene">影を落とす形を登録する先。無ければ nullptr</param>
    void RecordCulling(ID3D12GraphicsCommandList6* _commandList, const Frustum& _frustum, bool _isCullingEnabled, RaytracingScene* _raytracingScene);

    /// <summary>
    /// TLAS に入れるインスタンスの数。使っていない番号も(影を落とさない形で)含む。
    /// 影を落とす物が1つも無ければ 0(5 万体分の構築は GPU で 3 ms 以上かかるので、無駄に作らない)
    /// </summary>
    uint32_t GetTlasInstanceCount() const { return litPartCount_.load(std::memory_order_relaxed) > 0 ? parts_.Size() : 0; }
    /// <summary>TLAS のインスタンスを書く計算を積む。_target は UAV として書ける状態であること</summary>
    void RecordTlasInstances(ID3D12GraphicsCommandList* _commandList, D3D12_GPU_VIRTUAL_ADDRESS _target);

    bool HasInstancesFor(BlendMode _blendMode, bool _isCulling) const { return ranges_[_isCulling ? 1 : 0][static_cast<size_t>(_blendMode)].count > 0; }

    /// <summary>該当する設定の物を、全部まとめて1回の ExecuteIndirect で描く</summary>
    void Render(ID3D12GraphicsCommandList* _commandList, const PipelineStateObj& _pso, int32_t _itemIndex, int32_t _materialIndex, int32_t _constantsIndex, BlendMode _blendMode, bool _isCulling);

    /// <summary>同じ型・同じ形のプリミティブで共有するメッシュ。_key が初めての時だけ _meshCreator で作る</summary>
    // ponytail: 作った形は Finalize まで解放しない。増えるのは形の種類ぶん(エディタは編集の確定ごとに1つ)。
    // 大きさを毎フレーム変える使い方をするなら、参照数を持って models_ / blases_ の番号ごと回収する
    ModelMeshData* GetOrCreatePrimitiveTemplate(const std::string& _key, std::function<void(TextureColorMesh*)> _meshCreator);

    /// <summary>GPU が決めた状態(見えるか・LOD)を CPU へ読み戻すか。GPU の結果をテストで確かめるためのもの</summary>
    static inline bool readBackStates = false;
    /// <summary>読み戻した状態。上位1ビットが見えるか、残りが LOD。描画の完了後に呼ぶ</summary>
    uint32_t GetState(const InstanceHandle& _handle) const;

private:
    struct InstanceData {
        EntityRef owner;
        ModelMeshData* model = nullptr; // 使っていない番号なら nullptr
        uint32_t firstPart   = 0;
        uint32_t partCount   = 0;
        BlendMode blendMode  = BlendMode::Alpha;
        bool isCulling       = true;
    };
    /// <summary>前回写したときの材料。これと同じなら、行列やバッファの作り直しを省く</summary>
    struct PartData {
        size_t textureIndex                       = 0;
        D3D12_GPU_DESCRIPTOR_HANDLE customTexture = {};
        UVTransform uv;
        Vec3f localScale;
        Quaternion localRotate;
        Vec3f localTranslate;
    };
    struct SlotData {
        TextureColorMesh* mesh = nullptr;
        size_t textureIndex    = kNoAsset; // 差し替えテクスチャなら kNoAsset
        D3D12_GPU_DESCRIPTOR_HANDLE texture = {};
        BlendMode blendMode    = BlendMode::Alpha;
        bool isCulling         = true;
        uint32_t candidateCount = 0;
        uint32_t firstBlock     = 0;
    };
    struct SlotRange {
        uint32_t first = 0;
        uint32_t count = 0;
    };
    static constexpr size_t kNoAsset = static_cast<size_t>(-1);

    static D3D12_GPU_DESCRIPTOR_HANDLE CustomTextureOf(const Material* _material) {
        return _material && _material->hasCustomTexture() ? _material->GetCustomTexture()->srv_.GetGpuHandle() : D3D12_GPU_DESCRIPTOR_HANDLE{0};
    }
    /// <summary>設定を写す。まとめ方が変わる変化を見つけたら false(_canRestructure なら、それも写して true)</summary>
    template <typename PartOf>
    bool Write(uint32_t _index, const Source& _source, PartOf&& _partOf, bool _isNew, bool _canRestructure);
    /// <summary>materials_ を書き、ライティングが有効な部品の数を合わせる。違う部品なら複数スレッドから呼んでよい</summary>
    void SetMaterial(uint32_t _part, const Material::ConstantBuffer& _material) {
        litPartCount_.fetch_add((_material.enableLighting ? 1 : 0) - (materials_[_part].enableLighting ? 1 : 0), std::memory_order_relaxed);
        materials_.Set(_part, _material);
    }
    uint32_t Allocate(ModelMeshData* _model);
    uint32_t FindOrAddModel(ModelMeshData* _model);
    /// <summary>描画のまとめ方(slots_ と candidates_)を作り直す</summary>
    void RebuildSlots();
    void RegisterBlases(ID3D12GraphicsCommandList6* _commandList, RaytracingScene* _raytracingScene);
    void UpdateModels();
    void EnsureWorkBuffers();
    void Dispatch(ID3D12GraphicsCommandList* _commandList, PipelineStateObj* _pso, uint32_t _groups);
    TextureColorMesh* GetImpostorQuad();
    ID3D12CommandSignature* GetCommandSignature(ID3D12RootSignature* _rootSignature, int32_t _constantsIndex);

    std::vector<InstanceData> instances_;
    std::vector<uint32_t> syncedFrames_; // 最後に写されたフレーム。instances_ と別なのは、毎フレーム全員分を走査するため
    std::vector<PartData> partData_;
    std::unordered_map<uint32_t, std::vector<uint32_t>> freeInstances_; // メッシュの数 → 空いた番号(部品の並びごと使い回す)
    uint32_t aliveCount_ = 0;
    std::atomic<int32_t> litPartCount_ = 0;
    uint32_t frame_      = 0;
    bool isSlotsDirty_   = false;

    std::vector<ModelMeshData*> models_;
    std::unordered_map<ModelMeshData*, uint32_t> modelIndices_;
    std::vector<uint32_t> modelBlases_; // モデル → gBlases の先頭
    bool areBlasesRegistered_ = false;

    std::vector<SlotData> slots_;
    std::array<std::array<SlotRange, kBlendNum>, 2> ranges_{};

    MirroredBuffer<Matrix4x4> worlds_;
    MirroredBuffer<GpuDriven::Instance> gpuInstances_;
    MirroredBuffer<GpuDriven::Model> gpuModels_;
    MirroredBuffer<GpuDriven::Part> parts_;
    MirroredBuffer<Material::ConstantBuffer> materials_;
    MirroredBuffer<GpuDriven::Candidate> candidates_;
    MirroredBuffer<GpuDriven::Slot> gpuSlots_;
    MirroredBuffer<D3D12_GPU_VIRTUAL_ADDRESS> blases_;
    MirroredBuffer<GpuDriven::DrawCommand> commandTemplates_;

    // GPU だけが読み書きするもの
    DxResource states_;
    DxResource blockMasks_;
    DxResource blockStarts_;
    DxResource drawItems_;
    DxResource commands_;
    uint32_t stateCapacity_ = 0;
    uint32_t blockCapacity_ = 0;
    uint32_t itemCapacity_  = 0;
    uint32_t slotCapacity_  = 0;

    DxResource constants_;
    GpuDriven::Constants* mappedConstants_ = nullptr;
    DxResource commandReadback_;
    uint32_t readbackSlotCount_ = 0;
    DxResource stateReadback_;

    struct Pipelines {
        PipelineStateObj* cull     = nullptr;
        PipelineStateObj* count    = nullptr;
        PipelineStateObj* scan     = nullptr;
        PipelineStateObj* emit     = nullptr;
        PipelineStateObj* commands = nullptr;
        PipelineStateObj* tlas     = nullptr;
    } pipelines_;
    std::unordered_map<ID3D12RootSignature*, Microsoft::WRL::ComPtr<ID3D12CommandSignature>> commandSignatures_;

    std::unordered_map<std::string, std::unique_ptr<ModelMeshData>> primitiveTemplates_;
    TextureColorMesh impostorQuad_;
};

template <typename PartOf>
bool InstancedMeshManager::Write(uint32_t _index, const Source& _source, PartOf&& _partOf, bool _isNew, bool _canRestructure) {
    const InstanceData& data = instances_[_index];
    const Matrix4x4 world    = _source.world ? *_source.world : MakeMatrix4x4::Identity();
    if (_isNew || std::memcmp(&worlds_[_index], &world, sizeof(Matrix4x4)) != 0) {
        worlds_.Set(_index, world);
    }

    GpuDriven::Instance gpu = gpuInstances_[_index];
    gpu.flags               = (_source.isEnabled ? GpuDriven::kFlagEnabled : 0) | (_source.world ? 0 : GpuDriven::kFlagNeverCull);
    if (_isNew) {
        gpu.model  = modelIndices_.at(data.model);
        gpu.center = data.model->bounds.center;
        gpu.radius = data.model->bounds.radius;
    }
    gpu.maxLod = GpuDriven::kInvalid;

    for (uint32_t i = 0; i < data.partCount; ++i) {
        const uint32_t part     = data.firstPart + i;
        PartData& previous      = partData_[part];
        const PartSource source = _partOf(i);

        const D3D12_GPU_DESCRIPTOR_HANDLE customTexture = CustomTextureOf(source.material);
        if (previous.textureIndex != source.textureIndex || previous.customTexture.ptr != customTexture.ptr) {
            if (!_canRestructure) {
                return false; // ここまでに写した分は正しい値なので、戻さなくてよい
            }
            previous.textureIndex  = source.textureIndex;
            previous.customTexture = customTexture;
        }
        if (previous.customTexture.ptr != 0) {
            // 板の絵には差し替え後のテクスチャが入っていないので、一番粗いメッシュで止める
            gpu.maxLod = static_cast<uint32_t>(data.model->lods.size());
        }

        // Material の並びは CPU 用なので、GPU 用の形にしてから比べる。UV 行列だけは作るのが重いので、元の値が同じなら使い回す
        if (source.material) {
            const UVTransform& uv = source.material->uvTransform_;
            Material::ConstantBuffer buffer = materials_[part];
            const bool isUvSame = !_isNew && uv.scale_ == previous.uv.scale_ && uv.rotate_ == previous.uv.rotate_ && uv.translate_ == previous.uv.translate_;
            if (!isUvSame) {
                previous.uv        = uv;
                buffer.uvTransform = MakeMatrix4x4::Affine({uv.scale_, 1.f}, Vec3f(0.f, 0.f, uv.rotate_), {uv.translate_, 0.f});
            }
            buffer.color                  = source.material->color_;
            buffer.enableLighting         = static_cast<uint32_t>(source.material->enableLighting_);
            buffer.shininess              = source.material->shininess_;
            buffer.specularColor          = source.material->specularColor_;
            buffer.environmentCoefficient = source.material->environmentCoefficient_;
            if (_isNew || std::memcmp(&buffer, &materials_[part], sizeof(buffer)) != 0) {
                SetMaterial(part, buffer);
            }
        }

        // 部品ごとの変換は、プリミティブだけがレンダラー側に持つ
        if (source.local) {
            const EmbeddedTransform& local = *source.local;
            if (_isNew || std::memcmp(&local.scale, &previous.localScale, sizeof(Vec3f)) != 0 || std::memcmp(&local.rotate, &previous.localRotate, sizeof(Quaternion)) != 0
                || std::memcmp(&local.translate, &previous.localTranslate, sizeof(Vec3f)) != 0) {
                previous.localScale     = local.scale;
                previous.localRotate    = local.rotate;
                previous.localTranslate = local.translate;
                GpuDriven::Part gpuPart = parts_[part];
                gpuPart.local           = MakeMatrix4x4::Affine(local.scale, local.rotate, local.translate);
                parts_.Set(part, gpuPart);
                const BoundingSphere bounds = data.model->bounds.Transformed(gpuPart.local);
                gpu.center                  = bounds.center;
                gpu.radius                  = bounds.radius;
            }
        }
    }
    if (_isNew || std::memcmp(&gpu, &gpuInstances_[_index], sizeof(gpu)) != 0) {
        gpuInstances_.Set(_index, gpu);
    }
    syncedFrames_[_index] = frame_;
    return true;
}

template <typename PartOf>
bool InstancedMeshManager::SyncUnchanged(const InstanceHandle& _handle, const Source& _source, PartOf&& _partOf) {
    if (_handle.group != _source.model || !Owns(_handle, _source.owner)) {
        return false;
    }
    const InstanceData& data = instances_[_handle.id];
    if (data.blendMode != _source.blendMode || data.isCulling != _source.isCulling) {
        return false;
    }
    return Write(_handle.id, _source, _partOf, false, false);
}

template <typename PartOf>
InstanceHandle InstancedMeshManager::SyncChanged(const InstanceHandle& _handle, const Source& _source, PartOf&& _partOf) {
    const bool isNew     = _handle.group != _source.model || !Owns(_handle, _source.owner);
    const uint32_t index = isNew ? Allocate(_source.model) : _handle.id;
    InstanceData& data   = instances_[index];
    data.owner           = _source.owner;
    data.blendMode       = _source.blendMode;
    data.isCulling       = _source.isCulling;
    Write(index, _source, _partOf, isNew, true);
    isSlotsDirty_ = true;
    InstanceHandle handle;
    handle.group = _source.model;
    handle.id    = index;
    return handle;
}

} // namespace OriGine
