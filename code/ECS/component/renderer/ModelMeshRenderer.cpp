#include "ModelMeshRenderer.h"

/// engine
#include "Engine.h"
#include "scene/Scene.h"
#include "asset/AssetSystem.h"
// asset
#include "asset/TextureAsset.h"

#define RESOURCE_DIRECTORY
#include "EngineInclude.h"

/// ecs

// directX12
#include "directX12/DxDevice.h"

// manager
#include "model/ModelManager.h"

/// stl
#include <algorithm>
#include <functional>

/// util
#include "logger/Logger.h"

#ifdef ORIGINE_EDITOR_ENABLED
/// editor
#include "editor/EditorController.h"

/// util
#include "util/myFileSystem/myFileSystem.h"
#include "util/myGui/MyGui.h"

/// externals
#include <imgui/imgui.h>
#endif // _DEBUG

/// externals
#include <nlohmann/json.hpp>

using namespace OriGine;

//==============================================================================
// ModelMeshRenderer - Core Implementation
//==============================================================================

// メッシュ数に合わせて各種バッファをリサイズし、デフォルト値で初期化する
ModelMeshRenderer::ModelMeshRenderer(const std::vector<TextureColorMesh>& _meshGroup)
    : MeshRenderer<TextureColorMesh, TextureColorVertexData>(_meshGroup) {
    if (meshTransformBuff_.size() != meshGroup_->size()) {
        meshTransformBuff_.resize(meshGroup_->size());
    }
    if (meshMaterialBuff_.size() != meshGroup_->size()) {
        meshMaterialBuff_.resize(meshGroup_->size());
    }
    if (meshTextureNumbers_.size() != meshGroup_->size()) {
        meshTextureNumbers_.resize(meshGroup_->size());
        textureFilePath_.resize(meshGroup_->size(), "");
    }
    for (size_t i = 0; i < meshGroup_->size(); ++i) {
        // CPU側のTransformを単位行列で確定させ、その時点でGPU側の定数バッファへ書き込んでおく
        meshTransformBuff_[i]->UpdateMatrix();
        meshTransformBuff_[i].ConvertToBuffer();

        // Material用のGPUリソースを新規に確保し、デフォルト値を即座に転送する
        meshMaterialBuff_[i].second = SimpleConstantBuffer<Material>();
        meshMaterialBuff_[i].second.CreateBuffer(Engine::GetInstance()->GetDxDevice()->device_);
        meshMaterialBuff_[i].second.ConvertToBuffer(Material());

        meshTextureNumbers_[i] = 0;
        textureFilePath_[i]    = "";
    }
}

// メッシュ数に合わせて各種バッファをリサイズし、Transform用バッファを生成・初期化する
ModelMeshRenderer::ModelMeshRenderer(const std::shared_ptr<std::vector<TextureColorMesh>>& _meshGroup)
    : MeshRenderer<TextureColorMesh, TextureColorVertexData>(_meshGroup) {
    if (meshTransformBuff_.size() != meshGroup_->size()) {
        meshTransformBuff_.resize(meshGroup_->size());
    }
    if (meshMaterialBuff_.size() != meshGroup_->size()) {
        meshMaterialBuff_.resize(meshGroup_->size());
    }
    if (meshTextureNumbers_.size() != meshGroup_->size()) {
        meshTextureNumbers_.resize(meshGroup_->size());
        textureFilePath_.resize(meshGroup_->size(), "");
    }
    for (size_t i = 0; i < meshGroup_->size(); ++i) {
        meshTransformBuff_[i].CreateBuffer(Engine::GetInstance()->GetDxDevice()->device_);

        meshTransformBuff_[i]->UpdateMatrix();
        meshTransformBuff_[i].ConvertToBuffer();

        meshTextureNumbers_[i] = 0;
        textureFilePath_[i]    = "";
    }
}

