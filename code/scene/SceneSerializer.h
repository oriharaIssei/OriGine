#pragma once

/// engine
#include "scene/Scene.h"

/// ECS
#include "ECS/HandleAssignMode.h"
#include "ECS/component/ComponentInfo.h"
#include "ECS/component/ComponentTypeId.h"

/// externals
#include <nlohmann/json.hpp>

#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace OriGine {

/// <summary>
/// Scene / Entity / Component と JSON の変換を1か所に集めた窓口。
/// Scene・ComponentRepository・SceneFactory は JSON を直接扱わず、ここを呼ぶ。
/// 状態を持たないので全て static(呼び出し側がインスタンスを作らなくてよい)。
/// Scene の ECS 実体(entityRepository_ 等)へは friend 経由で触る。
/// 保存形式は Entity JSON の "Components" が {型名: {...}}。旧形式 {型名: [{...}, ...]} は読み込みだけ受け付ける。
/// </summary>
class SceneSerializer {
public:
    /// <summary>シーンの現在の状態(登録システム、ShouldSave な Entity)を JSON にする。シーンは変更しない</summary>
    static nlohmann::json CreateSceneJsonFromScene(const Scene* _scene);

    /// <summary>Entity 1体(名前、Handle、所属システム、全コンポーネント)を JSON にする。無効な Entity なら空オブジェクト</summary>
    static nlohmann::json CreateEntityJsonFromEntity(const Scene* _scene, Entity* _entity);

    /// <summary>
    /// JSON からシーン内容(System → Entity の順)を構築する。
    /// System を先に読むのは、Entity の所属システムを SystemRunner に登録済みのシステムから引いて紐付けるため。
    /// </summary>
    static void BuildSceneFromJson(Scene* _scene, const nlohmann::json& _data, HandleAssignMode _handleMode = HandleAssignMode::UseSaved);

    /// <summary>
    /// JSON から Entity 1体を構築する(Entity 作成 → 所属システム → コンポーネントの2段階読み込み)。
    /// </summary>
    /// <returns>生成した Entity</returns>
    static Entity* BuildEntity(Scene* _scene, const nlohmann::json& _entityJson, HandleAssignMode _handleMode = HandleAssignMode::UseSaved);

    /// <summary>
    /// 複数の Entity を一まとまりとして構築する。座標の親が同じまとまりにいれば、実際に作られたハンドルへ付け替える(複製用)
    /// </summary>
    static std::vector<EntityHandle> BuildEntities(Scene* _scene, const nlohmann::json& _entitiesJson, HandleAssignMode _handleMode = HandleAssignMode::UseSaved);

    /// <summary>
    /// SaveComponentToJson で控えた Component を付け直す(エディタの Undo 用)。
    /// Parent は AddComponent できないので、SetParent を通る LoadComponentFromJson だけで戻す
    /// </summary>
    static bool RestoreComponent(Scene* _scene, const EntityHandle& _handle, const std::string& _typeName, const nlohmann::json& _in);

    /// <summary>
    /// 1つのコンポーネントを JSON へ書き出す(エディタの Undo 用)。持たない・JSON 化できない型なら false。
    /// </summary>
    static bool SaveComponentToJson(const Scene* _scene, const EntityHandle& _handle, ComponentTypeId _typeId, nlohmann::json& _out);

    /// <summary>
    /// JSON の値で、既に持っているコンポーネントのフィールドを上書きする(Initialize は呼ばない)。持たなければ false。
    /// </summary>
    static bool LoadComponentFromJson(Scene* _scene, const EntityHandle& _handle, ComponentTypeId _typeId, const nlohmann::json& _in);

    /// <summary>
    /// 構築済みの Component(Chunk 上でもテストの生メモリでもよい)を、型情報の toJson_ で JSON にする。
    /// Scene を持たない経路(serialize-golden テスト)が Scene 経由と同じ関数を通るようにするための入口。
    /// </summary>
    static bool SaveComponentRaw(const ComponentInfo& _info, const void* _component, nlohmann::json& _out);

