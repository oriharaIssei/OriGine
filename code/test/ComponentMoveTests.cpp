#include "test/ComponentMoveTests.h"

/// stl
#include <format>
#include <functional>
#include <new>
#include <string>
#include <unordered_map>

/// engine
#include "Engine.h"
#include "directX12/DxDevice.h"

/// ECS
#include "component/ComponentInfoRegistry.h"
#include "component/ComponentRegistry.h"
#include "component/collision/CollisionPushBackInfo.h"
#include "component/collision/collider/AABBCollider.h"
#include "component/collision/collider/CapsuleCollider.h"
#include "component/collision/collider/OBBCollider.h"
#include "component/collision/collider/RayCollider.h"
#include "component/collision/collider/SegmentCollider.h"
#include "component/collision/collider/SphereCollider.h"
#include "component/material/Material.h"
#include "component/material/light/DirectionalLight.h"
#include "component/material/light/PointLight.h"
#include "component/material/light/SpotLight.h"
#include "component/physics/Rigidbody.h"
#include "component/renderer/ModelMeshRenderer.h"
#include "component/renderer/NoRaytracingTag.h"
#include "component/renderer/OverlayTag.h"
#include "component/renderer/primitive/BoxRenderer.h"
#include "component/renderer/primitive/CylinderRenderer.h"
#include "component/renderer/primitive/PlaneRenderer.h"
#include "component/renderer/primitive/RingRenderer.h"
#include "component/renderer/primitive/SphereRenderer.h"
#include "component/transform/CameraTransform.h"
#include "component/transform/Transform2d.h"
#include "component/transform/TransformComponents.h"

using namespace OriGine;

