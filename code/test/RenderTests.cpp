#include "test/RenderTests.h"

/// stl
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <format>
#include <memory>
#include <random>
#include <string>

/// microsoft
#include <d3d12.h> // DirectXTex は、先に読まれていないと D3D12 用の関数を宣言しない

/// externals
#include <DirectXTex/DirectXTex.h>

/// engine
#define RESOURCE_DIRECTORY
#include "camera/CameraManager.h"
#include "camera/Frustum.h"
#include "chunk/ChunkAllocator.h"
#include "directX12/RenderTexture.h"
#include "Engine.h"
#include "EngineInclude.h"
#include "logger/Logger.h"
#include "scene/Scene.h"

/// ECS
#include "component/material/light/DirectionalLight.h"
#include "component/renderer/ModelMeshRenderer.h"
#include "component/renderer/primitive/BoxRenderer.h"
#include "component/transform/TransformComponents.h"
#include "system/render/RenderCulling.h"

using namespace OriGine;

namespace OriGine::Test {

namespace {

void Check(TestCaseResult& _r, bool _ok, const std::string& _what) {
    _r.passed &= _ok;
    _r.diagnosticLines.push_back(std::format("[{}] {}", _ok ? "ok  " : "FAIL", _what));
}

using Image = std::vector<uint8_t>;

/// <summary>モデル描画システムだけを持つシーン。1枚描いて、画素を読み戻せる</summary>
struct RenderWorld {
    ChunkAllocator allocator{64};
    Scene scene{"__RenderTest__", &allocator};
    std::vector<EntityHandle> models;

    RenderWorld() {
        scene.Initialize();
        scene.RegisterSystem("TexturedMeshRenderSystem", 0, true);
        EntityHandle light = scene.CreateEntity("Light");
        scene.AddComponent<DirectionalLight>(light);
        DirectionalLight* component = scene.GetComponent<DirectionalLight>(light);
        component->intensity        = 1.f;
        component->direction        = Vec3f(Vec3f(0.4f, -0.8f, 0.45f).normalize());
    }
    ~RenderWorld() { scene.Finalize(); }

    EntityHandle AddPose(const Vec3f& _pos, float _scale) {
        EntityHandle entity = scene.CreateEntity("Model");
        scene.AddComponents<Scale, Rotate, Translate, Matrix>(entity);
        scene.GetComponent<Scale>(entity)->value     = {_scale, _scale, _scale};
        scene.GetComponent<Rotate>(entity)->value    = {0.f, 0.f, 0.f, 1.f};
        scene.GetComponent<Translate>(entity)->value = _pos;
        return entity;
    }

    EntityHandle AddModel(const Vec3f& _pos, float _scale = 1.f) {
        EntityHandle entity = AddPose(_pos, _scale);
        scene.AddComponent<ModelMeshRenderer>(entity);
        ModelMeshRenderer* renderer = scene.GetComponent<ModelMeshRenderer>(entity);
        renderer->SetSingleModel(kEngineResourceDirectory + "/Models/LodSample", "sphere.obj");
        renderer->Initialize(&scene, entity);
        InitializeMaterialFromModelFile(renderer, &scene, entity);
        renderer = scene.GetComponent<ModelMeshRenderer>(entity); // 子 Entity の追加で Chunk が動きうる
        Material* material        = renderer->FindMaterial(&scene, 0);
        material->enableLighting_ = true;
        material->shininess_      = 30.f; // 既定の 0 では全面が光沢で白く飛び、模様の違いを見落とす
        models.push_back(entity);
        return entity;
    }

    void SetCamera(const Vec3f& _pos, const Quaternion& _rotate = {0.f, 0.f, 0.f, 1.f}) {
        CameraTransform camera;
        camera.translate = _pos;
        camera.rotate    = _rotate;
        camera.nearZ     = 1.f;
        camera.farZ      = 5000.f;
        camera.UpdateMatrix();
        CameraManager::GetInstance()->SetTransform(&scene, camera);
        CameraManager::GetInstance()->DataConvertToBuffer(&scene);
    }

