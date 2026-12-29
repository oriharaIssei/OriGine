#include "Archetype.h"

/// stl
#include <cassert>

/// Engine
// ecs
#include "../component/ComponentInfoRegistry.h"
// util
#include "job/JobSystem.h"
#include "logger/Logger.h"

namespace OriGine{
	namespace{
		size_t AlignUp(size_t _value,size_t _alignment){
			return (_value + _alignment - 1) & ~(_alignment - 1);
		}
	}

	Archetype::~Archetype(){
		// Chunk 内の要素は生メモリ上に placement new されたもので、Chunk を返却しただけでは
		// デストラクタが走らない(std::string 等を持つ型がリークする)ため、ここで明示的に破棄する
		for(Chunk* chunk : chunks_){
			for(uint32_t i = 0; i < chunk->entityCount_; ++i){
				for(const auto& info : componentInfos_){
					info.destruct_(chunk->buffer_ + componentOffsets_[info.typeId_] + info.size_ * i);
				}
			}
			chunkAllocator_->Deallocate(chunk);
		}
		chunks_.clear();
	}

	bool Archetype::CalculateLayout(const std::vector<ComponentInfo>& _componentInfos){
		// 失敗しても「使えない状態」で終わるよう、最初に全てリセットする
		componentOffsets_.fill(0);
		componentMask_.reset();
		componentInfos_.clear();
		chunkCapacity_ = 0;
		entityArrayOffset_ = 0;

		if(_componentInfos.empty()){
			LOG_ERROR("Archetype::CalculateLayout: component list is empty.");
			return false;
		}

		// 表の添字・二重登録・関数ポインタを先に検査する(0除算、範囲外、nullptr呼び出しを防ぐ)
		ComponentMask mask;
		size_t totalComponentSize = 0;
		for(const auto& info : _componentInfos){
			if(info.typeId_ >= kMaxComponentTypes || mask.test(info.typeId_)){
				LOG_ERROR("Archetype::CalculateLayout: invalid or duplicated component type id. id: {}",info.typeId_);
				return false;
			}
			if(info.size_ == 0 || info.alignment_ == 0 || !info.construct_ || !info.destruct_ || !info.move_){
				LOG_ERROR("Archetype::CalculateLayout: ComponentInfo is not registered. id: {}",info.typeId_);
				return false;
			}
			mask.set(info.typeId_);
			totalComponentSize += info.size_;
		}
		componentInfos_ = _componentInfos;
		componentMask_ = mask;

		// 1体当たりの合計バイト数(EntityId を含む)から、定員の上限を見積もる
		size_t capacity = kChunkSize / (sizeof(EntityId) + totalComponentSize);

		// アライメント（境界調整）を考慮して、実際に64KB(kChunkSize)に収まるか確認しながらオフセット確定
		while(capacity > 0){
			size_t currentOffset = 0;

			// Chunk の先頭は必ず EntityId 配列。したがってコンポーネントの offset は 0 にならず、
			// componentOffsets_ の 0 を「この型を持っていない」番兵に使える。
			entityArrayOffset_ = AlignUp(currentOffset,alignof(EntityId));
			currentOffset = entityArrayOffset_ + sizeof(EntityId) * capacity;

			// 各Component配列のオフセット
			for(const auto& info : _componentInfos){
				size_t alignedOffset = AlignUp(currentOffset,info.alignment_);
				componentOffsets_[info.typeId_] = static_cast<uint16_t>(alignedOffset);
				currentOffset = alignedOffset + info.size_ * capacity;
			}

			// kChunkSize以内にすべて収まったら確定
			if(currentOffset <= kChunkSize){
				chunkCapacity_ = static_cast<uint32_t>(capacity);
				break;
			}
			// アライメントの余白分でオーバーした場合は、定員を1減らして再計算
			capacity--;
		}

		if(chunkCapacity_ == 0){
			LOG_ERROR("Archetype::CalculateLayout: unable to fit components into a single chunk.");
			// 途中の値が残らないよう、使えない状態に戻す
			componentOffsets_.fill(0);
			componentMask_.reset();
			componentInfos_.clear();
			entityArrayOffset_ = 0;
			return false;
		}

		for([[maybe_unused]] const auto& info : _componentInfos){ // Release では assert が消えるため
			// uint16_t への static_cast で切り捨てられていないことの確認も兼ねる
			assert(componentOffsets_[info.typeId_] != 0 && componentOffsets_[info.typeId_] < kChunkSize);
			assert(componentOffsets_[info.typeId_] % info.alignment_ == 0);
		}
		return true;
	}

