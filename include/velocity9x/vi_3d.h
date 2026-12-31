/*
 * AMD Carrizo (GFX8) PM4 streams for the graphics CP: the start preamble
 * with the full clear state, and a solid rectangle through the 3D engine.
 *
 * Pure policy, no I/O. Packets are Linux amdgpu vid.h's PACKET3 (type 31:30,
 * count 29:16, opcode 15:8); register offsets gfx_8_0_d.h dword indices;
 * the sequences gfx_v8_0.c's cp_gfx_start and ring_emit_fence_gfx
 * (build\external\carrizo\). Nothing here has drawn on the chip until a
 * record says so.
 */
#ifndef VELOCITY9X_VI_3D_H
#define VELOCITY9X_VI_3D_H

#include "velocity9x/status.h"

#define V9X_VI_PACKET3(op, n) \
    ((3ul << 30) | (((v9x_u32)(n) & 0x3ffful) << 16) | \
     (((v9x_u32)(op) & 0xfful) << 8))
#define V9X_VI_P3_NOP               0x10ul
#define V9X_VI_P3_SET_BASE          0x11ul
#define V9X_VI_P3_CLEAR_STATE       0x12ul
#define V9X_VI_P3_CONTEXT_CONTROL   0x28ul
#define V9X_VI_P3_DRAW_INDEX_AUTO   0x2dul
#define V9X_VI_P3_NUM_INSTANCES     0x2ful
#define V9X_VI_P3_WAIT_REG_MEM      0x3cul
#define V9X_VI_P3_SURFACE_SYNC      0x43ul
#define V9X_VI_P3_DRAW_INDEX_2      0x27ul
#define V9X_VI_P3_INDEX_TYPE        0x2aul
#define V9X_VI_P3_EVENT_WRITE_EOP   0x47ul
#define V9X_VI_P3_PREAMBLE_CNTL     0x4aul
#define V9X_VI_P3_SET_CONTEXT_REG   0x69ul
#define V9X_VI_P3_SET_SH_REG        0x76ul
#define V9X_VI_P3_SET_UCONFIG_REG   0x79ul
#define V9X_VI_CONTEXT_REG_START    0xa000ul
#define V9X_VI_SH_REG_START         0x2c00ul
/* GFX6's SET_CONFIG_REG (sid.h): opcode 68h, config space from 2000h. */
#define V9X_VI_P3_SET_CONFIG_REG    0x68ul
#define V9X_VI_CONFIG_REG_START     0x2000ul
#define V9X_VI_UCONFIG_REG_START    0xc000ul

/* v4.9's gfx ring NOP, PACKET3(NOP, 3FFFh): one dword. */
#define V9X_VI_RING_NOP             V9X_VI_PACKET3(V9X_VI_P3_NOP, 0x3ffful)
#define V9X_VI_RING_ALIGN_DWORDS    16ul
/* GFX6's ring NOP: a type-2 packet, which radeon's si.c pads the gfx ring
 * with (RADEON_CP_PACKET2). PACKET3(NOP, 3FFFh) is CI's and VI's one-dword
 * NOP; on SI it would read as a NOP with a 16K-dword body. */
#define V9X_VI_RING_NOP_GFX6        0x80000000ul

/* gfx_v8_0_get_csb_size for vi_cs_data, plus cp_gfx_start's CE partitions:
 * the start stream's length. */
#define V9X_VI_START_DWORDS         (2ul + 3ul + 7ul * 2ul + 885ul + 4ul + \
                                     2ul + 2ul + 4ul)

/*
 * gfx6 non-zero builds Southern Islands (Oland) streams with the same
 * builders. Every context register the builders write has the same index
 * on GFX6 (gfx_6_0_d.h); what differs is switched on this flag:
 * - no SPI_SHADER_PGM_RSRC3_* or SPI_SHADER_LATE_ALLOC_VS, so a stage's
 *   SH run starts at its PGM_LO;
 * - VGT_PRIMITIVE_TYPE is a config register (2256h), set by
 *   SET_CONFIG_REG, which GFX6 has in place of SET_UCONFIG_REG;
 * - SURFACE_SYNC has no TC write-back bit, and EVENT_WRITE_EOP's event
 *   dword carries only the event and its index (gfx_v6_0_ring_emit_fence);
 * - padding is type-2 NOPs (V9X_VI_RING_NOP_GFX6);
 * - the TL VS takes a V# (si_shader.h), depth is tile-index only.
 * v9x_vi_pm4_init clears it; a caller sets it after init.
 */
struct v9x_vi_pm4 {
    v9x_u32 *dwords;
    v9x_u32 count;
    v9x_u32 capacity;
    v9x_u32 overflow;
    v9x_u32 gfx6;
    /* Non-zero: GFX9 (the Cezanne's GC 9.3) where its packets and colour
     * block differ (docs\plans\ati-cezanne-gfx9-3d.md); solid rectangles
     * only so far. Set by the caller after v9x_vi_pm4_init. */
    v9x_u32 gfx9;
    /* Non-zero: GFX7 (Mullins). Its packets and registers are GFX8's; a
     * strided V#'s NUM_RECORDS counts vertices, as GFX6's does, not bytes
     * (radeonsi si_make_buffer_descriptor), and its cache actions have no
     * L2 write-back. Set as gfx9 is. */
    v9x_u32 gfx7;
    /* Non-null: a SET_CONTEXT_REG or SET_SH_REG that would write only
     * what the shadow says the registers hold is not put, and the shadow
     * learns every one that is. The caller sees that the stream reaches
     * the GPU, or forgets the shadow. Null after v9x_vi_pm4_init. */
    struct v9x_vi_pm4_shadow *shadow;
};

void v9x_vi_pm4_init(struct v9x_vi_pm4 *stream, v9x_u32 *dwords,
                     v9x_u32 capacity);
