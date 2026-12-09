#pragma once

#include "ComponentRegistry.h"
#include "IComponent.h"
#include "../chunk/ChunkAllocator.h"

/// profiler
#include "profiler/CallCounter.h"

/// stl
#include <span>
#include <vector>
#include <memory>
#include <string>
#include <unordered_map>

#include <cstdint>

/// engine
// ECS
#include "../archetype/Archetype.h"
#include "../entity/EntityRepository.h"
#include "../component/ComponentInfoRegistry.h"
#include "../component/ComponentRegistry.h"

namespace OriGine {

	/// <summary>
	/// 旧 GetComponents(vector 返し)の for ループを、ループ本体を変えずに移行するための橋。
	/// 1 Entity につき同じ型は1個なので、取得した単一のポインタを「0 または 1 要素の span」として見せる。
	/// 戻り値は _p が指す Component を指すだけなので、同じ Entity への Add/RemoveComponent の後は使えない。
	/// </summary>
	template <typename T>
	inline std::span<T> ToComponentSpan(T* _p){
		return _p ? std::span<T>(_p,1) : std::span<T>();
	}

	/// <summary>
	/// Component Repository
	/// ComponentRepositoryは実際にシーンで使用されるコンポーネントの実体を保持する.
	/// </summary>
	class ComponentRepository final{
	public:
		/// <param name="_chunkAllocator">Archetype が Chunk を借りる Allocator(Engine が持つものを全 Scene で共有する)</param>
		explicit ComponentRepository(ChunkAllocator* _chunkAllocator);
		~ComponentRepository();

		/// <summary>
		/// アーキタイプを登録
		/// </summary>
		/// <typeparam name="...ComponentTypes"></typeparam>
		/// <param name="_name"></param>
		template <IsComponent... ComponentTypes>
		void RegisterArchetype(const std::string& _name);

		/// <summary>
		/// アーキタイプをリセット
		/// </summary>
		void ResetArchetypes();

		/// <summary>
		/// 名前から Archetype を取得する
		/// </summary>
		/// <returns>未登録なら nullptr</returns>
		Archetype* GetArchetype(const std::string& _name);

		/// <summary>
		/// 型の集合から Archetype を取得する
		/// </summary>
		/// <returns>未登録なら nullptr</returns>
		Archetype* GetArchetype(const ComponentMask& _mask);

		/// <summary>
		/// Entity を Archetype に追加し、EntityRepository の EntityRecord を更新する。
		/// Archetype::AddEntity と Record 更新を必ずこの1か所で行い、更新漏れ(Record が古い位置を指す)を防ぐ。
		/// </summary>
		/// <param name="_entityRepository">Record 表を持つ EntityRepository</param>
		/// <param name="_entityId">追加する Entity の ID(EntityRepository 内のインデックス)</param>
		/// <param name="_archetype">追加先</param>
		/// <param name="..._components">Archetype が持つ型の初期値(渡さなかった型は既定構築)</param>
		/// <returns>成功すれば true。既に Archetype に入っている Entity、範囲外の ID も失敗</returns>
		template <typename... ComponentTypes>
		bool AddEntityToArchetype(EntityRepository& _entityRepository,EntityId _entityId,Archetype* _archetype,ComponentTypes&&... _components);

		/// <summary>
		/// Entity を、所属する Archetype から削除する。
		/// 削除した Entity の Record を無効化し、穴埋めで動いた末尾 Entity の Record を新しい位置に書き換える。
		/// </summary>
		/// <returns>成功すれば true</returns>
		bool RemoveEntityFromArchetype(EntityRepository& _entityRepository,EntityId _entityId);

		/// <summary>
		/// Entity にコンポーネントを1つ足す。現在の型の集合に T を足した Archetype へ移す(無ければ作る)。
		/// どの Archetype にも入っていない Entity は「T だけの Archetype」へ入る。
		/// </summary>
		/// <param name="_value">T の初期値</param>
		/// <returns>既に T を持つ場合、移動先の作成・確保に失敗した場合は false(状態は変わらない)</returns>
		/// <remarks>値のコピー/ムーブ構築が例外を投げた場合の状態は未定義</remarks>
		template <typename T>
		bool AddComponentToEntity(EntityRepository& _entityRepository,EntityId _entityId,T&& _value);

		/// <summary>
		/// Entity からコンポーネントを1つ外す。外す前に finalize_ を呼ぶ。最後の1つを外した場合は Archetype から外し Record を無効化する。
		/// </summary>
		/// <returns>T を持たない場合、移動先の作成・確保に失敗した場合は false(状態は変わらない)</returns>
		template <typename T>
		bool RemoveComponentFromEntity(EntityRepository& _entityRepository,EntityId _entityId);

