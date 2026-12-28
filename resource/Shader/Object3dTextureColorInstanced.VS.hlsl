#include "Object3dTextureColorInstanced.hlsli"

// GpuCulling.hlsli の DrawItem と同じ
struct DrawItem
{
    float4x4 world;
    uint material;
    int cell;
};

StructuredBuffer<DrawItem> gDrawItems : register(t6);

// ExecuteIndirect が描画ごとに書き換える
cbuffer DrawConstants : register(b6)
{
    uint gStart;
    uint gTextureIndex;
};

struct VertexShaderInput
{
    float4 pos      : POSITION0;
    float2 texCoord : TEXCOORD0;
    float3 normal   : NORMAL0;
    float4 color    : COLOR0;
    uint instanceId : SV_InstanceID;
};

InstancedVertexShaderOutput main(VertexShaderInput input)
{
    InstancedVertexShaderOutput output;
    // SV_InstanceID は描画ごとに 0 から始まる
    DrawItem item = gDrawItems[gStart + input.instanceId];
    float4x4 world = item.world;
    // カメラからの相対位置にしてから掛ける。遠い場所では、大きな座標どうしの足し引きで mm 単位の桁が落ちて絵が震える
    float4x4 relativeWorld = world;
    relativeWorld[3].xyz -= gViewProjection.cameraPos;
    float4x4 vpvMat = mul(mul(relativeWorld, gViewProjection.view), gViewProjection.projection);
    output.pos        = mul(input.pos, vpvMat);
    output.texCoord   = input.texCoord;
    output.normal     = normalize(mul(input.normal, (float3x3) world));
    output.worldPos   = mul(input.pos, world).xyz;
    output.color      = input.color;
    output.material   = item.material;
    output.cell       = item.cell;
    return output;
}
