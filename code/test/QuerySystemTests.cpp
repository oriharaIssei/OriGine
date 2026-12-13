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
#include "component/renderer/NoRaytracingTag.h"
#include "component/renderer/OverlayTag.h"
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

    SampleQuerySystem sample; // コンパイル確認のみ(派生が構築できること)
    (void)sample;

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

/// <summary>
/// With / Without は Archetype の mask で絞る。フィールド無しのタグ(sizeof 1)が Chunk の配置・移動に載ること、
/// タグを持つ Entity と持たない Entity の値(Transform)が混ざらないことも一緒に見る
/// </summary>
TestCaseResult QuerySystem_FilteredWithAndWithout() {
    TestCaseResult r;
    EntityRepository er;
    er.Initialize();
    ChunkAllocator alloc(64);
    ComponentRepository cr(&alloc);

    // 構成: 0=Transform のみ / 1=+OverlayTag / 2=+NoRaytracingTag / 3=+両方
    std::map<EntityId, int> kindOf;
    constexpr int kCount = 1200; // 1 Archetype が複数 Chunk にまたがる量
    for (int i = 0; i < kCount; ++i) {
        const int kind = i % 4;
        EntityId id    = Make(er, cr, 0);
        if (kind == 1 || kind == 3) {
            cr.AddComponentToEntity(er, id, OverlayTag());
        }
        if (kind == 2 || kind == 3) {
            cr.AddComponentToEntity(er, id, NoRaytracingTag());
        }
        kindOf[id] = kind;
    }
    Check(r, cr.GetArchetypes().size() >= 4, std::format("tag combinations make separate archetypes (got {})", cr.GetArchetypes().size()));

    auto run = [&](auto&& _query) {
        std::map<EntityId, int> visits;
        bool valuesOk = true;
        _query(cr, [&](EntityId _id, Transform& _t) {
            ++visits[_id];
            valuesOk &= _t.translate[0] == static_cast<float>(_id);
        });
        return std::pair{visits, valuesOk};
    };
    auto verify = [&](const char* _name, auto&& _query, auto&& _expectKind) {
        auto [visits, valuesOk] = run(_query);
        size_t expected = 0;
        bool exact      = true;
        for (const auto& [id, kind] : kindOf) {
            const bool want = _expectKind(kind);
            expected += want ? 1 : 0;
            const auto it = visits.find(id);
            exact &= want ? (it != visits.end() && it->second == 1) : (it == visits.end());
        }
        Check(r, exact && visits.size() == expected, std::format("{}: visits exactly the {} expected entities once", _name, expected));
        Check(r, valuesOk, std::format("{}: Transform values stay with their entity", _name));
    };

    using namespace QueryDetail;
    verify("Without<OverlayTag,NoRaytracingTag>", [](ComponentRepository& _cr, auto&& _fn) { ForEachRowFiltered<With<>, Without<OverlayTag, NoRaytracingTag>, Transform>(_cr, _fn); },
        [](int _k) { return _k == 0; });
    verify("With<NoRaytracingTag>,Without<OverlayTag>", [](ComponentRepository& _cr, auto&& _fn) { ForEachRowFiltered<With<NoRaytracingTag>, Without<OverlayTag>, Transform>(_cr, _fn); },
        [](int _k) { return _k == 2; });
    verify("With<OverlayTag>", [](ComponentRepository& _cr, auto&& _fn) { ForEachRowFiltered<With<OverlayTag>, Without<>, Transform>(_cr, _fn); },
        [](int _k) { return _k == 1 || _k == 3; });
    // 3つで全員を過不足なく分け合う = 1つのメッシュはちょうど1つのシステムに描かれる
    return r;
}

} // namespace

std::vector<TestCaseEntry> MakeQuerySystemTestCases() {
    return {
        {"QuerySystem_VisitsEachMatchingEntityOnce", QuerySystem_VisitsEachMatchingEntityOnce},
        {"QuerySystem_SingleTypeAndEmpty", QuerySystem_SingleTypeAndEmpty},
        {"QuerySystem_FilteredWithAndWithout", QuerySystem_FilteredWithAndWithout},
    };
}

} // namespace OriGine::Test
