#include "GpuTimer.h"

/// engine
#include "logger/Logger.h"

namespace OriGine {

GpuTimer& GpuTimer::GetInstance() {
    static GpuTimer instance;
    return instance;
}

bool GpuTimer::Prepare(ID3D12GraphicsCommandList* _commandList) {
    if (heap_) {
        return true;
    }
    Microsoft::WRL::ComPtr<ID3D12Device> device;
    _commandList->GetDevice(IID_PPV_ARGS(&device));

    D3D12_QUERY_HEAP_DESC heapDesc{};
    heapDesc.Type  = D3D12_QUERY_HEAP_TYPE_TIMESTAMP;
    heapDesc.Count = kMaxScopes * 2;

    D3D12_HEAP_PROPERTIES heapProperties{};
    heapProperties.Type = D3D12_HEAP_TYPE_READBACK;
    D3D12_RESOURCE_DESC desc{};
    desc.Dimension        = D3D12_RESOURCE_DIMENSION_BUFFER;
    desc.Width            = sizeof(uint64_t) * heapDesc.Count;
    desc.Height           = 1;
    desc.DepthOrArraySize = 1;
    desc.MipLevels        = 1;
    desc.SampleDesc.Count = 1;
    desc.Layout           = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    if (FAILED(device->CreateCommittedResource(&heapProperties, D3D12_HEAP_FLAG_NONE, &desc, D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&readback_)))
        || FAILED(device->CreateQueryHeap(&heapDesc, IID_PPV_ARGS(&heap_)))) {
        LOG_ERROR("GpuTimer: failed to create the query heap.");
        return false;
    }
    return true;
}

int32_t GpuTimer::Begin(ID3D12GraphicsCommandList* _commandList, CallCounter::Handle _counter) {
    if (count_ + 1 >= kMaxScopes || resolved_ || (count_ > 0 && commandList_ != _commandList) || !Prepare(_commandList)) {
        return -1;
    }
    if (count_ == 0) {
        // 0 番は「最初の区間からコマンドリストの終わりまで」。加速構造の構築などはドライバが後ろへずらすことがあり、区間の合計では漏れる
        static const CallCounter::Handle total = CallCounter::Register("GpuNs.Total");
        counters_[count_++]                    = total;
        _commandList->EndQuery(heap_.Get(), D3D12_QUERY_TYPE_TIMESTAMP, 0);
    }
    commandList_          = _commandList;
    const uint32_t index  = count_++;
    counters_[index]      = _counter;
    _commandList->EndQuery(heap_.Get(), D3D12_QUERY_TYPE_TIMESTAMP, index * 2);
    return static_cast<int32_t>(index);
}

void GpuTimer::End(ID3D12GraphicsCommandList* _commandList, int32_t _index) {
    if (_index >= 0) {
        _commandList->EndQuery(heap_.Get(), D3D12_QUERY_TYPE_TIMESTAMP, static_cast<UINT>(_index) * 2 + 1);
    }
}

void GpuTimer::Resolve(ID3D12GraphicsCommandList* _commandList) {
    if (count_ > 0 && commandList_ == _commandList && !resolved_) {
        _commandList->EndQuery(heap_.Get(), D3D12_QUERY_TYPE_TIMESTAMP, 1);
        _commandList->ResolveQueryData(heap_.Get(), D3D12_QUERY_TYPE_TIMESTAMP, 0, count_ * 2, readback_.Get(), 0);
        resolved_ = true;
    }
}

void GpuTimer::Collect(ID3D12CommandQueue* _queue) {
    if (!resolved_) {
        return;
    }
    UINT64 frequency = 0;
    uint64_t* ticks  = nullptr;
    const D3D12_RANGE read{0, sizeof(uint64_t) * count_ * 2};
    if (SUCCEEDED(_queue->GetTimestampFrequency(&frequency)) && frequency > 0 && SUCCEEDED(readback_->Map(0, &read, reinterpret_cast<void**>(&ticks)))) {
        for (uint32_t i = 0; i < count_; ++i) {
            const uint64_t begin = ticks[i * 2];
            const uint64_t end   = ticks[i * 2 + 1];
            if (end > begin) {
                CallCounter::Increment(counters_[i], static_cast<uint64_t>(static_cast<double>(end - begin) * 1.0e9 / static_cast<double>(frequency)));
            }
        }
        const D3D12_RANGE written{0, 0};
        readback_->Unmap(0, &written);
    }
    count_       = 0;
    resolved_    = false;
    commandList_ = nullptr;
}

void GpuTimer::Finalize() {
    heap_.Reset();
    readback_.Reset();
    count_    = 0;
    resolved_ = false;
}

} // namespace OriGine
