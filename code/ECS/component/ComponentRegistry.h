#pragma once

/// stl
#include <algorithm>
#include <string>
#include <string_view>
#include <type_traits>
#include <unordered_map>
#include <vector>

/// ECS
// component
#include "ComponentInfoRegistry.h"
#include "ComponentSerialize.h"
#include "ComponentTypeId.h"
#include "IComponent.h"

/// externals
#include "logger/Logger.h"
/// DLL境界
#include "OriGineApi.h"

namespace OriGine {

	/// <summary>
	/// Component Registry
	/// ComponentTypeは EXEにおいて一意であり、
	/// Sceneで実際に使用される実体は Archetype の Chunk に格納される。
	/// ここが保持するのは「型名(文字列) <-> 型ID」の対応表と登録済み型名の一覧のみで、実データは持たない。
	/// 型ごとの生メモリ操作(構築・破棄・移動・Initialize/Finalize・JSON)は ComponentInfo に詰めて
	/// ComponentInfoRegistry へ登録する(型を知らない呼び出し側が型IDから引くため)。
	/// </summary>
	class ORIGINE_API ComponentRegistry final{
	public:
		/// <summary>
		/// シングルトンインスタンスを取得する
		/// </summary>
		static ComponentRegistry* GetInstance();

		/// <summary>
		/// ComponentType の型IDを確定させ、ComponentInfo(関数ポインタ表)を ComponentInfoRegistry へ登録する
		/// </summary>
		template <IsComponent ComponentType>
		void RegisterComponent();

		/// <summary>
		/// 型名に対応する型IDを返す。未採番なら新たに採番する。
		/// 採番はプロセス内で一意・0始まり・密(Phase 5 のビットマスクがビット位置として使えること)。
		/// </summary>
		/// <param name="_typeName">コンポーネントの型名</param>
		/// <returns>型ID。上限に達していれば kInvalidComponentTypeId</returns>
		uint32_t AcquireTypeId(const std::string& _typeName);

		/// <summary>
		/// 型名に対応する型IDを返す。未採番でも採番しない(問い合わせだけしたい経路用)。
		/// </summary>
		/// <returns>型ID。未採番なら kInvalidComponentTypeId</returns>
		uint32_t FindTypeId(const std::string& _typeName) const;

		/// <summary>
		/// 型IDから型名を逆引きする(エディタ表示・シリアライズ用の低頻度パス)。
		/// </summary>
		/// <returns>型名。範囲外なら空文字列</returns>
		const std::string& GetTypeName(uint32_t _typeId) const;

		/// <summary>採番済みのコンポーネント型の数</summary>
		uint32_t GetTypeCount() const{ return static_cast<uint32_t>(idToTypeName_.size()); }


	private:
		ComponentRegistry();
		~ComponentRegistry();
		ComponentRegistry(const ComponentRegistry&)            = delete;
		ComponentRegistry& operator=(const ComponentRegistry&) = delete;

	private:
		// 型名 <-> 型ID の対応表。型IDは「型の identity」であり、ComponentRepository の
		// vector の添字としてそのまま使われる。シーンごとの位置ではないので、シーンを作り直しても
		// 配列から要素を消しても意味が変わらない。
		//
		// 採番は実行時の呼び出し順で決まるため、この値をファイルへ書き出してはならない。
		// シリアライズは型名のままで行い、idToTypeName_ は逆引き専用に使う。
		std::unordered_map<std::string,uint32_t> typeNameToId_;
		std::vector<std::string> idToTypeName_; // 添字 = 型ID


		// ComponentRegistry 自身はコンポーネントではなくシングルトンなので、この配列を無条件にしても
		// test.ps1 -Suite layout が見ているコンポーネント型の sizeof/alignof には影響しない。
		// push_back は RegisterComponent<T>() の中(起動時に数回)でのみ呼ばれ、計測対象のフレームには乗らない。
		std::vector<std::string> componentTypeNames_; // 登録済みComponent型名の一覧(エディタ表示用)

	public:
		/// <summary>
		/// 登録済みComponent型名の一覧を取得する(エディタ表示用)
		/// </summary>
		/// <returns>登録済み型名の一覧</returns>
		const std::vector<std::string>& GetComponentTypeNames() const{
			return componentTypeNames_;
		}

		/// <summary>
		/// 指定した型名のコンポーネントが RegisterComponent 済みか(型名指定版。エディタ・テスト用の低頻度パス)
		/// </summary>
		bool IsComponentRegistered(const std::string& _typeName) const{
			return std::find(componentTypeNames_.begin(),componentTypeNames_.end(),_typeName) != componentTypeNames_.end();
		}
		/// <summary>
		/// 指定した型が RegisterComponent 済みか(型指定版)
		/// </summary>
		template <IsComponent ComponentType>
		bool IsComponentRegistered() const{
			return IsComponentRegistered(nameof<ComponentType>());
		}
	};

