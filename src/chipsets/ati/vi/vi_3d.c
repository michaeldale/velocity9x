/*
 * AMD Carrizo (GFX8) PM4 streams; see include\velocity9x\vi_3d.h.
 */
#include "velocity9x/gfx9_standard.h"
#include "velocity9x/gfx9_zorder.h"
#include "velocity9x/vi_3d.h"
#include "velocity9x/vi_clear_state.h"
#include "velocity9x/vi_shader.h"

/* cp_gfx_start (Linux v4.9 gfx_v8_0.c). */
#define VI_PREAMBLE_BEGIN_CLEAR     0x20000000ul
#define VI_PREAMBLE_END_CLEAR       0x30000000ul
#define VI_CONTEXT_CONTROL_LOAD     0x80000000ul
#define VI_CE_PARTITION_BASE        3ul
#define VI_CE_PARTITION_SIZE        0x8000ul
/* PA_SC_RASTER_CONFIG and _1 for CHIP_CARRIZO. */
#define VI_PA_SC_RASTER_CONFIG      0xa0d4ul
#define VI_RASTER_CONFIG            0x00000002ul
#define VI_RASTER_CONFIG_1          0x00000000ul

/* Context registers (gfx_8_0_d.h dword indices). */
#define VI_DB_RENDER_CONTROL        0xa000ul
#define VI_PA_SC_SCREEN_SCISSOR_TL  0xa00cul
#define VI_DB_Z_INFO                0xa010ul
#define VI_DB_DEPTH_VIEW            0xa002ul
#define VI_DB_RENDER_OVERRIDE       0xa003ul
#define VI_DB_HTILE_DATA_BASE       0xa005ul
#define VI_DB_DEPTH_INFO            0xa00ful
#define VI_PA_SC_WINDOW_OFFSET      0xa080ul
#define VI_PA_SC_CLIPRECT_RULE      0xa083ul
#define VI_CB_TARGET_MASK           0xa08eul
#define VI_PA_SC_GENERIC_SCISSOR_TL 0xa090ul
#define VI_PA_SC_VPORT_SCISSOR_0_TL 0xa094ul
#define VI_SPI_PS_INPUT_CNTL_0      0xa191ul
#define VI_SPI_VS_OUT_CONFIG        0xa1b1ul
#define VI_SPI_PS_INPUT_ENA         0xa1b3ul
#define VI_SPI_PS_IN_CONTROL        0xa1b6ul
#define VI_SPI_BARYC_CNTL           0xa1b8ul
#define VI_SPI_SHADER_POS_FORMAT    0xa1c3ul
#define VI_CB_BLEND0_CONTROL        0xa1e0ul
/* CB_BLEND_RED..ALPHA, 28414h-28420h (Mesa's sid.h), the constant colour
 * BLEND_CONSTANT_COLOR reads, as floats. */
#define VI_CB_BLEND_RED             0xa105ul
#define VI_DB_DEPTH_CONTROL         0xa200ul
#define VI_CB_COLOR_CONTROL         0xa202ul
#define VI_DB_SHADER_CONTROL        0xa203ul
#define VI_PA_CL_CLIP_CNTL          0xa204ul
#define VI_PA_SU_SC_MODE_CNTL       0xa205ul
#define VI_PA_CL_VTE_CNTL           0xa206ul
#define VI_PA_CL_VS_OUT_CNTL        0xa207ul
/* PA_SU_LINE_CNTL (Mesa sid.h R_028A08_PA_SU_LINE_CNTL, context 282h):
 * WIDTH 15:0, half the line's width in 12.4 fixed point; 8 is one
 * pixel. */
#define VI_PA_SU_LINE_CNTL          0xa282ul
#define VI_LINE_WIDTH_1PX           0x00000008ul
#define VI_VGT_GS_MODE              0xa290ul
#define VI_VGT_SHADER_STAGES_EN     0xa2d5ul
#define VI_PA_SU_VTX_CNTL           0xa2f9ul
#define VI_PA_SC_AA_MASK            0xa30eul
#define VI_CB_COLOR0_BASE           0xa318ul
/* SH registers: each stage's RSRC3 sits just before its PGM_LO, and the
 * VS's LATE_ALLOC between them. */
#define VI_SPI_SHADER_PGM_RSRC3_PS  0x2c07ul
#define VI_SPI_SHADER_USER_DATA_PS  0x2c0cul
#define VI_SPI_SHADER_PGM_RSRC3_VS  0x2c46ul
#define VI_SPI_SHADER_USER_DATA_VS  0x2c4cul
#define VI_PA_SC_VPORT_ZMIN_0       0xa0b4ul
#define VI_VGT_MAX_VTX_INDX         0xa100ul
/* UCONFIG registers. */
#define VI_VGT_PRIMITIVE_TYPE       0xc242ul
/* GFX9's VGT_INDEX_TYPE, 3090Ch (gfx9.json): INDEX_TYPE at 1:0. */
#define VI_VGT_INDEX_TYPE_GFX9      0xc243ul

/* Field values (gfx_8_0_sh_mask.h, _enum.h). */
#define VI_WINDOW_OFFSET_DISABLE    0x80000000ul
#define VI_CLIPRECT_RULE_ALL        0x0000fffful
#define VI_CB_TARGET_MASK_RGBA      0x0000000ful
/* CB_COLOR_CONTROL: MODE CB_NORMAL (1) at 6:4, ROP3 copy (CCh) at 23:16. */
#define VI_CB_COLOR_CONTROL_NORMAL  0x00cc0010ul
/* PA_CL_CLIP_CNTL: CLIP_DISABLE (bit 16), DX_CLIP_SPACE_DEF (bit 19): the
 * positions are screen pixels, so nothing is clipped. */
#define VI_CLIP_CNTL_DISABLED       0x00090000ul
/* PA_CL_VTE_CNTL: VTX_XY_FMT and VTX_Z_FMT and no viewport transform: the
 * position arrives in screen space. VTX_W0_FMT stays clear, so the
 * position's w, Direct3D's rhw, weights the perspective barycentrics
 * right. Set, the weighting came out inverted: V9XDDP's perspective row
 * turned at 20% of the edge, where correct is 80% (M-XP7053, 2026-10-29),
 * as Cedar measured on the same PA (eg_3d.c, EG_VTE_XY_Z_DIVIDED). */
#define VI_VTE_SCREEN_SPACE         0x00000300ul
/* PA_CL_VTE_CNTL for a clip-space position (tl_draw's clip_space): x, y
 * and z divided by W, W itself W (VTX_W0_FMT, bit 10), no viewport scale
 * or offset, the positions being pixels times W. */
#define VI_VTE_CLIP_SPACE           0x00000400ul
/* PA_CL_CLIP_CNTL clipping: DX_CLIP_SPACE_DEF (bit 19), z in [0, W];
 * DX_LINEAR_ATTR_CLIP_ENA (bit 24), attributes clipped linearly, as
 * radeonsi sets it for Direct3D. */
#define VI_CLIP_CNTL_DX_Z           0x01080000ul
/* The same with z left alone: ZCLIP_NEAR_DISABLE and ZCLIP_FAR_DISABLE
 * (bits 26 and 27), for a draw whose user planes alone cut. */
#define VI_CLIP_CNTL_NO_Z           0x0c000000ul
/* The user clip planes, X Y Z W each, and UCP_ENA_n (PA_CL_CLIP_CNTL bit
 * n): the PA cuts where the VS's position times the plane is below 0. At
 * one place from GFX6 to GFX9 (gfx_6_0_d.h, gfx_8_0_d.h, gc_9_0_offset.h
 * PA_CL_UCP_0_X), and radeonsi's use of them (si_emit_clip_regs). */
#define VI_PA_CL_UCP_0_X            0xa16ful
#define VI_CLIP_PLANES              6ul
/* PA_CL_GB_VERT_CLIP_ADJ, _DISC_ADJ, HORZ_CLIP_ADJ, _DISC_ADJ: with no
 * viewport scale, x / W is in pixels, so 8192.0 (the caps' guard band,
 * coordinate_limit) keeps x and y from being clipped or discarded inside
 * the band the runtime may send. */
#define VI_PA_CL_GB_VERT_CLIP_ADJ   0xa2faul
#define VI_GB_ADJ_8192              0x46000000ul
/* PA_CL_VTE_CNTL for Direct3D clip coordinates (tl_draw's viewport):
 * VPORT_X/Y/Z_SCALE_ENA and _OFFSET_ENA (5:0), x y z divided by W, W
 * itself W (VTX_W0_FMT, bit 10). */
#define VI_VTE_VIEWPORT             0x0000043ful
/* PA_CL_VPORT_XSCALE, the first of viewport 0's six (radeonsi's order:
 * XSCALE, XOFFSET, YSCALE, YOFFSET, ZSCALE, ZOFFSET). */
#define VI_PA_CL_VPORT_XSCALE       0xa10ful
/* PA_SC_MODE_CNTL_0 (gfx_6_0_d.h; the same place in clearstate_ci.h and
 * _vi.h) VPORT_SCISSOR_ENABLE, bit 1. The clear state's 0 leaves
 * PA_SC_VPORT_SCISSOR_0 unread. */
#define VI_PA_SC_MODE_CNTL_0        0xa292ul
#define VI_SC_MODE_VPORT_SCISSOR    0x00000002ul
/* The largest pixel coordinate a guard band may reach: the caps'
 * coordinate_limit (d3d_vi.c), as the pixels-times-W mode uses. */
#define VI_GB_LIMIT                 8192.0f
/* PA_SU_SC_MODE_CNTL CULL_FRONT (bit 0), CULL_BACK (bit 1). */
#define VI_SC_MODE_CULL_FRONT       0x00000001ul
#define VI_SC_MODE_CULL_BACK        0x00000002ul

typedef union vi_float_bits {
    float f;
    v9x_u32 u;
} VI_FLOAT_BITS;

void v9x_vi_3d_viewport(float x, float y, float width, float height,
                        float min_z, float max_z, v9x_u32 vport[6])
{
    VI_FLOAT_BITS b;

    b.f = width * 0.5f;
    vport[0] = b.u;
    b.f = x + width * 0.5f;
    vport[1] = b.u;
    b.f = -height * 0.5f;
    vport[2] = b.u;
    b.f = y + height * 0.5f;
    vport[3] = b.u;
    b.f = max_z - min_z;
    vport[4] = b.u;
    b.f = min_z;
    vport[5] = b.u;
}

/*
 * A guard band's clip adjust for one axis, as radeonsi's
 * si_emit_guardband: how many viewport half-widths reach the coordinate
 * limit from the viewport's centre, (limit - |offset|) / |scale|, never
 * below 1. Float arithmetic only, no conversion to an integer (which
 * needs a runtime helper the HAL does not link).
 */
static v9x_u32 v9x_vi_3d_guard_band(v9x_u32 scale_bits, v9x_u32 offset_bits)
{
    VI_FLOAT_BITS scale;
    VI_FLOAT_BITS offset;
    VI_FLOAT_BITS adj;

    scale.u = scale_bits;
    offset.u = offset_bits;
    if (scale.f < 0.0f) {
        scale.f = -scale.f;
    }
    if (offset.f < 0.0f) {
        offset.f = -offset.f;
    }
    adj.f = 1.0f;
    if (scale.f > 0.0f && offset.f < VI_GB_LIMIT) {
        adj.f = (VI_GB_LIMIT - offset.f) / scale.f;
        if (!(adj.f >= 1.0f)) {
            adj.f = 1.0f;
        }
    }
    return adj.u;
}
/* PA_SU_VTX_CNTL: PIX_CENTER 1, ROUND_MODE X_ROUND_TO_EVEN (2), QUANT_MODE
 * 1/256th (5): radeonsi's. PIX_CENTER 0 puts pixel centres on whole
 * coordinates, Direct3D's (Gallium Nine's half_pixel_center false). */
#define VI_SU_VTX_CNTL              0x0000002dul
#define VI_SU_VTX_CNTL_D3D          0x0000002cul
#define VI_AA_MASK_ALL              0xfffffffful
/* SPI_SHADER_POS_FORMAT POS0 SPI_SHADER_4COMP; SPI_SHADER_COL_FORMAT COL0
 * SPI_SHADER_32_ABGR; SPI_SHADER_Z_FORMAT SPI_SHADER_ZERO. */
#define VI_POS_FORMAT_4COMP         0x00000004ul
#define VI_COL_FORMAT_32_ABGR       0x00000009ul
/* SPI_SHADER_FP16_ABGR: the Direct3D shaders' compressed export
 * (vi_shader.h), which an 8-bit target blends from right. */
#define VI_COL_FORMAT_FP16_ABGR     0x00000004ul
/* SPI_PS_INPUT_ENA/ADDR PERSP_CENTER_ENA: one barycentric must be on. */
#define VI_PS_INPUT_PERSP_CENTER    0x00000002ul
/* SPI_PS_INPUT_ENA/ADDR POS_X_FLOAT_ENA (8), POS_Y_FLOAT_ENA (9) and
 * FRONT_FACE_ENA (12); the inputs follow PERSP_CENTER's two VGPRs in bit
 * order (radeonsi's si_get_ps_input_vgpr layout). */
#define VI_PS_INPUT_POS_XY          0x00000300ul
#define VI_PS_INPUT_FRONT_FACE      0x00001000ul
/* SPI_BARYC_CNTL FRONT_FACE_ALL_BITS (24): the face input is zero or
 * nonzero as a whole word (RADV and ACO's choice), not a sign bit. */
#define VI_BARYC_FRONT_FACE_ALL_BITS 0x01000000ul
/* PA_SU_SC_MODE_CNTL FACE (2): set, a clockwise triangle is the front
 * one. Direct3D's front face is clockwise on the screen (y down, the
 * frame these vertices arrive in, VI_VTE_SCREEN_SPACE). Culling stays
 * off: the core culls. */
#define VI_SC_MODE_FACE_CW          0x00000004ul
/* PA_SU_SC_MODE_CNTL POLY_OFFSET_FRONT_ENABLE (11) and BACK_ENABLE (12);
 * PA_SU_POLY_OFFSET_DB_FMT_CNTL, 28B78h, then CLAMP, FRONT_SCALE,
 * FRONT_OFFSET, BACK_SCALE and BACK_OFFSET (Mesa's sid.h). */
#define VI_SC_MODE_POLY_OFFSET      0x00001800ul
#define VI_PA_SU_POLY_OFFSET_DB_FMT_CNTL 0xa2deul
/* SPI_VS_OUT_CONFIG VS_EXPORT_COUNT at 5:1, parameters less one;
 * SPI_PS_IN_CONTROL NUM_INTERP at 5:0; SPI_PS_INPUT_CNTL_n OFFSET at 5:0,
 * the VS parameter PS input n reads. */
#define VI_VS_EXPORT_COUNT(n)       ((v9x_u32)(n) << 1)
/* SPI_PS_INPUT_CNTL_n FLAT_SHADE (Mesa's sid.h, S_028644_FLAT_SHADE). */
#define VI_PS_INPUT_FLAT            0x00000400ul
/* SPI_INTERP_CONTROL_0 (gfx_8_0_d.h, _sh_mask.h) FLAT_SHADE_ENA, bit 0:
 * FLAT_SHADE is ignored without it, and the clear state's is 0. */
#define VI_SPI_INTERP_CONTROL_0     0xa1b5ul
#define VI_INTERP_FLAT_ENA          0x00000001ul
#define VI_RECT_PARAMS              1ul
/* Colour, (tu, tv) and specular (vi_shader.h). */
#define VI_TL_PARAMS                3ul
/* SPI_SHADER_PGM_RSRC1: VGPRS 1 (8), SGPRS 2 (24), FLOAT_MODE C0h, the
 * value radeonsi's float mode gives. RSRC2 USER_SGPR at 5:1. */
