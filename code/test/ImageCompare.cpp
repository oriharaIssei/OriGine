#include "test/ImageCompare.h"

/// stl
#include <algorithm>
#include <cstdlib>

/// microsoft
#include <d3d12.h> // DirectXTex は、先に読まれていないと D3D12 用の関数を宣言しない

/// externals
#include <DirectXTex/DirectXTex.h>

/// engine
#include "directX12/DxCommand.h"
#include "directX12/DxSwapChain.h"
#include "directX12/RenderTexture.h"
#include "Engine.h"
#include "logger/Logger.h"

namespace OriGine::Test {

CapturedImage CaptureRenderTexture(const RenderTexture& _texture) {
    // 使うキューは描画と同じ種類なら何でもよい(呼ぶ側が GPU の完了まで待っている)
    DirectX::ScratchImage captured;
    const HRESULT hr = DirectX::CaptureTexture(
        Engine::GetInstance()->GetDxCommand()->GetCommandQueue().Get(),
        _texture.GetBackBuffer().Get(), false, captured,
        D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE, D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE);
    if (FAILED(hr)) {
        LOG_ERROR("CaptureRenderTexture: failed to read back the image. HRESULT: {:#x}", static_cast<uint32_t>(hr));
        return {};
    }
    const DirectX::Image& image = *captured.GetImage(0, 0, 0);
    return {{captured.GetPixels(), captured.GetPixels() + captured.GetPixelsSize()}, image.width, image.height, image.format};
}

bool SaveScreenPng(const std::filesystem::path& _path) {
    Engine* engine         = Engine::GetInstance();
    DxSwapChain* swapChain = engine->GetDxSwapChain();
    // Present でインデックスが進むので、表示したのは1つ前。FLIP_DISCARD は中身を保証しないが、次に描くまでは残る
    const UINT index = (swapChain->GetCurrentBackBufferIndex() + swapChain->GetBufferCount() - 1) % swapChain->GetBufferCount();

    DirectX::ScratchImage captured;
    const HRESULT hr = DirectX::CaptureTexture(
        engine->GetDxCommand()->GetCommandQueue().Get(), swapChain->GetBackBuffer(index).Get(), false, captured,
        D3D12_RESOURCE_STATE_PRESENT, D3D12_RESOURCE_STATE_PRESENT);
    if (FAILED(hr)) {
        LOG_ERROR("SaveScreenPng: failed to read back the screen. HRESULT: {:#x}", static_cast<uint32_t>(hr));
        return false;
    }
    const DirectX::Image& image = *captured.GetImage(0, 0, 0);
    CapturedImage screen{{captured.GetPixels(), captured.GetPixels() + captured.GetPixelsSize()}, image.width, image.height, image.format};
    // 画面はアルファを使わないが、PNG では透けて見えるので不透明にする
    for (size_t i = 3; i < screen.pixels.size(); i += 4) {
        screen.pixels[i] = 255;
    }
    return SavePng(screen, _path);
}

bool SavePng(const CapturedImage& _image, const std::filesystem::path& _path) {
    if (_image.pixels.empty()) {
        return false;
    }
    const DirectX::Image image{_image.width, _image.height, _image.format, _image.width * 4, _image.pixels.size(), const_cast<uint8_t*>(_image.pixels.data())};
    return SUCCEEDED(DirectX::SaveToWICFile(image, DirectX::WIC_FLAGS_NONE, DirectX::GetWICCodec(DirectX::WIC_CODEC_PNG), _path.wstring().c_str()));
}

size_t CountDifferentPixels(const std::vector<uint8_t>& _a, const std::vector<uint8_t>& _b, int _tolerance) {
    if (_a.size() != _b.size()) {
        return (std::max)(_a.size(), _b.size()) / 4;
    }
    size_t count = 0;
    for (size_t i = 0; i + 3 < _a.size(); i += 4) {
        bool isDifferent = false;
        for (size_t c = 0; c < 4; ++c) {
            isDifferent |= std::abs(int(_a[i + c]) - int(_b[i + c])) > _tolerance;
        }
        count += isDifferent ? 1 : 0;
    }
    return count;
}

size_t CountDrawnPixels(const std::vector<uint8_t>& _image) {
    size_t count = 0;
    for (size_t i = 0; i + 3 < _image.size(); i += 4) {
        count += _image[i] != _image[0] || _image[i + 1] != _image[1] || _image[i + 2] != _image[2] || _image[i + 3] != _image[3] ? 1 : 0;
    }
    return count;
}

} // namespace OriGine::Test
