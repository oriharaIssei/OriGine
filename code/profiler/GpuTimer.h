#pragma once

/// microsoft
#include <d3d12.h>
#include <wrl.h>

/// stl
#include <array>
#include <cstdint>

/// engine
#include "profiler/CallCounter.h"

namespace OriGine {

/// <summary>
/// GPU 上で掛かった時間を測る。結果はナノ秒で CallCounter に足すので、counters.csv とプロファイラにそのまま出る。
/// CPU 側の PROFILE_SCOPE では「コマンドを積む時間」しか分からず、描く量を減らした効果が見えないため
/// </summary>
/// <remarks>
/// 描画は毎フレーム GPU の完了を待つ作りなので、待った直後に読めば必ず揃っている(フレームをまたいだ読み取りが要らない)。
/// ponytail: 1フレームに1つのコマンドリストだけを対象にする。描画を複数フレーム先行させるなら、結果の置き場をフレーム数分に増やす
/// </remarks>
class GpuTimer {
public:
    static GpuTimer& GetInstance();

    /// <summary>区間を始める。返り値を End に渡す(測れないときは負の値)</summary>
    int32_t Begin(ID3D12GraphicsCommandList* _commandList, CallCounter::Handle _counter);
    void End(ID3D12GraphicsCommandList* _commandList, int32_t _index);

    /// <summary>積んだ計測値を読める場所へ写す命令を積む。コマンドリストを閉じる直前に呼ぶ</summary>
    void Resolve(ID3D12GraphicsCommandList* _commandList);
    /// <summary>GPU の完了を待った後に呼び、CallCounter に足す</summary>
    void Collect(ID3D12CommandQueue* _queue);

    /// <summary>デバイスを捨てる前に呼ぶ</summary>
    void Finalize();

private:
    static constexpr uint32_t kMaxScopes = 32;

    bool Prepare(ID3D12GraphicsCommandList* _commandList);

    Microsoft::WRL::ComPtr<ID3D12QueryHeap> heap_;
    Microsoft::WRL::ComPtr<ID3D12Resource> readback_;
    ID3D12GraphicsCommandList* commandList_ = nullptr; // 今フレームに計測を積んだリスト
    std::array<CallCounter::Handle, kMaxScopes> counters_{};
    uint32_t count_ = 0;
    bool resolved_  = false;
};

/// <summary>寿命の間に積まれた命令の GPU 時間を測る</summary>
class ScopedGpuTimer {
public:
    ScopedGpuTimer(ID3D12GraphicsCommandList* _commandList, CallCounter::Handle _counter)
        : commandList_(_commandList), index_(GpuTimer::GetInstance().Begin(_commandList, _counter)) {}
    ~ScopedGpuTimer() { GpuTimer::GetInstance().End(commandList_, index_); }
    ScopedGpuTimer(const ScopedGpuTimer&)            = delete;
    ScopedGpuTimer& operator=(const ScopedGpuTimer&) = delete;

private:
    ID3D12GraphicsCommandList* commandList_;
    int32_t index_;
};

} // namespace OriGine

#if ORIGINE_CALL_COUNTER_ENABLED
/// <summary>この行からスコープの終わりまでの GPU 時間を "_name" に記録する。名前は "GpuNs." で始める</summary>
#define PROFILE_GPU_SCOPE(_commandList, _name) \
    static ::OriGine::CallCounter::Handle OriGine_CALLCOUNTER_CONCAT(origine_gpuCounter_, __LINE__) = ::OriGine::CallCounter::Register(_name); \
    ::OriGine::ScopedGpuTimer OriGine_CALLCOUNTER_CONCAT(origine_gpuScope_, __LINE__)(_commandList, OriGine_CALLCOUNTER_CONCAT(origine_gpuCounter_, __LINE__))
#else
#define PROFILE_GPU_SCOPE(_commandList, _name) ((void)0)
#endif
