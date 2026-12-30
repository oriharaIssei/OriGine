#include "EntityInspectorCommands.h"

#ifdef ORIGINE_EDITOR_ENABLED

/// engine
#define RESOURCE_DIRECTORY
#include "editor/EditorConfig.h"
#include "EngineConfig.h"
#include "EngineInclude.h"

/// scene
#include "scene/SceneSerializer.h"
#include "scene/SceneManager.h"

/// ECS
#include "system/SystemRunner.h"
#include "system/transform/TransformHierarchy.h"

/// editor
#include "editor/EditorController.h"
#include "editor/sceneEditor/EntityInspector.h"
#include "editor/sceneEditor/SceneEditor.h"

using namespace OriGine;

namespace {

/// <summary>_child の座標の親が _parent である関係と、今の親基準の値を控える</summary>
void CaptureTransformLink(::std::vector<TransformLink>& _links,Scene* _scene,const EntityHandle& _child,const EntityHandle& _parent){
	_links.push_back({_child,_parent,_scene->GetComponent<Scale>(_child)->value,
		_scene->GetComponent<Rotate>(_child)->value,_scene->GetComponent<Translate>(_child)->value});
}

/// <summary>控えた順に張り直す。相手が居なくなった組は飛ばす</summary>
void RestoreTransformLinks(Scene* _scene,const ::std::vector<TransformLink>& _links){
	const EntityRepository* entities = _scene->GetEntityRepository();
	for(const TransformLink& link : _links){
		if(!entities->IsAlive(link.child) || !entities->IsAlive(link.parent)
			|| !_scene->GetTransformHierarchyRef()->SetParent(entities->GetRef(link.child),entities->GetRef(link.parent))){
			continue;
		}
		_scene->GetComponent<Scale>(link.child)->value     = link.scale;
		_scene->GetComponent<Rotate>(link.child)->value    = link.rotate;
		_scene->GetComponent<Translate>(link.child)->value = link.translate;
	}
}

} // namespace

// ==========================================
// ChangeParentCommand
// ==========================================

ChangeParentCommand::ChangeParentCommand(EntityInspectorArea* _inspectorArea,const EntityHandle& _child,const EntityHandle& _newParent)
	: inspectorArea_(_inspectorArea),child_(_child),newParent_(_newParent){
	Scene* scene = inspectorArea_->GetParentWindow()->GetCurrentScene();
	if(!scene || !scene->GetEntity(child_)){
		return;
	}
	const EntityRepository* entities = scene->GetEntityRepository();
	const EntityRef parent = scene->GetTransformHierarchy()->GetParent(entities->GetRef(child_));
	if(parent.IsValid()){
		oldParent_ = entities->GetEntities()[parent.index_].GetHandle();
	}
	if(const Scale* scale = scene->GetComponent<Scale>(child_)){ oldScale_ = scale->value; }
	if(const Rotate* rotate = scene->GetComponent<Rotate>(child_)){ oldRotate_ = rotate->value; }
	if(const Translate* translate = scene->GetComponent<Translate>(child_)){ oldTranslate_ = translate->value; }
}

void ChangeParentCommand::Execute(){
	Scene* scene = inspectorArea_->GetParentWindow()->GetCurrentScene();
	if(!scene || !scene->GetEntity(child_)){
		return;
	}
	const EntityRepository* entities = scene->GetEntityRepository();
	if(!newParent_.IsValid()){
		scene->GetTransformHierarchyRef()->ClearParent(entities->GetRef(child_));
	} else if(!scene->GetTransformHierarchyRef()->SetParentKeepWorld(entities->GetRef(child_),entities->GetRef(newParent_))){
		LOG_WARN("ChangeParentCommand: '{}' can not be the parent of '{}'.",uuids::to_string(newParent_.uuid),uuids::to_string(child_.uuid));
	}
}

