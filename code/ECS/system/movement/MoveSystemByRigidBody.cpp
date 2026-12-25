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

using namespace OriGine;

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

	ForEachRowFiltered<With<>, Without<Parent>, Translate, Rigidbody>(repository,[this](EntityId,Translate& _translate,Rigidbody& _rigidbody){
		_translate.value += Advance(_rigidbody);
	});

	const TransformHierarchy* hierarchy = GetScene()->GetTransformHierarchy();
	ForEachRowFiltered<With<Parent>, Without<>, Translate, Rigidbody>(repository,[&](EntityId _id,Translate& _translate,Rigidbody& _rigidbody){
		_translate.value += hierarchy->ToParentSpace(GetEntityRef(_id),Advance(_rigidbody));
	});
}

Vec3f MoveSystemByRigidBody::Advance(Rigidbody& _rigidbody) const{
	// 非アクティブは動かさない(Archetype 化前と同じ挙動)
	if(!_rigidbody.isActive_){
		return Vec3f(0.f, 0.f, 0.f);
	}

	const float deltaTime    = deltaTimes_[_rigidbody.isUsingLocalDeltaTime_ ? _rigidbody.localDeltaTimeId_ : 0];
	const float maxFallSpeed = _rigidbody.maxFallSpeed_;
	Vec3f acceleration       = _rigidbody.acceleration_;

	// 重力加速度。Rigidbody の加速度へは書き戻さない(毎フレーム積み上がり、保存データにも入ってしまう)
	if(_rigidbody.useGravity_){
		acceleration[Y] -= (std::min)(frameGravity_ * _rigidbody.mass_,maxFallSpeed);
	}

	// 速度の更新
	Vec3f velocity = _rigidbody.velocity_ + acceleration * deltaTime;

	// xz 平面の速度制限
	Vec2f xz                 = Vec2f(velocity[X],velocity[Z]);
	const float limitXZSpeed = _rigidbody.maxXZSpeed_;
	if(xz.lengthSq() >= limitXZSpeed * limitXZSpeed){
		xz          = xz.normalize() * limitXZSpeed;
		velocity[X] = xz[X];
		velocity[Z] = xz[Y];
	}
	if(velocity[Y] * velocity[Y] >= maxFallSpeed * maxFallSpeed){
		velocity[Y] = (velocity[Y] > 0) ? maxFallSpeed : -maxFallSpeed;
	}

	_rigidbody.velocity_     = velocity;
	_rigidbody.realVelocity_ = velocity * deltaTime;
	return _rigidbody.realVelocity_;
}
