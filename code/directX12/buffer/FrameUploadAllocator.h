#pragma once

/// stl
#include <cstddef>
#include <cstring>
#include <vector>

/// engine
#include "ConceptHasBuffer.h"
#include "directX12/DxResource.h"

namespace OriGine {

/// <summary>
/// そのフレームの描画だけで使う定数バッファを切り出す upload ヒープ。
/// Entity ごとに committed resource を持たせると、まとめて描く(=使わない)場合でも 1本 64KB かかるため、個別に描く時にだけここから取る。
/// 面は1つでよい: コマンドを実行する経路(Engine::ScreenPostDraw / RenderTexture::PostDraw など)は
/// すべてフェンスの完了を待ってから戻るので、Reset を呼ぶ時点で GPU はどの領域も読んでいない。
/// フレームを重ねて実行するように変える場合は、同時に走るフレーム数だけ面を持つこと。
/// メインスレッドでの記録専用(排他はしない)
/// </summary>
class FrameUploadAllocator {
public:
    static FrameUploadAllocator* GetInstance();

    /// <summary>_value を定数バッファの形にして置き、その GPU アドレスを返す。nullptr ならゼロで埋める</summary>
    template <HasInConstantBuffer T>
    D3D12_GPU_VIRTUAL_ADDRESS UploadConstant(const T* _value) {
        typename T::ConstantBuffer data;
        std::memset(&data, 0, sizeof(data)); // パディングと「値が無い」場合のため
        if (_value) {
            data = *_value;
        }
        return Upload(&data, sizeof(data));
    }

    /// <summary>先頭から使い直す。GPU の完了を待った後にだけ呼ぶ</summary>
    void Reset() {
        page_   = 0;
        offset_ = 0;
    }
    void Finalize();

private:
    static constexpr size_t kPageSize = 64 * 1024; // committed resource の最小占有サイズ

    struct Page {
        DxResource buffer;
        std::byte* mapped = nullptr; // Map したまま使う
    };

    D3D12_GPU_VIRTUAL_ADDRESS Upload(const void* _data, size_t _size);

    std::vector<Page> pages_;
    size_t page_   = 0;
    size_t offset_ = 0;
};

} // namespace OriGine
