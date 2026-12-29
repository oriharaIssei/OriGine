#pragma once

/// stl
#include <string>
#include <unordered_map>
#include <vector>

/// ECS
// entity
#include "Entity.h"
#include "EntityHandle.h"
#include "EntityRecord.h"
#include "EntityRef.h"

/// util
#include "util/BitArray.h"

#include "OriGineApi.h"

/// external
#include <uuid/uuid.h>

/// math
#include <stdint.h>

namespace OriGine {
/// <summary>
/// Entity Repository(登録, 削除, 取得などを行う)。
/// Entity実体はあらかじめ確保した固定長プール(entities_)にインデックスで格納し、
/// 生存状態はBitArrayで、UUID(EntityHandle)からプール内インデックスへの変換はハッシュマップ(uuidToIndex_)で管理する。
/// 削除は該当インデックスのビットを落として対応表からuuidを消すだけなので、
/// 同じインデックスが将来再利用されても、UUIDが異なる限り古いHandleで誤った実体にアクセスすることはない
/// </summary>
class EntityRepository final {
public:
    /// <summary>
    /// コンストラクタ
    /// </summary>
    EntityRepository();

    /// <summary>
    /// デストラクタ
    /// </summary>
    ~EntityRepository();

    /// <summary>
    /// 初期化
    /// </summary>
    void Initialize();

    /// <summary>
    /// 終了処理
    /// </summary>
    void Finalize();

    /// <summary>
    /// Entity 作成
    /// </summary>
    /// <param name="_dataType">エンティティのデータタイプ（モデル名や種類など）</param>
    /// <param name="_unique">ユニークなエンティティとして登録するか</param>
    /// <returns>作成されたエンティティのハンドル</returns>
    EntityHandle CreateEntity(const std::string& _dataType, bool _unique = false);

    /// <summary>
    /// EntityHandleを指定して Entityを 作成
    /// 失敗したら、Handleを上書きして生成する
    /// </summary>
    /// <param name="_handle">指定するハンドル</param>
    /// <param name="_dataType">エンティティのデータタイプ</param>
    /// <param name="_unique">ユニークなエンティティとして登録するか</param>
    /// <returns>作成されたエンティティのハンドル</returns>
    EntityHandle CreateEntity(EntityHandle _handle, const std::string& _dataType, bool _unique = false);

    /// <summary>
    /// Unique Entity 取得
    /// </summary>
    /// <param name="_dataType">UniqueEntityの名前</param>
    /// <returns>UniqueEntityにアクセスするハンドル</returns>
    EntityHandle GetUniqueEntity(const std::string& _dataType);
    /// <summary>居なくてもよいものを毎フレーム調べる用。GetUniqueEntity は居ないとエラーログを出す</summary>
    bool HasUniqueEntity(const std::string& _dataType) const { return uniqueEntities_.contains(_dataType); }

    /// <summary>
    /// Unique Entity 登録
    /// </summary>
    /// <param name="_entity">登録するエンティティ</param>
    /// <returns>登録に成功すればtrue</returns>
    bool RegisterUniqueEntity(Entity* _entity);

    /// <summary>
    /// Unique Entity 登録解除
    /// </summary>
    /// <param name="_entity">登録解除するエンティティ</param>
    /// <returns>解除に成功すればtrue</returns>
    bool UnregisterUniqueEntity(Entity* _entity);

    /// <summary>
    /// Entity 削除
    /// </summary>
    /// <param name="_handle">削除するエンティティのハンドル</param>
    /// <returns>削除に成功すればtrue</returns>
    bool RemoveEntity(const EntityHandle& _handle);

    /// <summary>
    /// Entity 取得
    /// </summary>
    /// <param name="_handle">取得したいエンティティのハンドル</param>
    /// <returns>エンティティのポインタ。見つからなければnullptr</returns>
    Entity* GetEntity(const EntityHandle& _handle);

    /// <summary>
    /// Entity 取得 (const)
    /// </summary>
    /// <param name="_handle">取得したいエンティティのハンドル</param>
    /// <returns>エンティティのポインタ。見つからなければnullptr</returns>
    const Entity* GetEntity(const EntityHandle& _handle) const;

    /// <summary>
    /// 生存チェック
    /// </summary>
    /// <param name="_handle">確認したいエンティティのハンドル</param>
    /// <returns>生存していればtrue</returns>
    bool IsAlive(const EntityHandle& _handle) const;

    /// <summary>
    /// 全エンティティを削除する
    /// </summary>
    void Clear();