/* VGPRS 5:0 in granules of four, less one; SGPRS 9:6 2 (24); FLOAT_MODE
 * C0h at 19:12. VI_RSRC1(8) is 000C0081h, the value the rectangle ran. */
#define VI_RSRC1(vgprs)             ((((v9x_u32)(vgprs) + 3ul) / 4ul - 1ul) | \
                                     0x000c0080ul)
#define VI_SMALL_VGPRS              8ul
#define VI_RSRC1_SGPRS_MASK         0x000003c0ul
/* A GFX6 V#'s STRIDE, 14 bits. */
#define VI_GFX6_STRIDE_MAX          0x3ffful
/* The PS 1.x table's 64-bit address (vi_ps11.h). */
#define VI_PS_TABLE_USER_SGPRS      2ul
#define VI_VCC_SGPRS                2ul
/* CB_COLOR0_INFO COMP_SWAP at 12:11 on GFX6 to GFX8 (gfx_6_0_sh_mask.h,
 * gfx_8_0_sh_mask.h). */
#define VI_CB_INFO_COMP_SWAP_SHIFT  11u
/* The most PS inputs, SPI_PS_INPUT_CNTL_0..31. */
#define VI_MAX_PARAMS               32ul
#define VI_RSRC2_USER_SGPRS(n)      ((v9x_u32)(n) << 1)
/* SPI_SHADER_PGM_RSRC3: CU_EN 15:0 every CU, WAVE_LIMIT 21:16 the most,
 * radeonsi's for both stages. Nothing else writes it, and with CU_EN 0 no
 * wave launches (V9XCZ3D runs 1 and 2: the fence landed, no pixel did). */
#define VI_RSRC3_ALL_CUS            0x003ffffful
#define VI_FLOAT_ONE                0x3f800000ul
#define VI_DI_PT_RECTLIST           0x11ul
#define VI_DI_PT_TRILIST            0x04ul
#define VI_DI_SRC_SEL_AUTO_INDEX    0x2ul
/* ring_emit_fence_gfx: EOP_TCL1_ACTION_EN, EOP_TC_ACTION_EN,
 * EOP_TC_WB_ACTION_EN, CACHE_FLUSH_AND_INV_TS_EVENT (14h), EVENT_INDEX 5;
 * DATA_SEL 1 (32 bits), INT_SEL 0. */
#define VI_EOP_FLUSH_EVENT          0x00038514ul
/* gfx_v7_0_ring_emit_fence_gfx: the same less EOP_TC_WB_ACTION_EN. GFX7
 * has no L2 write-back (Mesa ac_barrier.c). */
#define VI_EOP_FLUSH_EVENT_GFX7     0x00030514ul
#define VI_EOP_DATA_SEL_32          (1ul << 29)

/* gfx_v8_0_emit_mem_sync's CP_COHER_CNTL: TC_WB_ACTION_ENA (18),
 * TCL1_ACTION_ENA (22), TC_ACTION_ENA (23), SH_KCACHE_ACTION_ENA (27),
 * SH_ICACHE_ACTION_ENA (29); the whole address range, vid.h's poll
 * interval. */
#define VI_COHER_SHADER_CACHES      0x28c40000ul
/* GFX6 (gfx_v6_0_ring_emit_fence) and GFX7 (gfx_v7_0_emit_mem_sync): the
 * same less TC_WB, which neither has. */
#define VI_COHER_SHADER_CACHES_GCN1 0x28c00000ul
/* GFX6's EVENT_WRITE_EOP event dword: CACHE_FLUSH_AND_INV_TS_EVENT (14h),
 * EVENT_INDEX 5, no action bits; the caches go by SURFACE_SYNC first. */
#define VI_EOP_FLUSH_EVENT_GFX6     0x00000514ul
/* GFX6 VGT_PRIMITIVE_TYPE, a config register (gfx_6_0_d.h). */
#define VI_VGT_PRIMITIVE_TYPE_GFX6  0x2256ul
/* GFX6 CP_COHER_CNTL2 (sid.h 85E8h), a config register. */
#define VI_CP_COHER_CNTL2_GFX6      0x217aul
/* GFX6's TL vertex buffer resource (radeon sid.h SQ_BUF_RSRC_WORD1-3,
 * radeonsi's raw buffer on GFX6): word 1 BASE_ADDRESS_HI 15:0 with STRIDE
 * (29:16) 0, so the VS's OFFEN offsets are bytes; word 2 NUM_RECORDS, the
 * buffer's bytes; word 3 DST_SEL X, Y, Z, W (4-7 at 2:0, 5:3, 8:6,
 * 11:9), NUM_FORMAT FLOAT (7 at 14:12), DATA_FORMAT 32 (4 at 18:15), TYPE
 * buffer (0 at 31:30). An untyped load ignores the format, but
 * DATA_FORMAT 0 is invalid and reads 0. */
#define VI_GFX6_RESOURCE_HIGH_MASK  0x0000fffful
#define VI_GFX6_TL_RESOURCE_WORD3   ((4ul | (5ul << 3) | (6ul << 6) | \
                                      (7ul << 9)) | (7ul << 12) | (4ul << 15))
#define VI_COHER_SIZE_ALL           0xfffffffful
#define VI_COHER_POLL_INTERVAL      0x0000000aul

/* WAIT_REG_MEM's control (gfx_v6_0, gfx_v8_0 and gfx_v9_0's wait on a
 * fence): FUNCTION 2:0, greater or equal (5); MEM_SPACE memory (bit 4);
 * ENGINE the ME (9:8, 0). Linux compares for equality (3); a fence passed
 * by a later one would then never match. Its poll interval is 4. */
#define VI_WAIT_MEM_GEQUAL          0x00000015ul
#define VI_WAIT_POLL_INTERVAL       0x00000004ul

/* GFX9 (the Cezanne; Linux v6.12 soc15d.h, gfx_v9_0.c, gc_9_0_offset.h,
 * gc_9_0_sh_mask.h). ACQUIRE_MEM takes SURFACE_SYNC's place with the same
 * CP_COHER_CNTL bits and a CP_COHER_SIZE_HI of FFFFFFh
 * (gfx_v9_0_emit_mem_sync). RELEASE_MEM takes EVENT_WRITE_EOP's:
 * EOP_TC_WB_ACTION_EN (15), EOP_TCL1_ACTION_EN (16), EOP_TC_ACTION_EN
 * (17), EOP_TC_MD_ACTION_EN (21), CACHE_FLUSH_AND_INV_TS_EVENT (14h),
 * EVENT_INDEX 5 (gfx_v9_0_ring_emit_fence), DATA_SEL 1 in the next dword
 * as VI_EOP_DATA_SEL_32. DB_Z_INFO and DB_STENCIL_INFO moved to A00Eh.
 * CB_COLOR0_ATTRIB RESOURCE_TYPE 1 (2D) at 29:28 and COLOR_SW_MODE 0
 * (SW_LINEAR). VGT_SHADER_STAGES_EN MAX_PRIMGRP_IN_WAVE (18:15) 2, which
 * radeonsi sets on GFX9. */
#define VI_P3_ACQUIRE_MEM_GFX9      0x58ul
#define VI_P3_RELEASE_MEM_GFX9      0x49ul
#define VI_COHER_SIZE_HI_ALL_GFX9   0x00fffffful
#define VI_RELEASE_FLUSH_EVENT_GFX9 0x00238514ul
#define VI_DB_Z_INFO_GFX9           0xa00eul
#define VI_CB_ATTRIB_2D_GFX9        (1ul << 28)
#define VI_STAGES_MAX_PRIMGRP_GFX9  (2ul << 15)
/* CB_MRT0_EPITCH (gc_9_0_offset.h 1E8h): EPITCH, 15:0, the pitch less one. */
#define VI_CB_MRT0_EPITCH_GFX9      0xa1e8ul
/* GC 9's DB (gc_9_0_offset.h, _sh_mask.h): DB_DEPTH_SIZE (7h) X_MAX 13:0,
 * Y_MAX 29:16; DB_Z_INFO (Eh) FORMAT 1:0 (Z_16 1, Z_24 2), SW_MODE 8:4 (0,
 * linear), followed by STENCIL_INFO and the four bases, each with a _HI
 * (address bits 47:40); DB_Z_INFO2 and DB_STENCIL_INFO2 (1Ah, 1Bh) EPITCH
 * 15:0, the pitch less one. */
#define VI_DB_DEPTH_SIZE_GFX9       0xa007ul
#define VI_DB_Z_INFO2_GFX9          0xa01aul
#define VI_Z_INFO_Z16_GFX9          1ul
#define VI_Z_INFO_Z24_GFX9          2ul
/* DB_STENCIL_INFO's FORMAT STENCIL_8, bit 0 (Mesa gfx9.json). */
#define VI_STENCIL_INFO_S8_GFX9     1ul
#define VI_Z_INFO_SW_MODE_SHIFT_GFX9 4

/* Depth (gfx_8_0_sh_mask.h). DB_Z_INFO: FORMAT Z_16 (1) at 1:0,
 * TILE_SPLIT 15:13 and TILE_MODE_INDEX 22:20, both from GB_TILE_MODE5.
 * DB_DEPTH_INFO: ADDR5_SWIZZLE_MASK (bit 0, radeonsi's for a surface
 * without TC-compatible HTILE), ARRAY_MODE 1D_TILED_THIN1 (2) at 7:4,
 * PIPE_CONFIG P2 (0). No HTILE: HiZ and HiS forced off (FORCE_DISABLE at
 * 1:0, 3:2, 5:4), depth and stencil compression disabled (bits 6, 5), as
 * Cedar's Z16 ran. DB_DEPTH_CONTROL: Z_ENABLE bit 1, Z_WRITE_ENABLE bit 2,
 * ZFUNC 6:4. */
#define VI_Z_INFO_Z16_TILE5         (1ul | (5ul << 13) | \
                                     (V9X_VI_TILE_DEPTH_1D << 20))
#define VI_DEPTH_INFO_1D_P2         (1ul | (2ul << 4))
/* The same, linear: ARRAY_LINEAR_ALIGNED (1), TILE_MODE_INDEX 7, no tile
 * split. */
#define VI_Z_INFO_Z16_LINEAR        (1ul | (V9X_VI_TILE_DEPTH_LINEAR << 20))
#define VI_DEPTH_INFO_LINEAR_P2     (1ul | (1ul << 4))
/* GFX6 (radeonsi si_init_depth_surface for GFX6): the DB takes the array
 * mode, pipe configuration and banks from the tile index alone, so
 * DB_DEPTH_INFO carries only ADDR5_SWIZZLE_MASK and DB_Z_INFO the index.
 * Oland's 1D-tiled depth mode is GB_TILE_MODE4 (gfx_v6_0.c's CHIP_OLAND
 * table: depth micro tiling, 1D_TILED_THIN1, P4_8x16); its mode 5 is 2D.
 * No linear depth on GFX6 here: that path was measured on Mullins only. */
#define VI_GFX6_TILE_DEPTH_1D       4ul
#define VI_DEPTH_INFO_GFX6          1ul
#define VI_Z_INFO_Z16_GFX6          (1ul | (VI_GFX6_TILE_DEPTH_1D << 20))
/* DB_Z_INFO FORMAT (1:0): Z_16 is 1, Z_24 2 (Mesa's sid.h V_028040_Z_24),
 * depth in a 32-bit cell's low 24 bits. The rest of the word stays the
 * Z16 one: the 1D modes above are depth micro-tiled at any element size. */
#define VI_Z_INFO_FORMAT_MASK       3ul
#define VI_Z_INFO_FORMAT_Z24        2ul
#define VI_RENDER_OVERRIDE_NO_HI    0x0000002aul
#define VI_RENDER_CONTROL_NO_COMPRESS 0x00000060ul
#define VI_DEPTH_CONTROL_Z_ENABLE   0x00000002ul
#define VI_DEPTH_CONTROL_Z_WRITE    0x00000004ul
#define VI_DEPTH_CONTROL_ZFUNC(f)   (((v9x_u32)(f) & 7ul) << 4)
/* Stencil (slice 5f4; Mesa's sid.h): DB_DEPTH_CONTROL STENCIL_ENABLE bit
 * 0, BACKFACE_ENABLE bit 7, STENCILFUNC 10:8, STENCILFUNC_BF 22:20;
 * DB_Z_INFO's TILE_MODE_INDEX 22:20, which DB_STENCIL_INFO takes too, its
 * FORMAT STENCIL_8 (1) at bit 0; DB_STENCIL_CONTROL then
 * DB_STENCILREFMASK and _BF, 2842Ch-28434h; STENCILOPVAL 1, the step of
 * the ADD and SUB ops, as radeonsi sets it. */
#define VI_DEPTH_CONTROL_STENCIL_ENABLE   0x00000001ul
#define VI_DEPTH_CONTROL_BACKFACE_ENABLE  0x00000080ul
#define VI_DEPTH_CONTROL_STENCILFUNC_SHIFT    8u
#define VI_DEPTH_CONTROL_STENCILFUNC_BF_SHIFT 20u
#define VI_Z_INFO_TILE_INDEX_MASK   0x00700000ul
#define VI_STENCIL_INFO_STENCIL_8   0x00000001ul
#define VI_DB_STENCIL_CONTROL       0xa10bul
#define VI_STENCIL_OPVAL            1ul

/* Textures (Mesa's sid.h). T# word 1: IMG_DATA_FORMAT at 25:20,
 * IMG_NUM_FORMAT_UNORM (0) at 29:26. Word 3: DST_SEL_X..W at 2:0, 5:3,
 * 8:6, 11:9, SQ_SEL_X..W 4..7; TYPE SQ_RSRC_IMG_2D (9) at 31:28. S# word 0: CLAMP_X/Y/Z SQ_TEX_CLAMP_LAST_TEXEL (2) at 2:0, 5:3,
 * 8:6. Word 2: XY_MAG_FILTER and XY_MIN_FILTER at 21:20 and 23:22,
 * point 0, bilinear 1. WIDTH and HEIGHT are 14-bit fields of the size
 * less one. */
#define VI_IMG_NUM_FORMAT_UNORM     0ul
/* X, Y, Z, W: memory order. The VS's colour and the CB keep it too, so a
 * texel's bytes come out where they went in (vi_shader.h). */
#define VI_IMG_SWIZZLE_IDENTITY     (4ul | (5ul << 3) | (6ul << 6) | (7ul << 9))
/* T# word 3 POW2_PAD, bit 25: radeonsi sets it for a texture with more
 * than one level, the levels' layout then padded to powers of two. */
#define VI_IMG_POW2_PAD             0x02000000ul
#define VI_IMG_MAX_MIP_SHIFT_GFX9   28
/* SQ_IMG_RSRC_WORD4's BC_SWIZZLE (31:29) BC_SWIZZLE_ZYXW, 4 (gfx9.json). */
#define VI_IMG_BC_SWIZZLE_ZYXW_GFX9 (4ul << 29)
/* v9x_vi_3d_mip_layout's measured steps (vi_3d.h). */
#define VI_MIP_ROW_ALIGN            64ul
#define VI_MIP_LEVEL_ALIGN          256ul
/* X, Y, Z and SQ_SEL_1 for W. */
#define VI_IMG_SWIZZLE_OPAQUE       (4ul | (5ul << 3) | (6ul << 6) | (1ul << 9))
/* Z, Y, X, W and Z, Y, X, 1: red in x for a format with blue in its low
 * field, every Direct3D format here, as radeonsi samples BGRA. A pixel
 * shader names its channels, so its textures read so (V9XSICP /ps11, the
 * Oland, 2026-11-17). */
