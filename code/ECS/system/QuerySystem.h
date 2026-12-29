#pragma once

/// stl
#include <algorithm>
#include <tuple>
#include <type_traits>

/// ECS
#include "archetype/Archetype.h"
#include "chunk/Chunk.h"
#include "component/BuildComponentMask.h"
#include "component/ComponentRepository.h"
#include "system/ISystem.h"

/// job
#include "job/JobSystem.h"

namespace OriGine {

	namespace QueryDetail {

		/// <summary>ForEachRowFiltered の「Ws を全て持つ」条件(行へ渡さない型。主にタグ)</summary>
		template <typename... Ws>
		struct With{
			static ComponentMask Mask(){ return BuildComponentMask<Ws...>(); }
		};
		/// <summary>ForEachRowFiltered の「Xs を1つも持たない」条件</summary>
		template <typename... Xs>
		struct Without{
			static ComponentMask Mask(){ return BuildComponentMask<Xs...>(); }
		};

		/// <summary>1つの Chunk の全行に _fn(EntityId, Ts&...) を呼ぶ</summary>
		template <typename... Ts,typename Fn>
		inline void ForEachRowInChunk(Archetype& _archetype,Chunk* _chunk,Fn& _fn){
			// 各型の配列先頭は Chunk ごとに1回だけ引き、行ごとの添字アクセスだけをホットループに残す
			const auto arrays = std::make_tuple(
				reinterpret_cast<Ts*>(_chunk->buffer_ + _archetype.componentOffsets_[GetComponentTypeId<Ts>()])...);
			const auto ids = _archetype.GetEntityIds(_chunk);
			for(uint32_t i = 0; i < _chunk->entityCount_; ++i){
				std::apply([&](Ts*... _p){ _fn(ids[i],_p[i]...); },arrays);
			}
		}

		/// <summary>1つの Archetype の全 Chunk・全行に _fn(EntityId, Ts&...) を呼ぶ(ForEachRow / ForEachRowFiltered 共通の走査本体)</summary>
		template <typename... Ts,typename Fn>
		inline void ForEachRowInArchetype(Archetype& _archetype,Fn& _fn){
			for(Chunk* chunk : _archetype.chunks_){
				ForEachRowInChunk<Ts...>(_archetype,chunk,_fn);
			}
		}

		/// <summary>
		/// ForEachRowInArchetype を Chunk 単位で手分けする版。Chunk は別々の 64KB なので、書き込みがスレッド間でぶつからない。
		/// _fn が触ってよいのは渡された行と、読むだけのデータに限る。
		/// 行数が _minRows 以下なら分けない(1 行が軽い処理ほど大きくする。目安は JobSystem::ParallelFor)
		/// </summary>
		// ponytail: 手分けは Archetype ごと。小さな Archetype が大量にあると並列にならないので、そのときは全 Chunk を1本に集める
		template <typename... Ts,typename Fn>
		inline void ParallelForEachRowInArchetype(Archetype& _archetype,uint32_t _minRows,Fn& _fn){
			JobSystem::GetInstance()->ParallelFor(static_cast<uint32_t>(_archetype.chunks_.size()),_minRows / (std::max)(_archetype.chunkCapacity_,1u),[&](uint32_t _begin,uint32_t _end,uint32_t){
				for(uint32_t i = _begin; i < _end; ++i){
					ForEachRowInChunk<Ts...>(_archetype,_archetype.chunks_[i],_fn);
				}
			});
		}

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
				ForEachRowInArchetype<Ts...>(_archetype,_fn);
			});
		}

		/// <summary>
		/// ForEachRow に「With 型を全て持つ」「Without 型を1つも持たない」の条件を足した版。_fn には Ts だけを渡す。
		/// 判定は Archetype の mask だけで、Archetype 1つにつき1回(行ごとには判定しない)。
		/// タグは Archetype の構成の一部なので Archetype 単位の判定で足りる。
		/// 使い方: ForEachRowFiltered&lt;With&lt;OverlayTag&gt;, Without&lt;NoRaytracingTag&gt;, ModelMeshRenderer&gt;(repo, fn)
		/// </summary>
		template <typename WithList,typename WithoutList,typename... Ts,typename Fn>
		inline void ForEachRowFiltered(ComponentRepository& _repo,Fn&& _fn){
			static_assert(sizeof...(Ts) > 0,"QuerySystem needs at least one component type");
			static const ComponentMask required = BuildComponentMask<Ts...>() | WithList::Mask();
			static const ComponentMask excluded = WithoutList::Mask();
			_repo.ForEachArchetype(required,[&](Archetype& _archetype){
				if((_archetype.componentMask_ & excluded).any()){
					return;
				}
				ForEachRowInArchetype<Ts...>(_archetype,_fn);
			});
		}

		/// <summary>ForEachRowFiltered を Chunk 単位で手分けする版(_fn の制約は ParallelForEachRowInArchetype と同じ)</summary>
		template <typename WithList,typename WithoutList,typename... Ts,typename Fn>
		inline void ParallelForEachRowFiltered(ComponentRepository& _repo,uint32_t _minRows,Fn&& _fn){
			static const ComponentMask required = BuildComponentMask<Ts...>() | WithList::Mask();
			static const ComponentMask excluded = WithoutList::Mask();
			_repo.ForEachArchetype(required,[&](Archetype& _archetype){
				if((_archetype.componentMask_ & excluded).any()){
					return;
				}
				ParallelForEachRowInArchetype<Ts...>(_archetype,_minRows,_fn);
			});
		}

	} // namespace QueryDetail

	/// <summary>
	/// 「対象 = Ts を全て持つ Entity」で決まるシステムの基底(CRTP)。
	/// 派生側は次のように書くだけ:
	///   class MySystem : public QuerySystem&lt;MySystem, Translate, Rigidbody&gt; {
	///   public:
	///       void UpdateEntity(EntityId _id, Translate& _t, Rigidbody& _rb);   // public であること
	///       void Initialize() override; void Finalize() override;
	///   };
	///
	/// 理由: Entity ごとに virtual UpdateEntity を呼ぶとホットループに間接呼び出しが入り、本体がインライン展開されない。
	/// CRTP にすれば UpdateEntity は静的に解決され、Chunk 走査のループへインライン展開できる。
	/// 対象 Entity は Ts を持つかどうかだけで決まり、entities_ / AddEntity の登録には依存しない。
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
