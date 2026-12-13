#include "MoveSystemByRigidBody.h"

/// Engine
#define ENGINE_INCLUDE
#include "EngineInclude.h"
#include "scene/Scene.h"
/// ECS
// component
#include "component/physics/Rigidbody.h"
#include "component/transform/Transform.h"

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
/// 1行分の物理移動を計算し、Transformを更新する
/// </summary>
/// <param name="_id">対象のEntityId(未使用)</param>
/// <param name="_transform">対象のTransform</param>
/// <param name="_rigidbody">対象のRigidbody</param>
void MoveSystemByRigidBody::UpdateEntity(EntityId, Transform& _transform, Rigidbody& _rigidbody){
	// 非アクティブは動かさない(Archetype 化前と同じ挙動)
	if(!_rigidbody.IsActive()){
		return;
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

	// 重力加速度
	if(_rigidbody.GetUseGravity()){
		acceleration[Y] -= (std::min)(gravity_ * _rigidbody.GetMass(),maxFallSpeed);
	}
	_rigidbody.SetAcceleration(acceleration);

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

	/// --------------------------------------- 位置の更新 --------------------------------------- ///
	_rigidbody.SetPrePos(_transform.translate);
	Vec3f realVelo = velocity * deltaTime;
	_transform.translate += realVelo;

	_rigidbody.SetRealVelocity(realVelo);

	// worldMatの更新
	_transform.UpdateMatrix();
}
