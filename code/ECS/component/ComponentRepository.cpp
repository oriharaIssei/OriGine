#include "ComponentRepository.h"

/// ECS
// component
#include "component/ComponentRegistry.h"

/// profiler
#include "profiler/CallCounter.h"

/// logger
#include "logger/Logger.h"

using namespace OriGine;

OriGine::ComponentRepository::ComponentRepository(ChunkAllocator* _chunkAllocator) : chunkAllocator_(_chunkAllocator){}
OriGine::ComponentRepository::~ComponentRepository(){}

void OriGine::ComponentRepository::ResetArchetypes(){
	archetypes_.clear();
	nameToArchetypeId_.clear();
	maskToArchetypeId_.clear();
}

Archetype* OriGine::ComponentRepository::GetArchetype(const std::string& _name){
	auto itr = nameToArchetypeId_.find(_name);
	return itr == nameToArchetypeId_.end() ? nullptr : archetypes_[itr->second].get();
}

Archetype* OriGine::ComponentRepository::GetArchetype(const ComponentMask& _mask){
	auto itr = maskToArchetypeId_.find(_mask);
	return itr == maskToArchetypeId_.end() ? nullptr : archetypes_[itr->second].get();
}

bool OriGine::ComponentRepository::RemoveEntityFromArchetype(EntityRepository& _entityRepository,EntityId _entityId){
	EntityRecord* record = _entityRepository.GetRecordRef(_entityId);
	if(!record || !record->archetype_){
		LOG_ERROR("RemoveEntityFromArchetype: Entity is not stored in an Archetype. id: {0}",_entityId);
		return false;
	}

	// Archetype::RemoveEntity は destruct_ しか呼ばない(移動と区別できないため)ので、消える Entity の Finalize はここで明示的に呼ぶ
	FinalizeEntityComponents(*record);

	// Archetype::RemoveEntity が書き換える前に、削除対象の位置を控える(穴埋め先として使う)
	Archetype* archetype = record->archetype_;
	Chunk* targetChunk = record->chunk_;
	uint32_t targetIndex = record->indexInChunk_;

	MovedEntityInfo moved = archetype->RemoveEntity(targetChunk,targetIndex);
	if(!moved.succeeded){
		// 引数不正で何も削除されていない。Record を無効化すると、データが残ったまま見えなくなる
		return false;
	}

	// 穴埋めで末尾の Entity が削除対象の位置へ動いた場合、その Entity の Record を新しい位置にする
	if(moved.hasMoved){
		EntityRecord* movedRecord = _entityRepository.GetRecordRef(moved.movedEntityId);
		if(movedRecord){
			movedRecord->chunk_ = targetChunk;
			movedRecord->indexInChunk_ = targetIndex;
		} else{
			LOG_ERROR("RemoveEntityFromArchetype: moved EntityId out of range. id: {0}",moved.movedEntityId);
		}
	}

	*record = EntityRecord{};
	return true;
}

void OriGine::ComponentRepository::FinalizeEntityComponents(const EntityRecord& _record){
	Archetype* archetype = _record.archetype_;
	if(!archetype || !_record.chunk_ || _record.indexInChunk_ >= _record.chunk_->entityCount_){
		return;
	}
	for(const auto& info : archetype->componentInfos_){
		if(info.finalize_){
			info.finalize_(_record.chunk_->buffer_ + archetype->componentOffsets_[info.typeId_] + info.size_ * _record.indexInChunk_);
		}
	}
}

void OriGine::ComponentRepository::FinalizeAllComponents(){
	for(auto& archetype : archetypes_){
		for(Chunk* chunk : archetype->chunks_){
			for(uint32_t i = 0; i < chunk->entityCount_; ++i){
				FinalizeEntityComponents(EntityRecord{archetype.get(),chunk,i});
			}
		}
	}
}

void* OriGine::ComponentRepository::GetComponentRaw(EntityRepository& _entityRepository,const EntityHandle& _handle,ComponentTypeId _typeId){
	const EntityRecord* record = _entityRepository.GetRecord(_handle);
	if(!record || !record->archetype_){
		return nullptr;
	}
	return record->archetype_->GetComponentRaw(*record,_typeId);
}

bool OriGine::ComponentRepository::AddComponentToEntityById(EntityRepository& _entityRepository,EntityId _entityId,ComponentTypeId _typeId){
	EntityRecord* record = _entityRepository.GetRecordRef(_entityId);
	if(_typeId >= kMaxComponentTypes || !record){
		LOG_ERROR("AddComponentToEntityById: invalid type id or EntityId. id: {0}",_entityId);
		return false;
	}

	ComponentMask mask;
	Archetype* src = record->archetype_;
	if(src){
		if(src->componentMask_.test(_typeId)){
			LOG_WARN("AddComponentToEntityById: Entity already has the component. id: {0}",_entityId);
			return false;
		}
		mask = src->componentMask_;
	}
	mask.set(_typeId);
	Archetype* dst = GetOrCreateArchetype(mask);
	if(!dst){
		return false;
	}
	if(!src){
		// 引数なしの AddEntity は全ての型を既定構築する
		return AddEntityToArchetype(_entityRepository,_entityId,dst);
	}

	Chunk* srcChunk = record->chunk_;
	const uint32_t srcIndex = record->indexInChunk_;
	// 延期型を指定しない: 自分にしか無い型(= 追加する型)は MoveEntityFrom が既定構築する
	EntityMoveResult moved = dst->MoveEntityFrom(*src,srcChunk,srcIndex,_entityId);
	if(!moved.succeeded){
		return false;
	}
	ApplyMove(_entityRepository,_entityId,moved,srcChunk,srcIndex);
	return true;
}

