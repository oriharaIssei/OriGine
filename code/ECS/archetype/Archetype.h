#pragma once

/// stl
#include <array>
#include <cassert>
#include <cstdint>
#include <span>
#include <type_traits>
#include <vector>
#include <unordered_map>
#include <utility>

/// engine
// ecs
#include "../component/ComponentTypeId.h"
#include "../component/ComponentInfo.h"
#include "../component/ComponentRegistry.h"
#include "../chunk/Chunk.h"
#include "../chunk/ChunkAllocator.h"
#include "../entity/Entity.h"
#include "../entity/EntityRecord.h"

/// util
#include <CombineArrayView.h>
#include "logger/Logger.h"

namespace OriGine{

	/// <summary>
	/// Archetype::RemoveEntity の戻り値。 Swap後のEntityを新しい格納場所にあわせて更新するためのもの
	/// </summary>
	struct MovedEntityInfo{
		bool succeeded = false; // false なら引数不正で何も変更していない(呼び出し側は Record を触ってはいけない)
		bool hasMoved = false;
		EntityId movedEntityId;
		Chunk* newChunk = nullptr;
		uint32_t newIndex = 0;
	};

	/// <summary>
	/// Archetype::MoveEntityFrom の戻り値
	/// </summary>
	struct EntityMoveResult{
		bool succeeded = false; // false なら移動元・移動先とも何も変更していない
		EntityRecord record; // 移動先での新しい位置
		MovedEntityInfo srcMoved; // 移動元で穴埋めのために動いた Entity(呼び出し側が Record を更新する)
	};

	/// <summary>
	/// ECS のArchetype 
	/// </summary>
	struct Archetype{
	public:
		Archetype(ChunkAllocator* _allocator)
			: chunkAllocator_(_allocator),chunkCapacity_(0),entityArrayOffset_(0){}

		/// <summary>
		/// 生存している全要素を破棄し、Chunkを Allocator に返却する。
		/// </summary>
		~Archetype();

		// Chunk を所有しているので、コピーすると同じ Chunk を2回 Allocator に返却してしまう。
		// ムーブも、使い道が無い(unique_ptr で保持される)ため作らない。
		Archetype(const Archetype&) = delete;
		Archetype& operator=(const Archetype&) = delete;
		Archetype(Archetype&&) = delete;
		Archetype& operator=(Archetype&&) = delete;

		/// <summary>
		/// Layoutの計算
		/// </summary>
		/// <param name="_componentInfos"></param>
		/// <returns>成功すれば true。失敗時は chunkCapacity_ == 0 のまま(AddEntity が全て失敗する)</returns>
		bool CalculateLayout(const std::vector<ComponentInfo>& _componentInfos);
		/// <summary>
		/// Entityを追加
		/// </summary>
		/// <typeparam name="...ComponentTypes"></typeparam>
		/// <param name="_entityId"></param>
		/// <param name="..._components">この Archetype が持つ型の初期値。渡さなかった型は既定構築される</param>
		/// <returns>失敗時は全 null の無効な EntityRecord</returns>
		template <typename... ComponentTypes>
		EntityRecord AddEntity(EntityId _entityId,ComponentTypes&& ... _components);
		/// <summary>
		/// Entityの削除
		/// </summary>
		/// <param name="_targetChunk"></param>
		/// <param name="_targetIndex"></param>
		/// <returns>引数不正で何もしなかった場合は succeeded == false</returns>
		MovedEntityInfo RemoveEntity(Chunk* _targetChunk,uint32_t _targetIndex);

		/// <summary>
		/// 型を消去したまま、_src の (_srcChunk,_srcIndex) の Entity を自分へ移す(コンポーネントの追加・削除用)。
		/// 共通する型は move_ + 移動元の destruct_、自分にしか無い型は construct_、_src にしか無い型は destruct_ する。
		/// 移動元の枠は中身が破棄済みになるので、RemoveEntity ではなく RemoveVacatedSlot で詰める(二重破棄の回避)。
		/// </summary>
		/// <param name="_src">移動元(this と別であること)</param>
		/// <param name="_entityId">移動する Entity の ID</param>
		/// <param name="_deferredTypeId">構築せず空けておく型(自分にだけある型)。呼び出し側が戻り値の位置へ placement new する。
		/// 無ければ kMaxComponentTypes を渡す。_src が持つ型は指定できない</param>
		/// <remarks>
		/// 例外安全: move_/destruct_ は noexcept だが construct_ は投げうる。途中で例外が出た場合の状態は未定義。
		/// 投げうる構築(既定構築・値構築)は、可能な限り最後に回している。
		/// </remarks>
		EntityMoveResult MoveEntityFrom(Archetype& _src,Chunk* _srcChunk,uint32_t _srcIndex,EntityId _entityId,ComponentTypeId _deferredTypeId = kMaxComponentTypes);

