#include "SpatialHash.h"

#include "profiler/Profiler.h"

#include <algorithm>
#include <cmath>

namespace OriGine {

/// <summary>
/// コンストラクタ
/// </summary>
SpatialHash::SpatialHash(float _cellSize)
    : cellSize_(_cellSize), inverseCellSize_(1.0f / _cellSize) {}

/// <summary>
/// セルサイズを設定する（除算を避けるため逆数もここで計算し直す）
/// </summary>
void SpatialHash::SetCellSize(float _cellSize) {
    cellSize_        = _cellSize;
    inverseCellSize_ = 1.0f / _cellSize;
}

/// <summary>
/// 登録内容をクリアする(毎フレームの再構築のために使う)。容量は手放さない
/// </summary>
void SpatialHash::Clear() {
    items_.clear();
    entries_.clear();
    entriesSorted_ = true;
}

/// <summary>
/// エンティティのAABBが属するセルすべてに登録する
/// </summary>
void SpatialHash::Insert(const EntityHandle& _entity, const Bounds::AABB& _aabb) {
    Item item;
    item.handle = _entity;
    GetCellRange(_aabb, item.minCell, item.maxCell);

    const uint32_t index = static_cast<uint32_t>(items_.size());
    items_.push_back(item);

    // AABBがカバーする全てのセルに登録
    // 1つのセルにだけ入れると、セルの境界をまたぐオブジェクトが隣のセルから見えなくなり
    // 衝突を取りこぼす。跨る全セルに重複して登録することでどのセルからでも発見できる
    // (その代償として、同じペアが複数のセルで見つかるためGetAllPairs側で重複排除が必要)
    for (int32_t z = item.minCell.z; z <= item.maxCell.z; ++z) {
        for (int32_t y = item.minCell.y; y <= item.maxCell.y; ++y) {
            for (int32_t x = item.minCell.x; x <= item.maxCell.x; ++x) {
                entries_.push_back(CellEntry{CellKey{x, y, z}, index});
            }
        }
    }
    entriesSorted_ = false;
}

/// <summary>
/// entries_ をセル順(x,y,z) → 登録順に並べる。
/// セルの番号は小さな整数に詰められるので、比較で並べ替えるよりセルごとの件数を数えて置く方が速い。
/// entries_ は登録順に積まれていて、数えて置く方法は元の順を保つので、同じセルの中は登録順のままになる
/// </summary>
void SpatialHash::SortEntries() {
    if (entriesSorted_) {
        return;
    }
    PROFILE_SCOPE("Collision.Sort");
    entriesSorted_ = true;
    if (entries_.empty()) {
        return;
    }

    // 登録のある範囲だけを格子とみなして番号を振る
    CellKey lo = items_.front().minCell;
    CellKey hi = items_.front().maxCell;
    for (const Item& item : items_) {
        lo = {(std::min)(lo.x, item.minCell.x), (std::min)(lo.y, item.minCell.y), (std::min)(lo.z, item.minCell.z)};
        hi = {(std::max)(hi.x, item.maxCell.x), (std::max)(hi.y, item.maxCell.y), (std::max)(hi.z, item.maxCell.z)};
    }
    const int64_t sizeX = int64_t(hi.x) - lo.x + 1;
    const int64_t sizeY = int64_t(hi.y) - lo.y + 1;
    const int64_t sizeZ = int64_t(hi.z) - lo.z + 1;

    // 格子が登録数に比べて広すぎる(遠くに1体だけ離れている等)と、数える表の初期化の方が重くなり、
    // メモリも際限なく増える。そのときは比較ソートに任せる。先に各軸を見るのは積の桁あふれを避けるため
    constexpr int64_t kMinCellLimit = 4096;
    const int64_t cellLimit         = (std::max)(kMinCellLimit, int64_t(entries_.size()) * 16);
    if (sizeX <= cellLimit && sizeY <= cellLimit && sizeX * sizeY <= cellLimit && sizeZ <= cellLimit && sizeX * sizeY * sizeZ <= cellLimit) {
        const auto toIndex = [&](const CellKey& _cell) {
            return static_cast<size_t>((int64_t(_cell.x - lo.x) * sizeY + (_cell.y - lo.y)) * sizeZ + (_cell.z - lo.z));
        };
        cellOffsets_.assign(static_cast<size_t>(sizeX * sizeY * sizeZ) + 1, 0);
        for (const CellEntry& entry : entries_) {
            ++cellOffsets_[toIndex(entry.cell) + 1];
        }
        for (size_t i = 1; i < cellOffsets_.size(); ++i) {
            cellOffsets_[i] += cellOffsets_[i - 1];
        }
        sortBuffer_.resize(entries_.size());
        for (const CellEntry& entry : entries_) {
            sortBuffer_[cellOffsets_[toIndex(entry.cell)]++] = entry;
        }
        entries_.swap(sortBuffer_);
        return;
    }

    // 登録順まで比較に入れるのは、std::sort が不安定でも結果の並びを毎回同じにするため
    std::sort(entries_.begin(), entries_.end(), [](const CellEntry& _l, const CellEntry& _r) {
        if (_l.cell.x != _r.cell.x) {
            return _l.cell.x < _r.cell.x;
        }
        if (_l.cell.y != _r.cell.y) {
            return _l.cell.y < _r.cell.y;
        }
        if (_l.cell.z != _r.cell.z) {
            return _l.cell.z < _r.cell.z;
        }
        return _l.item < _r.item;
    });
}

/// <summary>
/// 衝突している可能性のあるエンティティのペアを登録順の添字で列挙する(ブロードフェーズ)。
/// </summary>
/// <remarks>
/// 全エンティティを総当たりするとO(n^2)になるため、同じセルに入っているもの同士だけを
/// 候補として返す。ここで返るのはあくまで「近くにある」ペアであり、
/// 実際に接触しているかは呼び出し側の詳細判定(ナローフェーズ)で確かめる必要がある。
/// </remarks>
void SpatialHash::GetAllPairsIndexed(std::vector<std::pair<uint32_t, uint32_t>>& _outPairs) {
    _outPairs.clear();
    SortEntries();

    // 同じセルの連続区間 [begin, end) ごとに総当たりする
    const size_t total = entries_.size();
    size_t begin       = 0;
    while (begin < total) {
        const CellKey cell = entries_[begin].cell;
        size_t end         = begin + 1;
        while (end < total && entries_[end].cell == cell) {
            ++end;
        }

        for (size_t i = begin; i < end; ++i) {
            const Item& a = items_[entries_[i].item];
            for (size_t j = i + 1; j < end; ++j) {
                const Item& b = items_[entries_[j].item];

                // 重複排除は集合(std::set)ではなく「代表セル」で行う。
                // 2体が共有するセルは、両者のセル範囲の交差(箱)になり、その最小隅のセルが必ず1つだけ
                // 存在する。このセルのときだけ出力すれば、同じペアが別のセルで見つかっても捨てられ、
                // ペアごとのノード確保も比較も要らない
                if (cell.x != (std::max)(a.minCell.x, b.minCell.x) || cell.y != (std::max)(a.minCell.y, b.minCell.y) || cell.z != (std::max)(a.minCell.z, b.minCell.z)) {
                    continue;
                }
                // 区間内は登録順に並んでいるので first < second が保証される
                _outPairs.emplace_back(entries_[i].item, entries_[j].item);
            }
        }
        begin = end;
    }
}

/// <summary>
/// 衝突候補ペアを EntityHandle で取得する(テストや外部利用向け。毎フレームの本線は GetAllPairsIndexed)
/// </summary>
void SpatialHash::GetAllPairs(std::vector<std::pair<EntityHandle, EntityHandle>>& _outPairs) {
    std::vector<std::pair<uint32_t, uint32_t>> indexed;
    GetAllPairsIndexed(indexed);

    _outPairs.clear();
    _outPairs.reserve(indexed.size());
    for (const auto& [a, b] : indexed) {
        _outPairs.emplace_back(items_[a].handle, items_[b].handle);
    }
}

/// <summary>
/// ワールド座標を、それが属するセルの整数インデックスに変換する。
/// </summary>
/// <remarks>
/// キャストではなくstd::floorを使うのが要点。intへのキャストは0方向への切り捨てになるため、
/// -0.5も0.5も同じセル0に落ちてしまい、原点をまたぐセルだけが2倍の幅を持つことになる。
/// floorなら負の側も正しく下方向に丸められ、全セルが等幅になる。
/// 除算ではなく逆数の乗算にしているのは、毎フレーム大量に呼ばれるため。
/// </remarks>
CellKey SpatialHash::PositionToCell(const Vec3f& _position) const {
    return CellKey{
        static_cast<int32_t>(std::floor(_position[X] * inverseCellSize_)),
        static_cast<int32_t>(std::floor(_position[Y] * inverseCellSize_)),
        static_cast<int32_t>(std::floor(_position[Z] * inverseCellSize_))};
}

/// <summary>
/// AABBの最小点・最大点それぞれが属するセルを求め、AABBがカバーするセル範囲とする
/// </summary>
void SpatialHash::GetCellRange(const Bounds::AABB& _aabb, CellKey& _min, CellKey& _max) const {
    Vec3f minPos = _aabb.Min();
    Vec3f maxPos = _aabb.Max();

    _min = PositionToCell(minPos);
    _max = PositionToCell(maxPos);
}

} // namespace OriGine
