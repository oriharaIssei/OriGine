#pragma once

#include "ComponentRegistry.h"

namespace OriGine{

	/// <summary>
	/// 指定されたコンポーネント型のマスクをビルドする。
	/// </summary>
	template <typename... ComponentTypes>
	ComponentMask BuildComponentMask(){
		ComponentMask mask;
		(mask.set(GetComponentTypeId<ComponentTypes>()),...);
		return mask;
	}
}