void v9x_vi_pm4_put(struct v9x_vi_pm4 *stream, v9x_u32 value);
/* One SET_*_REG run of count registers starting at a dword index. */
void v9x_vi_pm4_set_context(struct v9x_vi_pm4 *stream, v9x_u32 reg,
                            const v9x_u32 *values, v9x_u32 count);
void v9x_vi_pm4_set_sh(struct v9x_vi_pm4 *stream, v9x_u32 reg,
                       const v9x_u32 *values, v9x_u32 count);
void v9x_vi_pm4_set_uconfig(struct v9x_vi_pm4 *stream, v9x_u32 reg,
                            v9x_u32 value);
/* SET_CONFIG_REG (GFX6), reg a dword index from 2000h. */
void v9x_vi_pm4_set_config(struct v9x_vi_pm4 *stream, v9x_u32 reg,
                           v9x_u32 value);
/* NOPs to the ring's 16-dword boundary. */
void v9x_vi_pm4_pad(struct v9x_vi_pm4 *stream);

/*
 * What the GPU's context and SH registers hold after the batches put so
 * far: a value per register, known when its stamp is the shadow's epoch.
 * v9x_vi_pm4_shadow_forget makes every register unknown (a new epoch);
 * a shadow of zeros is a forgotten one.
 */
#define V9X_VI_PM4_SHADOW_REGS 1024ul

struct v9x_vi_pm4_shadow {
    v9x_u32 epoch;
    v9x_u32 context_stamp[V9X_VI_PM4_SHADOW_REGS];
    v9x_u32 context_value[V9X_VI_PM4_SHADOW_REGS];
    v9x_u32 sh_stamp[V9X_VI_PM4_SHADOW_REGS];
    v9x_u32 sh_value[V9X_VI_PM4_SHADOW_REGS];
};

void v9x_vi_pm4_shadow_forget(struct v9x_vi_pm4_shadow *shadow);

/* cp_gfx_start's stream: the clear-state preamble with vi_cs_data and
 * Carrizo's PA_SC_RASTER_CONFIG, CLEAR_STATE, and the CE partitions. */
void v9x_vi_3d_start(struct v9x_vi_pm4 *stream);

/*
 * A solid rectangle into a linear colour buffer, then an end-of-pipe
 * event that flushes the colour caches and writes fence_value to the
 * fence once the draw is done. Addresses are 40-bit GPU addresses as
 * bits 39:32 (high) and 31:0 (low); shaders and the target 256-byte
 * aligned. The colour is four floats' bits, R, G, B, A.
 */
struct v9x_vi_solid_rect {
    v9x_u32 target_low;
    v9x_u32 target_high;
    v9x_u32 pitch_pixels;       /* a multiple of 8 */
    v9x_u32 height;
    v9x_u32 format;             /* V9X_VI_CB_FORMAT_* */
    v9x_u32 tile_mode_index;    /* GB_TILE_MODE index: 8 is linear-aligned */
    v9x_u32 vs_low;
    v9x_u32 ps_low;
    v9x_u32 shader_high;
    v9x_u32 left;
    v9x_u32 top;
    v9x_u32 right;
    v9x_u32 bottom;
    v9x_u32 color[4];
    v9x_u32 fence_low;
    v9x_u32 fence_high;
    v9x_u32 fence_value;
    /* For the probe shaders (vi_shader.h): each stage's marker address,
     * dword-aligned, as its user SGPRs s4 and s5. 0 for the solid ones. */
    v9x_u32 probe_vs_low;
    v9x_u32 probe_ps_low;
    v9x_u32 probe_high;
};

/* gfx_8_0_enum.h ColorFormat. */
#define V9X_VI_CB_FORMAT_8_8_8_8    0x0aul
#define V9X_VI_CB_FORMAT_5_6_5      0x10ul
#define V9X_VI_TILE_LINEAR_ALIGNED  8ul

/* V9X_STATUS_OK with the packets appended; INVALID_ARGUMENT for a rectangle
 * outside the target, a pitch not a multiple of 8, or an unaligned
 * address. */
v9x_status v9x_vi_3d_solid_rect(struct v9x_vi_pm4 *stream,
                                const struct v9x_vi_solid_rect *rect);

/*
 * A triangle list of Direct3D TL vertices (vi_shader.h's TL VS, 32 bytes
 * each) from a buffer at vertex_low/high, Gouraud-shaded by the PS at
 * ps_low: the same target, screen-space and depth-off state as the
 * rectangle, the cache sync first and the fence last.
 */
