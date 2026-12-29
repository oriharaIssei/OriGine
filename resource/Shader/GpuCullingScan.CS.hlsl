#include "GpuCulling.hlsli"

// 個数の列を、先頭からの累積和(自分より前の合計)に置き換える。1グループで 256 件ずつ進める
static const uint kWidth = 256;

groupshared uint sSum[kWidth];
groupshared uint sCarry;

[numthreads(kWidth, 1, 1)]
void main(uint index : SV_GroupIndex)
{
    if (index == 0)
    {
        sCarry = 0;
    }
    // 最後の要素には全体の合計が入る
    for (uint base = 0; base <= gBlockCount; base += kWidth)
    {
        uint position = base + index;
        uint count = position < gBlockCount ? gBlockStarts[position] : 0;
        sSum[index] = count;
        GroupMemoryBarrierWithGroupSync();

        // 幅を倍々にして足し込む(8段で 256 件)。書く側と読む側の番号が重ならないので、段の間だけ待てばよい
        for (uint stride = 1; stride < kWidth; stride <<= 1)
        {
            if ((index & stride) != 0)
            {
                sSum[index] += sSum[(index & ~(stride - 1)) - 1];
            }
            GroupMemoryBarrierWithGroupSync();
        }

        if (position <= gBlockCount)
        {
            gBlockStarts[position] = sCarry + sSum[index] - count;
        }
        GroupMemoryBarrierWithGroupSync();
        if (index == kWidth - 1)
        {
            sCarry += sSum[index];
        }
        GroupMemoryBarrierWithGroupSync();
    }
}
