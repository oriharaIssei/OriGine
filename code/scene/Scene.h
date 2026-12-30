#pragma once

/// stl
#include <memory>
#include <string>

/// engine
// directX12
#include "directX12/raytracing/RaytracingScene.h"

/// ECS
// entity
#include "entity/EntityRepository.h"
// component
#include "component/ComponentRepository.h"

/// logger
#include <logger/Logger.h>

/// DLL境界
#include "OriGineApi.h"

namespace OriGine {
class InstancedMeshManager;

/// engine
class SceneManager;
// directX12
class RenderTexture;
// input
class KeyboardInput;
class MouseInput;
class GamepadInput;

/// ECS
// system
class SystemRunner;
class ISystem;
// transform
class TransformHierarchy;
class TransformSystem;

/// <summary>
/// ゲーム内の 1 つの場面 (シーン) を表すクラス.
/// エンティティ、コンポーネント、システムなどの ECS リソースを所有し、そのライフサイクルと入出力を管理する.
/// </summary>
class ORIGINE_API Scene final {
    friend class SceneFactory;
    friend class SceneSerializer;

public:
    /// <summary>
    /// 指定した名前でシーンを構築する.
    /// </summary>
    /// <param name="_name">シーンの識別名</param>
    /// <param name="_chunkAllocator">ECSのChunk管理用アロケータ. 既定値を持たない必須引数で、渡し忘れをコンパイル時に検出するため</param>
    Scene(const ::std::string& _name, ChunkAllocator* _chunkAllocator);
    ~Scene();

    /// <summary>
    /// シーンの初期化を行う. 初期エンティティの生成などが含まれる.
    /// </summary>
    void Initialize();

    /// <summary>
    /// シーンの毎フレームの更新処理を行う. システムの実行やエンティティの削除予約処理が含まれる.
    /// </summary>
    void Update();

    /// <summary>
    /// シーンの描画処理を行う.
    /// </summary>
    void Render();

    /// <summary>
    /// シーンの終了処理を行い、ECS リソースをクリーンアップする.
    /// </summary>
    void Finalize();

    /// <summary>
    /// ECS (Entity, Component, System) 関連のストレージを初期化する.
    /// </summary>
    void InitializeECS();

    /// <summary>
    /// 描画結果を格納するメインのレンダーターゲット (SceneView) を初期化する.
    /// </summary>
    void InitializeSceneView();

    /// <summary>
    /// レイトレーシングシーンを初期化する.
    /// </summary>
    void InitializeRaytracingScene();

    /// <summary>
    /// 前フレームまでに削除予約されたエンティティを物理的に削除する.
    /// </summary>
    void ExecuteDeleteEntities();

    /// <summary>
    /// レイトレーシングシーンの更新を行う.
    /// 1フレーム中に一度だけ呼ばれる.
    /// </summary>
    void UpdateRaytracingScene(InstancedMeshManager* _instancing = nullptr);

    /// <summary>全 Entity のワールド行列を作り直す。Update 内の2回の他に、Update を通らず姿勢が変わる所で呼ぶ</summary>
    void UpdateTransforms();

protected:
    /// <summary>
    /// レイトレーシングで使用するメッシュを登録する.
    /// </summary>
    void DispatchMeshForRaytracing(const InstancedMeshManager* _instancing);

protected:
    /// <summary>このシーンを管理しているシーンマネージャーへのポインタ</summary>
    SceneManager* sceneManager_ = nullptr;

    /// <summary>シーンの識別名</summary>
    ::std::string name_ = "NULL";
    /// <summary>シーン固有の描画バッファ</summary>
    ::std::unique_ptr<RenderTexture> sceneView_ = nullptr;

    std::unique_ptr<DxCommand> dxCommand_ = nullptr; // シーン専用の描画コマンド発行用オブジェクト

    /// <summary>エンティティのストレージ</summary>
    ::std::unique_ptr<EntityRepository> entityRepository_ = nullptr;
    /// <summary>コンポーネントのストレージ</summary>
    ::std::unique_ptr<ComponentRepository> componentRepository_ = nullptr;
    /// <summary>システムの実行管理</summary>
    ::std::unique_ptr<SystemRunner> systemRunner_ = nullptr;
    /// <summary>座標の親子と深さ</summary>
    ::std::unique_ptr<TransformHierarchy> transformHierarchy_ = nullptr;
    /// <summary>ワールド行列の計算</summary>
    ::std::unique_ptr<TransformSystem> transformSystem_ = nullptr;

