#include "ParticleSystemWorkSystem.h"

/// engine
#include "Engine.h"
#include "directX12/DxCommand.h"
#include "directX12/DxDevice.h"
#include "directX12/DxFence.h"

/// ECS
// component
#include "component/effect/particle/emitter/ParticleSystem.h"

using namespace OriGine;

/// <summary>
/// 初期化
/// </summary>
void ParticleSystemWorkSystem::Initialize() {}

/// <summary>
/// 終了処理
/// </summary>
void ParticleSystemWorkSystem::Finalize() {}

/// <summary>
/// 1行分のエミッターを更新する
/// </summary>
/// <param name="_id">対象のEntityId</param>
/// <param name="_emitter">対象のParticleSystem</param>
void ParticleSystemWorkSystem::UpdateEntity(EntityId _id, ParticleSystem& _emitter) {
    const float deltaTime = Engine::GetInstance()->GetDeltaTime();

    // 遅延リサイズ要求を処理（GPU完了を待ってからリソースを再作成）
    if (_emitter.pendingResize_) {
        _emitter.pendingResize_ = false;
        if (_emitter.structuredTransform_.Capacity() <= _emitter.particleMaxSize_) {
            auto* engine = Engine::GetInstance();
            auto* fence  = engine->GetDxFence();
            auto* cmd    = engine->GetDxCommand();
            UINT64 fenceVal = fence->Signal(cmd->GetCommandQueue());
            fence->WaitForFence(fenceVal);
            _emitter.structuredTransform_.Resize(engine->GetDxDevice()->device_, _emitter.particleMaxSize_ * 2);
        }
    }

    if (!_emitter.IsActive()) {
        return;
    }

    // パーティクル更新
    for (auto& particle : _emitter.particles_) {
        particle->Update(deltaTime);
    }
    std::erase_if(_emitter.particles_, [](const std::shared_ptr<Particle>& particle) {
        return !particle->GetIsAlive();
    });

    // スポーン原点が親の行列を読むので、直前に引き直す
    _emitter.ResolveParent(GetScene(), GetEntityHandle(_id));

    // スポーン（タイミングは Emitter に委譲）
    int32_t spawnCount = _emitter.emitter_.Update(deltaTime);
    if (spawnCount > 0) {
        _emitter.SpawnParticle(spawnCount);
    }

    // パーティクル固有: 時間切れかつ全滅したら非アクティブ化
    if (_emitter.emitter_.IsExpired() && _emitter.particles_.empty()) {
        _emitter.emitter_.Deactivate();
        return;
    }

    // 描画用インスタンスデータを更新
    _emitter.structuredTransform_.openData_.clear();
    for (auto& particle : _emitter.particles_) {
        _emitter.structuredTransform_.openData_.push_back(particle->GetTransform());
    }
}
