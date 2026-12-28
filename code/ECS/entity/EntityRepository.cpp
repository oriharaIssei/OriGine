#include "EntityRepository.h"

#include "job/JobSystem.h"

#include "entity/Entity.h"

/// stl
#include <algorithm>

/// externals
#include "logger/Logger.h"
#include <uuid/uuid.h>
#include <uuidGenerator/UuidGenerator.h>

using namespace OriGine;

/// <summary>
/// コンストラクタ
/// </summary>
EntityRepository::EntityRepository() {}

/// <summary>
/// デストラクタ
/// </summary>
EntityRepository::~EntityRepository() {}

/// <summary>
/// 初期化
/// </summary>
void EntityRepository::Initialize() {
    entities_.resize(size_);
    records_.resize(size_);
    generations_.resize(size_);
    entityActiveBits_.resize(size_);
}

/// <summary>
/// 終了処理
/// </summary>
void EntityRepository::Finalize() {
    Clear();
}

/// <summary>
/// EntityIndex の 確保
/// </summary>
int32_t EntityRepository::AllocateIndex() {
    JobSystem::CheckStructuralChange("EntityRepository::AllocateIndex");
    // 生存数が容量上限に達したらプールを倍のサイズに拡張する
    if (entityActiveBits_.GetTrueCount() >= size_) {
        size_ *= 2;
        entities_.resize(size_);
        records_.resize(size_);
        generations_.resize(size_); // 新しいスロットは世代 0 から
        entityActiveBits_.resize(size_);
    }
    // ビット集合から未使用のビット(=空きスロット)を1つ確保する。RemoveEntityで解放されたインデックスも
    // ここで再利用される。同じインデックスが使い回されても、識別に使うのはインデックスではなくUUIDなので
    // 古いHandleが再利用後の別Entityを指してしまうことはない
    return static_cast<int32_t>(entityActiveBits_.allocateBit());
}

/// <summary>
/// UUID から EntityIndex を探す
/// </summary>
int32_t OriGine::EntityRepository::FindIndex(const uuids::uuid& _uuid) const {
    auto it = uuidToIndex_.find(_uuid);
    if (it == uuidToIndex_.end()) {
        LOG_ERROR("Entity not found \n uuid : {}", uuids::to_string(_uuid));
        return -1;
    }
    return it->second;
}

/// <summary>
/// Entity 作成
/// </summary>
EntityHandle EntityRepository::CreateEntity(const std::string& _type, bool _unique) {
    int32_t index = AllocateIndex();

    Entity& e   = entities_[index];
    e.id_       = index;
    e.dataType_ = _type;
    e.isAlive_  = true;
    e.isUnique_ = false;
    e.handle_   = EntityHandle(UuidGenerator::RandomGenerate());

    entityActiveBits_.Set(index, true);
    uuidToIndex_[e.handle_.uuid] = index;

    if (_unique) {
        uniqueEntities_[_type] = e.handle_.uuid;
        e.isUnique_            = true;
    }

    return e.handle_;
}

/// <summary>
/// EntityHandleを指定して Entityを 作成
/// </summary>
EntityHandle OriGine::EntityRepository::CreateEntity(EntityHandle _handle, const std::string& _dataType, bool _unique) {
    // 指定されたHandleが既に使用中/無効な場合は新規に生成し直す
    auto itr = uuidToIndex_.find(_handle.uuid);
    if (itr != uuidToIndex_.end() || !_handle.IsValid()) {
        LOG_WARN("EntityHandle already exists. Generating a new one. \n name : {} \n uuid : {}\n", _dataType, uuids::to_string(_handle.uuid));
        _handle = EntityHandle(UuidGenerator::RandomGenerate());
    }

    int32_t index = AllocateIndex();

    Entity& e   = entities_[index];
    e.id_       = index;
    e.dataType_ = _dataType;
    e.isAlive_  = true;
    e.isUnique_ = false;
    e.handle_   = _handle;

    entityActiveBits_.Set(index, true);
    uuidToIndex_[e.handle_.uuid] = index;

    if (_unique) {
        uniqueEntities_[_dataType] = e.handle_.uuid;
        e.isUnique_                = true;
    }

    return e.handle_;
}

