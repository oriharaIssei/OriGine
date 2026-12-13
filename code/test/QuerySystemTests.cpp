#include "test/QuerySystemTests.h"

/// stl
#include <format>
#include <map>

/// ECS
#include "chunk/ChunkAllocator.h"
#include "component/ComponentRegistry.h"
#include "component/ComponentRepository.h"
#include "component/collision/collider/AABBCollider.h"
#include "component/physics/Rigidbody.h"
#include "component/transform/Transform.h"
#include "entity/EntityRepository.h"
#include "system/QuerySystem.h"

using namespace OriGine;

namespace OriGine::Test {

namespace {

void Check(TestCaseResult& _r, bool _ok, const std::string& _what) {
    _r.passed &= _ok;
    _r.diagnosticLines.push_back(std::format("[{}] {}", _ok ? "ok  " : "FAIL", _what));
}

/// <summary>
/// 派生側の書き方の確認用(ORIGINE_API 付きの派生が C4275 などを出さないこと、UpdateEntity(EntityId, ...) の書き方が通ることを
/// コンパイルで見る)。Scene なしでは Update を走らせられないので、ここでは構築するだけ
/// </summary>
class ORIGINE_API SampleQuerySystem : public QuerySystem<SampleQuerySystem, Transform, Rigidbody> {
public:
    SampleQuerySystem() : QuerySystem(SystemCategory::Movement) {}
    void Initialize() override {}
    void Finalize() override {}
    void UpdateEntity(EntityId, Transform& _t, Rigidbody&) { _t.translate[0] += 1.f; }
};

/// <summary>
/// Transform は全員が持ち、Rigidbody / AABBCollider は構成で変える(= Archetype が3種できる)。
/// 個体は translate[0] = EntityId で区別し、Rigidbody があれば mass_ にも EntityId を入れる
/// </summary>
/// <param name="_kind">0: Transform のみ / 1: Transform+Rigidbody / 2: Transform+Rigidbody+AABBCollider</param>
EntityId Make(EntityRepository& _er, ComponentRepository& _cr, int _kind) {
    EntityHandle h = _er.CreateEntity("Q");
    EntityId id    = _er.FindEntityId(h);
    Transform t;
    t.translate[0] = static_cast<float>(id);
    _cr.AddComponentToEntity(_er, id, std::move(t));
    if (_kind >= 1) {
        Rigidbody rb;
        rb.SetMass(static_cast<float>(id));
        _cr.AddComponentToEntity(_er, id, std::move(rb));
    }
    if (_kind >= 2) {
        _cr.AddComponentToEntity(_er, id, AABBCollider());
    }
    return id;
}

/// <summary>Transform+Rigidbody を持つ全員を1回ずつ・正しい参照で呼ぶ。Archetype も Chunk も複数にまたがる</summary>
TestCaseResult QuerySystem_VisitsEachMatchingEntityOnce() {
    TestCaseResult r;
    EntityRepository er;
    er.Initialize();
    ChunkAllocator alloc(64);
    ComponentRepository cr(&alloc);

    // Rigidbody 付きを Chunk 複数枚ぶん作り、種類(kind 1 と 2)と Transform のみを混ぜる
    std::map<EntityId, int> expected; // 対象の EntityId → 期待する訪問回数(0 で初期化)
    constexpr int kCount = 3000;
    for (int i = 0; i < kCount; ++i) {
        const int kind = (i % 7 == 0) ? 0 : (i % 3 == 0 ? 2 : 1);
        EntityId id    = Make(er, cr, kind);
        if (kind >= 1) {
            expected[id] = 0;
        }
    }

    size_t maxChunks = 0;
    for (const auto& a : cr.GetArchetypes()) {
        maxChunks = (std::max)(maxChunks, a->chunks_.size());
    }
    Check(r, cr.GetArchetypes().size() >= 3, std::format("at least 3 archetypes (got {})", cr.GetArchetypes().size()));
    Check(r, maxChunks >= 2, std::format("some archetype spans multiple chunks (max {})", maxChunks));

    int calls = 0;
    bool refsOk = true;
    QueryDetail::ForEachRow<Transform, Rigidbody>(cr, [&](EntityId _id, Transform& _t, Rigidbody& _rb) {
        ++calls;
        auto it = expected.find(_id);
        if (it == expected.end()) {
            refsOk = false; // マスクに合わない Entity が来た
            return;
        }
        ++it->second;
        refsOk &= _t.translate[0] == static_cast<float>(_id) && _rb.GetMass() == static_cast<float>(_id);
        refsOk &= &_t == cr.GetComponent<Transform>(er, er.GetEntities()[_id].GetHandle());
    });

    bool onceEach = true;
    for (const auto& [id, n] : expected) {
        onceEach &= (n == 1);
    }
    Check(r, calls == static_cast<int>(expected.size()), std::format("call count == matching entities ({} vs {})", calls, expected.size()));
    Check(r, onceEach, "every matching entity visited exactly once");
    Check(r, refsOk, "references belong to the entity id passed (no non-matching entity visited)");
    return r;
}

/// <summary>1型クエリは上位集合の Archetype も拾い、一致が無ければ1回も呼ばない</summary>
TestCaseResult QuerySystem_SingleTypeAndEmpty() {
    TestCaseResult r;
    EntityRepository er;
    er.Initialize();
    ChunkAllocator alloc(8);
    ComponentRepository cr(&alloc);

    SampleQuerySystem sample; // コンパイル確認のみ
    Check(r, sample.GetEntityCount() == 0, "derived QuerySystem constructs; entities_ stays unused");

    int calls = 0;
    QueryDetail::ForEachRow<Rigidbody>(cr, [&](EntityId, Rigidbody&) { ++calls; });
    Check(r, calls == 0, "no archetypes -> no calls");

    Make(er, cr, 0);
    Make(er, cr, 1);
    Make(er, cr, 2);
    calls = 0;
    QueryDetail::ForEachRow<Rigidbody>(cr, [&](EntityId, Rigidbody&) { ++calls; });
    Check(r, calls == 2, std::format("Rigidbody query hits kind 1 and 2 (got {})", calls));
    return r;
}

} // namespace

std::vector<TestCaseEntry> MakeQuerySystemTestCases() {
    return {
        {"QuerySystem_VisitsEachMatchingEntityOnce", QuerySystem_VisitsEachMatchingEntityOnce},
        {"QuerySystem_SingleTypeAndEmpty", QuerySystem_SingleTypeAndEmpty},
    };
}

} // namespace OriGine::Test