    /// <summary>レイトレーシング用シーン情報の管理オブジェクト</summary>
    std::unique_ptr<RaytracingScene> raytracingScene_ = nullptr;

    std::vector<RaytracingMeshEntry> meshForRaytracing_{}; // レイトレーシング用メッシュのエントリ
    std::vector<RayTracingInstance> rayTracingInstances_{}; // レイトレーシングインスタンス

    // --- Input Devices (Engine から供給される) ---
    KeyboardInput* keyInput_ = nullptr;
    MouseInput* mouseInput_  = nullptr;
    GamepadInput* padInput_  = nullptr;

    ChunkAllocator* chunkAllocator_ = nullptr; // ECSのChunk管理用のChunkAllocatorへのポインタ

    /// <summary>現在のフレーム末尾で削除される予定のエンティティハンドルリスト</summary>
    ::std::list<EntityHandle> deleteEntities_;

    /// <summary>シーンがアクティブ (動作中) かどうか</summary>
    bool isActive_ = false;

public:
    /// <summary>シーンがアクティブ状態か取得する.</summary>
    bool IsActive() const { return isActive_; }
    /// <summary>シーンのアクティブ状態を設定する.</summary>
    void SetActive(bool _isActive) { isActive_ = _isActive; }

    /// <summary>レイトレーシングシーンを取得する.</summary>
    const RaytracingScene* GetRaytracingScene() const { return raytracingScene_.get(); }
    /// <summary>レイトレーシングシーンを取得する (非 const 版).</summary>
    RaytracingScene* GetRaytracingSceneRef() { return raytracingScene_.get(); }

    /// <summary>シーンマネージャーを取得する.</summary>
    SceneManager* GetSceneManager() const { return sceneManager_; }
    /// <summary>シーンマネージャーを設定する.</summary>
    void SetSceneManager(SceneManager* _sceneManager) { sceneManager_ = _sceneManager; }


    /// <summary>ChunkAllocatorを取得する.</summary>
    ChunkAllocator* GetChunkAllocator() const{
        return chunkAllocator_;
    }

    /// <summary>キーボード入力オブジェクトを取得する.</summary>
    KeyboardInput* GetKeyboardInput() const { return keyInput_; }
    /// <summary>マウス入力オブジェクトを取得する.</summary>
    MouseInput* GetMouseInput() const { return mouseInput_; }
    /// <summary>ゲームパッド入力オブジェクトを取得する.</summary>
    GamepadInput* GetGamepadInput() const { return padInput_; }

    /// <summary>シーンで使用する入力デバイスを一括設定する.</summary>
    void SetInputDevices(KeyboardInput* _keyInput, MouseInput* _mouseInput, GamepadInput* _padInput) {
        keyInput_   = _keyInput;
        mouseInput_ = _mouseInput;
        padInput_   = _padInput;
    }

    /// <summary>シーン名を取得する.</summary>
    const ::std::string& GetName() const { return name_; }
    /// <summary>シーンの描画結果を保持するレンダーターゲットを取得する.</summary>
    RenderTexture* GetSceneView() const { return sceneView_.get(); }

    /// <summary>エンティティリポジトリを取得する.</summary>
    const EntityRepository* GetEntityRepository() const;
    /// <summary>エンティティリポジトリを取得する (非 const 版).</summary>
    EntityRepository* GetEntityRepositoryRef();

    /// <summary>コンポーネントリポジトリを取得する.</summary>
    const ComponentRepository* GetComponentRepository() const;
    /// <summary>コンポーネントリポジトリを取得する (非 const 版).</summary>
    ComponentRepository* GetComponentRepositoryRef();

    /// <summary>座標の親子関係を取得する.</summary>
    const TransformHierarchy* GetTransformHierarchy() const { return transformHierarchy_.get(); }
    /// <summary>座標の親子関係を取得する (非 const 版).</summary>
    TransformHierarchy* GetTransformHierarchyRef() { return transformHierarchy_.get(); }

    /// <summary>システムランナーを取得する.</summary>
    const SystemRunner* GetSystemRunner() const;
    /// <summary>システムランナーを取得する (非 const 版).</summary>
    SystemRunner* GetSystemRunnerRef();