		/// <summary>
		/// Entity の Component を型付きで取得する。持たない型(Archetype が型を含まない、Archetype に入っていない)は
		/// mask の判定だけで静かに nullptr を返す(ログなし)。CollisionCheckSystem のように、持たない型を毎フレーム問い合わせる呼び出しがあるため。
		/// </summary>
		template <IsComponent T>
		T* GetComponent(EntityRepository& _entityRepository,const EntityHandle& _handle);

		/// <summary>世代付き参照版。ハッシュ引きなしに records_[index] を直接引く。古い参照・無効な参照・持たない型は静かに nullptr</summary>
		template <IsComponent T>
		T* GetComponent(EntityRepository& _entityRepository,EntityRef _ref);

		/// <summary>型名ではなく型IDで引く版。JSON 保存・エディタなど型を知らない経路用。持たない場合は nullptr</summary>
		void* GetComponentRaw(EntityRepository& _entityRepository,const EntityHandle& _handle,ComponentTypeId _typeId);

		/// <summary>Entity が型 T を持つか(ログなし)</summary>
		template <IsComponent T>
		bool HasComponent(EntityRepository& _entityRepository,const EntityHandle& _handle);

		/// <summary>
		/// 型IDで指定した Component を既定構築して足す(型名指定の AddComponent・エディタ用。T の値を渡せない経路)。
		/// 現在の型の集合に足した Archetype へ移す(無ければ作る)。Initialize は呼ばない(呼び出し側が initialize_ を呼ぶ)。
		/// </summary>
		/// <returns>既に持つ・型が未登録・確保失敗なら false(状態は変わらない)</returns>
		bool AddComponentToEntityById(EntityRepository& _entityRepository,EntityId _entityId,ComponentTypeId _typeId);

		/// <summary>
		/// 型IDで指定した Component を外す。外す前に finalize_ を呼ぶ。最後の1つなら Archetype から外す。
		/// </summary>
		bool RemoveComponentFromEntityById(EntityRepository& _entityRepository,EntityId _entityId,ComponentTypeId _typeId);

		/// <summary>
		/// 全 Entity の全 Component に finalize_ を呼ぶ(Scene の終了時用)。
		/// Archetype 内部の destruct_ は Finalize を呼ばないので、Archetype を捨てる前に1回だけこれを呼ぶ。
		/// </summary>
		void FinalizeAllComponents();

		/// <summary>
		/// mask の全ての型を持つ Archetype それぞれに _fn(Archetype&) を呼ぶ(全体走査用。ヒープ確保なし)。
		/// _fn の中で Component の追加・削除(= Archetype 間の移動)をしてはいけない。Chunk が動いて走査が壊れる。
		/// </summary>
		template <typename Fn>
		void ForEachArchetype(const ComponentMask& _mask,Fn&& _fn);

		/// <summary>
		/// 型 T を持つ全 Entity の (EntityHandle, T&) を走査する。_fn(const EntityHandle&, T&)。
		/// _fn の中で Component の追加・削除をしてはいけない(ForEachArchetype と同じ理由)。
		/// </summary>
		template <IsComponent T,typename Fn>
		void ForEachComponent(const EntityRepository& _entityRepository,Fn&& _fn);

		/// <summary>
		/// 型 T を持つ Entity が1つでもあるか(描画スキップ判定用。走査せず、最初に見つかった時点で返す)。
		/// </summary>
		template <IsComponent T>
		bool HasAnyComponent() const;

		/// <summary>全 Archetype(列挙・統計用)</summary>
		const std::vector<std::unique_ptr<Archetype>>& GetArchetypes() const{ return archetypes_; }

		/// <summary>
		/// 型の集合に対応する Archetype を取得し、無ければ ComponentInfoRegistry から Layout を作って登録する。
		/// 名前は自動生成。
		/// </summary>
		/// <returns>mask が空、型が未登録、Layout 失敗の場合は nullptr</returns>
		Archetype* GetOrCreateArchetype(const ComponentMask& _mask);

	private:
		/// <summary>Entity の持つ全 Component に finalize_ を呼ぶ</summary>
		static void FinalizeEntityComponents(const EntityRecord& _record);

		/// <summary>MoveEntityFrom の後始末: 移動した Entity と、穴埋めで動いた Entity の Record を更新する</summary>
		void ApplyMove(EntityRepository& _entityRepository,EntityId _entityId,const EntityMoveResult& _result,Chunk* _srcChunk,uint32_t _srcIndex);

