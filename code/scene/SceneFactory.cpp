#include "SceneFactory.h"

/// engine
#define RESOURCE_DIRECTORY
#include "EngineInclude.h"

#include "scene/SceneJsonRegistry.h"
#include "scene/SceneSerializer.h"

using namespace OriGine;

/// <summary>
/// 指定されたシーン名に基づいて、レジストリから取得した JSON データを展開しシーンを構築する.
/// </summary>
bool SceneFactory::BuildSceneByName(Scene* _scene,const std::string& _sceneName){
	auto registry              = SceneJsonRegistry::GetInstance();
	const nlohmann::json* json = registry->GetSceneJson(_sceneName);

	if(!json){
		LOG_ERROR("BuildSceneByName: JSONが登録されていません: {}",_sceneName);

		// loadを試みる
		registry->LoadScene(_sceneName,kApplicationResourceDirectory + '/' + std::string(kSceneJsonFolder));
		json = registry->GetSceneJson(_sceneName);
		if(!json){
			LOG_ERROR("BuildSceneByName: JSONのロードに失敗しました: {}",_sceneName);
			return false;
		}
	}

	SceneSerializer::BuildSceneFromJson(_scene,*json);
	return true;
}

/// <summary>
/// 登録済みのエンティティテンプレート名を使用して、シーン内に新しいエンティティを生成する.
/// Handleは常に新規生成される.
/// </summary>
Entity* SceneFactory::BuildEntityFromTemplate(Scene* _scene,const std::string& _templateTypeName,HandleAssignMode _assignMode){
	auto registry              = SceneJsonRegistry::GetInstance();
	const nlohmann::json* json = registry->GetEntityTemplate(_templateTypeName);
	if(!json){
		LOG_ERROR("BuildEntityFromTemplate: エンティティテンプレートが登録されていません: {}",_templateTypeName);
		return nullptr;
	}
	return SceneSerializer::BuildEntity(_scene,*json,_assignMode);
}