void ChangeParentCommand::Undo(){
	Scene* scene = inspectorArea_->GetParentWindow()->GetCurrentScene();
	if(!scene || !scene->GetEntity(child_)){
		return;
	}
	const EntityRepository* entities = scene->GetEntityRepository();
	if(oldParent_.IsValid()){
		scene->GetTransformHierarchyRef()->SetParent(entities->GetRef(child_),entities->GetRef(oldParent_));
	} else{
		scene->GetTransformHierarchyRef()->ClearParent(entities->GetRef(child_));
	}
	if(Scale* scale = scene->GetComponent<Scale>(child_)){ scale->value = oldScale_; }
	if(Rotate* rotate = scene->GetComponent<Rotate>(child_)){ rotate->value = oldRotate_; }
	if(Translate* translate = scene->GetComponent<Translate>(child_)){ translate->value = oldTranslate_; }
}

// ==========================================
// ChangeEditEntityCommand
// ==========================================

ChangeEditEntityCommand::ChangeEditEntityCommand(EntityInspectorArea* _inspectorArea,const OriGine::EntityHandle& _toHandle,const OriGine::EntityHandle& _fromHandle)
	: inspectorArea_(_inspectorArea),toHandle_(_toHandle),fromHandle_(_fromHandle){}

void ChangeEditEntityCommand::Execute(){
	inspectorArea_->SetEditEntityHandle(toHandle_);

	if(!toHandle_.IsValid()){
		return;
	}
	Scene* currentScene = inspectorArea_->GetParentWindow()->GetCurrentScene();
	Entity* toEntity    = currentScene->GetEntityRepositoryRef()->GetEntity(toHandle_);
	// 一覧のクリックから実行までの間に消えることがある
	if(!toEntity){
		return;
	}
	inspectorArea_->SetEditEntityName(toEntity->GetDataType());
}

void ChangeEditEntityCommand::Undo(){
	inspectorArea_->SetEditEntityHandle(fromHandle_);

	Scene* currentScene = inspectorArea_->GetParentWindow()->GetCurrentScene();
	Entity* fromEntity  = currentScene->GetEntityRepositoryRef()->GetEntity(fromHandle_);
	if(!fromEntity){
		LOG_DEBUG("FromEntity is nullptr.");
		return;
	}
	inspectorArea_->SetEditEntityName(fromEntity->GetDataType());
}

// ==========================================
// ChangeEntityUniquenessCommand
// ==========================================

void ChangeEntityUniquenessCommand::Execute(){
	auto* currentScene = inspectorArea_->GetParentWindow()->GetCurrentScene();
	Entity* entity     = currentScene->GetEntity(entityHandle_);

	if(!entity){
		LOG_ERROR("Entity not found. \n Handle '{}' \n",uuids::to_string(entityHandle_.uuid));
		return;
	}

	if(newValue_){
		currentScene->RegisterUniqueEntity(entity);
	} else{
		currentScene->UnregisterUniqueEntity(entity);
	}
}

void ChangeEntityUniquenessCommand::Undo(){
	auto currentScene = inspectorArea_->GetParentWindow()->GetCurrentScene();
	Entity* entity    = currentScene->GetEntity(entityHandle_);

	if(!entity){
		LOG_ERROR("Entity not found. \n  Handle : {} \n",uuids::to_string(entityHandle_.uuid));
		return;
	}

	if(oldValue_){
		currentScene->RegisterUniqueEntity(entity);
	} else{
		currentScene->UnregisterUniqueEntity(entity);
	}
}

// ==========================================
// ChangeEntityShouldSaveCommand
// ==========================================

void ChangeEntityShouldSaveCommand::Execute(){
	auto currentScene = inspectorArea_->GetParentWindow()->GetCurrentScene();
	Entity* entity    = currentScene->GetEntity(entityHandle_);

	if(!entity){
		LOG_ERROR("Entity not found. \n  Handle : {} \n",uuids::to_string(entityHandle_.uuid));
		return;
	}

	entity->SetShouldSave(newValue_);
}

void ChangeEntityShouldSaveCommand::Undo(){
	auto currentScene = inspectorArea_->GetParentWindow()->GetCurrentScene();
	Entity* entity    = currentScene->GetEntity(entityHandle_);

	if(!entity){
		LOG_ERROR("Entity not found. \n  Handle : {} \n",uuids::to_string(entityHandle_.uuid));
		return;
	}

	entity->SetShouldSave(oldValue_);
}

