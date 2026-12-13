#pragma once

/// stl
#include <algorithm>
#include <vector>

/// ECS
// entity
#include "entity/Entity.h"
#include "entity/EntityHandle.h"
// component
#include "component/ComponentRepository.h"
// system
#include "system/SystemCategory.h"

/// util
#include "deltaTime/DeltaTimer.h"

/// DLL境界
#include "OriGineApi.h"

namespace OriGine {

	class Scene;
	class EntityRepository;

	/// <summary>
	/// システムの基底インターフェース
	/// </summary>
	class ORIGINE_API ISystem{
	public:
		/// <summary>
		/// コンストラクタ
		/// </summary>
		/// <param name="_category">システムの実行カテゴリ</param>
		/// <param name="_priority">同一カテゴリ内での実行優先順位（昇順）</param>
		ISystem(SystemCategory _category,int32_t _priority = 0)
			: category_(_category),priority_(_priority){}

		/// <summary>
		/// デストラクタ
		/// </summary>
		virtual ~ISystem() = default;

		/// <summary>
		/// 初期化処理
		/// </summary>
		virtual void Initialize() = 0;
		/// <summary>
		/// 終了処理
		/// </summary>
		virtual void Finalize() = 0;

		/// <summary>
		/// 更新処理
		/// </summary>
		virtual void Run();
		/// <summary>
		/// 編集処理
		/// </summary>
		virtual void Edit();

	public:
		/// <summary>
		/// Run() から呼ばれる処理。
		/// 対象 Entity は登録(entities_)ではなく持っているコンポーネントで決まる(QuerySystem / QueryDetail::ForEachRow)ので、
		/// 基底は何もしない
		/// </summary>
		virtual void Update(){}

		//==========================================
		// ECS Accessors (Handle based)
		//==========================================
		/// <summary>
		/// エンティティを生成する
		/// </summary>
		/// <param name="_dataType">エンティティのデータタイプ</param>
		/// <param name="_isUnique">ユニークなエンティティとして登録するか</param>
		/// <returns>作成されたエンティティのハンドル</returns>
		EntityHandle CreateEntity(const std::string& _dataType,bool _isUnique = false);

		/// <summary>
		/// エンティティを取得する
		/// </summary>
		/// <param name="_entity">対象のエンティティハンドル</param>
		/// <returns>エンティティのポインタ (存在しない場合はnullptr)</returns>
		Entity* GetEntity(const EntityHandle& _entity);

		/// <summary>
		/// ユニークエンティティを取得する (存在しない場合は空のハンドルを返す)
		/// </summary>
		/// <param name="_dataType">取得するエンティティのタイプ名</param>
		/// <returns>取得したエンティティのハンドル</returns>
		EntityHandle GetUniqueEntity(const std::string& _dataType);

		/// <summary>
		/// コンポーネントを取得する(1 Entity につき同じ型は1個)。持たない型は静かに nullptr を返す(ログなし)。
		/// 取得したポインタは、同じ Entity への Add/RemoveComponent や Entity の削除で無効になるので保持しない。
		/// </summary>
		/// <typeparam name="ComponentType">コンポーネントの型</typeparam>
		/// <param name="_handle">対象のエンティティハンドル</param>
		/// <returns>コンポーネントのポインタ</returns>
		template <IsComponent ComponentType>
		ComponentType* GetComponent(const EntityHandle& _handle);

		/// <summary>世代付き参照版。古い参照・持たない型は静かに nullptr</summary>
		template <IsComponent ComponentType>
		ComponentType* GetComponent(EntityRef _ref);

		/// <summary>
		/// EntityId から世代付き参照を作る。QuerySystem の UpdateEntity(EntityId, ...) の中で、
		/// 同じ Entity の他のコンポーネントを GetComponent(EntityRef) で引くときに使う(uuid のハッシュ引きを挟まない)
		/// </summary>
		EntityRef GetEntityRef(EntityId _id) const{ return entityRepository_->GetRef(_id); }

