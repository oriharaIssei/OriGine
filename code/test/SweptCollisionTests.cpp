#include "test/SweptCollisionTests.h"

/// stl
#include <cmath>
#include <format>
#include <random>
#include <string>

#include "Engine.h"

/// ECS
#include "chunk/ChunkAllocator.h"
#include "component/collision/CollisionPushBackInfo.h"
#include "component/collision/collider/AABBCollider.h"
#include "component/collision/collider/CapsuleCollider.h"
#include "component/collision/collider/OBBCollider.h"
#include "component/collision/collider/SphereCollider.h"
#include "component/physics/Rigidbody.h"
#include "component/transform/TransformComponents.h"
#include "scene/Scene.h"
#include "system/collision/CollisionCheckPairFunc.h"
#include "system/collision/CollisionCheckSystem.h"
#include "system/collision/CollisionPushBackSystem.h"
#include "system/collision/CollisionSweep.h"
#include "system/movement/MoveSystemByRigidBody.h"

using namespace OriGine;

namespace OriGine::Test {

namespace {

void Check(TestCaseResult& _r, bool _ok, const std::string& _what) {
    _r.passed &= _ok;
    _r.diagnosticLines.push_back(std::format("[{}] {}", _ok ? "ok  " : "FAIL", _what));
}

enum Shape { kSphere,
    kAABB,
    kOBB,
    kCapsule,
    kShapeCount };
constexpr const char* kShapeNames[] = {"Sphere", "AABB", "OBB", "Capsule"};

/// <summary>衝突判定と押し戻しだけを回すシーン。物体の動きは「今の位置」と「この1フレームの移動量」で直接与える</summary>
struct World {
    ChunkAllocator allocator{16};
    Scene scene{"swept", &allocator};
    CollisionCheckSystem collision;
    CollisionPushBackSystem pushBack;

    World() {
        scene.InitializeECS();
        collision.SetScene(&scene);
        pushBack.SetScene(&scene);
        collision.Initialize();
    }
    ~World() { collision.Finalize(); }

    /// <param name="_size">x: 厚み(球とカプセルは半径)、y と z: 広がり</param>
    EntityHandle Add(Shape _shape, const Vec3f& _size, const Vec3f& _position, const Quaternion& _rotate = {0.f, 0.f, 0.f, 1.f}) {
        const CollisionCategory category("SweptTest", 1u);
        const EntityHandle h = scene.CreateEntity("Body");
        scene.AddComponents<Scale, Rotate, Translate, Matrix>(h);
        scene.GetComponent<Scale>(h)->value     = Vec3f(1.f, 1.f, 1.f);
        scene.GetComponent<Rotate>(h)->value    = _rotate;
        scene.GetComponent<Translate>(h)->value = _position;
        scene.AddComponent<Rigidbody>(h);
        scene.AddComponent<CollisionPushBackInfo>(h);
        switch (_shape) {
        case kSphere:
            scene.AddComponent<SphereCollider>(h);
            scene.GetComponent<SphereCollider>(h)->SetLocalRadius(_size[X]);
            scene.GetComponent<SphereCollider>(h)->SetCollisionCategory(category);
            break;
        case kAABB:
            scene.AddComponent<AABBCollider>(h);
            scene.GetComponent<AABBCollider>(h)->GetLocalShapePtr()->halfSize = _size;
            scene.GetComponent<AABBCollider>(h)->SetCollisionCategory(category);
            break;
        case kOBB:
            scene.AddComponent<OBBCollider>(h);
            scene.GetComponent<OBBCollider>(h)->GetLocalShapePtr()->halfSize_ = _size;
            scene.GetComponent<OBBCollider>(h)->SetCollisionCategory(category);
            break;
        default:
            scene.AddComponent<CapsuleCollider>(h);
            *scene.GetComponent<CapsuleCollider>(h)->GetLocalShapePtr() = Bounds::Capsule(Vec3f(0.f, -_size[Y], 0.f), Vec3f(0.f, _size[Y], 0.f), _size[X]);
            scene.GetComponent<CapsuleCollider>(h)->SetCollisionCategory(category);
            break;
        }
        return h;
    }

