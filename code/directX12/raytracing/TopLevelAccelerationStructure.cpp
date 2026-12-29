#include "TopLevelAccelerationStructure.h"

/// engine
#include "EngineConfig.h"

using namespace OriGine;

TopLevelAccelerationStructure::TopLevelAccelerationStructure() {}
TopLevelAccelerationStructure::~TopLevelAccelerationStructure() {}

void TopLevelAccelerationStructure::Initialize() {}

void TopLevelAccelerationStructure::Finalize() {
    for (DxResource* resource : {&instanceResource_, &gpuInstanceResource_, &scratchResource_, &resultResource_}) {
        if (resource->IsValid()) {
            resource->Finalize();
        }
    }
    inputs_ = {};
}

void TopLevelAccelerationStructure::Build(ID3D12Device8* _device, ID3D12GraphicsCommandList6* _commandList, const std::vector<RayTracingInstance>& _instances,
    uint32_t _gpuCount, const std::function<void(D3D12_GPU_VIRTUAL_ADDRESS)>& _recordGpuInstances) {
    const UINT cpuCount    = static_cast<UINT>(_instances.size());
    const UINT totalCount  = cpuCount + _gpuCount;
    const UINT64 cpuBytes  = sizeof(D3D12_RAYTRACING_INSTANCE_DESC) * UINT64(cpuCount);
    const UINT64 gpuBytes  = sizeof(D3D12_RAYTRACING_INSTANCE_DESC) * UINT64(_gpuCount);
    // 更新は「数が同じ」ときだけ許される。内訳が変わったときも、置き場の大きさが変わるので作り直す
    const bool isRebuild = !resultResource_.IsValid() || totalCount != inputs_.NumDescs || (cpuBytes > 0 && instanceResource_.GetSizeInBytes() != cpuBytes) || gpuInstanceResource_.IsValid() != (_gpuCount > 0);

    if (isRebuild) {
        Finalize();
        if (cpuCount > 0) {
            instanceResource_.CreateUAVBuffer(_device, cpuBytes, D3D12_RESOURCE_FLAG_NONE, D3D12_RESOURCE_STATE_GENERIC_READ, D3D12_HEAP_TYPE_UPLOAD);
        }
        if (_gpuCount > 0) {
            gpuInstanceResource_.CreateUAVBuffer(_device, cpuBytes + gpuBytes);
        }

        inputs_               = {};
        inputs_.Type          = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_TYPE_TOP_LEVEL;
        inputs_.Flags         = D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_ALLOW_UPDATE;
        inputs_.NumDescs      = totalCount;
        inputs_.DescsLayout   = D3D12_ELEMENTS_LAYOUT_ARRAY;
        inputs_.InstanceDescs = (_gpuCount > 0 ? gpuInstanceResource_ : instanceResource_).GetResource()->GetGPUVirtualAddress();

        D3D12_RAYTRACING_ACCELERATION_STRUCTURE_PREBUILD_INFO info{};
        _device->GetRaytracingAccelerationStructurePrebuildInfo(&inputs_, &info);
        scratchResource_.CreateUAVBuffer(_device, (std::max)(info.ScratchDataSizeInBytes, info.UpdateScratchDataSizeInBytes));
        resultResource_.CreateUAVBuffer(_device, info.ResultDataMaxSizeInBytes, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS, D3D12_RESOURCE_STATE_RAYTRACING_ACCELERATION_STRUCTURE);
    }

    if (cpuCount > 0) {
        D3D12_RAYTRACING_INSTANCE_DESC* mapped = nullptr;
        instanceResource_.GetResource()->Map(0, nullptr, reinterpret_cast<void**>(&mapped));
        for (UINT i = 0; i < cpuCount; ++i) {
            const RayTracingInstance& instance = _instances[i];
            D3D12_RAYTRACING_INSTANCE_DESC data{};
            CopyMatrix3x4(data.Transform, Matrix4x4::Transpose(instance.matrix));
            data.InstanceID                          = instance.instanceID;
            data.InstanceContributionToHitGroupIndex = instance.hitGroupIdx;
            data.InstanceMask                        = instance.mask;
            data.Flags                               = instance.flags;
            data.AccelerationStructure               = instance.blas->GetGPUVirtualAddress();
            mapped[i]                                = data;
        }
        instanceResource_.GetResource()->Unmap(0, nullptr);
    }

    if (_gpuCount > 0) {
        ID3D12Resource* target = gpuInstanceResource_.GetResource().Get();
        D3D12_RESOURCE_BARRIER barrier{};
        barrier.Type                   = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
        barrier.Transition.pResource   = target;
        barrier.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
        if (cpuCount > 0) {
            _commandList->CopyBufferRegion(target, gpuBytes, instanceResource_.GetResource().Get(), 0, cpuBytes);
            barrier.Transition.StateBefore = D3D12_RESOURCE_STATE_COPY_DEST;
            barrier.Transition.StateAfter  = D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
            _commandList->ResourceBarrier(1, &barrier);
        }
        _recordGpuInstances(target->GetGPUVirtualAddress());
        barrier.Transition.StateBefore = D3D12_RESOURCE_STATE_UNORDERED_ACCESS;
        barrier.Transition.StateAfter  = D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;
        _commandList->ResourceBarrier(1, &barrier);
    }

    buildDesc_                                  = {};
    buildDesc_.DestAccelerationStructureData    = resultResource_.GetResource()->GetGPUVirtualAddress();
    buildDesc_.ScratchAccelerationStructureData = scratchResource_.GetResource()->GetGPUVirtualAddress();
    buildDesc_.Inputs                           = inputs_;
    if (!isRebuild) {
        buildDesc_.SourceAccelerationStructureData = buildDesc_.DestAccelerationStructureData;
        buildDesc_.Inputs.Flags |= D3D12_RAYTRACING_ACCELERATION_STRUCTURE_BUILD_FLAG_PERFORM_UPDATE;
    }
    _commandList->BuildRaytracingAccelerationStructure(&buildDesc_, 0, nullptr);

    D3D12_RESOURCE_BARRIER barrier{};
    barrier.Type          = D3D12_RESOURCE_BARRIER_TYPE_UAV;
    barrier.UAV.pResource = resultResource_.GetResource().Get();
    _commandList->ResourceBarrier(1, &barrier);
}

void TopLevelAccelerationStructure::CopyMatrix3x4(float (&_dst)[3][4], const Matrix4x4& _src) {
    for (int r = 0; r < 3; ++r) {
        for (int c = 0; c < 4; ++c) {
            _dst[r][c] = _src.m[r][c];
        }
    }
}
