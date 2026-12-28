#include "InstancedMeshManager.h"

/// stl
#include <algorithm>
#include <tuple>

/// engine
#define RESOURCE_DIRECTORY
#include "asset/TextureAsset.h"
#include "camera/Frustum.h"
#include "directX12/DxDevice.h"
#include "directX12/raytracing/RaytracingScene.h"
#include "directX12/ShaderManager.h"
#include "Engine.h"
#include "logger/Logger.h"
#include "model/Impostor.h"
#include "model/ModelManager.h"
#include "profiler/CallCounter.h"
#include "profiler/GpuTimer.h"

namespace OriGine {

namespace {

ID3D12Device8* GetDevice() { return Engine::GetInstance()->GetDxDevice()->device_.Get(); }

D3D12_RESOURCE_BARRIER Transition(ID3D12Resource* _resource, D3D12_RESOURCE_STATES _before, D3D12_RESOURCE_STATES _after) {
    D3D12_RESOURCE_BARRIER barrier{};
    barrier.Type                   = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    barrier.Transition.pResource   = _resource;
    barrier.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    barrier.Transition.StateBefore = _before;
    barrier.Transition.StateAfter  = _after;
    return barrier;
}

/// <summary>GPU だけが使うバッファを、足りなければ作り直す(中身は引き継がない)</summary>
void Grow(DxResource& _buffer, uint32_t& _capacity, uint32_t _count, size_t _stride) {
    if (_count <= _capacity) {
        return;
    }
    if (_buffer.IsValid()) {
        _buffer.Finalize();
    }
    _capacity = (std::max)(_count, _capacity * 2);
    _buffer.CreateUAVBuffer(GetDevice(), _capacity * _stride);
}

void Release(DxResource& _buffer) {
    if (_buffer.IsValid()) {
        _buffer.Finalize();
    }
}

void CreateReadback(DxResource& _buffer, size_t _bytes) {
    if (_buffer.IsValid() && _buffer.GetSizeInBytes() >= _bytes) {
        return;
    }
    Release(_buffer);
    _buffer.CreateUAVBuffer(GetDevice(), _bytes * 2, D3D12_RESOURCE_FLAG_NONE, D3D12_RESOURCE_STATE_COPY_DEST, D3D12_HEAP_TYPE_READBACK);
}

// Compute のルートパラメータ。t0〜t7、u0〜u5 の順に並べる
constexpr uint32_t kSrvCount = 8;
constexpr uint32_t kUavCount = 6;
constexpr uint32_t kFirstSrv = 1;
constexpr uint32_t kFirstUav = kFirstSrv + kSrvCount;

PipelineStateObj* CreateComputePso(const std::string& _name) {
    ShaderManager* shaderManager = ShaderManager::GetInstance();
    if (shaderManager->IsRegisteredPipelineStateObj(_name)) {
        return shaderManager->GetPipelineStateObj(_name);
    }
    shaderManager->LoadShader(_name, kShaderDirectory, L"cs_6_0");
    ShaderInfo info{};
    info.csKey             = _name;
    info.rootSignatureFlag = D3D12_ROOT_SIGNATURE_FLAG_NONE;
    D3D12_ROOT_PARAMETER parameter{};
    parameter.ShaderVisibility = D3D12_SHADER_VISIBILITY_ALL;
    parameter.ParameterType    = D3D12_ROOT_PARAMETER_TYPE_CBV;
    info.pushBackRootParameter(parameter);
    for (uint32_t i = 0; i < kSrvCount + kUavCount; ++i) {
        const bool isSrv                    = i < kSrvCount;
        parameter.ParameterType             = isSrv ? D3D12_ROOT_PARAMETER_TYPE_SRV : D3D12_ROOT_PARAMETER_TYPE_UAV;
        parameter.Descriptor.ShaderRegister = isSrv ? i : i - kSrvCount;
        info.pushBackRootParameter(parameter);
    }
    return shaderManager->CreatePso(_name, info, GetDevice());
}

} // namespace

void InstancedMeshManager::Initialize() {
    pipelines_.cull     = CreateComputePso("GpuCullingCull.CS");
    pipelines_.count    = CreateComputePso("GpuCullingCount.CS");
    pipelines_.scan     = CreateComputePso("GpuCullingScan.CS");
    pipelines_.emit     = CreateComputePso("GpuCullingEmit.CS");
    pipelines_.commands = CreateComputePso("GpuCullingCommands.CS");
    pipelines_.tlas     = CreateComputePso("GpuCullingTlas.CS");

    // 定数バッファは 256 バイト単位
    constants_.CreateBufferResource(GetDevice(), (sizeof(GpuDriven::Constants) + 255) & ~size_t(255));
    constants_.GetResource()->Map(0, nullptr, reinterpret_cast<void**>(&mappedConstants_));
}

void InstancedMeshManager::Finalize() {
    worlds_.Finalize();
    gpuInstances_.Finalize();
    gpuModels_.Finalize();
    parts_.Finalize();
    materials_.Finalize();
    candidates_.Finalize();
    gpuSlots_.Finalize();
    blases_.Finalize();
    commandTemplates_.Finalize();
    for (DxResource* buffer : {&states_, &blockMasks_, &blockStarts_, &drawItems_, &commands_, &constants_, &commandReadback_, &stateReadback_}) {
        Release(*buffer);
    }
    mappedConstants_ = nullptr;
    stateCapacity_ = blockCapacity_ = itemCapacity_ = slotCapacity_ = 0;
    readbackSlotCount_                                              = 0;
    commandSignatures_.clear();

    instances_.clear();
    syncedFrames_.clear();
    partData_.clear();
    freeInstances_.clear();
    models_.clear();
    modelIndices_.clear();
    modelBlases_.clear();
    slots_.clear();
    ranges_     = {};
    aliveCount_ = 0;
    litPartCount_ = 0;
    areBlasesRegistered_ = false;

    for (auto& [name, model] : primitiveTemplates_) {
        for (auto& [meshName, mesh] : model->meshGroup) {
            mesh.Finalize();
        }
    }
    primitiveTemplates_.clear();
    if (impostorQuad_.GetIndexSize() > 0) {
        impostorQuad_.Finalize();
        impostorQuad_ = {};
    }
}

void InstancedMeshManager::BeginFrame() {
    ++frame_;
#if ORIGINE_CALL_COUNTER_ENABLED
    if (readbackSlotCount_ == 0) {
        return;
    }
    // GPU が決めた数なので、完了を待った後(= 次のフレーム)に数える
    const GpuDriven::DrawCommand* commands = nullptr;
    const D3D12_RANGE read{0, sizeof(GpuDriven::DrawCommand) * readbackSlotCount_};
    if (SUCCEEDED(commandReadback_.GetResource()->Map(0, &read, const_cast<void**>(reinterpret_cast<const void**>(&commands))))) {
        uint64_t triangles = 0, drawn = 0, used = 0;
        for (uint32_t i = 0; i < readbackSlotCount_; ++i) {
            const D3D12_DRAW_INDEXED_ARGUMENTS& draw = commands[i].draw;
            triangles += uint64_t(draw.IndexCountPerInstance) / 3 * draw.InstanceCount;
            drawn += draw.InstanceCount;
            used += draw.InstanceCount > 0 ? 1 : 0;
        }
        const D3D12_RANGE written{0, 0};
        commandReadback_.GetResource()->Unmap(0, &written);
        PROFILE_COUNT_ADD("Render.Triangles", triangles);
        PROFILE_COUNT_ADD("Render.DrawnInstances", drawn);
        PROFILE_COUNT_ADD("Render.IndirectDraws", used);
    }
    readbackSlotCount_ = 0;
#endif
}

uint32_t InstancedMeshManager::FindOrAddModel(ModelMeshData* _model) {
    auto [itr, isNew] = modelIndices_.try_emplace(_model, static_cast<uint32_t>(models_.size()));
    if (isNew) {
        models_.push_back(_model);
        modelBlases_.push_back(blases_.Size());
        blases_.Resize(GetDevice(), blases_.Size() + static_cast<uint32_t>(_model->submeshes.size() * (_model->lods.size() + 1)));
        areBlasesRegistered_ = false; // 次の RecordCulling で全部登録し直す
    }
    return itr->second;
}

uint32_t InstancedMeshManager::Allocate(ModelMeshData* _model) {
    const uint32_t model     = FindOrAddModel(_model);
    const uint32_t partCount = static_cast<uint32_t>(_model->submeshes.size());
    ID3D12Device* device     = GetDevice();

    uint32_t index = 0;
    if (auto& free = freeInstances_[partCount]; !free.empty()) {
        index = free.back();
        free.pop_back();
    } else {
        index                    = static_cast<uint32_t>(instances_.size());
        const uint32_t firstPart = parts_.Size();
        instances_.emplace_back();
        instances_.back().firstPart = firstPart;
        instances_.back().partCount = partCount;
        syncedFrames_.push_back(0);
        partData_.resize(size_t(firstPart) + partCount);
        worlds_.Resize(device, index + 1);
        gpuInstances_.Resize(device, index + 1);
        parts_.Resize(device, firstPart + partCount);
        materials_.Resize(device, firstPart + partCount);
    }
    instances_[index].model = _model;
    ++aliveCount_;

    const auto& defaults      = ModelManager::GetInstance()->GetDefaultMaterials(_model);
    const uint32_t lodMeshes  = static_cast<uint32_t>(_model->lods.size()) + 1;
    for (uint32_t i = 0; i < partCount; ++i) {
        const uint32_t part = instances_[index].firstPart + i;
        GpuDriven::Part gpuPart;
        gpuPart.local    = _model->submeshes[i].local;
        gpuPart.instance = index;
        gpuPart.blas     = modelBlases_[model] + i * lodMeshes;
        parts_.Set(part, gpuPart);
        Material::ConstantBuffer material{};
        material = i < defaults.size() ? static_cast<const Material&>(defaults[i].material.openData_) : Material{};
        SetMaterial(part, material);
    }
    return index;
}

void InstancedMeshManager::RemoveUnsynced() {
    for (uint32_t i = 0; i < static_cast<uint32_t>(instances_.size()); ++i) {
        if (syncedFrames_[i] == frame_ || !instances_[i].model) {
            continue;
        }
        InstanceData& data      = instances_[i];
        data.model              = nullptr;
        data.owner              = {};
        GpuDriven::Instance gpu = gpuInstances_[i];
        gpu.flags               = 0; // 番号が使い回されるまで、GPU 側では「描かないもの」として残る
        gpuInstances_.Set(i, gpu);
        for (uint32_t part = data.firstPart; part < data.firstPart + data.partCount; ++part) {
            SetMaterial(part, {});
        }
        freeInstances_[data.partCount].push_back(i);
        --aliveCount_;
        isSlotsDirty_ = true;
    }
    if (IsEmpty()) {
        ranges_ = {};
    }
}

void InstancedMeshManager::UpdateModels() {
    gpuModels_.Resize(GetDevice(), static_cast<uint32_t>(models_.size()));
    for (uint32_t i = 0; i < static_cast<uint32_t>(models_.size()); ++i) {
        const ModelMeshData& model = *models_[i];
        GpuDriven::Model gpu;
        gpu.switchCount = static_cast<uint32_t>((std::min)(model.lodSwitchSizes.size(), size_t(GpuDriven::kMaxLodSwitches)));
        std::copy_n(model.lodSwitchSizes.begin(), gpu.switchCount, gpu.switchSizes);
        gpu.lodMeshCount = static_cast<uint32_t>(model.lods.size()) + 1;
        gpu.impostorLod  = model.hasImpostor ? gpu.lodMeshCount : GpuDriven::kInvalid;
        if (std::memcmp(&gpu, &gpuModels_[i], sizeof(gpu)) != 0) {
            gpuModels_.Set(i, gpu);
        }
    }
}

void InstancedMeshManager::RebuildSlots() {
    isSlotsDirty_     = false;
    auto* textures    = AssetSystem::GetInstance()->GetManager<TextureAsset>();
    auto textureOf    = [&](size_t _asset) { return textures->GetAsset(_asset).srv.GetGpuHandle(); };
    using Key         = std::tuple<bool, BlendMode, UINT64, TextureColorMesh*>;

    struct Entry {
        GpuDriven::Candidate candidate;
        uint32_t slot;
    };
    std::vector<Entry> entries;
    entries.reserve(size_t(parts_.Size()) * 4);
    std::vector<SlotData> found;
    std::map<Key, uint32_t> indices;

    // 同じ設定の物は続けて並ぶことが多いので、段ごとに直前の答えを覚えて検索を省く
    struct Recent {
        Key key;
        uint32_t slot = GpuDriven::kInvalid;
    };
    std::array<Recent, GpuDriven::kMaxLodSwitches + 2> recent{};
    auto add = [&](uint32_t _part, uint32_t _lod, TextureColorMesh* _mesh, size_t _asset, D3D12_GPU_DESCRIPTOR_HANDLE _texture, BlendMode _blend, bool _isCulling) {
        const Key key{_isCulling, _blend, _texture.ptr, _mesh};
        Recent& last = recent[(std::min)(size_t(_lod), recent.size() - 1)];
        if (last.slot == GpuDriven::kInvalid || last.key != key) {
            auto [itr, isNew] = indices.try_emplace(key, static_cast<uint32_t>(found.size()));
            if (isNew) {
                SlotData slot;
                slot.mesh         = _mesh;
                slot.textureIndex = _asset;
                slot.texture      = _texture;
                slot.blendMode    = _blend;
                slot.isCulling    = _isCulling;
                found.push_back(slot);
            }
            last = {key, itr->second};
        }
        ++found[last.slot].candidateCount;
        entries.push_back({{_part, parts_[_part].instance, _lod}, last.slot});
    };

    for (const InstanceData& data : instances_) {
        if (!data.model) {
            continue;
        }
        const uint32_t lodMeshes = static_cast<uint32_t>(data.model->lods.size()) + 1;
        for (uint32_t j = 0; j < data.partCount; ++j) {
            const PartData& part  = partData_[data.firstPart + j];
            const bool isCustom   = part.customTexture.ptr != 0;
            const auto texture    = isCustom ? part.customTexture : textureOf(part.textureIndex);
            for (uint32_t lod = 0; lod < lodMeshes; ++lod) {
                add(data.firstPart + j, lod, data.model->GetLodMesh(lod, j), isCustom ? kNoAsset : part.textureIndex, texture, data.blendMode, data.isCulling);
            }
        }
        // モデル全体で板1枚なので、最初のメッシュの分だけ。板は常に正面を向くので裏面を気にしない
        if (data.model->hasImpostor && data.partCount > 0) {
            add(data.firstPart, lodMeshes, GetImpostorQuad(), data.model->impostorTexture, textureOf(data.model->impostorTexture), data.blendMode, false);
        }
    }

    // 同じ PSO で描くものを隣り合わせ、1回の ExecuteIndirect にまとめる
    slots_.clear();
    ranges_ = {};
    std::vector<uint32_t> newIndices(found.size());
    for (const auto& [key, index] : indices) {
        newIndices[index] = static_cast<uint32_t>(slots_.size());
        SlotRange& range  = ranges_[found[index].isCulling ? 1 : 0][static_cast<size_t>(found[index].blendMode)];
        range.first       = range.count == 0 ? newIndices[index] : range.first;
        ++range.count;
        slots_.push_back(found[index]);
    }

    uint32_t blockCount = 0;
    for (SlotData& slot : slots_) {
        slot.firstBlock = blockCount;
        blockCount += (slot.candidateCount + GpuDriven::kBlockSize - 1) / GpuDriven::kBlockSize;
    }
    ID3D12Device* device = GetDevice();
    candidates_.Resize(device, blockCount * GpuDriven::kBlockSize);
    std::vector<uint32_t> cursors(slots_.size());
    for (size_t i = 0; i < slots_.size(); ++i) {
        cursors[i] = slots_[i].firstBlock * GpuDriven::kBlockSize;
    }
    // 番号順に置くので、描画の中の並びは毎フレーム同じになる
    for (const Entry& entry : entries) {
        candidates_.Set(cursors[newIndices[entry.slot]]++, entry.candidate);
    }
    for (size_t i = 0; i < slots_.size(); ++i) {
        const uint32_t end = i + 1 < slots_.size() ? slots_[i + 1].firstBlock : blockCount;
        for (uint32_t at = cursors[i]; at < end * GpuDriven::kBlockSize; ++at) {
            candidates_.Set(at, {});
        }
    }

    auto* heap                 = Engine::GetInstance()->GetSrvHeap()->GetHeap().Get();
    const UINT64 heapStart     = heap->GetGPUDescriptorHandleForHeapStart().ptr;
    const UINT descriptorSize  = device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    gpuSlots_.Resize(device, static_cast<uint32_t>(slots_.size()));
    commandTemplates_.Resize(device, static_cast<uint32_t>(slots_.size()));
    for (uint32_t i = 0; i < static_cast<uint32_t>(slots_.size()); ++i) {
        const SlotData& slot = slots_[i];
        gpuSlots_.Set(i, {slot.firstBlock, (slot.candidateCount + GpuDriven::kBlockSize - 1) / GpuDriven::kBlockSize});
        GpuDriven::DrawCommand command{};
        command.vertexBuffer               = slot.mesh->GetVBView();
        command.indexBuffer                = slot.mesh->GetIBView();
        command.textureIndex               = static_cast<uint32_t>((slot.texture.ptr - heapStart) / descriptorSize);
        command.draw.IndexCountPerInstance = static_cast<UINT>(slot.mesh->GetIndexSize());
        commandTemplates_.Set(i, command);
    }
}

void InstancedMeshManager::RegisterBlases(ID3D12GraphicsCommandList6* _commandList, RaytracingScene* _raytracingScene) {
    for (size_t m = 0; m < models_.size(); ++m) {
        const ModelMeshData& model = *models_[m];
        const uint32_t lodMeshes   = static_cast<uint32_t>(model.lods.size()) + 1;
        for (uint32_t j = 0; j < static_cast<uint32_t>(model.submeshes.size()); ++j) {
            for (uint32_t lod = 0; lod < lodMeshes; ++lod) {
                ID3D12Resource* blas = _raytracingScene->GetOrCreateSharedBlas(GetDevice(), _commandList, *model.GetLodMesh(lod, j));
                blases_.Set(modelBlases_[m] + j * lodMeshes + lod, blas->GetGPUVirtualAddress());
            }
        }
    }
}

void InstancedMeshManager::EnsureWorkBuffers() {
    const uint32_t blockCount = candidates_.Size() / GpuDriven::kBlockSize;
    // 作り直すと LOD の段が 0 に戻る。境目の上にいた物が1度だけ細かい段に戻ることがあるが、絵が壊れることはない
    Grow(states_, stateCapacity_, worlds_.Size(), sizeof(uint32_t));
    if (blockCount + 1 > blockCapacity_) {
        uint32_t maskCapacity = blockCapacity_;
        Grow(blockMasks_, maskCapacity, blockCount + 1, sizeof(uint32_t) * GpuDriven::kBlockWords);
        Grow(blockStarts_, blockCapacity_, blockCount + 1, sizeof(uint32_t));
    }
    Grow(drawItems_, itemCapacity_, parts_.Size(), sizeof(GpuDriven::DrawItem));
    Grow(commands_, slotCapacity_, static_cast<uint32_t>(slots_.size()), sizeof(GpuDriven::DrawCommand));
}

void InstancedMeshManager::Dispatch(ID3D12GraphicsCommandList* _commandList, PipelineStateObj* _pso, uint32_t _groups) {
    _commandList->SetComputeRootSignature(_pso->rootSignature.Get());
    _commandList->SetPipelineState(_pso->pipelineState.Get());
    _commandList->SetComputeRootConstantBufferView(0, constants_.GetResource()->GetGPUVirtualAddress());
    const D3D12_GPU_VIRTUAL_ADDRESS inputs[kSrvCount] = {
        worlds_.GetAddress(), gpuInstances_.GetAddress(), gpuModels_.GetAddress(), parts_.GetAddress(),
        materials_.GetAddress(), candidates_.GetAddress(), gpuSlots_.GetAddress(), blases_.GetAddress()};
    for (uint32_t i = 0; i < kSrvCount; ++i) {
        _commandList->SetComputeRootShaderResourceView(kFirstSrv + i, inputs[i]);
    }
    const DxResource* outputs[] = {&states_, &blockMasks_, &blockStarts_, &drawItems_, &commands_};
    for (uint32_t i = 0; i < static_cast<uint32_t>(std::size(outputs)); ++i) {
        _commandList->SetComputeRootUnorderedAccessView(kFirstUav + i, outputs[i]->GetResource()->GetGPUVirtualAddress());
    }
    if (_groups > 0) {
        _commandList->Dispatch(_groups, 1, 1);
        // 次の計算は必ずこの結果を読むので、毎回待つ
        D3D12_RESOURCE_BARRIER barrier{};
        barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV;
        _commandList->ResourceBarrier(1, &barrier);
    }
}

void InstancedMeshManager::RecordCulling(ID3D12GraphicsCommandList6* _commandList, const Frustum& _frustum, bool _isCullingEnabled, RaytracingScene* _raytracingScene) {
    if (IsEmpty()) {
        return;
    }
    // テクスチャの読み直しで置き場所が変わったら、描画の引数も作り直す
    auto* textures = AssetSystem::GetInstance()->GetManager<TextureAsset>();
    for (const SlotData& slot : slots_) {
        isSlotsDirty_ |= slot.textureIndex != kNoAsset && textures->GetAsset(slot.textureIndex).srv.GetGpuHandle().ptr != slot.texture.ptr;
    }
    if (isSlotsDirty_) {
        RebuildSlots();
    }
    UpdateModels();
    EnsureWorkBuffers();
    if (_raytracingScene && !areBlasesRegistered_) {
        RegisterBlases(_commandList, _raytracingScene);
        areBlasesRegistered_ = true;
    }

    const uint32_t slotCount  = static_cast<uint32_t>(slots_.size());
    const uint32_t blockCount = candidates_.Size() / GpuDriven::kBlockSize;
    GpuDriven::Constants constants{};
    for (int i = 0; i < 6; ++i) {
        const Vec4f plane = _frustum.GetPlane(i);
        std::copy_n(plane.v, 4, constants.planes[i]);
    }
    constants.cameraPos       = _frustum.GetCameraPos();
    constants.projectionScale = _frustum.GetProjectionScale();
    constants.instanceCount   = worlds_.Size();
    constants.partCount       = parts_.Size();
    constants.blockCount      = blockCount;
    constants.slotCount       = slotCount;
    constants.cullingEnabled  = _isCullingEnabled ? 1 : 0;
    std::memcpy(mappedConstants_, &constants, sizeof(constants));

    // 変わった所だけを送る。COMMON からコピー先への遷移は D3D12 が暗黙に行う
    std::vector<D3D12_RESOURCE_BARRIER> barriers;
    uint64_t uploadedBytes = 0;
    auto upload            = [&](auto& _buffer, D3D12_RESOURCE_STATES _after) {
        if (_buffer.RecordUpload(_commandList)) {
            barriers.push_back(Transition(_buffer.GetResource(), D3D12_RESOURCE_STATE_COPY_DEST, _after));
        }
        uploadedBytes += _buffer.TakeUploadedBytes();
    };
    constexpr D3D12_RESOURCE_STATES kRead = D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;
    upload(worlds_, kRead);
    upload(gpuInstances_, kRead);
    upload(gpuModels_, kRead);
    upload(parts_, kRead);
    upload(materials_, kRead | D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
    upload(candidates_, kRead);
    upload(gpuSlots_, kRead);
    upload(blases_, kRead);
    upload(commandTemplates_, D3D12_RESOURCE_STATE_COPY_SOURCE);
    PROFILE_COUNT_ADD("Render.UploadBytes", uploadedBytes);
    if (!barriers.empty()) {
        _commandList->ResourceBarrier(static_cast<UINT>(barriers.size()), barriers.data());
    }
    _commandList->CopyBufferRegion(commands_.GetResource().Get(), 0, commandTemplates_.GetResource(), 0, sizeof(GpuDriven::DrawCommand) * UINT64(slotCount));
    D3D12_RESOURCE_BARRIER barrier = Transition(commands_.GetResource().Get(), D3D12_RESOURCE_STATE_COPY_DEST, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
    _commandList->ResourceBarrier(1, &barrier);

    Dispatch(_commandList, pipelines_.cull, (worlds_.Size() + 63) / 64);
    Dispatch(_commandList, pipelines_.count, blockCount);
    Dispatch(_commandList, pipelines_.scan, 1);
    Dispatch(_commandList, pipelines_.emit, blockCount);
    Dispatch(_commandList, pipelines_.commands, (slotCount + 63) / 64);

    const D3D12_RESOURCE_BARRIER toDraw[] = {
        Transition(commands_.GetResource().Get(), D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_INDIRECT_ARGUMENT | D3D12_RESOURCE_STATE_COPY_SOURCE),
        Transition(drawItems_.GetResource().Get(), D3D12_RESOURCE_STATE_UNORDERED_ACCESS, kRead)};
    _commandList->ResourceBarrier(static_cast<UINT>(std::size(toDraw)), toDraw);

#if ORIGINE_CALL_COUNTER_ENABLED
    const size_t commandBytes = sizeof(GpuDriven::DrawCommand) * slotCount;
    CreateReadback(commandReadback_, commandBytes);
    _commandList->CopyBufferRegion(commandReadback_.GetResource().Get(), 0, commands_.GetResource().Get(), 0, commandBytes);
    readbackSlotCount_ = slotCount;
#endif
    if (readBackStates) {
        const size_t stateBytes = sizeof(uint32_t) * worlds_.Size();
        CreateReadback(stateReadback_, stateBytes);
        barrier = Transition(states_.GetResource().Get(), D3D12_RESOURCE_STATE_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_COPY_SOURCE);
        _commandList->ResourceBarrier(1, &barrier);
        _commandList->CopyBufferRegion(stateReadback_.GetResource().Get(), 0, states_.GetResource().Get(), 0, stateBytes);
        barrier = Transition(states_.GetResource().Get(), D3D12_RESOURCE_STATE_COPY_SOURCE, D3D12_RESOURCE_STATE_UNORDERED_ACCESS);
        _commandList->ResourceBarrier(1, &barrier);
    }
}

void InstancedMeshManager::RecordTlasInstances(ID3D12GraphicsCommandList* _commandList, D3D12_GPU_VIRTUAL_ADDRESS _target) {
    // 描画用に状態を移した commands_ と drawItems_ は、この計算では触らない
    Dispatch(_commandList, pipelines_.tlas, 0);
    _commandList->SetComputeRootUnorderedAccessView(kFirstUav + 5, _target);
    _commandList->Dispatch((parts_.Size() + 63) / 64, 1, 1);
}

uint32_t InstancedMeshManager::GetState(const InstanceHandle& _handle) const {
    if (!_handle.IsValid() || !stateReadback_.IsValid() || sizeof(uint32_t) * (size_t(_handle.id) + 1) > stateReadback_.GetSizeInBytes()) {
        return 0;
    }
    const uint32_t* states = nullptr;
    uint32_t state         = 0;
    if (SUCCEEDED(stateReadback_.GetResource()->Map(0, nullptr, const_cast<void**>(reinterpret_cast<const void**>(&states))))) {
        state = states[_handle.id];
        const D3D12_RANGE written{0, 0};
        stateReadback_.GetResource()->Unmap(0, &written);
    }
    return state;
}

ID3D12CommandSignature* InstancedMeshManager::GetCommandSignature(ID3D12RootSignature* _rootSignature, int32_t _constantsIndex) {
    auto& signature = commandSignatures_[_rootSignature];
    if (!signature) {
        D3D12_INDIRECT_ARGUMENT_DESC arguments[4]{};
        arguments[0].Type                             = D3D12_INDIRECT_ARGUMENT_TYPE_VERTEX_BUFFER_VIEW;
        arguments[1].Type                             = D3D12_INDIRECT_ARGUMENT_TYPE_INDEX_BUFFER_VIEW;
        arguments[2].Type                             = D3D12_INDIRECT_ARGUMENT_TYPE_CONSTANT;
        arguments[2].Constant.RootParameterIndex      = static_cast<UINT>(_constantsIndex);
        arguments[2].Constant.Num32BitValuesToSet     = 2;
        arguments[3].Type                             = D3D12_INDIRECT_ARGUMENT_TYPE_DRAW_INDEXED;
        D3D12_COMMAND_SIGNATURE_DESC desc{};
        desc.ByteStride       = sizeof(GpuDriven::DrawCommand);
        desc.NumArgumentDescs = static_cast<UINT>(std::size(arguments));
        desc.pArgumentDescs   = arguments;
        const HRESULT hr      = GetDevice()->CreateCommandSignature(&desc, _rootSignature, IID_PPV_ARGS(&signature));
        if (FAILED(hr)) {
            LOG_ERROR("InstancedMeshManager: failed to create the command signature. HRESULT : {:#x}", static_cast<uint32_t>(hr));
        }
    }
    return signature.Get();
}

void InstancedMeshManager::Render(ID3D12GraphicsCommandList* _commandList, const PipelineStateObj& _pso, int32_t _itemIndex, int32_t _materialIndex, int32_t _constantsIndex, BlendMode _blendMode, bool _isCulling) {
    const SlotRange& range = ranges_[_isCulling ? 1 : 0][static_cast<size_t>(_blendMode)];
    ID3D12CommandSignature* signature = GetCommandSignature(_pso.rootSignature.Get(), _constantsIndex);
    if (range.count == 0 || !signature) {
        return;
    }
    _commandList->SetGraphicsRootShaderResourceView(_itemIndex, drawItems_.GetResource()->GetGPUVirtualAddress());
    _commandList->SetGraphicsRootShaderResourceView(_materialIndex, materials_.GetAddress());
    PROFILE_COUNT("Render.DrawCalls");
    _commandList->ExecuteIndirect(signature, range.count, commands_.GetResource().Get(), sizeof(GpuDriven::DrawCommand) * UINT64(range.first), nullptr, 0);
}

TextureColorMesh* InstancedMeshManager::GetImpostorQuad() {
    if (impostorQuad_.GetIndexSize() == 0) {
        impostorQuad_.Initialize(4, 6);
        for (int i = 0; i < 4; ++i) {
            const float x = i % 2 == 0 ? -1.f : 1.f;
            const float y = i < 2 ? 1.f : -1.f;
            impostorQuad_.vertexes_[i] = {Vec4f(x, y, 0.f, 1.f), Vec2f((x + 1.f) * 0.5f, (1.f - y) * 0.5f), Vec3f(0.f, 0.f, 1.f)};
        }
        impostorQuad_.indexes_ = {0, 1, 2, 2, 1, 3};
        impostorQuad_.TransferData();
    }
    return &impostorQuad_;
}

ModelMeshData* InstancedMeshManager::GetOrCreatePrimitiveTemplate(
    const std::string& _typeName,
    std::function<void(TextureColorMesh*)> _meshCreator) {

    auto itr = primitiveTemplates_.find(_typeName);
    if (itr != primitiveTemplates_.end()) {
        return itr->second.get();
    }

    // 新規テンプレート作成
    auto meshData = std::make_unique<ModelMeshData>();

    // ルートノードにメッシュを1つ配置
    meshData->rootNode.name = _typeName;
    auto& mesh = meshData->meshGroup[_typeName];
    _meshCreator(&mesh);

    // ルートノードの Transform はデフォルト（単位）
    meshData->rootNode.transform = EmbeddedTransform();
    meshData->PrepareForRendering();

    auto* ptr = meshData.get();
    primitiveTemplates_.emplace(_typeName, std::move(meshData));

    LOG_INFO("InstancedMeshManager: Created primitive template '{}'.", _typeName);
    return ptr;
}

} // namespace OriGine