    void Move(const EntityHandle& _h, const Vec3f& _moved) {
        scene.GetComponent<Translate>(_h)->value += _moved;
        scene.GetComponent<Rigidbody>(_h)->SetRealVelocity(_moved);
    }
    void SetPushBack(const EntityHandle& _h, CollisionPushBackType _type) { scene.GetComponent<CollisionPushBackInfo>(_h)->SetPushBackType(_type); }

    void Step() {
        scene.UpdateTransforms();
        collision.Update();
        pushBack.Update();
        scene.UpdateTransforms();
    }

    Vec3f Position(const EntityHandle& _h) { return scene.GetComponent<Translate>(_h)->value; }

    template <typename Fn>
    void VisitCollider(const EntityHandle& _h, Fn&& _fn) {
        if (auto* c = scene.GetComponent<SphereCollider>(_h)) {
            _fn(*c);
        } else if (auto* a = scene.GetComponent<AABBCollider>(_h)) {
            _fn(*a);
        } else if (auto* o = scene.GetComponent<OBBCollider>(_h)) {
            _fn(*o);
        } else {
            _fn(*scene.GetComponent<CapsuleCollider>(_h));
        }
    }
    bool Touches(const EntityHandle& _h, const EntityHandle& _other) {
        bool touches = false;
        VisitCollider(_h, [&](auto& _collider) {
            const auto itr = _collider.GetCollisionStateMap().find(_other);
            touches        = itr != _collider.GetCollisionStateMap().end() && itr->second != CollisionState::Exit;
        });
        return touches;
    }
};

const Vec3f kBulletSize(0.1f, 0.15f, 0.1f);
Vec3f TargetSize(Shape _shape) {
    return _shape == kSphere ? Vec3f(0.5f, 0.f, 0.f) : _shape == kCapsule ? Vec3f(0.3f, 2.f, 0.f) : Vec3f(0.05f, 3.f, 3.f);
}

/// <summary>
/// 全ての形の組み合わせで、薄い相手を狙って撃ち込んでも通り抜けないこと。
/// 当たり外れは、通り道を細かく刻んで1つずつ判定した結果と比べる。登録順(ペアの A と B)も両方試す
/// </summary>
TestCaseResult AllShapes_DoNotTunnel() {
    TestCaseResult r;
    std::mt19937 rng(3);
    std::uniform_real_distribution<float> unit(-1.f, 1.f);
    for (int bulletShape = 0; bulletShape < kShapeCount; ++bulletShape) {
        for (int targetShape = 0; targetShape < kShapeCount; ++targetShape) {
            int tunnelled = 0, missed = 0, falseHits = 0, movedTarget = 0, hits = 0, misses = 0;
            for (int trial = 0; trial < 60; ++trial) {
                World world;
                const Shape target      = static_cast<Shape>(targetShape);
                const Quaternion rotate = target == kAABB ? Quaternion(0.f, 0.f, 0.f, 1.f) : Quaternion::Normalize(Quaternion(unit(rng), unit(rng), unit(rng), 1.5f));
                const Vec3f center      = Vec3f(unit(rng), unit(rng), unit(rng)) * 20.f;
                // 狙いは中心の近くから、外れる距離まで散らす
                const Vec3f aim       = center + Vec3f(unit(rng), unit(rng), unit(rng)) * (trial % 3 == 0 ? 5.f : 0.2f);
                Vec3f direction       = Vec3f(unit(rng), unit(rng), unit(rng)).normalize();
                const float before    = 5.f + 5.f * std::fabs(unit(rng));
                const float distance  = before + 5.f + 100.f * std::fabs(unit(rng));
                const Vec3f start     = aim - direction * before;
                const Quaternion spin = Quaternion::Normalize(Quaternion(unit(rng), unit(rng), unit(rng), 1.f));

                EntityHandle wall, bullet;
                if (trial % 2 == 0) {
                    wall   = world.Add(target, TargetSize(target), center, rotate);
                    bullet = world.Add(static_cast<Shape>(bulletShape), kBulletSize, start, spin);
                } else {
                    bullet = world.Add(static_cast<Shape>(bulletShape), kBulletSize, start, spin);
                    wall   = world.Add(target, TargetSize(target), center, rotate);
                }
                world.SetPushBack(wall, CollisionPushBackType::PushBack);

                // 正解: 移動を 0.01m 刻みで判定する(行列とワールド形状は Step が作るので、先に1回回す)
                world.Step();
                float overlapLength = 0.f;
                float clearance     = 0.f; // これより短い時間しか重ならないかすり当たりは、見落としてよい
                world.VisitCollider(bullet, [&](auto& _bullet) {
                    world.VisitCollider(wall, [&](auto& _wall) {
                        clearance = CollisionSweep::InnerRadius(_bullet.GetWorldShape()) + CollisionSweep::InnerRadius(_wall.GetWorldShape());
                        for (float d = 0.f; d <= distance; d += 0.01f) {
                            if (CheckCollisionPair<>(&world.scene, EntityRef{}, EntityRef{}, CollisionSweep::Translated(_bullet.GetWorldShape(), direction * d), _wall.GetWorldShape(), nullptr, nullptr)) {
                                overlapLength += 0.01f;
                            }
                        }
                    });
                });

                world.Move(bullet, direction * distance);
                world.Step();
                const bool hit = world.Touches(bullet, wall);
                if (overlapLength > clearance) {
                    ++hits;
                    missed += !hit;
                    // 触れた面の手前で止まる(面に沿って滑るのはよい)。止まった位置からさらに進む向きに相手がいなければ通り抜けている
                    bool stillOverlaps = false, passed = false;
                    world.VisitCollider(bullet, [&](auto& _bullet) {
                        world.VisitCollider(wall, [&](auto& _wall) {
                            const auto end = CollisionSweep::Translated(_bullet.GetWorldShape(), world.Position(bullet) - (start + direction * distance));
                            // 押し戻した先が、面から 1cm 離しても重なったままなら戻し足りない
                            CollisionPushBackInfo infoA, infoB;
                            infoB.SetPushBackType(CollisionPushBackType::PushBack);
                            if (CheckCollisionPair<>(&world.scene, EntityRef{}, EntityRef{}, end, _wall.GetWorldShape(), &infoA, &infoB)) {
                                stillOverlaps = infoA.FindCollisionInfo(EntityRef{})->collVec.length() > 0.01f;
                            }
                            // 平らな壁は、始点と終点が同じ側にいるかで見る
                            if (target == kAABB || target == kOBB) {
                                const Vec3f normal = Vec3f(1.f, 0.f, 0.f) * MakeMatrix4x4::RotateQuaternion(rotate);
                                const float from   = Vec3f(start - center).dot(normal);
                                const float to     = Vec3f(world.Position(bullet) - center).dot(normal);
                                const Vec3f across = Vec3f(world.Position(bullet) - center) - normal * to;
                                passed             = std::fabs(from) > 0.5f && from * to < 0.f && across.length() < 2.5f;
                            }
                        });
                    });
                    tunnelled += stillOverlaps || passed;
                } else if (overlapLength == 0.f) {
                    ++misses;
                    falseHits += hit;
                }
                movedTarget += Vec3f(world.Position(wall) - center).length() > 0.f;
            }
            Check(r, tunnelled == 0 && missed == 0 && falseHits == 0 && movedTarget == 0 && hits > 20,
                std::format("{} -> {}: hits={} misses={} | tunnelled={} missed={} falseHits={} movedTarget={}",
                    kShapeNames[bulletShape], kShapeNames[targetShape], hits, misses, tunnelled, missed, falseHits, movedTarget));
        }
    }
    return r;
}

/// <summary>押し戻しが相手から離れる向きに出ること(連続判定を使わない、浅い重なり)</summary>
TestCaseResult PushBack_SeparatesEveryPair() {
    TestCaseResult r;
    for (int a = 0; a < kShapeCount; ++a) {
        for (int b = 0; b < kShapeCount; ++b) {
            for (const float side : {-1.f, 1.f}) {
                World world;
                const Vec3f size(0.5f, 0.5f, 0.5f);
                const EntityHandle first  = world.Add(static_cast<Shape>(a), size, Vec3f(side * 0.9f, 0.f, 0.f));
                const EntityHandle second = world.Add(static_cast<Shape>(b), size, Vec3f(0.f, 0.f, 0.f));
                world.SetPushBack(first, CollisionPushBackType::PushBack);
                world.SetPushBack(second, CollisionPushBackType::PushBack);
                world.Step();
                const float gap = (world.Position(first)[X] - world.Position(second)[X]) * side;
                // 0.1m の重なりを半分ずつ戻して、ちょうど 1m 離れる
                if (std::fabs(gap - 1.f) > 1e-3f) {
                    Check(r, false, std::format("{} vs {} (side {}): gap {} should be 1", kShapeNames[a], kShapeNames[b], side, gap));
                }
            }
        }
    }
    Check(r, r.passed, "all 16 shape pairs move apart by exactly the overlap");
    return r;
}

/// <summary>壁が2枚並んでいるとき、手前だけに当たって止まり、面に沿った動きは残ること</summary>
TestCaseResult TwoWalls_StopsAtTheFirst() {
    TestCaseResult r;
    for (const bool nearFirst : {true, false}) {
        World world;
        const Vec3f size(0.05f, 20.f, 20.f);
        const EntityHandle a = world.Add(kAABB, size, Vec3f(nearFirst ? 0.f : 3.f, 0.f, 0.f));
        const EntityHandle b = world.Add(kAABB, size, Vec3f(nearFirst ? 3.f : 0.f, 0.f, 0.f));
        const EntityHandle ball = world.Add(kSphere, Vec3f(0.1f, 0.f, 0.f), Vec3f(-2.f, 0.f, 0.f));
        world.SetPushBack(a, CollisionPushBackType::PushBack);
        world.SetPushBack(b, CollisionPushBackType::PushBack);
        world.Move(ball, Vec3f(8.f, 4.f, 0.f));
        world.Step();
        const Vec3f p = world.Position(ball);
        Check(r, std::fabs(p[X] - (-0.15f)) < 0.01f, std::format("stops in front of the near wall (x={})", p[X]));
        Check(r, std::fabs(p[Y] - 4.f) < 0.01f, std::format("slides along it (y={})", p[Y]));
        Check(r, world.Touches(ball, nearFirst ? a : b) && !world.Touches(ball, nearFirst ? b : a), "only the near wall reports a contact");
    }
    return r;
}

TestCaseResult FastBodies_MeetHeadOn() {
    TestCaseResult r;
    World world;
    const EntityHandle a = world.Add(kSphere, Vec3f(0.5f, 0.f, 0.f), Vec3f(-10.f, 0.f, 0.f));
    const EntityHandle b = world.Add(kSphere, Vec3f(0.5f, 0.f, 0.f), Vec3f(10.f, 0.f, 0.f));
    world.SetPushBack(a, CollisionPushBackType::PushBack);
    world.SetPushBack(b, CollisionPushBackType::PushBack);
    world.Move(a, Vec3f(20.f, 0.f, 0.f));
    world.Move(b, Vec3f(-20.f, 0.f, 0.f));
    world.Step();
    Check(r, world.Touches(a, b) && world.Touches(b, a), "both report the contact");
    Check(r, std::fabs(world.Position(a)[X] + 0.5f) < 0.01f && std::fabs(world.Position(b)[X] - 0.5f) < 0.01f,
        std::format("they stop touching each other in the middle ({} / {})", world.Position(a)[X], world.Position(b)[X]));

    // 触れた状態から勢いよく離れるのは、当たりではない
    world.Move(a, Vec3f(-20.f, 0.f, 0.f));
    world.Move(b, Vec3f(20.f, 0.f, 0.f));
    world.Step();
    Check(r, !world.Touches(a, b), "moving apart is not a contact");
    Check(r, std::fabs(world.Position(a)[X] + 20.5f) < 0.01f, std::format("and is not held back (x={})", world.Position(a)[X]));

    // 同じ速さで並んで飛ぶなら、どれだけ速くても当たらない
    World pair;
    const EntityHandle c = pair.Add(kSphere, Vec3f(0.5f, 0.f, 0.f), Vec3f(0.f, 0.f, 0.f));
    const EntityHandle d = pair.Add(kSphere, Vec3f(0.5f, 0.f, 0.f), Vec3f(5.f, 0.f, 0.f));
    pair.Move(c, Vec3f(50.f, 0.f, 0.f));
    pair.Move(d, Vec3f(50.f, 0.f, 0.f));
    pair.Step();
    Check(r, !pair.Touches(c, d), "flying side by side is not a contact");
    return r;
}

/// <summary>高速で落ちてきた物体が薄い床で止まり、重力を受けたまま乗り続けること。反射の設定なら跳ね返ること</summary>
TestCaseResult FallingBodies_StayOnThinFloor() {
    TestCaseResult r;
    DeltaTimer* timer         = Engine::GetInstance()->GetDeltaTimer();
    const float previousDelta = timer->GetDeltaTime();
    timer->SetDeltaTime(1.f / 60.f);
    for (int shape = 0; shape < kShapeCount; ++shape) {
        World world;
        MoveSystemByRigidBody move;
        move.SetScene(&world.scene);
        // 床は2枚の継ぎ目の上。片方ずつ二重に押し戻して跳ねないかも見る
        const EntityHandle floorA = world.Add(kAABB, Vec3f(50.f, 0.02f, 50.f), Vec3f(-50.f, 0.f, 0.f));
        const EntityHandle floorB = world.Add(kAABB, Vec3f(50.f, 0.02f, 50.f), Vec3f(50.f, 0.f, 0.f));
        world.SetPushBack(floorA, CollisionPushBackType::PushBack);
        world.SetPushBack(floorB, CollisionPushBackType::PushBack);
        const EntityHandle body = world.Add(static_cast<Shape>(shape), Vec3f(0.2f, 0.2f, 0.2f), Vec3f(0.f, 30.f, 0.f));
        // 押し戻しは床へ向かう速度を消すので、速い衝突は初速で作る(1フレーム 15m)。
        // 重力は現実の値にする。桁違いに強いと、継ぎ目の二重の押し戻しが許容を超えて跳ねる
        world.scene.GetComponent<Rigidbody>(body)->SetAcceleration(Vec3f(0.f, -9.8f, 0.f));
        world.scene.GetComponent<Rigidbody>(body)->SetVelocity(Vec3f(0.f, -900.f, 0.f));
        float lowest = 30.f, highestAfterLanding = -100.f;
        for (int frame = 0; frame < 300; ++frame) {
            move.Update();
            world.Step();
            const float y = world.Position(body)[Y];
            lowest        = (std::min)(lowest, y);
            if (frame > 60) {
                highestAfterLanding = (std::max)(highestAfterLanding, y);
            }
        }
        const float rest = 0.22f + (shape == kCapsule ? 0.2f : 0.f);
        Check(r, lowest > rest - 0.02f && highestAfterLanding < rest + 0.02f,
            std::format("{} rests on the floor (y {} .. {}, expected {})", kShapeNames[shape], lowest, highestAfterLanding, rest));
    }

    World world;
    const EntityHandle wall = world.Add(kAABB, Vec3f(0.05f, 5.f, 5.f), Vec3f(0.f, 0.f, 0.f));
    const EntityHandle ball = world.Add(kSphere, Vec3f(0.1f, 0.f, 0.f), Vec3f(-5.f, 0.f, 0.f));
    world.SetPushBack(wall, CollisionPushBackType::Reflect);
    world.scene.GetComponent<Rigidbody>(ball)->SetRestitution(1.f);
    world.scene.GetComponent<Rigidbody>(ball)->SetVelocity(Vec3f(600.f, 60.f, 0.f));
    world.Move(ball, Vec3f(10.f, 1.f, 0.f));
    world.Step();
    const Vec3f v = world.scene.GetComponent<Rigidbody>(ball)->GetVelocity();
    Check(r, std::fabs(v[X] + 600.f) < 0.1f && std::fabs(v[Y] - 60.f) < 0.1f, std::format("a fast ball bounces off ({}, {})", v[X], v[Y]));
    timer->SetDeltaTime(previousDelta);
    return r;
}

} // namespace

std::vector<TestCaseEntry> MakeSweptCollisionTestCases() {
    return {
        {"PushBack_SeparatesEveryPair", PushBack_SeparatesEveryPair},
        {"AllShapes_DoNotTunnel", AllShapes_DoNotTunnel},
        {"TwoWalls_StopsAtTheFirst", TwoWalls_StopsAtTheFirst},
        {"FastBodies_MeetHeadOn", FastBodies_MeetHeadOn},
        {"FallingBodies_StayOnThinFloor", FallingBodies_StayOnThinFloor},
    };
}

} // namespace OriGine::Test
