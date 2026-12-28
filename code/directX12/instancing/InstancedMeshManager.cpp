#include "InstancedMeshManager.h"

#include "model/Impostor.h"
#include "profiler/CallCounter.h"

/// engine
#include "Engine.h"
#include "scene/Scene.h"
// directX12
#include "directX12/DxDevice.h"
// asset
#include "asset/AssetSystem.h"
#include "asset/TextureAsset.h"
// model
#include "model/ModelManager.h"
// logger
#include "logger/Logger.h"

using namespace OriGine;

//==============================================================================
// InstancedMeshManager - Internal Helpers
//==============================================================================

namespace {

/// <summary>
/// ModelNode を再帰走査し、meshGroup にマッチするサブメッシュと
/// そのローカル Transform を収集する.
/// CreateModelMeshRenderer と同じ走査ロジック.
/// </summary>
void CollectSubmeshes(
    ModelMeshData* _modelData,
    ModelNode* _node,
    std::vector<TextureColorMesh*>& _outSubmeshOrder,
    std::vector<EmbeddedTransform>& _outLocalTransforms) {

    auto meshItr = _modelData->meshGroup.find(_node->name);
    if (meshItr != _modelData->meshGroup.end()) {
        _outSubmeshOrder.push_back(&meshItr->second);
        _outLocalTransforms.push_back(_node->transform);
    }
    for (auto& child : _node->children) {
        CollectSubmeshes(_modelData, &child, _outSubmeshOrder, _outLocalTransforms);
    }
}

} // namespace

//==============================================================================
// InstancedMeshManager - Core Implementation
//==============================================================================

void InstancedMeshManager::Initialize() {}