    /// <summary>
    /// 指定したエンティティを削除予約リストに加える. 実際の削除はフレームの最後に行われる.
    /// </summary>
    /// <param name="_entityId">削除するエンティティのハンドル</param>
    void AddDeleteEntity(const EntityHandle& _entityId);

    // --- Entity Operation Helpers ---

    /// <summary>
    /// ハンドルからエンティティの実体を取得する.
    /// </summary>
    Entity* GetEntity(const EntityHandle& _handle) const;

    /// <summary>
    /// 指定したデータ型を持つユニークエンティティ (シーン内に一つだけ存在することが保証されるもの) を取得する.
    /// </summary>
    EntityHandle GetUniqueEntity(const ::std::string& _dataType) const;

    /// <summary>
    /// 新しいエンティティをシーンに生成する.
    /// </summary>
    /// <param name="_dataType">生成するエンティティの種類 (文字列識別子)</param>
    /// <param name="_isUnique">ユニークエンティティとして登録するかどうか</param>
    /// <returns>生成されたエンティティのハンドル</returns>
    EntityHandle CreateEntity(const ::std::string& _dataType, bool _isUnique = false);

    /// <summary>
    /// 保存した ArcheType(型の組み合わせ)から Entity を1つ作る。値は全て既定値。
    /// 呼ぶたびにファイルを読むので、大量生成やフレーム中の生成には向かない
    /// </summary>
    /// <returns>使えない ArcheType なら無効な Handle</returns>
    EntityHandle CreateEntityFromArchetype(const ::std::string& _archetypeName, const ::std::string& _entityName);

    /// <summary>
    /// 既存のエンティティをユニークエンティティとしてシーンに登録する.
    /// </summary>
    bool RegisterUniqueEntity(Entity* _entity);
    /// <summary>
    /// ユニークエンティティの登録を解除する.
    /// </summary>
    bool UnregisterUniqueEntity(Entity* _entity);

    // --- Component Operation Helpers ---
    // 1 Entity につき同じ型は1個。旧 API の「同型複数(_index / GetComponents)」と ComponentHandle は廃止した。
    // Component の実体は Archetype の Chunk 上にあり、Component の追加・削除は Entity を別の Archetype へ移す。
    // そのため取得したポインタは、同じ Entity への AddComponent / RemoveComponent、および同じ Archetype の
    // Entity の削除で無効になる(Chunk 内の位置が変わるため)。保持せず、使う都度引くこと。

    /// <summary>
    /// 指定したエンティティから特定の型を持つコンポーネントを取得する.
    /// 持たない型は静かに nullptr を返す(ログなし)。
    /// </summary>
    /// <typeparam name="ComponentType">取得したいコンポーネントの型</typeparam>
    /// <param name="_handle">エンティティハンドル</param>
    /// <returns>コンポーネントへのポインタ. 存在しない場合は nullptr</returns>
    template <IsComponent ComponentType>
    ComponentType* GetComponent(const EntityHandle& _handle) const;

    /// <summary>世代付き参照版。古い参照・持たない型は静かに nullptr</summary>
    template <IsComponent ComponentType>
    ComponentType* GetComponent(EntityRef _ref) const;

    /// <summary>エンティティが特定の型のコンポーネントを持つか.</summary>
    template <IsComponent ComponentType>
    bool HasComponent(const EntityHandle& _handle) const;

    /// <summary>
    /// 型IDで指定したコンポーネントの先頭アドレスを取得する(型を知らない呼び出し側用). 持たなければ nullptr.
    /// </summary>
    void* GetComponentRaw(const EntityHandle& _handle, ComponentTypeId _typeId) const;

    /// <summary>
    /// エンティティが持つコンポーネント型の集合を取得する. Archetype に入っていなければ空.
    /// </summary>
    ComponentMask GetComponentMask(const EntityHandle& _handle) const;

    /// <summary>
    /// 型名を指定してエンティティにコンポーネントを追加する(既定構築 + Initialize).
    /// </summary>
    bool AddComponent(const ::std::string& _compTypeName, const EntityHandle& _handle);

    /// <summary>
    /// テンプレート引数で指定した型のコンポーネントをエンティティに追加する(既定構築 + Initialize).
    /// </summary>
    template <IsComponent ComponentType>
    bool AddComponent(const EntityHandle& _handle);

