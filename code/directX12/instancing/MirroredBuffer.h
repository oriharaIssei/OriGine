#pragma once

/// microsoft
#include <d3d12.h>
#include <wrl.h>

/// stl
#include <atomic>
#include <cstring>
#include <vector>

/// engine
#include "directX12/DxResource.h"

namespace OriGine {

/// <summary>
/// GPU に置いたままにする配列。CPU 側に写しを持ち、変わった所だけを送る
/// </summary>
/// <remarks>
/// 写し(読む用)と転送元(書く用)を分けているのは、転送元のメモリは CPU から読むと極端に遅く、比較に使えないため。
/// 毎フレーム GPU の完了を待つ作りなので、転送元は1つで足りる。
/// ponytail: 描画を複数フレーム先行させるなら、転送元をフレーム数分に増やす
/// </remarks>
template <typename T>
class MirroredBuffer {
public:
    /// <summary>この件数ごとに「変わった」を記録する。細かいほど送る量は減り、転送命令は増える</summary>
    static constexpr uint32_t kBlockSize = 64;

    /// <summary>増えた要素は既定値になり、GPU にも送る</summary>
    void Resize(ID3D12Device* _device, uint32_t _count) {
        const size_t oldSize = data_.size();
        if (_count > capacity_) {
            capacity_ = (std::max)(_count, (std::max)(capacity_ * 2, 256u));
            Release();
            const size_t bytes = sizeof(T) * capacity_;
            buffer_.CreateUAVBuffer(_device, bytes, D3D12_RESOURCE_FLAG_NONE, D3D12_RESOURCE_STATE_COMMON);
            upload_.CreateBufferResource(_device, bytes);
            const D3D12_RANGE noRead{0, 0};
            upload_.GetResource()->Map(0, &noRead, reinterpret_cast<void**>(&mapped_));
            std::memcpy(static_cast<void*>(mapped_), data_.data(), sizeof(T) * data_.size());
            dirty_ = std::vector<std::atomic<uint8_t>>((capacity_ + kBlockSize - 1) / kBlockSize);
            for (size_t i = 0; i < data_.size(); i += kBlockSize) {
                dirty_[i / kBlockSize].store(1, std::memory_order_relaxed);
            }
        }
        data_.resize(_count);
        // 増えた要素も送る。写しにだけ足すと GPU 側は 0 のままになり、既定値と同じ値を Set しない呼び出し側は食い違いに気づけない
        if (_count > oldSize) {
            std::memcpy(static_cast<void*>(mapped_ + oldSize), data_.data() + oldSize, sizeof(T) * (_count - oldSize));
            for (size_t block = oldSize / kBlockSize; block <= (_count - 1) / kBlockSize; ++block) {
                dirty_[block].store(1, std::memory_order_relaxed);
            }
        }
    }

    uint32_t Size() const { return static_cast<uint32_t>(data_.size()); }
    const T& operator[](size_t _index) const { return data_[_index]; }

    /// <summary>違う要素を担当する限り、複数スレッドから呼んでよい</summary>
    void Set(size_t _index, const T& _value) {
        data_[_index] = _value;
        std::memcpy(static_cast<void*>(mapped_ + _index), &_value, sizeof(T));
        dirty_[_index / kBlockSize].store(1, std::memory_order_relaxed);
    }

    /// <summary>変わった所の転送を積む。1つでも積んだら true(呼び出し側が状態遷移を積む)</summary>
    bool RecordUpload(ID3D12GraphicsCommandList* _commandList) {
        bool uploaded         = false;
        const uint32_t blocks = (Size() + kBlockSize - 1) / kBlockSize;
        for (uint32_t block = 0; block < blocks;) {
            if (!dirty_[block].load(std::memory_order_relaxed)) {
                ++block;
                continue;
            }
            const uint32_t first = block;
            while (block < blocks && dirty_[block].load(std::memory_order_relaxed)) {
                dirty_[block++].store(0, std::memory_order_relaxed);
            }
            const UINT64 begin = sizeof(T) * UINT64(first) * kBlockSize;
            const UINT64 end   = sizeof(T) * UINT64((std::min)(block * kBlockSize, Size()));
            _commandList->CopyBufferRegion(buffer_.GetResource().Get(), begin, upload_.GetResource().Get(), begin, end - begin);
            uploadedBytes_ += end - begin;
            uploaded = true;
        }
        return uploaded;
    }

    ID3D12Resource* GetResource() const { return buffer_.GetResource().Get(); }
    D3D12_GPU_VIRTUAL_ADDRESS GetAddress() const { return buffer_.GetResource()->GetGPUVirtualAddress(); }
    /// <summary>前回呼んでから送ったバイト数(計測用)</summary>
    uint64_t TakeUploadedBytes() { return std::exchange(uploadedBytes_, 0); }

    void Finalize() {
        Release();
        data_.clear();
        dirty_.clear();
        capacity_ = 0;
    }

private:
    void Release() {
        if (buffer_.IsValid()) {
            buffer_.Finalize();
            upload_.Finalize();
        }
        mapped_ = nullptr;
    }

    std::vector<T> data_;
    std::vector<std::atomic<uint8_t>> dirty_;
    DxResource buffer_;
    DxResource upload_;
    T* mapped_              = nullptr;
    uint32_t capacity_      = 0;
    uint64_t uploadedBytes_ = 0;
};

} // namespace OriGine