namespace OriGine::Test {

namespace {

/// <summary>移動元と移動先を受け取り、中身が引き継がれていれば true</summary>
using MoveCheck = std::function<bool()>;

/// <summary>
/// move_ で T を移す。_fill は中身を詰め、_heap は T が持つヒープ(または GPU リソース)の番地を返す(空なら nullptr)。
/// コピーに落ちていれば移動元に中身が残り、移動先の番地が変わる
/// </summary>
template <typename T>
bool MoveKeepsHeap(void (*_fill)(T&), const void* (*_heap)(const T&)) {
    const ComponentInfo& info = ComponentInfoRegistry::GetComponentInfo<T>();
    alignas(T) std::byte srcBytes[sizeof(T)];
    alignas(T) std::byte dstBytes[sizeof(T)];
    info.construct_(srcBytes);
    T* src = std::launder(reinterpret_cast<T*>(srcBytes));
    if (_fill) {
        _fill(*src);
    }
    const void* before = _heap ? _heap(*src) : nullptr;
    info.move_(dstBytes, srcBytes);
    T* dst  = std::launder(reinterpret_cast<T*>(dstBytes));
    bool ok = !_heap || (before && _heap(*dst) == before && !_heap(*src));
    info.destruct_(srcBytes);
    info.destruct_(dstBytes);
    return ok;
}

template <typename T>
std::pair<const std::string, MoveCheck> Case(void (*_fill)(T&) = nullptr, const void* (*_heap)(const T&) = nullptr) {
    return {nameof<T>(), [_fill, _heap] { return MoveKeepsHeap<T>(_fill, _heap); }};
}

template <typename T>
auto MeshGroupCase() {
    return Case<T>(nullptr, [](const T& _c) -> const void* { return _c.GetMeshGroup().get(); });
}

template <typename T>
auto ColliderCase() {
    return Case<T>(
        [](T& _c) { _c.SetCollisionState(EntityHandle{}); },
        [](const T& _c) -> const void* { return _c.GetCollisionStateMap().empty() ? nullptr : &*_c.GetCollisionStateMap().begin(); });
}

TestCaseResult AllRegisteredComponents_MoveTheirHeap() {
    TestCaseResult r;
    // ヒープを持つ型は番地で、持たない型は move_ が通ることだけを確かめる
    const std::unordered_map<std::string, MoveCheck> checks = {
        Case<Scale>(), Case<Rotate>(), Case<Translate>(), Case<Matrix>(), Case<Parent>(), Case<Rigidbody>(), Case<Transform2d>(), Case<CameraTransform>(),
        Case<DirectionalLight>(), Case<PointLight>(), Case<SpotLight>(), Case<OverlayTag>(), Case<NoRaytracingTag>(),
        ColliderCase<SphereCollider>(), ColliderCase<AABBCollider>(), ColliderCase<OBBCollider>(),
        ColliderCase<CapsuleCollider>(), ColliderCase<SegmentCollider>(), ColliderCase<RayCollider>(),
        Case<CollisionPushBackInfo>(
            [](CollisionPushBackInfo& _c) { _c.AddCollisionInfo(EntityRef{}, {}); },
            [](const CollisionPushBackInfo& _c) -> const void* { return _c.GetCollisionInfoMap().empty() ? nullptr : &*_c.GetCollisionInfoMap().begin(); }),
        Case<Material>(
            [](Material& _c) {
                DxResource resource;
                resource.CreateBufferResource(Engine::GetInstance()->GetDxDevice()->device_, 16);
                _c.SetCustomTexture(DxSrvDescriptor{}, resource);
            },
            [](const Material& _c) -> const void* { return _c.hasCustomTexture() ? _c.GetCustomTexture()->resource_.GetResource().Get() : nullptr; }),
        MeshGroupCase<ModelMeshRenderer>(), MeshGroupCase<BoxRenderer>(), MeshGroupCase<SphereRenderer>(),
        MeshGroupCase<PlaneRenderer>(), MeshGroupCase<RingRenderer>(), MeshGroupCase<CylinderRenderer>(),
    };

    const std::vector<std::string>& names = ComponentRegistry::GetInstance()->GetComponentTypeNames();
    for (const std::string& name : names) {
        auto itr = checks.find(name);
        if (itr == checks.end()) {
            r.passed = false;
            r.diagnosticLines.push_back(std::format("FAIL: {} has no move check. Add it to ComponentMoveTests.cpp", name));
        } else if (!itr->second()) {
            r.passed = false;
            r.diagnosticLines.push_back(std::format("FAIL: {} copies its heap data when moved", name));
        }
    }
    r.diagnosticLines.push_back(std::format("{} registered components checked", names.size()));
    return r;
}

/// <summary>当たり状態は初めて当たった時に作るが、Enter / Stay / Exit の移り方は作る前後で変わらないこと</summary>
TestCaseResult ColliderStates_EnterStayExit() {
    TestCaseResult r;
    SphereCollider collider;
    const EntityHandle other{};
    auto frame = [&](bool _isHit) {
        collider.StartCollision();
        if (_isHit) {
            collider.SetCollisionState(other);
        }
        collider.EndCollision();
        const auto& states = collider.GetCollisionStateMap();
        auto itr           = states.find(other);
        return itr == states.end() ? CollisionState::None : itr->second;
    };
    const bool hits[]               = {false, true, true, false, false, true, false, true};
    const CollisionState expected[] = {CollisionState::None, CollisionState::Enter, CollisionState::Stay, CollisionState::Exit,
        CollisionState::None, CollisionState::Enter, CollisionState::Exit, CollisionState::Enter};
    for (size_t i = 0; i < std::size(hits); ++i) {
        const CollisionState state = frame(hits[i]);
        if (state != expected[i]) {
            r.passed = false;
            r.diagnosticLines.push_back(std::format("FAIL: frame {} is state {}, expected {}", i, int(state), int(expected[i])));
        }
    }
    collider.Finalize();
    if (!collider.GetCollisionStateMap().empty() || collider.HasPreviousCollision()) {
        r.passed = false;
        r.diagnosticLines.push_back("FAIL: Finalize keeps the collision states");
    }
    return r;
}

} // namespace

std::vector<TestCaseEntry> MakeComponentMoveTestCases() {
    return {{"ComponentMove_AllRegisteredComponents", &AllRegisteredComponents_MoveTheirHeap},
        {"ColliderStates_EnterStayExit", &ColliderStates_EnterStayExit}};
}

} // namespace OriGine::Test
