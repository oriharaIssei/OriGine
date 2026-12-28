#include "Object3dTextureColor.hlsli"

struct WorldTransform
{
    float4x4 world;
};

ConstantBuffer<WorldTransform> gWorldTransform : register(b0);

struct VertexShaderInput
{
    float4 pos : POSITION0;
    float2 texCoord : TEXCOORD0;
    float3 normal : NORMAL0;
    float4 color : COLOR0;
};

VertexShaderOutput main(VertexShaderInput input)
{
    VertexShaderOutput output;
    //mul は 行列の 積
    // カメラからの相対位置にしてから掛ける。遠い場所では、大きな座標どうしの足し引きで mm 単位の桁が落ちて絵が震える
    float4x4 relativeWorld = gWorldTransform.world;
    relativeWorld[3].xyz -= gViewProjection.cameraPos;
    float4x4 vpvMat = mul(mul(relativeWorld, gViewProjection.view), gViewProjection.projection);
    output.pos = mul(input.pos, vpvMat);
    output.texCoord = input.texCoord;
    output.normal = normalize(mul(input.normal, (float3x3) gWorldTransform.world));
    output.worldPos = mul(input.pos, gWorldTransform.world).xyz;
    output.color = input.color;
    return output;
}