		/// <summary>
		/// ComponentTypeのデータ全てを取得
		/// </summary>
		/// <typeparam name="ComponentType"></typeparam>
		/// <param name="id"></param>
		/// <returns>複数のChunkから取得したComponentTypeを結合したView</returns>
		template <typename ComponentType>
		CombinedArrayView<ComponentType> GetComponentDataList();

		/// <summary>
		/// ComponentTypeを一つ取得
		/// </summary>
		/// <typeparam name="ComponentType"></typeparam>
		/// <param name="chunk"></param>
		/// <param name="index"></param>
		/// <returns></returns>
		template <typename ComponentType>
		ComponentType* GetComponentData(const EntityRecord& _record);

		/// <summary>
		/// 型を消去したまま、Entity の位置から型IDで指定した Component の先頭アドレスを取得する(型名指定の経路・JSON 用)。
		/// 持たない型の問い合わせは通常の使い方(型を持つか調べる用途)なので、ログは出さない。
		/// </summary>
		/// <returns>持たない型・不正な Record なら nullptr</returns>
		void* GetComponentRaw(const EntityRecord& _record,ComponentTypeId _typeId);

		/// <summary>
		/// Chunk 内の EntityId 配列(先頭 entityCount_ 個が有効)。Chunk を走査して Component と EntityId を対応付ける用
		/// </summary>
		std::span<const EntityId> GetEntityIds(const Chunk* _chunk) const{
			return std::span<const EntityId>(reinterpret_cast<const EntityId*>(_chunk->buffer_ + entityArrayOffset_),_chunk->entityCount_);
		}

	private:
		/// <summary>
		/// 空きのあるChunkを取得する。 全てのチャンクに空きがない場合は新しいChunkを追加し返す
		/// </summary>
		/// <param name="outChunk">空きのあるChunk</param>
		Chunk* GetOrCreateAvailableChunk();

		/// <summary>
		/// 引数の枠が有効か検査する(ログ付き)
		/// </summary>
		bool IsValidSlot(const char* _caller,Chunk* _chunk,uint32_t _index) const;

		/// <summary>
		/// 枠を取り除き、末尾の Entity で穴埋めする(swap-and-pop)。空になった末尾 Chunk は返却する。
		/// 穴の中身は呼び出し側が既に破棄/移動済みなので、穴自体には destruct_ を呼ばない。
		/// 末尾の move_ 先は穴(未構築扱い)で、その後の末尾は destruct_ する。
		/// </summary>
		MovedEntityInfo RemoveVacatedSlot(Chunk* _chunk,uint32_t _index){ return RemoveSlot(_chunk,_index,false); }

		/// <param name="_destructTarget">true なら穴の中身を先に destruct_ する(RemoveEntity)。false なら破棄済み(RemoveVacatedSlot)</param>
		MovedEntityInfo RemoveSlot(Chunk* _chunk,uint32_t _index,bool _destructTarget);

	public:
		ComponentMask componentMask_ = {};// どのコンポーネントが含まれているかを表すビットマスク(Archetype 検索用。CalculateLayout が設定する)

		ChunkAllocator* chunkAllocator_ = nullptr; // このArchetypeがChunkを借りるためのAllocator

		uint32_t chunkCapacity_ = 0; // 1つのChunkに格納できるEntityの最大数
		size_t entityArrayOffset_ = 0; // EntityID配列の開始バイト位置

		// EntityのデータはChunkの先頭からEntityID配列があり、その後に各Componentのデータが続く
		// なのでComponentOffsetの無効値として 0 を使用する
		std::array<uint16_t,kMaxComponentTypes> componentOffsets_ = {}; // 各コンポーネントのデータがChunk内でどの位置に格納されているかを表すオフセット

		std::vector<Chunk*> chunks_; // このArchetypeに属するChunkのリスト
		std::vector<ComponentInfo> componentInfos_; // このArchetypeに属するコンポーネントの情報
	};

