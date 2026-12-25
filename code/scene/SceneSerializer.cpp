#include "SceneSerializer.h"

/// stl
#include <algorithm>
#include <list>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

/// ECS
#include "ECS/component/ComponentInfoRegistry.h"
#include "ECS/component/ComponentRegistry.h"
#include "ECS/component/ComponentRepository.h"
#include "system/ISystem.h"
#include "system/SystemRunner.h"
#include "component/renderer/ModelMeshRenderer.h"
#include "component/transform/TransformComponents.h"
#include "system/transform/TransformHierarchy.h"

#include "logger/Logger.h"

using namespace OriGine;

nlohmann::json SceneSerializer::CreateSceneJsonFromScene(const Scene* _scene) {
    nlohmann::json sceneJson = nlohmann::json::object();

    if (!_scene) {
        return sceneJson;
    }

    // システム情報
    {
        sceneJson["Systems"]          = nlohmann::json::array();
        sceneJson["CategoryActivity"] = nlohmann::json::array();
        auto& systems                 = _scene->systemRunner_->GetSystemsRef();
        for (auto& [name, sys] : systems) {
            if (!sys || !sys->IsActive()) {
                continue;
            }
            nlohmann::json sysJson;
            sysJson["Priority"] = sys->GetPriority();
            sceneJson["Systems"].push_back({{name, sysJson}});
        }
        // 各カテゴリの有効/無効状態を記録
        for (int32_t i = 0; i < static_cast<int32_t>(SystemCategory::Count); ++i) {
            bool isActive = _scene->systemRunner_->GetCategoryActivity((SystemCategory)i);
            sceneJson["CategoryActivity"].push_back(isActive);
        }
    }
    // エンティティ情報(ShouldSave が true のもののみ)
    {
        auto& entities = _scene->entityRepository_;
        std::list<Entity*> aliveEntities; // 計測対象の経路なので、移行前の容器(list)のまま変えない

        // 子 Entity は親の JSON の "Children" に入れて保存する(ここで単独に書くと、読み込み時に二重に作られる)。
        // 親子を使っていないシーンでは判定自体を飛ばす
        const bool hasHierarchy = entities->HasHierarchy();
        for (auto& entity : entities->GetEntitiesRef()) {
            if (entity.IsAlive() && entity.ShouldSave() && !(hasHierarchy && entities->GetParent(entity.GetHandle()).IsValid())) {
                aliveEntities.push_back(&entity);
            }
        }

        for (auto* entity : aliveEntities) {
            if (!entity->IsAlive()) {
                continue;
            }
            sceneJson["Entities"].push_back(CreateEntityJsonFromEntity(_scene, entity));
        }
    }
    return sceneJson;
}

nlohmann::json SceneSerializer::CreateEntityJsonFromEntity(const Scene* _scene, Entity* _entity) {
    nlohmann::json entityData = nlohmann::json::object();

    if (!_entity || !_entity->IsAlive()) {
        return entityData;
    }
    EntityHandle handle = _entity->GetHandle();

    entityData["Name"]     = _entity->GetDataType();
    entityData["Handle"]   = handle;
    entityData["isUnique"] = _entity->IsUnique();

    // Archetype の mask を型ID昇順に辿る(出力順を決定的にするため)。
    // JSON に載るのは型名であって実行時の型IDではない(採番は実行順で決まるのでファイルへ書かない)。
    // 保存形式は {型名: {...}}。旧形式の {型名: [{...}, ...]} は読み込み側(LoadEntityComponents)が受け付ける。
    // 旧形式にあった "Handle"(ComponentHandle)は ComponentHandle の廃止に伴い書かない。
    nlohmann::json componentsData;
    const ComponentMask mask = _scene->GetComponentMask(handle);
    for (ComponentTypeId typeId = 0; typeId < kMaxComponentTypes; ++typeId) {
        if (!mask.test(typeId)) {
            continue;
        }
        const ComponentInfo& info = ComponentInfoRegistry::GetComponentInfo(typeId);
        const std::string& typeName = ComponentRegistry::GetInstance()->GetTypeName(typeId);
        nlohmann::json componentJson;
        if (typeId == GetComponentTypeId<Parent>()) {
            // EntityRef は実行中しか意味を持たないので、親の uuid にする
            const Parent* parent = _scene->GetComponent<Parent>(handle);
            if (const Entity* parentEntity = _scene->entityRepository_->GetEntity(parent->GetRef())) {
                componentsData[typeName] = {{"handle", parentEntity->GetHandle()}};
            }
            continue;
        }
        if (!SaveComponentRaw(info, _scene->GetComponentRaw(handle, typeId), componentJson)) {
            LOG_ERROR("CreateEntityJsonFromEntity: Component can not be saved. Typename {}", typeName);
            continue;
        }
        componentsData[typeName] = std::move(componentJson);
    }
    entityData["Components"] = componentsData;

    // 子 Entity(メッシュごとの Material など)は入れ子で保存する。親子の対応(ModelMeshRenderer が持つ子のハンドル)は
    // コンポーネント側のハンドルと子 JSON の "Handle" が一致していることで復元する
    if (_scene->entityRepository_->HasHierarchy()) {
        nlohmann::json childrenData = nlohmann::json::array();
        for (const EntityHandle& childHandle : _scene->entityRepository_->GetChildren(handle)) {
            Entity* child = _scene->entityRepository_->GetEntity(childHandle);
            if (child && child->ShouldSave()) {
                childrenData.push_back(CreateEntityJsonFromEntity(_scene, child));
            }
        }
        if (!childrenData.empty()) {
            entityData["Children"] = std::move(childrenData);
        }
    }

    return entityData;
}