	bool Archetype::IsValidSlot(const char* _caller,Chunk* _chunk,uint32_t _index) const{
		if(chunks_.empty() || !_chunk){
			LOG_ERROR("{}: no chunk to remove from.",_caller);
			return false;
		}
		if(chunks_.back()->entityCount_ == 0){
			LOG_ERROR("{}: last chunk is empty.",_caller);
			return false;
		}
		if(_index >= _chunk->entityCount_){
			LOG_ERROR("{}: target index is out of bounds.",_caller);
			return false;
		}
		return true;
	}

	MovedEntityInfo Archetype::RemoveEntity(Chunk* _targetChunk,uint32_t _targetIndex){
		if(!IsValidSlot("Archetype::RemoveEntity",_targetChunk,_targetIndex)){
			return MovedEntityInfo{};
		}
		return RemoveSlot(_targetChunk,_targetIndex,true);
	}

	EntityMoveResult Archetype::MoveEntityFrom(Archetype& _src,Chunk* _srcChunk,uint32_t _srcIndex,EntityId _entityId,ComponentTypeId _deferredTypeId){
		EntityMoveResult result{};
		if(chunkCapacity_ == 0 || this == &_src){
			LOG_ERROR("Archetype::MoveEntityFrom: layout is not calculated, or src is this.");
			return result;
		}
		if(!_src.IsValidSlot("Archetype::MoveEntityFrom",_srcChunk,_srcIndex)){
			return result;
		}
		if(_deferredTypeId < kMaxComponentTypes && (componentOffsets_[_deferredTypeId] == 0 || _src.componentOffsets_[_deferredTypeId] != 0)){
			LOG_ERROR("Archetype::MoveEntityFrom: deferred type must be only in the destination.");
			return result;
		}

		// 失敗しうるのは Chunk 確保だけ。ここで失敗すれば移動元には一切触れていない
		Chunk* dstChunk = GetOrCreateAvailableChunk();
		if(!dstChunk){
			return result;
		}
		const uint32_t dstIndex = dstChunk->entityCount_;
		reinterpret_cast<EntityId*>(dstChunk->buffer_ + entityArrayOffset_)[dstIndex] = _entityId;

		// 共通の型は先に(noexcept のみ)、自分にしか無い型の既定構築は最後に回す
		for(const auto& info : componentInfos_){
			if(_src.componentOffsets_[info.typeId_] == 0){
				continue;
			}
			void* dst = dstChunk->buffer_ + componentOffsets_[info.typeId_] + info.size_ * dstIndex;
			void* src = _srcChunk->buffer_ + _src.componentOffsets_[info.typeId_] + info.size_ * _srcIndex;
			info.move_(dst,src);
			info.destruct_(src);
		}
		// 移動先に無い型は、ここで破棄する(Remove)
		for(const auto& info : _src.componentInfos_){
			if(componentOffsets_[info.typeId_] == 0){
				info.destruct_(_srcChunk->buffer_ + _src.componentOffsets_[info.typeId_] + info.size_ * _srcIndex);
			}
		}
		for(const auto& info : componentInfos_){
			if(_src.componentOffsets_[info.typeId_] == 0 && info.typeId_ != _deferredTypeId){
				info.construct_(dstChunk->buffer_ + componentOffsets_[info.typeId_] + info.size_ * dstIndex);
			}
		}

		dstChunk->entityCount_++;
		result.succeeded = true;
		result.record = EntityRecord{this,dstChunk,dstIndex};
		// 移動元の枠は全型が破棄/移動済み。destruct_ を呼ばずに詰める
		result.srcMoved = _src.RemoveVacatedSlot(_srcChunk,_srcIndex);
		return result;
	}