/// <summary>
/// モデルファイルを読み込んでメッシュ群を構築し、メッシュ数に応じたGPUバッファを確保する。
/// バッファ確保がモデル読み込みより後になっているのは、
/// メッシュ数が確定しないと必要なバッファ数が決まらないため
/// </summary>
/// <param name="_scene">所属シーン</param>
/// <param name="_hostEntity">このコンポーネントを保持するエンティティ</param>
void ModelMeshRenderer::Initialize(Scene* _scene, const EntityHandle& _hostEntity) {
    MeshRenderer::Initialize(_scene, _hostEntity);

    // シリアライズされたファイルパスが設定済みの場合、モデルを読み込んでmeshGroup_を構築する
    LoadModelMeshes();

    // モデルを1つも読み込めなかった(メッシュ0個)ときは、保存済みのメッシュごとのデータ(Transform / Material の子 Entity との対応 /
    // テクスチャ)を 0 個に切り詰めない。ファイルが一時的に見つからないだけで次の保存時にそれらが失われるのを避けるため。
    // GPU バッファを作る対象のメッシュも無いので、以降の処理は不要
    if (meshGroup_->empty()) {
        return;
    }

    // meshGroup_のメッシュ数が確定した後で、それに合わせてTransform/Material用のGPUバッファを作成する
    InitializeTransformBuffer();
    InitializeMaterialBuffer();

    for (int32_t i = 0; i < meshGroup_->size(); ++i) {
        meshTransformBuff_[i].openData_.UpdateMatrix();
        // CPU側で計算した行列をGPU側の定数バッファへ反映する
        meshTransformBuff_[i].ConvertToBuffer();
    }

    for (size_t i = 0; i < meshGroup_->size(); ++i) {
        if (textureFilePath_[i].empty()) {
            continue;
        }
        meshTextureNumbers_[i] = AssetSystem::GetInstance()->GetManager<TextureAsset>()->LoadAsset(textureFilePath_[i]);
    }
}

/// <summary>
/// メッシュ1つにつき1つ、Transform用の定数バッファを確保する。
/// メッシュごとに個別のノード変換を持たせるため、まとめて1つにはできない
/// </summary>
void ModelMeshRenderer::InitializeTransformBuffer() {
    meshTransformBuff_.resize(meshGroup_->size());
    for (int32_t i = 0; i < meshGroup_->size(); ++i) {
        // メッシュ1つにつきTransform用のGPUリソースを1つ確保し、Map済みポインタを保持しておく
        meshTransformBuff_[i].CreateBuffer(Engine::GetInstance()->GetDxDevice()->device_);
        meshTransformBuff_[i].ConvertToBuffer();
    }
}

/// <summary>
/// マテリアル用バッファを確保しつつ、参照先のMaterialコンポーネントハンドルを未設定状態に初期化する。
/// InitializeMaterialBuffer との違いは first（EntityHandle）をリセットする点で、
/// 外部のMaterialコンポーネントとの結び付けを張り直したい場合にこちらを使う
/// </summary>
void ModelMeshRenderer::InitializeMaterialBufferWithMaterialIndex() {
    meshMaterialBuff_.resize(meshGroup_->size());

    textureFilePath_.resize(meshGroup_->size(), "");
    meshTextureNumbers_.resize(meshGroup_->size(), 0);

    for (int32_t i = 0; i < meshGroup_->size(); ++i) {
        meshMaterialBuff_[i].first = EntityHandle();
        meshMaterialBuff_[i].second.CreateBuffer(Engine::GetInstance()->GetDxDevice()->device_);
    }
}

/// <summary>
/// メッシュ1つにつき1つ、マテリアル用の定数バッファを確保する。
/// 既存のEntityHandle（マテリアルの参照先）は維持するため、
/// シリアライズで復元済みの結び付けを壊さずにバッファだけ作り直せる
/// </summary>
void ModelMeshRenderer::InitializeMaterialBuffer() {
    meshMaterialBuff_.resize(meshGroup_->size());

    textureFilePath_.resize(meshGroup_->size(), "");
    meshTextureNumbers_.resize(meshGroup_->size(), 0);

    for (int32_t i = 0; i < meshGroup_->size(); ++i) {
        meshMaterialBuff_[i].second.CreateBuffer(Engine::GetInstance()->GetDxDevice()->device_);
    }
}

//==============================================================================
// ModelMeshRenderer - Helper Functions
//==============================================================================

