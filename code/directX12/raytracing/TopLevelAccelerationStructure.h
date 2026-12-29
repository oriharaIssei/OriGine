#pragma once

/// d3d12
#include <d3d12.h>
/// stl
#include <vector>

/// engine
// directX12
#include "directX12/DxResource.h"
#include "directX12/raytracing/RayTracingInstance.h"

/// stl
#include <functional>

/// math
#include "math/Matrix4x4.h"

namespace OriGine {

/// <summary>
/// TLAS (Top Level Acceleration Structure)
///     シーン全体の構造を管理し、複数のBLASを組み合わせて使用する。
/// </summary>
class TopLevelAccelerationStructure {
public:
    TopLevelAccelerationStructure();
    ~TopLevelAccelerationStructure();

    /// <summary>
    /// 初期化
    /// </summary>
    void Initialize();

    /// <summary>
    /// 終了処理
    /// </summary>
    void Finalize();

    /// <summary>
    /// 1フレーム分の構築を積む。数が前回と同じなら更新で済ませ、違えば作り直す
    /// </summary>
    /// <param name="_instances">CPU が決めたインスタンス</param>
    /// <param name="_gpuCount">GPU が書くインスタンスの数</param>
    /// <param name="_recordGpuInstances">書き込み先(D3D12_RAYTRACING_INSTANCE_DESC の列)を受け取り、_gpuCount 個を書く計算を積む</param>
    void Build(ID3D12Device8* _device, ID3D12GraphicsCommandList6* _commandList, const std::vector<RayTracingInstance>& _instances,
        uint32_t _gpuCount, const std::function<void(D3D12_GPU_VIRTUAL_ADDRESS)>& _recordGpuInstances);

private:
    /// <summary>
    /// 行列のコピー (3x4フォーマット)
    /// </summary>
    void CopyMatrix3x4(float (&_dst)[3][4], const Matrix4x4& _src);

private:
    // スクラッチリソース
    DxResource instanceResource_; // インスタンス記述子(D3D12_RAYTRACING_INSTANCE_DESC配列)を格納するリソース
    DxResource gpuInstanceResource_; // GPU が書くインスタンスがあるときの置き場。後ろに CPU の分を写す
    DxResource scratchResource_; // 生成時リソース (D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_DESCに格納されるため必要)
    DxResource resultResource_; // TLASの結果リソース

    D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_INPUTS inputs_; // TLASビルドに必要な入力情報（インスタンス数・フラグ等）
    D3D12_BUILD_RAYTRACING_ACCELERATION_STRUCTURE_DESC buildDesc_; // TLASビルド/更新コマンド発行用の記述子


public:
    /// <summary>
    /// リソースの取得
    /// </summary>
    /// <returns>リソース</returns>
    ID3D12Resource* GetResource() {
        return resultResource_.GetResource().Get();
    }
};

} // namespace OriGine
