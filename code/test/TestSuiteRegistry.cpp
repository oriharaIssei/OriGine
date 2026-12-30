#include "test/TestSuiteRegistry.h"

/// test
#include "test/ArchetypeTests.h"
#include "test/ComponentMoveTests.h"
#include "test/EntityRefTests.h"
#include "test/JobSystemTests.h"
#include "test/SweptCollisionTests.h"
#include "test/BroadphaseOracleTests.h"
#include "test/ComponentTypeIdTests.h"
#include "test/DescriptorTests.h"
#include "test/EditorScript.h"
#include "test/EcsSemanticsTests.h"
#include "test/LayoutTests.h"
#include "test/ModelHierarchyTests.h"
#include "test/QuerySystemTests.h"
#include "test/RenderTests.h"
#include "test/SerializeGoldenTests.h"
#include "test/TransformTests.h"
#include "test/ArchetypeAssetTests.h"
#include "test/GameRunTests.h"

namespace OriGine::Test {

const std::vector<TestSuite>& GetAllTestSuites() {
    // 登録順がそのまま "--test"(全件実行)時の実行順になる。
    // component-type-id は既存5ケース(未定義動作でプロセスごと落ちうるケースを含む)を
    // 保つために先頭に置く。layout / descriptor / serialize-golden / ecs-semantics /
    // broadphase-oracle は純粋な出力用・回帰用スイートでクラッシュしないので後ろでよい。
    // descriptor は Phase 3C(型ディスクリプタのコード生成)、serialize-golden は
    // Phase 3 A-5(ゴールデンJSONと往復テスト)、ecs-semantics は Phase 5(ECSハンドル +
    // ストレージ再設計)、broadphase-oracle は Phase 6(SpatialHash再実装)の
    // 安全網の確認用。
    static const std::vector<TestSuite> suites = {
        {"component-type-id", &MakeComponentTypeIdTestCases},
        {"layout", &MakeLayoutTestCases},
        {"descriptor", &MakeDescriptorTestCases},
        {"serialize-golden", &MakeSerializeGoldenTestCases},
        {"ecs-semantics", &MakeEcsSemanticsTestCases},
        {"broadphase-oracle", &MakeBroadphaseOracleTestCases},
        {"archetype", &MakeArchetypeTestCases},
        {"entity-ref", &MakeEntityRefTestCases},
        {"model-hierarchy", &MakeModelHierarchyTestCases},
        {"query-system", &MakeQuerySystemTestCases},
        {"transform", &MakeTransformTestCases},
        {"archetype-asset", &MakeArchetypeAssetTestCases},
        {"jobs", &MakeJobSystemTestCases},
        {"swept", &MakeSweptCollisionTestCases},
        {"render", &MakeRenderTestCases},
        {"component-move", &MakeComponentMoveTestCases},
        {"game-run", &MakeGameRunTestCases},
        {"editor", &MakeEditorTestCases},
    };
    return suites;
}

} // namespace OriGine::Test
