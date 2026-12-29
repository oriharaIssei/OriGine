#include "test/ArchetypeTests.h"

/// stl
#include <cstdint>
#include <format>
#include <new>
#include <string>
#include <utility>
#include <vector>

/// ECS
#include "archetype/Archetype.h"
#include "chunk/Chunk.h"
#include "chunk/ChunkAllocator.h"
#include "component/ComponentInfoRegistry.h"
#include "component/ComponentRegistry.h"
#include "component/ComponentRepository.h"
#include "component/IComponent.h"
#include "entity/EntityRepository.h"

using namespace OriGine;

namespace OriGine::Test {

namespace {

/// <summary>トリビアルな型(floatのみ)</summary>
struct TestPos : IComponent {
    float x = 0, y = 0, z = 0;
    TestPos() = default;
    TestPos(float _x, float _y, float _z) : x(_x), y(_y), z(_z) {}
};

/// <summary>アラインメントが大きい型。offset のアラインメント検査用</summary>
struct alignas(32) TestAligned : IComponent {
    float v[4] = {};
};

/// <summary>
/// std::string を持つ非トリビアル型。コンストラクタ/デストラクタの回数を live_ で数え、
/// リーク(破棄漏れ)と二重破棄(live_ が負になる)を検出する。
/// 長い既定文字列にして SSO に収まらせず、破棄漏れがヒープリークとしても現れるようにしている。
/// </summary>
struct TestTracked : IComponent {
    inline static int live_ = 0;
    std::string name_       = "default-name-that-is-longer-than-the-small-string-buffer";
    int value_              = 0;

