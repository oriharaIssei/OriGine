#include "test/ArchetypeAssetTests.h"

/// stl
#include <filesystem>
#include <format>
#include <fstream>

/// engine
#define RESOURCE_DIRECTORY
#include "EngineInclude.h"
#include "chunk/ChunkAllocator.h"

/// ECS
#include "component/physics/Rigidbody.h"
#include "component/transform/TransformComponents.h"
#include "scene/ArchetypeAsset.h"
#include "scene/Scene.h"

using namespace OriGine;

namespace OriGine::Test {

namespace {

const std::string kDirectory = "../generated/ArchetypeAssetTests";

void Check(TestCaseResult& _r, bool _ok, const std::string& _what) {
    _r.passed &= _ok;
    _r.diagnosticLines.push_back(std::format("[{}] {}", _ok ? "ok  " : "FAIL", _what));
}

/// <summary>空の一時フォルダに向け、抜ける時にユーザーの場所へ戻す</summary>
struct TemporaryDirectory {
    TemporaryDirectory() {
        std::filesystem::remove_all(kDirectory);
        std::filesystem::create_directories(kDirectory);
        ArchetypeAsset::SetDirectory(kDirectory);
    }
    ~TemporaryDirectory() {
        ArchetypeAsset::SetDirectory(kApplicationResourceDirectory + "/archetypes");
    }
};

TestCaseResult Names_Are_Validated() {
    TestCaseResult r;
    for (const char* name : {"", "a/b", "a\\b", "..", "a..b", "a:b", "a*", "a?", "a\"", "a<", "a|", "a.", "a ", "CON", "nul", "Com1", "lpt9.txt", "a\tb"}) {
        Check(r, !ArchetypeAsset::IsValidName(name), std::format("rejects '{}'", name));
    }
    for (const char* name : {"Box", "Enemy 01", "CONSOLE", "com", "a.b", "\xE6\x95\xB5"}) {
        Check(r, ArchetypeAsset::IsValidName(name), std::format("accepts '{}'", name));
    }
    return r;
}

TestCaseResult SaveLoad_And_Create() {
    TestCaseResult r;
    const TemporaryDirectory directory;
    const std::string japanese = "\xE6\x95\xB5"; // UTF-8 の「敵」
    Check(r, ArchetypeAsset::Save(japanese, {"Translate", "Rigidbody"}), "saves");
    const ComponentMask expected = BuildComponentMask<Scale, Rotate, Translate, Matrix, Rigidbody>();
    Check(r, ArchetypeAsset::Load(japanese) == expected, "one pose type expands to four");
    Check(r, ArchetypeAsset::ListNames() == std::vector<std::string>{japanese}, "listed with the same name");

    ChunkAllocator allocator(16);
    Scene scene("archetype", &allocator);
    scene.InitializeECS();
    const EntityHandle handle = scene.CreateEntityFromArchetype(japanese, "Enemy");
    Check(r, handle.IsValid() && scene.GetComponentMask(handle) == expected, "entity has exactly these types");
    if (handle.IsValid()) {
        Check(r, scene.GetEntity(handle)->GetDataType() == "Enemy", "entity name");
        const Scale* scale         = scene.GetComponent<Scale>(handle);
        const Translate* translate = scene.GetComponent<Translate>(handle);
        Check(r, scale && scale->value == Vec3f(1.f, 1.f, 1.f) && translate && translate->value == Vec3f(0.f, 0.f, 0.f), "values are the defaults");
    }
    return r;
}

TestCaseResult Unusable_Files_Are_Rejected() {
    TestCaseResult r;
    const TemporaryDirectory directory;
    const std::pair<const char*, const char*> files[] = {
        {"Broken", "{\"name\": "},
        {"Unknown", "{\"name\": \"Unknown\", \"components\": [\"NoSuchType\"]}"},
        {"NoComponents", "{\"name\": \"NoComponents\"}"},
        {"NoName", "{\"components\": [\"Rigidbody\"]}"},
        {"HasParent", "{\"name\": \"HasParent\", \"components\": [\"Parent\"]}"},
        {"Empty", "{\"name\": \"Empty\", \"components\": []}"},
        {"NotObject", "[1]"},
    };
    ChunkAllocator allocator(16);
    Scene scene("archetype", &allocator);
    scene.InitializeECS();
    for (const auto& [name, content] : files) {
        std::ofstream(std::filesystem::path(kDirectory) / (std::string(name) + ".archetype")) << content;
        Check(r, !scene.CreateEntityFromArchetype(name, "E").IsValid(), std::format("'{}' creates nothing", name));
    }
    Check(r, !scene.CreateEntityFromArchetype("Missing", "E").IsValid(), "a missing name creates nothing");
    Check(r, !scene.CreateEntityFromArchetype("../x", "E").IsValid(), "a path is refused");
    Check(r, ArchetypeAsset::ListNames().empty(), "unusable files are not listed");
    Check(r, !ArchetypeAsset::Save("Bad", {"Parent"}) && !ArchetypeAsset::Save("Bad", {}) && !ArchetypeAsset::Exists("Bad"), "Parent and empty are not saved");
    Check(r, scene.GetEntityRepository()->GetEntityCount() == 0, "no entity was left behind");
    return r;
}

} // namespace

std::vector<TestCaseEntry> MakeArchetypeAssetTestCases() {
    return {
        {"Names_Are_Validated", Names_Are_Validated},
        {"SaveLoad_And_Create", SaveLoad_And_Create},
        {"Unusable_Files_Are_Rejected", Unusable_Files_Are_Rejected},
    };
}

} // namespace OriGine::Test