		/// <summary>
		/// EntityId から EntityHandle を引く。ログ出力や、Handle しか受け取らない API(他システムへの受け渡し等)用。
		/// 生きていない Id なら無効なハンドルを返す
		/// </summary>
		EntityHandle GetEntityHandle(EntityId _id) const{
			const Entity* entity = entityRepository_->GetEntity(entityRepository_->GetRef(_id));
			return entity ? entity->GetHandle() : EntityHandle{};
		}

		/// <summary>
		/// 型 ComponentType を持つ全 Entity を走査する。
		/// _fn(const EntityHandle&, ComponentType&)。_fn の中で Component の追加・削除をしてはいけない。
		/// </summary>
		template <IsComponent ComponentType,typename Fn>
		void ForEachComponent(Fn&& _fn);

		/// <summary>型 ComponentType を持つ Entity が1つでもあるか</summary>
		template <IsComponent ComponentType>
		bool HasAnyComponent() const;

		/// <summary>
		/// コンポーネントを追加する(既定構築 + Initialize)
		/// </summary>
		/// <typeparam name="ComponentType">コンポーネントの型</typeparam>
		/// <param name="_entity">対象のエンティティハンドル</param>
		/// <returns>追加できたら true</returns>
		template <IsComponent ComponentType>
		bool AddComponent(const EntityHandle& _entity);

		/// <summary>
		/// コンポーネントを追加する(型名指定。既定構築 + Initialize)
		/// </summary>
		/// <param name="_entity">対象のエンティティハンドル</param>
		/// <param name="_typeName">型名</param>
		/// <returns>追加できたら true</returns>
		bool AddComponent(const EntityHandle& _entity,const ::std::string& _typeName);

	private:
		/// <summary>型IDで追加する本体(Scene が完全型である .cpp に置くため非テンプレート)</summary>
		bool AddComponentById(const EntityHandle& _entity,ComponentTypeId _typeId);

	protected:
		/// <summary>
		/// 旧: システムへの明示登録の一覧。どのシステムももう読まない(対象はコンポーネントで決まる)。
		/// エディタの「+ System」UI が AddEntity / RemoveEntity で書き込み、Edit() が表示するためだけに残っている。
		/// エディタ側の整理とあわせて削除する
		/// </summary>
		std::vector<EntityHandle> entities_;

	#ifndef _RELEASE
		DeltaTimer deltaTimer_;
	#endif

	private:
		Scene* scene_                             = nullptr;
		EntityRepository* entityRepository_       = nullptr;
		ComponentRepository* componentRepository_ = nullptr;

		SystemCategory category_;
		int32_t priority_ = 0;
		bool isActive_    = false;

		// プロファイラ表示用のシステム型名. SystemRunner::RegisterSystem で設定される.
		::std::string systemTypeName_;

	public:
		//==========================================
		// accessor
		//==========================================
		/// <summary>
		/// 所属するSceneを取得する
		/// </summary>
		/// <returns>Sceneへのポインタ</returns>
		Scene* GetScene() const{ return scene_; }
		/// <summary>
		/// 所属Sceneの ComponentRepository を取得する(QuerySystem が Archetype を走査するため)
		/// </summary>
		ComponentRepository* GetComponentRepository() const{ return componentRepository_; }
		/// <summary>
		/// 所属するSceneを設定する
		/// </summary>
		/// <param name="_scene">所属させるScene</param>
		void SetScene(Scene* _scene);

		/// <summary>
		/// カテゴリを取得する
		/// </summary>
		/// <returns>SystemCategoryの値</returns>
		SystemCategory GetCategory() const{ return category_; }

		/// <summary>
		/// 登録されているEntityHandleリストを取得する
		/// </summary>
		/// <returns>EntityHandleのリストへの参照</returns>
		const std::vector<EntityHandle>& GetEntities() const{ return entities_; }
		/// <summary>
		/// 登録されているEntity数を取得する
		/// </summary>
		/// <returns>Entity数</returns>
		int32_t GetEntityCount() const{ return static_cast<int32_t>(entities_.size()); }