struct v9x_vi_tl_draw {
    v9x_u32 target_low;
    v9x_u32 target_high;
    v9x_u32 pitch_pixels;       /* a multiple of 8 */
    v9x_u32 height;
    v9x_u32 format;             /* V9X_VI_CB_FORMAT_* */
    v9x_u32 tile_mode_index;
    v9x_u32 vs_low;
    v9x_u32 ps_low;
    v9x_u32 shader_high;
    v9x_u32 vertex_low;         /* dword-aligned */
    v9x_u32 vertex_high;
    v9x_u32 vertex_count;       /* a multiple of 3 */
    v9x_u32 fence_low;
    v9x_u32 fence_high;
    v9x_u32 fence_value;
    /* A Z16 depth buffer the target's size in tile mode
     * V9X_VI_TILE_DEPTH_1D, 256-byte aligned; 0 for none. */
    v9x_u32 depth_low;
    v9x_u32 depth_high;
    v9x_u32 depth_func;         /* V9X_VI_ZFUNC_* */
    v9x_u32 depth_write;        /* nonzero to write */
    /* An A8R8G8B8 texture, 256-byte aligned, for vi_shader.h's textured
     * pixel shaders: its T# and a clamping S# become the PS's twelve user
     * SGPRs. 0 for none, and the PS then has no user SGPRs. */
    v9x_u32 texture_low;
    v9x_u32 texture_high;
    v9x_u32 texture_width;      /* 1..16384 */
    v9x_u32 texture_height;     /* 1..16384 */
    v9x_u32 texture_pitch;      /* texels, at least the width */
    v9x_u32 texture_tile_mode_index;
    v9x_u32 texture_bilinear;   /* nonzero for bilinear, else point */
    v9x_u32 ps_vgprs;           /* the PS's VGPRs; 0 for eight */
    /* APPENDED for the HAL (d3d_vi_map.c); zero keeps the probes'
     * meaning. */
    v9x_u32 texture_format;     /* V9X_VI_IMG_FORMAT_*; 0 for 8_8_8_8 */
    v9x_u32 target_mask;        /* CB_TARGET_MASK RGBA bits; 0 for all */
    v9x_u32 d3d_pixel_centres;  /* nonzero: centres on whole coordinates */
    v9x_u32 depth_pitch;        /* pixels, a multiple of 8; 0: the target's */
    v9x_u32 depth_height;       /* rows, a multiple of 8; 0: the target's */
    v9x_u32 texture_address;    /* V9X_VI_TEX_ADDRESS_*, both axes */
    v9x_u32 blend_control;      /* CB_BLEND0_CONTROL; 0 is no blending */
    v9x_u32 ps_kill;            /* nonzero: the PS kills (KILL_ENABLE) */
    /* Nonzero: the PS exports depth to MRTZ, channel 0 (vi_ps20.h's
     * oDepth): Z_EXPORT_ENABLE and SPI_SHADER_32_R, late Z. */
    v9x_u32 ps_z_export;
    v9x_u32 target_mask_none;   /* nonzero: no colour channel written */
    /* A mip chain: levels base..last of the texture (0..15, 0 and 0 for
     * one level), and the filter between them, V9X_VI_MIP_FILTER_*. */
    v9x_u32 texture_base_level;
    v9x_u32 texture_last_level;
    v9x_u32 texture_mip_filter;
    /* Nonzero: the texel's W is the constant 1, for a format whose fourth
     * byte is not alpha (XRGB8888). */
    v9x_u32 texture_opaque;
    /* Nonzero: the depth buffer linear-aligned through tile index
     * V9X_VI_TILE_DEPTH_LINEAR, rows of the depth pitch; GB_TILE_MODE7
     * must hold V9X_VI_TILE_MODE_LINEAR_ALIGNED. */
    v9x_u32 depth_linear;
    /* A scissor inside the target, right and bottom exclusive; right 0
     * for the whole target. */
    v9x_u32 scissor_left;
    v9x_u32 scissor_top;
    v9x_u32 scissor_right;
    v9x_u32 scissor_bottom;
    /* APPENDED for pixel shader 1.x (docs\plans\ati-gcn-ps11.md); zero
     * keeps the meaning above. */
    v9x_u32 params;             /* VS parameters / PS inputs; 0 for 3 */
    v9x_u32 vertex_stride;      /* GFX6 only: a strided V# (bytes) for */
                                /* an IDXEN VS, si_shader.h's wide VS  */
    v9x_u32 vs_vgprs;           /* 0 for V9X_VI_TL_VS_VGPRS            */
    v9x_u32 ps_table_low;       /* the PS's two user SGPRs: a vi_ps11.h */
    v9x_u32 ps_table_high;      /* table's address; not with a texture  */
    v9x_u32 ps_sgprs;           /* the PS's SGPRs; 0 for 24             */
    v9x_u32 target_swap;        /* CB_COLOR0_INFO COMP_SWAP: 0 STD,     */
                                /* 1 ALT (BGRA), 2 STD_REV (B5G6R5)     */
    /* GFX6 only: a second vertex stream, si_shader.h's TL2 VS's, of
     * vertex_count records of vertex1_stride bytes, its V# in VS user
     * SGPRs 4-7; 0 for none. */
    v9x_u32 vertex1_low;
    v9x_u32 vertex1_high;
    v9x_u32 vertex1_stride;
    /* Nonzero: the T# (v9x_vi_3d_texture_sharps) reads red into x, for a
     * pixel shader whose channels have names; 0 keeps memory order. */
    v9x_u32 texture_rgba;
    /* APPENDED for step 6 of docs\plans\ati-gcn-ps11.md; zero keeps the
     * meaning above. Nonzero texture_cube: a cube, its faces where
     * v9x_vi_3d_cube_layout puts them (T# TYPE CUBE, arrays 0-5).
     * Nonzero texture_signed: the texels are signed (NUM_FORMAT SNORM)
     * and read in memory order whatever texture_rgba says, X Y Z W, or
     * X Y 0 1 for 8_8, Direct3D's U V W Q. */
    v9x_u32 texture_cube;
    v9x_u32 texture_signed;
    /* APPENDED for batch cost (docs\decisions\2026-11-18-gcn-batch-cost.md);
     * zero keeps the meaning above. Nonzero no_cache_sync: no leading
     * SURFACE_SYNC, for a caller that has rewritten no memory a shader
     * reads since the last one. Nonzero no_fence: no end-of-pipe event,
     * fence_* unused, for a caller that fences a group of draws once with
     * v9x_vi_3d_fence. */
    v9x_u32 no_cache_sync;
    v9x_u32 no_fence;
    /* Nonzero index_count: a DRAW_INDEX_2 of index_count 16-bit indices
     * (a multiple of 3) at index_low/high, 2-byte aligned, into
     * vertex_count vertices, which is then the pool's size and need not
     * be a multiple of 3. The VS reads each vertex by VertexID, which an
     * indexed draw sets to the index. */
    v9x_u32 index_low;
    v9x_u32 index_high;
    v9x_u32 index_count;
    /* APPENDED for Z24 (docs\decisions\2026-11-20-gcn-z24-depth.md); zero
     * keeps the meaning above. Nonzero depth_32: the depth buffer is Z_24
     * in 32-bit cells, depth in the low 24 bits, in the same tiles as a
     * Z16 (v9x_vi_z32_detile_band), its pitch and height still in
     * pixels. */
    v9x_u32 depth_32;
    /* APPENDED for pixel shader 3.0's vPos and vFace (slice 5c of
     * docs\plans\directx9c-shader-model-3.md); zero keeps the meaning
     * above. Nonzero ps_position: the PS takes POS_X_FLOAT and
     * POS_Y_FLOAT after PERSP_CENTER. Nonzero ps_face: then FRONT_FACE,
     * all bits, nonzero for Direct3D's front face (vi_ps20.h's info). */
    v9x_u32 ps_position;
    v9x_u32 ps_face;
    /* APPENDED for slice 5f1's blend factor; zero keeps the meaning
     * above. Nonzero blend_constant: CB_BLEND_RED..ALPHA take the four
     * float bits, the channels as the PS exports them. */
    v9x_u32 blend_constant;
    v9x_u32 blend_red;
    v9x_u32 blend_green;
    v9x_u32 blend_blue;
    v9x_u32 blend_alpha;
    /* APPENDED for slice 5f2; zero keeps the meaning above. Nonzero
     * poly_offset: PA_SU_POLY_OFFSET_DB_FMT_CNTL takes poly_db_bits (the
     * depth format's bit count, negated, in a byte), FRONT and BACK
     * _SCALE poly_scale and _OFFSET poly_units (float bits, radeonsi's
     * units), and PA_SU_SC_MODE_CNTL both enables. texture_lod_bias: the
     * S#'s LOD_BIAS, signed 5.8 in 14 bits. */
    v9x_u32 poly_offset;
    v9x_u32 poly_db_bits;
    v9x_u32 poly_scale;
    v9x_u32 poly_units;
    v9x_u32 texture_lod_bias;
    /* APPENDED for slice 5f3; zero keeps the meaning above.
     * texture_address_v_set nonzero: CLAMP_Y takes texture_address_v,
     * CLAMP_X and Z texture_address. texture_aniso: MAX_ANISO_RATIO, 0
     * for 1x to 4 for 16x. texture_border_type and _ptr: the S#'s border
     * (V9X_VI_BORDER_*); texture_border_color the D3DCOLOR a REGISTER
     * entry is to hold, which the caller writes into its table - the
     * builder does not read it. border_low: the table's GPU low half
     * (high is shader_high), 256-aligned, for TA_BC_BASE_ADDR; 0 for
     * none. */
    v9x_u32 texture_address_v_set;
    v9x_u32 texture_address_v;
    v9x_u32 texture_aniso;
    v9x_u32 texture_border_type;
    v9x_u32 texture_border_ptr;
    v9x_u32 texture_border_color;
    v9x_u32 border_low;
    /* APPENDED for slice 5f4; zero keeps the meaning above. stencil_low:
     * the 8-bit stencil plane's GPU low half (high is depth_high),
     * 256-aligned, in the depth's tile mode and size, for a depth buffer
     * that has one; 0 for none. With it, stencil_enable turns the test
     * on: functions V9X_VI_ZFUNC_* (reference against the buffer), ops
     * V9X_VI_STENCIL_*, the reference and masks bytes. stencil_two_sided
     * nonzero: the bf_ fields for back faces (counter-clockwise), the
     * front clockwise. */
    v9x_u32 stencil_low;
    v9x_u32 stencil_enable;
    v9x_u32 stencil_func;
    v9x_u32 stencil_fail;
    v9x_u32 stencil_zfail;
    v9x_u32 stencil_pass;
    v9x_u32 stencil_ref;
    v9x_u32 stencil_mask;
    v9x_u32 stencil_write_mask;
    v9x_u32 stencil_two_sided;
    v9x_u32 stencil_bf_func;
    v9x_u32 stencil_bf_fail;
    v9x_u32 stencil_bf_zfail;
    v9x_u32 stencil_bf_pass;
    /* APPENDED for slice 5f5; zero keeps the meaning above. Nonzero
     * texture_volume: a volume of texture_depth slices at level 0, laid
     * out as v9x_vi_3d_volume_layout puts it (T# TYPE 3D, DEPTH). */
    v9x_u32 texture_volume;
    v9x_u32 texture_depth;
    /* APPENDED for the Cezanne; zero keeps the meaning above. Nonzero:
     * the T# in GFX9's layout (Mesa ac_descriptors.c, gfx9.json): no
     * POW2_PAD, which GFX9's word 3 does not have, and MAX_MIP, word 5's
     * 31:28, the last level. A linear chain's texture_pitch is then its
     * rows, not its pitch (addrlib's epitchIsHeight; d3d_vi_map.c's GFX9
     * post-pass sets both). Under stream->gfx9 a chain is refused
     * without it. */
    v9x_u32 texture_gfx9;
    /* APPENDED for the Cezanne; zero keeps the meaning above. Nonzero
     * under stream->gfx9, or on GFX8 (the Carrizo): the VS reads through
     * a V# in its four user SGPRs (eight with vertex1_low), si_shader.h's
     * _gfx9 MUBUF programs, whose words are GCN 3's too, as every GFX6 VS
     * does, so vertex_stride and vertex1_* apply. Zero keeps the FLAT TL
     * VS and its two-SGPR address. */
    v9x_u32 vertex_resource;
    /* APPENDED for the Cezanne's DXT; zero keeps the meaning above. With
     * texture_gfx9, the T#'s MAX_MIP when the chain as placed holds more
     * levels than the draw samples: a GFX9 tiled chain's layout depends
     * on its level count (addrlib's GetMipChainInfo), and d3d_vi.c
     * places DXT as its whole chain. Zero: texture_last_level. A BC
     * texture under stream->gfx9 is taken only in SW_4KB_S
     * (texture_tile_mode_index V9X_GFX9_SW_4KB_S, gfx9_standard.h). */
    v9x_u32 texture_max_mip;
    /* APPENDED for step 3 of docs\plans\ati-gcn-hardware-vertex-
     * processing.md; zero keeps the meaning above. Nonzero: the VS is the
     * fetch VS (vi_vsfetch.h). Its two user SGPRs are this V# table's
     * address (vertex_high its high half), and vs_sgprs its SGPR count
     * for RSRC1. vertex_resource, vertex_stride and vertex1_* are not
     * read; vertex_count is the auto-indexed count, or the records an
     * indexed draw may name. */
    v9x_u32 vs_table_low;
    v9x_u32 vs_sgprs;
    /* APPENDED: 0 for a triangle list as above; V9X_VI_PRIM_TRISTRIP or
     * V9X_VI_PRIM_TRIFAN draws the vertices (or indices) as one, the VGT
     * making the triangles as Direct3D does. Then the count need not be a
     * multiple of three, only 3 or more. */
    v9x_u32 primitive;
    /* APPENDED: nonzero, the VS exports clip-space positions (x, y and z
     * times W, then W; vi_vsfetch.h), which the PA divides by W itself
     * (PA_CL_VTE_CNTL VTX_W0_FMT). z_clip then clips z to [0, W] as
     * Direct3D does, x and y only past the guard band the caps publish. */
    v9x_u32 clip_space;
    v9x_u32 z_clip;
    /* APPENDED (step 5 of docs\plans\ati-gcn-hardware-vertex-
     * processing.md): with clip_space, nonzero viewport says the VS's
     * positions are Direct3D clip coordinates, not pixels times W. The PA
     * then scales and offsets by vport (float bits, PA_CL_VPORT_XSCALE,
     * XOFFSET, YSCALE, YOFFSET, ZSCALE, ZOFFSET; v9x_vi_3d_viewport makes
     * them), clips x and y at the guard band they leave inside the
     * coordinate limit and drops what is wholly outside the viewport,
     * scissors to vport_rect (left, top, right, bottom, pixels), and holds
     * depth to vport_z (MinZ, MaxZ bits). cull is Direct3D's CULLMODE (1
     * none, 2 CW, 3 CCW), the PA's facing taken as Direct3D's, clockwise
     * front. */
    v9x_u32 viewport;
    v9x_u32 vport[6];
    v9x_u32 vport_rect[4];
    v9x_u32 vport_z[2];
    v9x_u32 cull;
    /* APPENDED: with vs_table_low, nonzero for a translated vertex shader
     * (vi_vs.h): its constant block's address, user SGPRs 2:3 (the high
     * half vertex_high's). */
    v9x_u32 vs_consts_low;
    /* APPENDED: nonzero with index_count, the indices are 32-bit
     * (INDEX_TYPE 1), index_low 4-byte aligned: a resident index buffer
     * read in place (docs\plans\ati-gcn-resident-vertex-buffers.md). */
    v9x_u32 index_32;
    /* APPENDED: nonzero, PS inputs 0 to flat_params - 1 take the first
     * vertex's value (SPI_PS_INPUT_CNTL_n FLAT_SHADE; the first, as
     * PA_SU_SC_MODE_CNTL PROVOKING_VTX_LAST stays clear): Direct3D's flat
     * shading, for a VS on the chip, whose colours the core never sees.
     * PS input number params, one more, then reads the last of them
     * interpolated still. Below 32 params. */
    v9x_u32 flat_params;
    /* APPENDED: with viewport, how many user clip planes, 6 at most, and
     * each as float bits in clip space. The PA cuts what gives less than 0
     * against one, z_clip or not. */
    v9x_u32 planes;
    v9x_u32 plane[6][4];
};

