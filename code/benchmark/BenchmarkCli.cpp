#include "benchmark/BenchmarkCli.h"

/// stl
#include <charconv>
#include <chrono>
#include <cstring>
#include <optional>

/// engine
#include "Engine.h"
#include "benchmark/BenchmarkCsv.h"
#include "benchmark/BenchmarkRunner.h"
#include "benchmark/BenchmarkSceneBuilder.h"
#include "benchmark/BenchmarkSerializeRunner.h"
#include "benchmark/BenchmarkTypes.h"
#include "input/InputManager.h"
#include "component/collision/collider/SphereCollider.h"
#include "component/renderer/NoRaytracingTag.h"
#include "directX12/DxResource.h"
#include "job/JobSystem.h"
#include "profiler/AllocationCounter.h"
#include "scene/Scene.h"
#include "scene/SceneManager.h"

/// externals
#include "logger/Logger.h"

using namespace OriGine;

namespace OriGine::Benchmark {

namespace {

constexpr const char* kBenchFlag      = "--bench";
constexpr const char* kEntitiesPrefix = "--bench-entities=";
constexpr const char* kExtentPrefix   = "--bench-extent=";
constexpr const char* kRadiusPrefix   = "--bench-radius=";
constexpr const char* kSeedPrefix     = "--bench-seed=";
constexpr const char* kFramesPrefix   = "--bench-frames=";
constexpr const char* kWarmupPrefix   = "--bench-warmup=";
constexpr const char* kRenderFlag     = "--bench-render";
constexpr const char* kPrimitiveFlag  = "--bench-primitive";
constexpr const char* kThreadsPrefix  = "--bench-threads=";
constexpr const char* kCsvPrefix      = "--bench-csv=";

constexpr const char* kDefaultCsvPath = "./generated/benchmark/result.csv";

// --- シリアライズベンチ(D-2)専用 ---
constexpr const char* kBenchSerializeFlag    = "--bench-serialize";
constexpr const char* kSerializeRepeatPrefix = "--bench-serialize-repeat=";
constexpr uint32_t kDefaultSerializeRepeat   = 5;

// ベンチ専用の一時シーン名。アプリ側resourceに同名のシーンJSONが存在しない限り、
// SceneFactory::BuildSceneByName は失敗ログを出すだけで安全に空のシーンを構築する。
constexpr const char* kBenchmarkSceneName = "__BenchmarkScene__";

bool StartsWith(const std::string& _s, const char* _prefix) {
    const size_t len = std::strlen(_prefix);
    return _s.size() >= len && _s.compare(0, len, _prefix) == 0;
}

/// <summary>整数/浮動小数を問わず std::from_chars で数値を解釈する(ロケール非依存)</summary>
template <typename T>
bool ParseNumber(const std::string& _text, T& _out) {
    if (_text.empty()) {
        return false;
    }
    const auto beginPtr = _text.data();
    const auto endPtr   = _text.data() + _text.size();
    const auto parsed    = std::from_chars(beginPtr, endPtr, _out);
    return parsed.ec == std::errc() && parsed.ptr == endPtr;
}

/// <summary>CLI引数を解析してBenchmarkConfig/CSVパスへ反映する</summary>
void ParseBenchmarkArgs(const std::vector<std::string>& _commandLines, BenchmarkConfig& _config, std::string& _csvPath) {
    for (const std::string& arg : _commandLines) {
        if (StartsWith(arg, kEntitiesPrefix)) {
            uint32_t v{};
            if (ParseNumber(arg.substr(std::strlen(kEntitiesPrefix)), v)) {
                _config.entityCount = v;
            }
        } else if (StartsWith(arg, kExtentPrefix)) {
            float v{};
            if (ParseNumber(arg.substr(std::strlen(kExtentPrefix)), v)) {
                _config.extent = v;
            }
        } else if (StartsWith(arg, kRadiusPrefix)) {
            float v{};
            if (ParseNumber(arg.substr(std::strlen(kRadiusPrefix)), v)) {
                _config.radius = v;
            }
        } else if (StartsWith(arg, kSeedPrefix)) {
            uint32_t v{};
            if (ParseNumber(arg.substr(std::strlen(kSeedPrefix)), v)) {
                _config.seed = v;
            }
        } else if (StartsWith(arg, kFramesPrefix)) {
            uint32_t v{};
            if (ParseNumber(arg.substr(std::strlen(kFramesPrefix)), v)) {
                _config.frames = v;
            }
        } else if (StartsWith(arg, kWarmupPrefix)) {
            uint32_t v{};
            if (ParseNumber(arg.substr(std::strlen(kWarmupPrefix)), v)) {
                _config.warmup = v;
            }
        } else if (arg == kRenderFlag) {
            _config.render = true;
        } else if (arg == kPrimitiveFlag) {
            _config.render    = true;
            _config.primitive = true;
        } else if (StartsWith(arg, kThreadsPrefix)) {
            uint32_t v{};
            if (ParseNumber(arg.substr(std::strlen(kThreadsPrefix)), v)) {
                JobSystem::GetInstance()->Start(v);
            }
        } else if (StartsWith(arg, kCsvPrefix)) {
            _csvPath = arg.substr(std::strlen(kCsvPrefix));
        }
    }
}

/// <summary>
/// "--bench-serialize" 経路の本体。BuildBenchmarkSceneと同じ生成規則のシーンで
/// SceneSerializer の保存・読み込みだけを計測し、CSVを1本書き出す(D-2)。
/// "--bench" 側(RunCliBenchmarkIfRequested本体)とはシーンもCSVも別物として扱う。
/// </summary>
bool RunSerializeBenchmarkCli(const std::vector<std::string>& _commandLines) {
    BenchmarkConfig config;
    std::string csvPath = kDefaultCsvPath;
    uint32_t repeat      = kDefaultSerializeRepeat;

    // entities/extent/radius/seed/csv は通常のベンチと共通の解釈でよい
    // (frames/warmupが混ざって解釈されても、シリアライズベンチ側では単に使わないだけで無害)。
    ParseBenchmarkArgs(_commandLines, config, csvPath);
    for (const std::string& arg : _commandLines) {
        if (StartsWith(arg, kSerializeRepeatPrefix)) {
            uint32_t v{};
            if (ParseNumber(arg.substr(std::strlen(kSerializeRepeatPrefix)), v)) {
                repeat = v;
            }
        }
    }

    LOG_INFO("Serialize benchmark mode requested: entities={} extent={} radius={} seed={} repeat={} csv={}",
        config.entityCount, config.extent, config.radius, config.seed, repeat, csvPath);

    const std::vector<SerializeBenchRecord> records = RunSerializeBenchmark(config, repeat);

    if (!WriteSerializeBenchmarkCsv(csvPath, records)) {
        LOG_ERROR("RunSerializeBenchmarkCli: failed to write CSV to '{}'.", csvPath);
    }

    // 確保回数の決定性チェック(壊れた計測を黙って見せないための診断ログ)。
    // save/loadそれぞれについて、全repeatでalloc_countが一致するかどうかをログに残す
    // (CSVを見れば誰でも確認できるが、実行直後にログだけでも判断できるようにしておく)。
    bool saveAllocDeterministic = true;
    bool loadAllocDeterministic = true;
    std::optional<uint64_t> saveAllocRef;
    std::optional<uint64_t> loadAllocRef;
    for (const SerializeBenchRecord& r : records) {
        if (r.case_ == "save") {
            if (!saveAllocRef) {
                saveAllocRef = r.allocCount_;
            } else if (*saveAllocRef != r.allocCount_) {
                saveAllocDeterministic = false;
            }
        } else if (r.case_ == "load") {
            if (!loadAllocRef) {
                loadAllocRef = r.allocCount_;
            } else if (*loadAllocRef != r.allocCount_) {
                loadAllocDeterministic = false;
            }
        }
    }
    LOG_INFO("RunSerializeBenchmarkCli: alloc_count determinism save={} load={} ({} repeats, {} records)",
        saveAllocDeterministic ? "same" : "DIFFERS", loadAllocDeterministic ? "same" : "DIFFERS",
        repeat, records.size());

    return true;
}

/// <summary>
/// コライダーを持つ全 Entity(描画ありならレンダラーも持つ)に軽いタグを付けて外し、構造変更の時間と確保回数を測る。
/// タグの付け外しそのものではなく、その時に起きる他のコンポーネントのムーブが対象
/// </summary>
void MeasureStructuralChange(Scene* _scene, BenchmarkSummary& _summary) {
    constexpr int kRounds = 5;
    std::vector<EntityHandle> bodies;
    _scene->ForEachComponent<SphereCollider>([&](const EntityHandle& _entity, SphereCollider&) { bodies.push_back(_entity); });
    auto toggle = [&] {
        for (const EntityHandle& body : bodies) {
            _scene->AddComponent<NoRaytracingTag>(body);
        }
        for (const EntityHandle& body : bodies) {
            _scene->RemoveComponent<NoRaytracingTag>(body);
        }
    };
    toggle(); // 移動先の Archetype と Chunk を作る分は数えない
    const uint64_t allocBefore = AllocationCounter::GetCumulativeStats().allocCount_;
    const auto start           = std::chrono::steady_clock::now();
    for (int i = 0; i < kRounds; ++i) {
        toggle();
    }
    const auto end                       = std::chrono::steady_clock::now();
    _summary.structuralChangeMs_         = std::chrono::duration<double, std::milli>(end - start).count() / kRounds;
    _summary.structuralChangeAllocCount_ = static_cast<double>(AllocationCounter::GetCumulativeStats().allocCount_ - allocBefore) / kRounds;
}

} // namespace

bool RunCliBenchmarkIfRequested(const std::vector<std::string>& _commandLines) {
    bool benchRequested          = false;
    bool serializeBenchRequested = false;
    for (const std::string& arg : _commandLines) {
        if (arg == kBenchFlag) {
            benchRequested = true;
        } else if (arg == kBenchSerializeFlag) {
            serializeBenchRequested = true;
        }
    }

    // "--bench-serialize" が指定された場合はD-2の経路(保存・読み込みだけの計測)を優先し、
    // 通常のフレーム計測("--bench")は行わない(2つは別物のCSVを書き、混ぜると意味が無い)。
    if (serializeBenchRequested) {
        return RunSerializeBenchmarkCli(_commandLines);
    }

    if (!benchRequested) {
        return false;
    }

    BenchmarkConfig config;
    std::string csvPath = kDefaultCsvPath;
    ParseBenchmarkArgs(_commandLines, config, csvPath);

    LOG_INFO("Benchmark mode requested: entities={} extent={} radius={} seed={} frames={} warmup={} csv={}",
        config.entityCount, config.extent, config.radius, config.seed, config.frames, config.warmup, csvPath);

    Engine* engine = Engine::GetInstance();

    // ベンチ専用のシーンを独立したSceneManagerで構築する(アプリ本来のシーンには一切触れない)
    SceneManager benchSceneManager;
    benchSceneManager.Initialize(
        kBenchmarkSceneName,
        InputManager::GetInstance()->GetKeyboard(),
        InputManager::GetInstance()->GetMouse(),
        InputManager::GetInstance()->GetGamePad(),
        Engine::GetInstance()->GetChunkAllocator());

    Scene* scene = benchSceneManager.GetCurrentScene();
    if (!scene) {
        LOG_ERROR("RunCliBenchmarkIfRequested: failed to create benchmark scene.");
        return true; // --bench が指定された以上、通常フローへは戻さずアプリを終了させる
    }

    const uint64_t bufferCountBefore = DxResource::GetCreatedBufferCount();
    const uint64_t bufferBytesBefore = DxResource::GetCreatedBufferBytes();
    const auto buildStart            = std::chrono::steady_clock::now();
    BuildBenchmarkScene(scene, config);
    const auto buildEnd = std::chrono::steady_clock::now();

    BenchmarkResult result                = RunBenchmarkLoop(engine, scene, config);
    result.summary_.sceneBuildMs_         = std::chrono::duration<double, std::milli>(buildEnd - buildStart).count();
    result.summary_.gpuBufferCount_       = DxResource::GetCreatedBufferCount() - bufferCountBefore;
    result.summary_.gpuBufferBytes_       = DxResource::GetCreatedBufferBytes() - bufferBytesBefore;
    MeasureStructuralChange(scene, result.summary_);

    if (!WriteBenchmarkCsv(csvPath, result.summary_, result.scopes_, result.frames_, result.counters_)) {
        LOG_ERROR("RunCliBenchmarkIfRequested: failed to write CSV to '{}'.", csvPath);
    }

    scene->Finalize();

    return true;
}

} // namespace OriGine::Benchmark
