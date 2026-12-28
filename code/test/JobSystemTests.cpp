#include "test/JobSystemTests.h"

/// stl
#include <atomic>
#include <cstring>
#include <format>
#include <map>
#include <random>
#include <set>
#include <string>

#include "Engine.h"
#include "job/JobSystem.h"

/// ECS
#include "chunk/ChunkAllocator.h"
#include "component/collision/CollisionPushBackInfo.h"
#include "component/collision/collider/AABBCollider.h"
#include "component/collision/collider/OBBCollider.h"
#include "component/collision/collider/SphereCollider.h"
#include "component/physics/Rigidbody.h"
#include "component/transform/TransformComponents.h"
#include "scene/Scene.h"
#include "system/collision/CollisionCheckSystem.h"
#include "system/collision/CollisionPushBackSystem.h"
#include "system/collision/SpatialHash.h"
#include "system/movement/MoveSystemByRigidBody.h"

using namespace OriGine;

namespace OriGine::Test {

namespace {

void Check(TestCaseResult& _r, bool _ok, const std::string& _what) {
    _r.passed &= _ok;
    _r.diagnosticLines.push_back(std::format("[{}] {}", _ok ? "ok  " : "FAIL", _what));
}

/// <summary>テストの間だけスレッド数を変え、終わったら既定に戻す</summary>
struct ScopedThreads {
    explicit ScopedThreads(uint32_t _count) { JobSystem::GetInstance()->Start(_count); }
    ~ScopedThreads() { JobSystem::GetInstance()->Start(); }
};

/// <summary>
/// 範囲がちょうど1回ずつ配られること。空・1件・分けない件数を混ぜて間を空けずに繰り返し、
/// 前の仕事から抜けるのが遅れたワーカーが次の仕事を壊さないかも見る
/// </summary>
TestCaseResult ParallelFor_CoversEachIndexOnce() {
    TestCaseResult r;
    // 16 より多いスレッドは、コア数を超えて割り込まれる状況を作るため
    for (const uint32_t threads : {1u, 2u, 7u, 16u, 32u}) {
        ScopedThreads scoped(threads);
        JobSystem* jobs = JobSystem::GetInstance();
        Check(r, jobs->GetThreadCount() == threads, std::format("{} threads started", threads));

        std::mt19937 rng(threads);
        std::vector<std::atomic<uint8_t>> hits(3000);
        std::set<uint32_t> workers;
        int wrong = 0;
        for (int repeat = 0; repeat < 3000; ++repeat) {
            const uint32_t count = repeat % 10 == 0 ? repeat % 3 : rng() % 3000;
            const uint32_t grain = rng() % 40;
            for (uint32_t i = 0; i < count; ++i) {
                hits[i].store(0, std::memory_order_relaxed);
            }
            std::atomic<bool> badWorker = false;
            jobs->ParallelFor(count, grain, [&](uint32_t _begin, uint32_t _end, uint32_t _worker) {
                badWorker = badWorker || _worker >= threads;
                for (uint32_t i = _begin; i < _end; ++i) {
                    hits[i].fetch_add(1, std::memory_order_relaxed);
                }
            });
            // 戻った時点で全部終わっていること
            for (uint32_t i = 0; i < count; ++i) {
                wrong += hits[i].load(std::memory_order_relaxed) != 1;
            }
            wrong += badWorker;
        }
        Check(r, wrong == 0, std::format("{} threads: {} indices were not visited exactly once", threads, wrong));
    }
    return r;
}

TestCaseResult ParallelFor_NestedRunsInline() {
    TestCaseResult r;
    ScopedThreads scoped(4);
    JobSystem* jobs = JobSystem::GetInstance();
    std::atomic<uint32_t> total{0};
    std::atomic<bool> sameWorker{true};
    jobs->ParallelFor(64, 1, [&](uint32_t _begin, uint32_t _end, uint32_t _outer) {
        for (uint32_t i = _begin; i < _end; ++i) {
            jobs->ParallelFor(100, 1, [&](uint32_t _b, uint32_t _e, uint32_t _inner) {
                total += _e - _b;
                if (_inner != _outer) {
                    sameWorker = false;
                }
            });
        }
    });
    Check(r, total == 6400, std::format("all nested work ran ({})", total.load()));
    Check(r, sameWorker, "nested work stays on the same worker index");
    return r;
}

/// <summary>並列処理の中で Entity を作ると検出されること。1 スレッドで動く件数でも見逃さない</summary>
TestCaseResult StructuralChange_IsDetected() {
    TestCaseResult r;
    ChunkAllocator allocator(16);
    Scene scene("structural", &allocator);
    scene.InitializeECS();
    const uint32_t before = JobSystem::GetViolationCount();
    const EntityHandle entity = scene.CreateEntity("Outside");
    scene.AddComponent<Translate>(entity);
    Check(r, JobSystem::GetViolationCount() == before, "no report outside parallel work");
    JobSystem::GetInstance()->ParallelFor(1, 1, [&](uint32_t, uint32_t, uint32_t) { scene.CreateEntity("Inside"); });
    Check(r, JobSystem::GetViolationCount() == before + 1, "creating an entity inside is reported");
    JobSystem::GetInstance()->ParallelFor(1, 1, [&](uint32_t, uint32_t, uint32_t) { scene.AddComponent<Rigidbody>(entity); });
    Check(r, JobSystem::GetViolationCount() > before + 1, "adding a component inside is reported");
    return r;
}

/// <summary>登録の並べ替えを手分けしても、候補ペアの中身と順番が 1 スレッドと同じこと(またぐセルが多い大きな箱も混ぜる)</summary>
TestCaseResult SpatialHash_SameForAnyThreadCount() {
    TestCaseResult r;
    // 2 つ目は格子が広すぎて比較ソートに切り替わる配置
    for (const bool withOutlier : {false, true}) {
        std::vector<std::pair<uint32_t, uint32_t>> expected;
        for (const uint32_t threads : {1u, 3u, 8u}) {
            ScopedThreads scoped(threads);
            std::mt19937 rng(5);
            std::uniform_real_distribution<float> unit(-1.f, 1.f);
            SpatialHash hash(10.f);
            for (int i = 0; i < 4000; ++i) {
                Bounds::AABB box;
                box.center   = Vec3f(unit(rng), unit(rng), unit(rng)) * 100.f;
                const float half = i % 50 == 0 ? 15.f : 1.f;
                box.halfSize = Vec3f(half, half, half);
                hash.Insert(EntityHandle(), box);
            }
            if (withOutlier) {
                Bounds::AABB box;
                box.center   = Vec3f(1.e6f, 1.e6f, 1.e6f);
                box.halfSize = Vec3f(1.f, 1.f, 1.f);
                hash.Insert(EntityHandle(), box);
            }
            std::vector<std::pair<uint32_t, uint32_t>> pairs;
            hash.GetAllPairsIndexed(pairs);
            if (threads == 1) {
                expected = pairs;
                Check(r, expected.size() > 1000, std::format("{} pairs (outlier={})", expected.size(), withOutlier));
            } else {
                Check(r, pairs == expected, std::format("{} threads give the same pairs in the same order (outlier={})", threads, withOutlier));
            }
        }
    }
    return r;
}

/// <summary>移動・行列・衝突・押し戻しを数フレーム回した後の状態を、全部つなげたもの</summary>
struct SceneSnapshot {
    std::vector<float> values;
    std::vector<std::map<int, CollisionState>> states;
    size_t contacts = 0;
    bool operator==(const SceneSnapshot& _o) const {
        // NaN や -0 も含めてビットで比べる
        return values.size() == _o.values.size() && std::memcmp(values.data(), _o.values.data(), values.size() * sizeof(float)) == 0 && states == _o.states;
    }
};

SceneSnapshot SimulateScene(uint32_t _threads) {
    ScopedThreads scoped(_threads);
    std::mt19937 rng(21);
    std::uniform_real_distribution<float> unit(-1.f, 1.f);
    ChunkAllocator allocator(64);
    Scene scene("parallel", &allocator);
    scene.InitializeECS();
    const CollisionCategory category("JobSystemTest", 1u);

    constexpr int kCount = 3000;
    std::vector<EntityHandle> handles;
    std::map<EntityHandle, int> indexOf;
    const auto setUp = [&]<typename T>(const EntityHandle& _handle) {
        scene.AddComponent<T>(_handle);
        scene.GetComponent<T>(_handle)->SetCollisionCategory(category);
        return scene.GetComponent<T>(_handle);
    };
    for (int i = 0; i < kCount; ++i) {
        const EntityHandle h = scene.CreateEntity("Body");
        scene.AddComponents<Scale, Rotate, Translate, Matrix>(h);
        scene.GetComponent<Scale>(h)->value     = Vec3f(1.f, 1.f, 1.f);
        scene.GetComponent<Rotate>(h)->value    = Quaternion::Normalize(Quaternion(unit(rng), unit(rng), unit(rng), 1.5f));
        scene.GetComponent<Translate>(h)->value = Vec3f(unit(rng), unit(rng), unit(rng)) * 25.f;
        scene.AddComponent<Rigidbody>(h);
        scene.GetComponent<Rigidbody>(h)->SetVelocity(Vec3f(unit(rng), unit(rng), unit(rng)) * 10.f);
        scene.AddComponent<CollisionPushBackInfo>(h);
        scene.GetComponent<CollisionPushBackInfo>(h)->SetPushBackType(i % 2 ? CollisionPushBackType::PushBack : CollisionPushBackType::Reflect);
        // 球が多く、箱は少し。一部は 2 種類のコライダーを持つ
        if (i % 4 != 0) {
            setUp.template operator()<SphereCollider>(h)->SetLocalRadius(1.f);
        }
        if (i % 4 == 0 || i % 9 == 0) {
            setUp.template operator()<OBBCollider>(h)->GetLocalShapePtr()->halfSize_ = {1.f, 0.5f, 0.8f};
        }
        if (i % 13 == 0) {
            setUp.template operator()<AABBCollider>(h)->GetLocalShapePtr()->halfSize = {1.f, 1.f, 1.f};
        }
        // コライダーの状態の表は相手のハンドル(毎回変わる uuid)で引くので、番号に直して比べる
        indexOf[h] = i;
        handles.push_back(h);
    }

    MoveSystemByRigidBody move;
    CollisionCheckSystem collision;
    CollisionPushBackSystem pushBack;
    move.SetScene(&scene);
    collision.SetScene(&scene);
    pushBack.SetScene(&scene);
    collision.Initialize();
    DeltaTimer* timer         = Engine::GetInstance()->GetDeltaTimer();
    const float previousDelta = timer->GetDeltaTime();
    timer->SetDeltaTime(0.05f);

    SceneSnapshot snapshot;
    for (int frame = 0; frame < 5; ++frame) {
        move.Update();
        scene.UpdateTransforms();
        collision.Update();
        pushBack.Update();
        scene.UpdateTransforms();
        for (const EntityHandle& h : handles) {
            const float* matrix = &scene.GetComponent<Matrix>(h)->value[0][0];
            snapshot.values.insert(snapshot.values.end(), matrix, matrix + 16);
            const float* velocity = scene.GetComponent<Rigidbody>(h)->GetVelocity().v;
            snapshot.values.insert(snapshot.values.end(), velocity, velocity + 3);
            const auto addStates = [&](const ICollider* _collider) {
                if (!_collider) {
                    return;
                }
                auto& states = snapshot.states.emplace_back();
                for (const auto& [other, state] : _collider->GetCollisionStateMap()) {
                    states[indexOf.at(other)] = state;
                }
                snapshot.contacts += states.size();
            };
            addStates(scene.GetComponent<SphereCollider>(h));
            addStates(scene.GetComponent<OBBCollider>(h));
            addStates(scene.GetComponent<AABBCollider>(h));
        }
    }
    collision.Finalize();
    timer->SetDeltaTime(previousDelta);
    return snapshot;
}

/// <summary>スレッド数を変えても、全 Entity の行列・速度・衝突状態がビット単位で同じこと</summary>
TestCaseResult Scene_SameForAnyThreadCount() {
    TestCaseResult r;
    const uint32_t violations    = JobSystem::GetViolationCount();
    const SceneSnapshot expected = SimulateScene(1);
    Check(r, expected.contacts > 1000, std::format("bodies really touched each other ({} contacts)", expected.contacts));
    for (const uint32_t threads : {2u, 5u, 8u, 16u}) {
        Check(r, SimulateScene(threads) == expected, std::format("{} threads give the same bits as 1 thread", threads));
    }
    Check(r, JobSystem::GetViolationCount() == violations, "no structural change happened inside parallel work");
    return r;
}

} // namespace

std::vector<TestCaseEntry> MakeJobSystemTestCases() {
    return {
        {"ParallelFor_CoversEachIndexOnce", ParallelFor_CoversEachIndexOnce},
        {"ParallelFor_NestedRunsInline", ParallelFor_NestedRunsInline},
        {"StructuralChange_IsDetected", StructuralChange_IsDetected},
        {"SpatialHash_SameForAnyThreadCount", SpatialHash_SameForAnyThreadCount},
        {"Scene_SameForAnyThreadCount", Scene_SameForAnyThreadCount},
    };
}

} // namespace OriGine::Test