/// <summary>
/// Unique Entity 登録
/// </summary>
bool OriGine::EntityRepository::RegisterUniqueEntity(Entity* _entity) {
    if (!_entity) {
        LOG_ERROR("Entity is nullptr.");
        return false;
    }

    auto itr = uuidToIndex_.find(_entity->handle_.uuid);
    if (itr == uuidToIndex_.end()) {
        LOG_ERROR("Entity not found. \n name   : {} \n handle : {} \n", _entity->GetDataType(), uuids::to_string(_entity->handle_.uuid));
        return false;
    }

    auto uniqueItr = uniqueEntities_.find(_entity->dataType_);
    // 登録 済みなら
    if (uniqueItr != uniqueEntities_.end()) {
        LOG_ERROR("Entity is already unique. \n name   : {} \n handle : {} \n", _entity->GetDataType(), uuids::to_string(_entity->handle_.uuid));
        return false;
    }

    uniqueEntities_[_entity->dataType_] = _entity->handle_.uuid;
    entities_[itr->second].isUnique_    = true;

    return true;
}

/// <summary>
/// Unique Entity 登録解除
/// </summary>
bool OriGine::EntityRepository::UnregisterUniqueEntity(Entity* _entity) {
    if (!_entity) {
        LOG_ERROR("Entity is nullptr.");
        return false;
    }

    auto itr = uuidToIndex_.find(_entity->handle_.uuid);
    if (itr == uuidToIndex_.end()) {
        LOG_ERROR("Entity not found. \n name   : {} \n handle : {} \n", _entity->GetDataType(), uuids::to_string(_entity->handle_.uuid));
        return false;
    }

    auto uniqueItr = uniqueEntities_.find(_entity->dataType_);
    // 登録 されていなければ
    if (uniqueItr == uniqueEntities_.end()) {
        LOG_ERROR("Entity is not unique. \n name   : {} \n handle : {} \n", _entity->GetDataType(), uuids::to_string(_entity->handle_.uuid));
        return false;
    }

    uniqueEntities_.erase(uniqueItr);
    entities_[itr->second].isUnique_ = false;

    return true;
}

/// <summary>
/// Entity 削除
/// </summary>
bool EntityRepository::RemoveEntity(const EntityHandle& _handle) {
    JobSystem::CheckStructuralChange("EntityRepository::RemoveEntity");
    auto it = uuidToIndex_.find(_handle.uuid);
    if (it == uuidToIndex_.end()) {
        return false;
    }

    int32_t index = it->second;
    Entity& e     = entities_[index];

    if (e.isUnique_) {
        uniqueEntities_.erase(e.dataType_);
    }

    // 親子の対応表から自分を外す。子の寿命は呼び出し側(Scene::ExecuteDeleteEntities)が先に面倒を見るので、
    // ここに子が残っているのは「リポジトリ単体で消した」場合だけ。その子は親なしに戻す(宙ぶらりんの親を残さない)
    ClearParent(_handle);
    if (auto childItr = childrenOf_.find(_handle.uuid); childItr != childrenOf_.end()) {
        for (const EntityHandle& child : childItr->second) {
            parentOf_.erase(child.uuid);
        }
        childrenOf_.erase(childItr);
    }

    uuidToIndex_.erase(it);
    entityActiveBits_.Set(index, false);

    e = Entity(); // スロットをデフォルト状態に戻し、再利用可能にする
    ++generations_[index]; // 再利用後に古い EntityRef が一致しないようにする。再利用側は今の世代をそのまま使う
    // Record はここでは無効化しない。Archetype 内のデータの破棄(と末尾Entityの穴埋め)は
    // ComponentRepository::RemoveEntityFromArchetype が行い、そこで Record も無効化する。
    // 先にこちらで消すと、Archetype 側から削除対象の位置が引けなくなる。呼び忘れは警告で気づけるようにする
    if (records_[index].archetype_) {
        LOG_WARN("EntityRepository::RemoveEntity: Entity {} is still stored in an Archetype. Call RemoveEntityFromArchetype first.", index);
    }
    return true;
}

