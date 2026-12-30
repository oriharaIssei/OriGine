#include "ArchetypeAsset.h"

/// stl
#include <algorithm>
#include <filesystem>
#include <fstream>

/// engine
#define RESOURCE_DIRECTORY
#include "EngineInclude.h"
#include "logger/Logger.h"

/// ECS
#include "component/ComponentRegistry.h"
#include "component/transform/TransformComponents.h"

/// externals
#include <nlohmann/json.hpp>

namespace OriGine::ArchetypeAsset {
namespace {

constexpr const char* kExtension = ".archetype";

std::string& Directory() {
    static std::string directory = kApplicationResourceDirectory + "/archetypes";
    return directory;
}

/// <summary>画面の文字列は UTF-8 なので、ANSI コードページを通さずにパスにする</summary>
std::filesystem::path Utf8Path(const std::string& _text) {
    return std::filesystem::path(std::u8string(_text.begin(), _text.end()));
}

std::filesystem::path FilePath(const std::string& _name) {
    return Utf8Path(Directory()) / Utf8Path(_name + kExtension);
}

/// <summary>型名の列を mask にする。1つでも使えない型があれば空</summary>
ComponentMask MakeMask(const std::vector<std::string>& _typeNames, const std::string& _archetypeName) {
    ComponentRegistry* registry = ComponentRegistry::GetInstance();
    ComponentMask mask;
    for (const std::string& typeName : _typeNames) {
        const ComponentTypeId typeId = registry->FindTypeId(typeName);
        if (typeId == kInvalidComponentTypeId || typeId == GetComponentTypeId<Parent>()) {
            LOG_ERROR("ArcheType '{}': 型 '{}' は使えません", _archetypeName, typeName);
            return {};
        }
        mask.set(typeId);
    }
    if ((mask & PoseComponentMask()).any()) {
        mask |= PoseComponentMask();
    }
    return mask;
}

} // namespace

void SetDirectory(const std::string& _directory) {
    Directory() = _directory;
}

bool IsValidName(const std::string& _name) {
    if (_name.empty() || _name.back() == '.' || _name.back() == ' ' || _name.find("..") != std::string::npos) {
        return false;
    }
    if (std::any_of(_name.begin(), _name.end(), [](unsigned char _c) { return _c < 32 || std::string_view("<>:\"/\\|?*").find(_c) != std::string_view::npos; })) {
        return false;
    }
    // 予約名は拡張子が付いても使えない("CON.foo" も不可)
    std::string stem = _name.substr(0, _name.find('.'));
    std::transform(stem.begin(), stem.end(), stem.begin(), [](char _c) { return (_c >= 'a' && _c <= 'z') ? static_cast<char>(_c - 'a' + 'A') : _c; });
    while (!stem.empty() && stem.back() == ' ') {
        stem.pop_back();
    }
    if (stem == "CON" || stem == "PRN" || stem == "AUX" || stem == "NUL") {
        return false;
    }
    return !(stem.size() == 4 && (stem.starts_with("COM") || stem.starts_with("LPT")) && stem[3] >= '0' && stem[3] <= '9');
}

bool Exists(const std::string& _name) {
    std::error_code error;
    return IsValidName(_name) && std::filesystem::exists(FilePath(_name), error);
}

std::vector<std::string> ListNames() {
    std::vector<std::string> names;
    try {
        std::error_code error;
        for (const auto& entry : std::filesystem::directory_iterator(Utf8Path(Directory()), error)) {
            if (entry.path().extension() != kExtension) {
                continue;
            }
            const std::u8string stem = entry.path().stem().u8string();
            std::string name(stem.begin(), stem.end());
            if (Load(name).any()) {
                names.push_back(std::move(name));
            }
        }
    } catch (const std::exception& e) {
        LOG_ERROR("ArcheType の一覧を作れません: {}", e.what());
    }
    std::sort(names.begin(), names.end());
    return names;
}

ComponentMask Load(const std::string& _name) {
    if (!IsValidName(_name)) {
        LOG_ERROR("ArcheType '{}': 名前が不正です", _name);
        return {};
    }
    try {
        std::ifstream file(FilePath(_name));
        if (!file) {
            LOG_ERROR("ArcheType '{}' がありません", _name);
            return {};
        }
        const nlohmann::json json = nlohmann::json::parse(file);
        // 名前はファイル名で決める。中の name は欠けていないことだけ確かめる(ファイルの複製・改名を許す)
        json.at("name").get<std::string>();
        const ComponentMask mask = MakeMask(json.at("components").get<std::vector<std::string>>(), _name);
        if (mask.none()) {
            LOG_ERROR("ArcheType '{}': 使える型がありません", _name);
        }
        return mask;
    } catch (const std::exception& e) {
        LOG_ERROR("ArcheType '{}' を読めません: {}", _name, e.what());
        return {};
    }
}

bool Save(const std::string& _name, const std::vector<std::string>& _typeNames) {
    if (!IsValidName(_name)) {
        LOG_ERROR("ArcheType '{}': 名前が不正です", _name);
        return false;
    }
    const ComponentMask mask = MakeMask(_typeNames, _name);
    if (mask.none()) {
        return false;
    }
    // 型 ID は実行ごとに変わりうるので、型名で保存する
    std::vector<std::string> typeNames;
    for (ComponentTypeId typeId = 0; typeId < kMaxComponentTypes; ++typeId) {
        if (mask.test(typeId)) {
            typeNames.push_back(ComponentRegistry::GetInstance()->GetTypeName(typeId));
        }
    }
    try {
        std::filesystem::create_directories(Utf8Path(Directory()));
        std::ofstream file(FilePath(_name));
        file << nlohmann::json{{"name", _name}, {"components", typeNames}}.dump(4);
        file.close();
        if (!file) {
            LOG_ERROR("ArcheType '{}' を書けません", _name);
            return false;
        }
        return true;
    } catch (const std::exception& e) {
        LOG_ERROR("ArcheType '{}' を書けません: {}", _name, e.what());
        return false;
    }
}

} // namespace OriGine::ArchetypeAsset
