#include "FrameUploadAllocator.h"

/// stl
#include <cassert>

/// engine
#include "directX12/DxDevice.h"
#include "Engine.h"

using namespace OriGine;

FrameUploadAllocator* FrameUploadAllocator::GetInstance() {
    static FrameUploadAllocator instance;
    return &instance;
}

D3D12_GPU_VIRTUAL_ADDRESS FrameUploadAllocator::Upload(const void* _data, size_t _size) {
    constexpr size_t kAlignment = D3D12_CONSTANT_BUFFER_DATA_PLACEMENT_ALIGNMENT;
    const size_t size           = (_size + kAlignment - 1) & ~(kAlignment - 1);
    assert(size <= kPageSize);

    if (offset_ + size > kPageSize) {
        ++page_;
        offset_ = 0;
    }
    if (page_ == pages_.size()) {
        Page page;
        page.buffer.CreateBufferResource(Engine::GetInstance()->GetDxDevice()->device_, kPageSize);
        page.buffer.GetResource()->Map(0, nullptr, reinterpret_cast<void**>(&page.mapped));
        pages_.push_back(std::move(page));
    }

    Page& page = pages_[page_];
    std::memcpy(page.mapped + offset_, _data, _size);
    const D3D12_GPU_VIRTUAL_ADDRESS address = page.buffer.GetResource()->GetGPUVirtualAddress() + offset_;
    offset_ += size;
    return address;
}

void FrameUploadAllocator::Finalize() {
    for (Page& page : pages_) {
        page.buffer.Finalize();
    }
    pages_.clear();
    Reset();
}