/// <summary>
/// 全エンティティを削除する
/// </summary>
void OriGine::EntityRepository::Clear() {
    entities_.clear();
    records_.clear();
    generations_.clear(); // Initialize し直すと世代は 0 に戻る。Clear をまたいだ EntityRef は保持しない前提
    entityActiveBits_.resize(0);
    uuidToIndex_.clear();
    uniqueEntities_.clear();
    parentOf_.clear();
    childrenOf_.clear();
}

bool EntityRepository::SetParent(const EntityHandle& _child, const EntityHandle& _parent) {
    if (_child == _parent || !uuidToIndex_.contains(_child.uuid) || !uuidToIndex_.contains(_parent.uuid)) {
        return false;
    }
    // _parent から祖先を辿って _child に当たるなら、_child を _parent の下に置くと循環する
    for (EntityHandle ancestor = _parent; ancestor.IsValid(); ancestor = GetParent(ancestor)) {
        if (ancestor == _child) {
            return false;
        }
    }
    ClearParent(_child);
    parentOf_[_child.uuid] = _parent;
    childrenOf_[_parent.uuid].push_back(_child);
    return true;
}

void EntityRepository::ClearParent(const EntityHandle& _child) {
    auto parentItr = parentOf_.find(_child.uuid);
    if (parentItr == parentOf_.end()) {
        return;
    }
    if (auto childrenItr = childrenOf_.find(parentItr->second.uuid); childrenItr != childrenOf_.end()) {
        auto& children = childrenItr->second;
        children.erase(std::remove(children.begin(), children.end(), _child), children.end());
        if (children.empty()) {
            childrenOf_.erase(childrenItr);
        }
    }
    parentOf_.erase(parentItr);
}

EntityHandle EntityRepository::GetParent(const EntityHandle& _child) const {
    auto itr = parentOf_.find(_child.uuid);
    return itr == parentOf_.end() ? EntityHandle{} : itr->second;
}

const std::vector<EntityHandle>& EntityRepository::GetChildren(const EntityHandle& _parent) const {
    static const std::vector<EntityHandle> kEmpty;
    auto itr = childrenOf_.find(_parent.uuid);
    return itr == childrenOf_.end() ? kEmpty : itr->second;
}

void EntityRepository::LogEntityNotFound(const EntityHandle& _handle) {
    LOG_ERROR("Entity not fount. \n uuid : {}", uuids::to_string(_handle.uuid));
}

/// <summary>
/// Entity 取得
/// </summary>
Entity* EntityRepository::GetEntity(const EntityHandle& _handle) {
    auto itr = uuidToIndex_.find(_handle.uuid);
    if (itr == uuidToIndex_.end()) {
        LOG_ERROR("Entity not fount. \n uuid : {}", uuids::to_string(_handle.uuid));
        return nullptr;
    }
    return &entities_[itr->second];
}

const Entity* OriGine::EntityRepository::GetEntity(const EntityHandle& _handle) const{
    auto itr = uuidToIndex_.find(_handle.uuid);
    if(itr == uuidToIndex_.end()){
        LOG_ERROR("Entity not fount. \n uuid : {}",uuids::to_string(_handle.uuid));
        return nullptr;
    }
    return &entities_[itr->second];
}

/// <summary>
/// 生存チェック
/// </summary>
bool EntityRepository::IsAlive(const EntityHandle& _handle) const {
    return uuidToIndex_.contains(_handle.uuid);
}

/// <summary>
/// Unique Entity 取得
/// </summary>
EntityHandle EntityRepository::GetUniqueEntity(const std::string& _type) {
    auto itr = uniqueEntities_.find(_type);
    if (itr == uniqueEntities_.end()) {
        LOG_ERROR("Unique entity not fount. \n type : {}", _type);
        return {};
    }
    return EntityHandle{itr->second};
}
