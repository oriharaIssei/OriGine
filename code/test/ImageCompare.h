#pragma once

/// stl
#include <cstdint>
#include <filesystem>
#include <vector>

/// microsoft
#include <dxgiformat.h>

/// DLL境界
#include "OriGineApi.h"

namespace OriGine {
class RenderTexture;
}

namespace OriGine::Test {

/// <summary>読み戻した画像。RGBA 8bit を詰めて並べる</summary>
struct CapturedImage {
    std::vector<uint8_t> pixels;
    size_t width       = 0;
    size_t height      = 0;
    DXGI_FORMAT format = DXGI_FORMAT_UNKNOWN;
};

/// <summary>直前に描いた絵を読み戻す。GPU の完了待ちが済んでいること。失敗したら pixels は空</summary>
CapturedImage CaptureRenderTexture(const RenderTexture& _texture);

bool SavePng(const CapturedImage& _image, const std::filesystem::path& _path);

/// <summary>直前に表示した画面を PNG で保存する。Engine::ScreenPostDraw の直後に呼ぶ</summary>
ORIGINE_API bool SaveScreenPng(const std::filesystem::path& _path);

/// <summary>画素の差。成分の差が _tolerance を超えた画素の数を返す(大きさが違えば全画素)</summary>
size_t CountDifferentPixels(const std::vector<uint8_t>& _a, const std::vector<uint8_t>& _b, int _tolerance = 0);

/// <summary>左上の画素(背景)と違う画素の数。真っ黒な画像どうしの比較で「一致」と言わないための確認</summary>
size_t CountDrawnPixels(const std::vector<uint8_t>& _image);

} // namespace OriGine::Test
