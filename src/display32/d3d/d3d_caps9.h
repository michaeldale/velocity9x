/*
 * DDI 9's D3DCAPS9 (step 1 of docs\plans\directx9c-shader-model-3.md;
 * docs\specifications\ddi9-on-win9x.md section 3): D3DCAPS8's 53 fields,
 * which d3d_core.c already builds for DDI 8, then the DirectX 9 tail built
 * here.
 *
 * The tail is its own struct in this project's fixed-width types so that
 * it compiles on the host without the Windows types the ABI header needs;
 * win9x_ddraw_abi.h's V9X_D3DCAPS9 is the same 92 bytes after the 212 of
 * D3DCAPS8, and d3d_core.c asserts that they agree. Pure, so the layout
 * and the values are held to tests\host\test_d3d_caps9.c.
 */
#ifndef VELOCITY9X_D3D_CAPS9_H
#define VELOCITY9X_D3D_CAPS9_H

#include "velocity9x/types.h"

/* D3DCAPS9's fields after PixelShader1xMaxValue, d3d9caps.h 386-404,
 * D3DVSHADERCAPS2_0 and D3DPSHADERCAPS2_0 (299-312) written out. */
typedef struct v9x_d3d_caps9_tail {
    v9x_u32 DevCaps2;
    float MaxNpatchTessellationLevel;
    v9x_u32 Reserved5;
    v9x_u32 MasterAdapterOrdinal;
    v9x_u32 AdapterOrdinalInGroup;
    v9x_u32 NumberOfAdaptersInGroup;
    v9x_u32 DeclTypes;
    v9x_u32 NumSimultaneousRTs;
    v9x_u32 StretchRectFilterCaps;
    v9x_u32 VS20Caps;
    v9x_u32 VS20DynamicFlowControlDepth;
    v9x_u32 VS20NumTemps;
    v9x_u32 VS20StaticFlowControlDepth;
    v9x_u32 PS20Caps;
    v9x_u32 PS20DynamicFlowControlDepth;
    v9x_u32 PS20NumTemps;
    v9x_u32 PS20StaticFlowControlDepth;
    v9x_u32 PS20NumInstructionSlots;
    v9x_u32 VertexTextureFilterCaps;
    v9x_u32 MaxVShaderInstructionsExecuted;
    v9x_u32 MaxPShaderInstructionsExecuted;
    v9x_u32 MaxVertexShader30InstructionSlots;
    v9x_u32 MaxPixelShader30InstructionSlots;
} V9X_D3D_CAPS9_TAIL;

/* Where the tail starts in D3DCAPS9, and the whole struct's size. */
#define V9X_D3D_CAPS9_TAIL_OFFSET 212u
#define V9X_D3D_CAPS9_BYTES       304u

/*
 * The tail for an adapter: one adapter in its group, one render target,
 * and nothing else of DirectX 9. Shaders stay as D3DCAPS8 claims them.
 * Every later step that claims a DirectX 9 feature sets its field here.
 */
void v9x_d3d_caps9_tail(V9X_D3D_CAPS9_TAIL *tail, v9x_u32 adapter_ordinal);

/* VS 2.0's caps for an engine that draws it (2026-12-21): vs_2_0's own
 * limits, 12 temporaries, one level of calls and loops, no predication
 * and no dynamic flow control; 65535 instructions executed. The caller
 * sets VertexShaderVersion and MaxVertexShaderConst. */
void v9x_d3d_caps9_vs20(V9X_D3D_CAPS9_TAIL *tail);
/* vs_3_0's (2026-12-22, r3d_vs20.c). */
void v9x_d3d_caps9_vs30(V9X_D3D_CAPS9_TAIL *tail);

/* PS 2.0's caps for an engine that draws it (step 4d): D3DPSHADERCAPS2_0
 * at ps_2_0's own limits (12 temporaries, 96 instruction slots, no flow
 * control, no extended caps) and as many instructions executed. The
 * caller sets PixelShaderVersion. */
void v9x_d3d_caps9_ps20(V9X_D3D_CAPS9_TAIL *tail);

/* PS 3.0's caps (slice 5f7 of docs\plans\directx9c-shader-model-3.md):
 * D3DPSHADERCAPS2_0 and the 3.0 slot count at ps_3_0's own limits, the
 * least the PS 3.0 list allows. The caller sets PixelShaderVersion. */
void v9x_d3d_caps9_ps30(V9X_D3D_CAPS9_TAIL *tail);

/* PixelShader1xMaxValue with PS 2.0 claimed: 8, the least a device that
 * runs ps_1_4 may answer (ddi9-on-win9x.md section 6's 1.4 table), and
 * the range an engine's 1.4 lowering holds results to (vi_ps20.h's
 * max1x). The 1.1 path on the same engine still holds to [-1, 1]. */
