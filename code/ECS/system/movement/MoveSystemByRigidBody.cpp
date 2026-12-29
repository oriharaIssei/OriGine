#include "MoveSystemByRigidBody.h"

/// Engine
#define ENGINE_INCLUDE
#include "EngineInclude.h"
#include "scene/Scene.h"
/// ECS
// component
#include "component/physics/Rigidbody.h"
#include "component/transform/TransformComponents.h"
// system
#include "system/transform/TransformHierarchy.h"

#include "logger/Logger.h"

/// stl
#include <algorithm>
#include <cfloat>
#include <cmath>

using namespace OriGine;

namespace {
/// <summary>Vec3f に下位 3 要素だけを足す(4 要素で書くと隣の行を壊すため)</summary>
void AddXYZ(Vec3f& _target,__m128 _value){
	const __m128 xy = _mm_loadl_pi(_mm_setzero_ps(),reinterpret_cast<const __m64*>(_target.v));
	const __m128 z  = _mm_load_ss(_target.v + 2);
	_mm_storel_pi(reinterpret_cast<__m64*>(_target.v),_mm_add_ps(xy,_value));
	_mm_store_ss(_target.v + 2,_mm_add_ss(z,_mm_movehl_ps(_value,_value)));
}
} // namespace

MoveSystemByRigidBody::MoveSystemByRigidBody(): ISystem(SystemCategory::Movement){}

/// <summary>
/// デストラクタ
/// </summary>
MoveSystemByRigidBody::~MoveSystemByRigidBody(){}

/// <summary>
/// 初期化処理
/// </summary>
void MoveSystemByRigidBody::Initialize(){}

/// <summary>
/// 終了処理
/// </summary>
void MoveSystemByRigidBody::Finalize(){}

/// <summary>
/// 親なし、親ありの順に全行を進める
/// </summary>
void MoveSystemByRigidBody::Update(){
	using namespace QueryDetail;
	ComponentRepository& repository = *GetComponentRepository();

	const DeltaTimer* timer = Engine::GetInstance()->GetDeltaTimer();
	const auto& names       = Rigidbody::GetLocalDeltaTimeNames();
	frameGravity_           = gravity_;
	deltaTimes_.assign(names.size(),timer->GetDeltaTime());
	for(size_t i = 1; i < names.size(); ++i){
		deltaTimes_[i] = timer->GetScaledDeltaTime(names[i]);
	}

	// 計算だけなら 1 万行を超えるまで分けなくてよいが、フレームで最初の並列処理なので、
	// ここで起こしておくと直後の行列計算が待たされない。それを見込んで少し早めに分ける
	ParallelForEachRowFiltered<With<>, Without<Parent>, Translate, Rigidbody>(repository,8192,[this](EntityId,Translate& _translate,Rigidbody& _rigidbody){
		AddXYZ(_translate.value,Advance(_rigidbody));
	});

	const TransformHierarchy* hierarchy = GetScene()->GetTransformHierarchy();
	ForEachRowFiltered<With<Parent>, Without<>, Translate, Rigidbody>(repository,[&](EntityId _id,Translate& _translate,Rigidbody& _rigidbody){
		alignas(16) float moved[4];
		_mm_store_ps(moved,Advance(_rigidbody));
		_translate.value += hierarchy->ToParentSpace(GetEntityRef(_id),Vec3f(moved[0],moved[1],moved[2]));
	});
}

__m128 MoveSystemByRigidBody::Advance(Rigidbody& _rigidbody) const{
	// 非アクティブは動かさない(Archetype 化前と同じ挙動)
	if(!_rigidbody.isActive_){
		return _mm_setzero_ps();
	}

	// Rigidbody は Vec3f の直後に float を置いてあるので、16B で読んでも型の外に出ない。
	// 4 番目の要素(上限値や質量)には計算の途中で無関係な値が入るため、書き込んだ後に戻す
	const float maxFallSpeed = _rigidbody.maxFallSpeed_;
	const float mass         = _rigidbody.mass_;
	const __m128 deltaTime   = _mm_set1_ps(deltaTimes_[_rigidbody.isUsingLocalDeltaTime_ ? _rigidbody.localDeltaTimeId_ : 0]);
	__m128 acceleration      = _mm_loadu_ps(_rigidbody.acceleration_.v);

	// 重力加速度。Rigidbody の加速度へは書き戻さない(毎フレーム積み上がり、保存データにも入ってしまう)
	if(_rigidbody.useGravity_){
		acceleration = _mm_sub_ps(acceleration,_mm_setr_ps(0.f,(std::min)(frameGravity_ * mass,maxFallSpeed),0.f,0.f));
	}

	// 速度の更新と、落下速度の制限(y だけ上下限を効かせる)
	__m128 velocity = _mm_add_ps(_mm_loadu_ps(_rigidbody.velocity_.v),_mm_mul_ps(acceleration,deltaTime));
	velocity        = _mm_min_ps(velocity,_mm_setr_ps(FLT_MAX,maxFallSpeed,FLT_MAX,FLT_MAX));
	velocity        = _mm_max_ps(velocity,_mm_setr_ps(-FLT_MAX,-maxFallSpeed,-FLT_MAX,-FLT_MAX));

	// xz 平面の速度制限。超えることは少ないので、平方根は超えた行だけで計算する
	const __m128 squared     = _mm_mul_ps(velocity,velocity);
	const float speedSq      = _mm_cvtss_f32(_mm_add_ss(squared,_mm_movehl_ps(squared,squared)));
	const float limitXZSpeed = _rigidbody.maxXZSpeed_;
	if(speedSq >= limitXZSpeed * limitXZSpeed && speedSq > 0.f){
		const float scale = limitXZSpeed / std::sqrt(speedSq);
		velocity          = _mm_mul_ps(velocity,_mm_setr_ps(scale,1.f,scale,1.f));
	}

	const __m128 moved = _mm_mul_ps(velocity,deltaTime);
	_mm_storeu_ps(_rigidbody.velocity_.v,velocity);
	_mm_storeu_ps(_rigidbody.realVelocity_.v,moved);
	_rigidbody.maxFallSpeed_ = maxFallSpeed;
	_rigidbody.mass_         = mass;
	return moved;
}