void InstancedMeshManager::Finalize() {
    for (auto& [key, group] : modelGroups_) {
        for (auto& buffer : group.transformBuffers) {
            buffer.Finalize();
        }
        for (auto& buffer : group.materialBuffers) {
            buffer.Finalize();
        }
        group.instances.Clear();
    }
    modelGroups_.clear();

    // プリミティブテンプレートメッシュのクリーンアップ
    for (auto& [name, meshData] : primitiveTemplates_) {
        for (auto& [meshName, mesh] : meshData->meshGroup) {
            mesh.Finalize();
        }
    }
    primitiveTemplates_.clear();
    impostorQuad_.Finalize();
    impostorQuad_ = {};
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

InstanceHandle InstancedMeshManager::AddInstance(ModelMeshData* _modelData, const EntityHandle& _owner) {
    InstanceHandle handle;
    handle.group = _modelData;

    // グループが存在しなければ新規作成
    auto itr = modelGroups_.find(_modelData);
    if (itr == modelGroups_.end()) {
        InstancedModelGroup newGroup;
        newGroup.modelData = _modelData;
        BuildSubmeshOrder(newGroup);

        // submesh 毎に StructuredBuffer を作成
        auto device             = Engine::GetInstance()->GetDxDevice()->device_;
        uint32_t submeshCount   = static_cast<uint32_t>(newGroup.submeshOrder.size());

        newGroup.transformBuffers.resize(submeshCount);
        newGroup.materialBuffers.resize(submeshCount);
        for (uint32_t i = 0; i < submeshCount; ++i) {
            newGroup.transformBuffers[i].CreateBuffer(device, kDefaultInstanceCapacity);
            newGroup.materialBuffers[i].CreateBuffer(device, kDefaultInstanceCapacity);
        }

        itr = modelGroups_.emplace(_modelData, std::move(newGroup)).first;
    }

    auto& group = itr->second;

    // InstanceEntry を構築
    InstanceEntry entry;
    entry.owner = _owner;

    // デフォルトマテリアル・テクスチャで初期化
    const auto& defaultMaterials = ModelManager::GetInstance()->GetDefaultMaterials(_modelData);
    uint32_t submeshCount        = static_cast<uint32_t>(group.submeshOrder.size());
    entry.materials.resize(submeshCount);
    entry.textureIndices.resize(submeshCount);
    entry.localTransforms.resize(submeshCount);
    entry.customTextureHandles.resize(submeshCount, D3D12_GPU_DESCRIPTOR_HANDLE{0});

    for (uint32_t i = 0; i < submeshCount; ++i) {
        if (i < defaultMaterials.size()) {
            entry.materials[i]     = defaultMaterials[i].material.openData_;
            entry.textureIndices[i] = defaultMaterials[i].textureIndex;
        }
        // ローカル Transform はグループのデフォルトで初期化
        if (i < group.submeshLocalTransforms.size()) {
            entry.localTransforms[i] = group.submeshLocalTransforms[i];
        }
    }

    // DenseSlotMap に追加
    handle.id = group.instances.Insert(std::move(entry));

    return handle;
}

void InstancedMeshManager::RemoveInstance(const InstanceHandle& _handle) {
    if (!IsValid(_handle)) {
        LOG_WARN("InstancedMeshManager::RemoveInstance - Invalid handle.");
        return;
    }

    auto itr = modelGroups_.find(_handle.group);
    if (itr != modelGroups_.end()) {
        itr->second.instances.Erase(_handle.id);

        // グループが空になったらバッファを解放して削除
        if (itr->second.instances.Empty()) {
            for (auto& buffer : itr->second.transformBuffers) {
                buffer.Finalize();
            }
            for (auto& buffer : itr->second.materialBuffers) {
                buffer.Finalize();
            }
            modelGroups_.erase(itr);
        }
    }
}

InstanceEntry* InstancedMeshManager::FindInstance(const InstanceHandle& _handle, const ModelMeshData* _modelData, const EntityHandle& _owner) {
    if (_handle.group != _modelData || !_handle.IsValid()) {
        return nullptr;
    }
    auto itr = modelGroups_.find(_handle.group);
    if (itr == modelGroups_.end() || !itr->second.instances.IsValid(_handle.id)) {
        return nullptr;
    }
    InstanceEntry& entry = itr->second.instances.At(_handle.id);
    return entry.owner == _owner ? &entry : nullptr;
}

uint32_t InstancedMeshManager::CountInstances() const {
    size_t count = 0;
    for (const auto& [key, group] : modelGroups_) {
        count += group.instances.Size();
    }
    return static_cast<uint32_t>(count);
}

void InstancedMeshManager::RemoveInstancesExcept(const std::unordered_set<InstanceHandle>& _live) {
    std::vector<InstanceHandle> dead;
    for (auto& [key, group] : modelGroups_) {
        for (uint32_t i = 0; i < static_cast<uint32_t>(group.instances.Size()); ++i) {
            const InstanceHandle handle{key, group.instances.IdOf(i)};
            if (!_live.contains(handle)) {
                dead.push_back(handle);
            }
        }
    }
    for (const InstanceHandle& handle : dead) {
        RemoveInstance(handle);
    }
}

InstanceEntry& InstancedMeshManager::GetInstance(const InstanceHandle& _handle) {
    return modelGroups_.at(_handle.group).instances.At(_handle.id);
}

bool InstancedMeshManager::IsValid(const InstanceHandle& _handle) const {
    if (!_handle.IsValid()) {
        return false;
    }
    auto itr = modelGroups_.find(_handle.group);
    if (itr == modelGroups_.end()) {
        return false;
    }
    return itr->second.instances.IsValid(_handle.id);
}

bool InstancedMeshManager::IsEmpty() const {
    return modelGroups_.empty();
}

void InstancedMeshManager::UpdateBuffers(const Vec3f& _cameraPos) {
    if (modelGroups_.empty()) {
        return;
    }

    for (auto& [key, group] : modelGroups_) {
        if (group.instances.Empty()) {
            continue;
        }

        uint32_t instanceCount = static_cast<uint32_t>(group.instances.Size());
        uint32_t submeshCount  = static_cast<uint32_t>(group.submeshOrder.size());

        // このフレームに描くものだけを集める
        std::vector<uint32_t> drawn;
        for (uint32_t i = 0; i < instanceCount; ++i) {
            InstanceEntry& entry = group.instances.DataAt(i);
            if (entry.isDrawn) {
                drawn.push_back(i);
                entry.isDrawn = false;
            }
        }
        const uint32_t drawnCount = static_cast<uint32_t>(drawn.size());

        // 容量チェック
        EnsureCapacity(group, drawnCount);

        // テクスチャバッチ情報をリサイズ
        group.textureBatches.resize(submeshCount);

        // ソート用の一時データ
        struct InstanceSortEntry {
            uint32_t originalIndex;
            TextureColorMesh* mesh;
            D3D12_GPU_DESCRIPTOR_HANDLE textureHandle;
            BlendMode blendMode;
            bool isCulling;
        };

        auto* texAssetMgr = AssetSystem::GetInstance()->GetManager<TextureAsset>();

        for (uint32_t j = 0; j < submeshCount; ++j) {
            auto& transformBuffer = group.transformBuffers[j];
            auto& materialBuffer  = group.materialBuffers[j];

            transformBuffer.openData_.clear();
            materialBuffer.openData_.clear();
            transformBuffer.openData_.reserve(drawnCount);
            materialBuffer.openData_.reserve(drawnCount);

            // ソート用インデックスを構築
            std::vector<InstanceSortEntry> sortEntries;
            sortEntries.reserve(drawnCount);
            for (uint32_t i : drawn) {
                auto& entry = group.instances.DataAt(i);

                if (group.modelData->IsImpostor(entry.lod)) {
                    // モデル全体で板1枚なので、最初のサブメッシュの分だけ描く。板は常に正面を向くので裏面を気にしない
                    if (j == 0) {
                        sortEntries.push_back({i, GetImpostorQuad(), texAssetMgr->GetAsset(group.modelData->impostorTexture).srv.GetGpuHandle(), entry.blendMode, false});
                    }
                    continue;
                }

                // customTextureHandles があればそれを使用、なければ textureIndex から解決
                D3D12_GPU_DESCRIPTOR_HANDLE handle = {};
                if (j < entry.customTextureHandles.size() && entry.customTextureHandles[j].ptr != 0) {
                    handle = entry.customTextureHandles[j];
                } else {
                    size_t texIdx = (j < entry.textureIndices.size()) ? entry.textureIndices[j] : 0;
                    handle = texAssetMgr->GetAsset(texIdx).srv.GetGpuHandle();
                }
                sortEntries.push_back({i, group.modelData->GetLodMesh(entry.lod, j), handle, entry.blendMode, entry.isCulling});
            }

            // (カリング, ブレンドモード, テクスチャ, メッシュ) の順でソート
            std::sort(sortEntries.begin(), sortEntries.end(),
                [](const InstanceSortEntry& a, const InstanceSortEntry& b) {
                    if (a.isCulling != b.isCulling)     return a.isCulling > b.isCulling; // culling=true を先に
                    if (a.blendMode != b.blendMode)     return a.blendMode < b.blendMode;
                    if (a.textureHandle.ptr != b.textureHandle.ptr) return a.textureHandle.ptr < b.textureHandle.ptr;
                    return std::less<>{}(a.mesh, b.mesh);
                });

            // ソート順に Transform / Material を構築 & バッチを記録
            auto& batches = group.textureBatches[j];
            batches.clear();

            for (uint32_t sortIdx = 0; sortIdx < static_cast<uint32_t>(sortEntries.size()); ++sortIdx) {
                auto& sortEntry = sortEntries[sortIdx];
                auto& entry = group.instances.DataAt(sortEntry.originalIndex);

                EmbeddedTransform combined;
                Material mat = j < entry.materials.size() ? entry.materials[j] : Material{};
                if (group.modelData->IsImpostor(entry.lod)) {
                    int view          = 0;
                    combined.worldMat = Impostor::MakeBillboard(group.modelData->bounds, entry.world, _cameraPos, view);
                    mat.uvMat_        = Impostor::MakeCellUv(view);
                } else {
                    // インスタンス固有のローカル Transform に、持ち主のワールド行列を掛ける
                    combined = j < entry.localTransforms.size() ? entry.localTransforms[j] : group.submeshLocalTransforms[j];
                    combined.UpdateMatrix(&entry.world);
                    mat.UpdateUvMatrix();
                }
                transformBuffer.openData_.push_back(combined);
                materialBuffer.openData_.push_back(mat);

                // バッチの記録（カリング・ブレンドモード・テクスチャが同一のものをまとめる）
                bool sameBatch = !batches.empty()
                    && batches.back().mesh == sortEntry.mesh
                    && batches.back().textureHandle.ptr == sortEntry.textureHandle.ptr
                    && batches.back().blendMode == sortEntry.blendMode
                    && batches.back().isCulling == sortEntry.isCulling;

                if (sameBatch) {
                    batches.back().instanceCount++;
                } else {
                    TextureBatch batch;
                    batch.mesh          = sortEntry.mesh;
                    batch.textureHandle = sortEntry.textureHandle;
                    batch.startInstance = sortIdx;
                    batch.instanceCount = 1;
                    batch.blendMode     = sortEntry.blendMode;
                    batch.isCulling     = sortEntry.isCulling;
                    batches.push_back(batch);
                }
            }

            transformBuffer.ConvertToBuffer();
            materialBuffer.ConvertToBuffer();
        }
    }

    RebuildInstanceFlags();
}

void InstancedMeshManager::Render(
    const Microsoft::WRL::ComPtr<ID3D12GraphicsCommandList>& _cmdList,
    int32_t _transformBufferIndex,
    int32_t _materialBufferIndex,
    int32_t _textureBufferIndex,
    int32_t _offsetBufferIndex,
    BlendMode _blendMode,
    bool _isCulling) {

    if (modelGroups_.empty()) {
        return;
    }

    for (auto& [key, group] : modelGroups_) {
        if (group.instances.Empty()) {
            continue;
        }

        uint32_t submeshCount  = static_cast<uint32_t>(group.submeshOrder.size());

        for (uint32_t j = 0; j < submeshCount; ++j) {
            auto& batches = group.textureBatches[j];

            // このサブメッシュに一致するバッチがあるかチェック
            bool hasMatchingBatch = false;
            for (auto& batch : batches) {
                if (batch.blendMode == _blendMode && batch.isCulling == _isCulling) {
                    hasMatchingBatch = true;
                    break;
                }
            }
            if (!hasMatchingBatch) {
                continue;
            }

            // Transform StructuredBuffer セット
            group.transformBuffers[j].SetForRootParameter(_cmdList, _transformBufferIndex);

            // Material StructuredBuffer セット
            group.materialBuffers[j].SetForRootParameter(_cmdList, _materialBufferIndex);

            // 一致するバッチのみ描画
            for (auto& batch : batches) {
                if (batch.blendMode != _blendMode || batch.isCulling != _isCulling) {
                    continue;
                }

                // VB / IB セット
                _cmdList->IASetVertexBuffers(0, 1, &batch.mesh->GetVBView());
                _cmdList->IASetIndexBuffer(&batch.mesh->GetIBView());

                _cmdList->SetGraphicsRootDescriptorTable(_textureBufferIndex, batch.textureHandle);

                // SV_InstanceID は常に 0 から開始するため、オフセットをルート定数で渡す
                _cmdList->SetGraphicsRoot32BitConstant(_offsetBufferIndex, batch.startInstance, 0);

                PROFILE_COUNT_ADD("Render.Triangles", uint64_t(batch.mesh->GetIndexSize()) / 3 * batch.instanceCount);
                PROFILE_COUNT_ADD("Render.DrawnInstances", batch.instanceCount);
                PROFILE_COUNT("Render.DrawCalls");
                _cmdList->DrawIndexedInstanced(
                    static_cast<UINT>(batch.mesh->GetIndexSize()),
                    batch.instanceCount,
                    0, 0, 0);
            }
        }
    }
}

bool InstancedMeshManager::HasInstancesFor(BlendMode _blendMode, bool _isCulling) const {
    return hasInstanceFlags_[_isCulling ? 1 : 0][static_cast<size_t>(_blendMode)];
}

//==============================================================================
// InstancedMeshManager - Private Methods
//==============================================================================

void InstancedMeshManager::BuildSubmeshOrder(InstancedModelGroup& _group) {
    _group.submeshOrder.clear();
    _group.submeshLocalTransforms.clear();
    CollectSubmeshes(
        _group.modelData,
        &_group.modelData->rootNode,
        _group.submeshOrder,
        _group.submeshLocalTransforms);
}

void InstancedMeshManager::EnsureCapacity(InstancedModelGroup& _group, uint32_t _requiredCount) {
    if (_requiredCount == 0) {
        return;
    }

    auto device = Engine::GetInstance()->GetDxDevice()->device_;

    for (uint32_t j = 0; j < _group.transformBuffers.size(); ++j) {
        if (_requiredCount > _group.transformBuffers[j].Capacity()) {
            uint32_t newCapacity = _requiredCount * kGrowFactor;
            _group.transformBuffers[j].Resize(device, newCapacity);
            _group.materialBuffers[j].Resize(device, newCapacity);

            LOG_INFO(
                "InstancedMeshManager: Resized buffers for submesh [{}] to {} instances.",
                j, newCapacity);
        }
    }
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

void InstancedMeshManager::RebuildInstanceFlags() {
    for (auto& row : hasInstanceFlags_) {
        row.fill(false);
    }

    for (auto& [key, group] : modelGroups_) {
        for (auto& batches : group.textureBatches) {
            for (auto& batch : batches) {
                hasInstanceFlags_[batch.isCulling ? 1 : 0][static_cast<size_t>(batch.blendMode)] = true;
            }
        }
    }
}
