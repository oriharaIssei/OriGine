#include "RaytracingScene.h"

/// engine
#include "scene/Scene.h"

/// ECS
// component
#include "component/animation/SkinningAnimationComponent.h"
#include "component/renderer/ModelMeshRenderer.h"

using namespace OriGine;

/// <summary>
/// 初期化。BLASマップを空にし、TLASを初期化する。
/// </summary>
void RaytracingScene::Initialize() {
    if (!blasMap_.empty()) {
        blasMap_.clear();
    }
    tlas_.Initialize();
}

/// <summary>
/// 終了処理。全メッシュ分のBLASとTLASを解放する。
/// </summary>
void RaytracingScene::Finalize() {
    if (!blasMap_.empty()) {
        for (auto& [meshHandle, blas] : blasMap_) {
            blas.Finalize();
        }
        blasMap_.clear();
    }
    for (auto& [buffer, shared] : sharedBlasMap_) {
        shared.blas.Finalize();
    }
    sharedBlasMap_.clear();
    tlas_.Finalize();
}

/// <summary>
/// BLAS (Bottom Level Acceleration Structure) を更新する。
/// </summary>
/// <remarks>
/// BLASはメッシュ単体（頂点・インデックスバッファ）が持つ三角形群の空間構造で、メッシュ1つにつき1つ持つ。
/// 同じメッシュを使い回すインスタンスが複数あっても、頂点データそのものが変化しない限りBLASは共有できるため、
/// 頂点が動かないものは頂点バッファ単位(sharedBlasMap_)、動くものはメッシュハンドル単位(blasMap_)でキャッシュする。
/// スキニングアニメーション等で頂点位置が変化するメッシュ(isDynamic)は毎フレームUpdateが必要になる。
/// </remarks>
void RaytracingScene::UpdateBlases(
    ID3D12Device8* _device,
    ID3D12GraphicsCommandList6* _commandList,
    std::vector<RaytracingMeshEntry>& _entries) {
    auto create = [&](BottomLevelAccelerationStructure& _blas, const RaytracingMeshEntry& _entry) {
        _blas.CreateResource(
            _device,
            _commandList,
            _entry.mesh->GetVertexBuffer().GetResource()->GetGPUVirtualAddress(),
            _entry.mesh->GetVertexSize(),
            _entry.mesh->GetIndexBuffer().GetResource()->GetGPUVirtualAddress(),
            _entry.mesh->GetIndexSize(),
            _entry.isDynamic);
    };

    // 同じモデルは続けて並ぶことが多いので、直前の結果を使い回して検索を省く
    ID3D12Resource* previousBuffer = nullptr;
    ID3D12Resource* previousBlas   = nullptr;
    for (auto& entry : _entries) {
        if (entry.isDynamic) {
            auto [it, isNew] = blasMap_.try_emplace(entry.meshHandle);
            if (isNew) {
                create(it->second, entry);
            } else {
                it->second.Update(_commandList);
            }
            entry.blas = it->second.GetResultResource().GetResource().Get();
            continue;
        }

        const auto& buffer = entry.mesh->GetVertexBuffer().GetResource();
        if (buffer.Get() != previousBuffer) {
            auto [it, isNew] = sharedBlasMap_.try_emplace(buffer.Get());
            if (isNew) {
                it->second.vertexBuffer = buffer;
                create(it->second.blas, entry);
            }
            previousBuffer = buffer.Get();
            previousBlas   = it->second.blas.GetResultResource().GetResource().Get();
        }
        entry.blas = previousBlas;
    }
}

/// <summary>
/// TLAS (Top Level Acceleration Structure) を更新する。
/// </summary>
/// <remarks>
/// TLASは「どのBLAS(メッシュ)を、どのワールド変換行列で、シーン上のどこに配置するか」をまとめた
/// シーン全体で1つの構造体で、各BLASへの参照とインスタンスごとの変換行列を保持する。
/// レイトレーシングはこのTLASを起点にBLAS階層をたどって交差判定を行うため、
/// オブジェクトの位置やBLASの中身が変わるたびに再構築・更新する必要がある。
/// 初回のみCreateResource(フル構築)し、以降は差分更新(Update)で済ませることでコストを抑える。
/// </remarks>
void RaytracingScene::UpdateTlas(ID3D12Device8* _device, ID3D12GraphicsCommandList6* _commandList, const std::vector<RayTracingInstance>& _instances) {
    if (_instances.empty()) {
        // 前のフレームの TLAS を残すと、もう居ない物の影が落ち続ける
        if (tlasIsCreated_) {
            tlas_.Finalize();
            tlasIsCreated_ = false;
        }
        return;
    }

    if (!tlasIsCreated_) {
        tlas_.CreateResource(_device, _commandList, _instances, true);
        tlasIsCreated_ = true;
    } else {
        tlas_.Update(_device, _commandList, _instances);
    }
}

/// <summary>
/// TLASが未構築なら「シーンが空」とみなす。
/// </summary>
bool OriGine::RaytracingScene::IsEmpty() const {
    return !tlasIsCreated_;
}

/// <summary>
/// 指定したエンティティのメッシュをBLASの動的更新対象として扱うべきか判定する。
/// </summary>
bool OriGine::MeshIsDynamic(Scene* _scene, const EntityHandle& _entityHandle, RaytracingMeshType _type, bool _isModelMesh) {
    if (_type == RaytracingMeshType::Dynamic) {
        return true;
    }
    if (_type == RaytracingMeshType::Static) {
        return false;
    }
    // Auto 判定
    if (_isModelMesh) {
        auto* modelComp = _scene->GetComponent<ModelMeshRenderer>(_entityHandle);
        if (modelComp) {
            // スキニングアニメーションを持つモデルは毎フレーム頂点位置が変化するため動的として扱う
            auto* skinningComp = _scene->GetComponent<SkinningAnimationComponent>(_entityHandle);
            if (skinningComp) {
                return true;
            }
        }
    }

    return false;
}