/* tl_draw's cull, Direct3D's D3DCULL values. */
#define V9X_VI_CULL_NONE 1ul
#define V9X_VI_CULL_CW   2ul
#define V9X_VI_CULL_CCW  3ul

/*
 * Direct3D 9's viewport transform as the PA's six viewport registers'
 * float bits into vport: x' = X + (1 + x) W / 2, y' = Y + (1 - y) H / 2,
 * z' = MinZ + z (MaxZ - MinZ) (the viewport transform in the DirectX 9
 * documentation's "Viewports and Clipping"). x, y, width and height in
 * pixels; min_z and max_z as Direct3D gives them.
 */
void v9x_vi_3d_viewport(float x, float y, float width, float height,
                        float min_z, float max_z, v9x_u32 vport[6]);

/* tl_draw's primitive (Mesa sid.h V_008958_DI_PT_*). Lines are one pixel
 * wide, Direct3D 9's only width (PA_SU_LINE_CNTL set for them). */
#define V9X_VI_PRIM_LINELIST  0x02ul
#define V9X_VI_PRIM_LINESTRIP 0x03ul
#define V9X_VI_PRIM_TRILIST  0x04ul
#define V9X_VI_PRIM_TRIFAN   0x05ul
#define V9X_VI_PRIM_TRISTRIP 0x06ul