/// <summary>
/// models_ の各モデルを読み込み、そのノード階層を根から葉まで辿って meshGroup_ に連結する。
/// 読み込み完了までブロックする同期処理として振る舞う。
/// モデルの範囲(meshOffset/meshCount)は連結した結果から毎回組み直す。保存しないのは、
/// モデルファイル側のメッシュ構成が変わったときに古い範囲が残って別のメッシュを指さないようにするため
/// </summary>
void ModelMeshRenderer::LoadModelMeshes() {
    if (!meshGroup_) {
        meshGroup_ = std::make_shared<std::vector<TextureColorMesh>>();
    }
    meshGroup_->clear();
    modelData_ = nullptr;

    ModelMeshData* loadedModelData = nullptr;

    // ノード階層を根から葉まで再帰的に辿る処理。
    // ラムダ自身を内部から呼ぶ必要があるため、autoではなくstd::functionで受けて
    // 宣言と代入を分けている（auto では定義途中の自分自身を参照できないため）
    std::function<void(ModelMeshData*, ModelNode*)> appendMeshesFromNode;
    appendMeshesFromNode = [&](ModelMeshData* _data, ModelNode* _node) {
        auto meshItr = _data->meshGroup.find(_node->name);
        if (meshItr != _data->meshGroup.end()) {
            PushBackMesh(meshItr->second);
        }
        for (auto& child : _node->children) {
            appendMeshesFromNode(_data, &child);
        }
    };

    for (auto& slot : models_) {
        slot.meshOffset = static_cast<uint32_t>(meshGroup_->size());
        slot.meshCount  = 0;
        if (slot.fileName.empty()) {
            continue;
        }

        // モデル本体の読み込み・キャッシュは ModelAssetManager が行い、
        // ModelManager::Create は共有アセットを参照する Model インスタンスを
        // 同期的に組み立てて返す
        auto model = ModelManager::GetInstance()->Create(slot.directory, slot.fileName);
        if (!model || model->meshData_ == nullptr) {
            LOG_ERROR("Failed to create ModelMeshRenderer. path : {}/{}", slot.directory, slot.fileName);
            continue;
        }

        appendMeshesFromNode(model->meshData_, &model->meshData_->rootNode);
        slot.meshCount = static_cast<uint32_t>(meshGroup_->size()) - slot.meshOffset;
        loadedModelData = model->meshData_;
    }

    // インスタンシング判定用に ModelMeshData を保持。モデルが2つ以上なら「同一モデル」を定められないので持たない
    if (models_.size() == 1) {
        modelData_ = loadedModelData;
    }
}

Material* ModelMeshRenderer::FindMaterial(Scene* _scene, int32_t _meshIndex) const {
    if (!_scene || _meshIndex < 0 || _meshIndex >= GetMaterialHandleCount()) {
        return nullptr;
    }
    const EntityHandle& materialEntity = meshMaterialBuff_[_meshIndex].first;
    if (!materialEntity.IsValid()) {
        return nullptr;
    }
    if (materialRefs_.size() != meshMaterialBuff_.size()) {
        materialRefs_.assign(meshMaterialBuff_.size(), {});
    }
    MaterialRef& cache = materialRefs_[_meshIndex];
    if (cache.scene == _scene && cache.handle == materialEntity) {
        // 消えた・番号が使い回された参照は nullptr になるので、下の検索でやり直す
        if (Material* material = _scene->GetComponent<Material>(cache.ref)) {
            return material;
        }
    }
    cache = {_scene, materialEntity, _scene->GetEntityRepositoryRef()->GetRef(materialEntity)};
    return _scene->GetComponent<Material>(cache.ref);
}

Material* OriGine::FindMeshMaterial(Scene* _scene, const EntityHandle& _host, int32_t _meshIndex) {
    if (!_scene) {
        return nullptr;
    }
    if (ModelMeshRenderer* renderer = _scene->GetComponent<ModelMeshRenderer>(_host)) {
        return renderer->FindMaterial(_scene, _meshIndex);
    }
    return _scene->GetComponent<Material>(_host);
}

