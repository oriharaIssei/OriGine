#pragma once

/// ECS
// component
#include "ComponentReflection.h"
#include "ComponentTypeId.h"
#include "IComponent.h"

/// externals
#include "logger/Logger.h"
#include <nlohmann/json.hpp>

namespace OriGine {

/// <summary>
/// ComponentType 1つ分を JSON へ書き出す(Phase 3 D-1/D-4)。`kUsesDescriptorSerialization<ComponentType>`
/// が true の型は、型ID→ディスクリプタを引いて表経由(ToJsonViaDescriptor)で書く。それ以外は
/// 従来どおり ADL の to_json に任せる。
/// D-4 で表経由の型の手書き to_json/from_json を削除したため、表経由の型は ADL へフォールバック
/// できない(そもそも定義が無くコンパイルが通らない)。型IDが未採番/ディスクリプタ未登録という
/// 想定外の順序で呼ばれた場合でも、黙って壊れたデータを返さないよう LOG_ERROR を出したうえで
/// 空オブジェクトを返す(計測器と同じ原則: 捨てたことを数えて出す)。
/// ComponentInfo::toJson_ / fromJson_ の実体として ComponentRegistry::RegisterComponent<T> が使う
/// Scene / Entity 単位の保存・読み込みは SceneSerializer が受け持ち、これらはその下で ComponentInfo の関数ポインタに
/// 収める型ごとの変換だけを担う(テンプレートなので RegisterComponent&lt;T&gt; の側に置く必要がある)。
/// </summary>
template <IsComponent ComponentType>
inline nlohmann::json SerializeComponentValue(const ComponentType& _comp) {
    if constexpr (kUsesDescriptorSerialization<ComponentType>) {
        const ComponentTypeId typeId = ComponentTypeIdStorage<ComponentType>::id_;
        const TypeDesc* desc  = (typeId != kInvalidComponentTypeId) ? GetTypeDescriptor(typeId) : nullptr;
        if (desc) {
            nlohmann::json json = nlohmann::json::object();
            ToJsonViaDescriptor(json, &_comp, *desc);
            return json;
        }
        LOG_ERROR("SerializeComponentValue<{}>: ディスクリプタが未登録のため空オブジェクトを書き出す(手書きto_jsonはD-4で削除済み)", nameof<ComponentType>());
        return nlohmann::json::object();
    } else {
        return nlohmann::json(_comp);
    }
}

/// <summary>SerializeComponentValue の読み込み版。既定構築済みの _outComp に、JSON にあるフィールドだけ上書きする。</summary>
template <IsComponent ComponentType>
inline void DeserializeComponentValue(const nlohmann::json& _json, ComponentType& _outComp) {
    if constexpr (kUsesDescriptorSerialization<ComponentType>) {
        const ComponentTypeId typeId = ComponentTypeIdStorage<ComponentType>::id_;
        const TypeDesc* desc  = (typeId != kInvalidComponentTypeId) ? GetTypeDescriptor(typeId) : nullptr;
        if (desc) {
            FromJsonViaDescriptor(_json, &_outComp, *desc);
            return;
        }
        LOG_ERROR("DeserializeComponentValue<{}>: ディスクリプタが未登録のため読み込みを行わない", nameof<ComponentType>());
    } else {
        _outComp = _json.get<ComponentType>();
    }
}

} // namespace OriGine