// ==========================================
// ChangeEntityNameCommand
// ==========================================

ChangeEntityNameCommand::ChangeEntityNameCommand(EntityInspectorArea* _inspectorArea,const OriGine::EntityHandle& _entityHandle,const ::std::string& _newName)
	: inspectorArea_(_inspectorArea),entityHandle_(_entityHandle),newName_(_newName){
	auto* currentScene = inspectorArea_->GetParentWindow()->GetCurrentScene();
	oldName_           = currentScene->GetEntity(entityHandle_)->GetDataType();
}

void ChangeEntityNameCommand::RefreshNameField(const ::std::string& _name){
	// 名前欄は編集中の Entity を切り替えた時にしか読み直さないので、undo / redo はここで書き換える
	if(inspectorArea_->GetEditEntityHandle() == entityHandle_){
		inspectorArea_->SetEditEntityName(_name);
	}
}

void ChangeEntityNameCommand::Execute(){
	auto currentScene = inspectorArea_->GetParentWindow()->GetCurrentScene();
	Entity* entity    = currentScene->GetEntity(entityHandle_);
	if(!entity){
		LOG_ERROR("ChangeEntityName::Execute: Entity with ID '{}' not found.",uuids::to_string(entityHandle_.uuid));
		return;
	}

	// UniqueEntity の場合は、名前変更後に再登録
	if(entity->IsUnique()){
		currentScene->UnregisterUniqueEntity(entity);
	}

	entity->SetDataType(newName_);
	RefreshNameField(newName_);

	if(entity->IsUnique()){
		currentScene->RegisterUniqueEntity(entity);
	}
}

void ChangeEntityNameCommand::Undo(){
	auto currentScene = inspectorArea_->GetParentWindow()->GetCurrentScene();
	Entity* entity    = currentScene->GetEntity(entityHandle_);
	if(!entity){
		LOG_ERROR("ChangeEntityName::Undo: Entity with ID '{}' not found.",uuids::to_string(entityHandle_.uuid));
		return;
	}

	// UniqueEntity の場合は、名前変更後に再登録
	if(entity->IsUnique()){
		currentScene->UnregisterUniqueEntity(entity);
	}

	entity->SetDataType(oldName_);
	RefreshNameField(oldName_);

	if(entity->IsUnique()){
		currentScene->RegisterUniqueEntity(entity);
	}
}

// ==========================================
// DeleteEntityCommand
// ==========================================

DeleteEntityCommand::DeleteEntityCommand(EntityInspectorArea* _parentArea,const EntityHandle& _entityHandle)
	: parentArea_(_parentArea),entityHandle_(_entityHandle){}

void DeleteEntityCommand::Execute(){
	auto currentScene = parentArea_->GetParentWindow()->GetCurrentScene();
	if(!currentScene){
		LOG_ERROR("DeleteEntityCommand::Execute: No current scene found.");
		return;
	}
	Entity* entity = currentScene->GetEntityRepositoryRef()->GetEntity(entityHandle_);
	if(!entity){
		LOG_ERROR("DeleteEntityCommand::Execute: Entity with ID '{}' not found.",uuids::to_string(entityHandle_.uuid));
		return;
	}


	EntityRepository* entities          = currentScene->GetEntityRepositoryRef();
	const TransformHierarchy* hierarchy = currentScene->GetTransformHierarchy();

	// 消えるのは自分と寿命の子孫全部(Scene::ExecuteDeleteEntities)。親が子より先に並ぶ
	::std::vector<EntityHandle> removed{entityHandle_};
	for(size_t i = 0; i < removed.size(); ++i){
		const auto& children = entities->GetChildren(removed[i]);
		removed.insert(removed.end(),children.begin(),children.end());
	}

	entityData_ = nlohmann::json::array();
	lifeLinks_.clear();
	unsaved_.clear();
	transformLinks_.clear();
	for(const EntityHandle& handle : removed){
		Entity* target = entities->GetEntity(handle);
		if(handle == entityHandle_ || !target->ShouldSave()){
			entityData_.push_back(SceneSerializer::CreateEntityJsonFromEntity(currentScene,target));
			if(const EntityHandle parent = entities->GetParent(handle); parent.IsValid()){
				lifeLinks_.emplace_back(handle,parent);
			}
		}
		if(!target->ShouldSave()){
			unsaved_.push_back(handle);
		}
		// 範囲の外の座標の子は、削除で親なしになり S/R/T がワールド値に書き換わる
		for(const EntityRef childRef : hierarchy->GetChildren(entities->GetRef(handle))){
			const EntityHandle child = entities->GetEntities()[childRef.index_].GetHandle();
			if(::std::find(removed.begin(),removed.end(),child) == removed.end()){
				CaptureTransformLink(transformLinks_,currentScene,child,handle);
			}
		}
	}
	currentScene->AddDeleteEntity(entityHandle_);
	LOG_DEBUG("DeleteEntityCommand::Execute: Deleted entity with ID '{}'.",uuids::to_string(entityHandle_.uuid));
}