		std::vector<std::unique_ptr<Archetype>> archetypes_;
		std::unordered_map<std::string,uint32_t> nameToArchetypeId_;
		std::unordered_map<ComponentMask,uint32_t> maskToArchetypeId_;

		ChunkAllocator* chunkAllocator_ = nullptr; // 借り物(所有は Engine)
	public:
		ChunkAllocator* GetChunkAllocator() const{ return chunkAllocator_; }

	};

	template<IsComponent ...ComponentTypes>
	inline void ComponentRepository::RegisterArchetype(const std::string& _name){
		ComponentMask mask;
		// ComponentTypeIdStorage<T>::id_ の直読みは DLL と EXE で実体が別になるため、必ず GetComponentTypeId 経由で引く
		((mask.set(GetComponentTypeId<std::remove_cvref_t<ComponentTypes>>())),...);

		// 同じマスクのArchetypeが登録済みか確認する
		if(maskToArchetypeId_.find(mask) != maskToArchetypeId_.end()){
			LOG_WARN("Archetype already registered. name: {0}",_name);
			return;
		}
		// 同じ名前のArchetypeが登録済みか確認する
		if(nameToArchetypeId_.find(_name) != nameToArchetypeId_.end()){
			LOG_WARN("Archetype already registered. name: {0}",_name);
			return;
		}

		// Archetypeを作成する
		std::unique_ptr<Archetype> archetype = std::make_unique<Archetype>(chunkAllocator_);
		std::vector<ComponentInfo> componentInfos;
		((componentInfos.push_back(ComponentInfoRegistry::GetComponentInfo<ComponentTypes>())),...);
		if(!archetype->CalculateLayout(componentInfos)){
			LOG_ERROR("Archetype layout failed. name: {0}",_name);
			return;
		}

		// Archetypeを登録する
		uint32_t archetypeId = static_cast<uint32_t>(archetypes_.size());
		archetypes_.push_back(std::move(archetype));
		nameToArchetypeId_[_name] = archetypeId;
		maskToArchetypeId_[mask] = archetypeId;
	}

	template<typename ...ComponentTypes>
	inline bool ComponentRepository::AddEntityToArchetype(EntityRepository& _entityRepository,EntityId _entityId,Archetype* _archetype,ComponentTypes&& ..._components){
		if(!_archetype){
			LOG_ERROR("AddEntityToArchetype: archetype is null.");
			return false;
		}
		EntityRecord* record = _entityRepository.GetRecordRef(_entityId);
		if(!record){
			LOG_ERROR("AddEntityToArchetype: EntityId out of range. id: {0}",_entityId);
			return false;
		}
		if(record->archetype_){
			// 二重に入れると、前の位置のデータが破棄されないまま Record だけ上書きされてしまう
			LOG_ERROR("AddEntityToArchetype: Entity is already stored in an Archetype. id: {0}",_entityId);
			return false;
		}

		EntityRecord added = _archetype->AddEntity(_entityId,std::forward<ComponentTypes>(_components)...);
		if(!added.archetype_){
			return false;
		}
		*record = added;
		return true;
	}

	template<typename T>
	inline bool ComponentRepository::AddComponentToEntity(EntityRepository& _entityRepository,EntityId _entityId,T&& _value){
		using U = std::remove_cvref_t<T>;
		const ComponentTypeId typeId = GetComponentTypeId<U>();
		EntityRecord* record = _entityRepository.GetRecordRef(_entityId);
		if(typeId >= kMaxComponentTypes || !record){
			LOG_ERROR("AddComponentToEntity: invalid type id or EntityId. id: {0}",_entityId);
			return false;
		}

		ComponentMask mask;
		Archetype* src = record->archetype_;
		if(src){
			if(src->componentMask_.test(typeId)){
				LOG_WARN("AddComponentToEntity: Entity already has the component. id: {0}",_entityId);
				return false;
			}
			mask = src->componentMask_;
		}
		mask.set(typeId);
		Archetype* dst = GetOrCreateArchetype(mask);
		if(!dst){
			return false;
		}
		if(!src){
			return AddEntityToArchetype(_entityRepository,_entityId,dst,std::forward<T>(_value));
		}

		Chunk* srcChunk = record->chunk_;
		const uint32_t srcIndex = record->indexInChunk_;
		// T は構築せず空けておき、移動が済んでから最後に値で構築する(二重構築を避ける)
		EntityMoveResult moved = dst->MoveEntityFrom(*src,srcChunk,srcIndex,_entityId,typeId);
		if(!moved.succeeded){
			return false;
		}
		void* slot = moved.record.chunk_->buffer_ + dst->componentOffsets_[typeId] + sizeof(U) * moved.record.indexInChunk_;
		new(slot) U(std::forward<T>(_value));
		ApplyMove(_entityRepository,_entityId,moved,srcChunk,srcIndex);
		return true;
	}

