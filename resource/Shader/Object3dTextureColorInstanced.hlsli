
struct InstancedVertexShaderOutput
{
    float4 pos      : SV_Position;
    float3 normal   : NORMAL0;
    float2 texCoord : TEXCOORD0;
    float4 color    : COLOR0;
    float3 worldPos : POSITION0;
    nointerpolation uint material : TEXCOORD1;
    nointerpolation int cell : TEXCOORD2; // 板で描くときの方位の番号。板でなければ -1
};

struct ViewProjection
{
    float3 cameraPos;
    float4x4 view;
    float4x4 viewTranspose;
    float4x4 projection;
};

ConstantBuffer<ViewProjection> gViewProjection : register(b2);