#define VI_IMG_SWIZZLE_RGBA         (6ul | (5ul << 3) | (4ul << 6) | (7ul << 9))
#define VI_IMG_SWIZZLE_RGBA_OPAQUE  (6ul | (5ul << 3) | (4ul << 6) | (1ul << 9))
#define VI_IMG_TYPE_2D              9ul
/* A cube: SQ_RSRC_IMG_CUBE, its six faces array slices 0-5 (word 5
 * LAST_ARRAY 25:13), DEPTH 0 for one cube (radeonsi's
 * si_make_texture_descriptor). */
#define VI_IMG_TYPE_CUBE            11ul
/* A volume (slice 5f5): SQ_RSRC_IMG_3D, its slices less one in word 4's
 * DEPTH, 12:0 (Mesa's sid.h). */
#define VI_IMG_TYPE_3D              10ul
#define VI_IMG_DEPTH_MASK           0x00001ffful
#define VI_IMG_LAST_ARRAY_SHIFT     13u
#define VI_IMG_NUM_FORMAT_SNORM     1ul
/* A signed texture in memory order: U V W Q as X Y Z W, or U V as X Y
 * with 0 and 1 for an 8_8's Z and W, as the HD 4600's R8G8_SNORM gives
 * its missing channels (docs\decisions\2026-10-30-haswell-ps11-step5d-
 * bump-formats.md; Direct3D's own choice not checked). */
#define VI_IMG_SWIZZLE_8_8          (4ul | (5ul << 3) | (0ul << 6) | (1ul << 9))
/* X, X, X, 1: a luminance format (V9X_VI_IMG_FORMAT_16, L16). */
#define VI_IMG_SWIZZLE_LUMINANCE    (4ul | (4ul << 3) | (4ul << 6) | (1ul << 9))
#define VI_IMG_MAX_SIZE             16384ul
#define VI_SQ_TEX_WRAP              0ul
#define VI_SQ_TEX_MIRROR            1ul
#define VI_SQ_TEX_CLAMP_LAST_TEXEL  2ul
#define VI_SQ_TEX_MIRROR_ONCE_LAST_TEXEL 3ul
#define VI_SQ_TEX_CLAMP_BORDER      6ul
#define VI_SAMP_XY_BILINEAR         ((1ul << 20) | (1ul << 22))
/* SQ_TEX_XY_FILTER_ANISO_POINT (2) and _ANISO_BILINEAR (3), magnification
 * and minification alike, as radeonsi's si_tex_filter gives both. */
#define VI_SAMP_XY_ANISO_POINT      ((2ul << 20) | (2ul << 22))
#define VI_SAMP_XY_ANISO_BILINEAR   ((3ul << 20) | (3ul << 22))
/* SQ_IMG_SAMP_WORD3 BORDER_COLOR_TYPE at 31:30, PTR at 11:0. */
#define VI_SAMP_BORDER_TYPE_SHIFT   30u
#define VI_SAMP_BORDER_PTR_MASK     0x00000ffful
/* TA_BC_BASE_ADDR, 28080h: the border colour table, 256-byte units
 * (GFX6's; Mesa's sid.h). */
#define VI_TA_BC_BASE_ADDR          0xa020ul

/* Blending (Mesa's sid.h): CB_BLEND0_CONTROL COLOR_SRCBLEND 4:0,
 * COLOR_COMB_FCN 7:5 (DST_PLUS_SRC 0), COLOR_DESTBLEND 12:8, the alpha's
 * at 20:16, 23:21 and 28:24, ENABLE bit 30; CB_COLOR0_INFO BLEND_CLAMP
 * bit 15, which radeonsi sets on a UNORM target. DB_SHADER_CONTROL
 * KILL_ENABLE bit 6, for a PS that kills pixels. */
#define VI_BLEND_ENABLE             0x40000000ul
/* CB_COLOR_CONTROL DISABLE_DUAL_QUAD, bit 0, with blending: the CB's
 * 4x2 dual quads blended wrong on M-XP7053 - V9XD32's T7 block came out
 * in a pattern four pixels wide and two high, one column in four right
 * (docs\decisions\2026-10-28-carrizo-d3d-blend-and-shader-fixed-function.md). */
#define VI_CB_DISABLE_DUAL_QUAD     0x00000001ul
#define VI_CB_INFO_BLEND_CLAMP      0x00008000ul
#define VI_DB_SHADER_KILL_ENABLE    0x00000040ul
/* DB_SHADER_CONTROL Z_ORDER, bits 5:4: EARLY_Z_THEN_LATE_Z (1), so a
 * hidden pixel is not shaded. radeonsi's si_state_shaders sets it for
 * every PS that writes no memory, one that kills included: the DB then
 * tests early and writes the depth late. */
#define VI_DB_SHADER_EARLY_Z        0x00000010ul
/* Shader depth (Mesa's sid.h): DB_SHADER_CONTROL Z_EXPORT_ENABLE bit 0;
 * SPI_SHADER_Z_FORMAT (the context register after POS_FORMAT) values
 * SPI_SHADER_ZERO 0, SPI_SHADER_32_R 1. */
#define VI_DB_SHADER_Z_EXPORT_ENABLE 0x00000001ul
#define VI_SPI_SHADER_Z_FORMAT      0xa1c4ul
#define VI_Z_FORMAT_32_R            0x00000001ul

#define VI_SHADER_ALIGN             0xfful

void v9x_vi_pm4_init(struct v9x_vi_pm4 *stream, v9x_u32 *dwords,
                     v9x_u32 capacity)
{
    stream->dwords = dwords;
    stream->count = 0ul;
    stream->capacity = capacity;
    stream->overflow = 0ul;
    stream->gfx6 = 0ul;
    stream->gfx9 = 0ul;
    stream->gfx7 = 0ul;
    stream->shadow = 0;
}

void v9x_vi_pm4_put(struct v9x_vi_pm4 *stream, v9x_u32 value)
{
    if (stream->count >= stream->capacity) {
        stream->overflow = 1ul;
        return;
    }
    stream->dwords[stream->count++] = value;
}

void v9x_vi_pm4_shadow_forget(struct v9x_vi_pm4_shadow *shadow)
{
    ++shadow->epoch;
    /* 0 is every stamp's value in a zeroed shadow: never an epoch. */
    if (shadow->epoch == 0ul) {
        shadow->epoch = 1ul;
    }
}

/*
 * Whether writing count values from offset (registers from the space's
 * start) changes nothing the shadow knows; either way the shadow learns
 * the values, which is right for a packet that is put and harmless for
 * one that is not (the registers held them). Registers past the shadow
 * are never known.
 */
static int v9x_vi_pm4_redundant(v9x_u32 offset, const v9x_u32 *values,
                                v9x_u32 count, v9x_u32 *stamp,
                                v9x_u32 *value, v9x_u32 epoch)
{
    v9x_u32 index;
    int same = 1;

    if (epoch == 0ul || count == 0ul || offset >= V9X_VI_PM4_SHADOW_REGS ||
        count > V9X_VI_PM4_SHADOW_REGS - offset) {
        return 0;
    }
    stamp += offset;
    value += offset;
    for (index = 0ul; index < count; ++index) {
        if (stamp[index] != epoch || value[index] != values[index]) {
            same = 0;
            stamp[index] = epoch;
            value[index] = values[index];
        }
    }
    return same;
}

/*
 * A SET packet. Every draw's stream sets the whole render state, about 70
 * context registers, though a run of draws changes few: building and
 * putting it was a fifth of a GCN draw's CPU on the t630 (docs\decisions\
 * 2026-12-21-gcn-per-draw-cost.md). GCN's context and SH registers hold
 * their values between draws and batches (radeonsi writes only those that
 * change), so with a shadow a packet that would change nothing is not
 * built at all. Dropping such packets from a built stream instead cost
 * more than it saved (parsed and copied twice).
 */
static void v9x_vi_pm4_set(struct v9x_vi_pm4 *stream, v9x_u32 opcode,
                           v9x_u32 start, v9x_u32 reg,
                           const v9x_u32 *values, v9x_u32 count)
{
    struct v9x_vi_pm4_shadow *shadow = stream->shadow;
    v9x_u32 *out;
    v9x_u32 index;

    if (shadow != 0) {
        if (opcode == V9X_VI_P3_SET_CONTEXT_REG &&
            v9x_vi_pm4_redundant(reg - start, values, count,
                                 shadow->context_stamp,
                                 shadow->context_value, shadow->epoch)) {
            return;
        }
        if (opcode == V9X_VI_P3_SET_SH_REG &&
            v9x_vi_pm4_redundant(reg - start, values, count,
                                 shadow->sh_stamp, shadow->sh_value,
                                 shadow->epoch)) {
            return;
        }
    }
    if (count + 2ul > stream->capacity - stream->count ||
        stream->count > stream->capacity) {
        stream->overflow = 1ul;
        stream->count = stream->capacity;
        return;
    }
    out = stream->dwords + stream->count;
    out[0] = V9X_VI_PACKET3(opcode, count);
    out[1] = reg - start;
    for (index = 0ul; index < count; ++index) {
        out[2ul + index] = values[index];
    }
    stream->count += count + 2ul;
}

void v9x_vi_pm4_set_context(struct v9x_vi_pm4 *stream, v9x_u32 reg,
                            const v9x_u32 *values, v9x_u32 count)
{
    v9x_vi_pm4_set(stream, V9X_VI_P3_SET_CONTEXT_REG,
                   V9X_VI_CONTEXT_REG_START, reg, values, count);
}

void v9x_vi_pm4_set_sh(struct v9x_vi_pm4 *stream, v9x_u32 reg,
                       const v9x_u32 *values, v9x_u32 count)
{
    v9x_vi_pm4_set(stream, V9X_VI_P3_SET_SH_REG, V9X_VI_SH_REG_START, reg,
                   values, count);
}

void v9x_vi_pm4_set_uconfig(struct v9x_vi_pm4 *stream, v9x_u32 reg,
                            v9x_u32 value)
{
    v9x_vi_pm4_set(stream, V9X_VI_P3_SET_UCONFIG_REG,
                   V9X_VI_UCONFIG_REG_START, reg, &value, 1ul);
}

void v9x_vi_pm4_set_config(struct v9x_vi_pm4 *stream, v9x_u32 reg,
                           v9x_u32 value)
{
    v9x_vi_pm4_set(stream, V9X_VI_P3_SET_CONFIG_REG,
                   V9X_VI_CONFIG_REG_START, reg, &value, 1ul);
}

void v9x_vi_pm4_pad(struct v9x_vi_pm4 *stream)
{
    while ((stream->count % V9X_VI_RING_ALIGN_DWORDS) != 0ul &&
           stream->overflow == 0ul) {
        v9x_vi_pm4_put(stream, stream->gfx6 ? V9X_VI_RING_NOP_GFX6
                                            : V9X_VI_RING_NOP);
    }
}

static void v9x_vi_context1(struct v9x_vi_pm4 *stream, v9x_u32 reg,
                            v9x_u32 value)
{
    v9x_vi_pm4_set_context(stream, reg, &value, 1ul);
}

void v9x_vi_3d_start(struct v9x_vi_pm4 *stream)
{
    v9x_u32 run;
    v9x_u32 first = 0ul;
    v9x_u32 raster[2];

    v9x_vi_pm4_put(stream, V9X_VI_PACKET3(V9X_VI_P3_PREAMBLE_CNTL, 0ul));
    v9x_vi_pm4_put(stream, VI_PREAMBLE_BEGIN_CLEAR);
    v9x_vi_pm4_put(stream, V9X_VI_PACKET3(V9X_VI_P3_CONTEXT_CONTROL, 1ul));
    v9x_vi_pm4_put(stream, VI_CONTEXT_CONTROL_LOAD);
    v9x_vi_pm4_put(stream, VI_CONTEXT_CONTROL_LOAD);
    for (run = 0ul; run < V9X_VI_CLEAR_STATE_RUNS; ++run) {
        v9x_vi_pm4_set_context(stream, v9x_vi_clear_state_runs[run].first,
                               v9x_vi_clear_state_values + first,
                               v9x_vi_clear_state_runs[run].count);
        first += v9x_vi_clear_state_runs[run].count;
    }
    raster[0] = VI_RASTER_CONFIG;
    raster[1] = VI_RASTER_CONFIG_1;
    v9x_vi_pm4_set_context(stream, VI_PA_SC_RASTER_CONFIG, raster, 2ul);
    v9x_vi_pm4_put(stream, V9X_VI_PACKET3(V9X_VI_P3_PREAMBLE_CNTL, 0ul));
    v9x_vi_pm4_put(stream, VI_PREAMBLE_END_CLEAR);
    v9x_vi_pm4_put(stream, V9X_VI_PACKET3(V9X_VI_P3_CLEAR_STATE, 0ul));
    v9x_vi_pm4_put(stream, 0ul);
    v9x_vi_pm4_put(stream, V9X_VI_PACKET3(V9X_VI_P3_SET_BASE, 2ul));
    v9x_vi_pm4_put(stream, VI_CE_PARTITION_BASE);
    v9x_vi_pm4_put(stream, VI_CE_PARTITION_SIZE);
    v9x_vi_pm4_put(stream, VI_CE_PARTITION_SIZE);
}

/* A scissor pair: top-left with the window offset off, bottom-right. */
static void v9x_vi_scissor(struct v9x_vi_pm4 *stream, v9x_u32 reg,
                           v9x_u32 width, v9x_u32 height, int offset_bit)
{
    v9x_u32 values[2];

    values[0] = offset_bit ? VI_WINDOW_OFFSET_DISABLE : 0ul;
    values[1] = width | (height << 16);
    v9x_vi_pm4_set_context(stream, reg, values, 2ul);
}

/* PA_SC_GENERIC_SCISSOR_TL/BR as a rectangle: TL x at 14:0 and y at 30:16
 * with WINDOW_OFFSET_DISABLE, BR exclusive, as the full-target form. */
static void v9x_vi_scissor_rect(struct v9x_vi_pm4 *stream, v9x_u32 left,
                                v9x_u32 top, v9x_u32 right, v9x_u32 bottom)
{
    v9x_u32 values[2];

    values[0] = VI_WINDOW_OFFSET_DISABLE | left | (top << 16);
    values[1] = right | (bottom << 16);
    v9x_vi_pm4_set_context(stream, VI_PA_SC_GENERIC_SCISSOR_TL, values, 2ul);
}

/* A pixel coordinate as IEEE single bits, by integer arithmetic: every
 * value below 2^24 is exact, and the targets are far smaller. */
static v9x_u32 v9x_vi_float_bits(v9x_u32 value)
{
    v9x_u32 exponent = 0ul;

    if (value == 0ul) {
        return 0ul;
    }
    while ((value >> exponent) > 1ul) {
        ++exponent;
    }
    return ((127ul + exponent) << 23) |
           ((value << (23ul - exponent)) & 0x007ffffful);
}

/* The 40-bit address >> 8, as a 32-bit register takes it: bits 39:32 in
 * 31:24. */
static v9x_u32 v9x_vi_address_256(v9x_u32 low, v9x_u32 high)
{
    return (low >> 8) | ((high & 0xfful) << 24);
}

/* Linux's gfx ring puts this before every IB: the shaders and their data
 * were written by the CPU, and the SQ's instruction and constant caches
 * and TC L2 may hold what was at those addresses before. The end-of-pipe
 * event flushes TC but leaves the SQ caches; without this M-XP7053 ran an
 * earlier run's shaders. */