		/// <summary>
		/// 特定のEntityがシステムに登録されているか
		/// </summary>
		/// <param name="_entity">対象のエンティティハンドル</param>
		/// <returns>登録されていればtrue</returns>
		bool HasEntity(const EntityHandle& _entity) const{
			return std::find_if(
				entities_.begin(),
				entities_.end(),
				[&](const EntityHandle& e){ return e.uuid == _entity.uuid; })
				!= entities_.end();
		}

		/// <summary>
		/// Entityをシステムに登録する
		/// </summary>
		/// <param name="_entity">登録するエンティティハンドル</param>
		void AddEntity(const EntityHandle& _entity){
			if(!HasEntity(_entity)){
				entities_.push_back(_entity);
			}
		}

		/// <summary>
		/// Entityをシステムから除外する
		/// </summary>
		/// <param name="_entity">除外するエンティティハンドル</param>
		void RemoveEntity(const EntityHandle& _entity){
			entities_.erase(
				std::remove_if(
				entities_.begin(),
				entities_.end(),
				[&](const EntityHandle& e){ return e.uuid == _entity.uuid; }),
				entities_.end());
		}

		/// <summary>
		/// 全てのEntityをシステムから除外する
		/// </summary>
		void ClearEntities(){
			entities_.clear();
		}

		/// <summary>
		/// 更新優先度を設定する
		/// </summary>
		/// <param name="_priority">優先度の値 (昇順に実行)</param>
		void SetPriority(int32_t _priority){ priority_ = _priority; }
		/// <summary>
		/// 更新優先度を取得する
		/// </summary>
		/// <returns>優先度の値</returns>
		int32_t GetPriority() const{ return priority_; }

		/// <summary>
		/// システムがアクティブかどうかを取得する
		/// </summary>
		/// <returns>アクティブならtrue</returns>
		bool IsActive() const{ return isActive_; }
		/// <summary>
		/// システムのアクティブ状態を設定する
		/// </summary>
		/// <param name="_isActive">アクティブにするならtrue</param>
		void SetIsActive(bool _isActive){ isActive_ = _isActive; }

		/// <summary>
		/// プロファイラ表示用のシステム型名を設定する(SystemRunnerが登録時に設定する)
		/// </summary>
		/// <param name="_name">システムの型名</param>
		void SetSystemTypeName(const ::std::string& _name){ systemTypeName_ = _name; }
		/// <summary>
		/// プロファイラ表示用のシステム型名を取得する
		/// </summary>
		/// <returns>システムの型名</returns>
		const ::std::string& GetSystemTypeName() const{ return systemTypeName_; }
	};

	template <IsComponent ComponentType>
	inline ComponentType* ISystem::GetComponent(EntityRef _ref){
		return componentRepository_->GetComponent<ComponentType>(*entityRepository_,_ref);
	}

	template <IsComponent ComponentType>
	inline ComponentType* ISystem::GetComponent(const EntityHandle& _handle){
		// 持たない型の問い合わせは通常の使い方(CollisionCheckSystem が毎フレーム行う)なので、ログは出さない
		return componentRepository_->GetComponent<ComponentType>(*entityRepository_,_handle);
	}

	template <IsComponent ComponentType,typename Fn>
	inline void ISystem::ForEachComponent(Fn&& _fn){
		componentRepository_->ForEachComponent<ComponentType>(*entityRepository_,std::forward<Fn>(_fn));
	}

	template <IsComponent ComponentType>
	inline bool ISystem::HasAnyComponent() const{
		return componentRepository_->HasAnyComponent<ComponentType>();
	}

	template <IsComponent ComponentType>
	inline bool ISystem::AddComponent(const EntityHandle& _entity){
		return AddComponentById(_entity,GetComponentTypeId<std::remove_cvref_t<ComponentType>>());
	}

	// Systemを継承しているかどうか
	template <typename T>
	concept IsSystem = ::std::is_base_of<ISystem,T>::value;

} // namespace OriGine
