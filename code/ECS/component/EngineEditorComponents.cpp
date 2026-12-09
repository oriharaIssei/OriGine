#include "EngineEditorComponents.h"

#include "component/ComponentRegistry.h"

#include "component/effect/post/OutlineComponent.h"
#include "component/effect/post/SmoothingEffectParam.h"
#include "component/material/Material.h"
#include "component/renderer/ModelMeshRenderer.h"
#include "component/transform/Transform2d.h"

namespace OriGine {

void RegisterEngineEditorComponents() {
    ComponentRegistry* componentRegistry = ComponentRegistry::GetInstance();

    // RegisterComponent<T>() の実体化はこの翻訳単位(OriGine.dll)で起きる。
    // 型ごとの理由は EngineEditorComponents.h のクラスコメント参照。
    componentRegistry->RegisterComponent<Transform2d>();
    componentRegistry->RegisterComponent<OutlineComponent>();
    componentRegistry->RegisterComponent<SmoothingEffectParam>();
    // ModelMeshRenderer と、そのメッシュごとの子 Entity が持つ Material。子 Entity を AddComponent<Material> で作るため、
    // 登録が要る(未登録だと AddComponent が失敗する)。Archetype は実際に使われた型の組にしか作られないので、
    // 登録だけではベンチ用シーンの処理は変わらない
    componentRegistry->RegisterComponent<Material>();
    componentRegistry->RegisterComponent<ModelMeshRenderer>();
}

} // namespace OriGine