/// <summary>
/// モデルファイルに埋め込まれた既定マテリアル（色・テクスチャ等）を読み出し、
/// メッシュごとの子 Entity の Material として展開する。
/// モデルを差し替えた際に、そのモデル本来の見た目を初期値として復元するために使う。
/// Material は 1 Entity に1個しか持てないので、メッシュごとに子 Entity を作って1個ずつ載せる
/// </summary>
/// <param name="_renderer">対象のレンダラ</param>
/// <param name="_scene">所属シーン（子 Entity とMaterialコンポーネントの追加先）</param>
/// <param name="_hostEntity">レンダラを保持するエンティティ(子 Entity の親になる)</param>
void OriGine::InitializeMaterialFromModelFile(
    ModelMeshRenderer* _renderer,
    Scene* _scene,
    const EntityHandle& _hostEntity) {

    // Bufferの初期化
    _renderer->InitializeMaterialBuffer();

    auto* entityRepository = _scene->GetEntityRepositoryRef();

    for (const auto& slot : _renderer->GetModels()) {
        // -------------------- Modelの取得 --------------------//
        const auto& defaultModelMaterial = ModelManager::GetInstance()->GetDefaultMaterials(slot.directory, slot.fileName);

        // -------------------- Materialの初期化 --------------------//
        for (uint32_t local = 0; local < slot.meshCount && local < defaultModelMaterial.size(); ++local) {
            const int32_t meshIndex = static_cast<int32_t>(slot.meshOffset + local);

            Material* material = _renderer->FindMaterial(_scene, meshIndex);
            if (!material) {
                // 子 Entity が無い(未生成、または消えた)ので作る。親は後から SetParent するので、
                // 親子の付け忘れが無いよう作成直後に結ぶ
                EntityHandle child = _scene->CreateEntity("Material");
                if (!child.IsValid() || !entityRepository->SetParent(child, _hostEntity) || !_scene->AddComponent<Material>(child)) {
                    LOG_ERROR("InitializeMaterialFromModelFile: failed to create the Material child Entity. mesh : {}", meshIndex);
                    continue;
                }
                _renderer->SetMaterialHandle(meshIndex, child);
                material = _scene->GetComponent<Material>(child);
            }
            if (material) {
                *material = defaultModelMaterial[local].material.openData_;
            }
        }
        for (uint32_t local = 0; local < slot.meshCount && local < defaultModelMaterial.size(); ++local) {
            _renderer->SetTexture(static_cast<int32_t>(slot.meshOffset + local), defaultModelMaterial[local].texturePath);
        }
    }
}

//==============================================================================
// ModelMeshRenderer - Editor (Debug Only)
//==============================================================================

