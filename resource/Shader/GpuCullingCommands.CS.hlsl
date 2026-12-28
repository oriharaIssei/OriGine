#include "GpuCulling.hlsli"

[numthreads(64, 1, 1)]
void main(uint3 id : SV_DispatchThreadID)
{
    if (id.x >= gSlotCount)
    {
        return;
    }
    Slot slot = gSlots[id.x];
    uint start = gBlockStarts[slot.firstBlock];
    gCommands[id.x].start = start;
    gCommands[id.x].instanceCount = gBlockStarts[slot.firstBlock + slot.blockCount] - start;
}