void SceneSerializer::BuildSceneFromJson(Scene* _scene, const nlohmann::json& _data, HandleAssignMode _handleMode) {
    if (!_scene) {
        return;
    }

    // 旧形式の Entity ごとの "Systems"(システムへの所属リスト)は読み捨てる。所属はコンポーネントで決まる
    if (_data.contains("Systems") && _data.contains("CategoryActivity")) {
        LoadSystems(_scene, _data["Systems"], _data["CategoryActivity"]);
    }
    if (_data.contains("Entities")) {
        LoadEntities(_scene, _data["Entities"], _handleMode);
    }
}

Entity* SceneSerializer::BuildEntity(Scene* _scene, const nlohmann::json& _entityJson, HandleAssignMode _handleMode) {
    LoadContext context;
    Entity* entity = BuildEntityInBatch(_scene, _entityJson, _handleMode, context);
    const EntityHandle handle = entity->GetHandle();
    ResolveParents(_scene, context);
    return _scene->entityRepository_->GetEntity(handle);
}

std::vector<EntityHandle> SceneSerializer::BuildEntities(Scene* _scene, const nlohmann::json& _entitiesJson, HandleAssignMode _handleMode) {
    LoadContext context;
    std::vector<EntityHandle> handles;
    for (const auto& entityJson : _entitiesJson) {
        handles.push_back(BuildEntityInBatch(_scene, entityJson, _handleMode, context)->GetHandle());
    }
    ResolveParents(_scene, context);
    return handles;
}

void SceneSerializer::ResolveParents(Scene* _scene, const LoadContext& _context) {
    const EntityRepository* entityRepository = _scene->entityRepository_.get();
    for (const auto& [child, savedParent] : _context.parents) {
        // まとまりの外の親は、保存されたハンドルのままシーンから探す
        const auto itr            = _context.savedToCreated.find(savedParent);
        const EntityHandle parent = itr != _context.savedToCreated.end() ? itr->second : savedParent;
        if (!_scene->transformHierarchy_->SetParent(entityRepository->GetRef(child), entityRepository->GetRef(parent))) {
            LOG_WARN("ResolveParents: 親を設定できない。 child: {} parent: {}", uuids::to_string(child.uuid), uuids::to_string(parent.uuid));
        }
    }
}

