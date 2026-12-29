#include "JobSystem.h"

/// stl
#include <algorithm>
#include <atomic>
#include <mutex>
#include <thread>
#include <vector>

/// intrinsics
#include <immintrin.h>

/// logger
#include "logger/Logger.h"

using namespace OriGine;

namespace {
thread_local uint32_t tWorker = 0;
thread_local bool tInParallel = false;
std::atomic<uint32_t> gViolations{0};

/// <summary>別々のスレッドが頻繁に書く値が、同じキャッシュラインに載らないようにする(フォルスシェアリング対策)</summary>
struct PaddedAtomic {
    std::atomic<uint32_t> value{0};
    char padding[64 - sizeof(std::atomic<uint32_t>)]{};
};
} // namespace

struct JobSystem::State {
    std::vector<std::thread> threads;
    std::mutex runMutex; // 同時に走る仕事は 1 つだけ

    // 仕事の中身。open が false で active が 0 の間だけ書き換える
    RangeFn fn     = nullptr;
    void* body     = nullptr;
    uint32_t count = 0;
    uint32_t grain = 1;
    char padding[64]{};

    PaddedAtomic next; // 次に取る先頭
    PaddedAtomic active; // 仕事の中身を見ているワーカーの数
    PaddedAtomic open; // 仕事を受け付けているか
    PaddedAtomic generation; // 仕事を出すたびに進む。ワーカーはこの変化を待つ
    std::atomic<bool> stop{false};
};

JobSystem* JobSystem::GetInstance() {
    static JobSystem instance;
    return &instance;
}

void JobSystem::Start(uint32_t _threadCount) {
    Stop();
    if (_threadCount == 0) {
        // 論理コアの半分 = 物理コア数とみなす。同じ物理コアの 2 本目は演算器を取り合うだけで、描画や OS の分も残らない
        _threadCount = std::thread::hardware_concurrency() / 2;
    }
    if (_threadCount <= 1) {
        return;
    }
    state_ = new State();
    state_->threads.reserve(_threadCount - 1);
    for (uint32_t worker = 1; worker < _threadCount; ++worker) {
        state_->threads.emplace_back(&JobSystem::WorkerMain, std::ref(*state_), worker);
    }
}

void JobSystem::Stop() {
    if (!state_) {
        return;
    }
    state_->stop = true;
    ++state_->generation.value;
    state_->generation.value.notify_all();
    for (std::thread& thread : state_->threads) {
        thread.join();
    }
    delete state_;
    state_ = nullptr;
}

uint32_t JobSystem::GetThreadCount() const {
    return state_ ? static_cast<uint32_t>(state_->threads.size()) + 1 : 1;
}

void JobSystem::Drain(State& _state, uint32_t _worker) {
    for (;;) {
        const uint32_t begin = _state.next.value.fetch_add(_state.grain, std::memory_order_relaxed);
        if (begin >= _state.count) {
            return;
        }
        _state.fn(_state.body, begin, (std::min)(begin + _state.grain, _state.count), _worker);
    }
}

void JobSystem::WorkerMain(State& _state, uint32_t _worker) {
    tWorker     = _worker;
    tInParallel = true;

    uint32_t seen = 0;
    for (;;) {
        // 1 フレームに何度も仕事が来るので、眠る前に少し回って待つ(起こすには数十マイクロ秒かかる)
        constexpr int kSpinCount = 2000;
        for (int i = 0; i < kSpinCount && _state.generation.value.load() == seen; ++i) {
            _mm_pause();
        }
        _state.generation.value.wait(seen);
        seen = _state.generation.value.load();
        if (_state.stop) {
            return;
        }
        // 「active を増やしてから open を見る」と、Run の「open を閉じてから active を見る」が対になっている。
        // 起きるのが遅れたワーカーは open が閉じているのを見て、次の仕事の中身に触れずに戻る
        _state.active.value.fetch_add(1);
        if (_state.open.value.load()) {
            Drain(_state, _worker);
        }
        _state.active.value.fetch_sub(1);
    }
}

void JobSystem::Run(uint32_t _count, uint32_t _minParallelCount, RangeFn _fn, void* _body) {
    if (_count == 0) {
        return;
    }
    const bool nested = tInParallel;
    std::unique_lock<std::mutex> lock;
    if (state_ && !nested && _count > _minParallelCount) {
        lock = std::unique_lock<std::mutex>(state_->runMutex, std::try_to_lock);
    }
    tInParallel = true;
    if (!lock.owns_lock()) {
        _fn(_body, 0, _count, tWorker);
        tInParallel = nested;
        return;
    }

    State& state = *state_;
    // 1 スレッドあたり 8 回ぶんに分ける。細かいほど偏りはならされるが、カウンタの取り合いが増える
    constexpr uint32_t kSplitPerThread = 8;
    state.fn                           = _fn;
    state.body                         = _body;
    state.count                        = _count;
    state.grain                        = (std::max)(_count / (GetThreadCount() * kSplitPerThread), 1u);
    state.next.value                   = 0;
    state.open.value                   = 1;
    ++state.generation.value;
    state.generation.value.notify_all();

    Drain(state, 0);

    state.open.value = 0;
    while (state.active.value.load() != 0) {
        _mm_pause();
    }
    tInParallel = false;
}

void JobSystem::CheckStructuralChange(const char* _where) {
    if (tInParallel) {
        ++gViolations;
        LOG_ERROR("{}: called inside ParallelFor. Other threads may be reading the chunks being changed.", _where);
    }
}

uint32_t JobSystem::GetViolationCount() {
    return gViolations;
}
