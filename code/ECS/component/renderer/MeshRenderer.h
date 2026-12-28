#pragma once
#include "component/IComponent.h"

/// stl
#include <memory>
// container
#include <unordered_map>
#include <vector>
// utility
#include <concepts>

/// engine
// assets
#include "model/Model.h"
// directX12Object
#include "directX12/buffer/SimpleConstantBuffer.h"
#include "directX12/mesh/Mesh.h"
#include "directX12/mesh/MeshHandle.h"
#include "directX12/raytracing/RaytracingMeshType.h"
#include "directX12/ShaderManager.h"

// module
#include "asset/AssetSystem.h"

/// ECS
// component
#include "component/material/Material.h"
#include "component/transform/TransformComponents.h"

namespace OriGine {

///< summary>
/// MeshRenderer
/// VertexType は Mesh.h で定義されている VertexType と同じものを指定する
///</summary>
template <typename MeshTenplate, typename VertexDataType>
concept IsDerivedMesh = std::derived_from<MeshTenplate, Mesh<VertexDataType>>;

/// <summary>
/// メッシュレンダラー基底クラス。
/// meshGroup_(shared_ptr&lt;vector&lt;MeshTemplate&gt;&gt;)としてCPU側の頂点/インデックスデータを保持しつつ、
/// 各Meshは内部でGPUリソースをMapしたまま保持している(Mesh側の実装)。
/// つまりCPU側の値を書き換えただけではGPUに反映されず、Mesh::TransferData()を明示的に呼んだ時点で初めて
/// Map済みのGPUメモリへコピーされる。shared_ptrで持つことで、コンストラクタで既存のメッシュ群を
/// そのまま(コピーせず)受け取って共有することもできる
/// </summary>
template <typename MeshTemplate, typename VertexDataType = MeshTemplate::VertexType>
    requires IsDerivedMesh<MeshTemplate, VertexDataType>
class MeshRenderer
    : public IComponent {
public:
    using VertexType = VertexDataType;
    using MeshType   = MeshTemplate;

    MeshRenderer() { meshGroup_ = std::make_shared<std::vector<MeshTemplate>>(); }
    MeshRenderer(const std::vector<MeshTemplate>& _meshGroup) {
        meshGroup_ = std::make_shared<std::vector<MeshTemplate>>(_meshGroup);
    }
    MeshRenderer(const std::shared_ptr<std::vector<MeshTemplate>>& _meshGroup) : meshGroup_(_meshGroup) {}

    ~MeshRenderer() {}

    /// <summary>
    /// 初期化処理(派生クラスで同名の非仮想メンバとして隠す想定の共通実装)
    /// </summary>
    /// <param name="_owner">このレンダラーを所有するエンティティ</param>
    void Initialize(Scene* /*_scene*/, const EntityHandle& _owner) {
        hostEntityHandle_ = _owner;
    }

    // 基底クラスでは編集UIを持たないため既定は何もしない(派生クラスが必要に応じて同名で隠す)
    void Edit(Scene* /*_scene*/, const EntityHandle& /*_owner*/, const std::string& /*_parentLabel*/) {}

    /// <summary>
    /// 終了処理。保持している全メッシュのGPUリソースを解放してからmeshGroup_自体を手放す
    /// </summary>
    void Finalize() {
        for (auto& mesh : *meshGroup_) {
            mesh.Finalize();
        }
        meshGroup_.reset();
    }

protected:
    EntityHandle hostEntityHandle_ = {}; // このレンダラーを所有するエンティティのハンドル

    BlendMode currentBlend_ = BlendMode::Alpha; // 描画時のブレンドモード

    bool isRender_  = true; // 描画を行うかどうか
    bool isCulling_ = true; // カリングを行うかどうか
    bool isVisible_ = true; // 今フレーム画面に入る可能性があるか(毎フレーム計算し直す。保存しない)

    std::shared_ptr<std::vector<MeshTemplate>> meshGroup_; // 描画対象のメッシュ群
    std::vector<RaytracingMeshType> meshRaytracingTypes_; // 各メッシュのレイトレーシング種別

public: // ↓ Accessor
    EntityHandle GetHostEntityHandle() const {
        return hostEntityHandle_;
    }

    //------------------------------ BlendMode ------------------------------//
    BlendMode GetCurrentBlend() const {
        return currentBlend_;
    }
    void SetBlendMode(BlendMode _blend) {
        currentBlend_ = _blend;
    }

    //------------------------------ isRender ------------------------------//
    bool IsRender() const {
        return isRender_;
    }
    void SetIsRender(bool _isRender) {
        isRender_ = _isRender;
    }
    //------------------------------ isCulling ------------------------------//
    bool IsCulling() const {
        return isCulling_;
    }
    void SetIsCulling(bool _isCulling) {
        isCulling_ = _isCulling;
    }

    //------------------------------ isVisible ------------------------------//
    /// <summary>今フレーム画面に入る可能性があるか(RenderCulling::UpdateVisibility が書く)</summary>
    bool IsVisible() const { return isVisible_; }
    void SetVisible(bool _isVisible) { isVisible_ = _isVisible; }

    //------------------------------ MeshGroup ------------------------------//
    int32_t GetMeshGroupSize() const {
        return static_cast<int32_t>(meshGroup_->size());
    }
    const std::shared_ptr<std::vector<MeshTemplate>>& GetMeshGroup() const {
        return meshGroup_;
    }

    RaytracingMeshType GetMeshRaytracingType(int32_t _meshIndex) const {
        if (_meshIndex < 0 || static_cast<size_t>(_meshIndex) >= meshRaytracingTypes_.size()) {
            return RaytracingMeshType::Auto;
        }
        return meshRaytracingTypes_[_meshIndex];
    }

    /// <summary>
    /// 特定のメッシュを識別するためのハンドルを取得。
    /// 持ち主の Entity(hostEntityHandle_)と meshGroup_ 内のインデックスの組で、「どの Entity の何番目のメッシュか」を表す
    /// (旧実装は自分自身の ComponentHandle を使っていたが廃止された)。
    /// 注意: 同じ Entity に複数種のレンダラ(ModelMeshRenderer と BoxRenderer など)が載ると、キーが衝突する。
    /// 1 Entity に載せるレンダラは1種類にすること(複数モデルは ModelMeshRenderer の型内配列で表せる)
    /// </summary>
    /// <param name="_meshIndex"></param>
    /// <returns></returns>
    MeshHandle GetMeshHandle(int32_t _meshIndex) const {
        MeshHandle handle{};
        handle.handle    = hostEntityHandle_;
        handle.meshIndex = static_cast<uint32_t>(_meshIndex);
        return handle;
    }
    /// <summary>
    /// メッシュグループ内のすべてのメッシュを識別するためのハンドルを取得
    /// </summary>
    /// <returns></returns>
    std::vector<MeshHandle> GetAllMeshHandles() const {
        std::vector<MeshHandle> handles;
        for (size_t i = 0; i < meshGroup_->size(); ++i) {
            MeshHandle handle{};
            handle.handle    = hostEntityHandle_;
            handle.meshIndex = static_cast<uint32_t>(i);
            handles.push_back(handle);
        }
        return handles;
    }

    void SetMeshGroup(const std::vector<MeshTemplate>& _meshGroup) {
        meshGroup_ = std::make_shared<std::vector<MeshTemplate>>(_meshGroup);
    }
    void PushBackMesh(const MeshTemplate& _mesh) {
        meshGroup_->push_back(_mesh);
    }
};

} // namespace OriGine
