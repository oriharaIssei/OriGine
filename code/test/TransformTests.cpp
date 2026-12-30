#include "test/TransformTests.h"

/// stl
#include <algorithm>
#include <cmath>
#include <format>
#include <fstream>
#include <random>
#include <string>

/// externals
#include <nlohmann/json.hpp>

#include "Engine.h"

/// ECS
#include "chunk/ChunkAllocator.h"
#include "component/collision/CollisionPushBackInfo.h"
#include "component/collision/collider/AABBCollider.h"
#include "component/collision/collider/OBBCollider.h"
#include "component/collision/collider/SphereCollider.h"
#include "component/physics/Rigidbody.h"
#include "component/transform/TransformComponents.h"
#include "scene/Scene.h"
#include "scene/SceneSerializer.h"
#include "system/collision/CollisionCheckPairFunc.h"
#include "system/collision/CollisionCheckSystem.h"
#include "system/collision/CollisionPushBackSystem.h"
#include "system/movement/MoveSystemByRigidBody.h"
#include "system/transform/TransformHierarchy.h"

/// util
#include "util/globalVariables/GlobalVariables.h"

#ifdef ORIGINE_EDITOR_ENABLED
#include "editor/IEditor.h"
#endif

using namespace OriGine;

namespace OriGine::Test {

namespace {

void Check(TestCaseResult& _r, bool _ok, const std::string& _what) {
    _r.passed &= _ok;
    _r.diagnosticLines.push_back(std::format("[{}] {}", _ok ? "ok  " : "FAIL", _what));
}

bool Near(const Matrix4x4& _a, const Matrix4x4& _b) {
    for (int i = 0; i < 4; ++i) {
        for (int j = 0; j < 4; ++j) {
            if (std::fabs(_a[i][j] - _b[i][j]) > 1e-3f * (std::max)(1.f, std::fabs(_b[i][j]))) {
                return false;
            }
        }
    }
    return true;
}

bool Near(const Vec3f& _a, const Vec3f& _b) {
    return Vec3f::Length(_a - _b) <= 1e-3f;
}

EntityRef RefOf(Scene& _scene, const EntityHandle& _handle) {
    return _scene.GetEntityRepository()->GetRef(_handle);
}

EntityHandle MakePose(Scene& _scene, const Vec3f& _translate = {}, const Quaternion& _rotate = {0.f, 0.f, 0.f, 1.f}, const Vec3f& _scale = {1.f, 1.f, 1.f}) {
    EntityHandle handle = _scene.CreateEntity("Pose");
    _scene.AddComponents<Scale, Rotate, Translate, Matrix>(handle);
    _scene.GetComponent<Scale>(handle)->value     = _scale;
    _scene.GetComponent<Rotate>(handle)->value    = _rotate;
    _scene.GetComponent<Translate>(handle)->value = _translate;
    return handle;
}

bool SetParent(Scene& _scene, const EntityHandle& _child, const EntityHandle& _parent) {
    return _scene.GetTransformHierarchyRef()->SetParent(RefOf(_scene, _child), RefOf(_scene, _parent));
}

Matrix4x4 World(Scene& _scene, const EntityHandle& _handle) {
    return _scene.GetComponent<Matrix>(_handle)->value;
}

/// <summary>テスト側が持つ親子関係。parent は nodes の添字(-1 は親なし)</summary>
struct OracleNode {
    EntityHandle handle;
    int parent = -1;
    bool alive = true;
};

/// <summary>素朴な再帰。ローカル値は Component を正とし、親子関係はテスト側の記録を使う</summary>
Matrix4x4 Expected(Scene& _scene, const std::vector<OracleNode>& _nodes, int _index) {
    const EntityHandle& handle = _nodes[_index].handle;
    const Matrix4x4 local      = MakeMatrix4x4::Affine(
        _scene.GetComponent<Scale>(handle)->value,
        Quaternion::Normalize(_scene.GetComponent<Rotate>(handle)->value),
        _scene.GetComponent<Translate>(handle)->value);
    return _nodes[_index].parent < 0 ? local : local * Expected(_scene, _nodes, _nodes[_index].parent);
}

int Depth(const std::vector<OracleNode>& _nodes, int _index) {
    return _nodes[_index].parent < 0 ? 0 : 1 + Depth(_nodes, _nodes[_index].parent);
}

bool IsSelfOrDescendant(const std::vector<OracleNode>& _nodes, int _index, int _of) {
    for (int i = _index; i >= 0; i = _nodes[i].parent) {
        if (i == _of) {
            return true;
        }
    }
    return false;
}

/// <summary>全 Entity の行列・深さと、深さごとの配列の件数を正解と比べる。戻り値は食い違いの数</summary>
int CountMismatches(Scene& _scene, const std::vector<OracleNode>& _nodes) {
    const TransformHierarchy* hierarchy = _scene.GetTransformHierarchy();
    int mismatches                      = 0;
    size_t parented                     = 0;
    for (int i = 0; i < static_cast<int>(_nodes.size()); ++i) {
        if (!_nodes[i].alive) {
            continue;
        }
        const int depth = Depth(_nodes, i);
        parented += depth > 0;
        const bool hasParent = _scene.GetComponent<Parent>(_nodes[i].handle) != nullptr;
        if (hasParent != (depth > 0) || hierarchy->GetDepth(RefOf(_scene, _nodes[i].handle)) != static_cast<uint32_t>(depth)
            || !Near(World(_scene, _nodes[i].handle), Expected(_scene, _nodes, i))) {
            ++mismatches;
        }
    }
    size_t listed = 0;
    for (const auto& level : hierarchy->GetLevels()) {
        listed += level.size();
    }
    return mismatches + (listed != parented);
}

TestCaseResult RandomTree_MatchesRecursion() {
    TestCaseResult r;
    ChunkAllocator allocator(128);
    Scene scene("transform-oracle", &allocator);
    scene.InitializeECS();

    std::mt19937 rng(20261225);
    std::uniform_real_distribution<float> pos(-3.f, 3.f);
    std::uniform_real_distribution<float> scale(0.8f, 1.25f);
    auto randomPose = [&]() {
        return MakePose(scene,
            Vec3f(pos(rng), pos(rng), pos(rng)),
            Quaternion::Normalize(Quaternion(pos(rng), pos(rng), pos(rng), 1.f)),
            Vec3f(scale(rng), scale(rng), scale(rng)));
    };

    constexpr int kCount = 400;
    std::vector<OracleNode> nodes(kCount);
    for (auto& node : nodes) {
        node.handle = randomPose();
    }
    // 木の形は添字の小さい方を親にして決め、作成順(Entity の並び)は木と無関係になるようシャッフルする
    std::vector<int> order(kCount);
    for (int i = 0; i < kCount; ++i) {
        order[i] = i;
    }
    std::shuffle(order.begin(), order.end(), rng);
    bool linked = true;
    for (int i = 1; i < kCount; ++i) {
        // 8本は深さ7の鎖にして、深さ5以上を必ず含める
        const int parent = i < 8 ? i - 1 : static_cast<int>(rng() % i);
        if (i >= 8 && i % 5 == 0) {
            continue;
        }
        linked &= SetParent(scene, nodes[order[i]].handle, nodes[order[parent]].handle);
        nodes[order[i]].parent = order[parent];
    }
    scene.UpdateTransforms();

    int maxDepth = 0;
    for (int i = 0; i < kCount; ++i) {
        maxDepth = (std::max)(maxDepth, Depth(nodes, i));
    }
    Check(r, linked && maxDepth >= 5, std::format("tree built (max depth {})", maxDepth));
    Check(r, CountMismatches(scene, nodes) == 0, "initial tree matches recursion");

    int total           = 0;
    bool rejectionAgree = true;
    for (int step = 0; step < 300; ++step) {
        int index = static_cast<int>(rng() % nodes.size());
        while (!nodes[index].alive) {
            index = static_cast<int>(rng() % nodes.size());
        }
        int other = static_cast<int>(rng() % nodes.size());
        while (!nodes[other].alive) {
            other = static_cast<int>(rng() % nodes.size());
        }
        switch (rng() % 4) {
        case 0: { // 付け替え(循環は拒否されるはず)
            const bool expected = !IsSelfOrDescendant(nodes, other, index);
            const bool actual   = SetParent(scene, nodes[index].handle, nodes[other].handle);
            rejectionAgree &= expected == actual;
            if (actual) {
                nodes[index].parent = other;
            }
            break;
        }
        case 1: // 解除(Scene の RemoveComponent 経由)
            if (nodes[index].parent >= 0) {
                scene.RemoveComponent<Parent>(nodes[index].handle);
                nodes[index].parent = -1;
            }
            break;
        case 2: { // Entity 削除。子は親なしになる
            scene.AddDeleteEntity(nodes[index].handle);
            scene.ExecuteDeleteEntities();
            nodes[index].alive = false;
            for (auto& node : nodes) {
                if (node.parent == index) {
                    node.parent = -1;
                }
            }
            break;
        }
        default: // 空いたスロットを再利用して、生きている Entity の子にする
            OracleNode node{randomPose(), other};
            SetParent(scene, node.handle, nodes[other].handle);
            nodes.push_back(node);
            break;
        }
        scene.UpdateTransforms();
        total += CountMismatches(scene, nodes);
    }
    Check(r, rejectionAgree, "SetParent accepts exactly the non-cyclic requests");
    Check(r, total == 0, std::format("300 random edits match recursion (mismatches {})", total));
    return r;
}

TestCaseResult Vehicle_ChildrenCreatedFirst() {
    TestCaseResult r;
    ChunkAllocator allocator(16);
    Scene scene("vehicle", &allocator);
    scene.InitializeECS();

    const EntityHandle barrel  = MakePose(scene, {0.f, 0.f, 3.f});
    const EntityHandle turret  = MakePose(scene, {0.f, 2.f, 0.f});
    const EntityHandle vehicle = MakePose(scene, {10.f, 0.f, 0.f});
    SetParent(scene, barrel, turret);
    SetParent(scene, turret, vehicle);
    scene.UpdateTransforms();

    Check(r, Near(Vec3f(World(scene, barrel)[3]), Vec3f(10.f, 2.f, 3.f)), "barrel is correct after ONE update");
    Check(r, scene.GetTransformHierarchy()->GetDepth(RefOf(scene, barrel)) == 2, "barrel depth 2");
    return r;
}

TestCaseResult Cycle_And_Self_Rejected() {
    TestCaseResult r;
    ChunkAllocator allocator(16);
    Scene scene("cycle", &allocator);
    scene.InitializeECS();

    const EntityHandle a = MakePose(scene);
    const EntityHandle b = MakePose(scene);
    const EntityHandle c = MakePose(scene);
    const EntityHandle noPose = scene.CreateEntity("NoPose");
    SetParent(scene, b, a);
    SetParent(scene, c, b);

    Check(r, !SetParent(scene, a, a), "self is rejected");
    Check(r, !SetParent(scene, a, c), "descendant as parent is rejected");
    Check(r, !SetParent(scene, a, noPose) && !SetParent(scene, noPose, a), "entity without pose is rejected");
    Check(r, !scene.GetComponent<Parent>(a) && !scene.GetComponent<Parent>(noPose), "rejected calls add no Parent");

    scene.AddComponent<Translate>(noPose);
    Check(r, scene.GetComponent<Scale>(noPose) && scene.GetComponent<Rotate>(noPose) && scene.GetComponent<Matrix>(noPose), "adding one pose type adds all four");
    return r;
}

TestCaseResult ParentRemoved_ChildKeepsWorldPose() {
    TestCaseResult r;
    ChunkAllocator allocator(16);
    Scene scene("orphan", &allocator);
    scene.InitializeECS();

    // 親は一様スケールにする(せん断が出ないので、S/R/T に分解し直しても行列が一致する)
    const Quaternion turn      = Quaternion::Normalize(Quaternion(0.f, 0.7f, 0.f, 0.7f));
    const EntityHandle parent  = MakePose(scene, {5.f, 0.f, 0.f}, turn, {2.f, 2.f, 2.f});
    const EntityHandle child   = MakePose(scene, {1.f, 2.f, 3.f}, turn);
    const EntityHandle grand   = MakePose(scene, {0.f, 1.f, 0.f});
    const EntityHandle another = MakePose(scene, {0.f, 0.f, 1.f});
    SetParent(scene, child, parent);
    SetParent(scene, grand, child);
    SetParent(scene, another, parent);
    scene.UpdateTransforms();
    const Matrix4x4 childWorld = World(scene, child);
    const Matrix4x4 grandWorld = World(scene, grand);

    scene.AddDeleteEntity(parent);
    scene.ExecuteDeleteEntities();
    scene.UpdateTransforms();

    Check(r, !scene.GetComponent<Parent>(child) && !scene.GetComponent<Parent>(another), "children became roots");
    Check(r, Near(World(scene, child), childWorld) && Near(World(scene, grand), grandWorld), "world pose is kept");
    Check(r, scene.GetTransformHierarchy()->GetDepth(RefOf(scene, grand)) == 1, "grandchild depth 2 -> 1");

    // 拡大率 0(非表示などに使う)の子も、位置と大きさを保って外れる
    const EntityHandle flat = MakePose(scene, {0.f, 0.f, 1.f}, turn, {0.f, 0.f, 0.f});
    SetParent(scene, flat, child);
    scene.UpdateTransforms();
    const Matrix4x4 flatWorld = World(scene, flat);
    scene.RemoveComponent<Parent>(flat);
    scene.UpdateTransforms();
    Check(r, Near(World(scene, flat), flatWorld), "zero-scale child keeps its world pose");

    // 姿勢の型を1つ外した親も、子を手放す
    scene.RemoveComponent<Translate>(child);
    scene.UpdateTransforms();
    Check(r, !scene.GetComponent<Parent>(grand) && Near(World(scene, grand), grandWorld), "losing a pose type releases children");
    return r;
}

TestCaseResult LegacyTransformJson_Loads() {
    TestCaseResult r;
    ChunkAllocator allocator(16);
    Scene scene("legacy", &allocator);
    scene.InitializeECS();

    std::ifstream ifs("./engine/resource/test/serialize-golden/golden-current.json");
    Check(r, ifs.good(), "golden json opened");
    if (!ifs) {
        return r;
    }
    nlohmann::json golden;
    ifs >> golden;

    const EntityHandle source = scene.CreateEntity("Old");
    nlohmann::json entityJson  = SceneSerializer::CreateEntityJsonFromEntity(&scene, scene.GetEntity(source));
    entityJson["Components"]   = {{"Transform", golden.at("Transform")}};
    const EntityHandle loaded = SceneSerializer::BuildEntity(&scene, entityJson, HandleAssignMode::GenerateNew)->GetHandle();

    const bool hasPose = scene.GetComponent<Scale>(loaded) && scene.GetComponent<Rotate>(loaded)
                         && scene.GetComponent<Translate>(loaded) && scene.GetComponent<Matrix>(loaded);
    Check(r, hasPose, "old \"Transform\" becomes the four components");
    if (hasPose) {
        Check(r, Near(scene.GetComponent<Scale>(loaded)->value, Vec3f(2.f, 3.f, 4.f))
                     && Near(scene.GetComponent<Translate>(loaded)->value, Vec3f(10.f, -5.f, 2.5f))
                     && std::fabs(scene.GetComponent<Rotate>(loaded)->value[2] - 0.70710678f) < 1e-5f,
            "values are carried over");
        const nlohmann::json saved = SceneSerializer::CreateEntityJsonFromEntity(&scene, scene.GetEntity(loaded));
        Check(r, !saved["Components"].contains("Transform") && saved["Components"].contains("Translate"), "saved in the new format");
    }
    return r;
}

TestCaseResult Parent_SaveLoad_And_Remap() {
    TestCaseResult r;
    ChunkAllocator allocatorA(16);
    Scene sceneA("save", &allocatorA);
    sceneA.InitializeECS();

    const EntityHandle parent = MakePose(sceneA, {10.f, 0.f, 0.f});
    const EntityHandle child  = MakePose(sceneA, {0.f, 1.f, 0.f});
    SetParent(sceneA, child, parent);

    // 子を先に並べて、親がまだ無い状態で読み始める
    nlohmann::json batch = nlohmann::json::array();
    batch.push_back(SceneSerializer::CreateEntityJsonFromEntity(&sceneA, sceneA.GetEntity(child)));
    batch.push_back(SceneSerializer::CreateEntityJsonFromEntity(&sceneA, sceneA.GetEntity(parent)));

    ChunkAllocator allocatorB(16);
    Scene sceneB("load", &allocatorB);
    sceneB.InitializeECS();
    SceneSerializer::BuildEntities(&sceneB, batch);
    sceneB.UpdateTransforms();
    Check(r, sceneB.GetTransformHierarchy()->GetParent(RefOf(sceneB, child)) == RefOf(sceneB, parent), "parent restored");
    Check(r, Near(Vec3f(World(sceneB, child)[3]), Vec3f(10.f, 1.f, 0.f)), "world position after load");

    const std::vector<EntityHandle> copies = SceneSerializer::BuildEntities(&sceneA, batch, HandleAssignMode::GenerateNew);
    Check(r, sceneA.GetTransformHierarchy()->GetParent(RefOf(sceneA, copies[0])) == RefOf(sceneA, copies[1]), "duplicate points at the duplicated parent");
    Check(r, sceneA.GetTransformHierarchy()->GetChildren(RefOf(sceneA, parent)).size() == 1, "original parent keeps one child");

    const EntityHandle lone = SceneSerializer::BuildEntity(&sceneA, batch[0], HandleAssignMode::GenerateNew)->GetHandle();
    Check(r, sceneA.GetTransformHierarchy()->GetParent(RefOf(sceneA, lone)) == RefOf(sceneA, parent), "child duplicated alone keeps the original parent");

    // エディタの Undo: 解除して戻すと、親もローカル値も元どおり
    nlohmann::json removed;
    SceneSerializer::SaveComponentToJson(&sceneA, child, GetComponentTypeId<Parent>(), removed);
    sceneA.UpdateTransforms();
    sceneA.RemoveComponent<Parent>(child);
    SceneSerializer::RestoreComponent(&sceneA, child, "Parent", removed);
    Check(r, sceneA.GetTransformHierarchy()->GetParent(RefOf(sceneA, child)) == RefOf(sceneA, parent)
                 && Near(sceneA.GetComponent<Translate>(child)->value, Vec3f(0.f, 1.f, 0.f)),
        "remove Parent then restore");
    return r;
}

TestCaseResult ParentedCollider_WorldShape() {
    TestCaseResult r;
    ChunkAllocator allocator(16);
    Scene scene("collider", &allocator);
    scene.InitializeECS();

    const Quaternion yaw      = Quaternion::Normalize(Quaternion(0.f, 0.7f, 0.f, 0.7f));
    const Quaternion pitch    = Quaternion::Normalize(Quaternion(0.3f, 0.f, 0.f, 1.f));
    const EntityHandle parent = MakePose(scene, {10.f, 0.f, 0.f}, yaw, {2.f, 2.f, 2.f});
    const EntityHandle child  = MakePose(scene, {0.f, 1.f, 0.f}, pitch);
    SetParent(scene, child, parent);
    scene.AddComponent<OBBCollider>(child);
    scene.GetComponent<OBBCollider>(child)->GetLocalShapePtr()->center_   = {1.f, 0.f, 0.f};
    scene.GetComponent<OBBCollider>(child)->GetLocalShapePtr()->halfSize_ = {1.f, 2.f, 3.f};
    scene.UpdateTransforms();

    CollisionCheckSystem system;
    system.SetScene(&scene);
    system.Initialize();
    system.Update();
    system.Finalize();

    const Bounds::OBB& world  = scene.GetComponent<OBBCollider>(child)->GetWorldShape();
    const Quaternion expected = Quaternion::Normalize(Quaternion::Normalize(yaw) * pitch);
    Check(r, Near(world.center_, Vec3f(1.f, 0.f, 0.f) * World(scene, child)), "center uses the owner's world matrix");
    Check(r, Near(world.halfSize_, Vec3f(2.f, 4.f, 6.f)), "half size uses the world scale");
    bool sameRotation = true;
    for (int i = 0; i < 4; ++i) {
        sameRotation &= std::fabs(world.orientations_.rot[i] - expected[i]) < 1e-4f;
    }
    Check(r, sameRotation, "orientation composes the ancestor rotations");
    // 合成の順序が行列と揃っていること(一様スケールなので、行を正規化すれば純粋な回転になる)
    const Quaternion* worldRotate = scene.GetTransformHierarchy()->GetWorldRotate(RefOf(scene, child));
    const Matrix4x4 worldMatrix   = World(scene, child);
    Check(r, worldRotate && Near(worldRotate->RotateVector(Vec3f(1.f, 0.f, 0.f)), Vec3f::Normalize(Vec3f(worldMatrix[0])))
                 && Near(worldRotate->RotateVector(Vec3f(0.f, 0.f, 1.f)), Vec3f::Normalize(Vec3f(worldMatrix[2]))),
        "world rotation agrees with the world matrix");

    // 形状自身も回っている場合。軸と中心が、行列で直接変換した箱と一致すること
    const Quaternion local = Quaternion::Normalize(Quaternion(0.2f, -0.4f, 0.5f, 0.8f));
    scene.GetComponent<OBBCollider>(child)->GetLocalShapePtr()->orientations_.SetRotation(local);
    system.Initialize();
    system.Update();
    system.Finalize();
    const Bounds::OBB& rotated  = scene.GetComponent<OBBCollider>(child)->GetWorldShape();
    const Matrix4x4 shapeMatrix = MakeMatrix4x4::RotateQuaternion(local) * worldMatrix;
    bool sameAxes               = true;
    for (int i = 0; i < 3; ++i) {
        sameAxes &= Near(rotated.orientations_.axis[i], Vec3f::Normalize(Vec3f(shapeMatrix[i])));
    }
    Check(r, sameAxes, "box axes agree with the matrix when the shape itself is rotated");
    return r;
}

/// <summary>回転した箱の当たり判定。軸が逆回転になる、箱の回転を無視する、のどちらでも失敗する配置</summary>
TestCaseResult RotatedBox_Hits() {
    TestCaseResult r;
    // Z 軸まわり 30 度。細長い箱が (cos30, sin30, 0) の向きに伸びる
    const Quaternion tilt = Quaternion::Normalize(Quaternion(0.f, 0.f, 0.2588190f, 0.9659258f));
    const Vec3f along(0.8660254f, 0.5f, 0.f);
    const Vec3f across(-0.5f, 0.8660254f, 0.f);

    const auto hits = [&](const Vec3f& _position, bool _sphere) {
        ChunkAllocator allocator(16);
        Scene scene("box", &allocator);
        scene.InitializeECS();
        const CollisionCategory category("TransformTest", 1u);
        const EntityHandle box = MakePose(scene, {}, tilt);
        scene.AddComponent<OBBCollider>(box);
        scene.GetComponent<OBBCollider>(box)->GetLocalShapePtr()->halfSize_ = {5.f, 0.1f, 0.1f};
        scene.GetComponent<OBBCollider>(box)->SetCollisionCategory(category);
        const EntityHandle other = MakePose(scene, _position);
        if (_sphere) {
            scene.AddComponent<SphereCollider>(other);
            scene.GetComponent<SphereCollider>(other)->SetLocalRadius(0.1f);
            scene.GetComponent<SphereCollider>(other)->SetCollisionCategory(category);
        } else {
            scene.AddComponent<OBBCollider>(other);
            scene.GetComponent<OBBCollider>(other)->GetLocalShapePtr()->halfSize_ = {0.1f, 0.1f, 0.1f};
            scene.GetComponent<OBBCollider>(other)->SetCollisionCategory(category);
        }
        scene.UpdateTransforms();
        CollisionCheckSystem system;
        system.SetScene(&scene);
        system.Initialize();
        system.Update();
        system.Finalize();
        return !scene.GetComponent<OBBCollider>(box)->GetCollisionStateMap().empty();
    };
    for (const bool sphere : {true, false}) {
        const char* name = sphere ? "sphere" : "box";
        Check(r, hits(along * 4.f, sphere), std::format("{} on the tilted box hits", name));
        Check(r, !hits(across * 0.5f, sphere), std::format("{} beside the tilted box misses", name));
        Check(r, !hits(Vec3f(4.f, 0.f, 0.f), sphere), std::format("{} where the untilted box would be misses", name));
    }
    return r;
}

/// <summary>
/// 絞り込みを重ねた衝突判定が、全ペアを直接判定した結果と一致すること。
/// 動かしながら数フレーム回し、相手ごとの状態(Enter / Stay / Exit)も前フレームとの差から確かめる
/// </summary>
TestCaseResult CollisionSystem_MatchesBruteForce() {
    TestCaseResult r;
    std::mt19937 rng(7);
    std::uniform_real_distribution<float> unit(-1.f, 1.f);
    ChunkAllocator allocator(64);
    Scene scene("brute", &allocator);
    scene.InitializeECS();
    const CollisionCategory category("TransformTest", 1u);

    constexpr int kSpheres = 120;
    constexpr int kCount   = 200; // 残りは OBB
    std::vector<EntityHandle> handles;
    for (int i = 0; i < kCount; ++i) {
        const Quaternion rotate = Quaternion::Normalize(Quaternion(unit(rng), unit(rng), unit(rng), 1.5f));
        const EntityHandle h    = MakePose(scene, Vec3f(unit(rng), unit(rng), unit(rng)) * 12.f, rotate);
        if (i < kSpheres) {
            scene.AddComponent<SphereCollider>(h);
            scene.GetComponent<SphereCollider>(h)->SetLocalRadius(1.f + 0.5f * unit(rng));
            scene.GetComponent<SphereCollider>(h)->SetCollisionCategory(category);
        } else {
            scene.AddComponent<OBBCollider>(h);
            scene.GetComponent<OBBCollider>(h)->GetLocalShapePtr()->halfSize_ = {1.f + 0.9f * unit(rng), 1.f + 0.9f * unit(rng), 1.f + 0.9f * unit(rng)};
            scene.GetComponent<OBBCollider>(h)->SetCollisionCategory(category);
        }
        handles.push_back(h);
    }

    CollisionCheckSystem system;
    system.SetScene(&scene);
    system.Initialize();
    const auto stateOf = [&](int _a, int _b) {
        const auto& map = _a < kSpheres ? scene.GetComponent<SphereCollider>(handles[_a])->GetCollisionStateMap()
                                        : scene.GetComponent<OBBCollider>(handles[_a])->GetCollisionStateMap();
        const auto itr  = map.find(handles[_b]);
        return itr == map.end() ? CollisionState::None : itr->second;
    };

    const auto ref = [&](int _i) { return scene.GetEntityRepositoryRef()->GetRef(handles[_i]); };

    int wrong = 0, enters = 0, stays = 0, exits = 0;
    std::vector<char> previous(kCount * kCount, 0);
    for (int frame = 0; frame < 6; ++frame) {
        scene.UpdateTransforms();
        system.Update();
        for (int a = 0; a < kCount; ++a) {
            for (int b = a + 1; b < kCount; ++b) {
                bool hit = false;
                if (b < kSpheres) {
                    hit = CheckCollisionPair<>(&scene, ref(a), ref(b), scene.GetComponent<SphereCollider>(handles[a])->GetWorldShape(), scene.GetComponent<SphereCollider>(handles[b])->GetWorldShape(), nullptr, nullptr);
                } else if (a < kSpheres) {
                    hit = CheckCollisionPair<>(&scene, ref(a), ref(b), scene.GetComponent<SphereCollider>(handles[a])->GetWorldShape(), scene.GetComponent<OBBCollider>(handles[b])->GetWorldShape(), nullptr, nullptr);
                } else {
                    hit = CheckCollisionPair<>(&scene, ref(a), ref(b), scene.GetComponent<OBBCollider>(handles[a])->GetWorldShape(), scene.GetComponent<OBBCollider>(handles[b])->GetWorldShape(), nullptr, nullptr);
                }
                char& before = previous[a * kCount + b];
                const CollisionState expected = hit ? (before ? CollisionState::Stay : CollisionState::Enter)
                                                    : (before ? CollisionState::Exit : CollisionState::None);
                enters += expected == CollisionState::Enter;
                stays += expected == CollisionState::Stay;
                exits += expected == CollisionState::Exit;
                if (stateOf(a, b) != expected || stateOf(b, a) != expected) {
                    ++wrong;
                    if (wrong <= 20) {
                        Check(r, false, std::format("frame {} pair ({}, {}): expected {} got {} / {}", frame, a, b,
                            static_cast<int>(expected), static_cast<int>(stateOf(a, b)), static_cast<int>(stateOf(b, a))));
                    }
                }
                before = hit;
            }
        }
        for (const EntityHandle& h : handles) {
            scene.GetComponent<Translate>(h)->value += Vec3f(unit(rng), unit(rng), unit(rng)) * 0.4f;
        }
    }
    system.Finalize();
    Check(r, wrong == 0, std::format("{} states differ from brute force", wrong));
    Check(r, enters > 30 && stays > 30 && exits > 30, std::format("all states occurred (enter={} stay={} exit={})", enters, stays, exits));
    return r;
}

/// <summary>親のいる Entity でも、速度と押し戻しがワールド基準で効くこと</summary>
TestCaseResult ParentedPhysics_MovesInWorldSpace() {
    TestCaseResult r;
    ChunkAllocator allocator(16);
    Scene scene("physics", &allocator);
    scene.InitializeECS();

    const Quaternion yaw      = Quaternion::Normalize(Quaternion(0.1f, 0.7f, 0.f, 0.7f));
    const EntityHandle parent = MakePose(scene, {10.f, 0.f, 0.f}, yaw, {2.f, 3.f, 0.5f});
    const EntityHandle child  = MakePose(scene, {0.f, 1.f, 0.f});
    const EntityHandle lone   = MakePose(scene, {1.f, 2.f, 3.f});
    SetParent(scene, child, parent);
    for (const EntityHandle& handle : {child, lone}) {
        scene.AddComponent<Rigidbody>(handle);
        scene.GetComponent<Rigidbody>(handle)->SetVelocity(Vec3f(1.f, -2.f, 3.f));
        scene.AddComponent<CollisionPushBackInfo>(handle);
    }
    scene.UpdateTransforms();
    const Vec3f childBefore = Vec3f(World(scene, child)[3]);
    const Vec3f loneBefore  = Vec3f(World(scene, lone)[3]);

    DeltaTimer* timer = Engine::GetInstance()->GetDeltaTimer();
    if (!timer) {
        Check(r, false, "Engine has no DeltaTimer; MoveSystem can not run");
        return r;
    }
    const float previous = timer->GetDeltaTime();
    timer->SetDeltaTime(0.1f);
    MoveSystemByRigidBody move;
    move.SetScene(&scene);
    move.Update();
    timer->SetDeltaTime(previous);
    scene.UpdateTransforms();
    const Vec3f moved = scene.GetComponent<Rigidbody>(lone)->GetRealVelocity();
    Check(r, moved.length() > 0.01f, "the body actually moved");
    Check(r, Near(Vec3f(World(scene, lone)[3]) - loneBefore, moved), "parentless body moves by its velocity");
    Check(r, Near(Vec3f(World(scene, child)[3]) - childBefore, moved), "parented body moves by the same amount in world space");

    const Vec3f childMoved = Vec3f(World(scene, child)[3]);
    CollisionPushBackInfo::Info info;
    info.pushBackType = CollisionPushBackType::PushBack;
    info.collVec      = Vec3f(0.5f, 0.25f, -1.f);
    scene.GetComponent<CollisionPushBackInfo>(child)->AddCollisionInfo(scene.GetEntityRepositoryRef()->GetRef(lone), info);
    CollisionPushBackSystem pushBack;
    pushBack.SetScene(&scene);
    pushBack.Update();
    scene.UpdateTransforms();
    Check(r, Near(Vec3f(World(scene, child)[3]) - childMoved, info.collVec), "push-back is applied in world space");

    // 反射: 反発係数は自分と相手の大きいほう。相手の Rigidbody を引けていないと 0 のままになる
    info.pushBackType = CollisionPushBackType::Reflect;
    info.collVec      = Vec3f(0.f, 0.5f, 0.f);
    scene.GetComponent<CollisionPushBackInfo>(child)->ClearInfo();
    scene.GetComponent<CollisionPushBackInfo>(child)->AddCollisionInfo(scene.GetEntityRepositoryRef()->GetRef(lone), info);
    scene.GetComponent<Rigidbody>(child)->SetVelocity(Vec3f(1.f, -2.f, 3.f));
    scene.GetComponent<Rigidbody>(lone)->SetRestitution(1.f);
    pushBack.Update();
    Check(r, Near(scene.GetComponent<Rigidbody>(child)->GetVelocity(), Vec3f(1.f, 2.f, 3.f)), "reflection uses the other body's restitution");
    return r;
}

/// <summary>1フレームで壁を通り抜けた球も当たりになること(判定は前フレームからの移動線分で行う)</summary>
TestCaseResult FastSphere_HitsWallItPassed() {
    TestCaseResult r;
    const auto hits = [](const Vec3f& _position, const Vec3f& _moved) {
        ChunkAllocator allocator(16);
        Scene scene("swept", &allocator);
        scene.InitializeECS();
        const CollisionCategory category("TransformTest", 1u);
        const EntityHandle wall = MakePose(scene);
        scene.AddComponent<AABBCollider>(wall);
        scene.GetComponent<AABBCollider>(wall)->GetLocalShapePtr()->halfSize = {0.1f, 5.f, 5.f};
        scene.GetComponent<AABBCollider>(wall)->SetCollisionCategory(category);
        const EntityHandle ball = MakePose(scene, _position);
        scene.AddComponent<SphereCollider>(ball);
        scene.GetComponent<SphereCollider>(ball)->SetLocalRadius(0.1f);
        scene.GetComponent<SphereCollider>(ball)->SetCollisionCategory(category);
        scene.AddComponent<Rigidbody>(ball);
        scene.GetComponent<Rigidbody>(ball)->SetRealVelocity(_moved);
        scene.UpdateTransforms();
        CollisionCheckSystem system;
        system.SetScene(&scene);
        system.Initialize();
        system.Update();
        system.Finalize();
        return !scene.GetComponent<SphereCollider>(ball)->GetCollisionStateMap().empty();
    };
    Check(r, hits(Vec3f(3.f, 1.f, 1.f), Vec3f(6.f, 0.f, 0.f)), "passed through the wall this frame");
    Check(r, !hits(Vec3f(3.f, 1.f, 1.f), Vec3f(1.f, 0.f, 0.f)), "did not reach the wall");
    return r;
}

/// <summary>最適化していない移動計算。MoveSystemByRigidBody が速くなってもこの結果と一致し続けること</summary>
Vec3f ReferenceVelocity(const Rigidbody& _body, float _gravity, float _deltaTime) {
    float ax = _body.GetAcceleration(X), ay = _body.GetAcceleration(Y), az = _body.GetAcceleration(Z);
    if (_body.GetUseGravity()) {
        ay -= (std::min)(_gravity * _body.GetMass(), _body.MaxFallSpeed());
    }
    float vx = _body.GetVelocity(X) + ax * _deltaTime;
    float vy = _body.GetVelocity(Y) + ay * _deltaTime;
    float vz = _body.GetVelocity(Z) + az * _deltaTime;
    const float speedSq = vx * vx + vz * vz;
    if (speedSq >= _body.GetMaxXZSpeed() * _body.GetMaxXZSpeed()) {
        const float speed = std::sqrt(speedSq);
        const float scale = speed > 0.f ? _body.GetMaxXZSpeed() / speed : _body.GetMaxXZSpeed();
        vx *= scale;
        vz *= scale;
    }
    if (vy * vy >= _body.MaxFallSpeed() * _body.MaxFallSpeed()) {
        vy = vy > 0.f ? _body.MaxFallSpeed() : -_body.MaxFallSpeed();
    }
    return Vec3f(vx, vy, vz);
}

/// <summary>重力・速度制限・非アクティブ・ローカル時間を混ぜた全行が、素朴な計算と一致すること</summary>
TestCaseResult Move_MatchesReference() {
    TestCaseResult r;
    DeltaTimer* timer           = Engine::GetInstance()->GetDeltaTimer();
    float* gravity              = GlobalVariables::GetInstance()->AddValue<float>("Settings", "Physics", "Gravity");
    const float previousGravity = *gravity;
    const float previousDelta   = timer->GetDeltaTime();
    constexpr float kDelta      = 0.05f;
    constexpr float kSlow       = 0.25f;
    *gravity                    = 9.8f;
    timer->SetDeltaTime(kDelta);
    timer->SetTimeScale("MoveReferenceTest", kSlow);

    std::mt19937 rng(11);
    std::uniform_real_distribution<float> unit(-1.f, 1.f);
    ChunkAllocator allocator(64);
    Scene scene("move", &allocator);
    scene.InitializeECS();
    std::vector<EntityHandle> handles;
    std::vector<Rigidbody> bodies;
    std::vector<Vec3f> positions;
    for (int i = 0; i < 1203; ++i) { // Chunk を複数またぎ、行数が 4 の倍数にならない数
        positions.push_back(Vec3f(unit(rng), unit(rng), unit(rng)) * 100.f);
        handles.push_back(MakePose(scene, positions.back()));
        scene.AddComponent<Rigidbody>(handles.back());
        Rigidbody& body = *scene.GetComponent<Rigidbody>(handles.back());
        body.SetVelocity(Vec3f(unit(rng), unit(rng), unit(rng)) * 20.f);
        body.SetAcceleration(Vec3f(unit(rng), unit(rng), unit(rng)) * 30.f);
        body.SetIsActive(i % 7 != 0);
        body.SetUseGravity(i % 2 == 0);
        body.SetMass(1.f + unit(rng) * 0.5f);
        body.SetMaxXZSpeed(i % 3 == 0 ? 8.f : 100.f);
        body.SetMaxFallSpeed(i % 5 == 0 ? 6.f : 1000.f);
        body.SetLocalDeltaTime(i % 11 == 0, i % 11 == 0 ? "MoveReferenceTest" : "");
        if (i % 13 == 0) { // 止まっていて上限も 0。長さ 0 の正規化を踏む
            body.SetVelocity(Vec3f(0.f, 0.f, 0.f));
            body.SetAcceleration(Vec3f(0.f, 0.f, 0.f));
            body.SetMaxXZSpeed(0.f);
        }
        bodies.push_back(body);
    }

    MoveSystemByRigidBody move;
    move.SetScene(&scene);
    int wrong = 0, limited = 0;
    for (int frame = 0; frame < 5; ++frame) {
        move.Update();
        for (size_t i = 0; i < handles.size(); ++i) {
            if (bodies[i].IsActive()) {
                const float deltaTime = bodies[i].IsUsingLocalDeltaTime() ? kDelta * kSlow : kDelta;
                const Vec3f velocity  = ReferenceVelocity(bodies[i], *gravity, deltaTime);
                limited += std::fabs(Vec2f(velocity[X], velocity[Z]).length() - 8.f) < 1e-3f;
                bodies[i].SetVelocity(velocity);
                bodies[i].SetRealVelocity(velocity * deltaTime);
                positions[i] += velocity * deltaTime;
            }
            const Rigidbody& actual = *scene.GetComponent<Rigidbody>(handles[i]);
            const bool same = Vec3f::Length(actual.GetVelocity() - bodies[i].GetVelocity()) < 1e-4f
                              && Vec3f::Length(actual.GetRealVelocity() - bodies[i].GetRealVelocity()) < 1e-4f
                              && Vec3f::Length(scene.GetComponent<Translate>(handles[i])->value - positions[i]) < 1e-3f;
            wrong += !same;
        }
    }
    *gravity = previousGravity;
    timer->SetDeltaTime(previousDelta);
    timer->SetTimeScale("MoveReferenceTest", 1.f);
    Check(r, wrong == 0, std::format("{} rows differ from the reference", wrong));
    Check(r, limited > 100, std::format("the speed limit was exercised ({} rows)", limited));
    return r;
}

/// <summary>重力ありの落下が、毎フレーム同じ加速度で進むこと(重力が加速度に積み上がらない)</summary>
TestCaseResult Gravity_IsConstantAcceleration() {
    TestCaseResult r;
    DeltaTimer* timer = Engine::GetInstance()->GetDeltaTimer();
    if (!timer) {
        Check(r, false, "Engine has no DeltaTimer; MoveSystem can not run");
        return r;
    }
    float* gravity              = GlobalVariables::GetInstance()->AddValue<float>("Settings", "Physics", "Gravity");
    const float previousGravity = *gravity;
    const float previousDelta   = timer->GetDeltaTime();
    *gravity                    = 10.f;
    timer->SetDeltaTime(0.1f);

    ChunkAllocator allocator(16);
    Scene scene("gravity", &allocator);
    scene.InitializeECS();
    const EntityHandle body = MakePose(scene);
    scene.AddComponent<Rigidbody>(body);
    scene.GetComponent<Rigidbody>(body)->SetUseGravity(true);
    scene.GetComponent<Rigidbody>(body)->SetAcceleration(Vec3f(0.f, 4.f, 0.f));
    MoveSystemByRigidBody move;
    move.SetScene(&scene);
    for (int i = 0; i < 10; ++i) {
        move.Update();
    }
    *gravity = previousGravity;
    timer->SetDeltaTime(previousDelta);

    const Rigidbody* rigidbody = scene.GetComponent<Rigidbody>(body);
    Check(r, std::fabs(rigidbody->GetVelocity(Y) - (-6.f)) < 1e-3f, std::format("velocity after 1s is -6 (got {})", rigidbody->GetVelocity(Y)));
    Check(r, rigidbody->GetAcceleration(Y) == 4.f, std::format("own acceleration is untouched (got {})", rigidbody->GetAcceleration(Y)));
    return r;
}

TestCaseResult SetParentKeepWorld_KeepsPose() {
    TestCaseResult r;
    ChunkAllocator allocator(16);
    Scene scene("keep", &allocator);
    scene.InitializeECS();
    const EntityHandle parent = MakePose(scene, {10.f, 0.f, 0.f}, Quaternion::Normalize(Quaternion(0.f, 0.7f, 0.f, 0.7f)), {2.f, 2.f, 2.f});
    const EntityHandle child  = MakePose(scene, {1.f, 2.f, 3.f}, Quaternion::Normalize(Quaternion(0.3f, 0.f, 0.f, 1.f)));
    scene.UpdateTransforms();
    const Matrix4x4 before = World(scene, child);
    Check(r, scene.GetTransformHierarchyRef()->SetParentKeepWorld(RefOf(scene, child), RefOf(scene, parent)), "accepted");
    scene.UpdateTransforms();
    Check(r, Near(World(scene, child), before), "world pose is unchanged");
    Check(r, !scene.GetTransformHierarchyRef()->SetParentKeepWorld(RefOf(scene, parent), RefOf(scene, child)), "cycle rejected");
    return r;
}

#ifdef ORIGINE_EDITOR_ENABLED
/// <summary>Undo の対象が、Chunk 内で動いた後も同じ Entity の同じ値を指すこと</summary>
TestCaseResult EditTarget_FollowsEntity() {
    TestCaseResult r;
    ChunkAllocator allocator(16);
    Scene scene("undo", &allocator);
    scene.InitializeECS();
    const EntityHandle first  = MakePose(scene, {1.f, 0.f, 0.f});
    const EntityHandle second = MakePose(scene, {2.f, 0.f, 0.f});
    float* before             = &scene.GetComponent<Translate>(second)->value[Y];
    const EditTarget target(before, &scene);

    scene.AddComponent<Rigidbody>(second); // 別の Archetype へ移る
    float* after = &scene.GetComponent<Translate>(second)->value[Y];
    Check(r, before != after, "the component really moved");
    Check(r, target.Get(&scene) == after, "follows the component, including the offset");
    Check(r, target.Get(&scene) != &scene.GetComponent<Translate>(first)->value[Y], "does not point at another entity");

    float outside = 0.f;
    Check(r, EditTarget(&outside, &scene).Get(&scene) == &outside, "pointers outside chunks are kept as they are");
    scene.RemoveComponent<Translate>(second);
    Check(r, target.Get(&scene) == nullptr, "null once the component is gone");
    return r;
}
#endif

/// <summary>インスペクタは角度(ToEulerAngles)で見せて FromEulerAngles で書き戻すので、往復で同じ回転になること</summary>
TestCaseResult Quaternion_Euler_RoundTrip() {
    TestCaseResult r;
    float worst = 1.f;
    for (int x = -90; x <= 90; x += 15) {
        for (int y = -180; y <= 180; y += 15) {
            for (int z = -180; z <= 180; z += 15) {
                const Quaternion q    = Quaternion::FromEulerAngles(Vec3f(float(x), float(y), float(z)) * kDeg2Rad);
                const Quaternion back = Quaternion::FromEulerAngles(q.ToEulerAngles());
                const float dot       = q[X] * back[X] + q[Y] * back[Y] + q[Z] * back[Z] + q[W] * back[W];
                worst                 = (std::min)(worst, std::fabs(dot));
            }
        }
    }
    Check(r, worst > 0.99999f, std::format("worst |dot| = {}", worst));
    return r;
}

} // namespace

std::vector<TestCaseEntry> MakeTransformTestCases() {
    return {
        {"RandomTree_MatchesRecursion", RandomTree_MatchesRecursion},
        {"Vehicle_ChildrenCreatedFirst", Vehicle_ChildrenCreatedFirst},
        {"Cycle_And_Self_Rejected", Cycle_And_Self_Rejected},
        {"ParentRemoved_ChildKeepsWorldPose", ParentRemoved_ChildKeepsWorldPose},
        {"LegacyTransformJson_Loads", LegacyTransformJson_Loads},
        {"Parent_SaveLoad_And_Remap", Parent_SaveLoad_And_Remap},
        {"ParentedCollider_WorldShape", ParentedCollider_WorldShape},
        {"RotatedBox_Hits", RotatedBox_Hits},
        {"CollisionSystem_MatchesBruteForce", CollisionSystem_MatchesBruteForce},
        {"ParentedPhysics_MovesInWorldSpace", ParentedPhysics_MovesInWorldSpace},
        {"FastSphere_HitsWallItPassed", FastSphere_HitsWallItPassed},
        {"Move_MatchesReference", Move_MatchesReference},
        {"Gravity_IsConstantAcceleration", Gravity_IsConstantAcceleration},
        {"SetParentKeepWorld_KeepsPose", SetParentKeepWorld_KeepsPose},
        {"Quaternion_Euler_RoundTrip", Quaternion_Euler_RoundTrip},
#ifdef ORIGINE_EDITOR_ENABLED
        {"EditTarget_FollowsEntity", EditTarget_FollowsEntity},
#endif
    };
}

} // namespace OriGine::Test
