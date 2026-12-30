#include "test/GameRunTests.h"

/// stl
#include <cmath>
#include <filesystem>
#include <format>
#include <fstream>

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

} // namespace

std::vector<TestCaseEntry> MakeGameRunTestCases() {
    return {
        {"シーンを読み込んで動かす", &LoadAndUpdate},
        {"ChangeScene で切り替わる", &ChangeScene},
        {"カメラの保存と読み込み", &Camera},
        // 直す前は落ちるので最後に置く
        {"無いシーン・壊れたシーン・未初期化で落ちない", &MissingAndUninitialized},
    };
}

} // namespace OriGine::Test
