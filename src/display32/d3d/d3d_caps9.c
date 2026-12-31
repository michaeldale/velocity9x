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
/* D3DPRASTERCAPS_FOGTABLE and _WFOG, d3d9caps.h 170 and 176. */
#define V9X_D3DPRASTERCAPS_FOGTABLE 0x00000100ul
#define V9X_D3DPRASTERCAPS_WFOG     0x00100000ul

/* D3DPTFILTERCAPS_MINFPOINT, MINFLINEAR, MAGFPOINT, MAGFLINEAR. */
#define V9X_D3D_CAPS9_STRETCH_FILTERS 0x03000300ul

void v9x_d3d_caps9_tail(V9X_D3D_CAPS9_TAIL *tail, v9x_u32 adapter_ordinal)
{
    v9x_u8 *bytes = (v9x_u8 *)tail;
    v9x_u32 at;

    /* Zero first: no displacement maps or StretchRect from textures, no
     * N-patches, no declaration types beyond the ones that need no bit,
     * no VS 2.0, PS 2.0 or 3.0 caps and no vertex textures (spec section
     * 3). */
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

    /* StretchRect by either filter, which the core does (d3d_core.c,
     * v9x_d3d_ddi9_blt). Unclaimed, the runtime refuses the call, even
     * between rectangles of one size: Portal and Episode Two name LINEAR
     * for the copy their last pass covers the screen with, and do not look
     * at the answer (docs\issues\2026-12-30-stretchrect-filter-refused.md). */
    tail->StretchRectFilterCaps = V9X_D3D_CAPS9_STRETCH_FILTERS;
}

/* ps_2_0's register and slot limits (um\d3dhal.h 2424-2494; Microsoft
 * Learn's ps_2_0 page): 12 temporaries and 96 instruction slots (64
 * arithmetic, 32 texture); a 2.0 shader has no flow control, so it runs
 * at most its 96. */
#define V9X_D3D_CAPS9_PS20_TEMPS 12ul
#define V9X_D3D_CAPS9_PS20_SLOTS 96ul

/* D3DPMISCCAPS_FOGINFVF, driver-only (um\d3dhal.h 2315). */
#define V9X_D3DPMISCCAPS_FOGINFVF 0x00002000ul

/* Without it the debug runtime disables the HAL: "Device that support at
 * least shader 2.0 has to support separate fog in FVF" (the 4570, boot
 * 354). Microsoft Learn's "Clamping Fog Intensity Per Pixel" page: a
 * shader 2.0 driver must set it, and the runtime then sets
 * D3DPMISCCAPS_FOGANDSPECULARALPHA itself and stops clamping fog. */
v9x_u32 v9x_d3d_caps9_misc_ps20(v9x_u32 misc)
{
    return misc | V9X_D3DPMISCCAPS_FOGINFVF;
}

void v9x_d3d_caps9_vs20(V9X_D3D_CAPS9_TAIL *tail)
{
    tail->VS20Caps = 0ul;
    tail->VS20DynamicFlowControlDepth = 0ul;
    tail->VS20NumTemps = 12ul;
    tail->VS20StaticFlowControlDepth = 1ul;
    tail->MaxVShaderInstructionsExecuted = 65535ul;
}

/*
 * vs_3_0's limits (um\d3dhal.h; Microsoft Learn's vs_3_0 page), the VS
 * 3.0 list's least, as r3d_vs20.c writes the program out: predication
 * (D3DVS20CAPS_PREDICATION 1), if/else 24 deep (its 24 masks), loops 4,
 * 32 temporaries, 512 slots; and the rest of Microsoft Learn's
 * "Reporting Capabilities for Shader 3 Support" for the vertex side,
 * which a 9.0c runtime refuses the HAL without (GetDeviceCaps
 * NOTAVAILABLE, measured 2026-12-22): vertex elements sharing an offset
 * (D3DDEVCAPS2_VERTEXELEMENTSCANSHARESTREAMOFFSET 40h), point filtering
 * for vertex textures (no format is offered for one, so texldl reads
 * 0), and the declaration types UBYTE4, UBYTE4N, SHORT2N, SHORT4N,
 * USHORT2N, USHORT4N and FLOAT16_2/4 (r3d_vs11.c fetches them).
 */
#define V9X_D3D_CAPS9_VS30_CAPS          0x00000001ul
#define V9X_D3D_CAPS9_VS30_DYNAMIC_DEPTH 24ul
#define V9X_D3D_CAPS9_VS30_STATIC_DEPTH  4ul
#define V9X_D3D_CAPS9_VS30_TEMPS         32ul
#define V9X_D3D_CAPS9_VS30_SLOTS         512ul
#define V9X_D3D_CAPS9_VS30_DEVCAPS2      0x00000040ul
#define V9X_D3D_CAPS9_VS30_DECLTYPES     0x0000033ful
#define V9X_D3D_CAPS9_VS30_VTX_FILTER    0x01000100ul