static void v9x_vi_3d_cache_sync(struct v9x_vi_pm4 *stream)
{
    /* GFX9 has no SURFACE_SYNC: gfx_v9_0_emit_mem_sync's ACQUIRE_MEM, the
     * same CP_COHER_CNTL bits (soc15d.h), then SIZE, SIZE_HI, BASE,
     * BASE_HI and the poll interval. */
    if (stream->gfx9) {
        v9x_vi_pm4_put(stream, V9X_VI_PACKET3(VI_P3_ACQUIRE_MEM_GFX9, 5ul));
        v9x_vi_pm4_put(stream, VI_COHER_SHADER_CACHES);
        v9x_vi_pm4_put(stream, VI_COHER_SIZE_ALL);
        v9x_vi_pm4_put(stream, VI_COHER_SIZE_HI_ALL_GFX9);
        v9x_vi_pm4_put(stream, 0ul);
        v9x_vi_pm4_put(stream, 0ul);
        v9x_vi_pm4_put(stream, VI_COHER_POLL_INTERVAL);
        return;
    }
    /* GFX6 clears CP_COHER_CNTL2 first, as gfx_v6_0_ring_emit_fence
     * does ("flush read cache over gart"). */
    if (stream->gfx6) {
        v9x_vi_pm4_set_config(stream, VI_CP_COHER_CNTL2_GFX6, 0ul);
    }
    v9x_vi_pm4_put(stream, V9X_VI_PACKET3(V9X_VI_P3_SURFACE_SYNC, 3ul));
    v9x_vi_pm4_put(stream, stream->gfx6 || stream->gfx7
                               ? VI_COHER_SHADER_CACHES_GCN1
                               : VI_COHER_SHADER_CACHES);
    v9x_vi_pm4_put(stream, VI_COHER_SIZE_ALL);
    v9x_vi_pm4_put(stream, 0ul);
    v9x_vi_pm4_put(stream, VI_COHER_POLL_INTERVAL);
}

/* The target's checks both draws share: a pitch of whole 8-pixel tiles,
 * a slice of whole 64-pixel tiles, a 256-byte-aligned base. */
static int v9x_vi_3d_target_ok(v9x_u32 low, v9x_u32 pitch, v9x_u32 height)
{
    return pitch != 0ul && (pitch % 8ul) == 0ul && height != 0ul &&
           (low & VI_SHADER_ALIGN) == 0ul && (pitch * height) % 64ul == 0ul;
}

/* The colour buffer, no depth or stencil, screen-space positions with
 * nothing clipped or culled, every scissor the target, and the shader
 * interface: params VS parameters (1 or 2), four position components,
 * MRT0 as four 32-bit floats, params perspective-correct interpolants,
 * PS input n from VS parameter n. target_mask is CB_TARGET_MASK's RGBA
 * bits for MRT0; vtx_cntl is PA_SU_VTX_CNTL. */
static void v9x_vi_3d_common_state(struct v9x_vi_pm4 *stream, v9x_u32 low,
                                   v9x_u32 high, v9x_u32 pitch,
                                   v9x_u32 height, v9x_u32 format,
                                   v9x_u32 tile_mode_index, v9x_u32 params,
                                   v9x_u32 target_mask, v9x_u32 vtx_cntl,
                                   v9x_u32 blend_control,
                                   v9x_u32 db_shader_control,
                                   v9x_u32 col_format)
{
    v9x_u32 values[13];
    v9x_u32 index;

    /* CB_COLOR0_BASE .. CLEAR_WORD1. PITCH and SLICE are TILE_MAX fields,
     * 8 pixels and 64 pixels a tile, less one. */
    for (index = 0ul; index < 13ul; ++index) {
        values[index] = 0ul;
    }
    values[0] = v9x_vi_address_256(low, high);
    values[4] = ((format & 0x1ful) << 2) |
                (blend_control != 0ul ? VI_CB_INFO_BLEND_CLAMP : 0ul);
    if (stream->gfx9) {
        /* GFX9 (gc_9_0_offset.h, _sh_mask.h): BASE, BASE_EXT (address
         * bits 47:40, none here), ATTRIB2 (MIP0_HEIGHT 13:0 and MIP0_WIDTH
         * 27:14, less one), VIEW, INFO, ATTRIB (COLOR_SW_MODE 0, linear;
         * RESOURCE_TYPE 1, 2D, at 29:28). No PITCH or SLICE: a linear
         * surface's pitch is its width, which the target's 256-byte
         * rows already satisfy. tile_mode_index means nothing here. */
        values[2] = (height - 1ul) | ((pitch - 1ul) << 14);
        values[5] = VI_CB_ATTRIB_2D_GFX9;
    } else {
        values[1] = pitch / 8ul - 1ul;
        values[2] = (pitch * height) / 64ul - 1ul;
        values[5] = tile_mode_index & 0x1ful;
    }
    v9x_vi_pm4_set_context(stream, VI_CB_COLOR0_BASE, values, 13ul);
    if (stream->gfx9) {
        /* The pitch the CB addresses rows by, less one (radeonsi's
         * epitch). The clear state's 0 put every row on row 0 (M-VEYK4N,
         * boot 158). */
        v9x_vi_context1(stream, VI_CB_MRT0_EPITCH_GFX9, pitch - 1ul);
    }
    values[0] = target_mask & VI_CB_TARGET_MASK_RGBA;
    values[1] = VI_CB_TARGET_MASK_RGBA;
    v9x_vi_pm4_set_context(stream, VI_CB_TARGET_MASK, values, 2ul);
    v9x_vi_context1(stream, VI_CB_COLOR_CONTROL,
                    VI_CB_COLOR_CONTROL_NORMAL |
                    (blend_control != 0ul ? VI_CB_DISABLE_DUAL_QUAD : 0ul));
    v9x_vi_context1(stream, VI_CB_BLEND0_CONTROL, blend_control);

    /* No depth or stencil. */
    v9x_vi_context1(stream, VI_DB_RENDER_CONTROL, 0ul);
    values[0] = 0ul;
    values[1] = 0ul;
    v9x_vi_pm4_set_context(stream,
                           stream->gfx9 ? VI_DB_Z_INFO_GFX9 : VI_DB_Z_INFO,
                           values, 2ul);
    v9x_vi_context1(stream, VI_DB_DEPTH_CONTROL, 0ul);
    v9x_vi_context1(stream, VI_DB_SHADER_CONTROL, db_shader_control);

    v9x_vi_context1(stream, VI_PA_CL_CLIP_CNTL, VI_CLIP_CNTL_DISABLED);
    v9x_vi_context1(stream, VI_PA_SU_SC_MODE_CNTL, 0ul);
    v9x_vi_context1(stream, VI_PA_CL_VTE_CNTL, VI_VTE_SCREEN_SPACE);
    v9x_vi_context1(stream, VI_PA_CL_VS_OUT_CNTL, 0ul);
    v9x_vi_context1(stream, VI_PA_SU_VTX_CNTL, vtx_cntl);
    v9x_vi_scissor(stream, VI_PA_SC_SCREEN_SCISSOR_TL, pitch, height, 0);
    v9x_vi_context1(stream, VI_PA_SC_WINDOW_OFFSET, 0ul);
    v9x_vi_scissor(stream, VI_PA_SC_WINDOW_OFFSET + 1ul, pitch, height, 1);
    v9x_vi_context1(stream, VI_PA_SC_CLIPRECT_RULE, VI_CLIPRECT_RULE_ALL);
    v9x_vi_scissor(stream, VI_PA_SC_GENERIC_SCISSOR_TL, pitch, height, 1);
    v9x_vi_scissor(stream, VI_PA_SC_VPORT_SCISSOR_0_TL, pitch, height, 1);
    values[0] = VI_AA_MASK_ALL;
    values[1] = VI_AA_MASK_ALL;
    v9x_vi_pm4_set_context(stream, VI_PA_SC_AA_MASK, values, 2ul);
    values[0] = 0ul;
    values[1] = VI_FLOAT_ONE;
    v9x_vi_pm4_set_context(stream, VI_PA_SC_VPORT_ZMIN_0, values, 2ul);

    v9x_vi_context1(stream, VI_SPI_VS_OUT_CONFIG,
                    VI_VS_EXPORT_COUNT(params - 1ul));
    v9x_vi_context1(stream, VI_SPI_SHADER_POS_FORMAT, VI_POS_FORMAT_4COMP);
    values[0] = 0ul;
    values[1] = col_format;
    v9x_vi_pm4_set_context(stream, VI_SPI_SHADER_POS_FORMAT + 1ul, values,
                           2ul);
    values[0] = VI_PS_INPUT_PERSP_CENTER;
    values[1] = VI_PS_INPUT_PERSP_CENTER;
    v9x_vi_pm4_set_context(stream, VI_SPI_PS_INPUT_ENA, values, 2ul);
    v9x_vi_context1(stream, VI_SPI_PS_IN_CONTROL, params);
    for (index = 0ul; index < params; ++index) {
        v9x_vi_context1(stream, VI_SPI_PS_INPUT_CNTL_0 + index, index);
    }
    v9x_vi_context1(stream, VI_SPI_BARYC_CNTL, 0ul);
    v9x_vi_context1(stream, VI_VGT_SHADER_STAGES_EN,
                    stream->gfx9 ? VI_STAGES_MAX_PRIMGRP_GFX9 : 0ul);
    v9x_vi_context1(stream, VI_VGT_GS_MODE, 0ul);
}

static void v9x_vi_3d_depth_vi(struct v9x_vi_pm4 *stream, v9x_u32 base,
                               v9x_u32 high, v9x_u32 pitch, v9x_u32 height,
                               v9x_u32 linear, v9x_u32 z24,
                               v9x_u32 stencil_low);

/* A Z16 depth buffer, or a Z24 one with z24, of pitch x height in the 1D
 * depth tile mode. It follows the shared state's no-depth writes, so these
 * are the ones that hold. Without stencil_low the stencil stays invalid
 * and its bases name the depth buffer, as radeonsi's do; with it (slice
 * 5f4) DB_STENCIL_INFO is STENCIL_8 in the depth's tile index and its
 * bases name the plane, and stencil_control's bits (STENCIL_ENABLE,
 * BACKFACE_ENABLE and the functions) join DB_DEPTH_CONTROL. */
static void v9x_vi_3d_depth(struct v9x_vi_pm4 *stream, v9x_u32 low,
                            v9x_u32 high, v9x_u32 pitch, v9x_u32 height,
                            v9x_u32 func, v9x_u32 write, v9x_u32 linear,
                            v9x_u32 z24, v9x_u32 stencil_low,
                            v9x_u32 stencil_control)
{
    v9x_u32 values[10];
    v9x_u32 base = v9x_vi_address_256(low, high);
    v9x_u32 index;

    if (stream->gfx9) {
        /* GFX9: SW_4KB_Z (gfx9_zorder.h, addrlib's smallest Z-order
         * mode, no XOR), the caller's pitch and height block-aligned; or,
         * with linear, SW_MODE 0, which the DB aliases rows of (M-VEYK4N
         * boots 201-202) and which stays only for that measurement.
         * Bases as radeonsi writes them, the stencil's naming the depth
         * buffer while STENCIL_INFO is invalid. With stencil_low (a
         * D24S8's plane, gfx9_zorder.h's v9x_gfx9_zorder_stencil):
         * DB_STENCIL_INFO STENCIL_8 in the depth's SW_4KB_Z (Mesa
         * ac_surface.c gives the stencil the depth's swizzle mode), its
         * bases the plane, STENCIL_INFO2's EPITCH its pitch, 64-wide
         * blocks, less one (Mesa ac_descriptors.c's GFX9 DS state). */
        v9x_u32 stencil = stencil_low != 0ul
                              ? v9x_vi_address_256(stencil_low, high)
                              : base;
        v9x_u32 stencil_pitch = pitch;
        v9x_u32 block_width;
        v9x_u32 block_height;

        values[0] = z24 != 0ul ? VI_Z_INFO_Z24_GFX9 : VI_Z_INFO_Z16_GFX9;
        if (linear == 0ul) {
            values[0] |= V9X_GFX9_SW_4KB_Z << VI_Z_INFO_SW_MODE_SHIFT_GFX9;
        }
        values[1] = 0ul;
        if (stencil_low != 0ul &&
            v9x_gfx9_zorder_block(0ul, &block_width, &block_height) !=
                V9X_FALSE) {
            values[1] = VI_STENCIL_INFO_S8_GFX9 |
                        (V9X_GFX9_SW_4KB_Z << VI_Z_INFO_SW_MODE_SHIFT_GFX9);
            stencil_pitch = (pitch + block_width - 1ul) & ~(block_width - 1ul);
        }
        for (index = 2ul; index < 10ul; index += 2ul) {
            values[index] = (index == 4ul || index == 8ul) ? stencil : base;
            values[index + 1ul] = (high >> 8) & 0xfful;
        }
        v9x_vi_pm4_set_context(stream, VI_DB_Z_INFO_GFX9, values, 10ul);
        v9x_vi_context1(stream, VI_DB_DEPTH_SIZE_GFX9,
                        (pitch - 1ul) | ((height - 1ul) << 16));
        values[0] = pitch - 1ul;
        values[1] = stencil_pitch - 1ul;
        v9x_vi_pm4_set_context(stream, VI_DB_Z_INFO2_GFX9, values, 2ul);
    } else {
        v9x_vi_3d_depth_vi(stream, base, high, pitch, height, linear, z24,
                           stencil_low);
    }
    v9x_vi_context1(stream, VI_DB_DEPTH_VIEW, 0ul);
    v9x_vi_context1(stream, VI_DB_HTILE_DATA_BASE, 0ul);
    v9x_vi_context1(stream, VI_DB_RENDER_CONTROL,
                    VI_RENDER_CONTROL_NO_COMPRESS);
    v9x_vi_context1(stream, VI_DB_RENDER_OVERRIDE, VI_RENDER_OVERRIDE_NO_HI);
    v9x_vi_context1(stream, VI_DB_DEPTH_CONTROL,
                    VI_DEPTH_CONTROL_Z_ENABLE |
                    (write != 0ul ? VI_DEPTH_CONTROL_Z_WRITE : 0ul) |
                    VI_DEPTH_CONTROL_ZFUNC(func) | stencil_control);
}

/* v9x_vi_3d_depth's GFX6-8 register block: DB_DEPTH_INFO .. DEPTH_SLICE. */
static void v9x_vi_3d_depth_vi(struct v9x_vi_pm4 *stream, v9x_u32 base,
                               v9x_u32 high, v9x_u32 pitch, v9x_u32 height,
                               v9x_u32 linear, v9x_u32 z24,
                               v9x_u32 stencil_low)
{
    v9x_u32 values[9];

    if (stream->gfx6) {
        values[0] = VI_DEPTH_INFO_GFX6;
        values[1] = VI_Z_INFO_Z16_GFX6;
    } else {
        values[0] = linear != 0ul ? VI_DEPTH_INFO_LINEAR_P2
                                  : VI_DEPTH_INFO_1D_P2;
        values[1] = linear != 0ul ? VI_Z_INFO_Z16_LINEAR
                                  : VI_Z_INFO_Z16_TILE5;
    }
    if (z24 != 0ul) {
        values[1] = (values[1] & ~VI_Z_INFO_FORMAT_MASK) |
                    VI_Z_INFO_FORMAT_Z24;
    }
    values[2] = 0ul;
    values[3] = base;
    values[4] = base;
    values[5] = base;
    values[6] = base;
    if (stencil_low != 0ul) {
        values[2] = VI_STENCIL_INFO_STENCIL_8 |
                    (values[1] & VI_Z_INFO_TILE_INDEX_MASK);
        values[4] = v9x_vi_address_256(stencil_low, high);
        values[6] = values[4];
    }
    /* PITCH_TILE_MAX 10:0, HEIGHT_TILE_MAX 21:11, in 8-pixel tiles less
     * one; SLICE_TILE_MAX in 64-pixel tiles less one. */
    values[7] = (pitch / 8ul - 1ul) | ((height / 8ul - 1ul) << 11);
    values[8] = (pitch * height) / 64ul - 1ul;
    v9x_vi_pm4_set_context(stream, VI_DB_DEPTH_INFO, values, 9ul);
}

