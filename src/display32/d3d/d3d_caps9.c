/*
 * DDI 9's D3DCAPS9 tail (d3d_caps9.h).
 */
#include "d3d_caps9.h"

/* D3DDEVCAPS2_STREAMOFFSET, d3d9caps.h 37. */
#define V9X_D3DDEVCAPS2_STREAMOFFSET 0x00000001ul
/* D3DCAPS2_DYNAMICTEXTURES, d3d9caps.h 265. */
#define V9X_D3DCAPS2_DYNAMICTEXTURES 0x20000000ul
/* D3DPRASTERCAPS_SCISSORTEST, d3d9caps.h 139. */
#define V9X_D3DPRASTERCAPS_SCISSORTEST 0x01000000ul

void v9x_d3d_caps9_tail(V9X_D3D_CAPS9_TAIL *tail, v9x_u32 adapter_ordinal)
{
    v9x_u8 *bytes = (v9x_u8 *)tail;
    v9x_u32 at;

    /* Zero first: no displacement maps or StretchRect from textures, no
     * N-patches, no declaration types beyond the ones that need no bit,
     * no StretchRect filters, no VS 2.0, PS 2.0 or 3.0 caps and no vertex
     * textures (spec section 3). */
    for (at = 0ul; at < (v9x_u32)sizeof(*tail); ++at) {
        bytes[at] = 0u;
    }

    /* Stream offsets, which the DirectX 9.0c runtime requires of a DDI 9
     * driver: without them its debug build reports "DX9 Driver did not
     * set D3DDEVCAPS2_STREAMOFFSET!" and offers no HAL (the 4570, boot
     * 347). SETSTREAMSOURCE2's offset is applied to every DDI 9 draw
     * (d3d_core.c's ddi9_stream_offset). */
    tail->DevCaps2 = V9X_D3DDEVCAPS2_STREAMOFFSET;

    /* One adapter, alone in its group. Whether the runtime takes these
     * from the driver or fills them itself is the spec's question 3. */
    tail->MasterAdapterOrdinal = adapter_ordinal;
    tail->AdapterOrdinalInGroup = 0ul;
    tail->NumberOfAdaptersInGroup = 1ul;

    /* One render target: every engine here writes one colour buffer. */
    tail->NumSimultaneousRTs = 1ul;
}

/* Dynamic textures: the debug runtime disables a DDI 9 HAL without them,
 * "DX9 Device must support dynamic textures and support at least 1
 * NumSimultaneousRTs" (the 4570, boot 348). Every texture here is
 * already lockable by the CPU, which is what a dynamic one asks for. */
v9x_u32 v9x_d3d_caps9_caps2(v9x_u32 caps2)
{
    return caps2 | V9X_D3DCAPS2_DYNAMICTEXTURES;
}

/* The scissor test: the debug runtime disables a DDI 9 HAL without it,
 * "DX9 Device has to support Scissor test" (the 4570, boot 349). */
v9x_u32 v9x_d3d_caps9_raster(v9x_u32 raster)
{
    return raster | V9X_D3DPRASTERCAPS_SCISSORTEST;
}
