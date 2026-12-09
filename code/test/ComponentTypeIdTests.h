#pragma once

/// stl
#include <vector>

/// test
#include "test/TestRunner.h"

namespace OriGine::Test {

/// <summary>
/// 型ID(ComponentTypeId)の採番にまつわる回帰テスト一式を、実行すべき順序どおりに組み立てて返す。
///
/// オラクル(正解)には ComponentRegistry::FindTypeId(nameof&lt;T&gt;()) を使う。こちらは呼び出しの都度
/// 型名から引き直すだけで、型ごとの状態を一切キャッシュしない。対して GetComponentTypeId&lt;T&gt;() は
/// static(ComponentTypeIdStorage)に型IDを覚えている。この2つの戻り値が食い違う瞬間が
/// 「型IDの寿命バグ」の発現であり、各ケースは基本的に両者が同じ型IDを指すかだけを見ている。
/// かつては static が「リポジトリ内の配列の何番目か」というインスタンスごとに異なる値を覚えていたのが
/// バグの正体で、現在は ComponentRegistry が採番した型IDを覚えるので全ケースが PASS する。
/// 判定式は旧方式の前後どちらでも成立するため、今後の回帰テストとしてそのまま使い続けられる。
///
/// 実行順序はケース番号どおりではない: ケース4(AfterUnregister_RemainingIndicesStayValid)は
/// 旧方式では範囲外アクセスを踏んで未定義動作でプロセスごと落ちうるケースだった。落ちると
/// 残りのケースが実行されないため、巻き添えを避けて必ず最後に置いている
/// (デグレで再発したときにも効くので、この配置は維持すること)。
/// ケース5(TypeIndicesAreDistinctAndWithinCap)は型IDの採番だけを見るため、どこに置いても
/// 他のケースに影響しない。「壊れうるものは最後」の原則を保ったままケース4より前に済ませてしまう。
/// </summary>
/// <returns>実行順に並んだテストケース列</returns>
std::vector<TestCaseEntry> MakeComponentTypeIdTestCases();

} // namespace OriGine::Test