    TestTracked() { ++live_; }
    TestTracked(std::string _name, int _value) : name_(std::move(_name)), value_(_value) { ++live_; }
    TestTracked(const TestTracked& _o) : IComponent(_o), name_(_o.name_), value_(_o.value_) { ++live_; }
    TestTracked(TestTracked&& _o) noexcept : IComponent(std::move(_o)), name_(std::move(_o.name_)), value_(_o.value_) { ++live_; }
    TestTracked& operator=(const TestTracked&) = delete;
    ~TestTracked() { --live_; }
};

/// <summary>トリビアルな型(コンポーネント追加・削除テストの C)</summary>
struct TestVel : IComponent {
    float vx = 0;
    TestVel() = default;
    explicit TestVel(float _v) : vx(_v) {}
};

/// <summary>どの Archetype にも入れない型。「持っていない型」の検査用</summary>
struct TestOther : IComponent {
    int v = 0;
};

/// <summary>
/// ComponentInfo を組み立てて ComponentInfoRegistry にも登録する
/// (RegisterComponent&lt;T&gt; は ComponentRegistry への登録まで行うため、型消去の関数ポインタだけをここで同じ形に作る)。
/// </summary>
template <typename T>
ComponentInfo MakeInfo() {
    ComponentInfo info{GetComponentTypeId<T>(), sizeof(T), alignof(T)};
    info.construct_ = [](void* _p) { new (_p) T(); };
    info.destruct_  = [](void* _p) noexcept { static_cast<T*>(_p)->~T(); };
    info.move_      = [](void* _d, void* _s) noexcept { new (_d) T(std::move(*static_cast<T*>(_s))); };
    ComponentInfoRegistry::RegisterComponentInfo(info.typeId_, info);
    return info;
}

/// <summary>失敗だけを診断行に積む小さな検査器</summary>
struct Check {
    TestCaseResult& r;
    void operator()(bool _cond, const std::string& _msg) const {
        if (!_cond) {
            r.passed = false;
            r.diagnosticLines.push_back("FAIL: " + _msg);
        }
    }
};

EntityId* EntityArray(Archetype& _a, Chunk* _c) {
    return reinterpret_cast<EntityId*>(_c->buffer_ + _a.entityArrayOffset_);
}

TestCaseResult Layout() {
    TestCaseResult result;
    Check check{result};
    ChunkAllocator alloc(2);
    Archetype a(&alloc);

    std::vector<ComponentInfo> infos = {MakeInfo<TestPos>(), MakeInfo<TestAligned>(), MakeInfo<TestTracked>()};
    check(a.CalculateLayout(infos), "CalculateLayout succeeds");
    check(a.chunkCapacity_ > 0, "capacity > 0");
    check(a.entityArrayOffset_ == 0, "EntityId array is at the head of the chunk");

    for (const auto& info : infos) {
        uint16_t off = a.componentOffsets_[info.typeId_];
        check(off != 0, std::format("offset of type {} is not 0 (sentinel)", info.typeId_));
        check(off % info.alignment_ == 0, std::format("offset of type {} satisfies alignment {}", info.typeId_, info.alignment_));
        check(off >= sizeof(EntityId) * a.chunkCapacity_, std::format("type {} does not overlap the EntityId array", info.typeId_));
        check(size_t(off) + info.size_ * a.chunkCapacity_ <= kChunkSize, std::format("type {} ends within kChunkSize", info.typeId_));
        check(a.componentMask_.test(info.typeId_), std::format("mask has type {}", info.typeId_));
    }
    check(a.componentMask_.count() == infos.size(), "mask has exactly the Archetype's types");
    check(a.componentOffsets_[GetComponentTypeId<TestOther>()] == 0, "absent type has offset 0");

    // 隣り合う配列が重ならない(infos は offset 昇順に並んでいる)
    for (size_t i = 1; i < infos.size(); ++i) {
        const auto& prev = infos[i - 1];
        check(size_t(a.componentOffsets_[prev.typeId_]) + prev.size_ * a.chunkCapacity_ <= a.componentOffsets_[infos[i].typeId_], std::format("arrays {} and {} do not overlap", i - 1, i));
    }

    // 異常系: 空の入力は失敗し、Archetype は使えない状態のまま
    Archetype empty(&alloc);
    check(!empty.CalculateLayout({}), "empty input fails");
    check(empty.chunkCapacity_ == 0, "capacity stays 0 after failure");
    check(!empty.AddEntity(1, TestPos{}).archetype_, "AddEntity on an unusable Archetype returns an invalid Record");

    result.diagnosticLines.push_back(std::format("capacity = {}", a.chunkCapacity_));
    return result;
}

TestCaseResult AddGet() {
    TestCaseResult result;
    Check check{result};
    ChunkAllocator alloc(2);
    Archetype a(&alloc);
    a.CalculateLayout({MakeInfo<TestPos>(), MakeInfo<TestTracked>()});

    EntityRecord r0 = a.AddEntity(100, TestPos(1, 2, 3), TestTracked("a", 7));
    EntityRecord r1 = a.AddEntity(101, TestPos(4, 5, 6));    // TestTracked は既定構築される
    const TestPos constPos(9, 8, 7);
    EntityRecord r2 = a.AddEntity(102, constPos, TestTracked("c", 9)); // const lvalue / 順序違いも受ける

    check(r0.archetype_ == &a && r0.chunk_ && r0.indexInChunk_ == 0, "record 0");
    check(r1.indexInChunk_ == 1 && r2.indexInChunk_ == 2, "records are consecutive");

    auto* p0 = a.GetComponentData<TestPos>(r0);
    auto* t0 = a.GetComponentData<TestTracked>(r0);
    check(p0 && p0->x == 1 && p0->y == 2 && p0->z == 3, "r0 TestPos value");
    check(t0 && t0->name_ == "a" && t0->value_ == 7, "r0 TestTracked value");
    auto* t1 = a.GetComponentData<TestTracked>(r1);
    check(t1 && t1->value_ == 0 && t1->name_.rfind("default-name", 0) == 0, "r1 TestTracked is default constructed");
    auto* p2 = a.GetComponentData<TestPos>(r2);
    check(p2 && p2->x == 9, "r2 TestPos from const lvalue");

    check(a.GetComponentData<TestOther>(r0) == nullptr, "absent type returns nullptr");
    EntityRecord bad = r0;
    bad.indexInChunk_ = 3;
    check(a.GetComponentData<TestPos>(bad) == nullptr, "out of range index returns nullptr");

    auto list = a.GetComponentDataList<TestPos>();
    size_t n = 0;
    float sum = 0;
    for (auto& p : list) {
        sum += p.x;
        ++n;
    }
    check(n == 3 && sum == 1 + 4 + 9, "GetComponentDataList visits every element");
    size_t absent = 0;
    for (auto& o : a.GetComponentDataList<TestOther>()) {
        (void)o;
        ++absent;
    }
    check(absent == 0, "GetComponentDataList of an absent type is empty");

    // 異常系: Archetype に無い型を渡すと失敗し、何も構築されない
    int liveBefore = TestTracked::live_;
    check(!a.AddEntity(103, TestPos{}, TestOther{}).archetype_, "unknown type fails");
    check(!a.AddEntity(103, TestPos{}, TestPos{}).archetype_, "duplicated type fails");
    check(TestTracked::live_ == liveBefore, "failed AddEntity constructs nothing");
    check(a.chunks_.back()->entityCount_ == 3, "failed AddEntity does not change the count");
    return result;
}

TestCaseResult NonTrivial_AddRemove_NoLeak() {
    TestCaseResult result;
    Check check{result};
    check(TestTracked::live_ == 0, "live_ starts at 0");
    {
        ChunkAllocator alloc(2);
        Archetype a(&alloc);
        a.CalculateLayout({MakeInfo<TestPos>(), MakeInfo<TestTracked>()});

        // 値の写しを持ち、swap-with-last の結果と照合する
        std::vector<int> model;
        std::vector<EntityRecord> dummy;
        auto verify = [&](const std::string& _where) {
            check(size_t(TestTracked::live_) == model.size(), std::format("{}: live_ {} == alive {}", _where, TestTracked::live_, model.size()));
            Chunk* c = a.chunks_.empty() ? nullptr : a.chunks_[0];
            for (size_t i = 0; i < model.size() && c; ++i) {
                EntityRecord rec{&a, c, uint32_t(i)};
                auto* t = a.GetComponentData<TestTracked>(rec);
                check(t && t->value_ == model[i] && t->name_ == std::to_string(model[i]), std::format("{}: value at {}", _where, i));
                check(EntityArray(a, c)[i] == EntityId(model[i]), std::format("{}: EntityId at {}", _where, i));
            }
        };

        for (int i = 0; i < 60; ++i) {
            a.AddEntity(EntityId(i), TestPos(float(i), 0, 0), TestTracked(std::to_string(i), i));
            model.push_back(i);
        }
        verify("after add");
        // 先頭 / 中間 / 末尾を繰り返し消し、途中で追加も混ぜる
        for (int round = 0; round < 40; ++round) {
            size_t idx = (round % 3 == 0) ? 0 : (round % 3 == 1) ? model.size() / 2 : model.size() - 1;
            MovedEntityInfo m = a.RemoveEntity(a.chunks_[0], uint32_t(idx));
            check(m.hasMoved == (idx != model.size() - 1), "hasMoved matches");
            if (m.hasMoved) {
                check(m.movedEntityId == EntityId(model.back()), "movedEntityId is the last entity");
            }
            model[idx] = model.back();
            model.pop_back();
            if (round % 5 == 0) {
                int id = 1000 + round;
                a.AddEntity(EntityId(id), TestPos{}, TestTracked(std::to_string(id), id));
                model.push_back(id);
            }
            verify(std::format("round {}", round));
        }
        check(a.chunks_[0]->entityCount_ == model.size(), "entityCount_ matches the model");
        // 範囲外の削除は何もしない
        a.RemoveEntity(a.chunks_[0], 100000);
        check(a.chunks_[0]->entityCount_ == model.size(), "out-of-range RemoveEntity is a no-op");
    } // ~Archetype が残りを全て破棄する
    check(TestTracked::live_ == 0, std::format("live_ is 0 after ~Archetype (was {})", TestTracked::live_));
    return result;
}

TestCaseResult Remove_Middle_MovesLast() {
    TestCaseResult result;
    Check check{result};
    ChunkAllocator alloc(2);
    Archetype a(&alloc);
    a.CalculateLayout({MakeInfo<TestPos>()});

    EntityRecord r10 = a.AddEntity(10, TestPos(10, 0, 0));
    a.AddEntity(11, TestPos(11, 0, 0));
    EntityRecord r12 = a.AddEntity(12, TestPos(12, 0, 0));

    MovedEntityInfo m = a.RemoveEntity(r10.chunk_, r10.indexInChunk_);
    check(m.hasMoved, "hasMoved");
    check(m.movedEntityId == 12, "movedEntityId is the last entity");
    check(a.chunks_.size() == 1 && a.chunks_[0]->entityCount_ == 2, "count is 2");
    check(EntityArray(a, r10.chunk_)[0] == 12, "hole is filled by id 12");
    auto* p = a.GetComponentData<TestPos>(EntityRecord{&a, r10.chunk_, 0});
    check(p && p->x == 12, "value at the hole is the moved entity's");
    (void)r12;

    // 末尾の削除は移動なし
    MovedEntityInfo m2 = a.RemoveEntity(r10.chunk_, 1);
    check(!m2.hasMoved, "removing the last does not move");
    check(a.chunks_[0]->entityCount_ == 1, "count is 1");

    // 異常系: 空の Archetype / 範囲外は何もしない
    a.RemoveEntity(r10.chunk_, 0);
    check(a.chunks_.empty(), "chunk is returned when it becomes empty");
    MovedEntityInfo m3 = a.RemoveEntity(r10.chunk_, 0);
    check(!m3.hasMoved, "RemoveEntity on an empty Archetype is a no-op");
    return result;
}

TestCaseResult ChunkBoundary() {
    TestCaseResult result;
    Check check{result};
    check(TestTracked::live_ == 0, "live_ starts at 0");
    {
        ChunkAllocator alloc(4);
        Archetype a(&alloc);
        a.CalculateLayout({MakeInfo<TestPos>(), MakeInfo<TestTracked>()});
        const uint32_t cap = a.chunkCapacity_;

        std::vector<EntityRecord> recs;
        for (uint32_t i = 0; i < cap + 1; ++i) {
            recs.push_back(a.AddEntity(i, TestPos(float(i), 0, 0), TestTracked(std::to_string(i), int(i))));
        }
        check(a.chunks_.size() == 2, "capacity + 1 entities span 2 chunks");
        check(a.chunks_[1]->entityCount_ == 1, "second chunk holds 1");

        // 末尾(2つ目の Chunk の唯一の要素)を消すと Chunk が返却される
        MovedEntityInfo m = a.RemoveEntity(recs[cap].chunk_, recs[cap].indexInChunk_);
        check(!m.hasMoved, "removing the last does not move");
        check(a.chunks_.size() == 1, "empty tail chunk is returned");

        // もう一度跨がせ、今度は1つ目の Chunk の先頭を消す -> 2つ目の末尾が Chunk を跨いで穴に移る
        EntityRecord again = a.AddEntity(cap, TestPos(float(cap), 0, 0), TestTracked(std::to_string(cap), int(cap)));
        check(a.chunks_.size() == 2, "spans again");
        MovedEntityInfo m2 = a.RemoveEntity(a.chunks_[0], 0);
        check(m2.hasMoved && m2.movedEntityId == cap, "last entity of the next chunk moves into the hole");
        check(a.chunks_.size() == 1, "tail chunk is returned after the cross-chunk move");
        auto* t = a.GetComponentData<TestTracked>(EntityRecord{&a, a.chunks_[0], 0});
        check(t && t->value_ == int(cap), "moved value is readable at the hole");
        check(size_t(TestTracked::live_) == cap, std::format("live_ == {}", cap));
        (void)again;

        // Allocator が尽きたら AddEntity は無効な Record を返し、状態を壊さない
        ChunkAllocator tiny(1);
        Archetype b(&tiny);
        b.CalculateLayout({MakeInfo<TestPos>()});
        for (uint32_t i = 0; i < b.chunkCapacity_; ++i) b.AddEntity(i, TestPos{});
        EntityRecord overflow = b.AddEntity(999, TestPos{});
        check(!overflow.archetype_, "AddEntity fails when the allocator is exhausted");
        check(b.chunks_.size() == 1 && b.chunks_[0]->entityCount_ == b.chunkCapacity_, "exhaustion leaves the Archetype intact");
    }
    check(TestTracked::live_ == 0, std::format("live_ is 0 after ~Archetype (was {})", TestTracked::live_));
    return result;
}

TestCaseResult RecordWindow() {
    TestCaseResult result;
    Check check{result};
    check(TestTracked::live_ == 0, "live_ starts at 0");
    {
        ChunkAllocator alloc(4);
        ComponentRepository repo(&alloc);
        MakeInfo<TestPos>();
        MakeInfo<TestTracked>();
        repo.RegisterArchetype<TestPos, TestTracked>("PosTracked");
        Archetype* a = repo.GetArchetype("PosTracked");
        check(a != nullptr, "Archetype is registered");
        if (!a) return result;

        ComponentMask mask;
        mask.set(GetComponentTypeId<TestPos>());
        mask.set(GetComponentTypeId<TestTracked>());
        check(repo.GetArchetype(mask) == a, "lookup by mask finds the same Archetype");
        check(a->componentMask_ == mask, "Archetype mask equals the registration key");

        EntityRepository er;
        er.Initialize();
        EntityId id[3];
        for (int i = 0; i < 3; ++i) {
            id[i] = er.GetEntity(er.CreateEntity("t"))->GetId();
            check(repo.AddEntityToArchetype(er, id[i], a, TestPos(float(i), 0, 0), TestTracked(std::to_string(i), i)), "AddEntityToArchetype");
        }
        for (int i = 0; i < 3; ++i) {
            const EntityRecord* rec = er.GetRecord(id[i]);
            auto* t = rec ? a->GetComponentData<TestTracked>(*rec) : nullptr;
            check(t && t->value_ == i, std::format("record {} points at its own data", i));
        }
        check(!repo.AddEntityToArchetype(er, id[0], a, TestPos{}), "adding an Entity twice fails");

        // 先頭を消す -> 末尾(id[2])が穴に動き、その Record だけが書き換わる
        check(repo.RemoveEntityFromArchetype(er, id[0]), "RemoveEntityFromArchetype");
        const EntityRecord* r0 = er.GetRecord(id[0]);
        check(r0 && r0->archetype_ == nullptr && r0->chunk_ == nullptr, "removed Entity's record is invalidated");
        const EntityRecord* r2 = er.GetRecord(id[2]);
        check(r2 && r2->archetype_ == a && r2->indexInChunk_ == 0, "moved Entity's record points at the hole");
        auto* t2 = r2 ? a->GetComponentData<TestTracked>(*r2) : nullptr;
        check(t2 && t2->value_ == 2, "moved Entity's data is reachable through its record");
        const EntityRecord* r1 = er.GetRecord(id[1]);
        auto* t1 = r1 ? a->GetComponentData<TestTracked>(*r1) : nullptr;
        check(t1 && t1->value_ == 1 && r1->indexInChunk_ == 1, "untouched Entity's record is unchanged");

        check(!repo.RemoveEntityFromArchetype(er, id[0]), "removing twice fails");
        check(!repo.RemoveEntityFromArchetype(er, 0xFFFFFF), "out-of-range id fails");

        // 残りを消し切る。Chunk は返却され、Record は全て無効
        check(repo.RemoveEntityFromArchetype(er, id[2]), "remove id[2]");
        check(repo.RemoveEntityFromArchetype(er, id[1]), "remove id[1]");
        check(a->chunks_.empty(), "all chunks are returned");
        check(TestTracked::live_ == 0, "no live components remain");
    }
    check(TestTracked::live_ == 0, "live_ is 0 at the end");
    return result;
}

template <typename... Ts>
ComponentMask MaskOf() {
    ComponentMask m;
    (m.set(GetComponentTypeId<Ts>()), ...);
    return m;
}

EntityId NewId(EntityRepository& _er) {
    return _er.GetEntity(_er.CreateEntity("t"))->GetId();
}

/// <summary>Record が指す Archetype の mask が期待どおりか</summary>
bool InMask(ComponentRepository& _repo, EntityRepository& _er, EntityId _id, const ComponentMask& _mask) {
    const EntityRecord* r = _er.GetRecord(_id);
    return r && r->archetype_ && r->archetype_ == _repo.GetArchetype(_mask) && r->archetype_->componentMask_ == _mask;
}

TestCaseResult Component_Add() {
    TestCaseResult result;
    Check check{result};
    {
        ChunkAllocator alloc(4);
        ComponentRepository repo(&alloc);
        MakeInfo<TestPos>();
        MakeInfo<TestTracked>();
        MakeInfo<TestVel>();
        EntityRepository er;
        er.Initialize();
        EntityId e = NewId(er);

        check(repo.AddComponentToEntity(er, e, TestPos(1, 2, 3)), "empty -> {A}");
        check(InMask(repo, er, e, MaskOf<TestPos>()), "record points at {A}");
        check(repo.AddComponentToEntity(er, e, TestTracked("b", 7)), "{A} -> {A,B}");
        check(InMask(repo, er, e, MaskOf<TestPos, TestTracked>()), "record points at {A,B}");
        check(repo.AddComponentToEntity(er, e, TestVel(5)), "{A,B} -> {A,B,C}");
        check(InMask(repo, er, e, MaskOf<TestPos, TestTracked, TestVel>()), "record points at {A,B,C}");

        const EntityRecord* r = er.GetRecord(e);
        Archetype* a          = r->archetype_;
        auto* p               = a->GetComponentData<TestPos>(*r);
        auto* b               = a->GetComponentData<TestTracked>(*r);
        auto* c               = a->GetComponentData<TestVel>(*r);
        check(p && p->x == 1 && p->y == 2 && p->z == 3, "A kept its value");
        check(b && b->name_ == "b" && b->value_ == 7, "B kept its value");
        check(c && c->vx == 5, "C has the given value");
        check(TestTracked::live_ == 1, std::format("exactly one live TestTracked (was {})", TestTracked::live_));
        // 途中の Archetype は空になっているが、作った Archetype は残る
        Archetype* ab = repo.GetArchetype(MaskOf<TestPos, TestTracked>());
        check(ab && ab->chunks_.empty(), "intermediate Archetype is left empty (chunks returned)");
    }
    check(TestTracked::live_ == 0, "no leak");
    return result;
}

TestCaseResult Component_Remove() {
    TestCaseResult result;
    Check check{result};
    {
        ChunkAllocator alloc(4);
        ComponentRepository repo(&alloc);
        MakeInfo<TestPos>();
        MakeInfo<TestTracked>();
        MakeInfo<TestVel>();
        repo.RegisterArchetype<TestPos, TestTracked, TestVel>("ABC");
        Archetype* abc = repo.GetArchetype("ABC");
        EntityRepository er;
        er.Initialize();
        EntityId e = NewId(er);
        check(repo.AddEntityToArchetype(er, e, abc, TestPos(1, 2, 3), TestTracked("b", 7), TestVel(5)), "setup");
        check(TestTracked::live_ == 1, "one live TestTracked");

        check(repo.RemoveComponentFromEntity<TestTracked>(er, e), "{A,B,C} -> {A,C}");
        check(TestTracked::live_ == 0, std::format("B destroyed exactly once (live_ {})", TestTracked::live_));
        check(InMask(repo, er, e, MaskOf<TestPos, TestVel>()), "record points at {A,C}");
        const EntityRecord* r = er.GetRecord(e);
        auto* p = r->archetype_->GetComponentData<TestPos>(*r);
        auto* c = r->archetype_->GetComponentData<TestVel>(*r);
        check(p && p->x == 1 && p->z == 3 && c && c->vx == 5, "A and C kept their values");

        check(repo.RemoveComponentFromEntity<TestPos>(er, e), "{A,C} -> {C}");
        check(InMask(repo, er, e, MaskOf<TestVel>()), "record points at {C}");
        check(repo.RemoveComponentFromEntity<TestVel>(er, e), "last type removed");
        const EntityRecord* r2 = er.GetRecord(e);
        check(r2 && r2->archetype_ == nullptr && r2->chunk_ == nullptr, "record is invalidated");
        check(repo.GetArchetype(ComponentMask{}) == nullptr, "no empty-mask Archetype is created");
        // 外し切った Entity に再度足せる
        check(repo.AddComponentToEntity(er, e, TestVel(2)), "can add again after removing everything");
    }
    check(TestTracked::live_ == 0, "no leak");
    return result;
}

TestCaseResult Component_SourceHoleFill() {
    TestCaseResult result;
    Check check{result};
    {
        ChunkAllocator alloc(4);
        ComponentRepository repo(&alloc);
        MakeInfo<TestPos>();
        MakeInfo<TestTracked>();
        EntityRepository er;
        er.Initialize();
        EntityId id[3];
        for (int i = 0; i < 3; ++i) {
            id[i] = NewId(er);
            check(repo.AddComponentToEntity(er, id[i], TestPos(float(i), 0, 0)), "add A");
        }
        // 先頭を {A,B} へ移す -> {A} では末尾(id[2])が穴(index 0)へ動く
        check(repo.AddComponentToEntity(er, id[0], TestTracked("zero", 0)), "move the first");
        const EntityRecord* r2 = er.GetRecord(id[2]);
        check(r2 && r2->indexInChunk_ == 0 && InMask(repo, er, id[2], MaskOf<TestPos>()), "filler's record points at the hole");
        auto* p2 = r2 ? r2->archetype_->GetComponentData<TestPos>(*r2) : nullptr;
        check(p2 && p2->x == 2, "filler's value is reachable");
        const EntityRecord* r1 = er.GetRecord(id[1]);
        auto* p1 = r1 ? r1->archetype_->GetComponentData<TestPos>(*r1) : nullptr;
        check(p1 && p1->x == 1 && r1->indexInChunk_ == 1, "untouched Entity is unchanged");
        const EntityRecord* r0 = er.GetRecord(id[0]);
        auto* p0 = r0 ? r0->archetype_->GetComponentData<TestPos>(*r0) : nullptr;
        auto* t0 = r0 ? r0->archetype_->GetComponentData<TestTracked>(*r0) : nullptr;
        check(p0 && p0->x == 0 && t0 && t0->name_ == "zero", "moved Entity has both values");

        // Remove 側でも穴埋めが起きる: {A,B} に2体目を作り、先頭を {A} へ戻す
        check(repo.AddComponentToEntity(er, id[1], TestTracked("one", 1)), "move the second");
        check(repo.RemoveComponentFromEntity<TestTracked>(er, id[0]), "remove B from the first");
        const EntityRecord* q1 = er.GetRecord(id[1]);
        auto* u1 = q1 ? q1->archetype_->GetComponentData<TestTracked>(*q1) : nullptr;
        check(u1 && u1->name_ == "one" && q1->indexInChunk_ == 0, "filler in {A,B} is reachable at index 0");
    }
    check(TestTracked::live_ == 0, "no leak");
    return result;
}

TestCaseResult Component_Churn_NoLeak() {
    TestCaseResult result;
    Check check{result};
    {
        ChunkAllocator alloc(8);
        ComponentRepository repo(&alloc);
        MakeInfo<TestPos>();
        MakeInfo<TestTracked>();
        MakeInfo<TestVel>();
        EntityRepository er;
        er.Initialize();
        constexpr int N = 40;
        EntityId id[N];
        bool hasB[N] = {};
        bool hasC[N] = {};
        for (int i = 0; i < N; ++i) {
            id[i] = NewId(er);
            repo.AddComponentToEntity(er, id[i], TestPos(float(i), 0, 0));
        }
        for (int round = 0; round < 300; ++round) {
            int i = (round * 7 + round / 3) % N;
            if (round % 2 == 0) {
                if (hasB[i]) repo.RemoveComponentFromEntity<TestTracked>(er, id[i]);
                else repo.AddComponentToEntity(er, id[i], TestTracked(std::to_string(i), i));
                hasB[i] = !hasB[i];
            } else {
                if (hasC[i]) repo.RemoveComponentFromEntity<TestVel>(er, id[i]);
                else repo.AddComponentToEntity(er, id[i], TestVel(float(i)));
                hasC[i] = !hasC[i];
            }
        }
        int expectedLive = 0;
        for (int i = 0; i < N; ++i) {
            const EntityRecord* r = er.GetRecord(id[i]);
            auto* p = r && r->archetype_ ? r->archetype_->GetComponentData<TestPos>(*r) : nullptr;
            check(p && p->x == float(i), std::format("A of {} survived", i));
            if (!r || !r->archetype_) continue;
            check(r->archetype_->componentMask_.test(GetComponentTypeId<TestTracked>()) == hasB[i], std::format("B presence of {}", i));
            check(r->archetype_->componentMask_.test(GetComponentTypeId<TestVel>()) == hasC[i], std::format("C presence of {}", i));
            if (hasB[i]) {
                ++expectedLive;
                auto* b = r->archetype_->GetComponentData<TestTracked>(*r);
                check(b && b->value_ == i && b->name_ == std::to_string(i), std::format("B of {} survived", i));
            }
            if (hasC[i]) {
                auto* c = r->archetype_->GetComponentData<TestVel>(*r);
                check(c && c->vx == float(i), std::format("C of {} survived", i));
            }
        }
        check(TestTracked::live_ == expectedLive, std::format("live_ {} == expected {}", TestTracked::live_, expectedLive));
    } // 全 Archetype を破棄
    check(TestTracked::live_ == 0, std::format("live_ is 0 after all Archetypes are destroyed (was {})", TestTracked::live_));
    return result;
}

TestCaseResult Component_Failures() {
    TestCaseResult result;
    Check check{result};
    {
        ChunkAllocator alloc(4);
        ComponentRepository repo(&alloc);
        MakeInfo<TestPos>();
        MakeInfo<TestTracked>();
        EntityRepository er;
        er.Initialize();
        EntityId e = NewId(er);
        repo.AddComponentToEntity(er, e, TestPos(1, 0, 0));

        EntityRecord before = *er.GetRecord(e);
        check(!repo.AddComponentToEntity(er, e, TestPos(9, 0, 0)), "adding a type it already has fails");
        check(!repo.RemoveComponentFromEntity<TestTracked>(er, e), "removing a type it does not have fails");
        const EntityRecord* after = er.GetRecord(e);
        check(after->archetype_ == before.archetype_ && after->chunk_ == before.chunk_ && after->indexInChunk_ == before.indexInChunk_, "record is unchanged");
        auto* p = after->archetype_->GetComponentData<TestPos>(*after);
        check(p && p->x == 1, "value is unchanged");

        EntityId none = NewId(er);
        check(!repo.RemoveComponentFromEntity<TestPos>(er, none), "removing from an Entity without an Archetype fails");
        check(!repo.AddComponentToEntity(er, 0xFFFFFF, TestPos{}), "out-of-range id fails");

        // A: 不正な Record で Remove しても Record は変わらない
        EntityRecord* rec = er.GetRecordRef(e);
        rec->indexInChunk_ = 999;
        check(!repo.RemoveEntityFromArchetype(er, e), "RemoveEntityFromArchetype with a bad record fails");
        check(rec->archetype_ == before.archetype_ && rec->chunk_ == before.chunk_ && rec->indexInChunk_ == 999, "bad record is not invalidated");
        check(!repo.AddComponentToEntity(er, e, TestTracked("x", 1)), "Add with a bad record fails");
        check(!repo.RemoveComponentFromEntity<TestPos>(er, e), "Remove with a bad record fails");
        check(rec->indexInChunk_ == 999 && TestTracked::live_ == 0, "failed moves leave state unchanged");
        rec->indexInChunk_ = before.indexInChunk_;
    }
    check(TestTracked::live_ == 0, "no leak");
    return result;
}

} // namespace

std::vector<TestCaseEntry> MakeArchetypeTestCases() {
    return {
        {"Layout", &Layout},
        {"AddGet", &AddGet},
        {"NonTrivial_AddRemove_NoLeak", &NonTrivial_AddRemove_NoLeak},
        {"Remove_Middle_MovesLast", &Remove_Middle_MovesLast},
        {"ChunkBoundary", &ChunkBoundary},
        {"RecordWindow", &RecordWindow},
        {"Component_Add", &Component_Add},
        {"Component_Remove", &Component_Remove},
        {"Component_SourceHoleFill", &Component_SourceHoleFill},
        {"Component_Churn_NoLeak", &Component_Churn_NoLeak},
        {"Component_Failures", &Component_Failures},
    };
}

} // namespace OriGine::Test