/* The stencil's DB_DEPTH_CONTROL bits for v9x_vi_3d_depth, and its ops and
 * reference registers, for a draw with stencil_low and stencil_enable
 * (slice 5f4; Mesa's sid.h). Two-sided gives the back its own function
 * and ops with the front's reference and masks; one-sided leaves the
 * back's ops KEEP, which BACKFACE_ENABLE off makes the DB ignore. */
static v9x_u32 v9x_vi_3d_stencil_control(const struct v9x_vi_tl_draw *draw)
{
    if (draw->stencil_low == 0ul || draw->stencil_enable == 0ul) {
        return 0ul;
    }
    return VI_DEPTH_CONTROL_STENCIL_ENABLE |
           ((draw->stencil_func & 7ul) << VI_DEPTH_CONTROL_STENCILFUNC_SHIFT) |
           (draw->stencil_two_sided != 0ul
                ? VI_DEPTH_CONTROL_BACKFACE_ENABLE |
                      ((draw->stencil_bf_func & 7ul)
                       << VI_DEPTH_CONTROL_STENCILFUNC_BF_SHIFT)
                : 0ul);
}

static void v9x_vi_3d_stencil(struct v9x_vi_pm4 *stream,
                              const struct v9x_vi_tl_draw *draw)
{
    v9x_u32 values[3];
    v9x_u32 front;
    v9x_u32 back;

    front = (draw->stencil_fail & 0xful) |
            ((draw->stencil_pass & 0xful) << 4) |
            ((draw->stencil_zfail & 0xful) << 8);
    back = draw->stencil_two_sided != 0ul
               ? (draw->stencil_bf_fail & 0xful) |
                     ((draw->stencil_bf_pass & 0xful) << 4) |
                     ((draw->stencil_bf_zfail & 0xful) << 8)
               : 0ul;
    values[0] = front | (back << 12);
    values[1] = (draw->stencil_ref & 0xfful) |
                ((draw->stencil_mask & 0xfful) << 8) |
                ((draw->stencil_write_mask & 0xfful) << 16) |
                (VI_STENCIL_OPVAL << 24);
    values[2] = values[1];
    v9x_vi_pm4_set_context(stream, VI_DB_STENCIL_CONTROL, values, 3ul);
}

/* A stage's program registers from RSRC3 on: PGM_LO is the address >> 8,
 * PGM_HI what is above bit 39, nothing. The VS has LATE_ALLOC between
 * RSRC3 and PGM_LO. GFX6 has neither, so its run starts at PGM_LO, the
 * register after them; CU enables there are SPI_STATIC_THREAD_MGMT's,
 * which gpu_init leaves on. */
static void v9x_vi_3d_program_sgprs(struct v9x_vi_pm4 *stream,
                                    v9x_u32 rsrc3_reg, int vs, v9x_u32 low,
                                    v9x_u32 high, v9x_u32 vgprs,
                                    v9x_u32 user_sgprs, v9x_u32 sgprs);

static void v9x_vi_3d_program(struct v9x_vi_pm4 *stream, v9x_u32 rsrc3_reg,
                              int vs, v9x_u32 low, v9x_u32 high,
                              v9x_u32 vgprs, v9x_u32 user_sgprs)
{
    v9x_vi_3d_program_sgprs(stream, rsrc3_reg, vs, low, high, vgprs,
                            user_sgprs, 0ul);
}

/* The same with sgprs SGPRs (the highest a program uses, + 1) in RSRC1's
 * SGPRS, 9:6, granules of eight less one, VCC's two counted on top as
 * radeonsi counts them on SI to VI; 0 keeps VI_RSRC1's 24. */
static void v9x_vi_3d_program_sgprs(struct v9x_vi_pm4 *stream,
                                    v9x_u32 rsrc3_reg, int vs, v9x_u32 low,
                                    v9x_u32 high, v9x_u32 vgprs,
                                    v9x_u32 user_sgprs, v9x_u32 sgprs)
{
    v9x_u32 values[6];
    v9x_u32 count = 0ul;
    v9x_u32 rsrc1 = VI_RSRC1(vgprs);

    if (sgprs != 0ul) {
        rsrc1 = (rsrc1 & ~VI_RSRC1_SGPRS_MASK) |
                ((((sgprs + VI_VCC_SGPRS + 7ul) / 8ul) - 1ul) << 6);
    }

    if (stream->gfx6) {
        rsrc3_reg += vs ? 2ul : 1ul;
    } else {
        values[count++] = VI_RSRC3_ALL_CUS;
        if (vs) {
            values[count++] = 0ul;
        }
    }
    values[count++] = v9x_vi_address_256(low, high);
    values[count++] = 0ul;
    values[count++] = rsrc1;
    values[count++] = VI_RSRC2_USER_SGPRS(user_sgprs);
    v9x_vi_pm4_set_sh(stream, rsrc3_reg, values, count);
}

/* VGT_MAX_VTX_INDX, _MIN_VTX_INDX, _INDX_OFFSET, as radeonsi's init state
 * sets them; clearstate_vi.h leaves the maximum 0. Not needed for an
 * auto-indexed draw: without it M-XP7053 still drew, VertexIDs 0-2
 * (docs\decisions\2026-10-28-carrizo-first-rectangle.md). It is kept for
 * indexed draws, where the clamp applies. Then count auto-indexed
 * vertices of prim, and the fence once the draw is out of the pipe and the
 * colour caches are flushed to memory. */
static void v9x_vi_3d_fence_packets(struct v9x_vi_pm4 *stream,
                                    v9x_u32 fence_low, v9x_u32 fence_high,
                                    v9x_u32 fence_value)
{
    /* GFX9's fence, gfx_v9_0_ring_emit_fence with a 32-bit value: RELEASE_MEM,
     * the actions and event in one dword, DATA_SEL in the next, then the
     * address, the value, its high half and a reserved dword. */
    if (stream->gfx9) {
        v9x_vi_pm4_put(stream, V9X_VI_PACKET3(VI_P3_RELEASE_MEM_GFX9, 6ul));
        v9x_vi_pm4_put(stream, VI_RELEASE_FLUSH_EVENT_GFX9);
        v9x_vi_pm4_put(stream, VI_EOP_DATA_SEL_32);
        v9x_vi_pm4_put(stream, fence_low & ~3ul);
        v9x_vi_pm4_put(stream, fence_high);
        v9x_vi_pm4_put(stream, fence_value);
        v9x_vi_pm4_put(stream, 0ul);
        v9x_vi_pm4_put(stream, 0ul);
        return;
    }
    /* GFX6's fence, gfx_v6_0_ring_emit_fence: the caches by SURFACE_SYNC,
     * then an event with no action bits of its own. */
    if (stream->gfx6) {
        v9x_vi_3d_cache_sync(stream);
    }
    v9x_vi_pm4_put(stream, V9X_VI_PACKET3(V9X_VI_P3_EVENT_WRITE_EOP, 4ul));
    v9x_vi_pm4_put(stream, stream->gfx6 ? VI_EOP_FLUSH_EVENT_GFX6 :
                           stream->gfx7 ? VI_EOP_FLUSH_EVENT_GFX7 :
                                          VI_EOP_FLUSH_EVENT);
    v9x_vi_pm4_put(stream, fence_low & ~3ul);
    v9x_vi_pm4_put(stream, (fence_high & 0xfffful) | VI_EOP_DATA_SEL_32);
    v9x_vi_pm4_put(stream, fence_value);
    v9x_vi_pm4_put(stream, 0ul);
}

v9x_status v9x_vi_3d_fence(struct v9x_vi_pm4 *stream, v9x_u32 fence_low,
                           v9x_u32 fence_high, v9x_u32 fence_value)
{
    if (stream == 0 || (fence_low & 3ul) != 0ul) {
        return V9X_STATUS_INVALID_ARGUMENT;
    }
    v9x_vi_3d_fence_packets(stream, fence_low, fence_high, fence_value);
    return stream->overflow == 0ul ? V9X_STATUS_OK : V9X_STATUS_INVALID_ARGUMENT;
}

v9x_status v9x_vi_3d_fence_wait(struct v9x_vi_pm4 *stream, v9x_u32 fence_low,
                                v9x_u32 fence_high, v9x_u32 fence_value)
{
    if (stream == 0 || (fence_low & 3ul) != 0ul) {
        return V9X_STATUS_INVALID_ARGUMENT;
    }
    v9x_vi_pm4_put(stream, V9X_VI_PACKET3(V9X_VI_P3_WAIT_REG_MEM, 5ul));
    v9x_vi_pm4_put(stream, VI_WAIT_MEM_GEQUAL);
    v9x_vi_pm4_put(stream, fence_low);
    v9x_vi_pm4_put(stream, fence_high & 0xfffful);
    v9x_vi_pm4_put(stream, fence_value);
    v9x_vi_pm4_put(stream, 0xfffffffful);
    v9x_vi_pm4_put(stream, VI_WAIT_POLL_INTERVAL);
    return stream->overflow == 0ul ? V9X_STATUS_OK
                                   : V9X_STATUS_INVALID_ARGUMENT;
}

/* radeonsi's indexed draw: INDEX_TYPE 0 (16-bit), then DRAW_INDEX_2 with
 * the buffer's size in indices, its address and the count, sourced by DMA
 * (DI_SRC_SEL_DMA, 0). */
#define VI_INDEX_TYPE_16       0ul
/* INDEX_TYPE 1, 32-bit (Mesa sid.h V_028A7C_VGT_INDEX_32). */
#define VI_INDEX_TYPE_32       1ul
#define VI_DI_SRC_SEL_DMA      0ul

/* fenced zero: the draw alone, for a group the caller fences later. A
 * nonzero index_count draws that many indices, 16-bit or (index_type
 * VI_INDEX_TYPE_32) 32-bit, at index_low/high in place of count
 * auto-indexed vertices. */
static void v9x_vi_3d_draw_and_fence(struct v9x_vi_pm4 *stream, v9x_u32 prim,
                                     v9x_u32 count, v9x_u32 index_low,
                                     v9x_u32 index_high, v9x_u32 index_count,
                                     v9x_u32 index_type,
                                     int fenced, v9x_u32 fence_low,
                                     v9x_u32 fence_high, v9x_u32 fence_value)
{
    v9x_u32 values[3];

    values[0] = 0xfffffffful;
    values[1] = 0ul;
    values[2] = 0ul;
    v9x_vi_pm4_set_context(stream, VI_VGT_MAX_VTX_INDX, values, 3ul);

    if (stream->gfx6) {
        v9x_vi_pm4_set_config(stream, VI_VGT_PRIMITIVE_TYPE_GFX6, prim);
    } else {
        v9x_vi_pm4_set_uconfig(stream, VI_VGT_PRIMITIVE_TYPE, prim);
    }
    v9x_vi_pm4_put(stream, V9X_VI_PACKET3(V9X_VI_P3_NUM_INSTANCES, 0ul));
    v9x_vi_pm4_put(stream, 1ul);
    if (index_count != 0ul) {
        /* GFX9 has no INDEX_TYPE packet (Mesa sid.h: GFX6-8): its index
         * type is VGT_INDEX_TYPE, uconfig 3090Ch (gfx9.json), written as
         * VGT_PRIMITIVE_TYPE is, which the Cezanne draws by. radeonsi
         * uses SET_UCONFIG_REG_INDEX there only for CP firmware 26 and
         * later, falling back to this. */
        if (stream->gfx9) {
            v9x_vi_pm4_set_uconfig(stream, VI_VGT_INDEX_TYPE_GFX9,
                                   index_type);
        } else {
            v9x_vi_pm4_put(stream,
                           V9X_VI_PACKET3(V9X_VI_P3_INDEX_TYPE, 0ul));
            v9x_vi_pm4_put(stream, index_type);
        }
        v9x_vi_pm4_put(stream, V9X_VI_PACKET3(V9X_VI_P3_DRAW_INDEX_2, 4ul));
        v9x_vi_pm4_put(stream, index_count);
        v9x_vi_pm4_put(stream, index_low);
        v9x_vi_pm4_put(stream, index_high & 0xfful);
        v9x_vi_pm4_put(stream, index_count);
        v9x_vi_pm4_put(stream, VI_DI_SRC_SEL_DMA);
    } else {
        v9x_vi_pm4_put(stream,
                       V9X_VI_PACKET3(V9X_VI_P3_DRAW_INDEX_AUTO, 1ul));
        v9x_vi_pm4_put(stream, count);
        v9x_vi_pm4_put(stream, VI_DI_SRC_SEL_AUTO_INDEX);
    }

    if (fenced) {
        v9x_vi_3d_fence_packets(stream, fence_low, fence_high, fence_value);
    }
}

v9x_status v9x_vi_3d_solid_rect(struct v9x_vi_pm4 *stream,
                                const struct v9x_vi_solid_rect *rect)
{
    v9x_u32 values[6];
    v9x_u32 index;
    v9x_u32 vs_sgprs;
    v9x_u32 ps_sgprs;

    if (stream == 0 || rect == 0 ||
        !v9x_vi_3d_target_ok(rect->target_low, rect->pitch_pixels,
                             rect->height) ||
        rect->left >= rect->right || rect->top >= rect->bottom ||
        rect->right > rect->pitch_pixels || rect->bottom > rect->height ||
        ((rect->vs_low | rect->ps_low) & VI_SHADER_ALIGN) != 0ul ||
        ((rect->fence_low | rect->probe_vs_low | rect->probe_ps_low) &
         3ul) != 0ul) {
        return V9X_STATUS_INVALID_ARGUMENT;
    }
    /* A probe shader's address follows the four user SGPRs as s4:s5. */
    vs_sgprs = rect->probe_vs_low != 0ul ? 6ul : 4ul;
    ps_sgprs = rect->probe_ps_low != 0ul ? 6ul : 4ul;

    v9x_vi_3d_cache_sync(stream);
    v9x_vi_3d_common_state(stream, rect->target_low, rect->target_high,
                           rect->pitch_pixels, rect->height, rect->format,
                           rect->tile_mode_index, VI_RECT_PARAMS,
                           VI_CB_TARGET_MASK_RGBA, VI_SU_VTX_CNTL, 0ul, 0ul,
                           VI_COL_FORMAT_32_ABGR);

    v9x_vi_3d_program(stream, VI_SPI_SHADER_PGM_RSRC3_VS, 1, rect->vs_low,
                      rect->shader_high, VI_SMALL_VGPRS, vs_sgprs);
    values[0] = v9x_vi_float_bits(rect->left);
    values[1] = v9x_vi_float_bits(rect->top);
    values[2] = v9x_vi_float_bits(rect->right);
    values[3] = v9x_vi_float_bits(rect->bottom);
    values[4] = rect->probe_vs_low;
    values[5] = rect->probe_high;
    v9x_vi_pm4_set_sh(stream, VI_SPI_SHADER_USER_DATA_VS, values, vs_sgprs);
    v9x_vi_3d_program(stream, VI_SPI_SHADER_PGM_RSRC3_PS, 0, rect->ps_low,
                      rect->shader_high, VI_SMALL_VGPRS, ps_sgprs);
    for (index = 0ul; index < 4ul; ++index) {
        values[index] = rect->color[index];
    }
    values[4] = rect->probe_ps_low;
    values[5] = rect->probe_high;
    v9x_vi_pm4_set_sh(stream, VI_SPI_SHADER_USER_DATA_PS, values, ps_sgprs);

    /* Three vertices of a RECTLIST. */
    v9x_vi_3d_draw_and_fence(stream, VI_DI_PT_RECTLIST, 3ul, 0ul, 0ul, 0ul,
                             VI_INDEX_TYPE_16,
                             1, rect->fence_low, rect->fence_high,
                             rect->fence_value);
    return stream->overflow == 0ul ? V9X_STATUS_OK : V9X_STATUS_INVALID_ARGUMENT;
}

