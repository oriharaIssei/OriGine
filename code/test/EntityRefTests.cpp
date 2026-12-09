#include "test/EntityRefTests.h"

/// stl
#include <format>
#include <unordered_set>

/// ECS
#include "chunk/ChunkAllocator.h"
#include "component/ComponentRegistry.h"
#include "component/ComponentRepository.h"
#include "component/physics/Rigidbody.h"
#include "component/transform/Transform.h"
#include "entity/EntityRepository.h"

using namespace OriGine;

namespace OriGine::Test {

namespace {

void Check(TestCaseResult& _r, bool _ok, const std::string& _what) {
    _r.passed &= _ok;
    _r.diagnosticLines.push_back(std::format("[{}] {}", _ok ? "ok  " : "FAIL", _what));
}

/// <summary>Entity を作って Transform を持たせ、EntityRef を返す。pos.translate[0] に _x を入れて個体を区別する</summary>
EntityRef MakeWithTransform(EntityRepository& _er, ComponentRepository& _cr, float _x, EntityHandle* _outHandle = nullptr) {
    EntityHandle h = _er.CreateEntity("T");
    if (_outHandle) {
        *_outHandle = h;
    }
    Transform t;
    t.translate[0] = _x;
    _cr.AddComponentToEntity(_er, _er.FindEntityId(h), std::move(t));
    return _er.GetRef(h);
}

void Destroy(EntityRepository& _er, ComponentRepository& _cr, const EntityHandle& _h) {
    _cr.RemoveEntityFromArchetype(_er, _er.FindEntityId(_h));
    _er.RemoveEntity(_h);
}

/// <summary>作成した Entity の EntityRef で GetComponent が取れ、EntityHandle 経由と同じ実体を指す</summary>
TestCaseResult EntityRef_GetComponent() {
    TestCaseResult r;
    EntityRepository er;
    er.Initialize();
    ChunkAllocator alloc(4);
    ComponentRepository cr(&alloc);

    EntityHandle h;
    EntityRef ref = MakeWithTransform(er, cr, 3.f, &h);
    Transform* viaRef    = cr.GetComponent<Transform>(er, ref);
    Transform* viaHandle = cr.GetComponent<Transform>(er, h);
    Check(r, ref.IsValid() && er.IsAlive(ref), "ref is valid and alive");
    Check(r, viaRef && viaRef == viaHandle, "GetComponent(ref) == GetComponent(handle)");
    Check(r, viaRef && viaRef->translate[0] == 3.f, "component value preserved");
    Check(r, er.GetEntity(ref) && er.GetEntity(ref)->GetHandle() == h, "GetEntity(ref) resolves to the entity");
    Check(r, cr.GetComponent<Rigidbody>(er, ref) == nullptr, "type the entity does not have -> nullptr");
    return r;
}

/// <summary>削除 -> 同スロット再利用で、古い参照は死に、新しい参照は新 Entity を指す</summary>
TestCaseResult EntityRef_StaleAfterSlotReuse() {
    TestCaseResult r;
    EntityRepository er;
    er.Initialize();
    ChunkAllocator alloc(4);
    ComponentRepository cr(&alloc);

    EntityHandle hA;
    EntityRef refA = MakeWithTransform(er, cr, 1.f, &hA);
    Destroy(er, cr, hA);
    Check(r, !er.IsAlive(refA), "ref is dead right after delete");
    Check(r, cr.GetComponent<Transform>(er, refA) == nullptr, "GetComponent(stale) == nullptr after delete");

    EntityHandle hB;
    EntityRef refB = MakeWithTransform(er, cr, 2.f, &hB);
    Check(r, refB.index_ == refA.index_, std::format("slot reused (index {} == {})", refB.index_, refA.index_));
    Check(r, refB.generation_ != refA.generation_, "generation differs");
    Check(r, refA != refB, "refs compare unequal");
    Check(r, !er.IsAlive(refA), "old ref stays dead after reuse");
    Check(r, cr.GetComponent<Transform>(er, refA) == nullptr, "GetComponent(old ref) == nullptr after reuse");
    Check(r, er.GetEntity(refA) == nullptr && er.GetRecord(refA) == nullptr, "GetEntity/GetRecord(old ref) == nullptr");
    Transform* t = cr.GetComponent<Transform>(er, refB);
    Check(r, t && t->translate[0] == 2.f, "new ref points at the new entity");
    Check(r, er.GetEntity(refB) && er.GetEntity(refB)->GetHandle() == hB, "GetEntity(new ref) is B");
    return r;
}

/// <summary>世代は削除ごとに +1。再利用側は現在の世代をそのまま使う</summary>
TestCaseResult EntityRef_GenerationIncrements() {
    TestCaseResult r;
    EntityRepository er;
    er.Initialize();

    EntityHandle h = er.CreateEntity("G");
    EntityRef first = er.GetRef(h);
    const uint32_t g0 = first.generation_;
    bool monotonic    = true;
    std::unordered_set<EntityRef> seen{first};
    for (int i = 1; i <= 5; ++i) {
        er.RemoveEntity(h);
        Check(r, er.GetGeneration(first.index_) == g0 + i, std::format("generation after {} deletes == {}", i, g0 + i));
        h                = er.CreateEntity("G");
        EntityRef cur    = er.GetRef(h);
        monotonic       &= (cur.index_ == first.index_) && (cur.generation_ == g0 + i);
        seen.insert(cur);
    }
    Check(r, monotonic, "each reuse keeps the slot and carries the current generation");
    Check(r, seen.size() == 6, "std::hash/== distinguish all 6 refs");
    return r;
}

/// <summary>無効値・範囲外・未使用スロットで false / nullptr</summary>
TestCaseResult EntityRef_InvalidSafe() {
    TestCaseResult r;
    EntityRepository er;
    er.Initialize();
    ChunkAllocator alloc(4);
    ComponentRepository cr(&alloc);

    EntityRef invalid{};
    EntityRef oob{er.GetCapacity() + 100, 0};
    EntityRef unused{er.GetCapacity() - 1, 0}; // 範囲内だが一度も使っていないスロット
    Check(r, !invalid.IsValid(), "default EntityRef is invalid");
    for (auto [name, ref] : {std::pair{"invalid", invalid}, std::pair{"out of range", oob}, std::pair{"unused slot", unused}}) {
        Check(r, !er.IsAlive(ref) && er.GetEntity(ref) == nullptr && er.GetRecord(ref) == nullptr
                     && cr.GetComponent<Transform>(er, ref) == nullptr,
            std::format("{}: IsAlive=false, GetEntity/GetRecord/GetComponent=nullptr", name));
    }
    Check(r, !er.GetRef(EntityHandle{}).IsValid(), "GetRef(unregistered handle) is invalid");
    Check(r, !er.GetRef(static_cast<EntityId>(oob.index_)).IsValid(), "GetRef(out of range id) is invalid");
    return r;
}

/// <summary>EntityHandle 経由と EntityId 経由の GetRef が一致する</summary>
TestCaseResult EntityRef_HandleAndIdAgree() {
    TestCaseResult r;
    EntityRepository er;
    er.Initialize();
    bool same = true;
    for (int i = 0; i < 20; ++i) {
        EntityHandle h = er.CreateEntity("H");
        same &= er.GetRef(h) == er.GetRef(er.FindEntityId(h)) && er.GetRef(h).IsValid();
        if (i % 3 == 0) {
            er.RemoveEntity(h);
        }
    }
    Check(r, same, "GetRef(handle) == GetRef(id) across 20 creates with interleaved deletes");
    return r;
}

} // namespace

std::vector<TestCaseEntry> MakeEntityRefTestCases() {
    return {
        {"EntityRef_GetComponent", EntityRef_GetComponent},
        {"EntityRef_StaleAfterSlotReuse", EntityRef_StaleAfterSlotReuse},
        {"EntityRef_GenerationIncrements", EntityRef_GenerationIncrements},
        {"EntityRef_InvalidSafe", EntityRef_InvalidSafe},
        {"EntityRef_HandleAndIdAgree", EntityRef_HandleAndIdAgree},
    };
}

} // namespace OriGine::Test
