#include "ModelManager.h"

/// stl
#include <filesystem>
#include <format>

/// engine
#include "Engine.h"
// asset
#include "asset/AssetSystem.h"
#include "asset/manager/ModelAssetManager.h"
#include "asset/TextureAsset.h"
#include "Model.h"
// dx12Object
#include "directX12/DxDevice.h"

/// util
#include "logger/Logger.h"
#include "util/StringUtil.h"

using namespace OriGine;

namespace {
/// <summary>
/// ModelAssetManager を取得する（未登録なら nullptr）.
/// </summary>
AssetManager<ModelAsset>* GetModelAssetManager() {
    return AssetSystem::GetInstance()->GetManager<ModelAsset>();
}

/// <summary>段を切り替える画面上の大きさ(画面の高さに対する直径の割合)。足りない段は半分ずつにする</summary>
constexpr float kLodSwitchSizes[] = {0.25f, 0.06f, 0.03f};
/// <summary>板に替える大きさ。720p で直径 14 画素ほど。これより大きいと、方位の切り替わりが目につく</summary>
constexpr float kImpostorSwitchSize = 0.02f;

/// <summary>
/// 同じフォルダの「名前_LOD1.拡張子」「名前_LOD2.拡張子」…と「名前_impostor.png」を、あれば読む。
/// 対応表のファイルを別に持たないのは、置くだけで効き、消せば元に戻るようにするため
/// </summary>
void LoadLods(ModelMeshData& _data, const std::string& _assetPath) {
    // スキニングするモデルは頂点をその場で変形するので、別のメッシュへ替えられない
    if (!_data.jointWeightData.empty() || _data.submeshes.empty()) {
        return;
    }
    const std::filesystem::path path(_assetPath);
    const std::string directory = path.parent_path().string();
    const std::string stem      = path.stem().string();
    // ponytail: 有無は元のフォルダだけで調べる。クック済みだけを配布する形にするなら、ResolvePath 側でも調べる
    for (size_t level = 0;; ++level) {
        const std::string fileName = std::format("{}_LOD{}{}", stem, level + 1, path.extension().string());
        if (!std::filesystem::exists(std::filesystem::path(directory) / fileName)) {
            break;
        }
        ModelMeshData* lod = ModelManager::GetInstance()->GetModelMeshData(directory, fileName);
        // メッシュは添字で対応させるので、数が違うと別の部品のマテリアルで描いてしまう
        if (!lod || lod->submeshes.size() != _data.submeshes.size()) {
            LOG_ERROR("LOD is ignored because the mesh count differs from the base model. path : {}/{}", directory, fileName);
            break;
        }
        const size_t known = std::size(kLodSwitchSizes);
        _data.lodSwitchSizes.push_back(level < known ? kLodSwitchSizes[level] : _data.lodSwitchSizes.back() * 0.5f);
        _data.lods.push_back(lod);
    }
    const std::string impostorPath = NormalizeString((std::filesystem::path(directory) / (stem + "_impostor.png")).string());
    if (_data.bounds.IsKnown() && std::filesystem::exists(impostorPath)) {
        _data.impostorTexture = AssetSystem::GetInstance()->GetManager<TextureAsset>()->LoadAsset(impostorPath);
        _data.hasImpostor     = true;
        _data.lodSwitchSizes.push_back(_data.lodSwitchSizes.empty() ? kImpostorSwitchSize : (std::min)(kImpostorSwitchSize, _data.lodSwitchSizes.back() * 0.5f));
    }
}
} // namespace

ModelManager* ModelManager::GetInstance() {
    static ModelManager instance{};
    return &instance;
}

/// <summary>
/// ディレクトリとファイル名から、AssetManager に渡すアセットパスを組み立てる.
/// AssetManager はパス文字列をキャッシュのキーにするため、
/// 同じファイルが別表記で二重ロードされないよう正規化しておく.
/// </summary>
std::string ModelManager::MakeAssetPath(const std::string& _directoryPath, const std::string& _filename) {
    return NormalizeString(_directoryPath + "/" + _filename);
}

/// <summary>
/// モデルアセットをロード（またはキャッシュから取得）し、Model インスタンスを作成する.
/// </summary>
std::shared_ptr<Model> ModelManager::Create(
    const std::string& _directoryPath,
    const std::string& _filename,
    std::function<void(Model*)> _callBack) {

    ModelMeshData* meshData = GetModelMeshData(_directoryPath, _filename);
    if (meshData == nullptr) {
        LOG_ERROR("Failed to create Model. path : {}", MakeAssetPath(_directoryPath, _filename));
        return nullptr;
    }

    auto result       = std::make_shared<Model>();
    result->meshData_ = meshData;

    // マテリアルは共有アセットの既定値を複製したうえで、
    // インスタンスごとに GPU バッファを作り直す
    // （同じモデルを複数配置したときに個別の色を設定できるようにするため）
    result->materialData_ = meshData->defaultMaterials;
    for (auto& materialData : result->materialData_) {
        materialData.material.CreateBuffer(Engine::GetInstance()->GetDxDevice()->device_);
        materialData.material->UpdateUvMatrix();
        materialData.material.ConvertToBuffer();
    }

    for (auto& [name, data] : meshData->meshGroup) {
        result->transforms_[&data] = EmbeddedTransform();
        result->transforms_[&data].UpdateMatrix();
    }

    if (_callBack != nullptr) {
        _callBack(result.get());
    }

    return result;
}

void ModelManager::Initialize() {}

void ModelManager::Finalize() {}

/// <summary>
/// モデルデータを取得する. 未ロードの場合はここでロードを行う.
/// </summary>
ModelMeshData* ModelManager::GetModelMeshData(const std::string& _directoryPath, const std::string& _filename) {
    auto* manager = GetModelAssetManager();
    if (manager == nullptr) {
        LOG_ERROR("ModelAssetManager is not registered.");
        return nullptr;
    }

    const std::string assetPath = MakeAssetPath(_directoryPath, _filename);

    // 既に読み込み済みなら参照カウントを増やさずにそのまま返す。
    // 未読み込みならここでロードする（AssetManager 側がキャッシュを持つ）
    size_t index = manager->GetAssetIndex(assetPath);
    if (index == kInvalidAssetIndex) {
        LOG_TRACE("Load Model \n Path : {}", assetPath);
        index = manager->LoadAsset(assetPath);
        if (ModelAsset* loaded = manager->GetMutableAsset(index)) {
            loaded->meshData.PrepareForRendering();
            LoadLods(loaded->meshData, assetPath);
        }
    }

    ModelAsset* asset = manager->GetMutableAsset(index);
    return asset ? &asset->meshData : nullptr;
}

const std::vector<TexturedMaterial>& ModelManager::GetDefaultMaterials(ModelMeshData* _key) const {
    static const std::vector<TexturedMaterial> empty;
    return _key ? _key->defaultMaterials : empty;
}

const std::vector<TexturedMaterial>& ModelManager::GetDefaultMaterials(const std::string& _directoryPath, const std::string& _filename) {
    return GetDefaultMaterials(GetModelMeshData(_directoryPath, _filename));
}
