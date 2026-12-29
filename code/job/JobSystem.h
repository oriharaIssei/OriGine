#pragma once

/// stl
#include <cstdint>
#include <memory>
#include <type_traits>

/// DLL境界
#include "OriGineApi.h"

namespace OriGine {

/// <summary>
/// 「0..count の範囲を全スレッドで手分けする」だけのスレッドプール。
/// 依存グラフを持たないのは、システムの順番が 1 フレームの流れで決まっていて、並べ替える余地が無いため。
/// ワークスティーリングも持たない。1 つのカウンタから小分けに取っていけば、重い区間に当たったスレッドは
/// 自然に取る回数が減り、偏りがならされる
/// </summary>
class ORIGINE_API JobSystem final {
public:
    static JobSystem* GetInstance();

    /// <summary>ワーカーを起動する。呼ばなければ ParallelFor は呼び出し元だけで処理する</summary>
    /// <param name="_threadCount">呼び出し元を含むスレッド数。0 なら自動</param>
    void Start(uint32_t _threadCount = 0);

    /// <summary>ワーカーを止めて終了を待つ。DLL の破棄中にスレッドを待つと固まるので、その前に呼ぶこと</summary>
    void Stop();

    /// <summary>呼び出し元を含むスレッド数(_worker の上限)</summary>
    uint32_t GetThreadCount() const;

    /// <summary>
    /// _fn(begin, end, worker) を、[0, _count) を重なりなく分けて呼び、全部終わるまで待つ。
    /// worker は 0..GetThreadCount()-1 で、スレッドごとの作業領域の添字に使う。
    /// _count が _minParallelCount 以下なら、呼び出し元だけで処理する。眠っているスレッドを起こすのに
    /// 数十マイクロ秒かかるので、1 スレッドで 50 マイクロ秒ほどで終わる件数までは分けないほうが速い
    /// _fn から例外を投げてはいけない。_fn の中で呼んだ ParallelFor は、そのスレッドだけで処理する
    /// </summary>
    template <typename Fn>
    void ParallelFor(uint32_t _count, uint32_t _minParallelCount, Fn&& _fn) {
        using Body = std::remove_reference_t<Fn>;
        // std::function は確保が起きうるので、関数ポインタと実体のアドレスで渡す
        Run(_count, _minParallelCount, [](void* _body, uint32_t _begin, uint32_t _end, uint32_t _worker) { (*static_cast<Body*>(_body))(_begin, _end, _worker); }, const_cast<void*>(static_cast<const void*>(std::addressof(_fn))));
    }

    /// <summary>
    /// 並列処理の中から Entity や Component を増減していないかの検査。増減する関数の先頭で呼ぶ。
    /// Chunk が動くと他のスレッドの参照が壊れるが、たいていは偶然動いてしまい気付けない。
    /// 1 スレッドで動いているときも検出する
    /// </summary>
    static void CheckStructuralChange(const char* _where);

    /// <summary>CheckStructuralChange が見つけた違反の累計</summary>
    static uint32_t GetViolationCount();

private:
    using RangeFn = void (*)(void* _body, uint32_t _begin, uint32_t _end, uint32_t _worker);

    JobSystem()  = default;
    ~JobSystem() = default;

    void Run(uint32_t _count, uint32_t _minParallelCount, RangeFn _fn, void* _body);

    struct State;
    static void Drain(State& _state, uint32_t _worker);
    static void WorkerMain(State& _state, uint32_t _worker);

    // 生ポインタなのは、Stop されずにプロセスが終わったとき、静的オブジェクトの破棄で
    // 動いている std::thread を壊して異常終了するのを避けるため
    State* state_ = nullptr;
};

} // namespace OriGine