	/// <summary>
	/// 型 T の ComponentInfo(関数ポインタ表)を組み立てる。登録(RegisterComponent)に加え、
	/// グローバルな登録表を汚したくないテストが、登録と同じ関数ポインタを直接使うために公開している。
	/// 呼ぶ前に ComponentTypeIdStorage<T>::id_ が確定していること(RegisterComponent / GetComponentTypeId<T>())。
	/// </summary>
	template <IsComponent ComponentType>
	ComponentInfo MakeComponentInfo(){
		ComponentInfo info = {ComponentTypeIdStorage<ComponentType>::id_,sizeof(ComponentType),alignof(ComponentType)};
		info.construct_ = [](void* _ptr){ new(_ptr) ComponentType(); };
		info.destruct_ = [](void* _ptr)noexcept{ static_cast<ComponentType*>(_ptr)->~ComponentType(); };
		info.move_ = [](void* _dst,void* _src)noexcept{ new(_dst) ComponentType(std::move(*static_cast<ComponentType*>(_src))); };

		// Initialize / Finalize / JSON は型ごとに有無が違いうるので requires で振り分け、無い型は nullptr のままにする
		if constexpr(requires(ComponentType& _c,Scene* _s,const EntityHandle& _h){ _c.Initialize(_s,_h); }){
			info.initialize_ = [](void* _ptr,Scene* _scene,const EntityHandle& _entity){ static_cast<ComponentType*>(_ptr)->Initialize(_scene,_entity); };
		}
		if constexpr(requires(ComponentType& _c){ _c.Finalize(); }){
			info.finalize_ = [](void* _ptr){ static_cast<ComponentType*>(_ptr)->Finalize(); };
		}
		if constexpr(kUsesDescriptorSerialization<ComponentType> || requires(const ComponentType& _c){ nlohmann::json(_c); }){
			info.toJson_ = [](const void* _ptr,nlohmann::json& _out){ _out = SerializeComponentValue(*static_cast<const ComponentType*>(_ptr)); };
		}
		if constexpr(kUsesDescriptorSerialization<ComponentType> || requires(const nlohmann::json& _j){ _j.get<ComponentType>(); }){
			info.fromJson_ = [](const nlohmann::json& _in,void* _ptr){ DeserializeComponentValue(_in,*static_cast<ComponentType*>(_ptr)); };
		}
		info.isAppType_ = std::string_view(typeid(ComponentType).name()).find("OriGine::") == std::string_view::npos;
		return info;
	}

	template <IsComponent ComponentType>
	void ComponentRegistry::RegisterComponent(){
		// noexcept までは要求しない: MSVC の std::unordered_map / std::list は move 構築でセンチネルを確保するため noexcept にならず、
		// コライダー(衝突状態の unordered_map を持つ)が登録できなくなる。Chunk 内の move_ は noexcept の関数ポインタとして
		// 登録するので、確保失敗(bad_alloc)時は例外が伝播せず terminate する(Chunk の途中状態を残さないための割り切り)。
		static_assert(std::is_move_constructible_v<ComponentType>,"コンポーネントにはムーブ(またはコピー)構築が必要です。");
		static_assert(std::is_nothrow_destructible_v<ComponentType>,"コンポーネントにはnoexceptなデストラクタが必要です。");

		static std::string typeName = nameof<ComponentType>();
		if(IsComponentRegistered(typeName)){
			// 二重登録は上書きされるだけなので警告のみ出す
			LOG_WARN("以下の型が既に登録されています: {}",typeName);
		} else{
			componentTypeNames_.push_back(typeName);
		}

		// 型IDはここで確定させる。FrameWork の明示的な登録リストから1回だけ呼ばれるので採番順が決定的になり、
		// 静的初期化子による自己登録(このビルドではリンカに捨てられる)を使わずに済む。
		ComponentTypeIdStorage<ComponentType>::id_ = AcquireTypeId(typeName);

		ComponentInfoRegistry::RegisterComponentInfo(ComponentTypeIdStorage<ComponentType>::id_,MakeComponentInfo<ComponentType>());
	}

	/// <summary>
	/// コンポーネント型 T の型IDを取得する(ホットパス用)。
	/// 初回だけ ComponentRegistry へ問い合わせ、以降は定数初期化された static からの素のロードで済む。
	/// RegisterComponent<T>() を通っていない型でも、ここで採番して以降は同じIDで扱えるようにしている
	/// (テンプレート版と型名指定版で挙動が食い違うと、かつてのように片方だけ nullptr を返して落ちるため)。
	/// </summary>
	template <IsComponent ComponentType>
	inline ComponentTypeId GetComponentTypeId(){
		ComponentTypeId& id = ComponentTypeIdStorage<ComponentType>::id_;
		if(id == kInvalidComponentTypeId){
			id = ComponentRegistry::GetInstance()->AcquireTypeId(nameof<ComponentType>());
		}
		return id;
	}

	// ComponentInfoRegistry.h から ComponentRegistry.h を include すると相互 include になるため、
	// GetComponentTypeId(ComponentRegistry に依存)が宣言された後のここで定義する。
	template <typename ComponentType>
	inline const ComponentInfo& ComponentInfoRegistry::GetComponentInfo(){
		return GetComponentInfo(GetComponentTypeId<ComponentType>());
	}

} // namespace OriGine
