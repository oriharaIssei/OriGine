#include "test/ComponentTypeIdTests.h"

/// stl
#include <cstdint>
#include <format>
#include <string>
#include <unordered_set>
#include <utility>
#include <vector>

/// ECS
#include "chunk/ChunkAllocator.h"
#include "component/ComponentRepository.h"
#include "component/ComponentInfoRegistry.h"
#include "component/ComponentRegistry.h"
#include "entity/EntityRepository.h"
#include "component/collision/CollisionPushBackInfo.h"
#include "component/collision/collider/AABBCollider.h"
#include "component/collision/collider/CapsuleCollider.h"
#include "component/collision/collider/OBBCollider.h"
#include "component/collision/collider/RayCollider.h"
#include "component/collision/collider/SegmentCollider.h"
#include "component/collision/collider/SphereCollider.h"
#include "component/physics/Rigidbody.h"
#include "component/transform/TransformComponents.h"

/// util
#include <util/nameof.h>

using namespace OriGine;

namespace OriGine::Test {

namespace {

/// <summary>
/// 判定式 GetComponentTypeId&lt;T&gt;() == ComponentRegistry::FindTypeId(nameof&lt;T&gt;()) を1型分だけ検証し、
/// 結果を _result に積む。テンプレート版(static の ComponentTypeIdStorage 経由)と、型名から毎回
/// 引き直す非テンプレート版(オラクル)が同じ型IDを返すかだけを見る。
/// Archetype 移行で旧方式の型別配列(インスタンスごとの配列添字)が消えたため、旧テストが見ていた
/// 「static キャッシュがインスタンスごとの添字を覚えてしまう」バグは構造的に起きなくなった。
/// このテストは「型IDがリポジトリの状態(登録順・Archetype の作り直し・型の追加削除)に左右されない」ことの回帰として残している。
/// </summary>
template <IsComponent T>
void CheckMatchesOracle(TestCaseResult& _result) {
    const ComponentTypeId fromTemplate = GetComponentTypeId<T>();
    const ComponentTypeId fromOracle   = ComponentRegistry::GetInstance()->FindTypeId(nameof<T>());

    if (fromTemplate == fromOracle && fromTemplate != kInvalidComponentTypeId) {
        _result.diagnosticLines.push_back(std::format(
            "[ok]   {:<22} template={} oracle={}", nameof<T>(), fromTemplate, fromOracle));
    } else {
        _result.passed = false;
        _result.diagnosticLines.push_back(std::format(
            "[FAIL] {:<22} template={} oracle={}  (expected == and valid)", nameof<T>(), fromTemplate, fromOracle));
    }
}

/// <summary>
/// 型 T の ComponentInfo が未登録なら登録する(FrameWork を通らない --test でも Archetype を作れるようにする)。
/// 登録済みなら何もしない = グローバルな登録表を書き換えない。
/// </summary>
template <IsComponent T>
void EnsureInfo() {
    const ComponentTypeId id = GetComponentTypeId<T>();
    if (!ComponentInfoRegistry::HasComponentInfo(id)) {
        ComponentInfoRegistry::RegisterComponentInfo(id, MakeComponentInfo<T>());
    }
}

/// <summary>_repo に、指定した型の集合の Archetype を(無ければ)作らせる。</summary>
template <IsComponent... Ts>
Archetype* MakeArchetype(ComponentRepository& _repo) {
    (EnsureInfo<Ts>(), ...);
    ComponentMask mask;
    (mask.set(GetComponentTypeId<Ts>()), ...);
    return _repo.GetOrCreateArchetype(mask);
}

} // namespace

/// <summary>
/// ケース1: 1つの ComponentRepository に数種類の Archetype を作り、全型で判定式が成り立つことを確認する。
/// </summary>
TestCaseResult SameRepository_TemplateMatchesStringLookup() {
    TestCaseResult result;

    ChunkAllocator alloc(4);
    ComponentRepository repo(&alloc);
    MakeArchetype<Translate, Rigidbody, SphereCollider>(repo);

    CheckMatchesOracle<Translate>(result);
    CheckMatchesOracle<Rigidbody>(result);
    CheckMatchesOracle<SphereCollider>(result);

    return result;
}

/// <summary>
/// ケース2: 2つの ComponentRepository に同じ3型を逆順で作らせ、両方で判定式を確認する。
/// 型IDは ComponentRegistry がプロセス全体で採番するので、Repository の作成順に依存しない。
/// (旧実装では static キャッシュが最初のインスタンスの添字を覚えてしまい FAIL 期待だった)
/// </summary>
TestCaseResult TwoRepositories_DifferentRegistrationOrder() {
    TestCaseResult result;

    ChunkAllocator alloc(4);
    ComponentRepository repoA(&alloc);
    ComponentRepository repoB(&alloc);
    MakeArchetype<AABBCollider, OBBCollider, CapsuleCollider>(repoA);
    MakeArchetype<CapsuleCollider, OBBCollider, AABBCollider>(repoB);

    result.diagnosticLines.push_back("-- repository A / B --");
    CheckMatchesOracle<AABBCollider>(result);
    CheckMatchesOracle<OBBCollider>(result);
    CheckMatchesOracle<CapsuleCollider>(result);

    // 両 Repository が同じ mask を同じ Archetype 形状として扱っていること
    Archetype* a = MakeArchetype<AABBCollider, OBBCollider, CapsuleCollider>(repoA);
    Archetype* b = MakeArchetype<AABBCollider, OBBCollider, CapsuleCollider>(repoB);
    const bool sameMask = a && b && a->componentMask_ == b->componentMask_;
    result.passed &= sameMask;
    result.diagnosticLines.push_back(std::format("[{}] repoA/repoB Archetype masks equal={}", sameMask ? "ok  " : "FAIL", sameMask));

    return result;
}

/// <summary>
/// ケース3: 1つの ComponentRepository で Archetype 作成 -> ResetArchetypes() -> 逆順で再作成 を行い、判定式を確認する。
/// Scene::Finalize が Archetype を捨てる経路を模している。型IDは Repository ではなく Registry が持つので不変のはず。
/// </summary>
TestCaseResult AfterClear_ReRegisterInDifferentOrder() {
    TestCaseResult result;

    ChunkAllocator alloc(4);
    ComponentRepository repo(&alloc);
    MakeArchetype<SegmentCollider, RayCollider, CollisionPushBackInfo>(repo);

    result.diagnosticLines.push_back("-- before ResetArchetypes() --");
    CheckMatchesOracle<SegmentCollider>(result);
    CheckMatchesOracle<RayCollider>(result);
    CheckMatchesOracle<CollisionPushBackInfo>(result);
    const ComponentTypeId segBefore = GetComponentTypeId<SegmentCollider>();

    repo.ResetArchetypes();
    MakeArchetype<CollisionPushBackInfo, RayCollider, SegmentCollider>(repo);

    result.diagnosticLines.push_back("-- after ResetArchetypes() + re-create in reverse order --");
    CheckMatchesOracle<SegmentCollider>(result);
    CheckMatchesOracle<RayCollider>(result);
    CheckMatchesOracle<CollisionPushBackInfo>(result);

    const bool stable = (segBefore == GetComponentTypeId<SegmentCollider>());
    result.passed &= stable;
    result.diagnosticLines.push_back(std::format("[{}] SegmentCollider type id unchanged across reset={}", stable ? "ok  " : "FAIL", stable));

    return result;
}

/// <summary>
/// ケース5: 利用可能な全型(9種)を1つの ComponentRepository に登録し、
/// 各型の型ID(ComponentRegistry の採番)が「全て相異なる」かつ「全て64未満」であることを確認する。
/// (PASS期待)
///
/// 64はユーザーが決めた当面の型数上限(Phase 5でコンポーネント種別のビットマスクを
/// uint64_t 1本に収める前提)。ここでは採番された型IDだけを見ており、
/// ComponentTypeIdStorage の static キャッシュ経由の引きは
/// 行わない。そのため他のケースのキャッシュ汚染とは無関係で、実行順序を問わず
/// 結果が変わらない(このスイートの実行順が「1,2,3,5,4」になっている=ケース番号どおりでない
/// 理由の一部はここにある。詳細は ComponentTypeIdTests.h を参照)。
/// 診断のため、観測した「型名 -> 添字」の対応を全件出力する。
/// </summary>
TestCaseResult TypeIndicesAreDistinctAndWithinCap() {
    TestCaseResult result;

    constexpr int32_t kBitmaskCap        = 64; // Phase5でuint64_t 1本にビットマスクを収める前提の上限
    constexpr size_t kExpectedTypeCount  = 9;  // FrameWork.cpp:RegisterUsingComponents() で登録される型の数

    // 型IDだけを見る(Repository は不要)。GetComponentTypeId<T>() が採番する
    // 型IDは ComponentRegistry がプロセス全体で採番するようになったため、
    // リポジトリごとの「型名 -> 添字」マップは存在しない。登録した型そのものから型IDを引く。
    const std::vector<std::pair<std::string, uint32_t>> indexMap = {
        {nameof<Translate>(), GetComponentTypeId<Translate>()},
        {nameof<Rigidbody>(), GetComponentTypeId<Rigidbody>()},
        {nameof<SphereCollider>(), GetComponentTypeId<SphereCollider>()},
        {nameof<AABBCollider>(), GetComponentTypeId<AABBCollider>()},
        {nameof<OBBCollider>(), GetComponentTypeId<OBBCollider>()},
        {nameof<CapsuleCollider>(), GetComponentTypeId<CapsuleCollider>()},
        {nameof<SegmentCollider>(), GetComponentTypeId<SegmentCollider>()},
        {nameof<RayCollider>(), GetComponentTypeId<RayCollider>()},
        {nameof<CollisionPushBackInfo>(), GetComponentTypeId<CollisionPushBackInfo>()},
    };

    std::unordered_set<uint32_t> seenIndices;
    bool allDistinct  = true;
    bool allWithinCap = true;

    for (const auto& [typeName, index] : indexMap) {
        const bool distinct  = seenIndices.insert(index).second;
        const bool withinCap = (index < static_cast<uint32_t>(kBitmaskCap));
        allDistinct &= distinct;
        allWithinCap &= withinCap;

        result.diagnosticLines.push_back(std::format(
            "[{}] {:<24} index={} distinct={} within64={}",
            (distinct && withinCap) ? "ok  " : "FAIL",
            typeName, index, distinct, withinCap));
    }

    const bool countMatches = (indexMap.size() == kExpectedTypeCount);
    result.diagnosticLines.push_back(std::format(
        "registered={} (expected {})  allDistinct={}  allWithinCap(<{})={}",
        indexMap.size(), kExpectedTypeCount, allDistinct, kBitmaskCap, allWithinCap));

    result.passed = allDistinct && allWithinCap && countMatches;

    return result;
}

/// <summary>
/// ケース4: Translate/Rigidbody/SphereCollider を持つ Entity から Rigidbody を外し、残る型の型IDと値が無傷であることを確認する。
/// 旧方式の配列登録解除(vector の中間を erase して後続の添字がずれる)に相当する操作は、
/// Archetype 移行後は「Component を外して別 Archetype へ移す」になる。型IDは Registry が持ち不変なので、
/// 残った型の判定式と、移動後も値が読めることを確認する。
/// 壊れうるケースなのでスイートの最後に置く(配置は維持すること)。
/// </summary>
TestCaseResult AfterUnregister_RemainingIndicesStayValid() {
    TestCaseResult result;

    ChunkAllocator alloc(4);
    ComponentRepository repo(&alloc);
    Archetype* full = MakeArchetype<Translate, Rigidbody, SphereCollider>(repo);
    MakeArchetype<Translate, SphereCollider>(repo);

    EntityRepository er;
    er.Initialize();
    EntityHandle handle = er.CreateEntity("TypeIdCase4");
    const EntityId id   = er.GetEntity(handle)->GetId();

    Translate t;
    t.value = Vec3f{7.0f, 8.0f, 9.0f};
    const bool added = full && repo.AddEntityToArchetype(er, id, full, std::move(t));
    result.passed &= added;
    result.diagnosticLines.push_back(std::format("[{}] entity added to the 3-type Archetype={}", added ? "ok  " : "FAIL", added));

    const bool removed = repo.RemoveComponentFromEntity<Rigidbody>(er, id);
    result.passed &= removed;
    result.diagnosticLines.push_back(std::format("[{}] RemoveComponentFromEntity<Rigidbody>={}", removed ? "ok  " : "FAIL", removed));

    result.diagnosticLines.push_back("-- after removing Rigidbody --");
    CheckMatchesOracle<Translate>(result);
    CheckMatchesOracle<SphereCollider>(result);

    Translate* tAfter = repo.GetComponent<Translate>(er, handle);
    SphereCollider* sAfter = repo.GetComponent<SphereCollider>(er, handle);
    Rigidbody* rAfter = repo.GetComponent<Rigidbody>(er, handle);
    const bool ok = tAfter && sAfter && !rAfter && tAfter->value == Vec3f{7.0f, 8.0f, 9.0f};
    result.passed &= ok;
    result.diagnosticLines.push_back(std::format(
        "[{}] survivors reachable: Translate={} (value kept) SphereCollider={} Rigidbody gone={}",
        ok ? "ok  " : "FAIL", tAfter != nullptr, sAfter != nullptr, rAfter == nullptr));

    return result;
}

std::vector<TestCaseEntry> MakeComponentTypeIdTestCases() {
    // 実行順序は「1, 2, 3, 5, 4」。ケース番号どおりではないことに注意。
    // 理由は各ケース関数のDoxygenコメントおよびComponentTypeIdTests.hを参照。
    return {
        {"SameRepository_TemplateMatchesStringLookup", SameRepository_TemplateMatchesStringLookup},
        {"TwoRepositories_DifferentRegistrationOrder", TwoRepositories_DifferentRegistrationOrder},
        {"AfterClear_ReRegisterInDifferentOrder", AfterClear_ReRegisterInDifferentOrder},
        {"TypeIndicesAreDistinctAndWithinCap", TypeIndicesAreDistinctAndWithinCap},
        {"AfterUnregister_RemainingIndicesStayValid", AfterUnregister_RemainingIndicesStayValid},
    };
}

} // namespace OriGine::Test