Entity* SceneSerializer::BuildEntityInBatch(Scene* _scene, const nlohmann::json& _rawEntityJson, HandleAssignMode _handleMode, LoadContext& _context) {
    // 旧形式(同型の配列)を含むときだけ変換する。含まない通常の Entity ではコピーを作らず、元の JSON をそのまま読む
    nlohmann::json convertedJson;
    const nlohmann::json* entityJsonPtr = &_rawEntityJson;
    if (const auto componentsItr = _rawEntityJson.find("Components"); componentsItr != _rawEntityJson.end() && componentsItr->is_object()) {
        bool isLegacy = componentsItr->contains("Transform");
        for (const char* multiTypeName : {"ModelMeshRenderer", "Material", "SpriteRenderer"}) {
            const auto typeItr = componentsItr->find(multiTypeName);
            isLegacy |= typeItr != componentsItr->end() && typeItr->is_array();
        }
        if (isLegacy) {
            convertedJson = NormalizeLegacyEntityJson(_rawEntityJson);
            entityJsonPtr = &convertedJson;
        }
    }
    const nlohmann::json& _entityJson = *entityJsonPtr;

    std::string name = _entityJson["Name"];
    bool isUnique    = _entityJson["isUnique"];
    EntityHandle handle;

    if (_handleMode == HandleAssignMode::UseSaved && _entityJson.contains("Handle")) {
        handle = _entityJson["Handle"];
    }

    // 指定されたハンドルまたは新規ハンドルでリポジトリにエンティティを登録
    handle = _scene->entityRepository_->CreateEntity(handle, name, isUnique);
    if (_entityJson.contains("Handle")) {
        _context.savedToCreated[_entityJson["Handle"].get<EntityHandle>()] = handle;
    }

    LoadEntityComponents(_scene, handle, _entityJson["Components"], _context);
    if (const auto childrenItr = _entityJson.find("Children"); childrenItr != _entityJson.end()) {
        LoadChildren(_scene, handle, *childrenItr, _handleMode, _context);
    }
    // 子の構築で Entity のプールが伸びると場所が変わるので、最後に引く
    return _scene->entityRepository_->GetEntity(handle);
}

void SceneSerializer::LoadChildren(Scene* _scene, const EntityHandle& _parent, const nlohmann::json& _childrenJson, HandleAssignMode _handleMode, LoadContext& _context) {
    auto* entityRepository = _scene->entityRepository_.get();

    // 保存時のハンドル -> 実際に作られたハンドル。UseSaved なら同じ値になる(恒等)ので付け替えは起きない
    std::unordered_map<EntityHandle, EntityHandle> savedToCreated;
    for (const auto& childJson : _childrenJson) {
        EntityHandle savedHandle;
        if (childJson.contains("Handle")) {
            savedHandle = childJson["Handle"];
        }
        Entity* child = BuildEntityInBatch(_scene, childJson, _handleMode, _context);
        if (!child) {
            continue;
        }
        entityRepository->SetParent(child->GetHandle(), _parent);
        if (savedHandle.IsValid()) {
            savedToCreated[savedHandle] = child->GetHandle();
        }
    }

    // 子のハンドルを持つコンポーネントを付け替える。親の Initialize は子の構築より前に走るため、ここで直す
    if (auto* modelRenderer = _scene->GetComponent<ModelMeshRenderer>(_parent)) {
        for (int32_t i = 0; i < modelRenderer->GetMaterialHandleCount(); ++i) {
            if (auto itr = savedToCreated.find(modelRenderer->GetMaterialHandle(i)); itr != savedToCreated.end()) {
                modelRenderer->SetMaterialHandle(i, itr->second);
            }
        }
    }
}

namespace {

/// <summary>旧形式の Material / ModelMeshRenderer が持つ ComponentHandle(素の uuid 文字列、または {"uuid": ...})を文字列にする。無ければ空</summary>
std::string LegacyHandleString(const nlohmann::json& _json, const char* _key) {
    const auto itr = _json.find(_key);
    if (itr == _json.end()) {
        return {};
    }
    if (itr->is_string()) {
        return itr->get<std::string>();
    }
    if (itr->is_object() && itr->contains("uuid") && (*itr)["uuid"].is_string()) {
        return (*itr)["uuid"].get<std::string>();
    }
    return {};
}

bool IsNilUuidString(const std::string& _uuid) {
    const auto parsed = uuids::uuid::from_string(_uuid);
    return !parsed.has_value() || parsed->is_nil();
}

nlohmann::json MakeLegacyMaterialChildJson(const std::string& _handleString, nlohmann::json _materialJson) {
    _materialJson.erase("Handle"); // 旧 ComponentHandle。子 Entity の Handle として別に持つ
    nlohmann::json child;
    child["Name"]       = "Material";
    child["Handle"]     = {{"uuid", _handleString}};
    child["isUnique"]   = false;
    child["Components"] = {{"Material", std::move(_materialJson)}};
    return child;
}

} // namespace

