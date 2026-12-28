#include "GpuCulling.hlsli"

// D3D12_RAYTRACING_INSTANCE_DESC
struct TlasInstance
{
    float4 transform[3]; // 列ベクトル形式の 3x4
    uint idAndMask;
    uint hitGroupAndFlags;
    uint2 blas;
};
RWStructuredBuffer<TlasInstance> gTlasInstances : register(u5);

[numthreads(64, 1, 1)]
void main(uint3 id : SV_DispatchThreadID)
{
    if (id.x >= gPartCount)
    {
        return;
    }
    Part part = gParts[id.x];
    Instance instance = gInstances[part.instance];
    Model model = gModels[instance.model];
    uint lod = min(gStates[part.instance] & ~kStateVisible, instance.maxLod);

    // 板で描いている間は影を落とさない(板の中に元の形があると、板全体が影になる)
    bool castsShadow = (instance.flags & kFlagEnabled) != 0 && gMaterials[id.x].enableLighting != 0 && lod != model.impostorLod;

    float4x4 world = transpose(mul(part.local, gWorlds[part.instance]));
    TlasInstance result;
    result.transform[0] = world[0];
    result.transform[1] = world[1];
    result.transform[2] = world[2];
    result.idAndMask = castsShadow ? 0xFF000000 : 0;
    result.hitGroupAndFlags = 0;
    result.blas = gBlases[part.blas + min(lod, model.lodMeshCount - 1)];
    gTlasInstances[id.x] = result;
}