void DeleteEntityCommand::Undo(){
	auto currentScene = parentArea_->GetParentWindow()->GetCurrentScene();
	if(!currentScene){
		LOG_ERROR("DeleteEntityCommand::Undo: No current scene found.");
		return;
	}

	// エンティティを復元。削除は遅延するので、同じフレームで undo しても Handle が空いているように先に済ませる
	currentScene->ExecuteDeleteEntities();
	SceneSerializer::BuildEntities(currentScene,entityData_,HandleAssignMode::UseSaved);
	EntityRepository* entities = currentScene->GetEntityRepositoryRef();
	if(!entities->IsAlive(entityHandle_)){
		LOG_ERROR("DeleteEntityCommand::Undo: Failed to restore entity with ID '{}'.",uuids::to_string(entityHandle_.uuid));
		return;
	}

	for(const auto& [child,parent] : lifeLinks_){
		entities->SetParent(child,parent); // 相手が居なければ何もしない
	}
	for(const EntityHandle& handle : unsaved_){
		if(entities->IsAlive(handle)){
			entities->GetEntity(handle)->SetShouldSave(false);
		}
	}
	RestoreTransformLinks(currentScene,transformLinks_);

	// 編集対象エンティティを復元したエンティティに変更
	ChangeEditEntityCommand changeEditEntity = ChangeEditEntityCommand(parentArea_,entityHandle_,parentArea_->GetEditEntityHandle());
	changeEditEntity.Execute();
	LOG_DEBUG("DeleteEntityCommand::Undo: Restored entity with ID '{}'.",uuids::to_string(entityHandle_.uuid));
}

// ==========================================
// RemoveComponentFromEditListCommand
// ==========================================

RemoveComponentFromEditListCommand::RemoveComponentFromEditListCommand(EntityInspectorArea* _parentArea,const ::std::vector<::std::string>& _componentTypeNames)
	: parentArea_(_parentArea),componentTypeNames_(_componentTypeNames){
	if(!parentArea_){
		LOG_ERROR("RemoveComponentFromEditListCommand: parentArea is null.");
		return;
	}
	entityHandle_ = parentArea_->GetEditEntityHandle();
	// 現在のコンポーネントデータを保存(Undo で値を戻すため)
	auto* scene = parentArea_->GetParentWindow()->GetCurrentScene();
	if(!scene){
		LOG_ERROR("RemoveComponentFromEditListCommand: Scene is null.");
		return;
	}
	componentData_.resize(componentTypeNames_.size());
	for(size_t i = 0; i < componentTypeNames_.size(); ++i){
		const ComponentTypeId typeId = ComponentRegistry::GetInstance()->FindTypeId(componentTypeNames_[i]);
		// 失敗したらエラーログを出す
		if(typeId == kInvalidComponentTypeId || !SceneSerializer::SaveComponentToJson(scene,entityHandle_,typeId,componentData_[i])){
			LOG_ERROR("RemoveComponentFromEditListCommand: Component '{}' can not be saved.",componentTypeNames_[i]);
		}
	}
}