    /// <summary>1フレーム描いて画素を読み戻す</summary>
    Image Draw() {
        scene.Update();
        scene.Render();
        // 使うキューは描画と同じ種類なら何でもよい(PostDraw が GPU の完了まで待っている)
        DirectX::ScratchImage captured;
        const HRESULT hr = DirectX::CaptureTexture(
            Engine::GetInstance()->GetDxCommand()->GetCommandQueue().Get(),
            scene.GetSceneView()->GetBackBuffer().Get(), false, captured,
            D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
        if (FAILED(hr)) {
            LOG_ERROR("RenderTests: failed to read back the image. HRESULT: {:#x}", static_cast<uint32_t>(hr));
            return {};
        }
        // 目で確かめたいときは、この変数に保存先のフォルダを入れて実行する
        if (char* dir = nullptr; _dupenv_s(&dir, nullptr, "ORIGINE_TEST_IMAGE_DIR") == 0 && dir) {
            static int index = 0;
            const std::wstring path = std::filesystem::path(std::format("{}/{:03}.png", dir, index++)).wstring();
            DirectX::SaveToWICFile(*captured.GetImage(0, 0, 0), DirectX::WIC_FLAGS_NONE, DirectX::GetWICCodec(DirectX::WIC_CODEC_PNG), path.c_str());
            free(dir);
        }
        return Image(captured.GetPixels(), captured.GetPixels() + captured.GetPixelsSize());
    }

    uint32_t CountVisible() {
        uint32_t count = 0;
        for (const EntityHandle& entity : models) {
            ModelMeshRenderer* renderer = scene.GetComponent<ModelMeshRenderer>(entity);
            count += renderer && renderer->IsVisible() ? 1 : 0;
        }
        return count;
    }
};

/// <summary>画素の差。成分の差が _tolerance を超えた画素の数を返す(大きさが違えば全画素)</summary>
size_t CountDifferentPixels(const Image& _a, const Image& _b, int _tolerance = 0) {
    if (_a.size() != _b.size()) {
        return (std::max)(_a.size(), _b.size()) / 4;
    }
    size_t count = 0;
    for (size_t i = 0; i + 3 < _a.size(); i += 4) {
        bool isDifferent = false;
        for (size_t c = 0; c < 4; ++c) {
            isDifferent |= std::abs(int(_a[i + c]) - int(_b[i + c])) > _tolerance;
        }
        count += isDifferent ? 1 : 0;
    }
    return count;
}

/// <summary>左上の画素(背景)と違う画素の数。真っ黒な画像どうしの比較で「一致」と言わないための確認</summary>
size_t CountDrawnPixels(const Image& _image) {
    size_t count = 0;
    for (size_t i = 0; i + 3 < _image.size(); i += 4) {
        count += _image[i] != _image[0] || _image[i + 1] != _image[1] || _image[i + 2] != _image[2] || _image[i + 3] != _image[3] ? 1 : 0;
    }
    return count;
}

Quaternion RandomRotation(std::mt19937& _rng) {
    std::normal_distribution<float> gauss;
    return Quaternion(gauss(_rng), gauss(_rng), gauss(_rng), gauss(_rng)).normalize();
}

/// <summary>平面の距離を double で1枚ずつ計算する愚直な判定と、SSE 版が一致すること</summary>
TestCaseResult Frustum_MatchesScalarOracle() {
    TestCaseResult r;
    std::mt19937 rng(9);
    std::uniform_real_distribution<float> unit(-1.f, 1.f);
    size_t wrong = 0, inside = 0, borderline = 0;
    const size_t kTotal = 200000;
    for (size_t i = 0; i < kTotal; ++i) {
        static CameraTransform camera;
        static double rotation[3][3];
        if (i % 1000 == 0) {
            camera.translate   = {unit(rng) * 5000.f, unit(rng) * 5000.f, unit(rng) * 5000.f};
            camera.rotate      = RandomRotation(rng);
            camera.nearZ       = 0.5f;
            camera.farZ        = 2000.f;
            camera.fovAngleY   = 0.6f + 0.4f * unit(rng);
            camera.UpdateMatrix();
            for (int a = 0; a < 3; ++a) {
                for (int b = 0; b < 3; ++b) {
                    rotation[a][b] = camera.viewMat[a][b];
                }
            }
        }
        static std::unique_ptr<Frustum> frustum;
        if (i % 1000 == 0) {
            frustum = std::make_unique<Frustum>(camera);
        }
        BoundingSphere sphere;
        sphere.center = Vec3f(camera.translate + Vec3f(unit(rng), unit(rng), unit(rng)) * 2500.f);
        sphere.radius = 0.5f + 100.f * std::fabs(unit(rng));

        // ビュー空間へ移し、画角から平面の法線を直接作る
        double view[3] = {};
        for (int a = 0; a < 3; ++a) {
            for (int b = 0; b < 3; ++b) {
                view[a] += (double(sphere.center[b]) - double(camera.translate[b])) * rotation[b][a];
            }
        }
        const double tanY = std::tan(double(camera.fovAngleY) * 0.5);
        const double tanX = tanY * camera.aspectRatio;
        const double distances[] = {
            view[2] - camera.nearZ, camera.farZ - view[2],
            (view[2] * tanY - view[1]) / std::hypot(1.0, tanY), (view[2] * tanY + view[1]) / std::hypot(1.0, tanY),
            (view[2] * tanX - view[0]) / std::hypot(1.0, tanX), (view[2] * tanX + view[0]) / std::hypot(1.0, tanX)};
        double nearest = 1e30;
        for (double distance : distances) {
            nearest = (std::min)(nearest, distance + sphere.radius);
        }
        if (std::fabs(nearest) < 0.05) {
            ++borderline; // float の丸めで答えが変わりうる幅
            continue;
        }
        inside += nearest > 0.0 ? 1 : 0;
        wrong += frustum->Intersects(sphere) != (nearest > 0.0) ? 1 : 0;
    }
    Check(r, wrong == 0 && inside > kTotal / 50, std::format("{} spheres, {} inside, {} borderline, {} wrong", kTotal, inside, borderline, wrong));
    Check(r, Frustum(CameraTransform{}).Intersects(BoundingSphere{}), "an unknown size is never culled");
    return r;
}

/// <summary>せん断を含む行列で変換しても、合成しても、球が全頂点を包んでいること</summary>
TestCaseResult Bounds_ContainEveryVertex() {
    TestCaseResult r;
    std::mt19937 rng(10);
    std::uniform_real_distribution<float> unit(-1.f, 1.f);
    struct Vertex {
        Vec4f pos;
    };
    size_t outside = 0;
    float loosest  = 0.f;
    for (int trial = 0; trial < 2000; ++trial) {
        std::vector<Vertex> vertices[2];
        for (auto& list : vertices) {
            for (int i = 0; i < 20; ++i) {
                list.push_back({Vec4f(unit(rng) * 3.f, unit(rng), unit(rng) + 2.f, 1.f)});
            }
        }
        // 非一様スケールの親を掛けると、子の回転との組み合わせでせん断になる
        auto randomAffine = [&] {
            return MakeMatrix4x4::Affine(Vec3f(0.1f + std::fabs(unit(rng)) * 4.f, 0.1f + std::fabs(unit(rng)), unit(rng) * 3.f), RandomRotation(rng), Vec3f(unit(rng), unit(rng), unit(rng)) * 10.f);
        };
        const Matrix4x4 world = randomAffine() * randomAffine();
        const BoundingSphere sphere = BoundingSphere::Merge(BoundingSphere::FromVertices(vertices[0]), BoundingSphere::FromVertices(vertices[1])).Transformed(world);
        float farthest = 0.f;
        for (const auto& list : vertices) {
            for (const Vertex& vertex : list) {
                const Vec3f moved = Vec3f(vertex.pos[X], vertex.pos[Y], vertex.pos[Z]) * world;
                farthest          = (std::max)(farthest, Vec3f(moved - sphere.center).length());
            }
        }
        outside += farthest > sphere.radius * 1.0001f ? 1 : 0;
        loosest = (std::max)(loosest, sphere.radius / farthest);
    }
    Check(r, outside == 0, std::format("{} of 2000 spheres miss a vertex (loosest radius is {:.2f} times the needed one)", outside, loosest));
    return r;
}

/// <summary>カリングを切っても、画面の絵が1画素も変わらないこと</summary>
TestCaseResult Culling_KeepsTheImage() {
    TestCaseResult r;
    RenderWorld world;
    std::mt19937 rng(11);
    std::uniform_real_distribution<float> unit(-1.f, 1.f);
    for (int i = 0; i < 150; ++i) {
        world.AddModel(Vec3f(unit(rng), unit(rng), unit(rng)) * 60.f, 1.f + 3.f * std::fabs(unit(rng)));
    }
    for (int i = 0; i < 8; ++i) {
        world.SetCamera(Vec3f(unit(rng), unit(rng), unit(rng)) * 30.f, RandomRotation(rng));
        RenderCulling::isEnabled = false;
        const Image all          = world.Draw();
        RenderCulling::isEnabled = true;
        const Image culled       = world.Draw();
        const uint32_t visible   = world.CountVisible();
        Check(r, CountDrawnPixels(all) > 1000 && visible < 100 && CountDifferentPixels(all, culled) == 0,
            std::format("view {}: {} of 150 kept, {} pixels drawn, {} differ", i, visible, CountDrawnPixels(all), CountDifferentPixels(all, culled)));
    }
    return r;
}

/// <summary>消した Entity、隠した Entity が画面に残らないこと</summary>
TestCaseResult Instances_FollowTheirOwners() {
    TestCaseResult r;
    RenderWorld world;
    world.SetCamera({0.f, 0.f, -20.f});
    for (int i = 0; i < 5; ++i) {
        world.AddModel({float(i) * 3.f - 6.f, 0.f, 0.f});
    }
    const Image five = world.Draw();

    world.scene.GetComponent<ModelMeshRenderer>(world.models[1])->SetIsRender(false);
    const Image hidden = world.Draw();
    Check(r, CountDrawnPixels(hidden) < CountDrawnPixels(five), "hiding one removes it from the image");
    world.scene.GetComponent<ModelMeshRenderer>(world.models[1])->SetIsRender(true);
    Check(r, CountDifferentPixels(world.Draw(), five) == 0, "showing it again restores the image");

    world.scene.AddDeleteEntity(world.models[1]);
    world.scene.ExecuteDeleteEntities();
    Check(r, CountDifferentPixels(world.Draw(), hidden) == 0, "a deleted entity disappears");

    // 番号の使い回し: 消えた番号に入った新しい Entity が、他の Entity の絵を壊さない
    world.AddModel({-3.f, 0.f, 0.f});
    Check(r, CountDifferentPixels(world.Draw(), five) == 0, "a new entity in the same place restores the image");

    // 3 体を割ると個別描画に変わるが、絵は同じ
    world.scene.AddDeleteEntity(world.models[3]);
    world.scene.AddDeleteEntity(world.models[4]);
    world.scene.ExecuteDeleteEntities();
    const Image instanced = world.Draw();
    world.scene.AddDeleteEntity(world.models[5]);
    world.scene.ExecuteDeleteEntities();
    const Image individual = world.Draw();
    Check(r, CountDrawnPixels(individual) > 0 && CountDrawnPixels(individual) < CountDrawnPixels(instanced), "falling below the instancing threshold keeps drawing the rest");
    return r;
}

} // namespace

std::vector<TestCaseEntry> MakeRenderTestCases() {
    return {
        {"Frustum_MatchesScalarOracle", &Frustum_MatchesScalarOracle},
        {"Bounds_ContainEveryVertex", &Bounds_ContainEveryVertex},
        {"Culling_KeepsTheImage", &Culling_KeepsTheImage},
        {"Instances_FollowTheirOwners", &Instances_FollowTheirOwners},
    };
}

} // namespace OriGine::Test
