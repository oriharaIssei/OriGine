#include "test/ModelHierarchyTests.h"

/// stl
#include <format>
#include <unordered_map>

/// externals
#include <nlohmann/json.hpp>

/// ECS
#include "chunk/ChunkAllocator.h"
#include "component/ComponentRegistry.h"
#include "component/material/Material.h"
#include "component/renderer/ModelMeshRenderer.h"
#include "component/transform/EmbeddedTransform.h"
#include "component/transform/Transform.h"
#include "entity/EntityRepository.h"
#include "scene/Scene.h"
#include "scene/SceneSerializer.h"

using namespace OriGine;

namespace OriGine::Test {

namespace {

void Check(TestCaseResult& _r, bool _ok, const std::string& _what) {
    _r.passed &= _ok;
    _r.diagnosticLines.push_back(std::format("[{}] {}", _ok ? "ok  " : "FAIL", _what));
}

/// <summary>
/// 通常は FrameWork が RegisterEngineEditorComponents で登録済み。未登録で単体実行された場合に備える
/// (型の登録は起動時1回の処理で、ここで足してもほかのスイートの型IDは動かない: 採番は追記だけ)
/// </summary>
template <typename T>
void EnsureRegistered() {
    if (!ComponentRegistry::GetInstance()->IsComponentRegistered<T>()) {
        ComponentRegistry::GetInstance()->RegisterComponent<T>();
    }
}

void EnsureTypesRegistered() {
    EnsureRegistered<Material>();
    EnsureRegistered<ModelMeshRenderer>();
}

/// <summary>メッシュ数 _meshCount の ModelMeshRenderer を持つ親 Entity を作る。メッシュは GPU なしの空メッシュ</summary>
EntityHandle MakeModelEntity(Scene& _scene, int32_t _meshCount) {
    EntityHandle host = _scene.CreateEntity("Model");
    _scene.AddComponent<ModelMeshRenderer>(host);
    ModelMeshRenderer* renderer = _scene.GetComponent<ModelMeshRenderer>(host);
    renderer->AddModel("dir", ""); // fileName が空だと Initialize が読み込みを試みない(GPU・ファイルなしで済む)
    for (int32_t i = 0; i < _meshCount; ++i) {
        renderer->PushBackMesh(TextureColorMesh{});
    }
    renderer->ResizeTransformBuffer2MeshGroupSize();
    renderer->ResizeMaterialBuffer2MeshGroupSize();
    return host;
}

/// <summary>_parent の子として Material を持つ Entity を作り、メッシュ _meshIndex の Material として結ぶ</summary>
EntityHandle AddMaterialChild(Scene& _scene, const EntityHandle& _parent, int32_t _meshIndex, float _shininess) {
    EntityHandle child = _scene.CreateEntity("Material");
    _scene.GetEntityRepositoryRef()->SetParent(child, _parent);
    _scene.AddComponent<Material>(child);
    _scene.GetComponent<Material>(child)->shininess_ = _shininess;
    _scene.GetComponent<ModelMeshRenderer>(_parent)->SetMaterialHandle(_meshIndex, child);
    return child;
}

nlohmann::json ToJson(const Material& _m) {
    nlohmann::json j;
    to_json(j, _m); // friend 宣言だけの to_json なので、修飾なしで ADL に見つけさせる
    return j;
}

nlohmann::json DefaultTransformJson() {
    nlohmann::json j;
    to_json(j, Transform{});
    return j;
}

/// <summary>親子の基本操作: 付け替え、順序、循環の拒否、どちらかが消えたときの後始末</summary>
TestCaseResult Hierarchy_Basics() {
    TestCaseResult r;
    EntityRepository er;
    er.Initialize();

    EntityHandle p = er.CreateEntity("P");
    EntityHandle a = er.CreateEntity("A");
    EntityHandle b = er.CreateEntity("B");
    EntityHandle g = er.CreateEntity("G");
    EntityHandle q = er.CreateEntity("Q");

    Check(r, !er.HasHierarchy(), "no hierarchy initially");
    Check(r, er.SetParent(a, p) && er.SetParent(b, p) && er.SetParent(g, a), "SetParent succeeds");
    Check(r, er.HasHierarchy(), "HasHierarchy after SetParent");
    Check(r, er.GetParent(a) == p && er.GetParent(g) == a && !er.GetParent(p).IsValid(), "GetParent");
    Check(r, er.GetChildren(p).size() == 2 && er.GetChildren(p)[0] == a && er.GetChildren(p)[1] == b, "GetChildren keeps insertion order");

    Check(r, !er.SetParent(p, g), "cycle (p under its grandchild) is rejected");
    Check(r, !er.SetParent(p, p), "self parent is rejected");
    Check(r, !er.SetParent(a, EntityHandle{}), "unknown parent is rejected");
    Check(r, er.GetParent(a) == p, "rejected SetParent leaves the tree unchanged");

    Check(r, er.SetParent(a, q) && er.GetChildren(p).size() == 1 && er.GetChildren(q).size() == 1, "re-parenting moves the child");

    // 子を消すと親の子リストから外れる
    er.RemoveEntity(g);
    Check(r, er.GetChildren(a).empty(), "removing a child detaches it from the parent's list");

    // 親を単体で消すと、残った子は親なしに戻る(宙ぶらりんの親を残さない)
    er.RemoveEntity(q);
    Check(r, !er.GetParent(a).IsValid(), "removing the parent clears the child's parent");
    return r;
}

/// <summary>Scene の削除要求で、親と一緒に子・孫も(コンポーネントごと)消える</summary>
TestCaseResult Hierarchy_ParentDeleteCascades() {
    TestCaseResult r;
    EnsureTypesRegistered();
    ChunkAllocator alloc(4);
    Scene scene("hierarchy-test", &alloc);
    scene.InitializeECS();

    EntityHandle host = MakeModelEntity(scene, 2);
    EntityHandle c0   = AddMaterialChild(scene, host, 0, 1.f);
    EntityHandle c1   = AddMaterialChild(scene, host, 1, 2.f);
    EntityHandle other = scene.CreateEntity("Other");
    scene.AddComponent<Material>(other);

    auto* er = scene.GetEntityRepositoryRef();
    Check(r, er->GetChildren(host).size() == 2, "host has two Material children");

    int32_t materialCount = 0;
    scene.ForEachComponent<Material>([&](const EntityHandle&, Material&) { ++materialCount; });
    Check(r, materialCount == 3, std::format("3 Materials before delete (got {})", materialCount));

    scene.AddDeleteEntity(host);
    scene.ExecuteDeleteEntities();

    Check(r, !er->IsAlive(host) && !er->IsAlive(c0) && !er->IsAlive(c1), "host and both children are gone");
    Check(r, er->IsAlive(other), "an unrelated entity survives");
    materialCount = 0;
    scene.ForEachComponent<Material>([&](const EntityHandle&, Material&) { ++materialCount; });
    Check(r, materialCount == 1, std::format("only the unrelated Material remains (got {})", materialCount));
    return r;
}

/// <summary>作成 -> 保存 -> 読み込み(保存ハンドルを使う / 新しく振る)で、子 Entity と「メッシュ -> 子」の対応が復元される</summary>
TestCaseResult ModelRenderer_ChildMaterial_SaveLoad() {
    TestCaseResult r;
    EnsureTypesRegistered();
    ChunkAllocator allocA(4);
    Scene sceneA("save-source", &allocA);
    sceneA.InitializeECS();

    // メッシュ3つ: 0 と 2 が同じ Material(共有)、1 は別の Material
    EntityHandle host = MakeModelEntity(sceneA, 3);
    EntityHandle c0   = AddMaterialChild(sceneA, host, 0, 11.f);
    EntityHandle c1   = AddMaterialChild(sceneA, host, 1, 22.f);
    sceneA.GetComponent<ModelMeshRenderer>(host)->SetMaterialHandle(2, c0);

    nlohmann::json sceneJson = SceneSerializer::CreateSceneJsonFromScene(&sceneA);
    Check(r, sceneJson.contains("Entities") && sceneJson["Entities"].size() == 1, "children are not saved as top-level entities");
    const nlohmann::json& hostJson = sceneJson["Entities"][0];
    Check(r, hostJson.contains("Children") && hostJson["Children"].size() == 2, "children are nested under the parent");
    Check(r, hostJson["Components"].contains("ModelMeshRenderer") && hostJson["Components"]["ModelMeshRenderer"].is_object(), "ModelMeshRenderer is saved as one object (not an array)");
    Check(r, !hostJson["Components"].contains("Material"), "the parent has no Material of its own");

    auto verify = [&](Scene& _scene, const char* _label, bool _sameHandles) {
        auto* er = _scene.GetEntityRepositoryRef();
        EntityHandle loadedHost;
        for (const Entity& e : er->GetEntities()) {
            if (e.IsAlive() && e.GetDataType() == "Model") {
                loadedHost = e.GetHandle();
            }
        }
        Check(r, loadedHost.IsValid(), std::format("{}: parent entity restored", _label));
        if (!loadedHost.IsValid()) {
            return;
        }
        Check(r, (loadedHost == host) == _sameHandles, std::format("{}: handles {} as expected", _label, _sameHandles ? "kept" : "regenerated"));

        const std::vector<EntityHandle> children = er->GetChildren(loadedHost); // 参照のままだと、親の削除で対応表ごと消えて dangling になるのでコピーする
        Check(r, children.size() == 2, std::format("{}: two children restored (got {})", _label, children.size()));
        auto* renderer = _scene.GetComponent<ModelMeshRenderer>(loadedHost);
        Check(r, renderer && renderer->GetMaterialHandleCount() == 3, std::format("{}: 3 per-mesh material links restored", _label));
        if (!renderer || renderer->GetMaterialHandleCount() != 3 || children.size() != 2) {
            return;
        }
        Check(r, renderer->GetModelCount() == 1 && renderer->GetModels()[0].directory == "dir", std::format("{}: models array restored", _label));
        Check(r, renderer->GetMaterialHandle(0) == children[0] && renderer->GetMaterialHandle(1) == children[1] && renderer->GetMaterialHandle(2) == children[0],
            std::format("{}: mesh -> child correspondence (shared Material kept shared)", _label));
        for (const EntityHandle& child : children) {
            Check(r, er->GetParent(child) == loadedHost, std::format("{}: child's parent is the host", _label));
        }
        Material* m0 = renderer->FindMaterial(&_scene, 0);
        Material* m1 = renderer->FindMaterial(&_scene, 1);
        Material* m2 = renderer->FindMaterial(&_scene, 2);
        Check(r, m0 && m0->shininess_ == 11.f && m1 && m1->shininess_ == 22.f && m2 == m0, std::format("{}: Material values reached through the links", _label));
        Check(r, FindMeshMaterial(&_scene, loadedHost, 1) == m1, std::format("{}: FindMeshMaterial resolves the same child Material", _label));

        // 親を消すと復元した子も消える
        _scene.AddDeleteEntity(loadedHost);
        _scene.ExecuteDeleteEntities();
        Check(r, !er->IsAlive(children[0]) && !er->IsAlive(children[1]), std::format("{}: children die with the parent", _label));
    };

    ChunkAllocator allocB(4);
    Scene sceneB("load-saved", &allocB);
    sceneB.InitializeECS();
    SceneSerializer::BuildSceneFromJson(&sceneB, sceneJson, HandleAssignMode::UseSaved);
    verify(sceneB, "UseSaved", true);

    ChunkAllocator allocC(4);
    Scene sceneC("load-new", &allocC);
    sceneC.InitializeECS();
    SceneSerializer::BuildSceneFromJson(&sceneC, sceneJson, HandleAssignMode::GenerateNew);
    verify(sceneC, "GenerateNew", false);
    return r;
}

/// <summary>旧形式(同型の配列)の JSON: 型内配列と子 Entity へ変換され、先頭だけに切り捨てられない</summary>
TestCaseResult LegacyJson_ConvertsToArraysAndChildren() {
    TestCaseResult r;
    const std::string h1 = "00000000-0000-4000-8000-000000000001";
    const std::string h2 = "00000000-0000-4000-8000-000000000002";
    const std::string h3 = "00000000-0000-4000-8000-000000000003";
    const std::string h4 = "00000000-0000-4000-8000-000000000004";

    auto legacyMaterial = [&](const std::string& _handle, float _shininess) {
        nlohmann::json m = ToJson(Material{});
        m["shininess"]   = _shininess;
        m["Handle"]      = _handle; // 旧 ComponentHandle(素の uuid 文字列)
        return m;
    };
    auto legacyRenderer = [&](const std::string& _file, std::initializer_list<std::string> _materials) {
        nlohmann::json j = {{"directory", "legacyDir"}, {"fileName", _file}, {"isRender", true}, {"blendMode", 1},
            {"transformBufferDatas", nlohmann::json::array()}, {"materialIndexDatas", nlohmann::json::array()}, {"textureFilePath", nlohmann::json::array()}};
        for (const auto& handle : _materials) {
            j["transformBufferDatas"].push_back(DefaultTransformJson());
            j["materialIndexDatas"].push_back({{"Handle", handle}});
            j["textureFilePath"].push_back("tex_" + handle.substr(handle.size() - 1));
        }
        j["Handle"] = "00000000-0000-4000-8000-0000000000ff"; // 旧 ComponentHandle(無視される)
        return j;
    };
    auto legacyEntity = [&](const std::string& _fileA, const std::string& _fileB) {
        nlohmann::json e;
        e["Name"]       = "LegacyModel";
        e["isUnique"]   = false;
        e["Systems"]    = nlohmann::json::array();
        e["Components"] = {
            {"ModelMeshRenderer", nlohmann::json::array({legacyRenderer(_fileA, {h1, h2}), legacyRenderer(_fileB, {h2, h3})})},
            {"Material", nlohmann::json::array({legacyMaterial(h1, 1.f), legacyMaterial(h2, 2.f), legacyMaterial(h3, 3.f), legacyMaterial(h4, 4.f)})}};
        return e;
    };

    // --- JSON だけの変換(Scene を使わない) ---
    {
        nlohmann::json converted = SceneSerializer::NormalizeLegacyEntityJson(legacyEntity("a.obj", "b.obj"));
        const nlohmann::json& comps = converted["Components"];
        Check(r, comps["ModelMeshRenderer"].is_object(), "[json] ModelMeshRenderer array became one object");
        Check(r, comps["ModelMeshRenderer"]["models"].size() == 2
                     && comps["ModelMeshRenderer"]["models"][0]["fileName"] == "a.obj"
                     && comps["ModelMeshRenderer"]["models"][1]["fileName"] == "b.obj",
            "[json] both renderers' models are kept in order (not truncated to the first)");
        Check(r, comps["ModelMeshRenderer"]["transformBufferDatas"].size() == 4 && comps["ModelMeshRenderer"]["textureFilePath"].size() == 4,
            "[json] per-mesh arrays are concatenated (4 meshes)");
        Check(r, converted.contains("Children") && converted["Children"].size() == 3, "[json] 3 referenced Materials became 3 child entities");
        Check(r, comps.contains("Material") && comps["Material"].is_object() && comps["Material"]["shininess"] == 4.f,
            "[json] the unreferenced Material stays on the entity itself");

        // 変換後の ModelMeshRenderer JSON を、そのまま ModelMeshRenderer に読み込める(GPU なし)
        ModelMeshRenderer renderer;
        from_json(comps["ModelMeshRenderer"], renderer);
        Check(r, renderer.GetModelCount() == 2 && renderer.GetModels()[1].fileName == "b.obj", "[json] from_json restores the models array");
        Check(r, renderer.GetMaterialHandleCount() == 4, "[json] from_json restores 4 per-mesh material links");
        if (renderer.GetMaterialHandleCount() == 4) {
            const auto handleOf = [](const std::string& _s) { return EntityHandle(uuids::uuid::from_string(_s).value()); };
            Check(r, renderer.GetMaterialHandle(0) == handleOf(h1) && renderer.GetMaterialHandle(1) == handleOf(h2)
                         && renderer.GetMaterialHandle(2) == handleOf(h2) && renderer.GetMaterialHandle(3) == handleOf(h3),
                "[json] legacy ComponentHandle strings are read as the child Entity handles");
        }
        // 変換結果の子 Entity の Handle は、メッシュが指す Material の旧 Handle と同じ
        Check(r, converted["Children"][0]["Handle"]["uuid"] == h1 && converted["Children"][2]["Handle"]["uuid"] == h3, "[json] child Handle == legacy Material Handle");

        // 現行形式(オブジェクト)はそのまま通る
        nlohmann::json again = SceneSerializer::NormalizeLegacyEntityJson(converted);
        Check(r, again == converted, "[json] converting an already-current entity is a no-op");
    }
    // SpriteRenderer の2個目以降は子 Entity になる
    {
        nlohmann::json e;
        e["Name"]       = "LegacySprites";
        e["isUnique"]   = false;
        e["Systems"]    = nlohmann::json::array({{{"SystemCategory", 0}, {"SystemName", "SpriteRenderSystem"}}}); // 旧形式。読み捨てられる
        e["Components"] = {{"SpriteRenderer", nlohmann::json::array({{{"tag", 0}}, {{"tag", 1}}, {{"tag", 2}}})}};
        nlohmann::json converted = SceneSerializer::NormalizeLegacyEntityJson(e);
        Check(r, converted["Components"]["SpriteRenderer"].is_object() && converted["Components"]["SpriteRenderer"]["tag"] == 0, "[json] first SpriteRenderer stays on the entity");
        Check(r, converted["Children"].size() == 2 && converted["Children"][1]["Components"]["SpriteRenderer"]["tag"] == 2,
            "[json] extra SpriteRenderers become children");
    }

    // --- Scene に読み込む(ファイル名は空にして、モデルの読み込みを避ける) ---
    {
        EnsureTypesRegistered();
        ChunkAllocator alloc(4);
        Scene scene("legacy-load", &alloc);
        scene.InitializeECS();

        nlohmann::json entities = nlohmann::json::array();
        entities.push_back(legacyEntity("", ""));
        nlohmann::json sceneJson = {{"Entities", entities}};
        SceneSerializer::BuildSceneFromJson(&scene, sceneJson);

        auto* er = scene.GetEntityRepositoryRef();
        EntityHandle host;
        for (const Entity& e : er->GetEntities()) {
            if (e.IsAlive() && e.GetDataType() == "LegacyModel") {
                host = e.GetHandle();
            }
        }
        Check(r, host.IsValid(), "[scene] legacy entity was built");
        if (host.IsValid()) {
            auto* renderer       = scene.GetComponent<ModelMeshRenderer>(host);
            const auto& children = er->GetChildren(host);
            Check(r, renderer && renderer->GetModelCount() == 2 && children.size() == 3, "[scene] 2 models in one renderer, 3 child Material entities");
            Material* hostMaterial = scene.GetComponent<Material>(host);
            Check(r, hostMaterial && hostMaterial->shininess_ == 4.f, "[scene] the entity's own Material is the unreferenced one");
            if (renderer && children.size() == 3 && renderer->GetMaterialHandleCount() == 4) {
                // メッシュ i -> 旧 Material: 0:h1, 1:h2, 2:h2, 3:h3
                const float expected[4] = {1.f, 2.f, 2.f, 3.f};
                bool ok                 = true;
                for (int32_t i = 0; i < 4; ++i) {
                    Material* m = renderer->FindMaterial(&scene, i);
                    ok &= (m && m->shininess_ == expected[i]);
                }
                Check(r, ok, "[scene] every mesh resolves to the legacy Material it pointed at");
            }
        }
    }
    return r;
}

/// <summary>MeshHandle は {持ち主 EntityHandle, meshIndex} をキーに unordered_map で引ける</summary>
TestCaseResult MeshHandle_KeyedByEntityHandle() {
    TestCaseResult r;
    EnsureTypesRegistered();
    ChunkAllocator alloc(4);
    Scene scene("meshhandle", &alloc);
    scene.InitializeECS();

    EntityHandle hostA = MakeModelEntity(scene, 3);
    EntityHandle hostB = MakeModelEntity(scene, 2);
    auto* rendererA    = scene.GetComponent<ModelMeshRenderer>(hostA);
    auto* rendererB    = scene.GetComponent<ModelMeshRenderer>(hostB);
    // hostEntityHandle_ は Initialize が設定する(AddComponent 時点で呼ばれている)
    Check(r, rendererA->GetHostEntityHandle() == hostA && rendererB->GetHostEntityHandle() == hostB, "renderer remembers its owner Entity");

    std::unordered_map<MeshHandle, int32_t> blasLike;
    for (const MeshHandle& h : rendererA->GetAllMeshHandles()) {
        blasLike[h] = 100 + static_cast<int32_t>(h.meshIndex);
    }
    for (const MeshHandle& h : rendererB->GetAllMeshHandles()) {
        blasLike[h] = 200 + static_cast<int32_t>(h.meshIndex);
    }
    Check(r, blasLike.size() == 5, std::format("5 distinct keys (3 + 2 meshes), got {}", blasLike.size()));
    Check(r, blasLike.at(rendererA->GetMeshHandle(2)) == 102 && blasLike.at(rendererB->GetMeshHandle(1)) == 201, "lookup by (EntityHandle, meshIndex)");
    Check(r, rendererA->GetMeshHandle(1).handle == hostA && rendererA->GetMeshHandle(1).meshIndex == 1, "MeshHandle holds owner EntityHandle + meshIndex");
    Check(r, !(rendererA->GetMeshHandle(0) == rendererB->GetMeshHandle(0)), "same meshIndex on different owners are different keys");
    MeshHandle missing{hostA, 9};
    Check(r, blasLike.find(missing) == blasLike.end(), "unknown (owner, index) is not found");
    return r;
}

/// <summary>
/// EmbeddedTransform の worldMat が「正規化した回転の Affine」と「それに親の行列を掛けた値」に一致すること
/// </summary>
TestCaseResult EmbeddedTransform_UpdateMatrix() {
    TestCaseResult result;

    const Vec3f scale(2.f, 3.f, 4.f);
    const Quaternion rotate(0.f, 2.f, 0.f, 2.f); // わざと非正規
    const Vec3f translate(1.f, 2.f, 3.f);
    const Matrix4x4 local  = MakeMatrix4x4::Affine(scale, Quaternion::Normalize(rotate), translate);
    const Matrix4x4 parent = MakeMatrix4x4::Affine(Vec3f(1.f, 2.f, 1.f), Quaternion::Normalize(Quaternion(1.f, 0.f, 0.f, 1.f)), Vec3f(10.f, 0.f, 0.f));

    auto equals = [](const Matrix4x4& _a, const Matrix4x4& _b) {
        for (int row = 0; row < 4; ++row) {
            for (int col = 0; col < 4; ++col) {
                if (std::abs(_a[row][col] - _b[row][col]) > 1e-5f) {
                    return false;
                }
            }
        }
        return true;
    };

    EmbeddedTransform transform;
    transform.scale     = scale;
    transform.rotate    = rotate;
    transform.translate = translate;

    transform.UpdateMatrix();
    Check(result, equals(transform.worldMat, local), "no parent: worldMat == Affine(normalized rotate)");

    transform.UpdateMatrix(&parent);
    Matrix4x4 expected = local;
    expected *= parent;
    Check(result, equals(transform.worldMat, expected), "with parent: worldMat == Affine * parent");

    return result;
}

} // namespace

std::vector<TestCaseEntry> MakeModelHierarchyTestCases() {
    return {
        {"Hierarchy_Basics", Hierarchy_Basics},
        {"Hierarchy_ParentDeleteCascades", Hierarchy_ParentDeleteCascades},
        {"ModelRenderer_ChildMaterial_SaveLoad", ModelRenderer_ChildMaterial_SaveLoad},
        {"LegacyJson_ConvertsToArraysAndChildren", LegacyJson_ConvertsToArraysAndChildren},
        {"MeshHandle_KeyedByEntityHandle", MeshHandle_KeyedByEntityHandle},
        {"EmbeddedTransform_UpdateMatrix", EmbeddedTransform_UpdateMatrix},
    };
}

} // namespace OriGine::Test
