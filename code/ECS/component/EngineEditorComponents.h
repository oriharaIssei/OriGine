#pragma once

/// DLL境界
#include "OriGineApi.h"

namespace OriGine {

/// <summary>
/// エディタで付け外しするためだけに ComponentRegistry へ登録する、engine 標準コンポーネント群
/// (Transform2d, Material, ModelMeshRenderer)。ベンチマーク基盤が使う9型(CollisionCheckSystem が
/// 依存する型。FrameWork.cpp の RegisterUsingComponents() 側で登録し続ける)とは別枠にしてある
/// 理由:
///
/// RegisterComponent&lt;T&gt;() はテンプレートなので、呼んだ側の翻訳単位で
/// ComponentInfo の関数ポインタ表(construct_/destruct_/initialize_/finalize_/
/// toJson_/fromJson_)を実体化する。表が指す関数は、呼び出しが実際に無くても実体化されるため、
/// T::Initialize/Finalize/コンストラクタ/デストラクタ、および(手書き to_json/from_json の
/// 型では)to_json/from_json の実体が要る。
///
/// Material / ModelMeshRenderer はこれらが OriGine.dll 内の .cpp に非inline・非exportで定義されているため、
/// EXE 側(project/application/code/FrameWork.cpp)の翻訳単位で RegisterComponent&lt;T&gt;() を
/// 呼ぶと、DLL がエクスポートしていないシンボルへの参照が生まれ LNK2019 になる
/// (実測済み。旧 FrameWork.cpp のコメント参照)。この関数を OriGine.dll 側の .cpp で定義し、
/// そこでテンプレートを実体化させることで、シンボル解決がモジュール内で閉じる
/// (境界を越えない)ようにする。
///
/// 型ごとに ORIGINE_API を付けて回る案(Q1 で不採用)ではなく、「DLL の中で登録関数を1つ
/// 用意する」方式を採っているのはこのため: エクスポートが要るのはこの関数1つだけで済み、
/// 対象コンポーネントのクラス自体には手を入れない。
///
/// Transform2d は Initialize/Finalize がヘッダ inline な No-op で、かつ表経由シリアライズ
/// (kUsesDescriptorSerialization)に切り替え済みのため、本来はこの問題を踏まない
/// (旧 FrameWork.cpp では EXE 側で直接登録していた)。ここに合流させたのは、
/// 「エディタ用に付け外しできるようにするだけの登録」という役割が同じだからで、
/// 必然ではなく整理のための移動。
///
/// Material / ModelMeshRenderer: ModelMeshRenderer はメッシュごとに子 Entity を作り、その子に Material を載せる
/// (Material は 1 Entity に1個)。どちらも Initialize/Finalize/to_json/from_json が OriGine.dll 内の
/// .cpp に非export で定義されているため、上と同じ理由でここ(DLL 側)で登録する。
/// </summary>
ORIGINE_API void RegisterEngineEditorComponents();

/// <summary>
/// モデルを描く2システムを SystemRegistry へ登録する。システムのクラスも非exportなので、同じ理由で DLL 側に置く。
/// 登録するだけでは動かない(シーンが RegisterSystem で名前を指定して初めて生成される)
/// </summary>
ORIGINE_API void RegisterEngineRenderSystems();

} // namespace OriGine
