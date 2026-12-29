#pragma once

/// stl
#include <vector>

/// ECS
#include "system/transform/TransformHierarchy.h"

/// DLL境界
#include "OriGineApi.h"

namespace OriGine {

/// <summary>
/// 全 Entity の Matrix を S/R/T と親の行列から作り直す。
/// ISystem にせず Scene が直接持つのは、シーンファイルへの登録忘れで全部の行列が止まるのを避けるため
/// </summary>
class ORIGINE_API TransformSystem final {
public:
    void Update(EntityRepository& _entityRepository, ComponentRepository& _componentRepository, TransformHierarchy& _hierarchy);

private:
    std::vector<EntityRef> broken_; // 走査中に構造を変えられないので、壊れた項目はここに溜めて後で直す
};

} // namespace OriGine