bool OriGine::ComponentRepository::RemoveComponentFromEntityById(EntityRepository& _entityRepository,EntityId _entityId,ComponentTypeId _typeId){
	EntityRecord* record = _entityRepository.GetRecordRef(_entityId);
	if(_typeId >= kMaxComponentTypes || !record || !record->archetype_){
		LOG_WARN("RemoveComponentFromEntity: Entity is not stored in an Archetype. id: {0}",_entityId);
		return false;
	}
	Archetype* src = record->archetype_;
	if(!src->componentMask_.test(_typeId)){
		LOG_WARN("RemoveComponentFromEntity: Entity does not have the component. id: {0}",_entityId);
		return false;
	}
	if(src->componentMask_.count() == 1){
		// 空 mask の Archetype は作らない。Archetype から外して Record を無効化する(Finalize は RemoveEntityFromArchetype が呼ぶ)
		return RemoveEntityFromArchetype(_entityRepository,_entityId);
	}

	ComponentMask mask = src->componentMask_;
	mask.reset(_typeId);
	Archetype* dst = GetOrCreateArchetype(mask);
	if(!dst){
		return false;
	}

	// 外す型だけ Finalize する。残る型は移動(move_)するだけで、Finalize しない(移動で二重 Finalize になるため)
	for(const auto& info : src->componentInfos_){
		if(info.typeId_ == _typeId && info.finalize_){
			info.finalize_(record->chunk_->buffer_ + src->componentOffsets_[_typeId] + info.size_ * record->indexInChunk_);
		}
	}

	Chunk* srcChunk = record->chunk_;
	const uint32_t srcIndex = record->indexInChunk_;
	EntityMoveResult moved = dst->MoveEntityFrom(*src,srcChunk,srcIndex,_entityId);
	if(!moved.succeeded){
		return false;
	}
	ApplyMove(_entityRepository,_entityId,moved,srcChunk,srcIndex);
	return true;
}

Archetype* OriGine::ComponentRepository::GetOrCreateArchetype(const ComponentMask& _mask){
	if(Archetype* found = GetArchetype(_mask)){
		return found;
	}
	if(_mask.none()){
		LOG_ERROR("GetOrCreateArchetype: mask is empty.");
		return nullptr;
	}

	auto archetype = std::make_unique<Archetype>(chunkAllocator_);
	std::vector<ComponentInfo> infos;
	for(uint32_t id = 0; id < kMaxComponentTypes; ++id){
		if(_mask.test(id)){
			infos.push_back(ComponentInfoRegistry::GetComponentInfo(id));
		}
	}
	// 未登録の型は空 Info が返り、CalculateLayout が弾く
	if(!archetype->CalculateLayout(infos)){
		LOG_ERROR("GetOrCreateArchetype: layout failed.");
		return nullptr;
	}

	std::string name = "auto_" + _mask.to_string();
	if(nameToArchetypeId_.find(name) != nameToArchetypeId_.end()){
		LOG_ERROR("GetOrCreateArchetype: name collision. name: {0}",name);
		return nullptr;
	}
	const uint32_t archetypeId = static_cast<uint32_t>(archetypes_.size());
	Archetype* result = archetype.get();
	archetypes_.push_back(std::move(archetype));
	nameToArchetypeId_[name] = archetypeId;
	maskToArchetypeId_[_mask] = archetypeId;
	return result;
}

void OriGine::ComponentRepository::ApplyMove(EntityRepository& _entityRepository,EntityId _entityId,const EntityMoveResult& _result,Chunk* _srcChunk,uint32_t _srcIndex){
	if(EntityRecord* record = _entityRepository.GetRecordRef(_entityId)){
		*record = _result.record;
	}
	// 移動元で末尾の Entity が穴(_srcChunk,_srcIndex)へ動いていたら、その Record も書き換える
	if(_result.srcMoved.hasMoved){
		if(EntityRecord* movedRecord = _entityRepository.GetRecordRef(_result.srcMoved.movedEntityId)){
			movedRecord->chunk_ = _srcChunk;
			movedRecord->indexInChunk_ = _srcIndex;
		} else{
			LOG_ERROR("ApplyMove: moved EntityId out of range. id: {0}",_result.srcMoved.movedEntityId);
		}
	}
}
