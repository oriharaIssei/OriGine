#include "Scene.h"

/// stl
#include <algorithm>
#include <mutex>

#include "directX12/instancing/InstancedMeshManager.h"

/// engine
#define ENGINE_INCLUDE
#define RESOURCE_DIRECTORY
#include "EngineInclude.h"

#include "scene/ArchetypeAsset.h"
#include "scene/SceneFactory.h"

#include "winApp/WinApp.h"

// camera
#include "camera/CameraManager.h"

// directX12
#include "directX12/RenderTexture.h"

/// ECS
#include "entity/Entity.h"
// component
#include "component/animation/SkinningAnimationComponent.h"
#include "component/ComponentRepository.h"

#include "component/ComponentInfoRegistry.h"
#include "component/ComponentRegistry.h"
#include "component/renderer/ModelMeshRenderer.h"
#include "component/renderer/primitive/BoxRenderer.h"
#include "component/renderer/primitive/CylinderRenderer.h"
#include "component/renderer/primitive/PlaneRenderer.h"
#include "component/renderer/primitive/RingRenderer.h"
#include "component/renderer/primitive/SphereRenderer.h"

// system
#include "system/ISystem.h"
#include "system/QuerySystem.h"
#include "system/SystemRunner.h"
#include "system/transform/TransformHierarchy.h"
#include "system/transform/TransformSystem.h"