/* The colour's and the alpha's factors alike, added. */
v9x_u32 v9x_vi_3d_blend(v9x_u32 source, v9x_u32 destination)
{
    v9x_u32 pair = (source & 0x1ful) | ((destination & 0x1ful) << 8);

    return pair | (pair << 16) | VI_BLEND_ENABLE;
}

static int v9x_vi_3d_power_of_two(v9x_u32 value)
{
    return value != 0ul && (value & (value - 1ul)) == 0ul;
}

int v9x_vi_3d_mip_layout(v9x_u32 bytes_per_texel, v9x_u32 width,
                         v9x_u32 height, v9x_u32 levels, v9x_u32 *offsets,
                         v9x_u32 *pitches, v9x_u32 *total_bytes)
{
    v9x_u32 offset = 0ul;
    v9x_u32 level;
    v9x_u32 row;
    v9x_u32 w = width;
    v9x_u32 h = height;
    v9x_u32 longest = width > height ? width : height;
    v9x_u32 possible = 1ul;

    if ((bytes_per_texel != 2ul && bytes_per_texel != 4ul) ||
        !v9x_vi_3d_power_of_two(width) || !v9x_vi_3d_power_of_two(height) ||
        levels == 0ul || levels > V9X_VI_MIP_LEVELS_MAX) {
        return 0;
    }
    while (longest > 1ul) {
        longest >>= 1;
        ++possible;
    }
    if (levels > possible) {
        return 0;
    }
    for (level = 0ul; level < levels; ++level) {
        row = (w * bytes_per_texel + VI_MIP_ROW_ALIGN - 1ul) &
              ~(VI_MIP_ROW_ALIGN - 1ul);
        while (((row * h) & (VI_MIP_LEVEL_ALIGN - 1ul)) != 0ul) {
            row += VI_MIP_ROW_ALIGN;
        }
        offsets[level] = offset;
        pitches[level] = row / bytes_per_texel;
        offset += row * h;
        w = w > 1ul ? w >> 1 : 1ul;
        h = h > 1ul ? h >> 1 : 1ul;
    }
    *total_bytes = offset;
    return 1;
}

v9x_u32 v9x_vi_3d_bc_block_offset(v9x_u32 block_bytes, v9x_u32 pitch_blocks,
                                  v9x_u32 bx, v9x_u32 by)
{
    v9x_u32 tile = (by / V9X_VI_BC_TILE_BLOCKS) *
                       (pitch_blocks / V9X_VI_BC_TILE_BLOCKS) +
                   bx / V9X_VI_BC_TILE_BLOCKS;
    v9x_u32 x = bx % V9X_VI_BC_TILE_BLOCKS;
    v9x_u32 y = by % V9X_VI_BC_TILE_BLOCKS;
    /* Morton order inside the tile: x0 y0 x1 y1 x2 y2 from bit 0. */
    v9x_u32 inside = (x & 1ul) | ((y & 1ul) << 1) | ((x & 2ul) << 1) |
                     ((y & 2ul) << 2) | ((x & 4ul) << 2) | ((y & 4ul) << 3);

    return (tile * V9X_VI_BC_TILE_BLOCKS * V9X_VI_BC_TILE_BLOCKS + inside) *
           block_bytes;
}

void v9x_vi_3d_bc_write_blocks(v9x_u8 *tiled, v9x_u32 block_bytes,
                               v9x_u32 pitch_blocks, v9x_u32 bx, v9x_u32 by,
                               const v9x_u8 *from, v9x_u32 from_pitch,
                               v9x_u32 across, v9x_u32 down)
{
    v9x_u32 x;
    v9x_u32 y;
    v9x_u32 i;

    for (y = 0ul; y < down; ++y) {
        const v9x_u8 *row = from + y * from_pitch;

        for (x = 0ul; x < across; ++x) {
            v9x_u8 *to = tiled + v9x_vi_3d_bc_block_offset(block_bytes,
                                                           pitch_blocks,
                                                           bx + x, by + y);
            const v9x_u8 *block = row + x * block_bytes;

            for (i = 0ul; i < block_bytes; ++i) {
                to[i] = block[i];
            }
        }
    }
}

int v9x_vi_3d_bc_layout(v9x_u32 block_bytes, v9x_u32 width, v9x_u32 height,
                        v9x_u32 levels, v9x_u32 *offsets, v9x_u32 *sizes,
                        v9x_u32 *pitches, v9x_u32 *total_bytes)
{
    v9x_u32 offset = 0ul;
    v9x_u32 longest = width > height ? width : height;
    v9x_u32 possible = 1ul;
    v9x_u32 level;
    v9x_u32 w = width;
    v9x_u32 h = height;
    v9x_u32 rows;

    if ((block_bytes != 8ul && block_bytes != 16ul) ||
        !v9x_vi_3d_power_of_two(width) || !v9x_vi_3d_power_of_two(height) ||
        levels == 0ul || levels > V9X_VI_MIP_LEVELS_MAX) {
        return 0;
    }
    while (longest > 1ul) {
        longest >>= 1;
        ++possible;
    }
    if (levels > possible) {
        return 0;
    }
    for (level = 0ul; level < levels; ++level) {
        /* Blocks across and down, each rounded up to whole tiles. */
        pitches[level] = ((w + 3ul) / 4ul + V9X_VI_BC_TILE_BLOCKS - 1ul) &
                         ~(V9X_VI_BC_TILE_BLOCKS - 1ul);
        rows = ((h + 3ul) / 4ul + V9X_VI_BC_TILE_BLOCKS - 1ul) &
               ~(V9X_VI_BC_TILE_BLOCKS - 1ul);
        offsets[level] = offset;
        sizes[level] = pitches[level] * rows * block_bytes;
        offset += sizes[level];
        w = w > 1ul ? w >> 1 : 1ul;
        h = h > 1ul ? h >> 1 : 1ul;
    }
    *total_bytes = offset;
    return 1;
}

int v9x_vi_3d_volume_layout(v9x_u32 bytes_per_texel, v9x_u32 width,
                            v9x_u32 height, v9x_u32 depth, v9x_u32 levels,
                            v9x_u32 *offsets, v9x_u32 *slices,
                            v9x_u32 *pitches, v9x_u32 *total_bytes)
{
    v9x_u32 longest = width;
    v9x_u32 possible = 1ul;
    v9x_u32 offset = 0ul;
    v9x_u32 level;
    v9x_u32 row;
    v9x_u32 w = width;
    v9x_u32 h = height;
    v9x_u32 d = depth;

    if (height > longest) {
        longest = height;
    }
    if (depth > longest) {
        longest = depth;
    }
    while (longest > 1ul) {
        longest >>= 1;
        ++possible;
    }
    if ((bytes_per_texel != 2ul && bytes_per_texel != 4ul) ||
        !v9x_vi_3d_power_of_two(width) || !v9x_vi_3d_power_of_two(height) ||
        !v9x_vi_3d_power_of_two(depth) || levels == 0ul ||
        levels > V9X_VI_MIP_LEVELS_MAX || levels > possible) {
        return 0;
    }
    /* Each level's rows as v9x_vi_3d_mip_layout lays a 2D level's. */
    for (level = 0ul; level < levels; ++level) {
        row = (w * bytes_per_texel + VI_MIP_ROW_ALIGN - 1ul) &
              ~(VI_MIP_ROW_ALIGN - 1ul);
        while (((row * h) & (VI_MIP_LEVEL_ALIGN - 1ul)) != 0ul) {
            row += VI_MIP_ROW_ALIGN;
        }
        offsets[level] = offset;
        pitches[level] = row / bytes_per_texel;
        slices[level] = row * h;
        offset += slices[level] * d;
        w = w > 1ul ? w >> 1 : 1ul;
        h = h > 1ul ? h >> 1 : 1ul;
        d = d > 1ul ? d >> 1 : 1ul;
    }
    *total_bytes = offset;
    return 1;
}

int v9x_vi_3d_cube_layout(v9x_u32 bytes_per_texel, v9x_u32 side,
                          v9x_u32 levels, v9x_u32 *offsets, v9x_u32 *slices,
                          v9x_u32 *pitches, v9x_u32 *total_bytes)
{
    v9x_u32 face_offsets[V9X_VI_MIP_LEVELS_MAX];
    v9x_u32 face_total;
    v9x_u32 offset = 0ul;
    v9x_u32 level;
    v9x_u32 edge = side;

    /* One face's chain gives each level's pitch, and each level's slice
     * is what its rows take, already whole 256-byte blocks. */
    if (!v9x_vi_3d_mip_layout(bytes_per_texel, side, side, levels,
                              face_offsets, pitches, &face_total)) {
        return 0;
    }
    for (level = 0ul; level < levels; ++level) {
        slices[level] = pitches[level] * bytes_per_texel * edge;
        offsets[level] = offset;
        offset += slices[level] * v9x_vi_3d_cube_slots(levels);
        edge = edge > 1ul ? edge >> 1 : 1ul;
    }
    *total_bytes = offset;
    return 1;
}

/* POW2_PAD's array padding (vi_3d.h): six faces to eight. */
#define V9X_VI_CUBE_PADDED_SLOTS 8ul

v9x_u32 v9x_vi_3d_cube_slots(v9x_u32 levels)
{
    return levels > 1ul ? V9X_VI_CUBE_PADDED_SLOTS : V9X_VI_CUBE_FACES;
}

/* Where (x, y) of a band, y below 8, sits in the band's tiled samples: its
 * tile's 64, then the bits of x and y interleaved, x first (vi_3d.h). */
v9x_u32 v9x_vi_z16_tile_sample(v9x_u32 x, v9x_u32 y)
{
    v9x_u32 within;

    within = (x & 1ul) | ((y & 1ul) << 1) | ((x & 2ul) << 1) |
             ((y & 2ul) << 2) | ((x & 4ul) << 2) | ((y & 4ul) << 3);
    return (x >> 3) * 64ul + within;
}

void v9x_vi_z16_detile_band(const v9x_u16 *tiled, v9x_u16 *linear,
                            v9x_u32 pitch_pixels)
{
    v9x_u32 x;
    v9x_u32 y;

    for (y = 0ul; y < V9X_VI_Z16_TILE_ROWS; ++y) {
        for (x = 0ul; x < pitch_pixels; ++x) {
            linear[y * pitch_pixels + x] =
                tiled[v9x_vi_z16_tile_sample(x, y)];
        }
    }
}

void v9x_vi_z16_retile_band(const v9x_u16 *linear, v9x_u16 *tiled,
                            v9x_u32 pitch_pixels)
{
    v9x_u32 x;
    v9x_u32 y;

    for (y = 0ul; y < V9X_VI_Z16_TILE_ROWS; ++y) {
        for (x = 0ul; x < pitch_pixels; ++x) {
            tiled[v9x_vi_z16_tile_sample(x, y)] =
                linear[y * pitch_pixels + x];
        }
    }
}

void v9x_vi_z32_detile_band(const v9x_u32 *tiled, v9x_u32 *linear,
                            v9x_u32 pitch_pixels)
{
    v9x_u32 x;
    v9x_u32 y;

    for (y = 0ul; y < V9X_VI_Z16_TILE_ROWS; ++y) {
        for (x = 0ul; x < pitch_pixels; ++x) {
            linear[y * pitch_pixels + x] =
                tiled[v9x_vi_z16_tile_sample(x, y)];
        }
    }
}

void v9x_vi_z32_retile_band(const v9x_u32 *linear, v9x_u32 *tiled,
                            v9x_u32 pitch_pixels)
{
    v9x_u32 x;
    v9x_u32 y;

    for (y = 0ul; y < V9X_VI_Z16_TILE_ROWS; ++y) {
        for (x = 0ul; x < pitch_pixels; ++x) {
            tiled[v9x_vi_z16_tile_sample(x, y)] =
                linear[y * pitch_pixels + x];
        }
    }
}

/* CLAMP_X, _Y and _Z alike. */
/* One axis's SQ_TEX_CLAMP from a V9X_VI_TEX_ADDRESS_*. */
static v9x_u32 v9x_vi_3d_clamp_mode(v9x_u32 address)
{
    switch (address) {
    case V9X_VI_TEX_ADDRESS_WRAP:
        return VI_SQ_TEX_WRAP;
    case V9X_VI_TEX_ADDRESS_MIRROR:
        return VI_SQ_TEX_MIRROR;
    case V9X_VI_TEX_ADDRESS_MIRROR_ONCE:
        return VI_SQ_TEX_MIRROR_ONCE_LAST_TEXEL;
    case V9X_VI_TEX_ADDRESS_BORDER:
        return VI_SQ_TEX_CLAMP_BORDER;
    default:
        return VI_SQ_TEX_CLAMP_LAST_TEXEL;
    }
}

/* SQ_IMG_SAMP_WORD0: CLAMP_X 2:0, CLAMP_Y 5:3, CLAMP_Z 8:6 (Z as X), and
 * for anisotropy MAX_ANISO_RATIO 11:9, ANISO_THRESHOLD 18:16 at half the
 * ratio code and ANISO_BIAS 26:21 at it, as radeonsi's si_create_sampler
 * _state sets them. */
static v9x_u32 v9x_vi_3d_sampler_word0(const struct v9x_vi_tl_draw *draw)
{
    v9x_u32 x = v9x_vi_3d_clamp_mode(draw->texture_address);
    v9x_u32 y = draw->texture_address_v_set != 0ul
                    ? v9x_vi_3d_clamp_mode(draw->texture_address_v) : x;
    v9x_u32 aniso = draw->texture_aniso & 7ul;

    return x | (y << 3) | (x << 6) | (aniso << 9) | ((aniso >> 1) << 16) |
           (aniso << 21);
}

static v9x_u32 v9x_vi_3d_texture_format(const struct v9x_vi_tl_draw *draw)
{
    return draw->texture_format != 0ul ? draw->texture_format
                                       : V9X_VI_IMG_FORMAT_8_8_8_8;
}

/* The T# for a 2D texture in memory order and an S# that clamps to the last
 * texel at LOD 0, point or bilinear (Mesa's sid.h, SQ_IMG_RSRC_WORD0-7
 * and SQ_IMG_SAMP_WORD0-3). Twelve dwords to out. */