    /// <summary>SaveComponentRaw の読み込み版。構築済みの _component へ、JSON にあるフィールドだけ上書きする(Initialize は呼ばない)</summary>
    static bool LoadComponentRaw(const ComponentInfo& _info, const nlohmann::json& _in, void* _component);

    /// <summary>
    /// 旧形式(同型コンポーネントの配列)の Entity JSON を、現行の「1 Entity 1型」の形に変換して返す。変換不要ならそのままのコピー。
    /// - ModelMeshRenderer の配列は、1個の ModelMeshRenderer の型内配列("models")に束ねる(順序を保つ。先頭だけに切り捨てない)。
    /// - Material の配列は、ModelMeshRenderer のメッシュが指しているものを「メッシュごとの子 Entity("Children")」に移す。
    ///   子 Entity の Handle は旧 Material の Handle(ComponentHandle の uuid)をそのまま使うので、ModelMeshRenderer の
    ///   materialIndexDatas[i].Handle と一致する。メッシュに指されない Material のうち1つ(プリミティブの materialIndex が選ぶもの、
    ///   なければ先頭)は Entity 自身の Material として残し、残りは子 Entity にする(捨てない)。
    /// - SpriteRenderer の2個目以降は、同じ Systems を持つ子 Entity にする(SpriteRenderer は自分の Transform2d 相当を中に持つので単独で描ける)。
    /// - Transform {scale, rotate, translate} は、Scale / Rotate / Translate / Matrix の4つに分ける。
    /// Scene を触らない純粋な JSON 変換なので、GPU なしでテストできる。
    /// </summary>
    static nlohmann::json NormalizeLegacyEntityJson(const nlohmann::json& _entityJson);

    /// <summary>
    /// Entity JSON の "Components" の1型分の値から、実際に読む JSON を選ぶ。
    /// 新形式 {...} はそのもの、旧形式 [{...}, ...] は先頭要素(2個以上なら LOG_WARN)。空配列は nullptr。
    /// </summary>
    static const nlohmann::json* ResolveComponentJson(const nlohmann::json& _componentData, const std::string& _typeName);

private:
    /// <summary>座標の親は、まとまり内の全 Entity を作り終えるまで解決できないので、ここに溜める</summary>
    struct LoadContext {
        std::unordered_map<EntityHandle, EntityHandle> savedToCreated; // 保存時のハンドル -> 実際のハンドル
        std::vector<std::pair<EntityHandle, EntityHandle>> parents; // {作った子, 保存されていた親}
    };
    static Entity* BuildEntityInBatch(Scene* _scene, const nlohmann::json& _entityJson, HandleAssignMode _handleMode, LoadContext& _context);
    static void ResolveParents(Scene* _scene, const LoadContext& _context);

    /// <summary>
    /// 子 Entity(JSON の "Children")を構築して _parent の子にし、親の ModelMeshRenderer が持つ
    /// 「子 Entity のハンドル」を、実際に作られたハンドルへ付け替える(HandleAssignMode::GenerateNew では保存時のハンドルと変わるため)。
    /// </summary>
    static void LoadChildren(Scene* _scene, const EntityHandle& _parent, const nlohmann::json& _childrenJson, HandleAssignMode _handleMode, LoadContext& _context);

    static void LoadSystems(Scene* _scene, const nlohmann::json& _systemsJson, const nlohmann::json& _catActivityJson);
    static void LoadEntities(Scene* _scene, const nlohmann::json& _entitiesJson, HandleAssignMode _handleMode);

    /// <summary>
    /// 2段階で読む: 先に全型の mask を確定して Archetype へ1回で入れ(型ごとに逐次追加すると Archetype 間の移動が型の数だけ起きる)、
    /// 全型の値を読み込んでから、全型の initialize_ を呼ぶ(initialize_ が他の型を参照しても、読み込み済みの値が見える)。
    /// 旧形式の配列は先頭だけを使い、2個以上なら LOG_WARN。"Handle" キー(旧 ComponentHandle)は無視する。
    /// </summary>
    static void LoadEntityComponents(Scene* _scene, const EntityHandle& _entity, const nlohmann::json& _componentsJson, LoadContext& _context);
};

} // namespace OriGine
