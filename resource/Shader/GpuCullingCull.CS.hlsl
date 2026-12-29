#include "GpuCulling.hlsli"

// C++ の SelectLod と同じ計算。片方だけ変えないこと
static const float kLodHysteresis = 0.1f;

uint SelectLod(float size, uint current, Model model)
{
    uint lod = min(current, model.switchCount);
    while (lod < model.switchCount && size < model.switchSizes[lod] * (1.0f - kLodHysteresis))
    {
        ++lod;
    }
    while (lod > 0 && size > model.switchSizes[lod - 1] * (1.0f + kLodHysteresis))
    {
        --lod;
    }
    return lod;
}

[numthreads(64, 1, 1)]
void main(uint3 id : SV_DispatchThreadID)
{
    if (id.x >= gInstanceCount)
    {
        return;
    }
    Instance instance = gInstances[id.x];
    if ((instance.flags & kFlagEnabled) == 0)
    {
        gStates[id.x] &= ~kStateVisible;
        return;
    }

    float4x4 world = gWorlds[id.x];
    // 先にカメラからの差を取る。遠い場所では、大きな座標のまま掛けると桁が落ちる
    float3 center = mul(instance.center, (float3x3) world) + (world[3].xyz - gCameraPos);

    // 伸び率の上限(Gershgorin)。C++ の BoundingSphere::Transformed と同じ
    float3 x = world[0].xyz;
    float3 y = world[1].xyz;
    float3 z = world[2].xyz;
    float xy = abs(dot(x, y));
    float yz = abs(dot(y, z));
    float zx = abs(dot(z, x));
    float radius = instance.radius * sqrt(max(dot(x, x) + xy + zx, max(dot(y, y) + xy + yz, dot(z, z) + yz + zx)));

    bool isKnown = instance.radius >= 0.0f;
    bool isVisible = true;
    if (isKnown && gCullingEnabled != 0 && (instance.flags & kFlagNeverCull) == 0)
    {
        for (uint i = 0; i < 6; ++i)
        {
            isVisible = isVisible && dot(gPlanes[i].xyz, center) + gPlanes[i].w >= -radius;
        }
    }

    // 画面外でも決める。影を落とす形(レイトレ)にも同じ段を使うため
    uint lod = 0;
    if (isKnown)
    {
        float size = radius * gProjectionScale / max(length(center), max(radius, 1e-6f));
        lod = SelectLod(size, gStates[id.x] & ~kStateVisible, gModels[instance.model]);
        lod = min(lod, instance.maxLod);
    }
    gStates[id.x] = lod | (isVisible ? kStateVisible : 0);
}
