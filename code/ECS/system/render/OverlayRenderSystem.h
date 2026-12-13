#pragma once
#include "TexturedMeshRenderSystemWithoutRaytracing.h"

namespace OriGine {

/// <summary>
/// オーバーレイ描画を行うシステム
/// 3d Objectを深度テスト無しで描画する
/// Model やPrimitiveのRendererを持つEntityを対象とする
/// </summary>
class OverlayRenderSystem
    : public TexturedMeshRenderSystemWithoutRaytracing {
public:
    OverlayRenderSystem();
    ~OverlayRenderSystem() override;

    /// <summary>
    /// PSOの作成
    /// </summary>
    void CreatePSO() override;

    /// <summary>
    /// 何も登録しない(Overlay は未移行)。
    /// 基底は「Model / Primitive レンダラーを持つ全 Entity」を描画対象にするが、従来の Overlay は
    /// entities_ への明示登録で「Overlay で描く Entity」だけを選んでいた。コンポーネントにはその区別が無く、
    /// 継承したままだと全 Entity を深度テスト無しで二重に描いてしまうため、区別の方法が決まるまで無効にしている
    /// </summary>
    void DispatchRenderers() override;
};

} // namespace OriGine
