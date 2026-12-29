#pragma once

#include "MeshRenderer.h"

/// engine
// asset
#include "asset/TextureAsset.h"
// instancing
#include "directX12/instancing/InstanceHandle.h"

namespace OriGine {

/// 前方宣言
struct ModelMeshData;

///< summary>
/// モデルのメッシュ描画コンポーネント。
/// 1つのモデルが複数メッシュ(パーツ)に分かれることを前提に、meshGroup_の各要素に対して
/// Transform用定数バッファ(meshTransformBuff_)とMaterial用定数バッファ(meshMaterialBuff_)を
/// 1対1で持つ(インデックスを揃えて管理する)。
///
/// 1 Entity につき ModelMeshRenderer は1個なので、「1つの Entity に複数のモデルを載せる」ことは
/// 型の内側の配列(models_)で表す。meshGroup_ は全モデルのメッシュを models_ の順に連結した1本の列で、
/// 各モデルが占める範囲は ModelSlot の meshOffset/meshCount で引く。
/// メッシュ i の Material は「子 Entity の Material コンポーネント」で、その子の EntityHandle を
/// meshMaterialBuff_[i].first に持つ(Material は 1 Entity 1個なので、メッシュごとに子 Entity を作る)。
/// modelData_は同一モデルを使う他のインスタンスと比較するためのキーで、
/// これが一致するインスタンス同士はGPUインスタンシング描画にまとめられる対象になる
/// (モデルを2つ以上持つときは「同一モデル」が定まらないので nullptr にして個別描画にする)
///</summary>
class ModelMeshRenderer
    : public MeshRenderer<TextureColorMesh, TextureColorVertexData> {
    friend void to_json(nlohmann::json& _j, const ModelMeshRenderer& _comp);
    friend void from_json(const nlohmann::json& _j, ModelMeshRenderer& _comp);

public:
    ModelMeshRenderer() {}
    ModelMeshRenderer(const std::vector<TextureColorMesh>& _meshGroup);
    ModelMeshRenderer(const std::shared_ptr<std::vector<TextureColorMesh>>& _meshGroup);

    ~ModelMeshRenderer() {}

    /// <summary>
    /// 型内配列の1要素: 読み込むモデルファイルと、meshGroup_ のうちそのモデルが占める範囲。
    /// 範囲(meshOffset/meshCount)は保存しない。LoadModelMeshes がファイルから組み直す
    /// </summary>
    struct ModelSlot {
        std::string directory = ""; // 読み込むモデルファイルが置かれているディレクトリ
        std::string fileName  = ""; // 読み込むモデルファイル名
        uint32_t meshOffset   = 0; // meshGroup_ 内でこのモデルの先頭メッシュが置かれた位置
        uint32_t meshCount    = 0; // このモデルが占めるメッシュ数
    };
    ///< summary>
    /// 初期化
    ///</summary>
    void Initialize(OriGine::Scene* _scene, const EntityHandle& _owner);

    /// <summary>
    /// エディタ上でモデルファイル・Transform・Material・テクスチャを編集するGUIを描画する
    /// </summary>
    void Edit(Scene* _scene, const EntityHandle& _entity, const std::string& _parentLabel);

    void Finalize() {
        for (auto& mesh : *meshGroup_) {
            mesh.Finalize();
        }
        meshGroup_.reset();

        for (auto& transformBuff : meshTransformBuff_) {
            transformBuff.Finalize();
        }
    }

    /// <summary>
    /// models_ の全モデルを読み込み、meshGroup_ を作り直す(読み込み完了までブロックする)。
    /// 既存の meshGroup_ の中身は捨てる。バッファ類(Transform/Material)は作り直さないので、続けて Initialize 系を呼ぶこと
    /// </summary>
    void LoadModelMeshes();

    /// メッシュ数に合わせてTransform用定数バッファを作成する
    void InitializeTransformBuffer();
    /// メッシュ数に合わせてMaterial用定数バッファを作成する(既存のMaterialハンドルは維持)
    void InitializeMaterialBuffer();
    /// メッシュ数に合わせてMaterial用定数バッファを作成し、Materialハンドルを無効値にリセットする
    void InitializeMaterialBufferWithMaterialIndex();
    void ResizeTransformBuffer2MeshGroupSize() {
        meshTransformBuff_.resize(meshGroup_->size());
    }
    void ResizeMaterialBuffer2MeshGroupSize() {
        meshMaterialBuff_.resize(meshGroup_->size());
        meshTextureNumbers_.resize(meshGroup_->size(), 0);
        textureFilePath_.resize(meshGroup_->size(), "");
    }

private:
    std::vector<ModelSlot> models_; // 読み込むモデルの配列(型内配列。通常は1要素)

    std::vector<IConstantBuffer<EmbeddedTransform>> meshTransformBuff_; // メッシュごとのTransform用定数バッファ
    // first = material handle, second = constantBuffer
    std::vector<std::pair<EntityHandle, SimpleConstantBuffer<Material>>> meshMaterialBuff_;

    /// <summary>FindMaterial の前回の答え。UUID の検索は毎フレーム全メッシュ分だと重いので、世代付き参照で引き直す</summary>
    struct MaterialRef {
        const Scene* scene = nullptr; // 参照の番号はシーンごとに振られるので、別のシーンでは使えない
        EntityHandle handle;
        EntityRef ref;
    };
    mutable std::vector<MaterialRef> materialRefs_;

    std::vector<std::string> textureFilePath_ = {}; // メッシュごとのテクスチャファイルパス
    std::vector<size_t> meshTextureNumbers_; // メッシュごとの読み込み済みテクスチャインデックス

    /// <summary>共有モデルデータへのポインタ（インスタンシング判定キー）</summary>
    ModelMeshData* modelData_ = nullptr;
    /// <summary>インスタンシング描画用ハンドル</summary>
    InstanceHandle instanceHandle_;
    /// <summary>true のとき常に個別描画を使用する</summary>
    bool forceNonInstanced_ = false;
    uint32_t lod_ = 0; // 今フレームの LOD の段(RenderCulling::UpdateVisibility が書く。保存しない)

public:
    //------------------------------ Models ------------------------------//
    int32_t GetModelCount() const {
        return static_cast<int32_t>(models_.size());
    }
    const std::vector<ModelSlot>& GetModels() const {
        return models_;
    }
    /// <summary>モデルを末尾に足す(読み込みはしない。反映は LoadModelMeshes + Initialize 系)</summary>
    void AddModel(const std::string& _directory, const std::string& _fileName) {
        models_.push_back(ModelSlot{_directory, _fileName, 0, 0});
    }
    /// <summary>モデルを1つだけにする(読み込みはしない)</summary>
    void SetSingleModel(const std::string& _directory, const std::string& _fileName) {
        models_.clear();
        AddModel(_directory, _fileName);
    }
    /// <summary>
    /// モデル _modelIndex の meshGroup_ 内での範囲 [first, first + second) を返す。
    /// 範囲外の添字は「モデル 0」として扱う(保存データの添字が壊れていても描画側が落ちないように)。モデルが無ければ {0, 0}
    /// </summary>
    std::pair<uint32_t, uint32_t> GetModelMeshRange(int32_t _modelIndex) const {
        if (models_.empty()) {
            return {0, 0};
        }
        const size_t index = (_modelIndex >= 0 && static_cast<size_t>(_modelIndex) < models_.size()) ? static_cast<size_t>(_modelIndex) : 0;
        return {models_[index].meshOffset, models_[index].meshCount};
    }
    /// <summary>モデル _modelIndex のスロット(範囲外は「モデル 0」。モデルが無ければ nullptr)</summary>
    const ModelSlot* GetModelSlot(int32_t _modelIndex) const {
        if (models_.empty()) {
            return nullptr;
        }
        return &models_[(_modelIndex >= 0 && static_cast<size_t>(_modelIndex) < models_.size()) ? static_cast<size_t>(_modelIndex) : 0];
    }

    //------------------------------ Transform ------------------------------//
    const EmbeddedTransform& GetTransform(int32_t _meshIndex = 0) const {
        return meshTransformBuff_[_meshIndex].openData_;
    }
    EmbeddedTransform& GetTransformRef(int32_t _meshIndex = 0) {
        return meshTransformBuff_[_meshIndex].openData_;
    }

    const std::vector<IConstantBuffer<EmbeddedTransform>>& GetAllTransformBuff() const {
        return meshTransformBuff_;
    }
    std::vector<IConstantBuffer<EmbeddedTransform>>& GetAllTransformBuffRef() {
        return meshTransformBuff_;
    }

    const IConstantBuffer<EmbeddedTransform>& GetTransformBuff(int32_t _meshIndex = 0) const {
        return meshTransformBuff_[_meshIndex];
    }
    IConstantBuffer<EmbeddedTransform>& GetTransformBuff(int32_t _meshIndex = 0) {
        return meshTransformBuff_[_meshIndex];
    }
    void SetTransform(int32_t _meshIndex, const EmbeddedTransform& _transform) {
        meshTransformBuff_[_meshIndex].openData_ = _transform;
    }
    void pushBackTransformBuff() {
        meshTransformBuff_.emplace_back();
    }

    //------------------------------ Material ------------------------------//
    const SimpleConstantBuffer<Material>& GetMaterialBuff(int32_t _meshIndex) const {
        return meshMaterialBuff_[_meshIndex].second;
    }
    SimpleConstantBuffer<Material>& GetMaterialBuff(int32_t _meshIndex) {
        return meshMaterialBuff_[_meshIndex].second;
    }
    EntityHandle GetMaterialHandle(int32_t _meshIndex) const {
        return meshMaterialBuff_[_meshIndex].first;
    }
    void SetMaterialHandle(int32_t _meshIndex, EntityHandle _materialHandle) {
        meshMaterialBuff_[_meshIndex].first = _materialHandle;
    }
    int32_t GetMaterialHandleCount() const {
        return static_cast<int32_t>(meshMaterialBuff_.size());
    }
    /// <summary>
    /// メッシュ _meshIndex の Material(子 Entity が持つ)を返す。子が無い・Material を持たなければ nullptr
    /// (旧 ComponentHandle 引きと違い、無効なハンドルでは Entity 引きのエラーログを出さずに nullptr を返す)
    /// </summary>
    Material* FindMaterial(Scene* _scene, int32_t _meshIndex) const;

    //------------------------------ textureIndex------------------------------//
    size_t GetTextureIndex(int32_t _meshIndex) const {
        return meshTextureNumbers_[_meshIndex];
    }
    void SetTexture(int32_t _meshIndex, const std::string& _filename) {
        textureFilePath_[_meshIndex] = _filename;
        if (_filename.empty()) {
            meshTextureNumbers_[_meshIndex] = 0;
            return;
        }
        meshTextureNumbers_[_meshIndex] = AssetSystem::GetInstance()->GetManager<TextureAsset>()->LoadAsset(textureFilePath_[_meshIndex]);
    }

    //------------------------------ Instancing ------------------------------//
    /// <summary>共有モデルデータを取得する</summary>
    ModelMeshData* GetModelData() const { return modelData_; }
    /// <summary>共有モデルデータを設定する</summary>
    void SetModelData(ModelMeshData* _modelData) { modelData_ = _modelData; }

    /// <summary>インスタンスハンドルを取得する</summary>
    const InstanceHandle& GetInstanceHandle() const { return instanceHandle_; }
    /// <summary>インスタンスハンドルを設定する</summary>
    void SetInstanceHandle(const InstanceHandle& _handle) { instanceHandle_ = _handle; }

    /// <summary>強制個別描画フラグを取得する</summary>
    uint32_t GetLod() const { return lod_; }
    void SetLod(uint32_t _lod) { lod_ = _lod; }
    /// <summary>今の段で描くメッシュ。段 0 は自分のメッシュ(エディタで差し替えられていることがある)</summary>
    TextureColorMesh& GetLodMesh(size_t _meshIndex) {
        return lod_ == 0 || !modelData_ ? (*meshGroup_)[_meshIndex] : *modelData_->GetLodMesh(lod_, _meshIndex);
    }

    bool IsForceNonInstanced() const { return forceNonInstanced_; }
    /// <summary>強制個別描画フラグを設定する</summary>
    void SetForceNonInstanced(bool _force) { forceNonInstanced_ = _force; }
};

/// <summary>
/// モデルファイルが持つデフォルトマテリアル・テクスチャで、メッシュごとの子 Entity の Material を初期化(または新規生成)する。
/// 子 Entity が無い(ハンドルが無効・Entity が消えている)メッシュは、_hostEntity の子として Entity を作り、
/// Material を載せて SetMaterialHandle する。既にあるものは値だけ上書きする
/// </summary>
void InitializeMaterialFromModelFile(
    ModelMeshRenderer* _renderer,
    Scene* _scene,
    const EntityHandle& _hostEntity);

/// <summary>
/// _host の「メッシュ _meshIndex の Material」を返す(メッシュ添字から Material を引く用)。
/// _host が ModelMeshRenderer を持てば、そのメッシュの子 Entity の Material(無ければ nullptr)。
/// 持たなければ _host 自身の Material(プリミティブなどメッシュ1つの描画系は自分の Material を使う)
/// </summary>
Material* FindMeshMaterial(Scene* _scene, const EntityHandle& _host, int32_t _meshIndex);

} // namespace OriGine
