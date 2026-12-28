#include "GpuCulling.hlsli"

groupshared uint sMask[kBlockWords];

[numthreads(kBlockSize, 1, 1)]
void main(uint3 group : SV_GroupID, uint index : SV_GroupIndex)
{
    if (index < kBlockWords)
    {
        sMask[index] = 0;
    }
    GroupMemoryBarrierWithGroupSync();

    Candidate candidate = gCandidates[group.x * kBlockSize + index];
    if (candidate.part != kInvalid)
    {
        uint owner = gParts[candidate.part].instance;
        uint state = gStates[owner];
        uint lod = min(state & ~kStateVisible, gInstances[owner].maxLod);
        if ((state & kStateVisible) != 0 && lod == candidate.lod)
        {
            InterlockedOr(sMask[index / 32], 1u << (index % 32));
        }
    }
    GroupMemoryBarrierWithGroupSync();

    if (index < kBlockWords)
    {
        gBlockMasks[group.x * kBlockWords + index] = sMask[index];
    }
    if (index == 0)
    {
        uint count = 0;
        for (uint i = 0; i < kBlockWords; ++i)
        {
            count += countbits(sMask[i]);
        }
        gBlockStarts[group.x] = count;
    }
}
