#include "ResolveEntityReferences.h"

/// stl
#include <string>
#include <utility>
#include <vector>

/// engine
#include "scene/SceneFactory.h"
#include "scene/SceneJsonRegistry.h"

/// ECS
#include "system/QuerySystem.h"
/// component
#include "component/EntityReferenceList.h"

using namespace OriGine;

ResolveEntityReferences::ResolveEntityReferences() : ISystem(SystemCategory::Initialize) {}

/// <summary>
/// 初期化
/// </summary>
void ResolveEntityReferences::Initialize() {}

/// <summary>
/// 終了処理
/// </summary>
void ResolveEntityReferences::Finalize() {}

/// <summary>
/// EntityReferenceList を持つ全 Entity について、参照先の Entity ファイルを読み込む
/// </summary>
void ResolveEntityReferences::Update() {
    // Entity の生成は Archetype の構造変更で Chunk が動くため、走査の中では行えない。
    // 先に読み込み対象のファイル一覧だけを集め(コピー)、走査を終えてから生成する
    std::vector<std::pair<std::string, std::string>> entityFiles;
    QueryDetail::ForEachRow<EntityReferenceList>(*GetComponentRepository(), [&entityFiles](EntityId, EntityReferenceList& _entityRefList) {
        const auto& fileList = _entityRefList.GetEntityFileList();
        entityFiles.insert(entityFiles.end(), fileList.begin(), fileList.end());
    });
    if (entityFiles.empty()) {
        return;
    }

    SceneFactory sceneFactory{};

    // EntityReferenceListに登録されているEntityファイルを読み込む
    for (const auto& [directory, filename] : entityFiles) {
        Entity* loadedEntity = sceneFactory.BuildEntityFromTemplate(GetScene(), filename);
        if (!loadedEntity) { // 読み込まれていなかったら、読みに行く
            if (!SceneJsonRegistry::GetInstance()->LoadEntityTemplate(directory, filename)) {
                LOG_ERROR("Failed to load entity template from file '{}/{}'.", directory, filename);
                continue;
            }
            loadedEntity = sceneFactory.BuildEntityFromTemplate(GetScene(), filename);
        }
        loadedEntity->SetShouldSave(false); // 読み込んだEntityは保存しない
    }
}
