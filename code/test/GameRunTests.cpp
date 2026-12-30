#include "test/GameRunTests.h"

/// stl
#include <chrono>
#include <cmath>
#include <filesystem>
#include <format>
#include <fstream>
#include <thread>

/// engine
#define RESOURCE_DIRECTORY
#include "camera/CameraManager.h"
#include "chunk/ChunkAllocator.h"
#include "directX12/RenderTexture.h"
#include "Engine.h"
#include "EngineInclude.h"
#include "scene/Scene.h"
#include "scene/SceneJsonRegistry.h"
#include "scene/SceneManager.h"
#include "scene/SceneSerializer.h"
#include "winApp/WinApp.h"

/// ECS
#include "entity/Entity.h"
#include "system/ISystem.h"
#include "system/SystemRunner.h"
#include "component/collision/CollisionPushBackInfo.h"
#include "component/collision/collider/AABBCollider.h"
#include "component/collision/collider/base/CollisionCategoryManager.h"
#include "component/collision/collider/SphereCollider.h"
#include "component/physics/Rigidbody.h"
#include "system/transform/TransformHierarchy.h"
#include "entity/EntityRepository.h"
#include "component/transform/CameraTransform.h"
#include "component/transform/TransformComponents.h"

/// util
#include "deltaTime/DeltaTimer.h"

using namespace OriGine;

