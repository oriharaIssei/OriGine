#pragma once

/// stl
#include <memory>
#include <vector>

/// engine
#include "Chunk.h"

namespace OriGine {

/// <summary>
/// ArchetypeにChunkを貸し出す。 Chunkの生成、破棄の管理
/// </summary>
    class ChunkAllocator{
    private:
        // Allocator自身が全Chunkのメモリを「一括で」所有する（既定1024個分 = sizeof(Chunk) × 1024 ≒ 64MB）
        std::unique_ptr<Chunk[]> memoryPool_;
        // 空いているChunkへの生ポインターのリスト（フリーリスト）
        std::vector<Chunk*> freeChunks_;

    public:
        ChunkAllocator(size_t _maxChunks = 1024);

		~ChunkAllocator() = default;

        /// <summary>
        /// Chunkを貸し出し(entityCount_ は0に初期化される)
        /// </summary>
        /// <returns>空きが尽きていれば nullptr</returns>
        Chunk* Allocate();
        
        /// <summary>
        /// Archetypeから返却してもらう
        /// </summary>
        /// <param name="_chunk"></param>
        void Deallocate(Chunk* _chunk);

    };

}