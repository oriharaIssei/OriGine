#include "GpuCulling.hlsli"

// C++ の Impostor::MakeBillboard / kViewCount / kMargin と同じ計算。片方だけ変えないこと
static const int kViewCount = 8;
static const float kMargin = 1.15f;
static const float kPi = 3.14159265358979f;

float4x4 MakeBillboard(Instance instance, float4x4 world, out int cell)
{
    float3 center = mul(float4(instance.center, 1.0f), world).xyz;
    float3 toCamera = gCameraPos - center;
    float3 scale = max(float3(length(world[0].xyz), length(world[1].xyz), length(world[2].xyz)), 1e-6f);
    float3 axisX = world[0].xyz / scale.x;
    float3 axisY = world[1].xyz / scale.y;
    float3 axisZ = world[2].xyz / scale.z;

    // モデルの上方向は保ったまま、水平方向だけカメラに向ける
    float2 local = float2(dot(toCamera, axisX), dot(toCamera, axisZ));
    float turn = (local.x == 0.0f && local.y == 0.0f) ? 0.0f : atan2(local.x, local.y) * kViewCount / (2.0f * kPi);
    cell = ((int) floor(turn + 0.5f) + kViewCount) % kViewCount;

    local /= max(length(local), 1e-6f);
    float3 front = axisX * local.x + axisZ * local.y;
    float3 right = axisX * -local.y + axisZ * local.x;
    float width = instance.radius * kMargin * max(scale.x, scale.z);
    float height = instance.radius * kMargin * scale.y;
    return float4x4(float4(right * width, 0.0f), float4(axisY * height, 0.0f), float4(front * width, 0.0f), float4(center, 1.0f));
}

[numthreads(kBlockSize, 1, 1)]
void main(uint3 group : SV_GroupID, uint index : SV_GroupIndex)
{
    uint word = index / 32;
    uint bit = index % 32;
    uint mask = gBlockMasks[group.x * kBlockWords + word];
    if ((mask & (1u << bit)) == 0)
    {
        return;
    }

    uint position = gBlockStarts[group.x] + countbits(mask & ((1u << bit) - 1));
    for (uint i = 0; i < word; ++i)
    {
        position += countbits(gBlockMasks[group.x * kBlockWords + i]);
    }

    Candidate candidate = gCandidates[group.x * kBlockSize + index];
    Part part = gParts[candidate.part];
    Instance instance = gInstances[part.instance];
    float4x4 world = gWorlds[part.instance];

    DrawItem item;
    item.material = candidate.part;
    item.cell = -1;
    if (candidate.lod == gModels[instance.model].impostorLod)
    {
        item.world = MakeBillboard(instance, world, item.cell);
    }
    else
    {
        item.world = mul(part.local, world);
    }
    gDrawItems[position] = item;
}