void v9x_d3d_caps9_vs30(V9X_D3D_CAPS9_TAIL *tail)
{
    tail->VS20Caps = V9X_D3D_CAPS9_VS30_CAPS;
    tail->VS20DynamicFlowControlDepth = V9X_D3D_CAPS9_VS30_DYNAMIC_DEPTH;
    tail->VS20NumTemps = V9X_D3D_CAPS9_VS30_TEMPS;
    tail->VS20StaticFlowControlDepth = V9X_D3D_CAPS9_VS30_STATIC_DEPTH;
    tail->MaxVShaderInstructionsExecuted = 65535ul;
    tail->MaxVertexShader30InstructionSlots = V9X_D3D_CAPS9_VS30_SLOTS;
    tail->VertexTextureFilterCaps = V9X_D3D_CAPS9_VS30_VTX_FILTER;
    tail->DevCaps2 |= V9X_D3D_CAPS9_VS30_DEVCAPS2;
    tail->DeclTypes |= V9X_D3D_CAPS9_VS30_DECLTYPES;
}

void v9x_d3d_caps9_ps20(V9X_D3D_CAPS9_TAIL *tail)
{
    tail->PS20Caps = 0ul;
    tail->PS20DynamicFlowControlDepth = 0ul;
    tail->PS20NumTemps = V9X_D3D_CAPS9_PS20_TEMPS;
    tail->PS20StaticFlowControlDepth = 0ul;
    tail->PS20NumInstructionSlots = V9X_D3D_CAPS9_PS20_SLOTS;
    tail->MaxPShaderInstructionsExecuted = V9X_D3D_CAPS9_PS20_SLOTS;
}

/*
 * ps_3_0's limits (um\d3dhal.h 2424-2494; Microsoft Learn's ps_3_0 page),
 * which are the PS 3.0 list's least:
 * - D3DPS20CAPS ARBITRARYSWIZZLE, GRADIENTINSTRUCTIONS, PREDICATION,
 *   NODEPENDENTREADLIMIT and NOTEXINSTRUCTIONLIMIT (1, 2, 4, 8, 10h),
 *   which ps_3_0 implies;
 * - if/else nested 24 deep and loops 4 (the lowering's own stack holds
 *   V9X_VI_PS20_NEST, 32, of either);
 * - 32 temporaries (r0-r31, slice 5e) and 512 slots (the 512-slot
 *   storage);
 * - 65535 instructions executed: the GCN kernel has no count, so the
 *   bound is the shader's own loops.
 */
#define V9X_D3D_CAPS9_PS30_CAPS          0x0000001ful
#define V9X_D3D_CAPS9_PS30_DYNAMIC_DEPTH 24ul
#define V9X_D3D_CAPS9_PS30_STATIC_DEPTH  4ul
#define V9X_D3D_CAPS9_PS30_TEMPS         32ul
#define V9X_D3D_CAPS9_PS30_SLOTS         512ul
#define V9X_D3D_CAPS9_PS30_EXECUTED      65535ul

void v9x_d3d_caps9_ps30(V9X_D3D_CAPS9_TAIL *tail)
{
    tail->PS20Caps = V9X_D3D_CAPS9_PS30_CAPS;
    tail->PS20DynamicFlowControlDepth = V9X_D3D_CAPS9_PS30_DYNAMIC_DEPTH;
    tail->PS20NumTemps = V9X_D3D_CAPS9_PS30_TEMPS;
    tail->PS20StaticFlowControlDepth = V9X_D3D_CAPS9_PS30_STATIC_DEPTH;
    tail->PS20NumInstructionSlots = V9X_D3D_CAPS9_PS30_SLOTS;
    tail->MaxPShaderInstructionsExecuted = V9X_D3D_CAPS9_PS30_EXECUTED;
    tail->MaxPixelShader30InstructionSlots = V9X_D3D_CAPS9_PS30_SLOTS;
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
 * "DX9 Device has to support Scissor test" (the 4570, boot 349). WFOG:
 * a title may ask for table fog only where it finds it, and hand its
 * vertex shader's oFog a ramp that is no fog factor otherwise (GTA San
 * Andreas, the Cezanne, boot 309). */
v9x_u32 v9x_d3d_caps9_raster(v9x_u32 raster)
{
    if ((raster & V9X_D3DPRASTERCAPS_FOGTABLE) != 0ul) {
        raster |= V9X_D3DPRASTERCAPS_WFOG;
    }
    return raster | V9X_D3DPRASTERCAPS_SCISSORTEST;
}