nlohmann::json SceneSerializer::NormalizeLegacyEntityJson(const nlohmann::json& _entityJson) {
    nlohmann::json result = _entityJson;
    auto componentsItr    = result.find("Components");
    if (componentsItr == result.end() || !componentsItr->is_object()) {
        return result;
    }
    nlohmann::json& components = *componentsItr;
    nlohmann::json children    = result.contains("Children") ? result["Children"] : nlohmann::json::array();

    // --- Transform -> Scale / Rotate / Translate / Matrix ---
    if (auto itr = components.find("Transform"); itr != components.end()) {
        if (const nlohmann::json* transform = ResolveComponentJson(*itr, "Transform")) {
            const nlohmann::json source = *transform;
            for (const auto& [typeName, key] : {std::pair{"Scale", "scale"}, std::pair{"Rotate", "rotate"}, std::pair{"Translate", "translate"}}) {
                components[typeName] = nlohmann::json::object();
                if (source.contains(key)) {
                    components[typeName]["value"] = source[key];
                }
            }
            components["Matrix"] = nlohmann::json::object();
        }
        components.erase("Transform");
    }

    // --- ModelMeshRenderer の配列 -> 型内配列(models) ---
    // 旧形式は「同型を1 Entity に複数」。メッシュごとの配列(Transform/Material/Texture)は meshGroup_ と同じ添字で並ぶので、
    // 配列の順に連結すれば、連結した meshGroup_ と添字が揃う
    std::vector<std::string> referencedMaterialHandles; // メッシュが指している Material(出現順、重複なし)
    if (auto itr = components.find("ModelMeshRenderer"); itr != components.end() && itr->is_array()) {
        nlohmann::json merged = {
            {"models", nlohmann::json::array()},
            {"isRender", true},
            {"blendMode", 0},
            {"transformBufferDatas", nlohmann::json::array()},
            {"materialIndexDatas", nlohmann::json::array()},
            {"textureFilePath", nlohmann::json::array()}};
        bool first = true;
        for (const auto& renderer : *itr) {
            if (first) {
                merged["isRender"]  = renderer.value("isRender", true);
                merged["blendMode"] = renderer.value("blendMode", 0);
                first               = false;
            }
            if (renderer.contains("models")) {
                for (const auto& model : renderer["models"]) {
                    merged["models"].push_back(model);
                }
            } else {
                merged["models"].push_back({{"directory", renderer.value("directory", std::string())}, {"fileName", renderer.value("fileName", std::string())}});
            }
            for (const char* meshArrayKey : {"transformBufferDatas", "materialIndexDatas", "textureFilePath"}) {
                if (renderer.contains(meshArrayKey)) {
                    for (const auto& element : renderer[meshArrayKey]) {
                        merged[meshArrayKey].push_back(element);
                    }
                }
            }
        }
        for (const auto& materialData : merged["materialIndexDatas"]) {
            const std::string handleString = LegacyHandleString(materialData, "Handle");
            if (!IsNilUuidString(handleString) && std::find(referencedMaterialHandles.begin(), referencedMaterialHandles.end(), handleString) == referencedMaterialHandles.end()) {
                referencedMaterialHandles.push_back(handleString);
            }
        }
        *itr = std::move(merged);
    }

    // --- Material の配列 -> メッシュごとの子 Entity / Entity 自身の Material ---
    if (auto itr = components.find("Material"); itr != components.end() && itr->is_array()) {
        // プリミティブが materialIndex で選んでいた Material を、Entity 自身の Material として残す候補にする
        int32_t primitiveMaterialIndex = -1;
        for (const char* primitiveName : {"BoxRenderer", "CylinderRenderer", "PlaneRenderer", "RingRenderer", "SphereRenderer"}) {
            if (auto primItr = components.find(primitiveName); primItr != components.end()) {
                const nlohmann::json& primJson = primItr->is_array() ? (primItr->empty() ? *primItr : (*primItr)[0]) : *primItr;
                if (primJson.is_object() && primJson.contains("materialIndex")) {
                    primitiveMaterialIndex = primJson["materialIndex"].get<int32_t>();
                    break;
                }
            }
        }

        nlohmann::json hostMaterial; // null = まだ決まっていない
        const nlohmann::json& materials = *itr;
        for (size_t i = 0; i < materials.size(); ++i) {
            const std::string handleString = LegacyHandleString(materials[i], "Handle");
            const bool referenced          = std::find(referencedMaterialHandles.begin(), referencedMaterialHandles.end(), handleString) != referencedMaterialHandles.end();
            // 自分の Material にできるのは、メッシュに指されていないものだけ(指されたものは子 Entity が持つ)
            const bool canBeHost = hostMaterial.is_null() && !referenced
                                   && (primitiveMaterialIndex < 0 || static_cast<size_t>(primitiveMaterialIndex) == i || primitiveMaterialIndex >= static_cast<int32_t>(materials.size()));
            if (canBeHost) {
                hostMaterial = materials[i];
                hostMaterial.erase("Handle");
                continue;
            }
            // Handle が無い・壊れている旧データでは、子の Handle を決められない(ModelMeshRenderer から引けない)ので Handle なしで子にする
            nlohmann::json child = MakeLegacyMaterialChildJson(handleString, materials[i]);
            if (IsNilUuidString(handleString)) {
                child.erase("Handle");
            }
            children.push_back(std::move(child));
        }
        if (hostMaterial.is_null()) {
            components.erase("Material");
        } else {
            components["Material"] = std::move(hostMaterial);
        }
    }

    // --- SpriteRenderer の2個目以降 -> 子 Entity ---
    if (auto itr = components.find("SpriteRenderer"); itr != components.end() && itr->is_array()) {
        nlohmann::json sprites = *itr;
        for (size_t i = 1; i < sprites.size(); ++i) {
            nlohmann::json child;
            child["Name"]       = result.value("Name", std::string("Sprite"));
            child["isUnique"]   = false;
            child["Components"] = {{"SpriteRenderer", sprites[i]}};
            children.push_back(std::move(child));
        }
        if (sprites.empty()) {
            components.erase("SpriteRenderer");
        } else {
            *itr = sprites[0];
        }
    }

    if (!children.empty()) {
        result["Children"] = std::move(children);
    }
    return result;
}

