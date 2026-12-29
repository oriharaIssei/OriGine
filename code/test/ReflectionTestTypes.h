#pragma once

/// stl
#include <string>

/// ECS
#include "component/ComponentReflection.h"
#include "component/IComponent.h"

/// engine
#include "directX12/buffer/IConstantBuffer.h"

/// math
#include "math/Vector2.h"
#include "math/Vector4.h"

/// <summary>
/// 入れ子構造体(ORIGINE_STRUCT())のリフレクションをテストするためだけの型。
/// tools/ReflectionCodeGen/targets.txt に載せて生成物(ComponentDescriptors.generated.*)に入れているが、
/// EngineEditorComponents には登録しないので、エディタのコンポーネント一覧にもシーンの保存にも出ない。
/// 実在のコンポーネントには ORIGINE_STRUCT を使う型が無い(OutlineComponent / SmoothingEffectParam の削除後)ため、
/// 入れ子フィールドのオフセット計算(FieldUnwrap 経由 / 直接)と Save/Load の網羅をここで続ける。
/// </summary>
namespace OriGine {

/// <summary>IConstantBuffer 越しに持たれる入れ子構造体(FieldUnwrap&lt;IConstantBuffer&lt;X&gt;&gt; のオフセット計算を通る側)</summary>
struct ReflectionTestParam {
    ORIGINE_STRUCT();

    float width = 0.3f;
    Vec4f color = kWhite;

    struct ConstantBuffer {
        float width;
        float padding[3]; // 16バイトアライメント用パディング
        Vec4f color;

        ConstantBuffer& operator=(const ReflectionTestParam& _data) {
            width = _data.width;
            color = _data.color;
            return *this;
        }
    };
};

/// <summary>メンバとして直接持たれる入れ子構造体(FieldUnwrap の既定=オフセット0の側)</summary>
struct ReflectionTestPlain {
    ORIGINE_STRUCT();

    Vec2f size = {1.0f, 1.0f};
};

/// <summary>入れ子フィールドを2通りの持ち方(IConstantBuffer 越し / 直接)で持つテスト専用コンポーネント</summary>
struct ReflectionTestNestedComponent
    : public IComponent {
public:
    ORIGINE_COMPONENT();

    ReflectionTestNestedComponent() = default;
    ~ReflectionTestNestedComponent() = default;

    void Initialize(Scene* /*_scene*/, const EntityHandle& /*_owner*/) {}
    void Finalize() {}
    void Edit(Scene* /*_scene*/, const EntityHandle& /*_owner*/, const std::string& /*_parentLabel*/) {}

public:
    bool isActive = false;
    // ORIGINE_FIELD(no_save) の後ろが入れ子フィールドでも、表の組み立てが壊れないことを兼ねて確認する。
    // (旧 OutlineComponent::paramData と同じ形)
    ORIGINE_FIELD(no_save);
    IConstantBuffer<ReflectionTestParam> paramData;
    ReflectionTestPlain plain;
};

} // namespace OriGine
