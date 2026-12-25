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

MoveSystemByRigidBody::MoveSystemByRigidBody(): QuerySystem(SystemCategory::Movement){}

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

	ForEachRowFiltered<With<>, Without<Parent>, Translate, Rigidbody>(repository,[this](EntityId _id,Translate& _translate,Rigidbody& _rigidbody){
		UpdateEntity(_id,_translate,_rigidbody);
	});

	const TransformHierarchy* hierarchy = GetScene()->GetTransformHierarchy();
	ForEachRowFiltered<With<Parent>, Without<>, Translate, Rigidbody>(repository,[&](EntityId _id,Translate& _translate,Rigidbody& _rigidbody){
		_translate.value += hierarchy->ToParentSpace(GetEntityRef(_id),Advance(_translate,_rigidbody));
	});
}

/// <summary>
/// 1行分の物理移動を計算し、Translateを更新する
/// </summary>
/// <param name="_id">対象のEntityId(未使用)</param>
/// <param name="_translate">対象のTranslate</param>
/// <param name="_rigidbody">対象のRigidbody</param>
void MoveSystemByRigidBody::UpdateEntity(EntityId, Translate& _translate, Rigidbody& _rigidbody){
	_translate.value += Advance(_translate,_rigidbody);
}

Vec3f MoveSystemByRigidBody::Advance(const Translate& _translate, Rigidbody& _rigidbody){
	// 非アクティブは動かさない(Archetype 化前と同じ挙動)
	if(!_rigidbody.IsActive()){
		return Vec3f(0.f, 0.f, 0.f);
	}

	// Rigidbody ごとにローカル時間を選べるので、dt は行ごとに決める
	float deltaTime = 0.f;
	if(_rigidbody.IsUsingLocalDeltaTime()){
		deltaTime = Engine::GetInstance()->GetDeltaTimer()->GetScaledDeltaTime(_rigidbody.GetLocalDeltaTimeName());
	} else{
		deltaTime = Engine::GetInstance()->GetDeltaTime();
	}

	Vec3f acceleration = _rigidbody.GetAcceleration();
	Vec3f velocity     = _rigidbody.GetVelocity();
	float maxFallSpeed = _rigidbody.MaxFallSpeed();

	// 重力加速度。Rigidbody の加速度へは書き戻さない(毎フレーム積み上がり、保存データにも入ってしまう)
	if(_rigidbody.GetUseGravity()){
		acceleration[Y] -= (std::min)(gravity_ * _rigidbody.GetMass(),maxFallSpeed);
	}

	// 速度の更新
	velocity += acceleration * deltaTime;

	// xz 平面の速度制限
	Vec2f xz           = Vec2f(velocity[X],velocity[Z]);
	float limitXZSpeed = _rigidbody.GetMaxXZSpeed();
	if(xz.lengthSq() >= limitXZSpeed * limitXZSpeed){
		xz          = xz.normalize() * limitXZSpeed;
		velocity[X] = xz[X];
		velocity[Z] = xz[Y];
	}
	if(velocity[Y] * velocity[Y] >= maxFallSpeed * maxFallSpeed){
		velocity[Y] = (velocity[Y] > 0) ? maxFallSpeed : -maxFallSpeed;
	}

	_rigidbody.SetVelocity(velocity);

	/// --------------------------------------- 移動量の確定 --------------------------------------- ///
	_rigidbody.SetPrePos(_translate.value);
	Vec3f realVelo = velocity * deltaTime;
	_rigidbody.SetRealVelocity(realVelo);
	return realVelo;
}
