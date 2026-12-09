#include "ChunkAllocator.h"

#include "logger/Logger.h"

OriGine::ChunkAllocator::ChunkAllocator(size_t _maxChunks){
    // sizeof(Chunk) × _maxChunks(既定1024個で約64MB)の連続したメモリを一発で確保する。
    // 値初期化(ゼロ埋め)すると起動時に64MBを書き込んでしまうため、確保だけ行う。
    // 内容は Allocate() が entityCount_ を0にした時点以外は誰も読まない(コンポーネントは placement new されてから読まれる)。
    memoryPool_ = std::make_unique_for_overwrite<Chunk[]>(_maxChunks);
    freeChunks_.reserve(_maxChunks);
    for(size_t i = 0; i < _maxChunks; ++i){
        freeChunks_.push_back(&memoryPool_[i]);
    }
}

OriGine::Chunk* OriGine::ChunkAllocator::Allocate(){
    if(freeChunks_.empty()){
        LOG_ERROR("ChunkAllocator::Allocate: out of chunks.");
        return nullptr;
    }
    Chunk* chunk = freeChunks_.back();
    freeChunks_.pop_back();
    chunk->entityCount_ = 0;
    return chunk;
}

void OriGine::ChunkAllocator::Deallocate(Chunk* _chunk){
    // O(1)・delete一切なし
    freeChunks_.push_back(_chunk);
}