	template<IsComponent T>
	inline T* ComponentRepository::GetComponent(EntityRepository& _entityRepository,const EntityHandle& _handle){
		const EntityRecord* record = _entityRepository.GetRecord(_handle);
		if(!record || !record->archetype_){
			return nullptr;
		}
		const ComponentTypeId typeId = GetComponentTypeId<std::remove_cvref_t<T>>();
		const Archetype* archetype = record->archetype_;
		if(typeId >= kMaxComponentTypes || !archetype->componentMask_.test(typeId)){
			return nullptr;
		}
		return reinterpret_cast<T*>(record->chunk_->buffer_ + archetype->componentOffsets_[typeId]) + record->indexInChunk_;
	}

	template<IsComponent T>
	inline T* ComponentRepository::GetComponent(EntityRepository& _entityRepository,EntityRef _ref){
		const EntityRecord* record = _entityRepository.GetRecord(_ref);
		if(!record || !record->archetype_){
			return nullptr;
		}
		const ComponentTypeId typeId = GetComponentTypeId<std::remove_cvref_t<T>>();
		const Archetype* archetype = record->archetype_;
		if(typeId >= kMaxComponentTypes || !archetype->componentMask_.test(typeId)){
			return nullptr;
		}
		return reinterpret_cast<T*>(record->chunk_->buffer_ + archetype->componentOffsets_[typeId]) + record->indexInChunk_;
	}

	template<IsComponent T>
	inline bool ComponentRepository::HasComponent(EntityRepository& _entityRepository,const EntityHandle& _handle){
		const EntityRecord* record = _entityRepository.GetRecord(_handle);
		if(!record || !record->archetype_){
			return false;
		}
		const ComponentTypeId typeId = GetComponentTypeId<std::remove_cvref_t<T>>();
		return typeId < kMaxComponentTypes && record->archetype_->componentMask_.test(typeId);
	}

	template<IsComponent T>
	inline bool ComponentRepository::HasAnyComponent() const{
		const ComponentTypeId typeId = GetComponentTypeId<std::remove_cvref_t<T>>();
		if(typeId >= kMaxComponentTypes){
			return false;
		}
		for(const auto& archetype : archetypes_){
			if(!archetype->componentMask_.test(typeId)){
				continue;
			}
			for(const Chunk* chunk : archetype->chunks_){
				if(chunk->entityCount_ > 0){
					return true;
				}
			}
		}
		return false;
	}

	template<typename Fn>
	inline void ComponentRepository::ForEachArchetype(const ComponentMask& _mask,Fn&& _fn){
		for(auto& archetype : archetypes_){
			if((archetype->componentMask_ & _mask) == _mask){
				_fn(*archetype);
			}
		}
	}

	template<IsComponent T,typename Fn>
	inline void ComponentRepository::ForEachComponent(const EntityRepository& _entityRepository,Fn&& _fn){
		const ComponentTypeId typeId = GetComponentTypeId<std::remove_cvref_t<T>>();
		if(typeId >= kMaxComponentTypes){
			return;
		}
		ComponentMask mask;
		mask.set(typeId);
		const auto& entities = _entityRepository.GetEntities();
		ForEachArchetype(mask,[&](Archetype& _archetype){
			for(Chunk* chunk : _archetype.chunks_){
				T* components = reinterpret_cast<T*>(chunk->buffer_ + _archetype.componentOffsets_[typeId]);
				auto ids = _archetype.GetEntityIds(chunk);
				for(uint32_t i = 0; i < chunk->entityCount_; ++i){
					_fn(entities[ids[i]].GetHandle(),components[i]);
				}
			}
		});
	}

	template<typename T>
	inline bool ComponentRepository::RemoveComponentFromEntity(EntityRepository& _entityRepository,EntityId _entityId){
		// 型IDによる版が本体(finalize_ の呼び出しを含む)。型付きの入口はここで型IDに変換するだけ
		return RemoveComponentFromEntityById(_entityRepository,_entityId,GetComponentTypeId<std::remove_cvref_t<T>>());
	}

} // namespace OriGine
