#pragma once

/// stl
#include <cstdint>

namespace OriGine{
	struct Archetype;
	struct Chunk;

	/// <summary>
	/// EntityがどのArchetypeのどのChunkに格納されているかを表す構造体
	/// </summary>
	struct EntityRecord{
		Archetype* archetype_ = nullptr; // このEntityが属するArchetype
		Chunk* chunk_ = nullptr; // このEntityが属するChunk
		uint32_t indexInChunk_ = 0; // このEntityが属するChunk内のインデックス
	};
}