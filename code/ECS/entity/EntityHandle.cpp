#include "EntityHandle.h"

/// <summary>
/// エンティティハンドルのシリアライズ
/// </summary>
void OriGine::to_json(nlohmann::json& _j, const EntityHandle& _handle) {
    _j["uuid"] = uuids::to_string(_handle.uuid);
}

/// <summary>
/// エンティティハンドルのデシリアライズ
/// </summary>
void OriGine::from_json(const nlohmann::json& _j, EntityHandle& _handle) {
    // 旧 ComponentHandle で保存されたデータ(uuid の素の文字列)も読めるようにする。
    // ComponentHandle を EntityHandle に置き換えた箇所(Emitter の親、SpriteAnimation の対象など)の既存セーブ互換のため
    std::string uuidStr;
    if (_j.is_string()) {
        _j.get_to(uuidStr);
    } else {
        _j.at("uuid").get_to(uuidStr);
    }

    auto uuid = uuids::uuid::from_string(uuidStr);
    if (uuid.has_value()) {
        _handle.uuid = uuid.value();
    }
}