bool SceneSerializer::SaveComponentRaw(const ComponentInfo& _info, const void* _component, nlohmann::json& _out) {
    if (!_component || !_info.toJson_) {
        return false;
    }
    _info.toJson_(_component, _out);
    return true;
}

bool SceneSerializer::LoadComponentRaw(const ComponentInfo& _info, const nlohmann::json& _in, void* _component) {
    if (!_component || !_info.fromJson_) {
        return false;
    }
    _info.fromJson_(_in, _component);
    return true;
}

const nlohmann::json* SceneSerializer::ResolveComponentJson(const nlohmann::json& _componentData, const std::string& _typeName) {
    if (!_componentData.is_array()) {
        return &_componentData;
    }
    if (_componentData.empty()) {
        return nullptr;
    }
    if (_componentData.size() > 1) {
        LOG_WARN("ResolveComponentJson: {} components of '{}' in JSON, but only one per Entity is supported. Only the first is loaded.", _componentData.size(), _typeName);
    }
    return &_componentData[0];
}

bool SceneSerializer::SaveComponentToJson(const Scene* _scene, const EntityHandle& _handle, ComponentTypeId _typeId, nlohmann::json& _out) {
    if (!ComponentInfoRegistry::HasComponentInfo(_typeId)) {
        return false;
    }
    if (_typeId == GetComponentTypeId<Parent>()) {
        const Parent* parent       = _scene->GetComponent<Parent>(_handle);
        const Entity* parentEntity = parent ? _scene->entityRepository_->GetEntity(parent->GetRef()) : nullptr;
        if (!parentEntity) {
            return false;
        }
        // 解除するとローカル値がワールド値に書き換わるので、Undo で戻せるように一緒に控える
        _out = {{"handle", parentEntity->GetHandle()}};
        _out["local"]["scale"]     = _scene->GetComponent<Scale>(_handle)->value;
        _out["local"]["rotate"]    = _scene->GetComponent<Rotate>(_handle)->value;
        _out["local"]["translate"] = _scene->GetComponent<Translate>(_handle)->value;
        return true;
    }
    return SaveComponentRaw(ComponentInfoRegistry::GetComponentInfo(_typeId), _scene->GetComponentRaw(_handle, _typeId), _out);
}

bool SceneSerializer::LoadComponentFromJson(Scene* _scene, const EntityHandle& _handle, ComponentTypeId _typeId, const nlohmann::json& _in) {
    if (!ComponentInfoRegistry::HasComponentInfo(_typeId)) {
        return false;
    }
    if (_typeId == GetComponentTypeId<Parent>()) {
        const EntityRepository* entityRepository = _scene->entityRepository_.get();
        const EntityRef child                    = entityRepository->GetRef(_handle);
        if (!_scene->transformHierarchy_->SetParent(child, entityRepository->GetRef(_in.at("handle").get<EntityHandle>()))) {
            return false;
        }
        if (const auto local = _in.find("local"); local != _in.end()) {
            local->at("scale").get_to(_scene->GetComponent<Scale>(_handle)->value);
            local->at("rotate").get_to(_scene->GetComponent<Rotate>(_handle)->value);
            local->at("translate").get_to(_scene->GetComponent<Translate>(_handle)->value);
        }
        return true;
    }
    return LoadComponentRaw(ComponentInfoRegistry::GetComponentInfo(_typeId), _in, _scene->GetComponentRaw(_handle, _typeId));
}