namespace OriGine::Test {

namespace {

void Check(TestCaseResult& _r, bool _ok, const std::string& _what) {
    _r.passed &= _ok;
    _r.diagnosticLines.push_back(std::format("[{}] {}", _ok ? "ok  " : "FAIL", _what));
}

/// <summary>ファイルを書かずに読み込ませられるように、組み立てたシーンをレジストリへ登録する</summary>
template <typename Fn>
void RegisterScene(const std::string& _name, const std::vector<std::string>& _systems, Fn&& _build) {
    ChunkAllocator allocator(16);
    Scene scene(_name, &allocator);
    SceneJsonRegistry::GetInstance()->CreateNewScene(_name);
    scene.Initialize();
    for (const std::string& system : _systems) {
        scene.RegisterSystem(system);
    }
    _build(scene);
    SceneJsonRegistry::GetInstance()->RegisterSceneJson(_name, SceneSerializer::CreateSceneJsonFromScene(&scene));
    scene.Finalize();
}

void RegisterFallingScene(const std::string& _name, float _height) {
    RegisterScene(_name, {"MoveSystemByRigidBody"}, [&](Scene& _scene) {
        EntityHandle body = _scene.CreateEntity("Body");
        _scene.AddComponents<Scale, Rotate, Translate, Matrix, Rigidbody>(body);
        _scene.GetComponent<Translate>(body)->value = {0.f, _height, 0.f};
        _scene.GetComponent<Rigidbody>(body)->SetVelocity(Vec3f(0.f, -6.f, 0.f));
    });
}

float BodyHeight(SceneManager& _manager) {
    float height = NAN;
    _manager.GetCurrentScene()->ForEachComponent<Translate>([&](const EntityHandle&, Translate& _t) { height = _t.value[Y]; });
    return height;
}

void Run(SceneManager& _manager, int _frames) {
    DeltaTimer* timer = Engine::GetInstance()->GetDeltaTimer();
    timer->EnableFixedDeltaTime(1.f / 60.f);
    timer->Update();
    for (int i = 0; i < _frames; ++i) {
        _manager.Update();
        _manager.Render();
    }
    timer->DisableFixedDeltaTime();
}

void Start(SceneManager& _manager, const std::string& _name, ChunkAllocator& _allocator) {
    _manager.Initialize(_name, nullptr, nullptr, nullptr, &_allocator);
}

TestCaseResult LoadAndUpdate() {
    TestCaseResult r;
    RegisterFallingScene("__GameRunA__", 10.f);
    ChunkAllocator allocator(16);
    SceneManager manager;
    Start(manager, "__GameRunA__", allocator);
    Check(r, BodyHeight(manager) == 10.f, "保存した位置で読み込まれる");
    Run(manager, 30);
    Check(r, BodyHeight(manager) < 9.f, std::format("30 フレームで落ちる (y = {})", BodyHeight(manager)));
    manager.Finalize();
    Check(r, manager.GetCurrentScene() == nullptr, "Finalize がシーンを片付ける");
    return r;
}

TestCaseResult ChangeScene() {
    TestCaseResult r;
    RegisterFallingScene("__GameRunA__", 10.f);
    RegisterFallingScene("__GameRunB__", 20.f);
    ChunkAllocator allocator(16);
    SceneManager manager;
    Start(manager, "__GameRunA__", allocator);
    Run(manager, 1);
    manager.ChangeScene("__GameRunB__");
    Check(r, manager.GetCurrentSceneName() == "__GameRunA__", "予約しただけでは切り替わらない");
    Run(manager, 1);
    Check(r, manager.GetCurrentSceneName() == "__GameRunB__", "次の Update で切り替わる");
    Check(r, BodyHeight(manager) > 19.f, std::format("切り替え先の Entity が動く (y = {})", BodyHeight(manager)));
    manager.Finalize();
    return r;
}

TestCaseResult MissingAndUninitialized() {
    TestCaseResult r;
    {
        SceneManager manager;
        manager.Update();
        manager.Render();
        manager.Finalize();
        Check(r, true, "初期化していなくても Update / Render / Finalize で落ちない");
    }
    ChunkAllocator allocator(16);
    SceneManager manager;
    Start(manager, "__GameRunMissing__", allocator);
    Run(manager, 3);
    Check(r, manager.GetCurrentScene() != nullptr, "存在しないシーン名は空のシーンになる");
    manager.Finalize();

    const std::filesystem::path dir = std::filesystem::temp_directory_path() / "OriGineGameRunTest";
    std::filesystem::create_directories(dir);
    std::ofstream(dir / "Broken.json") << "{ \"Entities\": [";
    Check(r, !SceneJsonRegistry::GetInstance()->LoadScene("Broken", dir.string()), "壊れた JSON は読み込みの失敗になる");
    std::filesystem::remove_all(dir);
    return r;
}

TestCaseResult Camera() {
    TestCaseResult r;
    const Vec3f position{1.f, 2.f, -15.f};
    RegisterScene("__GameRunCamera__", {"CameraInitialize"}, [&](Scene& _scene) {
        EntityHandle camera = _scene.CreateEntity("Camera");
        Check(r, _scene.AddComponent("CameraTransform", camera), "CameraTransform を付けられる");
        if (CameraTransform* component = _scene.GetComponent<CameraTransform>(camera)) {
            component->translate = position;
            component->fovAngleY   = 1.f;
            component->aspectRatio = 1.f; // 画面と違う値で保存しても、描くときは画面に合わせる
        }
    });
    ChunkAllocator allocator(16);
    SceneManager manager;
    Start(manager, "__GameRunCamera__", allocator);
    Run(manager, 1);
    const CameraTransform camera = CameraManager::GetInstance()->GetTransform(manager.GetCurrentScene());
    Check(r, camera.translate == position && camera.fovAngleY == 1.f, "保存したカメラが使われる");
    const Vec2f& size = Engine::GetInstance()->GetWinApp()->GetWindowSize();
    Check(r, std::abs(camera.aspectRatio - size[X] / size[Y]) < 1e-4f, std::format("縦横比が画面に合う ({})", camera.aspectRatio));
    manager.Finalize();
    return r;
}

/// <summary>サンプル(application/resource/scene/PushBackSample.json)の Entity の位置を、名前で引く</summary>
Vec3f PositionOf(SceneManager& _manager, const std::string& _name) {
    Vec3f position{NAN, NAN, NAN};
    Scene* scene = _manager.GetCurrentScene();
    scene->ForEachComponent<Translate>([&](const EntityHandle& _entity, Translate& _translate) {
        if (scene->GetEntityRepositoryRef()->GetEntity(_entity)->GetDataType() == _name) {
            position = _translate.value;
        }
    });
    return position;
}

nlohmann::json ReadSample() {
    std::ifstream file(kApplicationResourceDirectory + "/scene/PushBackSample.json");
    return nlohmann::json::parse(file, nullptr, false);
}

TestCaseResult PushBackStopsAtFloorAndWall() {
    TestCaseResult r;
    ChunkAllocator allocator(16);
    SceneManager manager;
    Start(manager, "PushBackSample", allocator);
    float lowest = 100.f, farthest = -100.f;
    // 10 秒。落下速度が積み上がるなら、この間にめり込みが大きくなってすり抜ける
    for (int i = 0; i < 600; ++i) {
        Run(manager, 1);
        lowest   = (std::min)(lowest, PositionOf(manager, "FallingSphere")[Y]);
        farthest = (std::max)(farthest, PositionOf(manager, "MovingSphere")[X]);
    }
    const Vec3f falling = PositionOf(manager, "FallingSphere");
    const Vec3f moving  = PositionOf(manager, "MovingSphere");
    Check(r, std::abs(falling[Y] - 1.f) < 0.05f && lowest > 0.9f, std::format("落ちる球が床の上で止まる (y = {}, 最低 {})", falling[Y], lowest));
    Check(r, std::abs(moving[X] - 3.5f) < 0.05f && farthest < 3.6f, std::format("球が壁の手前で止まる (x = {}, 最大 {})", moving[X], farthest));
    Check(r, PositionOf(manager, "Floor") == Vec3f(0.f, -0.5f, 0.f) && PositionOf(manager, "Wall") == Vec3f(5.f, 1.55f, 0.f), "床と壁は動かない");
    manager.Finalize();
    return r;
}

/// <summary>対照。押し戻しのシステムが無ければ、同じシーンですり抜ける</summary>
TestCaseResult WithoutPushBackPassesThrough() {
    TestCaseResult r;
    nlohmann::json sample = ReadSample();
    auto& systems         = sample["Systems"];
    for (auto itr = systems.begin(); itr != systems.end(); ++itr) {
        if (itr->contains("CollisionPushBackSystem")) {
            systems.erase(itr);
            break;
        }
    }
    SceneJsonRegistry::GetInstance()->RegisterSceneJson("__NoPushBack__", sample);
    ChunkAllocator allocator(16);
    SceneManager manager;
    Start(manager, "__NoPushBack__", allocator);
    Run(manager, 180);
    Check(r, PositionOf(manager, "FallingSphere")[Y] < -1.f, "床をすり抜ける");
    Check(r, PositionOf(manager, "MovingSphere")[X] > 5.f, "壁をすり抜ける");
    manager.Finalize();
    return r;
}

/// <summary>押し戻しは衝突判定の結果を読むので、足した順や指定した優先度によらず後に走ること</summary>
TestCaseResult PushBackRunsAfterCheck() {
    TestCaseResult r;
    RegisterScene("__Order__", {"CollisionPushBackSystem", "CollisionCheckSystem"}, [](Scene&) {});
    ChunkAllocator allocator(16);
    SceneManager manager;
    Start(manager, "__Order__", allocator); // 保存して読み直したシーン
    const auto& systems = manager.GetCurrentScene()->GetSystemRunner()->GetActiveSystems(SystemCategory::Collision);
    Check(r, systems.size() == 2 && systems.front()->GetSystemTypeName() == "CollisionCheckSystem", "CollisionCheckSystem が先に走る");
    manager.Finalize();
    return r;
}

/// <summary>押し戻しと速度の確認に使う、床に球を置くシーン</summary>
struct PushWorld {
    ChunkAllocator allocator{16};
    Scene scene{"__PushVelocity__", &allocator};

