#pragma once

/// stl
#include <tuple>
#include <type_traits>

/// ECS
#include "archetype/Archetype.h"
#include "chunk/Chunk.h"
#include "component/BuildComponentMask.h"
#include "component/ComponentRepository.h"
#include "system/ISystem.h"

namespace OriGine {

	namespace QueryDetail {

		/// <summary>
		/// Ts を全て持つ Archetype の全行に _fn(EntityId, Ts&...) を呼ぶ。
		/// QuerySystem::Update の走査本体。ISystem(= Scene)なしでテストできるよう、Repository だけを受ける自由関数に切り出してある。
		/// マスクは型だけで決まるので static const で1度だけ作る(ラムダや this は static に持たない)。
		/// _fn の中で Component の追加・削除、Entity の作成・削除をしてはいけない(Chunk が動いて走査が壊れる)。
		/// </summary>
		template <typename... Ts,typename Fn>
		inline void ForEachRow(ComponentRepository& _repo,Fn&& _fn){
			static_assert(sizeof...(Ts) > 0,"QuerySystem needs at least one component type");
			static const ComponentMask mask = BuildComponentMask<Ts...>();
			_repo.ForEachArchetype(mask,[&](Archetype& _archetype){
				for(Chunk* chunk : _archetype.chunks_){
					// 各型の配列先頭は Chunk ごとに1回だけ引き、行ごとの添字アクセスだけをホットループに残す
					const auto arrays = std::make_tuple(
						reinterpret_cast<Ts*>(chunk->buffer_ + _archetype.componentOffsets_[GetComponentTypeId<Ts>()])...);
					const auto ids = _archetype.GetEntityIds(chunk);
					for(uint32_t i = 0; i < chunk->entityCount_; ++i){
						std::apply([&](Ts*... _p){ _fn(ids[i],_p[i]...); },arrays);
					}
				}
			});
		}

	} // namespace QueryDetail

	/// <summary>
	/// 「対象 = Ts を全て持つ Entity」で決まるシステムの基底(CRTP)。
	/// entities_ への登録には頼らない。派生側は次のように書くだけ:
	///   class MySystem : public QuerySystem&lt;MySystem, Transform, Rigidbody&gt; {
	///   public:
	///       void UpdateEntity(EntityId _id, Transform& _t, Rigidbody& _rb);   // public であること
	///       void Initialize() override; void Finalize() override;
	///   };
	///
	/// 理由: Entity ごとに virtual UpdateEntity を呼ぶとホットループに間接呼び出しが入り、本体がインライン展開されない。
	/// CRTP にすれば UpdateEntity は静的に解決され、Chunk 走査のループへインライン展開できる。
	/// 派生の UpdateEntity(EntityId, Ts&...) は ISystem::UpdateEntity(const EntityHandle&) を名前隠しする
	/// (オーバーロードにならない)。この基底は ISystem::UpdateEntity も entities_ / EraseDeadEntity も使わない。
	///
	/// Update 中に構造変更(Add/RemoveComponent, Create/DeleteEntity)をしてはいけない。Chunk が動き、走査中の参照が壊れる。
	/// </summary>
	template <class Derived,class... Ts>
	class QuerySystem
		: public ISystem{
	public:
		using ISystem::ISystem;

		/// <summary>Ts を持つ全 Entity をちょうど1回ずつ UpdateEntity に渡す</summary>
		void Update() override{
			auto* self = static_cast<Derived*>(this);
			QueryDetail::ForEachRow<Ts...>(*GetComponentRepository(),[self](EntityId _id,Ts&... _components){
				self->UpdateEntity(_id,_components...);
			});
		}
	};

} // namespace OriGine