#define V9X_D3D_CAPS9_PS1X_MAX 8.0f

/* Hardware vertex processing's figures (docs\plans\ati-gcn-hardware-
 * vertex-processing.md): vs_2_0's 256 constants (the VP state, the
 * translator and its constant block take 256), the sixteen streams
 * SETSTREAMSOURCE2 binds, the eight lights the T&L key holds
 * (r3d_tnl.h), and D3DVTXPCAPS MATERIALSOURCE7 | DIRECTIONALLIGHTS |
 * POSITIONALLIGHTS | LOCALVIEWER, without TEXGEN or TWEENING. */
#define V9X_D3D_CAPS9_VS_CONSTANTS  256ul
#define V9X_D3D_CAPS9_VS_STREAMS    16ul
#define V9X_D3D_CAPS9_VS_LIGHTS     8ul
#define V9X_D3D_CAPS9_VS_PROCESSING 0x0000003Aul
/* vs_2_0's: 12 temporaries (the reference's and translator's), static
 * flow control four deep (D3DVS20_MAX_STATICFLOWCONTROLDEPTH; the
 * unroller nests 32 and calls V9X_SM_FLAT_CALLS = 4), no dynamic flow
 * control or predication (VS20Caps 0), and 65535 executed, the 2.0
 * minimum. A program that unrolls past d3d_core.c's 512 instructions
 * is counted, not drawn. */
#define V9X_D3D_CAPS9_VS20_TEMPS    12ul
#define V9X_D3D_CAPS9_VS20_STATIC   4ul
#define V9X_D3D_CAPS9_VS20_EXECUTED 65535ul

/* D3DDTCAPS_*: UBYTE4, UBYTE4N, SHORT2N, SHORT4N, USHORT2N, USHORT4N,
 * FLOAT16_2 and FLOAT16_4. A declaration with a type not named is refused on
 * a hardware vertex processing device. Every engine with vertex programs
 * fetches these (the types' tables in ga102_d3d.c, vi_fetch.c and
 * eg_shader.c); UDEC3 and DEC3N are left out, no list asking for them. */
#define V9X_D3D_CAPS9_DECLTYPES     0x0000033ful

/* MaxAnisotropy with V9X_D3D_DX9_SAMPLER: 16, the PS 3.0 list's and the
 * S#'s largest MAX_ANISO_RATIO. */
#define V9X_D3D_CAPS9_MAX_ANISOTROPY 16ul

/* MaxTextureRepeat with V9X_D3D_DX9_SIZE: 8192, the PS 3.0 list's. */
#define V9X_D3D_CAPS9_MAX_TEXTURE_REPEAT 8192ul

/* MaxVolumeExtent with V9X_D3D_DX9_VOLUME: 256, what d3d_vi.c places
 * (V9X_D3D_VI_VOLUME_EXTENT). */
#define V9X_D3D_CAPS9_MAX_VOLUME_EXTENT 256ul

/* MaxPointSize with V9X_D3D_DX9_POINT: 64 pixels, the PS 3.0 list's
 * least. A point is two triangles whatever its side, so the bound is a
 * choice, not the engine's. Its bits as POINTSIZE_MAX's default. */
#define V9X_D3D_CAPS9_MAX_POINT_SIZE      64.0f
#define V9X_D3D_CAPS9_MAX_POINT_SIZE_BITS 0x42800000ul

/* D3DCAPS8's PrimitiveMiscCaps with PS 2.0 claimed: with the driver-only
 * D3DPMISCCAPS_FOGINFVF, which the DirectX 9.0c runtime requires of a PS
 * 2.0 driver. It promises the fog factor per pixel apart from the
 * specular alpha, and that a vertex may carry it separately (D3DFVF_FOG,
 * also 2000h); where in the vertex is not documented. Measured after
 * specular (GTA San Andreas on the Cezanne, boot 255): v9x_dp2_fvf_layout
 * places it there, and the fixed-function paths take it as the specular
 * alpha (v9x_dp2_fvf_fog). */
v9x_u32 v9x_d3d_caps9_misc_ps20(v9x_u32 misc);

/* D3DCAPS8's Caps2 as DDI 9 answers it: with dynamic textures, which the
 * DirectX 9.0c runtime requires of a DDI 9 driver. */
v9x_u32 v9x_d3d_caps9_caps2(v9x_u32 caps2);

/* D3DCAPS8's RasterCaps as DDI 9 answers it: with the scissor test, which
 * the DirectX 9.0c runtime requires of a DDI 9 driver, and which the core
 * honours by cutting to the scissor rectangle (v9x_d3d_viewport_rect); and,
 * with table fog, D3DPRASTERCAPS_WFOG, which v9x_d3d_fog_table_depth
 * honours for a range in eye units. */
v9x_u32 v9x_d3d_caps9_raster(v9x_u32 raster);

#endif