    /// <summary>
    /// 型 ComponentType を持つ全エンティティを走査する. _fn(const EntityHandle&, ComponentType&).
    /// _fn の中で Component の追加・削除をしてはいけない(Archetype 間の移動で走査が壊れる).
    /// </summary>
    template <IsComponent ComponentType, typename Fn>
    void ForEachComponent(Fn&& _fn) {
        componentRepository_->ForEachComponent<ComponentType>(*entityRepository_, std::forward<Fn>(_fn));
    }

    /// <summary>
    /// 複数の型のコンポーネントを、Archetype への1回の配置でまとめて追加する(既定構築 + 全型の Initialize).
    /// 型ごとに AddComponent を重ねると Archetype 間の移動が型の数だけ起きるため、型の集合(mask)を先に確定してから入れる。
    /// エンティティがまだ Component を1つも持っていないことが条件(持っていれば false).
    /// </summary>
    template <IsComponent... ComponentTypes>
    bool AddComponents(const EntityHandle& _handle);

    /// <summary>AddComponents の本体. mask に立っている型を全て既定構築して配置する.</summary>
    bool AddComponentsByMask(const ComponentMask& _mask, const EntityHandle& _handle);

    /// <summary>
    /// 型IDで指定したコンポーネントをエンティティに追加する(既定構築 + Initialize).
    /// </summary>
    bool AddComponentById(ComponentTypeId _typeId, const EntityHandle& _handle);

    /// <summary>
    /// エンティティから指定した型のコンポーネントを削除する(Finalize してから外す).
    /// </summary>
    bool RemoveComponent(const ::std::string& _compTypeName, const EntityHandle& _handle);

    /// <summary>
    /// エンティティから指定した型のコンポーネントを削除する(テンプレート版).
    /// </summary>
    template <IsComponent ComponentType>
    bool RemoveComponent(const EntityHandle& _handle);

    /// <summary>
    /// エンティティから型IDで指定したコンポーネントを削除する.
    /// </summary>
    bool RemoveComponentById(ComponentTypeId _typeId, const EntityHandle& _handle);

    // --- System Operation Helpers ---

    /// <summary>
    /// 型名を指定して、シーンに登録されているシステムを取得する.
    /// </summary>
    ::std::shared_ptr<ISystem> GetSystem(const ::std::string& _systemTypeName) const;

    /// <summary>
    /// 新しいシステムをシーンに登録する.
    /// </summary>
    /// <param name="_systemTypeName">登録するシステムの型名</param>
    /// <param name="_priority">更新の優先順位 (数値が大きいほど後で実行)</param>
    /// <param name="_activity">初期状態でアクティブかどうか</param>
    bool RegisterSystem(const ::std::string& _systemTypeName, int32_t _priority = 0, bool _activity = true);

    /// <summary>
    /// 登録済みのシステムをシーンから解除する.
    /// </summary>
    bool UnregisterSystem(const ::std::string& _systemTypeName);
};

template <IsComponent ComponentType>
inline ComponentType* Scene::GetComponent(const EntityHandle& _handle) const {
    // 無効なハンドルでもログは出さない: 持たない型の問い合わせは通常の使い方で、毎フレーム呼ばれうる
    return componentRepository_->GetComponent<ComponentType>(*entityRepository_, _handle);
}

template <IsComponent ComponentType>
inline ComponentType* Scene::GetComponent(EntityRef _ref) const {
    return componentRepository_->GetComponent<ComponentType>(*entityRepository_, _ref);
}

template <IsComponent ComponentType>
inline bool Scene::HasComponent(const EntityHandle& _handle) const {
    return componentRepository_->HasComponent<ComponentType>(*entityRepository_, _handle);
}

template <IsComponent ComponentType>
inline bool Scene::AddComponent(const EntityHandle& _handle) {
    return AddComponentById(GetComponentTypeId<std::remove_cvref_t<ComponentType>>(), _handle);
}

template <IsComponent... ComponentTypes>
inline bool Scene::AddComponents(const EntityHandle& _handle) {
    ComponentMask mask;
    (mask.set(GetComponentTypeId<std::remove_cvref_t<ComponentTypes>>()), ...);
    return AddComponentsByMask(mask, _handle);
}

template <IsComponent ComponentType>
inline bool Scene::RemoveComponent(const EntityHandle& _handle) {
    return RemoveComponentById(GetComponentTypeId<std::remove_cvref_t<ComponentType>>(), _handle);
}
} // namespace OriGine