void RemoveComponentFromEditListCommand::Execute(){
	if(!parentArea_){
		LOG_ERROR("RemoveComponentFromEditListCommand: parentArea is null.");
		return;
	}
	auto* scene = parentArea_->GetParentWindow()->GetCurrentScene();
	if(!scene){
		LOG_ERROR("RemoveComponentFromEditListCommand: Scene is null.");
		return;
	}

	// 姿勢の型を外すと、自分と子の親子が切れる(Scene::RemoveComponentById)。Parent の削除は componentData_ で戻る
	transformLinks_.clear();
	const EntityRepository* entities    = scene->GetEntityRepository();
	const TransformHierarchy* hierarchy = scene->GetTransformHierarchy();
	const bool removesPose              = ::std::any_of(componentTypeNames_.begin(),componentTypeNames_.end(),[](const ::std::string& _name){
		const ComponentTypeId typeId = ComponentRegistry::GetInstance()->FindTypeId(_name);
		return typeId != kInvalidComponentTypeId && PoseComponentMask().test(typeId);
	});
	if(removesPose && entities->IsAlive(entityHandle_)){
		const EntityRef self = entities->GetRef(entityHandle_);
		const auto handleOf  = [&](EntityRef _ref){ return entities->GetEntities()[_ref.index_].GetHandle(); };
		if(const EntityRef parent = hierarchy->GetParent(self); parent.IsValid()){
			CaptureTransformLink(transformLinks_,scene,entityHandle_,handleOf(parent));
		}
		for(const EntityRef child : hierarchy->GetChildren(self)){
			CaptureTransformLink(transformLinks_,scene,handleOf(child),entityHandle_);
		}
	}
	for(const ::std::string& typeName : componentTypeNames_){
		scene->RemoveComponent(typeName,entityHandle_);
	}
}

void RemoveComponentFromEditListCommand::Undo(){
	if(!parentArea_){
		LOG_ERROR("RemoveComponentFromEditListCommand: parentArea is null.");
		return;
	}
	auto* scene = parentArea_->GetParentWindow()->GetCurrentScene();
	if(!scene){
		LOG_ERROR("RemoveComponentFromEditListCommand: Scene is null.");
		return;
	}
	for(size_t i = 0; i < componentTypeNames_.size(); ++i){
		// 姿勢の型は1つ付け直すと4つ揃うので、2つ目からは値を読み込むだけになる
		const ComponentTypeId typeId = ComponentRegistry::GetInstance()->FindTypeId(componentTypeNames_[i]);
		const bool restored          = typeId != kInvalidComponentTypeId && scene->GetComponentMask(entityHandle_).test(typeId)
			? SceneSerializer::LoadComponentFromJson(scene,entityHandle_,typeId,componentData_[i])
			: SceneSerializer::RestoreComponent(scene,entityHandle_,componentTypeNames_[i],componentData_[i]);
		if(!restored){
			LOG_ERROR("RemoveComponentFromEditListCommand: Component '{}' can not be restored.",componentTypeNames_[i]);
		}
	}
	RestoreTransformLinks(scene,transformLinks_);
}

// ==========================================
// AddComponentTypeNamesCommand
// ==========================================

void AddComponentTypeNamesCommand::Execute(){
	parentArea_->AddComponentTypeName(componentTypeName_);
}

void AddComponentTypeNamesCommand::Undo(){
	parentArea_->RemoveComponentTypeName(componentTypeName_);
}

// ==========================================
// RemoveComponentTypeNamesCommand
// ==========================================

void RemoveComponentTypeNamesCommand::Execute(){
	parentArea_->RemoveComponentTypeName(componentTypeName_);
}

void RemoveComponentTypeNamesCommand::Undo(){
	parentArea_->AddComponentTypeName(componentTypeName_);
}

// ==========================================
// ClearComponentTypeNamesCommand
// ==========================================

void ClearComponentTypeNamesCommand::Execute(){
	componentTypeNames_ = parentArea_->GetComponentTypeNames();
	parentArea_->ClearComponentTypeNames();
	LOG_DEBUG("ClearComponentTypeNamesCommand::Execute: Cleared component type names.");
}

void ClearComponentTypeNamesCommand::Undo(){
	parentArea_->SetComponentTypeNames(componentTypeNames_);
	LOG_DEBUG("ClearComponentTypeNamesCommand::Undo: Restored component type names.");
}