    /// <summary>
    /// EntityId から、そのEntityのコンポーネントの格納位置を引く。
    /// 書き換えは ComponentRepository の窓口(AddEntityToArchetype / RemoveEntityFromArchetype)経由だけで行い、更新漏れを防ぐ。
    /// </summary>
    /// <param name="_id">EntityId(entities_ 内のインデックス)</param>
    /// <returns>範囲外なら nullptr</returns>
    EntityRecord* GetRecordRef(EntityId _id){
        return _id < records_.size() ? &records_[_id] : nullptr;
    }
    const EntityRecord* GetRecord(EntityId _id) const{
        return _id < records_.size() ? &records_[_id] : nullptr;
    }

    /// <summary>
    /// EntityHandle から、そのEntityのコンポーネントの格納位置を引く(uuid のハッシュ1回)。
    /// GetEntity(handle) と同じく、未登録のハンドルなら LOG_ERROR を出して nullptr を返す。
    /// 「Entity が無い」はエラーだが、「Entity が型を持たない」は正常系なので、後者は呼び出し側(GetComponent)が mask で静かに判定する。
    /// </summary>
    /// <returns>未登録のハンドルなら nullptr</returns>
    EntityRecord* GetRecordRef(const EntityHandle& _handle){
        auto itr = uuidToIndex_.find(_handle.uuid);
        if (itr == uuidToIndex_.end()) {
            LogEntityNotFound(_handle); // ログは Logger.h を引き込まないよう .cpp 側(ヘッダ側の分岐はホットパスに乗る)
            return nullptr;
        }
        return &records_[itr->second];
    }
    const EntityRecord* GetRecord(const EntityHandle& _handle) const{
        auto itr = uuidToIndex_.find(_handle.uuid);
        if (itr == uuidToIndex_.end()) {
            LogEntityNotFound(_handle);
            return nullptr;
        }
        return &records_[itr->second];
    }

    /// <summary>
    /// EntityHandle から EntityId(entities_ の添字)を引く。ログは出さない。
    /// </summary>
    /// <returns>未登録なら kInvalidEntityID</returns>
    EntityId FindEntityId(const EntityHandle& _handle) const{
        auto itr = uuidToIndex_.find(_handle.uuid);
        return itr == uuidToIndex_.end() ? kInvalidEntityID : static_cast<EntityId>(itr->second);
    }

    // --- 世代付き参照(EntityRef) ---
    // 削除でスロットが空くたびに generations_[index] を進めるので、再利用後に古い EntityRef を使っても
    // 世代が食い違って IsAlive が false になり、GetRecord / GetEntity は nullptr を返す。ログは出さない(Handle 版と同じ方針)。

    /// <summary>EntityId から EntityRef を作る。範囲外・未使用スロットなら無効な EntityRef</summary>
    EntityRef GetRef(EntityId _id) const {
        if (_id >= entities_.size() || !entities_[_id].isAlive_) {
            return EntityRef{};
        }
        return EntityRef{_id, generations_[_id]};
    }

    /// <summary>EntityHandle から EntityRef を作る(uuid のハッシュ1回)。参照を作る時だけ使い、毎フレームの引き直しには使わない想定。未登録なら無効</summary>
    EntityRef GetRef(const EntityHandle& _handle) const {
        return GetRef(FindEntityId(_handle));
    }

    /// <summary>index が範囲内で、世代が一致し、生存している</summary>
    bool IsAlive(EntityRef _ref) const {
        return _ref.index_ < entities_.size() && generations_[_ref.index_] == _ref.generation_ && entities_[_ref.index_].isAlive_;
    }

    /// <summary>古い・無効な参照なら nullptr</summary>
    EntityRecord* GetRecordRef(EntityRef _ref) {
        return IsAlive(_ref) ? &records_[_ref.index_] : nullptr;
    }
    const EntityRecord* GetRecord(EntityRef _ref) const {
        return IsAlive(_ref) ? &records_[_ref.index_] : nullptr;
    }

    /// <summary>古い・無効な参照なら nullptr</summary>
    Entity* GetEntity(EntityRef _ref) {
        return IsAlive(_ref) ? &entities_[_ref.index_] : nullptr;
    }
    const Entity* GetEntity(EntityRef _ref) const {
        return IsAlive(_ref) ? &entities_[_ref.index_] : nullptr;
    }