namespace OriGine {

Scene::Scene(const ::std::string& _name, ChunkAllocator* _chunkAllocator) : name_(_name), chunkAllocator_(_chunkAllocator) {}
Scene::~Scene() {}

void Scene::Initialize() {
    isActive_ = true;

    CameraManager::GetInstance()->RegisterSceneCamera(this);

    InitializeSceneView();

    InitializeECS();

    InitializeRaytracingScene();

    /// scene の情報をJsonから変換する(Entity,Component,System)
    SceneFactory factory = SceneFactory();
    factory.BuildSceneByName(this, name_);

    systemRunner_->UpdateCategory<SystemCategory::Initialize>();
    // 読み込んだ直後・Initialize が姿勢を書いた直後に描画されても古い行列にならないようにする
    UpdateTransforms();
}

void Scene::InitializeECS() {
    entityRepository_ = ::std::make_unique<EntityRepository>();
    entityRepository_->Initialize();
    componentRepository_ = ::std::make_unique<ComponentRepository>(chunkAllocator_);
    systemRunner_        = ::std::make_unique<SystemRunner>(this);
    transformHierarchy_  = ::std::make_unique<TransformHierarchy>(*entityRepository_, *componentRepository_);
    transformSystem_     = ::std::make_unique<TransformSystem>();
}

void Scene::UpdateTransforms() {
    transformSystem_->Update(*entityRepository_, *componentRepository_, *transformHierarchy_);
}

void Scene::InitializeSceneView() {
    sceneView_ = ::std::make_unique<RenderTexture>();

    sceneView_->Initialize(Config::Rendering::kSwapChainBufferCount, Engine::GetInstance()->GetWinApp()->GetWindowSize(), DXGI_FORMAT_R8G8B8A8_UNORM_SRGB, Config::Rendering::kDefaultClearColor);
    sceneView_->SetTextureName(name_ + "_SceneView");
}

void Scene::InitializeRaytracingScene() {
    dxCommand_ = std::make_unique<DxCommand>();
    dxCommand_->Initialize("main", "main");

    if (!raytracingScene_) {
        raytracingScene_ = std::make_unique<RaytracingScene>();
    }

    raytracingScene_->Initialize();

    if (!meshForRaytracing_.empty()) {
        meshForRaytracing_.clear();
    }
    if (!rayTracingInstances_.empty()) {
        rayTracingInstances_.clear();
    }
}

/// <summary>
/// シーンを1フレーム分更新する。
/// </summary>
/// <remarks>
/// システムはカテゴリ単位で、この順に実行する。順序には依存関係があるため入れ替えないこと。
/// ①Input           … 入力を取得する。以降の全ての判断の入力元になる
/// ②StateTransition … 入力と前フレームの結果から状態遷移を確定させる
/// ③Movement        … 確定した状態に従って位置・速度を更新する
/// ④Collision       … 移動後の位置で衝突を判定し、押し戻す
/// ⑤Effect          … 確定した最終位置に追従してエフェクトを配置する
/// 例えばCollisionをMovementより先に回すと、移動前の位置で判定することになり
/// 1フレーム遅れてめり込む。EffectをCollisionより先に回すと、押し戻される前の
/// 位置にエフェクトが取り残される。
/// </remarks>
void Scene::Update() {
    // 削除予定のエンティティを削除
    // フレームの先頭でまとめて処理するのは、システムがエンティティを走査している最中に
    // 削除すると反復子が無効化されるため。削除要求は一旦deleteEntities_に溜めておき、
    // 誰も走査していないこのタイミングで実際に消す
    ExecuteDeleteEntities();

    if (!systemRunner_) {
        return;
    }
    systemRunner_->UpdateCategory<SystemCategory::Input>();
    systemRunner_->UpdateCategory<SystemCategory::StateTransition>();
    systemRunner_->UpdateCategory<SystemCategory::Movement>();
    UpdateTransforms(); // 衝突判定が移動後の行列を読む
    systemRunner_->UpdateCategory<SystemCategory::Collision>();
    UpdateTransforms(); // 押し戻し後の最終位置を Effect と Render が読む
    systemRunner_->UpdateCategory<SystemCategory::Effect>();
}

void Scene::Render() {
    // worldの描画
    sceneView_->PreDraw();
    systemRunner_->UpdateCategory<SystemCategory::Render>();
    sceneView_->PostDraw();

    // ポストレンダリング
    int32_t postRenderInt = static_cast<int32_t>(SystemCategory::PostRender);
    if (systemRunner_->GetActiveSystems()[postRenderInt].empty() || !systemRunner_->GetCategoryActivity(SystemCategory::PostRender)) {
        return;
    }
    systemRunner_->UpdateCategory<SystemCategory::PostRender>();
}

void Scene::Finalize() {
    systemRunner_->AllUnregisterSystem(true);
    // Repository を参照しているので先に捨てる
    transformSystem_.reset();
    transformHierarchy_.reset();
    entityRepository_->Finalize();
    // Archetype 内部の destruct_ は Finalize を呼ばない(移動と区別できないため)ので、捨てる前に1回だけ明示的に呼ぶ
    componentRepository_->FinalizeAllComponents();
    componentRepository_->ResetArchetypes();

    systemRunner_.reset();
    componentRepository_.reset();
    entityRepository_.reset();

    if (raytracingScene_) {
        raytracingScene_->Finalize();
        raytracingScene_.reset();
    }

    if (sceneView_) {
        sceneView_->Finalize();
        sceneView_.reset();
    }

    isActive_ = false;

    CameraManager::GetInstance()->UnregisterSceneCamera(this);
}

void Scene::ExecuteDeleteEntities() {
    for (EntityHandle entityID : deleteEntities_) {
        // NOTE: 不正なハンドルで continue ではなく return しているため、
        //       1件でも壊れていると残りが削除されず、末尾の clear() も実行されない。
        //       その結果deleteEntities_に要求が残り、毎フレーム同じエラーを繰り返す
        if (!entityID.IsValid()) {
            LOG_ERROR("Failed Delete Entity : {}", uuids::to_string(entityID.uuid));
            return;
        }
        // 子 Entity(メッシュごとの Material など)の寿命は親に従う。親を消すと子の親子関係が切れて辿れなくなるので、
        // 消す前に子を削除予定の末尾へ積む(std::list なので走査中の push_back は反復子を壊さない。孫もこの繰り返しで拾える)
        for (const EntityHandle& child : entityRepository_->GetChildren(entityID)) {
            deleteEntities_.push_back(child);
        }
        // 参照している側から先に外し、最後に実体を消す。
        // 逆順にするとシステムやコンポーネントが解放済みのエンティティを指したままになる
        // コンポーネント を削除(Finalize してから Chunk から外す)。Component を1つも持たない Entity は Archetype に入っていない
        const EntityId entityId = entityRepository_->FindEntityId(entityID);
        // 座標の子は消さずに親なしへ戻し、自分は深さの配列から外す
        transformHierarchy_->Remove(entityRepository_->GetRef(entityId));
        if (const EntityRecord* record = entityRepository_->GetRecord(entityId); record && record->archetype_) {
            componentRepository_->RemoveEntityFromArchetype(*entityRepository_, entityId);
        }
        // エンティティを削除
        entityRepository_->RemoveEntity(entityID);
    }
    deleteEntities_.clear();
}

void Scene::DispatchMeshForRaytracing(const InstancedMeshManager* _instancing) {
    // まとめて描いている物は、描く側が GPU 上で TLAS に登録する。残りは少ないのが普通なので、探すところだけ手分けする
    auto forEachOnCpu = [this, _instancing]<typename RendererType>(auto&& _fn) {
        std::vector<std::pair<EntityId, RendererType*>> found;
        std::mutex mutex;
        constexpr uint32_t kMinParallelRows = 2048; // 1体の判定が数 ns と軽い
        QueryDetail::ParallelForEachRowFiltered<QueryDetail::With<>, QueryDetail::Without<>, RendererType>(*componentRepository_, kMinParallelRows, [&](EntityId _id, RendererType& _renderer) {
            if (_renderer.IsRender() && !(_instancing && _instancing->IsUsed(_renderer.GetInstanceHandle()))) {
                std::lock_guard lock(mutex);
                found.emplace_back(_id, &_renderer);
            }
        });
        std::sort(found.begin(), found.end()); // スレッドの進み方で並びが変わらないように
        for (auto& [id, renderer] : found) {
            _fn(entityRepository_->GetEntity(entityRepository_->GetRef(id))->GetHandle(), *renderer);
        }
    };

    // ModelMeshRendererを持つエンティティのメッシュをレイトレーシング用リストへ収集する
    forEachOnCpu.operator()<ModelMeshRenderer>([&](const EntityHandle& owner, ModelMeshRenderer& meshRenderer) {
        // メッシュの行列に掛けるエンティティのワールド行列を取得
        const Matrix* entityMatrix = componentRepository_->GetComponent<Matrix>(*entityRepository_, owner);

        auto& meshGroup = meshRenderer.GetMeshGroup();
        for (int32_t meshIdx = 0; meshIdx < meshGroup->size(); ++meshIdx) {
            RaytracingMeshEntry entry{};
            entry.mesh = &(*meshGroup)[meshIdx];
            if (!entry.mesh || !entry.mesh->GetVertexBuffer().IsValid()) {
                continue;
            }

            // lighting 有効なマテリアルのメッシュだけを登録する。Material はメッシュごとの子 Entity が持つ
            Material* material = meshRenderer.FindMaterial(this, meshIdx);
            if (!material || !material->enableLighting_) {
                continue;
            }

            entry.meshHandle = meshRenderer.GetMeshHandle(meshIdx);
            auto& meshTransform = meshRenderer.GetTransformRef(meshIdx);
            meshTransform.UpdateMatrix(entityMatrix ? &entityMatrix->value : nullptr);
            entry.worldMat  = meshRenderer.GetTransform(meshIdx).worldMat;
            entry.isDynamic = MeshIsDynamic(this, owner, meshRenderer.GetMeshRaytracingType(meshIdx), true);
            if (!entry.isDynamic) {
                // 描いている形と影の形を揃える。粗いメッシュは元の形の内側に入るので、元の形のままだと自分の影で黒くなる
                entry.mesh = &meshRenderer.GetLodMesh(meshIdx);
            }
            meshForRaytracing_.push_back(entry);
        }
    });

    // プリミティブ形状(Box/Cylinder/Plane/Ring/Sphere)は型ごとに処理内容が同一のため、共通処理をラムダ化して使い回す
    auto dispatchPrimitiveRenderers = [this, &forEachOnCpu]<typename RendererType>() {
        forEachOnCpu.template operator()<RendererType>([&](const EntityHandle& owner, RendererType& meshRenderer) {
            // メッシュの行列に掛けるエンティティのワールド行列を取得
            const Matrix* entityMatrix = componentRepository_->GetComponent<Matrix>(*entityRepository_, owner);

            // lighting 有効なマテリアルのものだけを登録する(登録しないものにはメッシュも作らない)
            Material* material = GetComponent<Material>(owner);
            if (!material || !material->enableLighting_) {
                return;
            }

            meshRenderer.EnsureMesh();
            auto& meshGroup = meshRenderer.GetMeshGroup();
            for (int32_t meshIdx = 0; meshIdx < meshGroup->size(); ++meshIdx) {
                RaytracingMeshEntry entry{};
                entry.mesh = &(*meshGroup)[meshIdx];
                if (!entry.mesh || !entry.mesh->GetVertexBuffer().IsValid()) {
                    continue;
                }

                entry.meshHandle = meshRenderer.GetMeshHandle(meshIdx);
                auto& meshTransform = meshRenderer.GetTransform();
                meshTransform.UpdateMatrix(entityMatrix ? &entityMatrix->value : nullptr);
                entry.worldMat   = meshTransform.worldMat;
                entry.isDynamic  = MeshIsDynamic(this, owner, meshRenderer.GetMeshRaytracingType(meshIdx));
                meshForRaytracing_.push_back(entry);
            }
        });
    };

    dispatchPrimitiveRenderers.operator()<BoxRenderer>();
    dispatchPrimitiveRenderers.operator()<CylinderRenderer>();
    dispatchPrimitiveRenderers.operator()<PlaneRenderer>();
    dispatchPrimitiveRenderers.operator()<RingRenderer>();
    dispatchPrimitiveRenderers.operator()<SphereRenderer>();
}

void Scene::UpdateRaytracingScene(InstancedMeshManager* _instancing) {
    if (!raytracingScene_) {
        return;
    }
    DispatchMeshForRaytracing(_instancing);

    auto& device = Engine::GetInstance()->GetDxDevice()->device_;

    raytracingScene_->UpdateBlases(
        device.Get(),
        dxCommand_->GetCommandList().Get(),
        meshForRaytracing_);

    rayTracingInstances_.clear();

    for (auto& entry : meshForRaytracing_) {
        RayTracingInstance instance{};
        instance.matrix      = entry.worldMat;
        instance.instanceID  = 0; // インラインレイトレにはいらない
        instance.mask        = 0xFF;
        instance.hitGroupIdx = 0;
        instance.flags       = 0;
        instance.blas        = entry.blas;

        rayTracingInstances_.push_back(instance);
    }
    raytracingScene_->UpdateTlas(
        device.Get(),
        dxCommand_->GetCommandList().Get(),
        rayTracingInstances_,
        _instancing && !_instancing->IsEmpty() ? _instancing->GetTlasInstanceCount() : 0,
        [&](D3D12_GPU_VIRTUAL_ADDRESS _target) { _instancing->RecordTlasInstances(dxCommand_->GetCommandList().Get(), _target); });

    meshForRaytracing_.clear();
}

void Scene::AddDeleteEntity(const EntityHandle& _entityId) {
    if (!_entityId.IsValid()) {
        LOG_ERROR("Invalid entity ID: {}", uuids::to_string(_entityId.uuid));
        return;
    }
    deleteEntities_.push_back(_entityId);
}

const EntityRepository* Scene::GetEntityRepository() const { return entityRepository_.get(); }
EntityRepository* Scene::GetEntityRepositoryRef() { return entityRepository_.get(); }

const ComponentRepository* Scene::GetComponentRepository() const { return componentRepository_.get(); }
ComponentRepository* Scene::GetComponentRepositoryRef() { return componentRepository_.get(); }

const SystemRunner* Scene::GetSystemRunner() const { return systemRunner_.get(); }
SystemRunner* Scene::GetSystemRunnerRef() { return systemRunner_.get(); }

Entity* Scene::GetEntity(const EntityHandle& _handle) const {
    return entityRepository_->GetEntity(_handle);
}

EntityHandle Scene::GetUniqueEntity(const ::std::string& _dataType) const {
    if (!_dataType.empty()) {
        return entityRepository_->GetUniqueEntity(_dataType);
    }
    LOG_ERROR("Data type is empty.");
    return EntityHandle();
}

EntityHandle Scene::CreateEntity(const ::std::string& _dataType, bool _isUnique) {
    if (!_dataType.empty()) {
        return entityRepository_->CreateEntity(_dataType, _isUnique);
    }
    LOG_ERROR("Data type is empty.");
    return EntityHandle();
}

EntityHandle Scene::CreateEntityFromArchetype(const ::std::string& _archetypeName, const ::std::string& _entityName) {
    const ComponentMask mask = ArchetypeAsset::Load(_archetypeName);
    if (mask.none()) {
        return EntityHandle();
    }
    const EntityHandle handle = CreateEntity(_entityName);
    // 型を1つずつ足すと Archetype 間の移動が型の数だけ起きるので、まとめて置く
    if (handle.IsValid() && !AddComponentsByMask(mask, handle)) {
        AddDeleteEntity(handle);
        return EntityHandle();
    }
    return handle;
}

bool Scene::RegisterUniqueEntity(Entity* _entity) {
    if (_entity) {
        return entityRepository_->RegisterUniqueEntity(_entity);
    }
    LOG_ERROR("Entity is empty.");
    return false;
}

bool Scene::UnregisterUniqueEntity(Entity* _entity) {
    if (_entity) {
        return entityRepository_->UnregisterUniqueEntity(_entity);
    }
    LOG_ERROR("Entity is empty.");
    return false;
}

void* Scene::GetComponentRaw(const EntityHandle& _handle, ComponentTypeId _typeId) const {
    return componentRepository_->GetComponentRaw(*entityRepository_, _handle, _typeId);
}

ComponentMask Scene::GetComponentMask(const EntityHandle& _handle) const {
    const EntityRecord* record = entityRepository_->GetRecord(_handle);
    return (record && record->archetype_) ? record->archetype_->componentMask_ : ComponentMask{};
}

bool Scene::AddComponent(const ::std::string& _compTypeName, const EntityHandle& _handle) {
    const ComponentTypeId typeId = ComponentRegistry::GetInstance()->FindTypeId(_compTypeName);
    if (typeId == kInvalidComponentTypeId) {
        LOG_ERROR("Scene::AddComponent: Component type '{}' is not registered.", _compTypeName);
        return false;
    }
    return AddComponentById(typeId, _handle);
}

bool Scene::AddComponentById(ComponentTypeId _typeId, const EntityHandle& _handle) {
    const EntityId entityId = entityRepository_->FindEntityId(_handle);
    if (entityId == kInvalidEntityID) {
        LOG_ERROR("Entity with ID '{}' not found.", uuids::to_string(_handle.uuid));
        return false;
    }
    if (_typeId == GetComponentTypeId<Parent>()) {
        LOG_WARN("Scene::AddComponent: Parent は TransformHierarchy::SetParent で付ける");
        return false;
    }
    // 姿勢の型はどれか1つを足せば4つそろえる(エディタの追加操作もここを通る)
    if (const ComponentMask mask = GetComponentMask(_handle); PoseComponentMask().test(_typeId) && !mask.test(_typeId)) {
        for (ComponentTypeId id = 0; id < kMaxComponentTypes; ++id) {
            if (id != _typeId && PoseComponentMask().test(id) && !mask.test(id)
                && !componentRepository_->AddComponentToEntityById(*entityRepository_, entityId, id)) {
                return false;
            }
        }
    }
    if (!componentRepository_->AddComponentToEntityById(*entityRepository_, entityId, _typeId)) {
        return false;
    }
    // 追加(= Archetype 間の移動)が全て済んでから Initialize する。Initialize の中で同じ Entity に別の
    // Component を足すと、this が指す Chunk 内の位置が動くため、ここで引いたポインタはその場限りで使う
    const ComponentInfo& info = ComponentInfoRegistry::GetComponentInfo(_typeId);
    if (info.initialize_) {
        if (void* component = componentRepository_->GetComponentRaw(*entityRepository_, _handle, _typeId)) {
            info.initialize_(component, this, _handle);
        }
    }
    return true;
}

bool Scene::AddComponentsByMask(const ComponentMask& _mask, const EntityHandle& _handle) {
    const EntityId entityId = entityRepository_->FindEntityId(_handle);
    if (entityId == kInvalidEntityID) {
        LOG_ERROR("Entity with ID '{}' not found.", uuids::to_string(_handle.uuid));
        return false;
    }
    if (_mask.test(GetComponentTypeId<Parent>())) {
        LOG_WARN("Scene::AddComponents: Parent は TransformHierarchy::SetParent で付ける");
        return false;
    }
    Archetype* archetype = componentRepository_->GetOrCreateArchetype(_mask);
    if (!archetype || !componentRepository_->AddEntityToArchetype(*entityRepository_, entityId, archetype)) {
        return false;
    }
    // 全型が配置されてから Initialize する(Initialize が同じ Entity の別の型を参照しても、既定値が見える)。
    // Initialize の中で Component が増減しうるので、ポインタは使う都度引き直す
    for (ComponentTypeId typeId = 0; typeId < kMaxComponentTypes; ++typeId) {
        if (!_mask.test(typeId)) {
            continue;
        }
        const ComponentInfo& info = ComponentInfoRegistry::GetComponentInfo(typeId);
        if (!info.initialize_) {
            continue;
        }
        if (void* component = componentRepository_->GetComponentRaw(*entityRepository_, _handle, typeId)) {
            info.initialize_(component, this, _handle);
        }
    }
    return true;
}

bool Scene::RemoveComponent(const ::std::string& _compTypeName, const EntityHandle& _handle) {
    const ComponentTypeId typeId = ComponentRegistry::GetInstance()->FindTypeId(_compTypeName);
    if (typeId == kInvalidComponentTypeId) {
        LOG_ERROR("Scene::RemoveComponent: Component type '{}' is not registered.", _compTypeName);
        return false;
    }
    return RemoveComponentById(typeId, _handle);
}

bool Scene::RemoveComponentById(ComponentTypeId _typeId, const EntityHandle& _handle) {
    const EntityId entityId = entityRepository_->FindEntityId(_handle);
    if (entityId == kInvalidEntityID) {
        LOG_ERROR("Entity with ID '{}' not found.", uuids::to_string(_handle.uuid));
        return false;
    }
    if (const ComponentMask mask = GetComponentMask(_handle); mask.test(_typeId)) {
        if (_typeId == GetComponentTypeId<Parent>()) {
            // 解除は見た目の位置を保つ(Parent も TransformHierarchy が外す)
            transformHierarchy_->ClearParent(entityRepository_->GetRef(entityId));
            return true;
        }
        if (PoseComponentMask().test(_typeId)) {
            transformHierarchy_->Remove(entityRepository_->GetRef(entityId));
        }
    }
    return componentRepository_->RemoveComponentFromEntityById(*entityRepository_, entityId, _typeId);
}

::std::shared_ptr<ISystem> Scene::GetSystem(const ::std::string& _systemTypeName) const {
    if (systemRunner_) {
        return systemRunner_->GetSystem(_systemTypeName);
    }
    LOG_ERROR("SystemRunner is not initialized.");
    return nullptr;
}

bool Scene::RegisterSystem(const ::std::string& _systemTypeName, int32_t _priority, bool _activity) {
    if (systemRunner_) {
        systemRunner_->RegisterSystem(_systemTypeName, _priority, _activity);
        return true;
    }
    LOG_ERROR("SystemRunner is not initialized.");
    return false;
}

bool Scene::UnregisterSystem(const ::std::string& _systemTypeName) {
    if (systemRunner_) {
        systemRunner_->UnregisterSystem(_systemTypeName);
        return true;
    }
    LOG_ERROR("SystemRunner is not initialized.");
    return false;
}

} // namespace OriGine