static void v9x_vi_3d_texture_descriptors(const struct v9x_vi_tl_draw *draw,
                                          v9x_u32 *out)
{
    v9x_u32 index;
    v9x_u32 swizzle;

    for (index = 0ul; index < V9X_VI_TEXTURE_USER_SGPRS; ++index) {
        out[index] = 0ul;
    }
    /* RGB565 has no fourth component, and a W asking for one reads 0:
     * MODULATE under SRCALPHA would draw nothing. It takes the constant 1,
     * Cedar's fix (docs\decisions\2026-10-27-cedar-texture-pitch-and-565-
     * alpha.md). A signed texture names its channels in memory order. */
    /* BC decodes red into x (V9XSICP /ps11:6-8): unswizzled for a pixel
     * shader stage, x and z swapped for the fixed-function path's blue in
     * x. */
    if (V9X_VI_IMG_FORMAT_IS_BC(v9x_vi_3d_texture_format(draw))) {
        swizzle = draw->texture_rgba != 0ul ? VI_IMG_SWIZZLE_IDENTITY
                                            : VI_IMG_SWIZZLE_RGBA;
    } else if (v9x_vi_3d_texture_format(draw) == V9X_VI_IMG_FORMAT_16) {
        /* L16: luminance in all three colour channels, alpha one, which
         * reads the same in either channel order. */
        swizzle = VI_IMG_SWIZZLE_LUMINANCE;
    } else if (draw->texture_signed != 0ul) {
        swizzle = v9x_vi_3d_texture_format(draw) == V9X_VI_IMG_FORMAT_8_8
                      ? VI_IMG_SWIZZLE_8_8 : VI_IMG_SWIZZLE_IDENTITY;
    } else if (draw->texture_rgba != 0ul) {
        swizzle = v9x_vi_3d_texture_format(draw) == V9X_VI_IMG_FORMAT_5_6_5 ||
                  draw->texture_opaque != 0ul
                      ? VI_IMG_SWIZZLE_RGBA_OPAQUE : VI_IMG_SWIZZLE_RGBA;
    } else {
        swizzle = v9x_vi_3d_texture_format(draw) == V9X_VI_IMG_FORMAT_5_6_5 ||
                  draw->texture_opaque != 0ul
                      ? VI_IMG_SWIZZLE_OPAQUE : VI_IMG_SWIZZLE_IDENTITY;
    }
    out[0] = v9x_vi_address_256(draw->texture_low, draw->texture_high);
    out[1] = ((draw->texture_high >> 8) & 0xfful) |
             (v9x_vi_3d_texture_format(draw) << 20) |
             ((draw->texture_signed != 0ul ? VI_IMG_NUM_FORMAT_SNORM
                                           : VI_IMG_NUM_FORMAT_UNORM) << 26);
    out[2] = (draw->texture_width - 1ul) |
             ((draw->texture_height - 1ul) << 14);
    out[3] = swizzle |
             ((draw->texture_base_level & 0xful) << 12) |
             ((draw->texture_last_level & 0xful) << 16) |
             ((draw->texture_tile_mode_index & 0x1ful) << 20) |
             (draw->texture_last_level != 0ul && draw->texture_gfx9 == 0ul
                  ? VI_IMG_POW2_PAD : 0ul) |
             ((draw->texture_cube != 0ul
                   ? VI_IMG_TYPE_CUBE
                   : (draw->texture_volume != 0ul ? VI_IMG_TYPE_3D
                                                  : VI_IMG_TYPE_2D)) << 28);
    out[4] = (draw->texture_pitch - 1ul) << 13;
    if (draw->texture_volume != 0ul && draw->texture_depth != 0ul) {
        out[4] |= (draw->texture_depth - 1ul) & VI_IMG_DEPTH_MASK;
    }
    /* A cube's last array slice: VI's LAST_ARRAY, word 5's 25:13; GFX9's
     * DEPTH, word 4's 12:0, which there holds the last layer, its word 5
     * having ARRAY_PITCH and the metadata fields at 25:13 (Mesa
     * ac_descriptors.c, gfx9.json). */
    if (draw->texture_cube != 0ul && draw->texture_gfx9 != 0ul) {
        out[4] |= V9X_VI_CUBE_FACES - 1ul;
    } else if (draw->texture_cube != 0ul) {
        out[5] = (V9X_VI_CUBE_FACES - 1ul) << VI_IMG_LAST_ARRAY_SHIFT;
    }
    /* GFX9: MAX_MIP, word 5's 31:28 (gfx9.json), where VI has
     * LAST_ARRAY's neighbours; GFX9 has no POW2_PAD (above). And
     * BC_SWIZZLE, word 4's 31:29: GFX9 passes the border colour through
     * DST_SEL, which VI does not, so the selects that swap X and Z take
     * ZYXW to undo it for the border (Mesa ac_descriptors.c's
     * ac_border_color_swizzle; M-VEYK4N read the pixel shader path's
     * border red for blue without it, boot 222). */
    if (draw->texture_gfx9 != 0ul) {
        /* MAX_MIP is the chain as placed, which a DXT chain placed whole
         * holds more of than the draw samples (texture_max_mip). */
        out[5] |= ((draw->texture_max_mip != 0ul ? draw->texture_max_mip
                                                 : draw->texture_last_level) &
                   0xful)
                  << VI_IMG_MAX_MIP_SHIFT_GFX9;
        if (swizzle == VI_IMG_SWIZZLE_RGBA ||
            swizzle == VI_IMG_SWIZZLE_RGBA_OPAQUE) {
            out[4] |= VI_IMG_BC_SWIZZLE_ZYXW_GFX9;
        }
    }
    out[8] = v9x_vi_3d_sampler_word0(draw);
    /* MAX_LOD in u4.8 at 23:12: the last level; MIN_LOD 0. */
    out[9] = (draw->texture_last_level & 0xful) << 20;
    /* LOD_BIAS at 13:0, signed 5.8 (Mesa's sid.h SQ_IMG_SAMP_WORD2). */
    if (draw->texture_aniso != 0ul) {
        out[10] = draw->texture_bilinear != 0ul ? VI_SAMP_XY_ANISO_BILINEAR
                                                : VI_SAMP_XY_ANISO_POINT;
    } else {
        out[10] = draw->texture_bilinear != 0ul ? VI_SAMP_XY_BILINEAR : 0ul;
    }
    out[10] |= ((draw->texture_mip_filter & 3ul) << 26) |
               (draw->texture_lod_bias & 0x3ffful);
    out[11] = (draw->texture_border_ptr & VI_SAMP_BORDER_PTR_MASK) |
              ((draw->texture_border_type & 3ul) << VI_SAMP_BORDER_TYPE_SHIFT);
}

void v9x_vi_3d_texture_sharps(const struct v9x_vi_tl_draw *draw,
                              v9x_u32 out[V9X_VI_TEXTURE_SHARP_DWORDS])
{
    v9x_vi_3d_texture_descriptors(draw, out);
}

/* The VS reads through a V# (MUBUF): every GFX6 VS, and a GFX8 or GFX9
 * one the draw names (vertex_resource, vi_3d.h). Their V# words are SI's
 * where these draws set them: SQ_BUF_RSRC_WORD1's STRIDE 29:16 and
 * WORD3's DST_SEL, NUM_FORMAT and DATA_FORMAT in 18:0, in Mesa's
 * gfx8.json and gfx9.json alike. */
static int v9x_vi_3d_vertex_resource(const struct v9x_vi_pm4 *stream,
                                     const struct v9x_vi_tl_draw *draw)
{
    return stream->gfx6 || draw->vertex_resource != 0ul;
}

/* Whether count vertices (or indices) make whole primitives of prim: a
 * list (0, the triangle list) a multiple of 3, a line list of 2; a strip
 * or fan 3 or more, a line strip 2. */
static int v9x_vi_3d_count_ok(v9x_u32 prim, v9x_u32 count)
{
    switch (prim) {
    case 0ul:
        return (count % 3ul) == 0ul;
    case V9X_VI_PRIM_LINELIST:
        return count != 0ul && (count % 2ul) == 0ul;
    case V9X_VI_PRIM_LINESTRIP:
        return count >= 2ul;
    default:
        return count >= 3ul;
    }
}