// ==========================================
// SetComponentTargetEntitiesCommand
// ==========================================

SetComponentTargetEntitiesCommand::SetComponentTargetEntitiesCommand(SelectAddComponentArea* _parentArea,const ::std::list<OriGine::EntityHandle>& _targets)
	: parentArea_(_parentArea),targetEntityHandles_(_targets){
	previousTargetEntityHandles_ = parentArea_->GetTargetEntityHandles();
}

void SetComponentTargetEntitiesCommand::Execute(){
	parentArea_->SetTargetEntityHandles(targetEntityHandles_);
}

void SetComponentTargetEntitiesCommand::Undo(){
	parentArea_->SetTargetEntityHandles(previousTargetEntityHandles_);
}

// ==========================================
// ClearComponentTargetEntitiesCommand
// ==========================================

ClearComponentTargetEntitiesCommand::ClearComponentTargetEntitiesCommand(SelectAddComponentArea* _parentArea)
	: parentArea_(_parentArea){
	previousTargetEntityHandles_ = parentArea_->GetTargetEntityHandles();
}

void ClearComponentTargetEntitiesCommand::Execute(){
	parentArea_->ClearTarget();
}

void ClearComponentTargetEntitiesCommand::Undo(){
	parentArea_->SetTargetEntityHandles(previousTargetEntityHandles_);
}

// ==========================================
// RemoveComponentForEntityCommand
// ==========================================

RemoveComponentForEntityCommand::RemoveComponentForEntityCommand(Scene* _scene,const ::std::string& _componentTypeName,const EntityHandle& _entityHandle)
	: scene_(_scene),componentTypeName_(_componentTypeName),entityHandle_(_entityHandle){
	if(!scene_){
		LOG_ERROR("RemoveComponentForEntityCommand: Scene is null.");
		return;
	}

	if(entityHandle_.IsValid()){
		Entity* entity = scene_->GetEntityRepositoryRef()->GetEntity(entityHandle_);
		if(!entity){
			LOG_ERROR("RemoveComponentForEntityCommand: Entity with ID '{}' not found.",uuids::to_string(entityHandle_.uuid));
			return;
		}
		const ComponentTypeId typeId = ComponentRegistry::GetInstance()->FindTypeId(componentTypeName_);
		if(typeId == kInvalidComponentTypeId || !SceneSerializer::SaveComponentToJson(scene_,entityHandle_,typeId,componentData_)){
			LOG_ERROR("RemoveComponentForEntityCommand: Component '{}' can not be saved.",componentTypeName_);
		}
	}
}

void RemoveComponentForEntityCommand::Execute(){
	if(!scene_){
		LOG_ERROR("RemoveComponentForEntityCommand::Execute: Scene is null.");
		return;
	}
	Entity* entity = scene_->GetEntityRepositoryRef()->GetEntity(entityHandle_);
	if(!entity){
		LOG_ERROR("RemoveComponentForEntityCommand::Execute: Entity with ID '{}' not found.",uuids::to_string(entityHandle_.uuid));
		return;
	}
	scene_->RemoveComponent(componentTypeName_,entityHandle_);
}

void RemoveComponentForEntityCommand::Undo(){
	if(!scene_){
		LOG_ERROR("RemoveComponentForEntityCommand::Undo: Scene is null.");
		return;
	}
	Entity* entity = scene_->GetEntityRepositoryRef()->GetEntity(entityHandle_);
	if(!entity){
		LOG_ERROR("RemoveComponentForEntityCommand::Undo: Entity with ID '{}' not found.",uuids::to_string(entityHandle_.uuid));
		return;
	}
	if(!scene_->AddComponent(componentTypeName_,entityHandle_)){
		LOG_ERROR("RemoveComponentForEntityCommand::Undo: Component '{}' can not be restored.",componentTypeName_);
		return;
	}
	const ComponentTypeId typeId = ComponentRegistry::GetInstance()->FindTypeId(componentTypeName_);
	SceneSerializer::LoadComponentFromJson(scene_,entityHandle_,typeId,componentData_);
}

#endif // _DEBUG
