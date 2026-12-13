#pragma once
#include "TexturedMeshRenderSystemWithoutRaytracing.h"

namespace OriGine {

/// <summary>
/// オーバーレイ描画を行うシステム
/// 3d Objectを深度テスト無しで描画する
/// Model や Primitive の Renderer と OverlayTag を持つ Entity を対象とする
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
    /// OverlayTag を持つ Entity のレンダラーだけを登録する。
    /// 基底は NoRaytracingTag 付きを描くが、Overlay は深度テスト無しの別 PSO で描く別経路なので、
    /// NoRaytracingTag の有無にかかわらず OverlayTag 付きを対象にする(他の2システムは OverlayTag 付きを除く)
    /// </summary>
    void DispatchRenderers() override;
};

} // namespace OriGine
