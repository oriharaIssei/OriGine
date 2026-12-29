#pragma once

///stl
#include <cstdint>
#include <cstddef>

namespace OriGine{
	constexpr size_t kChunkAlignment = 64;
	constexpr size_t kChunkSize = 64 * 1024; // 64KB

	/// <summary>
	/// ECSのChunk
	/// </summary>
	struct alignas(kChunkAlignment) Chunk{
		uint32_t entityCount_; // このChunkに格納されているEntityの数
		uint32_t padding_[15]; // 64byte境界に揃えるためのパディング
		std::byte buffer_[kChunkSize]; // このChunkに格納されているコンポーネントの生メモリ領域
	};
}