/// <summary>
/// デバッグ用GUIで、参照するモデルファイル・メッシュごとのマテリアル・テクスチャを編集する
/// </summary>
/// <param name="_parentLabel">ImGuiのID衝突を避けるための親ラベル</param>
void ModelMeshRenderer::Edit([[maybe_unused]] Scene* _scene, [[maybe_unused]] const EntityHandle& _handle, [[maybe_unused]] const std::string& _parentLabel) {
#ifdef ORIGINE_EDITOR_ENABLED
    std::string label = "isRender##" + _parentLabel;
    CheckBoxCommand(label, isRender_);

    ImGui::Text("BlendMode :");
    ImGui::SameLine();
    label = "##BlendMode" + _parentLabel;
    if (ImGui::BeginCombo(label.c_str(), kBlendModeStr[(int32_t)currentBlend_].c_str())) {
        bool isSelected    = false;
        int32_t blendIndex = 0;
        for (auto& blendModeName : kBlendModeStr) {
            isSelected = blendModeName == kBlendModeStr[(int32_t)currentBlend_];

            if (ImGui::Selectable(blendModeName.c_str(), isSelected)) {
                OriGine::EditorController::GetInstance()->PushCommand(
                    std::make_unique<SetterCommand<BlendMode>>(&currentBlend_, static_cast<BlendMode>(blendIndex)));

                break;
            }

            blendIndex++;
        }
        ImGui::EndCombo();
    }

    // モデルは型内配列(models_)。LoadModel は「1つだけに置き換え」、AddModel は「末尾に追加」。
    // どちらも読み込み直し(Finalize → Initialize)が要るので、モデルの配列ごと差し替えるコマンドにまとめる
    for (size_t modelIndex = 0; modelIndex < models_.size(); ++modelIndex) {
        ImGui::Text("Model [%d] File: %s (meshes %u..%u)", static_cast<int>(modelIndex), models_[modelIndex].fileName.c_str(),
            models_[modelIndex].meshOffset, models_[modelIndex].meshOffset + models_[modelIndex].meshCount);
    }

    auto pushModelsCommand = [this, _scene](const std::vector<ModelSlot>& _newModels) {
        auto command = std::make_unique<SetterCommand<std::vector<ModelSlot>>>(&models_, _newModels,
            [this, _scene](std::vector<ModelSlot>*) {
                if (!this) {
                    return;
                }
                this->Finalize();
                meshGroup_ = std::make_shared<std::vector<TextureColorMesh>>();
                this->Initialize(_scene, this->GetHostEntityHandle());
            });
        OriGine::EditorController::GetInstance()->PushCommand(std::move(command));
    };

    label = "LoadModel##" + _parentLabel;
    if (ImGui::Button(label.c_str())) {
        std::string directory;
        std::string fileName;
        if (myfs::SelectFileDialog(kApplicationResourceDirectory, directory, fileName, {"obj", "gltf", "dds"})) {
            pushModelsCommand({ModelSlot{kApplicationResourceDirectory + "/" + directory, fileName, 0, 0}});
        }
    }
    ImGui::SameLine();
    label = "AddModel##" + _parentLabel;
    if (ImGui::Button(label.c_str())) {
        std::string directory;
        std::string fileName;
        if (myfs::SelectFileDialog(kApplicationResourceDirectory, directory, fileName, {"obj", "gltf", "dds"})) {
            std::vector<ModelSlot> newModels = models_;
            newModels.push_back(ModelSlot{kApplicationResourceDirectory + "/" + directory, fileName, 0, 0});
            pushModelsCommand(newModels);
        }
    }

    label = "CreateMaterialEntities##" + _parentLabel;
    if (ImGui::Button(label.c_str())) {
        // モデルの既定マテリアルで、メッシュごとの子 Entity(Material)を作る/上書きする
        InitializeMaterialFromModelFile(this, _scene, _handle);
    }

    ImGui::Separator();

    std::string meshName = "Mesh##" + _parentLabel;

    for (int32_t i = 0; i < meshGroup_->size(); ++i) {
        meshName = std::format("Mesh [{}]##", i) + _parentLabel;
        if (ImGui::CollapsingHeader(meshName.c_str())) {
            ImGui::Indent();

            ImGui::Text("Texture Directory: %s", textureFilePath_[i].c_str());
            if (AskLoadTextureButton(meshTextureNumbers_[i], meshName)) {
                std::string outputPath = "";
                if (OpenFileDialog(kApplicationResourceDirectory, outputPath, {"png"})) {
                    auto SetPathCommand = std::make_unique<SetterCommand<std::string>>(&textureFilePath_[i], outputPath,
                        [this, i](std::string* _path) {
                            meshTextureNumbers_[i] = AssetSystem::GetInstance()->GetManager<TextureAsset>()->LoadAsset(*_path);
                        });

                    OriGine::EditorController::GetInstance()->PushCommand(std::move(SetPathCommand));
                }
            }

            label = "Transform##" + _parentLabel;
            if (ImGui::TreeNode(label.c_str())) {
                EmbeddedTransform& transform = meshTransformBuff_[i].openData_;
                // Transform
                transform.Edit(_scene, _handle, meshName);
                // GUIでCPU側のTransformを編集した直後にGPU側の定数バッファへ反映する
                meshTransformBuff_[i].ConvertToBuffer();

                ImGui::TreePop();
            }

            // Material はメッシュごとの子 Entity が持つ。親から辿れる形で、その Material をここで直接編集する
            {
                const EntityHandle& materialHandle = meshMaterialBuff_[i].first;
                if (Material* material = FindMaterial(_scene, i)) {
                    ImGui::Text("Material Entity: %s", uuids::to_string(materialHandle.uuid).c_str());
                    material->Edit(_scene, materialHandle, meshName);
                } else {
                    ImGui::Text("Material Entity: (none)");
                }
            }
            ImGui::Unindent();
        }
    }
#endif // _DEBUG
}

//==============================================================================
// ModelMeshRenderer - JSON Serialization
//==============================================================================