    PushWorld() {
        SceneJsonRegistry::GetInstance()->CreateNewScene("__PushVelocity__");
        scene.Initialize();
        for (const char* system : {"MoveSystemByRigidBody", "CollisionCheckSystem", "CollisionPushBackSystem"}) {
            scene.RegisterSystem(system);
        }
    }
    ~PushWorld() { scene.Finalize(); }

    EntityHandle Add(const Vec3f& _pos, CollisionPushBackType _type) {
        EntityHandle entity = scene.CreateEntity("Body");
        scene.AddComponents<Scale, Rotate, Translate, Matrix>(entity);
        scene.GetComponent<Scale>(entity)->value     = {1.f, 1.f, 1.f};
        scene.GetComponent<Rotate>(entity)->value    = {0.f, 0.f, 0.f, 1.f};
        scene.GetComponent<Translate>(entity)->value = _pos;
        scene.AddComponent<CollisionPushBackInfo>(entity);
        scene.GetComponent<CollisionPushBackInfo>(entity)->SetPushBackType(_type);
        return entity;
    }
    void AddBox(const Vec3f& _pos, const Vec3f& _halfSize, CollisionPushBackType _type = CollisionPushBackType::PushBack) {
        EntityHandle entity = Add(_pos, _type);
        scene.AddComponent<AABBCollider>(entity);
        scene.GetComponent<AABBCollider>(entity)->GetLocalShapePtr()->halfSize = _halfSize;
        scene.GetComponent<AABBCollider>(entity)->SetCollisionCategory(CollisionCategoryManager::GetInstance()->GetCategory("Default"));
    }
    /// <summary>上面が y = 0 の床</summary>
    void AddFloor(CollisionPushBackType _type = CollisionPushBackType::PushBack) { AddBox({0.f, -0.5f, 0.f}, {40.f, 0.5f, 4.f}, _type); }
    /// <summary>半径 1 の球。_velocity があれば Rigidbody を持つ</summary>
    EntityHandle AddSphere(const Vec3f& _pos, const Vec3f* _velocity, const Vec3f& _acceleration = {}) {
        EntityHandle entity = Add(_pos, CollisionPushBackType::None);
        scene.AddComponent<SphereCollider>(entity);
        scene.GetComponent<SphereCollider>(entity)->SetLocalRadius(1.f);
        scene.GetComponent<SphereCollider>(entity)->SetCollisionCategory(CollisionCategoryManager::GetInstance()->GetCategory("Default"));
        if (_velocity) {
            scene.AddComponent<Rigidbody>(entity);
            scene.GetComponent<Rigidbody>(entity)->SetVelocity(*_velocity);
            scene.GetComponent<Rigidbody>(entity)->SetAcceleration(_acceleration);
        }
        return entity;
    }
    void Step() {
        DeltaTimer* timer = Engine::GetInstance()->GetDeltaTimer();
        timer->EnableFixedDeltaTime(1.f / 60.f);
        timer->Update();
        scene.Update();
        timer->DisableFixedDeltaTime();
    }
    Vec3f Velocity(const EntityHandle& _entity) { return scene.GetComponent<Rigidbody>(_entity)->GetVelocity(); }
    Vec3f Position(const EntityHandle& _entity) { return scene.GetComponent<Translate>(_entity)->value; }
};

const Vec3f kGravity{0.f, -9.8f, 0.f};

bool Near(float _a, float _b, float _tolerance = 0.01f) { return std::abs(_a - _b) < _tolerance; }

/// <summary>maxFallSpeed が既定値のまま 30 秒。速度が積み上がると 6 秒ほどですり抜ける</summary>
TestCaseResult RestsOnFloorKeepingSlide() {
    TestCaseResult r;
    PushWorld world;
    world.AddFloor();
    const Vec3f velocity{1.f, 0.f, 0.f};
    const EntityHandle sphere = world.AddSphere({-20.f, 1.5f, 0.f}, &velocity, kGravity);
    float lowest = 100.f, fastestFall = 0.f;
    for (int i = 0; i < 1800; ++i) {
        world.Step();
        lowest = (std::min)(lowest, world.Position(sphere)[Y]);
        if (i >= 120) {
            fastestFall = (std::min)(fastestFall, world.Velocity(sphere)[Y]);
        }
    }
    Check(r, Near(world.Position(sphere)[Y], 1.f) && lowest > 0.9f, std::format("床に乗り続ける (y = {}, 最低 {})", world.Position(sphere)[Y], lowest));
    Check(r, fastestFall > -0.5f, std::format("床の上で落下速度が増えない (最小の vy = {})", fastestFall));
    Check(r, world.Velocity(sphere)[X] == 1.f && Near(world.Position(sphere)[X], 10.f, 0.1f),
        std::format("床に沿った速度は残る (vx = {}, x = {})", world.Velocity(sphere)[X], world.Position(sphere)[X]));
    return r;
}

TestCaseResult StopsInCorner() {
    TestCaseResult r;
    PushWorld world;
    world.AddFloor();
    world.AddBox({5.f, 2.05f, 0.f}, {0.5f, 2.f, 4.f});
    const Vec3f velocity{6.f, 0.f, 0.f};
    const EntityHandle sphere = world.AddSphere({0.f, 1.5f, 0.f}, &velocity, kGravity);
    for (int i = 0; i < 600; ++i) {
        world.Step();
    }
    const Vec3f position = world.Position(sphere), v = world.Velocity(sphere);
    Check(r, Near(position[X], 3.5f) && Near(position[Y], 1.f), std::format("床と壁の角で止まる ({}, {})", position[X], position[Y]));
    Check(r, Near(v[X], 0.f) && v[Y] > -0.5f, std::format("どちらへ向かう速度も残らない ({}, {})", v[X], v[Y]));
    return r;
}

TestCaseResult KeepsLeavingVelocity() {
    TestCaseResult r;
    PushWorld world;
    world.AddFloor();
    const Vec3f velocity{0.f, 3.f, 0.f};
    const EntityHandle sphere = world.AddSphere({0.f, 0.9f, 0.f}, &velocity);
    const EntityHandle fixedSphere = world.AddSphere({10.f, 0.9f, 0.f}, nullptr);
    world.Step();
    Check(r, world.Velocity(sphere)[Y] == 3.f, std::format("離れる向きの速度は消えない (vy = {})", world.Velocity(sphere)[Y]));
    Check(r, Near(world.Position(fixedSphere)[Y], 1.f), std::format("Rigidbody が無くても押し戻す (y = {})", world.Position(fixedSphere)[Y]));
    return r;
}

TestCaseResult ReflectUnchanged() {
    TestCaseResult r;
    PushWorld world;
    world.AddFloor(CollisionPushBackType::Reflect);
    const Vec3f velocity{2.f, -6.f, 0.f};
    const EntityHandle sphere = world.AddSphere({0.f, 1.02f, 0.f}, &velocity);
    world.scene.GetComponent<Rigidbody>(sphere)->SetRestitution(0.5f);
    world.Step();
    const Vec3f v = world.Velocity(sphere);
    Check(r, Near(v[X], 2.f) && Near(v[Y], 3.f), std::format("反発係数の分だけ跳ね返る ({}, {})", v[X], v[Y]));
    return r;
}

/// <summary>速度はワールド基準(MoveSystemByRigidBody が親基準に直す)なので、回った親の下でも同じになる</summary>
TestCaseResult ParentedRestsOnFloor() {
    TestCaseResult r;
    PushWorld world;
    world.AddFloor();
    const EntityHandle parent = world.scene.CreateEntity("Parent");
    world.scene.AddComponents<Scale, Rotate, Translate, Matrix>(parent);
    world.scene.GetComponent<Scale>(parent)->value     = {1.f, 1.f, 1.f};
    world.scene.GetComponent<Rotate>(parent)->value    = {0.f, 0.f, std::sin(0.785398f), std::cos(0.785398f)};
    world.scene.GetComponent<Translate>(parent)->value = {10.f, 3.f, 0.f};
    const Vec3f velocity{1.f, 0.f, 0.f};
    const EntityHandle child = world.AddSphere({0.f, 1.5f, 0.f}, &velocity, kGravity);
    world.scene.UpdateTransforms();
    const EntityRepository* entities = world.scene.GetEntityRepository();
    Check(r, world.scene.GetTransformHierarchyRef()->SetParent(entities->GetRef(child), entities->GetRef(parent)), "親を設定できる");
    for (int i = 0; i < 600; ++i) {
        world.Step();
    }
    // SetParent はローカル値を変えないので、ワールドでは (8.5, 3) から始まり、10 秒で x は 10 進む
    const auto& matrix = world.scene.GetComponent<Matrix>(child)->value;
    Check(r, Near(matrix[3][0], 18.5f, 0.1f) && Near(matrix[3][1], 1.f, 0.02f), std::format("ワールドで床に沿って進む ({}, {})", matrix[3][0], matrix[3][1]));
    Check(r, Near(world.Velocity(child)[X], 1.f) && world.Velocity(child)[Y] > -0.5f,
        std::format("速度 ({}, {})", world.Velocity(child)[X], world.Velocity(child)[Y]));
    return r;
}
#ifdef _DEVELOP
/// <summary>監視は別スレッドが 1 秒ごとに見るので、条件が満たされるまで上限つきで回す</summary>
template <typename Predicate>
bool RunUntil(SceneManager& _manager, Predicate&& _predicate, double _seconds) {
    const auto end = std::chrono::steady_clock::now() + std::chrono::duration<double>(_seconds);
    while (std::chrono::steady_clock::now() < end) {
        Run(_manager, 1);
        if (_predicate()) {
            return true;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }
    return false;
}

/// <summary>動いている間に保存し直したシーンのファイルが反映されること(監視は Develop だけ)</summary>
TestCaseResult HotReload() {
    TestCaseResult r;
    // Game と Editor のテストを並行して回しても、同じファイルを取り合わない名前にする
    const std::string name = std::format("__HotReloadTest{}__", std::chrono::steady_clock::now().time_since_epoch().count());
    const std::filesystem::path path = kApplicationResourceDirectory + "/scene/" + name + ".json";
    const auto sceneText = [](float _height) {
        RegisterScene("__HotReloadSource__", {}, [&](Scene& _scene) {
            EntityHandle body = _scene.CreateEntity("Body");
            _scene.AddComponents<Scale, Rotate, Translate, Matrix>(body);
            _scene.GetComponent<Translate>(body)->value = {0.f, _height, 0.f};
        });
        return SceneJsonRegistry::GetInstance()->GetSceneJson("__HotReloadSource__")->dump(4);
    };
    const std::string first = sceneText(10.f), second = sceneText(20.f), third = sceneText(30.f);

    std::filesystem::create_directories(path.parent_path());
    std::ofstream(path) << first;
    ChunkAllocator allocator(16);
    SceneManager manager;
    Start(manager, name, allocator);
    Check(r, BodyHeight(manager) == 10.f, "最初の内容で読み込まれる");

    std::ofstream(path) << second;
    Check(r, RunUntil(manager, [&] { return BodyHeight(manager) == 20.f; }, 5.0), "保存し直すと新しい内容になる");

    // 書きかけの状態を読ませる
    std::ofstream(path) << third.substr(0, third.size() / 2);
    const auto halfWritten = std::filesystem::last_write_time(path);
    Check(r, !RunUntil(manager, [&] { return BodyHeight(manager) != 20.f; }, 2.5), "壊れた内容の間は今のシーンが続く");

    // 書き終えても更新時刻が変わらなかった場合でも、取りこぼさないこと
    std::ofstream(path) << third;
    std::filesystem::last_write_time(path, halfWritten);
    Check(r, RunUntil(manager, [&] { return BodyHeight(manager) == 30.f; }, 5.0), "直して保存すると反映される");

    manager.Finalize();
    std::filesystem::remove(path);
    return r;
}
#endif // _DEVELOP

} // namespace

std::vector<TestCaseEntry> MakeGameRunTestCases() {
    return {
        {"シーンを読み込んで動かす", &LoadAndUpdate},
        {"ChangeScene で切り替わる", &ChangeScene},
        {"カメラの保存と読み込み", &Camera},
        {"落ちる球と動く球が床と壁で止まる", &PushBackStopsAtFloorAndWall},
        {"押し戻しが無いとすり抜ける", &WithoutPushBackPassesThrough},
        {"押し戻しは衝突判定の後に走る", &PushBackRunsAfterCheck},
        {"床に乗り続け、沿う速度は残る", &RestsOnFloorKeepingSlide},
        {"床と壁の角で止まる", &StopsInCorner},
        {"離れる向きの速度は消えない", &KeepsLeavingVelocity},
        {"Reflect の跳ね返りは変わらない", &ReflectUnchanged},
        {"親のある Entity も床に乗る", &ParentedRestsOnFloor},
#ifdef _DEVELOP
        {"保存し直したシーンが反映される", &HotReload},
#endif // _DEVELOP
        // 直す前は落ちるので最後に置く
        {"無いシーン・壊れたシーン・未初期化で落ちない", &MissingAndUninitialized},
    };
}

} // namespace OriGine::Test