/*
 * A fence on its own: what a TL draw ends with (on GFX6 the shader-cache
 * SURFACE_SYNC, then on every chip the end-of-pipe event that flushes and
 * invalidates the colour, depth and texture caches and writes fence_value
 * to fence_low/high once everything before it is done).
 */
v9x_status v9x_vi_3d_fence(struct v9x_vi_pm4 *stream, v9x_u32 fence_low,
                           v9x_u32 fence_high, v9x_u32 fence_value);
/*
 * The ring held until fence_low/high holds fence_value or a later one. The
 * fence is written end of pipe, and what follows it in the ring does not
 * wait for that: a batch that samples what the fence flushes needs this
 * between the two.
 */
v9x_status v9x_vi_3d_fence_wait(struct v9x_vi_pm4 *stream, v9x_u32 fence_low,
                                v9x_u32 fence_high, v9x_u32 fence_value);
#define V9X_VI_TEXTURE_SHARP_DWORDS 12ul
/*
 * The T# (eight dwords) and S# (four) draw's texture_* fields describe,
 * as the TL draw puts them in the PS's user SGPRs: for a table a PS loads
 * instead (vi_shader.h's two-unit PS). A design change of 2026-11-17:
 * the HAL needs both units' descriptors in memory.
 */
void v9x_vi_3d_texture_sharps(const struct v9x_vi_tl_draw *draw,
                              v9x_u32 out[V9X_VI_TEXTURE_SHARP_DWORDS]);