v9x_status v9x_vi_3d_tl_draw(struct v9x_vi_pm4 *stream,
                             const struct v9x_vi_tl_draw *draw)
{
    v9x_u32 values[V9X_VI_TEXTURE_USER_SGPRS];
    v9x_u32 ps_sgprs;
    v9x_u32 vs_sgprs;
    v9x_u32 params;
    v9x_u32 depth_pitch;
    v9x_u32 depth_height;
    v9x_u32 format;
    int two_sided;
    v9x_u32 culled;
    v9x_u32 index;

    if (draw == 0) {
        return V9X_STATUS_INVALID_ARGUMENT;
    }
    depth_pitch = draw->depth_pitch != 0ul ? draw->depth_pitch
                                           : draw->pitch_pixels;
    depth_height = draw->depth_height != 0ul ? draw->depth_height
                                             : draw->height;
    format = v9x_vi_3d_texture_format(draw);
    if (stream == 0 ||
        !v9x_vi_3d_target_ok(draw->target_low, draw->pitch_pixels,
                             draw->height) ||
        ((draw->vs_low | draw->ps_low) & VI_SHADER_ALIGN) != 0ul ||
        ((draw->fence_low | draw->vertex_low) & 3ul) != 0ul ||
        draw->vertex_count == 0ul ||
        (draw->primitive != 0ul &&
         draw->primitive != V9X_VI_PRIM_TRISTRIP &&
         draw->primitive != V9X_VI_PRIM_TRIFAN &&
         draw->primitive != V9X_VI_PRIM_LINELIST &&
         draw->primitive != V9X_VI_PRIM_LINESTRIP) ||
        /* A list counts whole triangles (or lines); a strip or fan any 3
         * or more (a line strip 2). */
        !v9x_vi_3d_count_ok(draw->primitive,
                            draw->index_count != 0ul ? draw->index_count
                                                     : draw->vertex_count) ||
        (draw->index_count != 0ul &&
         (draw->index_low & (draw->index_32 != 0ul ? 3ul : 1ul)) != 0ul) ||
        (draw->depth_low & VI_SHADER_ALIGN) != 0ul ||
        draw->depth_func > V9X_VI_ZFUNC_ALWAYS ||
        (stream->gfx6 && draw->depth_low != 0ul && draw->depth_linear != 0ul) ||
        (draw->depth_low != 0ul &&
         (depth_pitch == 0ul || (depth_pitch % 8ul) != 0ul ||
          depth_height == 0ul || (depth_height % 8ul) != 0ul)) ||
        (draw->texture_low & VI_SHADER_ALIGN) != 0ul ||
        (draw->texture_low != 0ul &&
         (format != V9X_VI_IMG_FORMAT_8_8_8_8 &&
          format != V9X_VI_IMG_FORMAT_5_6_5 &&
          format != V9X_VI_IMG_FORMAT_1_5_5_5 &&
          format != V9X_VI_IMG_FORMAT_4_4_4_4 &&
          !V9X_VI_IMG_FORMAT_IS_BC(format) &&
          (format != V9X_VI_IMG_FORMAT_8_8 ||
           draw->texture_signed == 0ul) &&
          (format != V9X_VI_IMG_FORMAT_16 ||
           draw->texture_signed != 0ul))) ||
        (draw->texture_low != 0ul &&
         (draw->texture_width == 0ul ||
          draw->texture_width > VI_IMG_MAX_SIZE ||
          draw->texture_height == 0ul ||
          draw->texture_height > VI_IMG_MAX_SIZE ||
          /* GFX9's pitch field is addrlib's epitch (texture_gfx9): a
           * linear chain's rows, a 4096 x 4 chain's 17 fewer than its
           * width. */
          (draw->texture_pitch < draw->texture_width &&
           draw->texture_gfx9 == 0ul) ||
          draw->texture_pitch > VI_IMG_MAX_SIZE ||
          draw->texture_address > V9X_VI_TEX_ADDRESS_BORDER ||
          draw->texture_address_v > V9X_VI_TEX_ADDRESS_BORDER ||
          draw->texture_aniso > 4ul ||
          draw->texture_last_level > 15ul ||
          draw->texture_base_level > draw->texture_last_level ||
          draw->texture_mip_filter > V9X_VI_MIP_FILTER_LINEAR)) ||
        (draw->scissor_right != 0ul &&
         (draw->scissor_left >= draw->scissor_right ||
          draw->scissor_top >= draw->scissor_bottom ||
          draw->scissor_right > draw->pitch_pixels ||
          draw->scissor_bottom > draw->height)) ||
        draw->params > VI_MAX_PARAMS || draw->target_swap > 3ul ||
        (draw->vertex_stride != 0ul &&
         (!v9x_vi_3d_vertex_resource(stream, draw) ||
          (draw->vertex_stride & 3ul) != 0ul ||
          draw->vertex_stride > VI_GFX6_STRIDE_MAX)) ||
        ((draw->ps_table_low & 3ul) != 0ul) ||
        /* GFX9: depth in GC 9's DB layout (v9x_vi_3d_depth), SW_4KB_Z or
         * with depth_linear SW_MODE 0; stencil only as a D24S8's plane
         * over SW_4KB_Z (Phase 5b slice b of docs\plans\
         * ati-cezanne-gfx9-3d.md). A texture
         * only linear, one level unless its T# is in GFX9's layout
         * (texture_gfx9: addrlib's stacked linear chain), 2D; anisotropy
         * as VI's, GFX9's S# keeping its fields where VI has them
         * (gfx9.json SQ_IMG_SAMP_WORD0 and WORD2; Mesa builds both
         * alike). A border table as VI's: GFX9's TA_BC_BASE_ADDR is
         * the same context register (Linux gc_9_0_offset.h 0020h) with a
         * _HI (0021h) for bits 47:40, which our 40-bit addresses leave 0,
         * and S# word 3's BORDER_COLOR_PTR and _TYPE where VI has them
         * (Mesa gfx9.json). GFX9's T# keeps VI's fields where VI
         * has them (Mesa sid.h), word 3's 24:20 being SW_MODE, 0 for
         * linear, where VI has the tile index; mipmaps, cubes and
         * volumes lay out differently, so they take texture_gfx9's T#
         * (d3d_vi_map.c's GFX9 post-pass). DXT only in SW_4KB_S with that
         * T#, GFX9 sampling no linear BC (addrlib; gfx9_standard.h), and
         * no other tiling. */
        (stream->gfx9 &&
         ((draw->stencil_low != 0ul &&
           (draw->depth_linear != 0ul || draw->depth_32 == 0ul)) ||
          (draw->texture_low != 0ul &&
           ((V9X_VI_IMG_FORMAT_IS_BC(format)
                 ? (draw->texture_tile_mode_index != V9X_GFX9_SW_4KB_S ||
                    draw->texture_gfx9 == 0ul ||
                    draw->texture_max_mip > 15ul ||
                    draw->texture_max_mip < draw->texture_last_level)
                 : draw->texture_tile_mode_index != 0ul) ||
            (draw->texture_gfx9 == 0ul &&
             (draw->texture_last_level != 0ul ||
              draw->texture_cube != 0ul ||
              draw->texture_volume != 0ul)))))) ||
        (draw->vertex1_low != 0ul &&
         (!v9x_vi_3d_vertex_resource(stream, draw) ||
          (draw->vertex1_low & 3ul) != 0ul ||
          draw->vertex1_stride == 0ul || (draw->vertex1_stride & 3ul) != 0ul ||
          draw->vertex1_stride > VI_GFX6_STRIDE_MAX)) ||
        (draw->ps_table_low != 0ul && draw->texture_low != 0ul) ||
        draw->planes > VI_CLIP_PLANES) {
        return V9X_STATUS_INVALID_ARGUMENT;
    }
    params = draw->params != 0ul ? draw->params : VI_TL_PARAMS;

    if (draw->no_cache_sync == 0ul) {
        v9x_vi_3d_cache_sync(stream);
    }
    v9x_vi_3d_common_state(stream, draw->target_low, draw->target_high,
                           draw->pitch_pixels, draw->height, draw->format,
                           draw->tile_mode_index, params,
                           draw->target_mask_none != 0ul ? 0ul :
                           (draw->target_mask != 0ul ? draw->target_mask
                                                     : VI_CB_TARGET_MASK_RGBA),
                           draw->d3d_pixel_centres != 0ul ? VI_SU_VTX_CNTL_D3D
                                                          : VI_SU_VTX_CNTL,
                           draw->blend_control,
                           VI_DB_SHADER_EARLY_Z |
                           (draw->ps_kill != 0ul ? VI_DB_SHADER_KILL_ENABLE
                                                 : 0ul),
                           VI_COL_FORMAT_FP16_ABGR);
    /* Shader depth (vi_ps20.h's oDepth to MRTZ): DB_SHADER_CONTROL again
     * with Z_EXPORT_ENABLE and Z_ORDER LATE_Z (0), since a shader-written
     * depth cannot be tested before the shader runs; and
     * SPI_SHADER_Z_FORMAT 32_R, the depth alone in the export's first
     * channel. The common state's values otherwise. */
    if (draw->ps_z_export != 0ul) {
        v9x_vi_context1(stream, VI_DB_SHADER_CONTROL,
                        VI_DB_SHADER_Z_EXPORT_ENABLE |
                        (draw->ps_kill != 0ul ? VI_DB_SHADER_KILL_ENABLE
                                              : 0ul));
        v9x_vi_context1(stream, VI_SPI_SHADER_Z_FORMAT, VI_Z_FORMAT_32_R);
    }
    /* Pixel shader 3.0's vPos and vFace (vi_ps20.h): the SPI's position
     * and face inputs after PERSP_CENTER, the face as a whole word, and
     * the PA's front as Direct3D's. The common state's values otherwise. */
    if (draw->ps_position != 0ul || draw->ps_face != 0ul) {
        values[0] = VI_PS_INPUT_PERSP_CENTER |
                    (draw->ps_position != 0ul ? VI_PS_INPUT_POS_XY : 0ul) |
                    (draw->ps_face != 0ul ? VI_PS_INPUT_FRONT_FACE : 0ul);
        values[1] = values[0];
        v9x_vi_pm4_set_context(stream, VI_SPI_PS_INPUT_ENA, values, 2ul);
        if (draw->ps_face != 0ul) {
            v9x_vi_context1(stream, VI_SPI_BARYC_CNTL,
                            VI_BARYC_FRONT_FACE_ALL_BITS);
        }
    }
    for (index = 0ul; index < draw->flat_params; ++index) {
        v9x_vi_context1(stream, VI_SPI_PS_INPUT_CNTL_0 + index,
                        index | VI_PS_INPUT_FLAT);
    }
    if (draw->flat_params != 0ul) {
        /* The enable is left on after: only these inputs have the bit,
         * and the common state writes them without it. The last flat
         * parameter again, smooth, as one input more. */
        v9x_vi_context1(stream, VI_SPI_INTERP_CONTROL_0, VI_INTERP_FLAT_ENA);
        v9x_vi_context1(stream, VI_SPI_PS_IN_CONTROL, params + 1ul);
        v9x_vi_context1(stream, VI_SPI_PS_INPUT_CNTL_0 + params,
                        draw->flat_params - 1ul);
    }
    /* The polygon offset (Direct3D's depth bias), front and back alike;
     * CLAMP 0, no clamp. PA_SU_SC_MODE_CNTL again with its enables and
     * vFace's front, the common state's 0 otherwise. */
    if (draw->poly_offset != 0ul) {
        values[0] = draw->poly_db_bits & 0xfful;
        values[1] = 0ul;
        values[2] = draw->poly_scale;
        values[3] = draw->poly_units;
        values[4] = draw->poly_scale;
        values[5] = draw->poly_units;
        v9x_vi_pm4_set_context(stream, VI_PA_SU_POLY_OFFSET_DB_FMT_CNTL,
                               values, 6ul);
    }
    /* Two-sided stencil needs the PA to tell front from back as Direct3D
     * does, clockwise front (slice 5f4), as vFace does. */
    two_sided = draw->stencil_low != 0ul && draw->stencil_enable != 0ul &&
                draw->stencil_two_sided != 0ul;
    /* Culling on the GPU (step 5): the facing as vFace's, clockwise front,
     * so D3DCULL_CW drops the fronts and D3DCULL_CCW the backs. */
    culled = draw->cull == V9X_VI_CULL_CW ? VI_SC_MODE_CULL_FRONT
             : draw->cull == V9X_VI_CULL_CCW ? VI_SC_MODE_CULL_BACK
             : 0ul;
    if (draw->ps_face != 0ul || draw->poly_offset != 0ul || two_sided ||
        culled != 0ul) {
        v9x_vi_context1(stream, VI_PA_SU_SC_MODE_CNTL,
                        (draw->ps_face != 0ul || two_sided || culled != 0ul
                             ? VI_SC_MODE_FACE_CW : 0ul) |
                        (draw->poly_offset != 0ul ? VI_SC_MODE_POLY_OFFSET
                                                  : 0ul) |
                        culled);
    }
    /* A clip-space position: the PA divides by W, and clips z when asked.
     * The common state's screen-space VTE and no clipping otherwise. */
    if (draw->clip_space != 0ul && draw->viewport != 0ul) {
        /* Direct3D clip coordinates: the viewport's scale and offset, the
         * guard band its offsets leave inside the coordinate limit (x and
         * y clipped only past it), whatever lies wholly outside the
         * viewport dropped (DISC_ADJ 1), the viewport scissored, and
         * depth held to MinZ and MaxZ. */
        v9x_vi_context1(stream, VI_PA_CL_VTE_CNTL, VI_VTE_VIEWPORT);
        v9x_vi_pm4_set_context(stream, VI_PA_CL_VPORT_XSCALE, draw->vport,
                               6ul);
        values[0] = v9x_vi_3d_guard_band(draw->vport[2], draw->vport[3]);
        values[1] = VI_FLOAT_ONE;
        values[2] = v9x_vi_3d_guard_band(draw->vport[0], draw->vport[1]);
        values[3] = VI_FLOAT_ONE;
        v9x_vi_pm4_set_context(stream, VI_PA_CL_GB_VERT_CLIP_ADJ, values,
                               4ul);
        if (draw->planes != 0ul) {
            v9x_vi_pm4_set_context(stream, VI_PA_CL_UCP_0_X, draw->plane[0],
                                   draw->planes * 4ul);
            v9x_vi_context1(stream, VI_PA_CL_CLIP_CNTL,
                            VI_CLIP_CNTL_DX_Z |
                            (draw->z_clip != 0ul ? 0ul : VI_CLIP_CNTL_NO_Z) |
                            ((1ul << draw->planes) - 1ul));
        } else {
            v9x_vi_context1(stream, VI_PA_CL_CLIP_CNTL,
                            draw->z_clip != 0ul ? VI_CLIP_CNTL_DX_Z
                                                : VI_CLIP_CNTL_DISABLED);
        }
        values[0] = VI_WINDOW_OFFSET_DISABLE | draw->vport_rect[0] |
                    (draw->vport_rect[1] << 16);
        values[1] = draw->vport_rect[2] | (draw->vport_rect[3] << 16);
        v9x_vi_pm4_set_context(stream, VI_PA_SC_VPORT_SCISSOR_0_TL, values,
                               2ul);
        /* Left on after: every other draw's common state makes that
         * rectangle the whole target. */
        v9x_vi_context1(stream, VI_PA_SC_MODE_CNTL_0,
                        VI_SC_MODE_VPORT_SCISSOR);
        v9x_vi_pm4_set_context(stream, VI_PA_SC_VPORT_ZMIN_0, draw->vport_z,
                               2ul);
    } else if (draw->clip_space != 0ul) {
        v9x_vi_context1(stream, VI_PA_CL_VTE_CNTL, VI_VTE_CLIP_SPACE);
        if (draw->z_clip != 0ul) {
            values[0] = VI_GB_ADJ_8192;
            values[1] = VI_GB_ADJ_8192;
            values[2] = VI_GB_ADJ_8192;
            values[3] = VI_GB_ADJ_8192;
            v9x_vi_pm4_set_context(stream, VI_PA_CL_GB_VERT_CLIP_ADJ,
                                   values, 4ul);
            v9x_vi_context1(stream, VI_PA_CL_CLIP_CNTL, VI_CLIP_CNTL_DX_Z);
        }
    }
    /* The border colour table, only for a draw with a REGISTER border;
     * every other draw leaves it as it was, unread. */
    if (draw->border_low != 0ul) {
        v9x_vi_context1(stream, VI_TA_BC_BASE_ADDR,
                        v9x_vi_address_256(draw->border_low,
                                           draw->shader_high));
    }
    /* The blend factor's constant colour, only when the draw states one;
     * every other draw leaves the registers as they were, unread. */
    if (draw->blend_constant != 0ul) {
        values[0] = draw->blend_red;
        values[1] = draw->blend_green;
        values[2] = draw->blend_blue;
        values[3] = draw->blend_alpha;
        v9x_vi_pm4_set_context(stream, VI_CB_BLEND_RED, values, 4ul);
    }
    /* A component swap: CB_COLOR0_INFO again with it, the common state's
     * value otherwise. */
    if (draw->target_swap != 0ul) {
        v9x_vi_context1(stream, VI_CB_COLOR0_BASE + 4ul,
                        ((draw->format & 0x1ful) << 2) |
                        (draw->blend_control != 0ul ? VI_CB_INFO_BLEND_CLAMP
                                                    : 0ul) |
                        (draw->target_swap << VI_CB_INFO_COMP_SWAP_SHIFT));
    }
    /* A scissor narrower than the target: the generic one again, after
     * the common state's, which holds. */
    if (draw->scissor_right != 0ul) {
        v9x_vi_scissor_rect(stream, draw->scissor_left, draw->scissor_top,
                            draw->scissor_right, draw->scissor_bottom);
    }
    if (draw->depth_low != 0ul) {
        v9x_vi_3d_depth(stream, draw->depth_low, draw->depth_high,
                        depth_pitch, depth_height, draw->depth_func,
                        draw->depth_write, draw->depth_linear,
                        draw->depth_32, draw->stencil_low,
                        v9x_vi_3d_stencil_control(draw));
        if (draw->stencil_low != 0ul && draw->stencil_enable != 0ul) {
            v9x_vi_3d_stencil(stream, draw);
        }
    }

    /* The VS's two user SGPRs are the vertex buffer's address; the PS has
     * the texture's descriptors or nothing (vi_shader.h). GFX6 has no
     * FLAT: its TL VS (si_shader.h) loads through MUBUF, so its four user
     * SGPRs are a V# over the vertices. A GFX9 draw with vertex_resource
     * runs si_shader.h's GFX9 MUBUF programs over the same V#. The fetch
     * VS (vi_vsfetch.h) loads its V#s from a table instead: two user
     * SGPRs, its address. */
    if (draw->vs_table_low != 0ul) {
        /* A translated vertex shader (vi_vs.h) takes its constant block's
         * address too: four user SGPRs. */
        vs_sgprs = draw->vs_consts_low != 0ul ? 4ul : 2ul;
        v9x_vi_3d_program_sgprs(stream, VI_SPI_SHADER_PGM_RSRC3_VS, 1,
                                draw->vs_low, draw->shader_high,
                                draw->vs_vgprs, vs_sgprs, draw->vs_sgprs);
        values[0] = draw->vs_table_low;
        values[1] = draw->vertex_high;
        values[2] = draw->vs_consts_low;
        values[3] = draw->vertex_high;
        v9x_vi_pm4_set_sh(stream, VI_SPI_SHADER_USER_DATA_VS, values,
                          vs_sgprs);
    } else if (v9x_vi_3d_vertex_resource(stream, draw)) {
        vs_sgprs = draw->vertex1_low != 0ul ? 8ul : 4ul;
        v9x_vi_3d_program(stream, VI_SPI_SHADER_PGM_RSRC3_VS, 1, draw->vs_low,
                          draw->shader_high,
                          draw->vs_vgprs != 0ul ? draw->vs_vgprs
                                                : V9X_VI_TL_VS_VGPRS,
                          vs_sgprs);
        values[0] = draw->vertex_low;
        values[1] = draw->vertex_high & VI_GFX6_RESOURCE_HIGH_MASK;
        values[2] = draw->vertex_count * V9X_VI_TL_VERTEX_BYTES;
        values[3] = VI_GFX6_TL_RESOURCE_WORD3;
        /* A strided V# for an IDXEN VS (si_shader.h's wide VS): STRIDE at
         * word 1 29:16, NUM_RECORDS then in vertices on GFX6, 7 and 9.
         * GFX8's VMEM loads count it in bytes unless SWIZZLE_ENABLE is
         * set, whatever the STRIDE (radeonsi si_make_buffer_descriptor);
         * in vertices, every record but the first read 0 there (V9XD32
         * T12 on the t630, 2026-12-19). */
        if (draw->vertex_stride != 0ul) {
            values[1] |= draw->vertex_stride << 16;
            values[2] = draw->vertex_count;
            if (!stream->gfx6 && !stream->gfx7 && !stream->gfx9) {
                values[2] *= draw->vertex_stride;
            }
        }
        /* The second stream's V#, strided, its records counted as the
         * first's. */
        values[4] = draw->vertex1_low;
        values[5] = (draw->vertex1_high & VI_GFX6_RESOURCE_HIGH_MASK) |
                    (draw->vertex1_stride << 16);
        values[6] = draw->vertex_count;
        if (!stream->gfx6 && !stream->gfx7 && !stream->gfx9) {
            values[6] *= draw->vertex1_stride;
        }
        values[7] = VI_GFX6_TL_RESOURCE_WORD3;
        v9x_vi_pm4_set_sh(stream, VI_SPI_SHADER_USER_DATA_VS, values,
                          vs_sgprs);
    } else {
        v9x_vi_3d_program(stream, VI_SPI_SHADER_PGM_RSRC3_VS, 1, draw->vs_low,
                          draw->shader_high, V9X_VI_TL_VS_VGPRS, 2ul);
        values[0] = draw->vertex_low;
        values[1] = draw->vertex_high;
        v9x_vi_pm4_set_sh(stream, VI_SPI_SHADER_USER_DATA_VS, values, 2ul);
    }
    ps_sgprs = draw->texture_low != 0ul ? V9X_VI_TEXTURE_USER_SGPRS : 0ul;
    if (draw->ps_table_low != 0ul) {
        ps_sgprs = VI_PS_TABLE_USER_SGPRS;
    }
    v9x_vi_3d_program_sgprs(stream, VI_SPI_SHADER_PGM_RSRC3_PS, 0,
                            draw->ps_low, draw->shader_high,
                            draw->ps_vgprs != 0ul ? draw->ps_vgprs
                                                  : VI_SMALL_VGPRS,
                            ps_sgprs, draw->ps_sgprs);
    /* A pixel shader 1.x program's table (vi_ps11.h): its address. */
    if (draw->ps_table_low != 0ul) {
        values[0] = draw->ps_table_low;
        values[1] = draw->ps_table_high;
        v9x_vi_pm4_set_sh(stream, VI_SPI_SHADER_USER_DATA_PS, values,
                          VI_PS_TABLE_USER_SGPRS);
    } else if (ps_sgprs != 0ul) {
        v9x_vi_3d_texture_descriptors(draw, values);
        v9x_vi_pm4_set_sh(stream, VI_SPI_SHADER_USER_DATA_PS, values,
                          ps_sgprs);
    }

    /* Lines one pixel wide: PA_SU_LINE_CNTL's WIDTH is half the width in
     * 12.4 fixed point (Mesa sid.h R_028A08, radeonsi
     * si_pack_float_12p4(line_width / 2)). */
    if (draw->primitive == V9X_VI_PRIM_LINELIST ||
        draw->primitive == V9X_VI_PRIM_LINESTRIP) {
        v9x_vi_context1(stream, VI_PA_SU_LINE_CNTL, VI_LINE_WIDTH_1PX);
    }
    v9x_vi_3d_draw_and_fence(stream,
                             draw->primitive != 0ul ? draw->primitive
                                                    : VI_DI_PT_TRILIST,
                             draw->vertex_count,
                             draw->index_low, draw->index_high,
                             draw->index_count,
                             draw->index_32 != 0ul ? VI_INDEX_TYPE_32
                                                   : VI_INDEX_TYPE_16,
                             draw->no_fence == 0ul,
                             draw->fence_low, draw->fence_high,
                             draw->fence_value);
    return stream->overflow == 0ul ? V9X_STATUS_OK : V9X_STATUS_INVALID_ARGUMENT;
}
