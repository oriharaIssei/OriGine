#pragma once

/// stl
#include <algorithm>
#include <cstdint>
#include <utility>
#include <vector>

/// math
#include "bounds/AABB.h"
#include "Vector3.h"

/// ECS
#include "entity/EntityHandle.h"

namespace OriGine {

/// <summary>
/// セルキー（3D座標をハッシュ化）
/// </summary>
struct CellKey {
    int32_t x, y, z;

    bool operator==(const CellKey& other) const {
        return x == other.x && y == other.y && z == other.z;
    }
};

/// <summary>
/// 空間ハッシュによる広域フェーズ衝突検出
/// </summary>
class SpatialHash {
public:
    /// <summary>
    /// コンストラクタ
    /// </summary>
    /// <param name="_cellSize">
    /// セルのサイズ（オブジェクトの平均サイズの2倍程度を推奨）
    /// 小さすぎると1つのオブジェクトが多数のセルに登録されて挿入・検索が重くなり、
    /// 大きすぎると1セルに大量のオブジェクトが入って総当たりに近づく。
    /// 0を渡すと逆数計算がゼロ除算になるため不可。
    /// </param>
    explicit SpatialHash(float _cellSize = 100.0f);
    ~SpatialHash() = default;

    /// <summary>
    /// セルサイズを設定
    /// </summary>
    void SetCellSize(float _cellSize);

    /// <summary>
    /// セルサイズを取得
    /// </summary>
    float GetCellSize() const { return cellSize_; }

    /// <summary>
    /// 登録内容をクリア(毎フレームの再構築用)。
    /// 内部の配列は容量を保持したまま空にするので、定常状態では確保が起きない
    /// </summary>
    void Clear();

    /// <summary>
    /// オブジェクトを登録
    /// </summary>
    /// <param name="_entity">エンティティハンドル</param>
    /// <param name="_aabb">オブジェクトのAABB</param>
    /// <remarks>登録順に 0,1,2... の添字が振られる(GetAllPairsIndexed / GetHandle で使う)</remarks>
    void Insert(const EntityHandle& _entity, const Bounds::AABB& _aabb);

    /// <summary>
    /// 全ての衝突候補ペアを取得(EntityHandle 版)
    /// </summary>
    /// <param name="_outPairs">結果を格納するベクター(重複なし)</param>
    void GetAllPairs(std::vector<std::pair<EntityHandle, EntityHandle>>& _outPairs);

    /// <summary>
    /// 全ての衝突候補ペアを登録順の添字で取得する(1 スレッド版。毎フレームの本線は Build + ForEachPair)
    /// </summary>
    /// <param name="_outPairs">結果(first &lt; second、重複なし、毎回同じ順)</param>
    void GetAllPairsIndexed(std::vector<std::pair<uint32_t, uint32_t>>& _outPairs);

    /// <summary>
    /// 件数を先に決めて、中身は SetItem で埋める登録方法。Insert を _count 回呼ぶのと同じ結果になる
    /// </summary>
    void Resize(uint32_t _count);

    /// <summary>
    /// _index 番目の登録を書く。別々の _index なら複数のスレッドから同時に呼んでよい
    /// </summary>
    void SetItem(uint32_t _index, const EntityHandle& _entity, const Bounds::AABB& _aabb) {
        items_[_index].handle = _entity;
        GetCellRange(_aabb, items_[_index].minCell, items_[_index].maxCell);
    }

    /// <summary>
    /// 登録をセル順に並べる。ForEachPair の前に呼ぶこと
    /// </summary>
    void Build();

    /// <summary>
    /// 登録のあるセルの数(Build の後に有効)
    /// </summary>
    uint32_t GetCellCount() const { return cellBegins_.empty() ? 0 : static_cast<uint32_t>(cellBegins_.size() - 1); }

    /// <summary>
    /// [_cellBegin, _cellEnd) 番目のセルが受け持つ候補ペアに _fn(a, b) を呼ぶ(a &lt; b)。
    /// 全セルを分けて呼べば全ペアがちょうど1回ずつ出るので、セルの範囲ごとに別々のスレッドで呼べる
    /// </summary>
    template <typename Fn>
    void ForEachPair(uint32_t _cellBegin, uint32_t _cellEnd, Fn&& _fn) const {
        for (uint32_t c = _cellBegin; c < _cellEnd; ++c) {
            const CellKey cell = entries_[cellBegins_[c]].cell;
            const uint32_t end = cellBegins_[c + 1];
            for (uint32_t i = cellBegins_[c]; i < end; ++i) {
                const CellKey& a = items_[entries_[i].item].minCell;
                for (uint32_t j = i + 1; j < end; ++j) {
                    const CellKey& b = items_[entries_[j].item].minCell;

                    // 重複排除は集合(std::set)ではなく「代表セル」で行う。
                    // 2体が共有するセルは、両者のセル範囲の交差(箱)になり、その最小隅のセルが必ず1つだけ
                    // 存在する。このセルのときだけ出力すれば、同じペアが別のセルで見つかっても捨てられ、
                    // ペアごとのノード確保も比較も要らない
                    if (cell.x != (std::max)(a.x, b.x) || cell.y != (std::max)(a.y, b.y) || cell.z != (std::max)(a.z, b.z)) {
                        continue;
                    }
                    // 区間内は登録順に並んでいるので a < b が保証される
                    _fn(entries_[i].item, entries_[j].item);
                }
            }
        }
    }

    /// <summary>
    /// 登録順の添字からハンドルを引く
    /// </summary>
    const EntityHandle& GetHandle(uint32_t _index) const { return items_[_index].handle; }

    /// <summary>
    /// 登録されているエンティティ数を取得
    /// </summary>
    size_t GetEntityCount() const { return items_.size(); }

private:
    /// <summary>
    /// 座標からセルキーを計算
    /// </summary>
    CellKey PositionToCell(const Vec3f& _position) const;

    /// <summary>
    /// AABBがカバーするセル範囲を取得
    /// </summary>
    void GetCellRange(const Bounds::AABB& _aabb, CellKey& _min, CellKey& _max) const;

private:
    /// <summary>
    /// 登録1件ぶん。セル範囲を持つのは、GetAllPairs で「ペアが共有する最小のセル」を割り出すため
    /// </summary>
    struct Item {
        EntityHandle handle;
        CellKey minCell;
        CellKey maxCell;
    };

    /// <summary>
    /// (セル, 登録添字) の1組。AABB がまたぐセルの数だけ作られる
    /// </summary>
    struct CellEntry {
        CellKey cell;
        uint32_t item;
    };

    float cellSize_;
    float inverseCellSize_; // 除算を避けるため逆数を保持

    // 登録されたエンティティ(登録順)
    std::vector<Item> items_;

    // セルごとの登録を1本の配列に平らに並べたもの。
    // セルごとに vector を持つハッシュマップだと、毎フレームの全破棄でセル数ぶんの確保・解放が走る。
    // 平らな配列にしてセルで並べ替えれば、同じセルのものが連続し、容量も毎フレーム使い回せる
    std::vector<CellEntry> entries_;
    std::vector<uint32_t> cellBegins_; // 登録のあるセルごとの entries_ 内の先頭。末尾に全体の件数を足してある
    bool built_ = true;

    // Build の作業領域(容量を使い回すためにメンバで持つ)
    struct BlockRange {
        CellKey lo, hi; // このブロックの登録が占めるセルの範囲
        size_t entryCount;
    };
    std::vector<BlockRange> blocks_;
    std::vector<uint32_t> cellOffsets_; // [ブロック][セル] の順
};

} // namespace OriGine
