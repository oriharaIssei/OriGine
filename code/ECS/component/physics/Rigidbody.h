#pragma once

/// stl
#include <cstdint>
#include <deque>
#include <string>

/// parent
#include "component/IComponent.h"

/// math
#include "Vector3.h"

/// DLL境界
#include "OriGineApi.h"

namespace OriGine {

/// <summary>
/// Rigidbody コンポーネント。
/// 移動の計算は全メンバをほぼ毎フレーム使うので、型を分けずに 1 キャッシュライン(64B)に収めてある。
/// ローカル時間の名前(std::string)は表に置き、ここには番号だけを持つ
/// </summary>
class alignas(64) ORIGINE_API Rigidbody
    : public IComponent {
    // friend 関数はクラス本体への ORIGINE_API では覆われない(クラスのメンバではないため)ので、
    // 個別に注釈する。
    friend ORIGINE_API void to_json(nlohmann::json& _j, const Rigidbody& _comp);
    friend ORIGINE_API void from_json(const nlohmann::json& _j, Rigidbody& _comp);

public:
    Rigidbody();
    ~Rigidbody() = default;

    void Initialize(Scene* _scene, const EntityHandle& _entity);

    void Edit(Scene* _scene, const EntityHandle& _entity, const std::string& _parentLabel);
    void Debug();

    void Finalize();

private:
    friend class MoveSystemByRigidBody;

    // Vec3f の直後に float を置き、16B 単位で読めるようにしている
    Vec3f acceleration_ = Vec3f(0.0f, 0.0f, 0.0f); // 重力を含まない
    float maxXZSpeed_   = 100.0f; // XZ 平面の最大速度
    Vec3f velocity_     = Vec3f(0.0f, 0.0f, 0.0f);
    float maxFallSpeed_ = 1000.0f; // 最大落下速度
    Vec3f realVelocity_ = Vec3f(0.0f, 0.0f, 0.0f); // DeltaTimer をかけた実際の速度(1フレームの移動量)
    float mass_         = 1.0f;

    float restitution_              = 0.0f; // 反発係数 (0.0f = 非反発, 1.0f = 完全反発)
    uint32_t localDeltaTimeId_      = 0; // GetLocalDeltaTimeNames() の添字。0 は名前なし
    bool isActive_                  = true;
    bool useGravity_                = false;
    bool isUsingLocalDeltaTime_     = false;
    [[maybe_unused]] uint8_t padding_[5]{}; // 64B に揃える(暗黙の詰め物は警告 C4324 になる)

public: // accsessor
    bool IsActive() const { return isActive_; }
    void SetIsActive(const bool _isActive) { isActive_ = _isActive; }

    const Vec3f& GetAcceleration() const { return acceleration_; }
    float GetAcceleration(int32_t _index) const { return acceleration_[_index]; }
    void SetAcceleration(const Vec3f& _acceleration) { acceleration_ = _acceleration; }
    void SetAcceleration(int32_t _index, float _accel) {
        if (_index < 0 || _index >= 3) {
            throw std::out_of_range("Index must be between 0 and 2.");
        }
        acceleration_[_index] = _accel;
    }

    const Vec3f& GetVelocity() const { return velocity_; }
    float GetVelocity(int32_t _index) const { return velocity_[_index]; }
    void SetVelocity(const Vec3f& _velocity) { velocity_ = _velocity; }
    void SetVelocity(int32_t _index, float _velo) {
        if (_index < 0 || _index >= 3) {
            throw std::out_of_range("Index must be between 0 and 2.");
        }
        velocity_[_index] = _velo;
    }

    const Vec3f& GetRealVelocity() const { return realVelocity_; }
    float GetRealVelocity(int32_t _index) const { return realVelocity_[_index]; }
    void SetRealVelocity(const Vec3f& _velocity) { realVelocity_ = _velocity; }
    void SetRealVelocity(int32_t _index, float _velo) {
        if (_index < 0 || _index >= 3) {
            throw std::out_of_range("Index must be between 0 and 2.");
        }
        realVelocity_[_index] = _velo;
    }

    float GetMaxXZSpeed() const { return maxXZSpeed_; }
    void SetMaxXZSpeed(float _maxXZSpeed) { maxXZSpeed_ = _maxXZSpeed; }

    bool GetUseGravity() const { return useGravity_; }
    void SetUseGravity(const bool _isGravity) { useGravity_ = _isGravity; }

    float GetMass() const { return mass_; }
    void SetMass(const float _mass) { mass_ = _mass; }

    float MaxFallSpeed() const { return maxFallSpeed_; }
    void SetMaxFallSpeed(float _maxFallSpeed) {
        maxFallSpeed_ = _maxFallSpeed;
    }

    float GetRestitution() const { return restitution_; }
    void SetRestitution(float _restitution) { restitution_ = _restitution; }

    bool IsUsingLocalDeltaTime() const { return isUsingLocalDeltaTime_; }
    const std::string& GetLocalDeltaTimeName() const { return GetLocalDeltaTimeNames()[localDeltaTimeId_]; }
    void SetLocalDeltaTime(bool _isUsing, const std::string& _name);

    /// <summary>
    /// これまでに使われたローカル時間の名前(先頭は空文字)。種類は数個なので増える一方でよい。
    /// 要素の参照は名前が増えても無効にならない
    /// </summary>
    static const std::deque<std::string>& GetLocalDeltaTimeNames();
};
static_assert(sizeof(Rigidbody) == 64);

} // namespace OriGine
