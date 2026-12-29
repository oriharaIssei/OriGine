#include "test/RenderTests.h"

/// stl
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <format>
#include <memory>
#include <numbers>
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
#include "model/LodSelector.h"
#include "scene/Scene.h"

/// ECS
#include "component/material/light/DirectionalLight.h"
#include "component/renderer/ModelMeshRenderer.h"
#include "component/renderer/primitive/BoxRenderer.h"
#include "component/transform/TransformComponents.h"
#include "system/render/RenderCulling.h"
#include "system/render/TexturedMeshRenderSystem.h"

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
    ChunkAllocator allocator;
    Scene scene{"__RenderTest__", &allocator};
    std::vector<EntityHandle> models;

    explicit RenderWorld(uint32_t _chunkCount = 64) : allocator(_chunkCount) {
        InstancedMeshManager::readBackStates = true;
        scene.Initialize();
        scene.RegisterSystem("TexturedMeshRenderSystem", 0, true);
        EntityHandle light = scene.CreateEntity("Light");
        scene.AddComponent<DirectionalLight>(light);
        DirectionalLight* component = scene.GetComponent<DirectionalLight>(light);
        component->intensity        = 1.f;
        component->direction        = Vec3f(Vec3f(0.4f, -0.8f, 0.45f).normalize());
    }
    ~RenderWorld() {
        scene.Finalize();
        InstancedMeshManager::readBackStates = false;
    }

    EntityHandle AddPose(const Vec3f& _pos, float _scale) {
        EntityHandle entity = scene.CreateEntity("Model");
        scene.AddComponents<Scale, Rotate, Translate, Matrix>(entity);
        scene.GetComponent<Scale>(entity)->value     = {_scale, _scale, _scale};
        scene.GetComponent<Rotate>(entity)->value    = {0.f, 0.f, 0.f, 1.f};
        scene.GetComponent<Translate>(entity)->value = _pos;
        return entity;
    }

    /// <summary>光の当たる Box。色と大きさは呼ぶ側が決める</summary>
    EntityHandle AddBox(const Vec3f& _pos, const Vec3f& _halfSize, const Vec4f& _color) {
        EntityHandle entity = AddPose(_pos, 1.f);
        scene.AddComponent<Material>(entity);
        scene.AddComponent<BoxRenderer>(entity);
        Material* material        = scene.GetComponent<Material>(entity);
        material->color_          = _color;
        material->enableLighting_ = true;
        material->shininess_      = 30.f;
        BoxRenderer* box          = scene.GetComponent<BoxRenderer>(entity);
        box->SetMaterialIndex(0); // 個別に描く経路は、0 以上でないと Material を使わない
        box->GetPrimitive().halfSize_ = _halfSize; // 既定は大きさ 0
        return entity;
    }

    EntityHandle AddModel(const Vec3f& _pos, float _scale = 1.f, const char* _directory = "/Models/LodSample") {
        EntityHandle entity = AddPose(_pos, _scale);
        scene.AddComponent<ModelMeshRenderer>(entity);
        ModelMeshRenderer* renderer = scene.GetComponent<ModelMeshRenderer>(entity);
        renderer->SetSingleModel(kEngineResourceDirectory + _directory, "sphere.obj");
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

    /// <summary>直前の Draw での判定。まとめて描く物は GPU が決めるので、読み戻した値を見る</summary>
    bool IsVisible(const EntityHandle& _entity) {
        const ModelMeshRenderer* renderer = scene.GetComponent<ModelMeshRenderer>(_entity);
        return Instancing().IsUsed(renderer->GetInstanceHandle()) ? (Instancing().GetState(renderer->GetInstanceHandle()) & GpuDriven::kStateVisible) != 0 : renderer->IsVisible();
    }
    uint32_t GetLod(const EntityHandle& _entity) {
        const ModelMeshRenderer* renderer = scene.GetComponent<ModelMeshRenderer>(_entity);
        return Instancing().IsUsed(renderer->GetInstanceHandle()) ? Instancing().GetState(renderer->GetInstanceHandle()) & ~GpuDriven::kStateVisible : renderer->GetLod();
    }
    InstancedMeshManager& Instancing() { return static_cast<TexturedMeshRenderSystem*>(scene.GetSystem("TexturedMeshRenderSystem").get())->GetInstancedMeshManager(); }

    uint32_t CountVisible() {
        uint32_t count = 0;
        for (const EntityHandle& entity : models) {
            count += IsVisible(entity) ? 1 : 0;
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

/// <summary>GPU の判定(見えるか・LOD)が CPU の Frustum / SelectLod と一致し、1体ずつ描いた絵とも同じになること</summary>
TestCaseResult GpuCulling_MatchesTheCpu() {
    TestCaseResult r;
    RenderWorld world;
    std::mt19937 rng(21);
    std::uniform_real_distribution<float> unit(-1.f, 1.f);
    auto scatter = [&](const EntityHandle& _entity) {
        world.scene.GetComponent<Translate>(_entity)->value = Vec3f(unit(rng), unit(rng), unit(rng)) * 60.f;
        world.scene.GetComponent<Rotate>(_entity)->value    = RandomRotation(rng);
        world.scene.GetComponent<Scale>(_entity)->value     = {1.f + std::fabs(unit(rng)), 1.f + std::fabs(unit(rng)), 1.f + std::fabs(unit(rng))};
    };
    for (int i = 0; i < 400; ++i) {
        scatter(world.AddModel({}));
    }
    std::vector<uint32_t> lods(world.models.size(), 0);
    size_t visibleWrong = 0, lodWrong = 0, borderline = 0, visible = 0;
    size_t worstPixels = 0, comparedImages = 0;
    for (int frame = 0; frame < 24; ++frame) {
        world.SetCamera(Vec3f(unit(rng), unit(rng), unit(rng)) * 40.f, RandomRotation(rng));
        // 一部だけ動かし、色も変える。変わった所だけを送る仕組みが、送り漏れを起こさないか
        for (size_t i = frame % 7; i < world.models.size(); i += 7) {
            scatter(world.models[i]);
            world.scene.GetComponent<ModelMeshRenderer>(world.models[i])->FindMaterial(&world.scene, 0)->color_ = {std::fabs(unit(rng)), std::fabs(unit(rng)), std::fabs(unit(rng)), 1.f};
        }
        const Image gpu = world.Draw();
        const Frustum frustum(CameraManager::GetInstance()->GetTransform(&world.scene));
        for (size_t i = 0; i < world.models.size(); ++i) {
            const ModelMeshData* model  = world.scene.GetComponent<ModelMeshRenderer>(world.models[i])->GetModelData();
            const BoundingSphere bounds = model->bounds.Transformed(world.scene.GetComponent<Matrix>(world.models[i])->value);
            // 境目ぎりぎりは、GPU と CPU の丸めの違いでどちらに転んでもよい
            auto resized = [&](float _scale) { BoundingSphere sphere = bounds; sphere.radius *= _scale; return sphere; };
            const bool isEdge = frustum.Intersects(resized(0.9999f)) != frustum.Intersects(resized(1.0001f));
            lods[i]           = SelectLod(frustum.ProjectedSize(bounds), lods[i], model->lodSwitchSizes);
            borderline += isEdge ? 1 : 0;
            visible += world.IsVisible(world.models[i]) ? 1 : 0;
            visibleWrong += !isEdge && world.IsVisible(world.models[i]) != frustum.Intersects(bounds) ? 1 : 0;
            lodWrong += world.GetLod(world.models[i]) != lods[i] ? 1 : 0;
        }
        // 板は CPU の経路には無いので、板になった物がいない画だけを比べる
        if (std::none_of(lods.begin(), lods.end(), [&](uint32_t _lod) { return world.scene.GetComponent<ModelMeshRenderer>(world.models[0])->GetModelData()->IsImpostor(_lod); })) {
            for (size_t i = 0; i < world.models.size(); ++i) {
                ModelMeshRenderer* renderer = world.scene.GetComponent<ModelMeshRenderer>(world.models[i]);
                renderer->SetLod(lods[i]);
                renderer->SetForceNonInstanced(true);
            }
            const Image cpu = world.Draw();
            comparedImages += CountDrawnPixels(cpu) > 1000 ? 1 : 0;
            worstPixels     = (std::max)(worstPixels, CountDifferentPixels(gpu, cpu, 8) * 1000 / (std::max)(size_t(1), CountDrawnPixels(cpu)));
            for (const EntityHandle& entity : world.models) {
                world.scene.GetComponent<ModelMeshRenderer>(entity)->SetForceNonInstanced(false);
            }
            std::fill(lods.begin(), lods.end(), 0u); // まとめる経路に戻ると番号が振り直される
            world.Draw();
            for (size_t i = 0; i < lods.size(); ++i) {
                lods[i] = world.GetLod(world.models[i]);
            }
        }
    }
    Check(r, visible > 100 && visibleWrong == 0 && borderline < 20, std::format("visibility: {} visible, {} wrong, {} borderline", visible, visibleWrong, borderline));
    Check(r, lodWrong == 0, std::format("LOD: {} wrong", lodWrong));
    Check(r, comparedImages >= 5 && worstPixels <= 5, std::format("{} images: at most {} / 1000 of the drawn pixels differ from drawing one by one", comparedImages, worstPixels));
    return r;
}

/// <summary>候補が累積和の1周分(256 ブロック = 65536 件)を超えても、詰める位置がずれないこと</summary>
TestCaseResult GpuCulling_ManyBlocks() {
    TestCaseResult r;
    RenderWorld world(2048);
    std::mt19937 rng(22);
    std::uniform_real_distribution<float> unit(-1.f, 1.f);
    for (int i = 0; i < 20000; ++i) {
        world.AddModel(Vec3f(unit(rng), unit(rng), unit(rng)) * 300.f, 1.f + std::fabs(unit(rng)));
    }
    world.SetCamera({0.f, 0.f, -100.f});
    RenderCulling::isEnabled = false;
    const Image all          = world.Draw();
    RenderCulling::isEnabled = true;
    const Image culled       = world.Draw();
    const uint32_t visible   = world.CountVisible();
    Check(r, CountDrawnPixels(all) > 10000 && visible > 1000 && visible < 10000 && CountDifferentPixels(all, culled) == 0,
        std::format("{} of 20000 kept, {} pixels drawn, {} differ", visible, CountDrawnPixels(all), CountDifferentPixels(all, culled)));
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

/// <summary>画素の成分の差の平均(0〜255)。数え方が画面全体だと小さな物の違いが埋もれるので、どちらかに何か描かれた画素だけで割る</summary>
double MeanDifference(const Image& _a, const Image& _b) {
    double sum   = 0.0;
    size_t count = 0;
    for (size_t i = 0; i + 3 < _a.size() && _a.size() == _b.size(); i += 4) {
        if (_a[i + 3] == 0 && _b[i + 3] == 0) {
            continue;
        }
        ++count;
        for (size_t c = 0; c < 3; ++c) {
            sum += std::abs(int(_a[i + c]) * _a[i + 3] - int(_b[i + c]) * _b[i + 3]) / (255.0 * 3.0);
        }
    }
    return count > 0 ? sum / static_cast<double>(count) : 255.0;
}

/// <summary>描かれた面積(画素)。縁の半透明の画素は、不透明度の分だけ数える</summary>
double DrawnArea(const Image& _image) {
    double sum = 0.0;
    for (size_t i = 3; i < _image.size(); i += 4) {
        sum += _image[i] / 255.0;
    }
    return sum;
}

/// <summary>境目の前後でだけ段が変わり、境目の上では行き来しないこと</summary>
TestCaseResult Lod_SwitchesOnceAtEachBoundary() {
    TestCaseResult r;
    const std::vector<float> sizes = {0.25f, 0.06f, 0.02f};
    uint32_t lod = 0, switches = 0;
    for (float size = 1.f; size > 0.001f; size *= 0.99f) {
        const uint32_t next = SelectLod(size, lod, sizes);
        switches += next != lod ? 1 : 0;
        r.passed &= next == lod || next == lod + 1;
        lod = next;
    }
    Check(r, lod == 3 && switches == 3, std::format("moving away: ends at {} after {} switches", lod, switches));
    for (float size = 0.001f; size < 1.f; size *= 1.01f) {
        const uint32_t next = SelectLod(size, lod, sizes);
        switches += next != lod ? 1 : 0;
        lod = next;
    }
    Check(r, lod == 0 && switches == 6, std::format("coming back: ends at {} after {} switches", lod, switches));

    switches = 0;
    for (int i = 0; i < 1000; ++i) {
        const uint32_t next = SelectLod(0.25f * (1.f + 0.05f * std::sin(static_cast<float>(i))), lod, sizes);
        switches += next != lod ? 1 : 0;
        lod = next;
    }
    Check(r, switches <= 1, std::format("trembling at a boundary: {} switches in 1000 frames", switches));
    Check(r, SelectLod(1.f, 7, sizes) == 0 && SelectLod(0.f, 7, {}) == 0, "an out-of-range level is brought back");
    return r;
}

/// <summary>LOD のファイルが読まれ、距離どおりの段で描かれ、絵が元のモデルから大きく外れないこと</summary>
TestCaseResult Lod_LooksLikeTheOriginal() {
    TestCaseResult r;
    RenderWorld world;
    for (int i = 0; i < 9; ++i) {
        // 回転で模様の向きも変え、板の方位の選び間違い・左右の裏返りを差として拾う
        EntityHandle entity = world.AddModel({float(i % 3 - 1) * 3.f, float(i / 3 - 1) * 3.f, 0.f});
        world.scene.GetComponent<Rotate>(entity)->value = Quaternion::RotateAxisAngle({0.f, 1.f, 0.f}, 0.7f * static_cast<float>(i));
    }
    ModelMeshData* model = world.scene.GetComponent<ModelMeshRenderer>(world.models[0])->GetModelData();
    Check(r, model->lods.size() == 2 && model->hasImpostor, std::format("{} coarser meshes, impostor {}", model->lods.size(), model->hasImpostor));

    const std::vector<float> switchSizes = model->lodSwitchSizes;
    const uint32_t triangles[] = {model->GetLodMesh(0, 0)->GetIndexSize() / 3, model->GetLodMesh(1, 0)->GetIndexSize() / 3, model->GetLodMesh(2, 0)->GetIndexSize() / 3};
    Check(r, triangles[0] > triangles[1] && triangles[1] > triangles[2], std::format("{} -> {} -> {} triangles", triangles[0], triangles[1], triangles[2]));

    // 大きさ = 半径 / tan(22.5度) / 距離
    const float distances[] = {8.f, 20.f, 60.f, 160.f};
    for (uint32_t expected = 0; expected < 4; ++expected) {
        world.SetCamera({0.f, 0.f, -distances[expected]});
        world.Draw();
        uint32_t matched = 0;
        for (const EntityHandle& entity : world.models) {
            matched += world.GetLod(entity) == expected ? 1 : 0;
        }
        const Image selected  = world.Draw();
        model->lodSwitchSizes = {};
        const Image original  = world.Draw();
        model->lodSwitchSizes = switchSizes;
        const double difference = MeanDifference(selected, original);
        const double coverage   = DrawnArea(selected) / (std::max)(DrawnArea(original), 1.0);
        Check(r, matched == world.models.size() && difference < 40.0 && std::fabs(coverage - 1.0) < 0.2,
            std::format("{:.0f} m: {} of 9 at level {}, covers {:.2f} of the original, mean difference {:.1f} / 255", distances[expected], matched, expected, coverage, difference));
    }

    // 板どうしの向き: 近づいて大きく描き、方位が1つずれた絵より正しい絵のほうが元に近いことを確かめる
    world.SetCamera({0.f, 0.f, -14.f});
    model->lodSwitchSizes = {};
    const Image original  = world.Draw();
    model->lodSwitchSizes = {100.f, 100.f, 100.f};
    const Image impostor  = world.Draw();
    for (const EntityHandle& entity : world.models) {
        Quaternion& rotate = world.scene.GetComponent<Rotate>(entity)->value;
        rotate             = Quaternion(rotate * Quaternion::RotateAxisAngle({0.f, 1.f, 0.f}, std::numbers::pi_v<float> * 0.5f));
    }
    const Image turned    = world.Draw();
    model->lodSwitchSizes = switchSizes;
    const double right = MeanDifference(original, impostor);
    const double wrong = MeanDifference(original, turned);
    Check(r, right < wrong * 0.8, std::format("impostor direction: difference {:.1f} with the right view, {:.1f} with a view turned by 90 degrees", right, wrong));
    return r;
}

/// <summary>3体未満で個別に描くときも、粗いメッシュに替わること(板は使わない)</summary>
TestCaseResult Lod_WorksWithoutInstancing() {
    TestCaseResult r;
    RenderWorld world;
    world.AddModel({0.f, 0.f, 0.f});
    ModelMeshRenderer* renderer = world.scene.GetComponent<ModelMeshRenderer>(world.models[0]);
    world.SetCamera({0.f, 0.f, -160.f});
    const Image image = world.Draw();
    Check(r, renderer->GetLod() == 3 && CountDrawnPixels(image) > 50, std::format("level {}, {} pixels drawn", renderer->GetLod(), CountDrawnPixels(image)));
    Check(r, &renderer->GetLodMesh(0) == renderer->GetModelData()->lods[1]->submeshes[0].mesh, "the coarsest mesh is used instead of the impostor");
    return r;
}

/// <summary>
/// プリミティブは、まとめて描く間は自前のメッシュを持たず、個別に描く時に作る。定数もフレーム用の領域から取る。
/// 色の違う2個を個別に描き、それぞれの色で出ること(切り出した定数が混ざらないこと)を見る。
/// まとめて描いた絵との一致は Primitive_InstancedMatchesOneByOne が見る
/// </summary>
TestCaseResult Primitive_DrawsWithoutInstancing() {
    TestCaseResult r;
    RenderWorld world;
    const std::vector<EntityHandle> boxes = {
        world.AddBox({-1.5f, 0.f, 0.f}, {1.f, 1.f, 1.f}, {1.f, 0.2f, 0.2f, 1.f}),
        world.AddBox({1.5f, 0.f, 0.f}, {1.f, 1.f, 1.f}, {0.2f, 1.f, 0.2f, 1.f})};
    world.SetCamera({0.f, 0.f, -10.f});
    world.Draw();
    Check(r, world.scene.GetComponent<BoxRenderer>(boxes[0])->GetMeshGroupSize() == 0, "an instanced box has no vertex buffer of its own");
    for (const EntityHandle& entity : boxes) {
        world.scene.GetComponent<BoxRenderer>(entity)->SetInstancing(false);
    }
    const Image image = world.Draw();
    size_t red = 0, green = 0;
    for (size_t i = 0; i + 3 < image.size(); i += 4) {
        const int other = (std::max)(image[i], image[i + 2]); // RGBA でも BGRA でも緑は1番目
        red += other > image[i + 1] + 40 ? 1 : 0;
        green += image[i + 1] > other + 40 ? 1 : 0;
    }
    Check(r, world.scene.GetComponent<BoxRenderer>(boxes[0])->GetMeshGroupSize() == 1, "drawing one by one creates it");
    Check(r, red > 10000 && green > 10000, std::format("{} red and {} green pixels", red, green));
    return r;
}

/// <summary>同じモデルを読むレンダラーはメッシュ群を1組だけ持ち、片方を消しても、足しても、もう片方に影響しないこと</summary>
TestCaseResult ModelMeshes_AreSharedBetweenRenderers() {
    TestCaseResult r;
    RenderWorld world;
    const EntityHandle a = world.AddModel({-1.f, 0.f, 0.f});
    const EntityHandle b = world.AddModel({1.f, 0.f, 0.f});
    auto rendererOf      = [&](const EntityHandle& _entity) { return world.scene.GetComponent<ModelMeshRenderer>(_entity); };
    const auto group     = rendererOf(a)->GetMeshGroup();
    Check(r, group == rendererOf(b)->GetMeshGroup() && !group->empty(), "two renderers of one model hold the same mesh group");

    // 2つのモデルを持つレンダラーは、並びが違うので別の組になる
    const EntityHandle two = world.AddPose({0.f, 1.5f, 0.f}, 1.f);
    world.scene.AddComponent<ModelMeshRenderer>(two);
    rendererOf(two)->AddModel(kEngineResourceDirectory + "/Models/LodSample", "sphere.obj");
    rendererOf(two)->AddModel(kEngineResourceDirectory + "/Models/LodSample", "sphere.obj");
    rendererOf(two)->Initialize(&world.scene, two);
    const size_t meshes = group->size();
    Check(r, rendererOf(two)->GetMeshGroup()->size() == meshes * 2 && rendererOf(two)->GetModelSlot(1)->meshOffset == meshes,
        std::format("two slots: {} meshes", rendererOf(two)->GetMeshGroup()->size()));

    rendererOf(b)->PushBackMesh((*group)[0]);
    rendererOf(b)->ResizeTransformBuffer2MeshGroupSize(); // 描画はメッシュ数ぶん添字で引くので、揃えてから描く
    rendererOf(b)->ResizeMaterialBuffer2MeshGroupSize();
    Check(r, group->size() == meshes && rendererOf(b)->GetMeshGroup()->size() == meshes + 1, "adding a mesh copies the shared group first");

    world.SetCamera({0.f, 0.f, -6.f});
    world.Draw();
    rendererOf(a)->Finalize();
    Check(r, (*group)[0].GetVertexBuffer().IsValid() && !(*group)[0].vertexes_.empty(), "finalizing one renderer keeps the shared meshes");
    rendererOf(a)->Initialize(&world.scene, a);
    Check(r, CountDrawnPixels(world.Draw()) > 1000, "still drawn");
    return r;
}

/// <summary>
/// まとめて描いた絵 _instanced と、同じ Box を1個ずつ描いた絵が一致することを見る。終わったら、まとめて描く設定に戻す
/// </summary>
void CheckMatchesOneByOne(TestCaseResult& _r, RenderWorld& _world, const std::vector<EntityHandle>& _boxes, const Image& _instanced, const char* _label) {
    auto setInstancing = [&](bool _isInstancing) {
        for (const EntityHandle& entity : _boxes) {
            _world.scene.GetComponent<BoxRenderer>(entity)->SetInstancing(_isInstancing);
        }
    };
    bool isInstanced = true;
    for (const EntityHandle& entity : _boxes) {
        isInstanced &= _world.Instancing().IsUsed(_world.scene.GetComponent<BoxRenderer>(entity)->GetInstanceHandle());
    }
    setInstancing(false);
    const Image one     = _world.Draw();
    const size_t drawn  = CountDrawnPixels(one);
    const size_t differ = CountDifferentPixels(_instanced, one, 8);
    Check(_r, isInstanced && drawn > 1000 && differ * 1000 <= drawn * 5, std::format("{}: {} of {} drawn pixels differ from drawing one by one{}", _label, differ, drawn, isInstanced ? "" : " (not instanced)"));
    setInstancing(true);
}

TestCaseResult Primitive_InstancedMatchesOneByOne() {
    TestCaseResult r;
    RenderWorld world;
    const std::vector<EntityHandle> boxes = {
        world.AddBox({-1.5f, 0.f, 0.f}, {1.f, 1.f, 1.f}, {1.f, 0.2f, 0.2f, 1.f}),
        world.AddBox({1.5f, 0.f, 0.f}, {1.f, 1.f, 1.f}, {0.2f, 1.f, 0.2f, 1.f})};
    world.SetCamera({0.f, 0.f, -10.f});
    CheckMatchesOneByOne(r, world, boxes, world.Draw(), "same size");
    return r;
}

/// <summary>大きさの違う Box をまとめて描いても、それぞれの大きさで出ること(共有の形を型だけで引くと、最初の1個の形になる)</summary>
TestCaseResult Primitive_InstancedKeepsEachSize() {
    TestCaseResult r;
    RenderWorld world;
    const std::vector<EntityHandle> boxes = {
        world.AddBox({-1.5f, 0.f, 0.f}, {1.f, 1.f, 1.f}, {1.f, 0.2f, 0.2f, 1.f}),
        world.AddBox({1.5f, 0.f, 0.f}, {0.4f, 1.6f, 0.4f}, {0.2f, 1.f, 0.2f, 1.f})};
    world.SetCamera({0.f, 0.f, -10.f});
    CheckMatchesOneByOne(r, world, boxes, world.Draw(), "two sizes");
    return r;
}

/// <summary>まとめて描いている Box の大きさを変えて RebuildMesh すると絵に反映され、古い番号は回収されること</summary>
TestCaseResult Primitive_InstancedRebuildMesh() {
    TestCaseResult r;
    RenderWorld world;
    const std::vector<EntityHandle> boxes = {
        world.AddBox({-1.5f, 0.f, 0.f}, {1.f, 1.f, 1.f}, {1.f, 0.2f, 0.2f, 1.f}),
        world.AddBox({1.5f, 0.f, 0.f}, {1.f, 1.f, 1.f}, {0.2f, 1.f, 0.2f, 1.f})};
    auto boxOf = [&](int _i) { return world.scene.GetComponent<BoxRenderer>(boxes[_i]); };
    world.SetCamera({0.f, 0.f, -10.f});
    const Image before            = world.Draw();
    const InstanceHandle kept     = boxOf(0)->GetInstanceHandle();
    const InstanceHandle replaced = boxOf(1)->GetInstanceHandle();

    boxOf(1)->GetPrimitive().halfSize_ = {0.4f, 1.6f, 0.4f};
    boxOf(1)->RebuildMesh();
    const Image after = world.Draw();
    Check(r, CountDifferentPixels(before, after, 8) > 1000, std::format("resizing changes {} pixels", CountDifferentPixels(before, after, 8)));
    Check(r, boxOf(0)->GetInstanceHandle() == kept && !world.Instancing().IsUsed(replaced), "the other box keeps its instance, the old one is released");
    CheckMatchesOneByOne(r, world, boxes, after, "after resizing");
    return r;
}

/// <summary>LOD も板も無いモデルは、まとめて描いても1個ずつ描いた絵と同じになること</summary>
TestCaseResult Model_WithoutLodMatchesOneByOne() {
    TestCaseResult r;
    RenderWorld world;
    for (int i = 0; i < 3; ++i) {
        world.AddModel({float(i - 1) * 2.5f, 0.f, 0.f}, 1.f, "/Models");
    }
    auto rendererOf = [&](int _i) { return world.scene.GetComponent<ModelMeshRenderer>(world.models[_i]); };
    world.SetCamera({0.f, 0.f, -10.f});
    const Image instanced  = world.Draw();
    const bool isInstanced = world.Instancing().IsUsed(rendererOf(0)->GetInstanceHandle());
    Check(r, isInstanced && rendererOf(0)->GetModelData()->lods.empty() && !rendererOf(0)->GetModelData()->hasImpostor, "three models without LOD are instanced");
    for (int i = 0; i < 3; ++i) {
        rendererOf(i)->SetForceNonInstanced(true);
    }
    const Image one     = world.Draw();
    const size_t drawn  = CountDrawnPixels(one);
    const size_t differ = CountDifferentPixels(instanced, one, 8);
    Check(r, drawn > 1000 && differ * 1000 <= drawn * 5, std::format("{} of {} drawn pixels differ from drawing one by one", differ, drawn));
    return r;
}

/// <summary>まとめて描く LOD の無いモデルが影を落とすこと。モデルはカメラの後ろに置くので、絵の違いは影だけになる</summary>
TestCaseResult Model_WithoutLodCastsShadow() {
    TestCaseResult r;
    RenderWorld world;
    world.AddBox({0.f, -0.5f, 0.f}, {8.f, 0.5f, 8.f}, {1.f, 1.f, 1.f, 1.f});
    world.SetCamera({0.f, 10.f, 0.f}, Quaternion::RotateAxisAngle({1.f, 0.f, 0.f}, 1.5707963f));
    const Image lit = world.Draw();
    // 光の向き (0.4, -0.8, 0.45) に高さ 20 ぶん進むと (10, 11.25) ずれるので、影は床の中央に落ちる
    for (int i = 0; i < 3; ++i) {
        world.AddModel({-10.f + float(i - 1) * 3.f, 20.f, -11.25f}, 1.f, "/Models");
    }
    const Image shadowed    = world.Draw();
    const bool isInstanced  = world.Instancing().IsUsed(world.scene.GetComponent<ModelMeshRenderer>(world.models[0])->GetInstanceHandle());
    const size_t differ     = CountDifferentPixels(lit, shadowed, 8);
    Check(r, isInstanced && differ > 500, std::format("{} pixels of the floor are shadowed", differ));
    return r;
}

/// <summary>原点から 90km 離れた場所でも(桁落ちを見分けやすいよう、実際に使う 10km より大きく取る)、原点の近くと同じ絵になること</summary>
TestCaseResult CameraRelative_SameImageFarAway() {
    TestCaseResult r;
    // どちらも 1/128 の倍数にして、位置そのものは float で正確に表せるようにする(残る差は描画の計算の誤差だけになる)
    const Vec3f offsets[] = {{0.f, 0.f, 0.f}, {65536.f, 512.f, -65536.f}};
    Image images[2][2];
    for (int place = 0; place < 2; ++place) {
        RenderWorld world;
        for (int i = 0; i < 12; ++i) {
            world.AddModel(Vec3f(offsets[place] + Vec3f(float(i % 4) * 0.75f - 1.125f, float(i / 4) * 0.75f - 0.75f, float(i) * 0.25f)), 0.25f);
        }
        for (int step = 0; step < 2; ++step) {
            // カメラを 1/128 (約 8mm)だけ動かす。遠くで桁落ちしていると、この動きが絵に正しく出ない
            world.SetCamera(Vec3f(offsets[place] + Vec3f(float(step) / 128.f, 0.f, -4.f)), Quaternion::RotateAxisAngle({0.f, 1.f, 0.f}, 0.1f));
            images[place][step] = world.Draw();
        }
    }
    const size_t drawn = CountDrawnPixels(images[0][0]);
    const size_t moved = CountDifferentPixels(images[0][0], images[0][1], 8);
    for (int step = 0; step < 2; ++step) {
        const size_t different = CountDifferentPixels(images[0][step], images[1][step], 8);
        // 照明と影は絶対座標のまま計算しているので、完全には一致しない。2026-12-28 の実測でずれた画素は 4%、
        // カメラ相対にする前の式(ビュー行列に平行移動を含める)では 17%。その間に境目を置く
        Check(r, drawn > 10000 && different * 100 < drawn * 8, std::format("camera {}: {} of {} pixels differ far away", step, different, drawn));
    }
    Check(r, moved > 0, std::format("moving the camera by 8 mm changes {} pixels", moved));
    return r;
}

} // namespace

std::vector<TestCaseEntry> MakeRenderTestCases() {
    return {
        {"Frustum_MatchesScalarOracle", &Frustum_MatchesScalarOracle},
        {"Bounds_ContainEveryVertex", &Bounds_ContainEveryVertex},
        {"Culling_KeepsTheImage", &Culling_KeepsTheImage},
        {"GpuCulling_MatchesTheCpu", &GpuCulling_MatchesTheCpu},
        {"GpuCulling_ManyBlocks", &GpuCulling_ManyBlocks},
        {"Instances_FollowTheirOwners", &Instances_FollowTheirOwners},
        {"Lod_SwitchesOnceAtEachBoundary", &Lod_SwitchesOnceAtEachBoundary},
        {"Lod_LooksLikeTheOriginal", &Lod_LooksLikeTheOriginal},
        {"Lod_WorksWithoutInstancing", &Lod_WorksWithoutInstancing},
        {"Primitive_DrawsWithoutInstancing", &Primitive_DrawsWithoutInstancing},
        {"ModelMeshes_AreSharedBetweenRenderers", &ModelMeshes_AreSharedBetweenRenderers},
        {"Primitive_InstancedMatchesOneByOne", &Primitive_InstancedMatchesOneByOne},
        {"Primitive_InstancedKeepsEachSize", &Primitive_InstancedKeepsEachSize},
        {"Primitive_InstancedRebuildMesh", &Primitive_InstancedRebuildMesh},
        {"Model_WithoutLodMatchesOneByOne", &Model_WithoutLodMatchesOneByOne},
        {"Model_WithoutLodCastsShadow", &Model_WithoutLodCastsShadow},
        {"CameraRelative_SameImageFarAway", &CameraRelative_SameImageFarAway},
    };
}

} // namespace OriGine::Test
