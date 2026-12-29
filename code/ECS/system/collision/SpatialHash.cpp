#include "SpatialHash.h"

#include "job/JobSystem.h"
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
    handles_.clear();
    built_ = false;
}

/// <summary>
/// エンティティを1件登録する。またぐセルへの展開は Build でまとめて行う
/// </summary>
void SpatialHash::Insert(const EntityHandle& _entity, const Bounds::AABB& _aabb) {
    items_.emplace_back();
    handles_.push_back(_entity);
    SetItem(static_cast<uint32_t>(items_.size() - 1), _aabb);
    built_ = false;
}

void SpatialHash::Resize(uint32_t _count) {
    items_.resize(_count);
    built_ = false;
}

/// <summary>
/// 登録をセル順(x,y,z) → 登録順に並べた entries_ と、セルごとの先頭 cellBegins_ を作る。
/// セルの番号は小さな整数に詰められるので、比較で並べ替えるよりセルごとの件数を数えて置く方が速い。
/// </summary>
/// <remarks>
/// 登録を連続したブロックに分け、ブロックごとに数えて、ブロックごとの置き場所を決めてから同時に書く。
/// 置き場所は「セル → ブロック → 登録順」の順に割り当てるので、ブロック数(スレッド数)によらず同じ並びになる。
///
/// AABBがカバーする全てのセルに登録するのは、1つのセルにだけ入れると、セルの境界をまたぐオブジェクトが
/// 隣のセルから見えなくなり衝突を取りこぼすため(代償として同じペアが複数のセルで見つかるので、ForEachPair で除く)
/// </remarks>
void SpatialHash::Build() {
    if (built_) {
        return;
    }
    PROFILE_SCOPE("Collision.Sort");
    built_ = true;
    cellBegins_.clear();
    if (items_.empty()) {
        entries_.clear();
        return;
    }

    JobSystem* jobs = JobSystem::GetInstance();
    // これより少ないと、分けて数える手間の方が大きい
    constexpr size_t kParallelItems = 1024;
    uint32_t blockCount             = items_.size() < kParallelItems ? 1 : jobs->GetThreadCount();

    // _fn(item の添字, セル) をブロック _block の全登録・全セルに呼ぶ
    const auto forEachCell = [&](uint32_t _block, auto&& _fn) {
        const size_t end = items_.size() * (_block + 1) / blockCount;
        for (size_t i = items_.size() * _block / blockCount; i < end; ++i) {
            const Item& item = items_[i];
            for (int32_t x = item.minCell.x; x <= item.maxCell.x; ++x) {
                for (int32_t y = item.minCell.y; y <= item.maxCell.y; ++y) {
                    for (int32_t z = item.minCell.z; z <= item.maxCell.z; ++z) {
                        _fn(static_cast<uint32_t>(i), CellKey{x, y, z});
                    }
                }
            }
        }
    };

    // 登録のある範囲と件数
    blocks_.resize(blockCount);
    jobs->ParallelFor(blockCount, 1, [&](uint32_t _begin, uint32_t _end, uint32_t) {
        for (uint32_t block = _begin; block < _end; ++block) {
            const size_t first = items_.size() * block / blockCount;
            const size_t last  = items_.size() * (block + 1) / blockCount;
            // 隣のブロックと同じキャッシュラインに書き続けないよう、手元で集計してから置く
            BlockRange range{items_[first].minCell, items_[first].maxCell, 0};
            for (size_t i = first; i < last; ++i) {
                const Item& item = items_[i];
                range.lo         = {(std::min)(range.lo.x, item.minCell.x), (std::min)(range.lo.y, item.minCell.y), (std::min)(range.lo.z, item.minCell.z)};
                range.hi         = {(std::max)(range.hi.x, item.maxCell.x), (std::max)(range.hi.y, item.maxCell.y), (std::max)(range.hi.z, item.maxCell.z)};
                range.entryCount += size_t(int64_t(item.maxCell.x) - item.minCell.x + 1) * size_t(int64_t(item.maxCell.y) - item.minCell.y + 1) * size_t(int64_t(item.maxCell.z) - item.minCell.z + 1);
            }
            blocks_[block] = range;
        }
    });
    CellKey lo   = blocks_[0].lo;
    CellKey hi   = blocks_[0].hi;
    size_t total = 0;
    for (const BlockRange& block : blocks_) {
        lo = {(std::min)(lo.x, block.lo.x), (std::min)(lo.y, block.lo.y), (std::min)(lo.z, block.lo.z)};
        hi = {(std::max)(hi.x, block.hi.x), (std::max)(hi.y, block.hi.y), (std::max)(hi.z, block.hi.z)};
        total += block.entryCount;
    }
    entries_.resize(total);

    const int64_t sizeX = int64_t(hi.x) - lo.x + 1;
    const int64_t sizeY = int64_t(hi.y) - lo.y + 1;
    const int64_t sizeZ = int64_t(hi.z) - lo.z + 1;

    // 格子が登録数に比べて広すぎる(遠くに1体だけ離れている等)と、数える表の初期化の方が重くなり、
    // メモリも際限なく増える。そのときは比較ソートに任せる。先に各軸を見るのは積の桁あふれを避けるため
    constexpr int64_t kMinCellLimit = 4096;
    const int64_t cellLimit         = (std::max)(kMinCellLimit, int64_t(total) * 16);
    if (sizeX <= cellLimit && sizeY <= cellLimit && sizeX * sizeY <= cellLimit && sizeZ <= cellLimit && sizeX * sizeY * sizeZ <= cellLimit) {
        const size_t cellCount = static_cast<size_t>(sizeX * sizeY * sizeZ);
        if (cellCount > total) {
            blockCount = 1; // 表はブロックの数だけ要る。ほとんど空の表を何枚も作ると、数えるより初期化が重くなる
        }
        const auto toIndex = [&](const CellKey& _cell) {
            return static_cast<size_t>((int64_t(_cell.x - lo.x) * sizeY + (_cell.y - lo.y)) * sizeZ + (_cell.z - lo.z));
        };
        cellOffsets_.assign(cellCount * blockCount, 0);
        jobs->ParallelFor(blockCount, 1, [&](uint32_t _begin, uint32_t _end, uint32_t) {
            for (uint32_t block = _begin; block < _end; ++block) {
                uint32_t* counts = cellOffsets_.data() + cellCount * block;
                forEachCell(block, [&](uint32_t, const CellKey& _cell) { ++counts[toIndex(_cell)]; });
            }
        });
        // 件数を置き場所の先頭に置き換える
        uint32_t running = 0;
        for (size_t cell = 0; cell < cellCount; ++cell) {
            const uint32_t begin = running;
            for (uint32_t block = 0; block < blockCount; ++block) {
                running += std::exchange(cellOffsets_[cellCount * block + cell], running);
            }
            if (running != begin) {
                cellBegins_.push_back(begin);
            }
        }
        jobs->ParallelFor(blockCount, 1, [&](uint32_t _begin, uint32_t _end, uint32_t) {
            for (uint32_t block = _begin; block < _end; ++block) {
                uint32_t* offsets = cellOffsets_.data() + cellCount * block;
                forEachCell(block, [&](uint32_t _item, const CellKey& _cell) { entries_[offsets[toIndex(_cell)]++] = CellEntry{_cell, _item}; });
            }
        });
        cellBegins_.push_back(running);
        return;
    }

    blockCount  = 1;
    size_t head = 0;
    forEachCell(0, [&](uint32_t _item, const CellKey& _cell) { entries_[head++] = CellEntry{_cell, _item}; });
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
    for (size_t i = 0; i < entries_.size(); ++i) {
        if (i == 0 || !(entries_[i].cell == entries_[i - 1].cell)) {
            cellBegins_.push_back(static_cast<uint32_t>(i));
        }
    }
    cellBegins_.push_back(static_cast<uint32_t>(entries_.size()));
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
    Build();
    ForEachPair(0, GetCellCount(), [&](uint32_t _a, uint32_t _b) { _outPairs.emplace_back(_a, _b); });
}

/// <summary>
/// 衝突候補ペアを EntityHandle で取得する(テストや外部利用向け。毎フレームの本線は Build + ForEachPair)
/// </summary>
void SpatialHash::GetAllPairs(std::vector<std::pair<EntityHandle, EntityHandle>>& _outPairs) {
    std::vector<std::pair<uint32_t, uint32_t>> indexed;
    GetAllPairsIndexed(indexed);

    _outPairs.clear();
    _outPairs.reserve(indexed.size());
    for (const auto& [a, b] : indexed) {
        _outPairs.emplace_back(handles_[a], handles_[b]);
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
