#pragma once

/// stl
#include <string>
#include <vector>

/// engine
#include "directX12/mesh/BoundingSphere.h"
#include "OriGineApi.h"

namespace OriGine {

struct ModelMeshData;

/// <summary>
/// インポスタ: 遠くのモデルを、あらかじめ描いておいた絵を貼った板1枚で代用する。
/// 絵は水平に1周する方向(方位)ごとに用意し、横に並べて1枚のテクスチャにまとめる。
/// 作る側(焼き込み)と使う側(描画)で向きの約束がずれると絵が裏返るので、約束はこのファイルに集める
/// </summary>
// ponytail: 方向は水平の8方位だけ。真上や真下から見ると板が潰れて見える。飛行視点で使うなら八面体展開(上下方向も持つ)に替える
namespace Impostor {

/// <summary>方位の数</summary>
inline constexpr int kViewCount = 8;
/// <summary>1方位の絵の一辺(画素)</summary>
inline constexpr int kCellSize = 128;
/// <summary>絵の端の余白。縮小版(ミップ)で隣の方位の絵がにじんで混ざるのを防ぐ</summary>
inline constexpr float kMargin = 1.15f;

/// <summary>
/// 板のワールド行列を作り、使う方位を選ぶ。板は一辺 2 の正方形(x が画面の右、y が上、z が手前)
/// </summary>
/// <param name="_bounds">モデル空間の包む球</param>
/// <param name="_world">持ち主のワールド行列</param>
/// <param name="_view">選んだ方位の番号</param>
Matrix4x4 MakeBillboard(const BoundingSphere& _bounds, const Matrix4x4& _world, const Vec3f& _cameraPos, int& _view);

/// <summary>方位の番号に対応する絵だけを切り出す UV 行列を作る</summary>
Matrix4x4 MakeCellUv(int _view);

/// <summary>モデルを全方位から描いた絵(RGBA、幅 kCellSize * kViewCount、高さ kCellSize)を作る</summary>
std::vector<uint8_t> Bake(const ModelMeshData& _model);

/// <summary>モデルファイルを読んで絵を作り、同じフォルダに「名前_impostor.png」として保存する</summary>
bool BakeToFile(const std::string& _modelPath);

/// <summary>コマンドラインに --bake-impostor=モデルのパス があれば作って true を返す</summary>
ORIGINE_API bool RunCliBakeIfRequested(const std::vector<std::string>& _commandLines);

} // namespace Impostor

} // namespace OriGine
