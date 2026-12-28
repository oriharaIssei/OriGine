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
            matched += world.scene.GetComponent<ModelMeshRenderer>(entity)->GetLod() == expected ? 1 : 0;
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
        {"Instances_FollowTheirOwners", &Instances_FollowTheirOwners},
        {"Lod_SwitchesOnceAtEachBoundary", &Lod_SwitchesOnceAtEachBoundary},
        {"Lod_LooksLikeTheOriginal", &Lod_LooksLikeTheOriginal},
        {"Lod_WorksWithoutInstancing", &Lod_WorksWithoutInstancing},
        {"CameraRelative_SameImageFarAway", &CameraRelative_SameImageFarAway},
    };
}

} // namespace OriGine::Test