#define V9X_VI_CB_SWAP_STD          0ul
#define V9X_VI_CB_SWAP_ALT          1ul
#define V9X_VI_CB_SWAP_STD_REV      2ul

/* The S#'s MIP_FILTER (SQ_TEX_MIP_FILTER_*). */
#define V9X_VI_MIP_FILTER_NONE      0ul
#define V9X_VI_MIP_FILTER_POINT     1ul
#define V9X_VI_MIP_FILTER_LINEAR    2ul

/*
 * Where a linear-aligned chain's levels sit, as the sampler reads them:
 * each level's rows a multiple of 64 bytes and widened 64 bytes at a time
 * until the level is a whole number of 256-byte blocks, the levels end to
 * end from offset 0. Measured on M-XP7053 (V9XCZ3D /mip:0-6, boot 27): a
 * 64x16 A8R8G8B8 chain at 0, 4096, 5120, 5376, 5632, 5888, 6144, rows of
 * 256, 128, 64 and 128 bytes (docs/decisions/
 * 2026-10-28-carrizo-d3d-blend-and-shader-fixed-function.md). Power-of-two
 * sides only: POW2_PAD's padding of other sizes was not measured. Per
 * level, offsets[] in bytes and pitches[] in texels; nonzero on success.
 */
/* 13: a 4096 side's chain to 1 x 1 (slice 5f3b; it was 12, 2048's). */
#define V9X_VI_MIP_LEVELS_MAX       13ul
int v9x_vi_3d_mip_layout(v9x_u32 bytes_per_texel, v9x_u32 width,
                         v9x_u32 height, v9x_u32 levels, v9x_u32 *offsets,
                         v9x_u32 *pitches, v9x_u32 *total_bytes);

/*
 * A linear-aligned cube of side x side and `levels` levels, as an array of
 * six slices: each level as v9x_vi_3d_mip_layout lays it (its pitch, and
 * its rows widened to whole 256-byte blocks), and level by level, all six
 * faces of a level before the next level, face f of level n at
 * offsets[n] + f * slices[n], each level taking v9x_vi_3d_cube_slots
 * slots. That is the order radeon's linear surface code gives an array
 * (each level holds every slice); on the Oland every face of every level
 * of an 8x8 four-level cube was read back (V9XSICP CubeMap, 2026-12-09). Per
 * level: offsets[] and slices[] in bytes, pitches[] in texels; nonzero
 * on success.
 */
#define V9X_VI_CUBE_FACES 6ul

/*
 * Where block (bx, by) of a BC1-3 (DXT) texture sits as the Oland's sampler
 * reads it through tile index V9X_VI_TILE_BC (1D tiled thin, THIN micro
 * tiling): the image cut into micro tiles of 8 x 8 blocks, tiles row by row
 * at pitch_blocks / 8 to a row, the blocks of a tile in Morton order (x0 y0
 * x1 y1 x2 y2), block_bytes (8 for BC1, 16 for BC2/3) each. Measured with
 * V9XSICP BcMap on W9QI0DAD (docs\decisions\2026-11-17-oland-bc-1d-tiled.md);
 * linear-aligned BC does not sample by addrlib's rule there. pitch_blocks
 * is a multiple of 8.
 */
#define V9X_VI_BC_TILE_BLOCKS 8ul
#define V9X_VI_TILE_BC        13ul
v9x_u32 v9x_vi_3d_bc_block_offset(v9x_u32 block_bytes, v9x_u32 pitch_blocks,
                                  v9x_u32 bx, v9x_u32 by);

/*
 * A rectangle of across x down BC blocks handed over as rows (from, a row
 * of blocks every from_pitch bytes) written into a level held in those
 * tiles at tiled, its top-left block at (bx, by), each block where
 * v9x_vi_3d_bc_block_offset puts it. For DirectX 9's TEXBLT, which hands a
 * managed texture's blocks over as rows (3DMark03 on the R7 250). The
 * caller clips the rectangle to the level.
 */
void v9x_vi_3d_bc_write_blocks(v9x_u8 *tiled, v9x_u32 block_bytes,
                               v9x_u32 pitch_blocks, v9x_u32 bx, v9x_u32 by,
                               const v9x_u8 *from, v9x_u32 from_pitch,
                               v9x_u32 across, v9x_u32 down);

/*
 * A BC chain's levels in those tiles, as the sampler reads them (V9XSICP
 * BcMap /bclN on a 64x64 BC1: levels at 0, 2048, 2560, 3072, 3584, 4096,
 * 4608): each level's pitch and rows of blocks rounded up to whole tiles,
 * so a level smaller than a tile still takes one, the levels end to end
 * from offset 0. Per level, offsets[] and sizes[] in bytes and pitches[]
 * in blocks; nonzero on success. Power-of-two sides only, as the rest of
 * the chain code; the measured chain was square.
 */
int v9x_vi_3d_bc_layout(v9x_u32 block_bytes, v9x_u32 width, v9x_u32 height,
                        v9x_u32 levels, v9x_u32 *offsets, v9x_u32 *sizes,
                        v9x_u32 *pitches, v9x_u32 *total_bytes);

/* The T# data formats for DXT1, DXT3 and DXT5 (gfx6.json's
 * IMG_DATA_FORMAT_BC1-3). Decoded red in x, so a pixel shader stage reads
 * them unswizzled and the fixed-function path swaps x and z. */
