#pragma once

/// stl
#include <cstdint>
#include <unordered_map>
/// engine
// ecs
#include "ComponentInfo.h"
#include "ComponentTypeId.h"
#include "OriGineApi.h"

namespace OriGine{

/// <summary>
/// Componentの型情報を統合して管理する
/// </summary>
class ORIGINE_API ComponentInfoRegistry{
public:
	/// <summary>
	/// 情報の登録
	/// </summary>
	/// <param name="_id"></param>
	/// <param name="_info"></param>
	static void RegisterComponentInfo(const ComponentTypeId& _id, const ComponentInfo& _info);

	/// <summary>
	/// 情報のクリア
	/// </summary>
	static void Clear();

	/// <summary>
	/// 情報の取得
	/// </summary>
	/// <param name="_id"></param>
	/// <returns></returns>
	static const ComponentInfo& GetComponentInfo(const ComponentTypeId& _id);

	template <typename ComponentType>
	static const ComponentInfo& GetComponentInfo();

	/// <summary>
	/// 登録済みか(GetComponentInfo と違い、未登録でもログを出さない。ロード時に未登録型を読み飛ばす判定用)
	/// </summary>
	static bool HasComponentInfo(const ComponentTypeId& _id);

private:
	static std::unordered_map<ComponentTypeId,ComponentInfo> componentInfoMap_;
};

}