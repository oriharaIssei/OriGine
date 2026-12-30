#include "EngineEditorComponents.h"

#include "component/ComponentRegistry.h"

#include "component/material/light/DirectionalLight.h"
#include "component/material/light/PointLight.h"
#include "component/material/light/SpotLight.h"
#include "component/material/Material.h"
#include "component/renderer/ModelMeshRenderer.h"
#include "component/renderer/NoRaytracingTag.h"
#include "component/renderer/OverlayTag.h"
#include "component/renderer/primitive/BoxRenderer.h"
#include "component/renderer/primitive/CylinderRenderer.h"
#include "component/renderer/primitive/PlaneRenderer.h"
#include "component/renderer/primitive/RingRenderer.h"
#include "component/renderer/primitive/SphereRenderer.h"
#include "component/transform/CameraTransform.h"
#include "component/transform/Transform2d.h"
#include "system/collision/CollisionPushBackSystem.h"
#include "system/initialize/CameraInitialize.h"
#include "system/render/TexturedMeshRenderSystem.h"
#include "system/render/TexturedMeshRenderSystemWithoutRaytracing.h"
#include "system/SystemRegistry.h"

namespace OriGine {

void RegisterEngineEditorComponents() {
    ComponentRegistry* componentRegistry = ComponentRegistry::GetInstance();

    // RegisterComponent<T>() の実体化はこの翻訳単位(OriGine.dll)で起きる。
    // 型ごとの理由は EngineEditorComponents.h のクラスコメント参照。
    componentRegistry->RegisterComponent<Transform2d>();
    componentRegistry->RegisterComponent<CameraTransform>();
    // ModelMeshRenderer と、そのメッシュごとの子 Entity が持つ Material。子 Entity を AddComponent<Material> で作るため、
    // 登録が要る(未登録だと AddComponent が失敗する)。Archetype は実際に使われた型の組にしか作られないので、
    // 登録だけではベンチ用シーンの処理は変わらない
    componentRegistry->RegisterComponent<Material>();
    componentRegistry->RegisterComponent<ModelMeshRenderer>();
    // 描画システムの対象を振り分けるタグ(フィールド無し)。エディタで付け外しできるように登録する
    componentRegistry->RegisterComponent<OverlayTag>();
    componentRegistry->RegisterComponent<NoRaytracingTag>();
    // モデル描画の2システムが読む残りの型
    componentRegistry->RegisterComponent<BoxRenderer>();
    componentRegistry->RegisterComponent<SphereRenderer>();
    componentRegistry->RegisterComponent<PlaneRenderer>();
    componentRegistry->RegisterComponent<RingRenderer>();
    componentRegistry->RegisterComponent<CylinderRenderer>();
    componentRegistry->RegisterComponent<DirectionalLight>();
    componentRegistry->RegisterComponent<PointLight>();
    componentRegistry->RegisterComponent<SpotLight>();
}

void RegisterEngineRenderSystems() {
    SystemRegistry* systemRegistry = SystemRegistry::GetInstance();
    // シーンに置いたカメラは、読み込み時にこのシステムが使い始める
    systemRegistry->RegisterSystem<CameraInitialize>();
    // 衝突した相手を押し戻す。使うシーンだけがシステム一覧から選ぶ(ベンチは選ばない)
    systemRegistry->RegisterSystem<CollisionPushBackSystem>();
    systemRegistry->RegisterSystem<TexturedMeshRenderSystem>();
    systemRegistry->RegisterSystem<TexturedMeshRenderSystemWithoutRaytracing>();
}

} // namespace OriGine