#define V9X_VI_IMG_FORMAT_BC1       0x23ul
#define V9X_VI_IMG_FORMAT_BC2       0x24ul
#define V9X_VI_IMG_FORMAT_BC3       0x25ul
#define V9X_VI_IMG_FORMAT_IS_BC(f) \
    ((f) >= V9X_VI_IMG_FORMAT_BC1 && (f) <= V9X_VI_IMG_FORMAT_BC3)
/*
 * A linear-aligned volume of width x height x depth and `levels` levels
 * (slice 5f5): each level's rows as v9x_vi_3d_mip_layout lays them
 * (whole 64 bytes, widened until a slice is whole 256-byte blocks), its
 * depth halved down the chain to 1, every slice of a level before the
 * next level, slice s of level n at offsets[n] + s * slices[n]. The
 * cube's order with the depth for the six faces; on the Oland as V9XD9's
 * Volume9 measured it. Power-of-two sides only, levels as many as the
 * largest side allows. Per level: offsets[] and slices[] in bytes,
 * pitches[] in texels; nonzero on success.
 */
int v9x_vi_3d_volume_layout(v9x_u32 bytes_per_texel, v9x_u32 width,
                            v9x_u32 height, v9x_u32 depth, v9x_u32 levels,
                            v9x_u32 *offsets, v9x_u32 *slices,
                            v9x_u32 *pitches, v9x_u32 *total_bytes);
int v9x_vi_3d_cube_layout(v9x_u32 bytes_per_texel, v9x_u32 side,
                          v9x_u32 levels, v9x_u32 *offsets, v9x_u32 *slices,
                          v9x_u32 *pitches, v9x_u32 *total_bytes);

/*
 * How many face slots each level of a cube of `levels` levels takes: 8
 * when it has more than one, 6 for one. The T# sets POW2_PAD once a
 * texture has levels (v9x_vi_3d_texture_descriptors), and that pads the
 * array of six faces to eight: V9XSICP CubeMap on the R7 250 read an 8x8
 * four-level cube's levels 1-3 at 4096, 6144 and 8192 bytes, not the 3072,
 * 4608 and 6144 six slots give (docs\issues\2026-12-08-r7-250-3dmark03-
 * gt1-garbled-textures.md). Faces within a level stay one slice apart.
 * Measured for A8R8G8B8; a DXT cube's 1D-thin levels are given the same
 * rule, unmeasured.
 */
v9x_u32 v9x_vi_3d_cube_slots(v9x_u32 levels);

/*
 * The Z16 buffer in tile mode V9X_VI_TILE_DEPTH_1D, as the DB writes it,
 * measured on M-XP7053 (V9XCZ3D /ztile, boot 35, every one of 1,024
 * samples, docs/decisions/2026-10-29-carrizo-ddp-zero-rows.md): 8x8 tiles
 * of 64 samples, left to right across the pitch and then down, and inside
 * a tile the sample index's bits x0 y0 x1 y1 x2 y2 from the low end.
 * A band of eight rows takes the same bytes either way, so a band at a
 * time converts between the two. pitch_pixels is a multiple of 8; each
 * function writes the whole band of pitch_pixels x 8 samples to out.
 */
#define V9X_VI_Z16_TILE_ROWS 8ul
v9x_u32 v9x_vi_z16_tile_sample(v9x_u32 x, v9x_u32 y);
void v9x_vi_z16_detile_band(const v9x_u16 *tiled, v9x_u16 *linear,
                            v9x_u32 pitch_pixels);
void v9x_vi_z16_retile_band(const v9x_u16 *linear, v9x_u16 *tiled,
                            v9x_u32 pitch_pixels);
/*
 * The same band of 32-bit cells (Z_24). The DB's depth sample order does
 * not change with the element size (AMD addrlib's ADDR_DEPTH_SAMPLE_ORDER:
 * x0 y0 x1 y1 x2 y2 at every bpp), so a cell sits at the Z16 sample index
 * and a tile is 256 bytes. Not measured against the DB's own writes yet.
 */
void v9x_vi_z32_detile_band(const v9x_u32 *tiled, v9x_u32 *linear,
                            v9x_u32 pitch_pixels);
void v9x_vi_z32_retile_band(const v9x_u32 *linear, v9x_u32 *tiled,
                            v9x_u32 pitch_pixels);

/* CB_BLEND0_CONTROL's factors (Mesa's sid.h V_028780_BLEND_*), and
 * v9x_vi_3d_blend's word: the colour and alpha alike, DST_PLUS_SRC,
 * ENABLE. */
#define V9X_VI_BLEND_ZERO                 0x00ul
#define V9X_VI_BLEND_ONE                  0x01ul
#define V9X_VI_BLEND_SRC_COLOR            0x02ul
#define V9X_VI_BLEND_ONE_MINUS_SRC_COLOR  0x03ul
#define V9X_VI_BLEND_SRC_ALPHA            0x04ul
#define V9X_VI_BLEND_ONE_MINUS_SRC_ALPHA  0x05ul
#define V9X_VI_BLEND_DST_ALPHA            0x06ul
#define V9X_VI_BLEND_ONE_MINUS_DST_ALPHA  0x07ul
#define V9X_VI_BLEND_DST_COLOR            0x08ul
#define V9X_VI_BLEND_ONE_MINUS_DST_COLOR  0x09ul
#define V9X_VI_BLEND_SRC_ALPHA_SATURATE   0x0aul
#define V9X_VI_BLEND_CONSTANT_COLOR       0x0dul
#define V9X_VI_BLEND_ONE_MINUS_CONSTANT_COLOR 0x0eul
v9x_u32 v9x_vi_3d_blend(v9x_u32 source, v9x_u32 destination);
/* COLOR_COMB_FCN (7:5) and ALPHA_COMB_FCN (23:21) alike, ORed into
 * v9x_vi_3d_blend's word, whose functions are DST_PLUS_SRC (0) (Mesa's
 * sid.h V_028780_COMB_*). */
