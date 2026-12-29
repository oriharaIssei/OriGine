#pragma once

/// stl
#include <functional>
#include <unordered_map>

/// engine
// directX12
#include "directX12/raytracing/BottomLevelAccelerationStructure.h"
#include "directX12/raytracing/TopLevelAccelerationStructure.h"

/// ECS
// component
#include "entity/EntityHandle.h"
#include "component/renderer/MeshRenderer.h"

namespace OriGine {

/// engine
class Scene;

/// <summary>
/// レイトレーシング用メッシュエントリ
/// </summary>
struct RaytracingMeshEntry {
    MeshHandle meshHandle; // 対応するメッシュのハンドル
    TextureColorMesh* mesh; // 頂点・インデックスバッファを持つメッシュ本体へのポインタ
    bool isDynamic     = false; // 毎フレームBLASを更新する必要があるか
    Matrix4x4 worldMat = MakeMatrix4x4::Identity(); // インスタンスのワールド変換行列
    ID3D12Resource* blas = nullptr; // UpdateBlases が書く
};

/// <summary>
/// レイトレーシングで使用するシーン情報(BLAS,TLASなど)の管理クラス
/// </summary>
class RaytracingScene {
public:
    RaytracingScene()  = default;
    ~RaytracingScene() = default;

    /// <summary>
    /// 初期化
    /// </summary>
    void Initialize();

    /// <summary>
    /// 終了処理
    /// </summary>
    void Finalize();

    /// <summary>
    /// BLAS更新
    /// </summary>
    /// <param name="_device">デバイス</param>
    /// <param name="_commandList">コマンドリスト</param>
    /// <param name="_entries">メッシュエントリ</param>
    void UpdateBlases(
        ID3D12Device8* _device,
        ID3D12GraphicsCommandList6* _commandList,
        std::vector<RaytracingMeshEntry>& _entries);

    /// <summary>
    /// TLAS更新
    /// </summary>
    /// <param name="_device">デバイス</param>
    /// <param name="_commandList">コマンドリスト</param>
    /// <param name="_instances">インスタンスデータ</param>
    void UpdateTlas(
        ID3D12Device8* _device,
        ID3D12GraphicsCommandList6* _commandList,
        const std::vector<RayTracingInstance>& _instances,
        uint32_t _gpuCount = 0,
        const std::function<void(D3D12_GPU_VIRTUAL_ADDRESS)>& _recordGpuInstances = {});

    /// <summary>頂点が動かないメッシュの BLAS を返す。無ければ構築を積んでから返す</summary>
    ID3D12Resource* GetOrCreateSharedBlas(ID3D12Device8* _device, ID3D12GraphicsCommandList6* _commandList, TextureColorMesh& _mesh);

    /// <summary>
    /// シーンが空かどうか
    /// </summary>
    /// <returns>空ならtrue</returns>
    bool IsEmpty() const;

private:
    /// <summary>頂点が動くメッシュの BLAS。Entity ごとに形が違うので、持ち主ごとに持つ</summary>
    std::unordered_map<MeshHandle, BottomLevelAccelerationStructure> blasMap_;

    /// <summary>
    /// 頂点が動かないメッシュの BLAS。同じ頂点バッファを使うものは、何体いても1つで済む(位置は TLAS 側が持つ)。
    /// バッファを掴んでおくのは、解放された番地に別のメッシュが入ったとき、古い形を返さないため
    /// </summary>
    struct SharedBlas {
        Microsoft::WRL::ComPtr<ID3D12Resource> vertexBuffer;
        BottomLevelAccelerationStructure blas;
    };
    std::unordered_map<ID3D12Resource*, SharedBlas> sharedBlasMap_;
    TopLevelAccelerationStructure tlas_; // TLAS (tlasはシーンで1つ)
    bool tlasIsCreated_ = false; // TLASが一度でも構築済みかどうか

public:
    /// <summary>
    /// TLASリソースの取得
    /// </summary>
    /// <returns>リソース</returns>
    ID3D12Resource* GetTlasResource() {
        return tlas_.GetResource();
    }
};

/// <summary>
/// 指定したエンティティのメッシュが動的かどうかを判定する.
/// </summary>
/// <param name="_entityHandle"></param>
/// <param name="_type"></param>
/// <param name="_isModelMesh"></param>
/// <returns></returns>
bool MeshIsDynamic(Scene* _scene, const EntityHandle& _entityHandle, RaytracingMeshType _type, bool _isModelMesh = false);

}