namespace OriGine {

/// <summary>
/// ModelMeshRendererの状態をjsonへ書き出す。
/// meshGroup_自体(頂点データ)は書き出さず、再読込に必要な models(directory/fileName の配列)と、
/// メッシュごとのTransform・Material の子 Entity のハンドル・テクスチャパスのみを保存する
/// (モデル形状はファイルから復元する前提のため)。
/// Transform/Material/テクスチャはモデルを連結した meshGroup_ と同じ添字で並ぶ
/// </summary>
void to_json(nlohmann::json& _j, const ModelMeshRenderer& _comp) {
    nlohmann::json modelsData = nlohmann::json::array();
    for (const auto& slot : _comp.models_) {
        modelsData.push_back({{"directory", slot.directory}, {"fileName", slot.fileName}});
    }
    _j["models"] = modelsData;

    _j["isRender"]  = _comp.isRender_;
    _j["blendMode"] = static_cast<int32_t>(_comp.currentBlend_);

    // Transform
    nlohmann::json transformBufferData = nlohmann::json::array();
    for (uint32_t i = 0; i < _comp.meshTransformBuff_.size(); ++i) {
        nlohmann::json transformData;
        to_json(transformData, _comp.meshTransformBuff_[i].openData_);
        transformBufferData.emplace_back(transformData);
    }
    _j["transformBufferDatas"] = transformBufferData;

    // Material を持つ子 Entity のハンドル(メッシュごと)。
    // meshGroup_ ではなく meshMaterialBuff_ の長さで書くのは、モデル未読込(GPU 無し)の状態でも保存内容が欠けないようにするため
    nlohmann::json materialBufferDatas = nlohmann::json::array();
    for (size_t i = 0; i < _comp.meshMaterialBuff_.size(); ++i) {
        nlohmann::json bufferData;
        bufferData["Handle"] = _comp.meshMaterialBuff_[i].first;
        materialBufferDatas.push_back(bufferData);
    }
    _j["materialIndexDatas"] = materialBufferDatas;

    // Texture(ファイルパス)
    nlohmann::json textureFilePath = nlohmann::json::array();
    for (uint32_t i = 0; i < _comp.textureFilePath_.size(); ++i) {
        textureFilePath.emplace_back(_comp.textureFilePath_[i]);
    }
    _j["textureFilePath"] = textureFilePath;
}

/// <summary>
/// jsonからModelMeshRendererの状態を復元する。
/// meshGroup_(実際のモデル形状)はここでは復元されず、Initialize()内でmodels_を元に
/// 改めてモデルファイルから読み込まれる想定。ここではTransform/Materialハンドル/テクスチャパスのみを復元する。
/// GPU の定数バッファはここでは作らない(Initialize が meshGroup_ のメッシュ数に合わせて作る)ので、GPU が無くても読める。
/// 旧形式(トップレベルの "directory"/"fileName" = モデル1つ)は models の1要素として読む。
/// 旧形式の「同型を複数持つ配列」は SceneSerializer が先に1つへ束ねてからここに渡す
/// </summary>
void from_json(const nlohmann::json& _j, ModelMeshRenderer& _comp) {
    _comp.models_.clear();
    if (_j.contains("models")) {
        for (auto& modelData : _j.at("models")) {
            ModelMeshRenderer::ModelSlot slot;
            modelData.at("directory").get_to(slot.directory);
            modelData.at("fileName").get_to(slot.fileName);
            _comp.models_.push_back(std::move(slot));
        }
    } else if (_j.contains("fileName")) {
        ModelMeshRenderer::ModelSlot slot;
        _j.at("directory").get_to(slot.directory);
        _j.at("fileName").get_to(slot.fileName);
        _comp.models_.push_back(std::move(slot));
    }

    _j.at("isRender").get_to(_comp.isRender_);
    int32_t blendMode = 0;
    _j.at("blendMode").get_to(blendMode);
    _comp.currentBlend_ = static_cast<BlendMode>(blendMode);

    // Transform
    _comp.meshTransformBuff_.clear();
    auto& transformBufferData = _j.at("transformBufferDatas");
    for (auto& transformData : transformBufferData) {
        IConstantBuffer<EmbeddedTransform> transformBuff;
        from_json(transformData, transformBuff.openData_);
        transformBuff.openData_.UpdateMatrix();
        _comp.meshTransformBuff_.emplace_back(std::move(transformBuff));
    }

    // Material を持つ子 Entity のハンドル
    _comp.meshMaterialBuff_.clear();
    if (_j.find("materialIndexDatas") != _j.end()) {
        auto& materialBufferDatas = _j.at("materialIndexDatas");
        for (auto& materialData : materialBufferDatas) {
            auto& backMaterial = _comp.meshMaterialBuff_.emplace_back(std::make_pair(EntityHandle(), SimpleConstantBuffer<Material>()));
            if (materialData.contains("Handle")) {
                materialData["Handle"].get_to<EntityHandle>(backMaterial.first);
            }
        }
    }

    // Texture
    _comp.textureFilePath_.clear();
    _comp.meshTextureNumbers_.clear();
    auto& textureFilePath = _j.at("textureFilePath");
    for (auto& texturePath : textureFilePath) {
        _comp.textureFilePath_.emplace_back(texturePath);
        _comp.meshTextureNumbers_.emplace_back(0);
    }
}

} // namespace OriGine