    // --- 親子関係 ---
    // メッシュごとの Material Entity のように「親が消えたら一緒に消える」従属 Entity を表す。
    // Entity 本体や Chunk の中身(ベンチ対象のコンポーネント)には何も足さず、リポジトリ側の対応表だけで持つ。
    // この親子は座標の親子とは別物。ここは寿命と保存の木で、座標の継承はしない。

    /// <summary>
    /// _child の親を _parent にする(既に別の親がいれば付け替える)。
    /// どちらかが未登録、自分自身、または _parent が _child の子孫(循環になる)なら false。
    /// </summary>
    bool SetParent(const EntityHandle& _child, const EntityHandle& _parent);

    /// <summary>親を外す(親なしに戻す)。親がいなければ何もしない</summary>
    void ClearParent(const EntityHandle& _child);

    /// <summary>親子関係が1組でもあるか。シーン全体の保存・読み込みが、親子を使っていないシーンで余計な引き直しをしないための早期判定</summary>
    bool HasHierarchy() const { return !parentOf_.empty(); }

    /// <summary>親を返す。親なし・未登録なら無効なハンドル(ログは出さない)</summary>
    EntityHandle GetParent(const EntityHandle& _child) const;

    /// <summary>直接の子の一覧(追加順)。子がいなければ空。参照は SetParent / RemoveEntity で無効になる</summary>
    const std::vector<EntityHandle>& GetChildren(const EntityHandle& _parent) const;

    /// <summary>スロットの現在の世代(テスト・デバッグ用)。範囲外は 0</summary>
    uint32_t GetGeneration(EntityId _id) const {
        return _id < generations_.size() ? generations_[_id] : 0;
    }

private:
    // --- 内部 ---

    /// <summary>Handle 引きが失敗したときの LOG_ERROR(GetEntity と同じ文面)。EXE 側のインライン展開からも呼ばれるので ORIGINE_API</summary>
    ORIGINE_API static void LogEntityNotFound(const EntityHandle& _handle);

    /// <summary>
    /// EntityIndex の 確保
    /// </summary>
    /// <returns>確保されたEntityIndex</returns>
    int32_t AllocateIndex();

    /// <summary>
    /// UUID から EntityIndex を探す
    /// </summary>
    /// <param name="_uuid">検索するUUID</param>
    /// <returns>見つかったEntityIndex。見つからなければ-1</returns>
    int32_t FindIndex(const uuids::uuid& _uuid) const;

private:
    uint32_t size_ = 10000; // entities_の初期確保サイズ(最大収容数)

    std::vector<Entity> entities_; // Entity実体のプール(インデックスで管理)
    std::vector<EntityRecord> records_; // EntityId(= entities_ の添字)で引く、コンポーネントの格納位置。entities_ と常に同じ長さ
    std::vector<uint32_t> generations_; // スロットごとの世代。entities_ と常に同じ長さ。RemoveEntity で +1(uint32 の wrap は、同一スロットを約43億回削除・再利用しない限り起きないので許容)
    BitArray<uint64_t> entityActiveBits_; // 各インデックスが生存中かどうかのビット集合

    std::unordered_map<uuids::uuid, int32_t> uuidToIndex_; // uuid -> entities_内インデックス
    std::unordered_map<std::string, uuids::uuid> uniqueEntities_; // dataType名 -> UniqueEntityのuuid
    std::unordered_map<uuids::uuid, EntityHandle> parentOf_; // 子uuid -> 親(親を持つ Entity だけ入る。Entity 本体に足さないのはプールの大きさを変えないため)
    std::unordered_map<uuids::uuid, std::vector<EntityHandle>> childrenOf_; // 親uuid -> 子(追加順。保存・復元で順序が変わらないよう vector)

public:
    /// <summary>
    /// 生存しているエンティティ数を取得
    /// </summary>
    /// <returns>生存エンティティ数</returns>
    size_t GetEntityCount() const { return entityActiveBits_.GetTrueCount(); }

    /// <summary>
    /// 収容可能なエンティティの最大数を取得
    /// </summary>
    /// <returns>最大エンティティ数</returns>
    uint32_t GetCapacity() const { return static_cast<uint32_t>(entities_.size()); }

    /// <summary>
    /// 全エンティティ配列を取得
    /// </summary>
    /// <returns>エンティティ配列</returns>
    const std::vector<Entity>& GetEntities() const { return entities_; }

    /// <summary>
    /// 全エンティティ配列をリファレンスで取得
    /// </summary>
    /// <returns>エンティティ配列のリファレンス</returns>
    std::vector<Entity>& GetEntitiesRef() { return entities_; }
};

} // namespace OriGine