bool SceneSerializer::RestoreComponent(Scene* _scene, const EntityHandle& _handle, const std::string& _typeName, const nlohmann::json& _in) {
    const ComponentTypeId typeId = ComponentRegistry::GetInstance()->FindTypeId(_typeName);
    if (typeId != GetComponentTypeId<Parent>() && !_scene->AddComponent(_typeName, _handle)) {
        return false;
    }
    return LoadComponentFromJson(_scene, _handle, typeId, _in);
}

void SceneSerializer::LoadSystems(Scene* _scene, const nlohmann::json& _systemsJson, const nlohmann::json& _catActivityJson) {
    // システムの登録。名前と優先度に基づいて SystemRunner に追加
    for (auto& systemByType : _systemsJson) {
        for (auto& [systemName, sysData] : systemByType.items()) {
            int priority = sysData["Priority"];
            _scene->systemRunner_->RegisterSystem(systemName, priority, true, false);
        }
    }

    // 登録された全システムを初期化する
    for (auto& system : _scene->systemRunner_->GetSystemsRef()) {
        if (system.second) {
            system.second->Initialize();
        }
    }

    // 各更新カテゴリ (Input, Render 等) の実行フラグを設定
    for (int32_t i = 0; i < static_cast<int32_t>(SystemCategory::Count); ++i) {
        if (i < _catActivityJson.size()) {
            _scene->systemRunner_->SetCategoryActivity((SystemCategory)i, _catActivityJson[i].get<bool>());
        }
    }
}

void SceneSerializer::LoadEntities(Scene* _scene, const nlohmann::json& _entitiesJson, HandleAssignMode _handleMode) {
    BuildEntities(_scene, _entitiesJson, _handleMode);
}

void SceneSerializer::LoadEntityComponents(Scene* _scene, const EntityHandle& _entity, const nlohmann::json& _componentsJson, LoadContext& _context) {
    struct Pending {
        ComponentTypeId typeId;
        const nlohmann::json* json;
    };
    std::vector<Pending> pendings;
    ComponentMask mask;
    for (auto& [componentTypename, componentData] : _componentsJson.items()) {
        if (componentTypename == "Parent") {
            if (componentData.is_object() && componentData.contains("handle")) {
                _context.parents.emplace_back(_entity, componentData.at("handle").get<EntityHandle>());
            }
            continue;
        }
        const ComponentTypeId typeId = ComponentRegistry::GetInstance()->FindTypeId(componentTypename);
        if (typeId == kInvalidComponentTypeId || !ComponentInfoRegistry::HasComponentInfo(typeId)) {
            LOG_WARN("Don't Registered Component. Typename {}", componentTypename);
            continue;
        }

        const nlohmann::json* data = ResolveComponentJson(componentData, componentTypename);
        if (!data) {
            continue;
        }
        mask.set(typeId);
        pendings.push_back({typeId, data});
    }
    if (pendings.empty()) {
        return;
    }
    // 姿勢の型は揃っている必要がある(欠けた分は既定値)
    if ((mask & PoseComponentMask()).any()) {
        mask |= PoseComponentMask();
    }

    auto* entityRepository    = _scene->entityRepository_.get();
    auto* componentRepository = _scene->componentRepository_.get();
    const EntityId entityId   = entityRepository->FindEntityId(_entity);
    Archetype* archetype      = componentRepository->GetOrCreateArchetype(mask);
    if (entityId == kInvalidEntityID || !archetype || !componentRepository->AddEntityToArchetype(*entityRepository, entityId, archetype)) {
        LOG_ERROR("LoadEntityComponents: failed to place the Entity into an Archetype.");
        return;
    }

    for (const auto& pending : pendings) {
        const ComponentInfo& info = ComponentInfoRegistry::GetComponentInfo(pending.typeId);
        LoadComponentRaw(info, *pending.json, componentRepository->GetComponentRaw(*entityRepository, _entity, pending.typeId));
    }
    for (const auto& pending : pendings) {
        const ComponentInfo& info = ComponentInfoRegistry::GetComponentInfo(pending.typeId);
        // initialize_ の中で Component が追加・削除されうるので、ポインタは使う都度引き直す
        if (info.initialize_) {
            if (void* component = componentRepository->GetComponentRaw(*entityRepository, _entity, pending.typeId)) {
                info.initialize_(component, _scene, _entity);
            }
        }
    }
}
