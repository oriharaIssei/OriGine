#include "ComponentInfoRegistry.h"

#include "logger/Logger.h"

using namespace OriGine;

std::unordered_map<ComponentTypeId,ComponentInfo> ComponentInfoRegistry::componentInfoMap_ = std::unordered_map<ComponentTypeId,ComponentInfo>{};

void ComponentInfoRegistry::RegisterComponentInfo(const ComponentTypeId& _id, const ComponentInfo& _info){
	componentInfoMap_[_id] = _info;
}


const ComponentInfo& ComponentInfoRegistry::GetComponentInfo(const ComponentTypeId& _id){
	// operator[] だと未登録IDを黙って挿入してしまうので find で引く
	auto itr = componentInfoMap_.find(_id);
	if(itr == componentInfoMap_.end()){
		LOG_ERROR("ComponentInfoRegistry: ComponentInfo not registered. id: {}",_id);
		static const ComponentInfo kEmptyInfo{kInvalidComponentTypeId,0,0,nullptr,nullptr,nullptr};
		return kEmptyInfo;
	}
	return itr->second;
}

bool ComponentInfoRegistry::HasComponentInfo(const ComponentTypeId& _id){
	return componentInfoMap_.find(_id) != componentInfoMap_.end();
}

void ComponentInfoRegistry::Clear(){
	componentInfoMap_.clear();
}