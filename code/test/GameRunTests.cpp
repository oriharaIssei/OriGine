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
#include "component/physics/Rigidbody.h"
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
    // 10 秒。速度は消えないので、長く回すほど 1 フレームのめり込みが大きくなる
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
#ifdef _DEVELOP
        {"保存し直したシーンが反映される", &HotReload},
#endif // _DEVELOP
        // 直す前は落ちるので最後に置く
        {"無いシーン・壊れたシーン・未初期化で落ちない", &MissingAndUninitialized},
    };
}

} // namespace OriGine::Test