	MovedEntityInfo Archetype::RemoveSlot(Chunk* _targetChunk,uint32_t _targetIndex,bool _destructTarget){
		JobSystem::CheckStructuralChange("Archetype::RemoveSlot");
		MovedEntityInfo result{};
		result.succeeded = true;

		Chunk* lastChunk = chunks_.back();
		uint32_t lastIndex = lastChunk->entityCount_ - 1;

		if(_targetChunk == lastChunk && _targetIndex == lastIndex){
			// 削除対象が末尾なら、移動不要でデストラクタを呼ぶだけ(破棄済みの枠なら何もしない)
			if(_destructTarget){
				for(const auto& info : componentInfos_){
					void* target = _targetChunk->buffer_ + componentOffsets_[info.typeId_] + (info.size_ * _targetIndex);
					info.destruct_(target);
				}
			}
		} else{ //末尾でないなら穴埋め処理
			// 末尾データを持つEntityIdを取得
			auto* lastEntityArray = reinterpret_cast<EntityId*>(lastChunk->buffer_ + entityArrayOffset_);
			EntityId movedId = lastEntityArray[lastIndex];
			// 削除対象のindexを末尾のIndexに上書きする
			auto* targetEntityArray = reinterpret_cast<EntityId*>(_targetChunk->buffer_ + entityArrayOffset_);
			targetEntityArray[_targetIndex] = movedId;
			// componentも同様に
			for(const auto& info : componentInfos_){
				void* dst = _targetChunk->buffer_ + componentOffsets_[info.typeId_] + (info.size_ * _targetIndex);
				void* src = lastChunk->buffer_ + componentOffsets_[info.typeId_] + (info.size_ * lastIndex);

				if(_destructTarget){
					info.destruct_(dst);// 消える要素のデストラクタ(破棄済みの枠では二重破棄になるので呼ばない)
				}
				info.move_(dst,src);// 末尾要素をムーブ
				info.destruct_(src);// 移動元の残骸をデストラクト
			}
			// resultを更新 -> 呼び出し元が Record を更新するために
			result.hasMoved = true;
			result.movedEntityId = movedId;
		}

		// 末尾のChunkのEntityCountを1減らす
		lastChunk->entityCount_--;

		// entityCountが0になったChunkはAllocatorに返却する
		if(lastChunk->entityCount_ == 0){
			chunkAllocator_->Deallocate(lastChunk);
			chunks_.pop_back();
		}

		return result;
	}

	void* Archetype::GetComponentRaw(const EntityRecord& _record,ComponentTypeId _typeId){
		if(this != _record.archetype_ || !_record.chunk_ || _record.indexInChunk_ >= _record.chunk_->entityCount_){
			return nullptr;
		}
		if(_typeId >= kMaxComponentTypes || componentOffsets_[_typeId] == 0){
			return nullptr;
		}
		// サイズは componentInfos_ から引く(Archetype 毎に数個なので線形探索で足りる)
		for(const auto& info : componentInfos_){
			if(info.typeId_ == _typeId){
				return _record.chunk_->buffer_ + componentOffsets_[_typeId] + info.size_ * _record.indexInChunk_;
			}
		}
		return nullptr;
	}

	Chunk* Archetype::GetOrCreateAvailableChunk(){
		JobSystem::CheckStructuralChange("Archetype::GetOrCreateAvailableChunk");
		// 1. リストが空、または一番後ろのChunkが定員(chunkCapacity)に達している場合
		if(chunks_.empty() || chunks_.back()->entityCount_ >= chunkCapacity_){
			// 新しいChunkをAllocatorから借りて末尾に追加
			LOG_DEBUG("新しいチャンクを作成");
			Chunk* newChunk = chunkAllocator_->Allocate();
			if(!newChunk){
				return nullptr;
			}
			chunks_.push_back(newChunk);
			return newChunk;
		}

		// 2. 一番後ろのChunkにまだ空きがあるので、それをそのまま返す
		return chunks_.back();
	}
}
