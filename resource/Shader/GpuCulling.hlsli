// インスタンス描画のカリングを GPU で行うための共通の定義。C++ 側の対は InstancedMeshManager.h の GpuDriven 名前空間。
// 流れ: Cull(1体ごとに見えるか・LOD)→ Count(候補256件ごとに描く数)→ Scan(累積和)→ Emit(詰めて書く)→ Commands(描画の引数)
// 詰める位置を InterlockedAdd で決めないのは、並び順が毎フレーム変わり、半透明の重なりがちらつくため

static const uint kBlockSize = 256; // 候補をまとめる単位。1つの描画の候補は必ずブロックの先頭から始まる
static const uint kBlockWords = 8;  // kBlockSize / 32
static const uint kInvalid = 0xFFFFFFFF;

static const uint kStateVisible = 0x80000000; // 状態の最上位ビット。残りは LOD の段
static const uint kFlagEnabled = 1;   // 描く(IsRender)
static const uint kFlagNeverCull = 2; // Matrix を持たないので、画面外の判定をしない

struct Instance
{
    float3 center; // モデル空間の包む球。半径が負なら大きさ不明(消さない)
    float radius;
    uint model;
    uint flags;
    uint maxLod; // これより粗い段は使わない(テクスチャを差し替えた物は板にできない、など)
    uint padding;
};

struct Model
{
    float switchSizes[7]; // SelectLod に渡す境目
    uint switchCount;
    uint impostorLod; // 板で描く段。無ければ kInvalid
    uint lodMeshCount;
    uint2 padding;
};

struct Part // 1体のメッシュ1つ
{
    float4x4 local;
    uint instance;
    uint blas; // gBlases の先頭(段ごとに並ぶ)
    uint2 padding;
};

struct Material
{
    float4 color;
    int enableLighting;
    float3 padding;
    float4x4 uvTransform;
    float shininess;
    float3 specularColor;
    float environmentCoefficient;
};

struct Candidate // 「この部品がこの段なら、この描画に入る」
{
    uint part; // 埋め草は kInvalid
    uint instance; // gParts を引かずに判定できるよう、写しを持つ
    uint lod;
};

struct Slot // 描画1回分
{
    uint firstBlock;
    uint blockCount;
};

struct DrawItem // 頂点シェーダが読む、描く物1つ
{
    float4x4 world;
    uint material;
    int cell; // 板の方位の番号。板でなければ -1
};

struct DrawCommand // ExecuteIndirect の引数。start と instanceCount だけを GPU が書く
{
    uint vertexBufferView[4];
    uint indexBufferView[4];
    uint start;
    uint textureIndex;
    uint indexCount;
    uint instanceCount;
    uint firstIndex;
    int baseVertex;
    uint firstInstance;
    uint padding;
};

cbuffer CullingConstants : register(b0)
{
    float4 gPlanes[6]; // カメラ相対の視錐台。内側が正
    float3 gCameraPos;
    float gProjectionScale;
    uint gInstanceCount;
    uint gPartCount;
    uint gBlockCount;
    uint gSlotCount;
    uint gCullingEnabled;
};

StructuredBuffer<float4x4> gWorlds : register(t0);
StructuredBuffer<Instance> gInstances : register(t1);
StructuredBuffer<Model> gModels : register(t2);
StructuredBuffer<Part> gParts : register(t3);
StructuredBuffer<Material> gMaterials : register(t4);
StructuredBuffer<Candidate> gCandidates : register(t5);
StructuredBuffer<Slot> gSlots : register(t6);
StructuredBuffer<uint2> gBlases : register(t7);

RWStructuredBuffer<uint> gStates : register(u0);
RWStructuredBuffer<uint> gBlockMasks : register(u1);
RWStructuredBuffer<uint> gBlockStarts : register(u2); // Count が個数を書き、Scan が先頭の位置に置き換える。要素数は gBlockCount + 1
RWStructuredBuffer<DrawItem> gDrawItems : register(u3);
RWStructuredBuffer<DrawCommand> gCommands : register(u4);