	template<typename ...ComponentTypes>
	inline EntityRecord Archetype::AddEntity(EntityId _entityId,ComponentTypes && ..._components){
		if(chunkCapacity_ == 0){
			LOG_ERROR("Archetype::AddEntity: layout is not calculated (chunkCapacity_ == 0).");
			return EntityRecord{};
		}

		// 先に全ての型を検査する。Chunk 確保や構築の途中で失敗すると、構築済みの分の後始末が要るため。
		// 同じ型が2回渡された場合も、2回構築して1回しか破棄されなくなるので弾く。
		ComponentMask provided;
		bool valid = true;
		auto check = [&](ComponentTypeId _id){
			if(_id >= kMaxComponentTypes || componentOffsets_[_id] == 0 || provided.test(_id)){
				valid = false;
				return;
			}
			provided.set(_id);
		};
		(check(GetComponentTypeId<std::remove_cvref_t<ComponentTypes>>()),...);
		if(!valid){
			LOG_ERROR("Archetype::AddEntity: a component type is not in this Archetype, or was passed twice.");
			return EntityRecord{};
		}

		Chunk* chunk = GetOrCreateAvailableChunk();
		if(!chunk){
			return EntityRecord{};
		}

		// EntityId もコンポーネントも、同じ index(= 現在の entityCount_)に置く
		const uint32_t index = chunk->entityCount_;
		reinterpret_cast<EntityId*>(chunk->buffer_ + entityArrayOffset_)[index] = _entityId;

		// 各型に「自分の引数1つ」だけを渡す。パック全体を再展開すると、型の数だけ全引数が構築されてしまう
		auto place = [&]<typename T>(T&& _value){
			using U = std::remove_cvref_t<T>;
			void* dst = chunk->buffer_ + componentOffsets_[GetComponentTypeId<U>()] + sizeof(U) * index;
			new(dst) U(std::forward<T>(_value));
		};
		(place(std::forward<ComponentTypes>(_components)),...);

		// 引数で渡されなかった型は既定構築し、未構築領域を残さない
		for(const auto& info : componentInfos_){
			if(!provided.test(info.typeId_)){
				info.construct_(chunk->buffer_ + componentOffsets_[info.typeId_] + info.size_ * index);
			}
		}

		chunk->entityCount_++;
		return EntityRecord{this,chunk,index};
	}
	template<typename ComponentType>
	inline CombinedArrayView<ComponentType> Archetype::GetComponentDataList(){
		using U = std::remove_cvref_t<ComponentType>;
		ComponentTypeId id = GetComponentTypeId<U>();

		// 持っているかはオフセット表で判定する(0 = 持っていない)
		if(id >= kMaxComponentTypes || componentOffsets_[id] == 0){
			return CombinedArrayView<ComponentType>();
		}

		CombinedArrayView<ComponentType> result;
		for(auto* chunk : chunks_){
			// ComponentTypeのデータが格納されている位置を計算し、spanとして取得
			std::span<ComponentType> componentSpan(reinterpret_cast<ComponentType*>(chunk->buffer_ + componentOffsets_[id]),chunk->entityCount_);
			result.add(componentSpan);
		}
		return result;
	}
	template<typename ComponentType>
	inline ComponentType* Archetype::GetComponentData(const EntityRecord& _record){
		if(this != _record.archetype_){
			LOG_ERROR("Invalid EntityRecord: archetype mismatch.");
			return nullptr;
		}
		if(!_record.chunk_){
			LOG_ERROR("Invalid EntityRecord: chunk is null.");
			return nullptr;
		}
		if(_record.indexInChunk_ >= _record.chunk_->entityCount_){
			LOG_ERROR("Invalid EntityRecord: index is out of bounds.");
			return nullptr;
		}

		// 持っているかはオフセット表で判定する(0 = 持っていない)
		ComponentTypeId id = GetComponentTypeId<std::remove_cvref_t<ComponentType>>();
		if(id >= kMaxComponentTypes || componentOffsets_[id] == 0){
			LOG_ERROR("ComponentType not found in this Archetype.");
			return nullptr;
		}

		ComponentType* componentArray = reinterpret_cast<ComponentType*>(_record.chunk_->buffer_ + componentOffsets_[id]);
		return componentArray + _record.indexInChunk_;
	}

}