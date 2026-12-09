#pragma once

/// engine
#include "scene/Scene.h"

/// ECS
#include "ECS/HandleAssignMode.h"

namespace OriGine {

	/// <summary>
	/// 「名前から SceneJsonRegistry に登録済みの JSON を引いて構築する」入口だけを持つ。
	/// JSON と Scene / Entity / Component の変換そのものは SceneSerializer の責務。
	/// </summary>
	class SceneFactory{
	public:
		/// <summary>
		/// シーン名を指定して、レジストリ(無ければファイル)から JSON を引き、シーン内容を構築する.
		/// </summary>
		/// <returns>成功した場合は true</returns>
		bool BuildSceneByName(Scene* _scene,const std::string& _sceneName);

		/// <summary>
		/// 登録済みのエンティティテンプレートから、指定したシーン内にエンティティを構築する.
		/// </summary>
		/// <returns>生成されたエンティティへのポインタ。テンプレートが無ければ nullptr</returns>
		Entity* BuildEntityFromTemplate(Scene* _scene,const std::string& _templateTypeName,HandleAssignMode _assignMode = HandleAssignMode::UseSaved);
	};

} // namespace OriGine