#define V9X_VI_BLEND_FCN_SRC_MINUS_DST    1ul
#define V9X_VI_BLEND_FCN_MIN              2ul
#define V9X_VI_BLEND_FCN_MAX              3ul
#define V9X_VI_BLEND_FCN_DST_MINUS_SRC    4ul
#define V9X_VI_BLEND_COMB(fcn) \
    ((((fcn) & 7ul) << 5) | (((fcn) & 7ul) << 21))

/* The S#'s CLAMP_X/Y/Z: clamp to the last texel (the default), wrap or
 * mirror (SQ_TEX_CLAMP_LAST_TEXEL 2, SQ_TEX_WRAP 0, SQ_TEX_MIRROR 1). */
#define V9X_VI_TEX_ADDRESS_CLAMP    0ul
#define V9X_VI_TEX_ADDRESS_WRAP     1ul
#define V9X_VI_TEX_ADDRESS_MIRROR   2ul
/* Slice 5f3: SQ_TEX_MIRROR_ONCE_LAST_TEXEL (3) and SQ_TEX_CLAMP_BORDER
 * (6), the border's colour by the S#'s BORDER_COLOR_TYPE. */
#define V9X_VI_TEX_ADDRESS_MIRROR_ONCE 3ul
#define V9X_VI_TEX_ADDRESS_BORDER   4ul
/* SQ_IMG_SAMP_WORD3 BORDER_COLOR_TYPE (Mesa's sid.h): the three presets,
 * or REGISTER, entry BORDER_COLOR_PTR of the table at TA_BC_BASE_ADDR
 * (16 bytes, four floats, an entry). */
#define V9X_VI_BORDER_TRANS_BLACK   0ul
#define V9X_VI_BORDER_OPAQUE_BLACK  1ul
#define V9X_VI_BORDER_OPAQUE_WHITE  2ul
#define V9X_VI_BORDER_REGISTER      3ul
#define V9X_VI_BORDER_ENTRY_BYTES   16ul

/* The T# data formats the builder describes (Mesa's sid.h
 * IMG_DATA_FORMAT_*), each sampled with its components in memory order:
 * A8R8G8B8's B, G, R, A and RGB565's B, G, R as X, Y, Z (W reads 1). */
#define V9X_VI_IMG_FORMAT_8_8_8_8   0x0aul
#define V9X_VI_IMG_FORMAT_5_6_5     0x10ul
/* ARGB1555 and ARGB4444 the same way: Mesa takes B5G5R5A1 and B4G4R4A4
 * with x the low field, so X, Y, Z, W are B, G, R, A in memory order. */
#define V9X_VI_IMG_FORMAT_1_5_5_5   0x11ul
#define V9X_VI_IMG_FORMAT_4_4_4_4   0x13ul
/* Two bytes, for V8U8 (signed only, texture_signed): X the low byte. */
#define V9X_VI_IMG_FORMAT_8_8       0x03ul
/* One 16-bit channel, for L16 (unsigned): sampled as luminance, X in X,
 * Y and Z and W one (Mesa's sid.h IMG_DATA_FORMAT_16). */
#define V9X_VI_IMG_FORMAT_16        0x02ul

/* DB_DEPTH_CONTROL ZFUNC, gfx_8_0_enum.h's FRAG_*: Direct3D's D3DCMPFUNC
 * less one. */
#define V9X_VI_ZFUNC_NEVER      0ul
#define V9X_VI_ZFUNC_LESS       1ul
#define V9X_VI_ZFUNC_EQUAL      2ul
#define V9X_VI_ZFUNC_LEQUAL     3ul
#define V9X_VI_ZFUNC_GREATER    4ul
#define V9X_VI_ZFUNC_NOTEQUAL   5ul
#define V9X_VI_ZFUNC_GEQUAL     6ul
#define V9X_VI_ZFUNC_ALWAYS     7ul
/* DB_STENCIL_CONTROL's ops (Mesa's sid.h V_02842C_STENCIL_*), those
 * Direct3D's eight map to: REPLACE_TEST writes the reference, ADD/SUB
 * add or take STENCILOPVAL (1) clamped or wrapped. */
#define V9X_VI_STENCIL_KEEP         0ul
#define V9X_VI_STENCIL_ZERO         1ul
#define V9X_VI_STENCIL_REPLACE_TEST 3ul
#define V9X_VI_STENCIL_ADD_CLAMP    5ul
#define V9X_VI_STENCIL_SUB_CLAMP    6ul
#define V9X_VI_STENCIL_INVERT       7ul
#define V9X_VI_STENCIL_ADD_WRAP     8ul
#define V9X_VI_STENCIL_SUB_WRAP     9ul
/* Carrizo's GB_TILE_MODE5 (Linux's table): ARRAY_1D_TILED_THIN1, P2,
 * depth micro-tiling, tile split 5. Each 8x8 tile is contiguous, the
 * tiles in rows. */
#define V9X_VI_TILE_DEPTH_1D    5ul
/* DB_Z_INFO's TILE_MODE_INDEX is three bits, and Linux's Carrizo table
 * holds no linear mode in 0-7; it leaves 7 unwritten. 7 written as
 * ARRAY_LINEAR_ALIGNED, P2 (GB_TILE_MODE8's value) names a linear
 * depth buffer. */
#define V9X_VI_TILE_DEPTH_LINEAR        7ul
#define V9X_VI_TILE_MODE_LINEAR_ALIGNED 0x00000004ul

/* V9X_STATUS_OK with the packets appended; INVALID_ARGUMENT for a bad
 * target, an unaligned address, a vertex count not whole triangles or a
 * depth function past ALWAYS. */
v9x_status v9x_vi_3d_tl_draw(struct v9x_vi_pm4 *stream,
                             const struct v9x_vi_tl_draw *draw);

#endif
