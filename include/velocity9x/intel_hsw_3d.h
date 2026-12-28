/*
 * Haswell (Gen7.5) command and state encoding for the render engine.
 *
 * Phase F groundwork of docs\plans\intel-haswell-direct3d.md. Pure
 * encoding, no I/O: command packets built into a caller's dword buffer,
 * state structures built into caller dwords, and a checker that walks a
 * finished batch and refuses anything it does not recognise - the role
 * i9xx_3d_decode.c plays for Gen3.
 *
 * Sources: HSW PRM Vol 2b (command headers and fields), Vol 2d
 * (structures), Vol 2a (enumerations; read in `pdftotext -raw` mode,
 * because the layout mode misaligns their columns). Every opcode,
 * sub-opcode and length in the command table was read from Vol 2b.
 *
 * What is NOT here yet: field-level builders for 3DSTATE_CLIP, SF, SBE, WM
 * and PS. They have fixed lengths in the table and can be emitted raw with
 * v9x_intel_hsw_3d_emit; their fields are Phase D's first task. Submitted
 * to hardware on the i5-4570: the MI and blit builders (Phases B1, B2) and
 * the initialising batch with MI_BATCH_BUFFER_START (Phase C,
 * docs\decisions\2026-10-17-haswell-phase-c-render-ring-init.md). No
 * primitive has been drawn.
 */
#ifndef VELOCITY9X_INTEL_HSW_3D_H
#define VELOCITY9X_INTEL_HSW_3D_H

#include "velocity9x/status.h"
#include "velocity9x/types.h"

struct v9x_hsw_batch {
    v9x_u32 *dw;
    v9x_u32 capacity;
    v9x_u32 used;
    v9x_u16 overflow;
    /* Ivy Bridge: PIPE_CONTROLs since the last with CS stall
     * (WaCsStallAtEveryFourthPipecontrol). */
    v9x_u16 pc_since_cs_stall;
};

/*
 * The chip the 3D builders target. Haswell (Gen7.5) is the default and what
 * every host test of a Haswell word assumes. Ivy Bridge (Gen7) changes:
 *   - RENDER_SURFACE_STATE DW7: no shader channel selects (Gen7.5 only),
 *     so 0;
 *   - 3DSTATE_PS DW4: Maximum Number of Threads at 31:24 (31:23 on
 *     Gen7.5) and no Sample Mask field (Mesa genxml gen7.xml, gen75.xml);
 *   - the IVB-only PIPE_CONTROLs i965 and crocus emit, quoting the IVB
 *     PRM: a CS stall with a post-sync write and a zero-vertex point list
 *     after PIPELINE_SELECT(3D); a CS stall after the push constant
 *     allocation; a depth stall with a post-sync write before
 *     3DSTATE_URB_VS and 3DSTATE_VS; and a CS stall on every fourth
 *     PIPE_CONTROL.
 * The post-sync writes go to workaround_address, a GGTT dword nothing else
 * uses (V9X_INTEL_HSW_STATUS_IVB_WA in the status page).
 *
 * Set once by the HAL from the engine's identity bit; the value is a
 * property of the machine, so V9XHAL's shared statics hold it safely.
 */
#define V9X_HSW_3D_CHIP_HASWELL   ((v9x_u8)0u)
#define V9X_HSW_3D_CHIP_IVYBRIDGE ((v9x_u8)1u)
v9x_status v9x_intel_hsw_3d_set_chip(v9x_u8 chip,
                                     v9x_u32 workaround_address);

/*
 * Ivy Bridge GT1 (HD 2500, 0x0152): one subslice of six EUs, so 36 VS and
 * 48 PS threads where GT2 has 128 and 172 (Mesa intel_device_info.c,
 * ivb_gt1 and ivb_gt2). With gt1 non-zero, on Ivy Bridge, 3DSTATE_VS DW5
 * asks for 36 threads in Gen7's field, 31:25 (gen7.xml: bits 185-191),
 * and 3DSTATE_PS DW4 for 48 at 31:24. On Haswell GT1 (0x0A0E, one subslice
 * of ten EUs) 3DSTATE_VS DW5 asks for 70 threads, the PRM's limit for it
 * (Vol 2b, "DevHSW:GT1"; GT2's is 280); the PS's 64 are inside its 102.
 * Every other word is unchanged, GT2's included. Set by the HAL beside the
 * chip, from the engine's PCI id.
 */
void v9x_intel_hsw_3d_set_gt1(int gt1);

/* Commands the builders and the checker know, by index into the table in
 * hsw_3d.c. */
#define V9X_HSW_CMD_PIPELINE_SELECT        ((v9x_u16)0u)
#define V9X_HSW_CMD_STATE_BASE_ADDRESS     ((v9x_u16)1u)
#define V9X_HSW_CMD_STATE_SIP              ((v9x_u16)2u)
#define V9X_HSW_CMD_PUSH_CONSTANT_ALLOC_VS ((v9x_u16)3u)
#define V9X_HSW_CMD_PUSH_CONSTANT_ALLOC_HS ((v9x_u16)4u)
#define V9X_HSW_CMD_PUSH_CONSTANT_ALLOC_DS ((v9x_u16)5u)
#define V9X_HSW_CMD_PUSH_CONSTANT_ALLOC_GS ((v9x_u16)6u)
#define V9X_HSW_CMD_PUSH_CONSTANT_ALLOC_PS ((v9x_u16)7u)
#define V9X_HSW_CMD_URB_VS                 ((v9x_u16)8u)
#define V9X_HSW_CMD_URB_HS                 ((v9x_u16)9u)
#define V9X_HSW_CMD_URB_DS                 ((v9x_u16)10u)
#define V9X_HSW_CMD_URB_GS                 ((v9x_u16)11u)
#define V9X_HSW_CMD_VS                     ((v9x_u16)12u)
#define V9X_HSW_CMD_HS                     ((v9x_u16)13u)
#define V9X_HSW_CMD_TE                     ((v9x_u16)14u)
#define V9X_HSW_CMD_DS                     ((v9x_u16)15u)
#define V9X_HSW_CMD_GS                     ((v9x_u16)16u)
#define V9X_HSW_CMD_STREAMOUT              ((v9x_u16)17u)
#define V9X_HSW_CMD_CLIP                   ((v9x_u16)18u)
#define V9X_HSW_CMD_SF                     ((v9x_u16)19u)
#define V9X_HSW_CMD_SBE                    ((v9x_u16)20u)
#define V9X_HSW_CMD_WM                     ((v9x_u16)21u)
#define V9X_HSW_CMD_PS                     ((v9x_u16)22u)
#define V9X_HSW_CMD_VERTEX_BUFFERS         ((v9x_u16)23u)
#define V9X_HSW_CMD_VERTEX_ELEMENTS        ((v9x_u16)24u)
#define V9X_HSW_CMD_3DPRIMITIVE            ((v9x_u16)25u)
#define V9X_HSW_CMD_PIPE_CONTROL           ((v9x_u16)26u)
#define V9X_HSW_CMD_DRAWING_RECTANGLE      ((v9x_u16)27u)
#define V9X_HSW_CMD_VIEWPORT_PTRS_CC       ((v9x_u16)28u)
#define V9X_HSW_CMD_VIEWPORT_PTRS_SF_CLIP  ((v9x_u16)29u)
#define V9X_HSW_CMD_SCISSOR_PTRS           ((v9x_u16)30u)
#define V9X_HSW_CMD_BLEND_PTRS             ((v9x_u16)31u)
#define V9X_HSW_CMD_DEPTH_STENCIL_PTRS     ((v9x_u16)32u)
#define V9X_HSW_CMD_CC_PTRS                ((v9x_u16)33u)
#define V9X_HSW_CMD_BINDING_TABLE_PTRS_PS  ((v9x_u16)34u)
#define V9X_HSW_CMD_SAMPLER_PTRS_PS        ((v9x_u16)35u)
#define V9X_HSW_CMD_DEPTH_BUFFER           ((v9x_u16)36u)
#define V9X_HSW_CMD_MULTISAMPLE            ((v9x_u16)37u)
#define V9X_HSW_CMD_SAMPLE_MASK            ((v9x_u16)38u)
#define V9X_HSW_CMD_CONSTANT_PS            ((v9x_u16)39u)
#define V9X_HSW_CMD_HIER_DEPTH_BUFFER      ((v9x_u16)40u)
#define V9X_HSW_CMD_STENCIL_BUFFER         ((v9x_u16)41u)
#define V9X_HSW_CMD_CLEAR_PARAMS           ((v9x_u16)42u)
#define V9X_HSW_CMD_INDEX_BUFFER           ((v9x_u16)43u)
/* Hardware T&L, step 3 (docs\plans\hardware-tnl.md). */
#define V9X_HSW_CMD_CONSTANT_VS            ((v9x_u16)44u)
/* A vertex kernel's pulled constants (2026-12-22). */
#define V9X_HSW_CMD_BINDING_TABLE_PTRS_VS  ((v9x_u16)45u)
#define V9X_HSW_CMD_COUNT                  ((v9x_u16)46u)

/* 3DPRIMITIVE topologies, Vol 2a "3DPRIM_*". */
#define V9X_HSW_PRIM_POINTLIST ((v9x_u8)0x01u)
#define V9X_HSW_PRIM_LINELIST  ((v9x_u8)0x02u)
#define V9X_HSW_PRIM_LINESTRIP ((v9x_u8)0x03u)
#define V9X_HSW_PRIM_TRILIST   ((v9x_u8)0x04u)
#define V9X_HSW_PRIM_TRISTRIP  ((v9x_u8)0x05u)
#define V9X_HSW_PRIM_TRIFAN    ((v9x_u8)0x06u)
#define V9X_HSW_PRIM_RECTLIST  ((v9x_u8)0x0fu)

/* PIPE_CONTROL DW1, Vol 2b. */
#define V9X_HSW_PC_DEPTH_CACHE_FLUSH ((v9x_u32)0x00000001ul)
#define V9X_HSW_PC_STALL_AT_SCOREBOARD ((v9x_u32)0x00000002ul)
#define V9X_HSW_PC_STATE_CACHE_INVALIDATE ((v9x_u32)0x00000004ul)
#define V9X_HSW_PC_CONST_CACHE_INVALIDATE ((v9x_u32)0x00000008ul)
#define V9X_HSW_PC_VF_CACHE_INVALIDATE ((v9x_u32)0x00000010ul)
#define V9X_HSW_PC_DC_FLUSH          ((v9x_u32)0x00000020ul)
#define V9X_HSW_PC_TEXTURE_CACHE_INVALIDATE ((v9x_u32)0x00000400ul)
#define V9X_HSW_PC_INSTRUCTION_CACHE_INVALIDATE ((v9x_u32)0x00000800ul)
#define V9X_HSW_PC_RT_CACHE_FLUSH    ((v9x_u32)0x00001000ul)
#define V9X_HSW_PC_DEPTH_STALL       ((v9x_u32)0x00002000ul)
#define V9X_HSW_PC_WRITE_IMMEDIATE   ((v9x_u32)0x00004000ul) /* 15:14 = 1 */
#define V9X_HSW_PC_CS_STALL          ((v9x_u32)0x00100000ul)
#define V9X_HSW_PC_GGTT              ((v9x_u32)0x01000000ul) /* bit 24 */

/* Surface formats, Vol 2a SURFACE_FORMAT (raw-mode extraction). */
#define V9X_HSW_FMT_R32G32B32A32_FLOAT ((v9x_u16)0x000u)
#define V9X_HSW_FMT_R32G32B32_FLOAT    ((v9x_u16)0x040u)
#define V9X_HSW_FMT_R32G32_FLOAT       ((v9x_u16)0x085u)
#define V9X_HSW_FMT_R16G16B16A16_FLOAT ((v9x_u16)0x084u)
#define V9X_HSW_FMT_R16G16_FLOAT       ((v9x_u16)0x0d0u)
#define V9X_HSW_FMT_R16_FLOAT          ((v9x_u16)0x10eu)
#define V9X_HSW_FMT_B8G8R8A8_UNORM     ((v9x_u16)0x0c0u)
#define V9X_HSW_FMT_R8G8B8A8_UNORM     ((v9x_u16)0x0c7u)
#define V9X_HSW_FMT_R8G8B8A8_SNORM     ((v9x_u16)0x0c9u)
#define V9X_HSW_FMT_R8G8_SNORM         ((v9x_u16)0x107u)
/* The two bump formats with a luminance: du and dv signed in the two low
 * channels, an unsigned luminance third (Vol 5 "Memory Views": channels
 * are named from the least significant bit up, R5G5_SNORM_B6_UNORM its
 * own example). Codes from Vol 2a SURFACE_FORMAT, raw-mode extraction.
 * The volumes carry no table of what the sampler reads; R5G5_SNORM_B6_
 * UNORM is named in Vol 7's ld message, the 32-bit one nowhere there. */
#define V9X_HSW_FMT_X8B8_UNORM_G8R8_SNORM ((v9x_u16)0x0e6u)
#define V9X_HSW_FMT_R5G5_SNORM_B6_UNORM   ((v9x_u16)0x119u)
#define V9X_HSW_FMT_R32_FLOAT          ((v9x_u16)0x0d8u)
#define V9X_HSW_FMT_R24_UNORM_X8       ((v9x_u16)0x0d9u)
#define V9X_HSW_FMT_B8G8R8X8_UNORM     ((v9x_u16)0x0e9u)
#define V9X_HSW_FMT_B5G6R5_UNORM       ((v9x_u16)0x100u)
#define V9X_HSW_FMT_B5G5R5A1_UNORM     ((v9x_u16)0x102u)
#define V9X_HSW_FMT_B4G4R4A4_UNORM     ((v9x_u16)0x104u)
#define V9X_HSW_FMT_R16_UNORM          ((v9x_u16)0x10au)
#define V9X_HSW_FMT_L16_UNORM          ((v9x_u16)0x112u)
#define V9X_HSW_FMT_L8A8_UNORM         ((v9x_u16)0x114u)
#define V9X_HSW_FMT_B5G5R5X1_UNORM     ((v9x_u16)0x11au)
#define V9X_HSW_FMT_R8_UNORM           ((v9x_u16)0x140u)
#define V9X_HSW_FMT_A8_UNORM           ((v9x_u16)0x144u)
#define V9X_HSW_FMT_I8_UNORM           ((v9x_u16)0x145u)
#define V9X_HSW_FMT_L8_UNORM           ((v9x_u16)0x146u)

/* VERTEX_ELEMENT_STATE component controls, Vol 2a VFCOMP_*. */
#define V9X_HSW_VFCOMP_NOSTORE   ((v9x_u8)0u)
#define V9X_HSW_VFCOMP_STORE_SRC ((v9x_u8)1u)
#define V9X_HSW_VFCOMP_STORE_0   ((v9x_u8)2u)
#define V9X_HSW_VFCOMP_STORE_1_FP ((v9x_u8)3u)

/* SURFACE_STATE surface types, DW0 31:29. */
#define V9X_HSW_SURFTYPE_2D   ((v9x_u8)1u)
#define V9X_HSW_SURFTYPE_NULL ((v9x_u8)7u)

/* Shader channel selects, RENDER_SURFACE_STATE DW7. */
#define V9X_HSW_SCS_ZERO  ((v9x_u8)0u)
#define V9X_HSW_SCS_ONE   ((v9x_u8)1u)
#define V9X_HSW_SCS_RED   ((v9x_u8)4u)
#define V9X_HSW_SCS_GREEN ((v9x_u8)5u)
#define V9X_HSW_SCS_BLUE  ((v9x_u8)6u)
#define V9X_HSW_SCS_ALPHA ((v9x_u8)7u)

#define V9X_HSW_SURFACE_STATE_DWORDS ((v9x_u32)8ul)
#define V9X_HSW_SAMPLER_STATE_DWORDS ((v9x_u32)4ul)
#define V9X_HSW_BLEND_STATE_DWORDS   ((v9x_u32)2ul)
#define V9X_HSW_DEPTH_STENCIL_DWORDS ((v9x_u32)3ul)
#define V9X_HSW_CC_STATE_DWORDS      ((v9x_u32)6ul)

/* Checker refusals, in the order they are tested. */
#define V9X_HSW_CHECK_OK              ((v9x_u16)0u)
#define V9X_HSW_CHECK_UNKNOWN_COMMAND ((v9x_u16)1u)
#define V9X_HSW_CHECK_BAD_LENGTH      ((v9x_u16)2u)
#define V9X_HSW_CHECK_TRUNCATED       ((v9x_u16)3u)
#define V9X_HSW_CHECK_NO_END          ((v9x_u16)4u)
#define V9X_HSW_CHECK_NOT_QWORD       ((v9x_u16)5u)

struct v9x_hsw_check {
    v9x_u16 result;
    v9x_u32 at;        /* dword index of the offending command */
    v9x_u32 commands;  /* commands accepted before it */
    v9x_u32 header;    /* the offending header dword */
};

void v9x_intel_hsw_batch_init(struct v9x_hsw_batch *batch, v9x_u32 *dw,
                              v9x_u32 capacity);

/* Header dword for a table command of total_dwords (for variable-length
 * commands; fixed ones use their table length). */
v9x_status v9x_intel_hsw_3d_header(v9x_u16 command, v9x_u32 total_dwords,
                                   v9x_u32 *header);

/* Any table command with its payload (dwords after the header). The
 * payload count must equal the command's fixed length minus one. */
v9x_status v9x_intel_hsw_3d_emit(struct v9x_hsw_batch *batch,
                                 v9x_u16 command, const v9x_u32 *payload,
                                 v9x_u32 count);

v9x_status v9x_intel_hsw_mi_noop(struct v9x_hsw_batch *batch);
v9x_status v9x_intel_hsw_mi_batch_buffer_end(struct v9x_hsw_batch *batch);
v9x_status v9x_intel_hsw_mi_store_data_imm(struct v9x_hsw_batch *batch,
                                           v9x_u32 ggtt_address,
                                           v9x_u32 value);
/* The blitter's flush, then `value` written at a qword-aligned
 * `ggtt_address`: four dwords with the closing no-op. */
v9x_status v9x_intel_hsw_mi_flush_dw_store(struct v9x_hsw_batch *batch,
                                           v9x_u32 ggtt_address,
                                           v9x_u32 value);
v9x_status v9x_intel_hsw_mi_load_register_imm(struct v9x_hsw_batch *batch,
                                              v9x_u32 offset,
                                              v9x_u32 value);

v9x_status v9x_intel_hsw_pipeline_select_3d(struct v9x_hsw_batch *batch);

/* All five bases with their modify enables set; addresses 4 KB aligned.
 * The general and dynamic upper bounds are set too (0 = no bound is not
 * a meaning the PRM gives, so a bound must be passed). */
v9x_status v9x_intel_hsw_state_base_address(struct v9x_hsw_batch *batch,
                                            v9x_u32 general,
                                            v9x_u32 surface,
                                            v9x_u32 dynamic,
                                            v9x_u32 indirect,
                                            v9x_u32 instruction,
                                            v9x_u32 general_bound,
                                            v9x_u32 dynamic_bound,
                                            v9x_u32 indirect_bound,
                                            v9x_u32 instruction_bound);

/* stage: V9X_HSW_CMD_PUSH_CONSTANT_ALLOC_VS..PS. KB units. */
v9x_status v9x_intel_hsw_push_constant_alloc(struct v9x_hsw_batch *batch,
                                             v9x_u16 stage,
                                             v9x_u8 offset_kb,
                                             v9x_u8 size_kb);

/* stage: V9X_HSW_CMD_URB_VS..GS. */
v9x_status v9x_intel_hsw_urb(struct v9x_hsw_batch *batch, v9x_u16 stage,
                             v9x_u8 start, v9x_u16 alloc_size,
                             v9x_u16 entries);

/* The disabled form of VS, HS, TE, DS, GS or STREAMOUT: every payload
 * dword zero, which leaves each stage's enable clear (VS Function Enable,
 * HS Enable, TE Enable, DS Function Enable, GS Enable, SO Function Enable,
 * Vol 2b). */
v9x_status v9x_intel_hsw_stage_disabled(struct v9x_hsw_batch *batch,
                                        v9x_u16 stage);

/*
 * The vertex stage on (docs\specifications\haswell-vertex-stage-tnl.md,
 * section 1; Vol 2b p724-730): the kernel at `kernel` from the instruction
 * base, SIMD4x2 dual dispatch, IEEE float, no samplers or binding table,
 * URB data from GRF V9X_HSW_VS_DISPATCH_GRF, `read_length` pairs of input
 * elements from offset 0, the GT2 maximum of 280 threads, statistics on.
 */
v9x_status v9x_intel_hsw_vs(struct v9x_hsw_batch *batch, v9x_u32 kernel,
                            v9x_u8 read_length);

/*
 * The VS push constants (Vol 2b p766-767, Vol 2d p9-11): `grfs` 256-bit
 * units from the graphics address `address` (32-byte aligned), as
 * constant buffer 3 - an absolute address, as crocus places a single
 * buffer on Haswell, so INSTPM's offset-disable bit does not matter - and
 * buffers 0-2 off with their pointers zero. Preceded by the zero-vertex
 * 3DPRIMITIVE the PRM requires before any 3DSTATE_CONSTANT_* ("A dummy
 * 3DPRIMTIVE (zero vertices) command must be executed prior to any
 * 3DSTATE_CONSTANT_* command"), which crocus does not emit.
 */
v9x_status v9x_intel_hsw_constant_vs(struct v9x_hsw_batch *batch,
                                     v9x_u8 grfs, v9x_u32 address);

/*
 * 3DSTATE_CLIP for clip-space vertices from a VS (Vol 2b p741-747): clip
 * enabled in NORMAL mode, API mode D3D (z clipped to [0, w]; genxml's
 * APIMODE_D3D 1, which crocus selects for half-z), viewport XY, Z and
 * guard-band tests, the perspective divide on, `provoking` (0-2) for
 * triangle lists and fans, point widths 0.125 to 255.875, render target
 * array index forced to zero.
 */
v9x_status v9x_intel_hsw_clip_vertex(struct v9x_hsw_batch *batch,
                                     v9x_u8 provoking);

/* The same with user clip distance tests: bit k of `planes` (0-7) tests
 * the VUE's clip distance k, which the VS wrote into the two slots after
 * the position (DW2 23:16, UserClipDistanceClipTestEnableBitmask). */
v9x_status v9x_intel_hsw_clip_vertex_ucp(struct v9x_hsw_batch *batch,
                                         v9x_u8 provoking, v9x_u8 planes);

/* 3DSTATE_SF as v9x_intel_hsw_sf_screen_cull, with the viewport transform
 * on (DW1 bit 1; with clip-space vertices it must be) and `provoking` for
 * triangle lists and fans (DW3 30:29 and 26:25). offset_constant
 * and offset_scale as v9x_intel_hsw_sf_screen_cull's. */
v9x_status v9x_intel_hsw_sf_vertex(struct v9x_hsw_batch *batch,
                                   v9x_u8 depth_format, v9x_u8 cull,
                                   v9x_u8 provoking,
                                   v9x_u32 offset_constant,
                                   v9x_u32 offset_scale);

/*
 * SF_CLIP_VIEWPORT (Vol 2d p292-293), 16 dwords: x' = m00 x + m30 and so
 * on, then the guard band in NDC. Every argument is an IEEE float's bit
 * pattern, as the rest of this file passes floats.
 */
v9x_status v9x_intel_hsw_sf_clip_viewport(v9x_u32 out[16], v9x_u32 m00,
                                          v9x_u32 m11, v9x_u32 m22,
                                          v9x_u32 m30, v9x_u32 m31,
                                          v9x_u32 m32, v9x_u32 guard_x,
                                          v9x_u32 guard_y);

/* One of the 2-dword state pointer commands (viewport, scissor, blend,
 * depth/stencil, CC, binding table, sampler); value is DW1 as the caller
 * computed it. */
v9x_status v9x_intel_hsw_state_pointer(struct v9x_hsw_batch *batch,
                                       v9x_u16 command, v9x_u32 value);

v9x_status v9x_intel_hsw_drawing_rectangle(struct v9x_hsw_batch *batch,
                                           v9x_u16 xmin, v9x_u16 ymin,
                                           v9x_u16 xmax, v9x_u16 ymax);

/* One vertex buffer, index 0-32, with Address Modify Enable set. end is
 * the inclusive last byte address. */
v9x_status v9x_intel_hsw_vertex_buffer(struct v9x_hsw_batch *batch,
                                       v9x_u8 index, v9x_u16 pitch,
                                       v9x_u32 start, v9x_u32 end);

struct v9x_hsw_vertex_element {
    v9x_u8 buffer;
    v9x_u16 format;
    v9x_u16 offset;
    v9x_u8 component[4];
};

v9x_status v9x_intel_hsw_vertex_elements(
    struct v9x_hsw_batch *batch,
    const struct v9x_hsw_vertex_element *elements, v9x_u8 count);

/* Sequential, one instance ("[DevHSW]: Instance Count = 1"). */
v9x_status v9x_intel_hsw_3dprimitive(struct v9x_hsw_batch *batch,
                                     v9x_u8 topology, v9x_u32 vertices,
                                     v9x_u32 start);

/* flags: V9X_HSW_PC_*. With V9X_HSW_PC_WRITE_IMMEDIATE, address (dword
 * aligned) receives data. */
v9x_status v9x_intel_hsw_pipe_control(struct v9x_hsw_batch *batch,
                                      v9x_u32 flags, v9x_u32 address,
                                      v9x_u32 data);

/* RENDER_SURFACE_STATE for a linear 2D surface, one mip, channel selects
 * set to identity (SCS_ZERO is 0, so an all-zero DW7 samples as zero and
 * writes nothing). pitch in bytes. */
v9x_status v9x_intel_hsw_surface_2d(v9x_u32 out[8], v9x_u16 format,
                                    v9x_u32 base, v9x_u16 width,
                                    v9x_u16 height, v9x_u32 pitch);

/* A surface state surface_2d built, made to sample `levels` mips (1-16):
 * DW5 3:0, MIP Count/LOD, levels less one. The levels must be where
 * v9x_intel_hsw_miptree puts them. */
v9x_status v9x_intel_hsw_surface_mips(v9x_u32 out[8], v9x_u8 levels);

/*
 * Where the sampler reads each level of a linear 2D surface (Vol 5, 2D
 * surface layout, the i and j alignments), with the HALIGN 4 and VALIGN 2
 * that surface_2d's zero DW0 bits encode: level 1 below level 0, level 2
 * to the right of level 1, each later level below the one before. Every
 * level's edge is the one before halved, down to 1. The pitch is the
 * tree's width in bytes rounded up to 64; level_offset is each level's
 * first byte from level 0's. levels runs from 1 to one more than log2 of
 * the larger edge, and at most V9X_HSW_MIP_LEVELS_MAX.
 */
#define V9X_HSW_MIP_LEVELS_MAX 13u   /* a 4096 edge to 1 (H5f3b) */

struct v9x_hsw_miptree {
    v9x_u32 pitch;
    v9x_u32 rows;
    v9x_u32 level_offset[V9X_HSW_MIP_LEVELS_MAX];
};

v9x_status v9x_intel_hsw_miptree(v9x_u16 width, v9x_u16 height,
                                 v9x_u8 levels, v9x_u8 bytes_per_texel,
                                 struct v9x_hsw_miptree *tree);

/*
 * The same for a BC1-3 (DXT) surface: Vol 2d says the alignment fields do
 * not apply to compressed formats, whose i and j are their 4 x 4 block,
 * so the rule runs with 4 and 4 and the tree is counted in blocks:
 * block_bytes 8 (BC1) or 16 (BC2, BC3) a block, pitch in bytes per row of
 * blocks, rows in rows of blocks. A level smaller than a block takes one.
 */
/* BC1-3 SURFACE_FORMATs (Vol 2a, 186h-188h): DXT1, DXT3, DXT5. */
#define V9X_HSW_FMT_BC1_UNORM ((v9x_u16)0x186u)
#define V9X_HSW_FMT_BC2_UNORM ((v9x_u16)0x187u)
#define V9X_HSW_FMT_BC3_UNORM ((v9x_u16)0x188u)

v9x_status v9x_intel_hsw_miptree_bc(v9x_u16 width, v9x_u16 height,
                                    v9x_u8 levels, v9x_u8 block_bytes,
                                    struct v9x_hsw_miptree *tree);

struct v9x_hsw_sampler {
    v9x_u8 mip_filter;  /* DW0 21:20 */
    v9x_u8 mag_filter;  /* DW0 19:17 */
    v9x_u8 min_filter;  /* DW0 16:14 */
    v9x_u16 min_lod;    /* DW1 31:20, U4.8 */
    v9x_u16 max_lod;    /* DW1 19:8, U4.8 */
    v9x_u32 border_color_pointer; /* DW2 31:5, 32-byte aligned */
    v9x_u32 dw3;        /* address modes and the rest, raw */
    /* H5f2, appended: DW0 13:1, Texture LOD Bias, S4.8 in 13 bits
     * (Haswell; the Gen6 builder leaves its LOD bias 0). */
    v9x_u16 lod_bias;
};

v9x_status v9x_intel_hsw_sampler(v9x_u32 out[4],
                                 const struct v9x_hsw_sampler *sampler);

struct v9x_hsw_blend {
    v9x_u8 enable;
    v9x_u8 color_function;  /* 13:11 */
    v9x_u8 src_factor;      /* 9:5 */
    v9x_u8 dst_factor;      /* 4:0 */
    v9x_u8 independent_alpha;
    v9x_u8 alpha_function;  /* 28:26 */
    v9x_u8 src_alpha_factor; /* 24:20 */
    v9x_u8 dst_alpha_factor; /* 19:15 */
    v9x_u8 write_disable;   /* DW1 27:24: A, R, G, B */
    v9x_u8 alpha_test;      /* DW1 16 */
    v9x_u8 alpha_function_test; /* DW1 15:13 */
};

v9x_status v9x_intel_hsw_blend(v9x_u32 out[2],
                               const struct v9x_hsw_blend *blend);

/*
 * The stencil test as DEPTH_STENCIL_STATE takes it (H5f4): functions as
 * 3D_Compare_Function (ALWAYS 0, NEVER 1 to GEQUAL 7), ops as
 * 3D_Stencil_Operation (KEEP 0, ZERO 1, REPLACE 2, INCRSAT 3, DECRSAT 4,
 * INCR 5, DECR 6, INVERT 7); the back face's used when two_sided, with
 * the same masks. The buffer is written when write_mask is nonzero.
 */
struct v9x_hsw_stencil {
    v9x_u8 enable;
    v9x_u8 function;
    v9x_u8 fail;
    v9x_u8 depth_fail;
    v9x_u8 pass;
    v9x_u8 two_sided;
    v9x_u8 back_function;
    v9x_u8 back_fail;
    v9x_u8 back_depth_fail;
    v9x_u8 back_pass;
    v9x_u8 test_mask;
    v9x_u8 write_mask;
};

/* DEPTH_STENCIL_STATE DW0-1 for the stencil; DW2, the depth, is left as
 * v9x_intel_hsw_depth_stencil wrote it. Both words 0 when not enabled. */
v9x_status v9x_intel_hsw_depth_stencil_ops(
    v9x_u32 out[3], const struct v9x_hsw_stencil *stencil);

v9x_status v9x_intel_hsw_depth_stencil(v9x_u32 out[3], v9x_u8 depth_test,
                                       v9x_u8 depth_function,
                                       v9x_u8 depth_write);

/* COLOR_CALC_STATE with an alpha reference as UNORM8 and the blend
 * constant: constant[0..3] red, green, blue, alpha as float bits, or a null
 * constant for zero. */
/* The stencil reference into a COLOR_CALC_STATE cc_state built: DW0 31:24
 * and the back face's 23:16 alike (H5f4). */
v9x_status v9x_intel_hsw_cc_stencil_ref(v9x_u32 out[6], v9x_u8 ref);

v9x_status v9x_intel_hsw_cc_state(v9x_u32 out[6], v9x_u8 alpha_ref,
                                  const v9x_u32 *constant);

/*
 * XY_COLOR_BLT (Vol 2b): client 2 (2D) 31:29, opcode 50h 28:22, 32 bpp
 * byte mask 21:20 (both alpha and RGB written), length 4. BR13: colour
 * depth 25:24 (11b = 32 bpp), ROP 23:16, pitch 15:0; BR22 Y1/X1, BR23
 * Y2/X2 (exclusive), BR09 destination base, BR16 colour. For a linear
 * surface the pitch field is in bytes, measured on the i5-4570
 * (docs\decisions\2026-10-17-haswell-phase-b1-bcs-ring.md) although Vol 2b
 * calls it "in DWords" beside a tiled note. bytes_per_pixel 1, 2 or 4
 * selects colour depth 00b, 01b (565) or 11b; the byte mask is set only at
 * 32 bpp, where it applies.
 */
v9x_status v9x_intel_hsw_xy_color_blt(struct v9x_hsw_batch *batch,
                                      v9x_u8 bytes_per_pixel,
                                      v9x_u16 pitch_field,
                                      v9x_u16 x1, v9x_u16 y1,
                                      v9x_u16 x2, v9x_u16 y2,
                                      v9x_u32 base, v9x_u32 color);

/*
 * XY_SRC_COPY_BLT (Vol 2b): client 2, opcode 53h, length 6 (8 dwords).
 * BR13 as above with ROP CCh; BR22/BR23 the destination rectangle; BR09
 * destination base; BR26 source Y1/X1; BR11 source pitch 15:0; BR12 source
 * base. Pitches in bytes, as the fill measured; the copy's own unit is
 * still to be measured. Overlap is the caller's to refuse.
 */
v9x_status v9x_intel_hsw_xy_src_copy_blt(struct v9x_hsw_batch *batch,
                                         v9x_u8 bytes_per_pixel,
                                         v9x_u16 dst_pitch,
                                         v9x_u16 dx1, v9x_u16 dy1,
                                         v9x_u16 dx2, v9x_u16 dy2,
                                         v9x_u32 dst_base,
                                         v9x_u16 src_pitch,
                                         v9x_u16 sx1, v9x_u16 sy1,
                                         v9x_u32 src_base);

/* MI_BATCH_BUFFER_START (Vol 2b, RenderCS): opcode 31h, DWord Length 0,
 * first level, privileged, GGTT (every flag bit 0); DW1 the address in
 * 31:2. */
v9x_status v9x_intel_hsw_mi_batch_buffer_start(struct v9x_hsw_batch *batch,
                                               v9x_u32 ggtt_address);

/*
 * Phase C: the render engine's initialising batch, the "dummy context" of
 * Vol 2c's RING_BUFFER_CTL note. Every 3D state is programmed, every
 * indirect pointer points at valid state, and nothing is drawn. The state
 * image's layout, in bytes from the state base, which is every base of
 * STATE_BASE_ADDRESS but the indirect one; each offset meets its pointer's
 * alignment (Vol 2b: 32 bytes, or 64 for SF_CLIP, blend, depth/stencil
 * and CC).
 */
#define V9X_HSW_INIT_CC_VIEWPORT      ((v9x_u32)0x000ul) /* 2 dwords */
#define V9X_HSW_INIT_SF_CLIP_VIEWPORT ((v9x_u32)0x040ul) /* 16 */
#define V9X_HSW_INIT_SCISSOR          ((v9x_u32)0x080ul) /* 2 */
#define V9X_HSW_INIT_BLEND            ((v9x_u32)0x0c0ul) /* 2 */
#define V9X_HSW_INIT_DEPTH_STENCIL    ((v9x_u32)0x100ul) /* 3 */
#define V9X_HSW_INIT_CC               ((v9x_u32)0x140ul) /* 6 */
#define V9X_HSW_INIT_SAMPLER          ((v9x_u32)0x180ul) /* 4 */
#define V9X_HSW_INIT_BINDING_TABLE    ((v9x_u32)0x1c0ul) /* 1 entry */
#define V9X_HSW_INIT_NULL_SURFACE     ((v9x_u32)0x200ul) /* 8 */
#define V9X_HSW_INIT_STATE_BYTES      ((v9x_u32)0x220ul)

/* Writes the state image: everything zero but the CC viewport's maximum
 * depth (1.0), the NULL surface and the binding table entry naming it. */
v9x_status v9x_intel_hsw_init_state(v9x_u32 *image, v9x_u32 dwords);

/* The batch, with the image at state_base (page aligned, state_bytes a
 * whole number of pages covering the image) and the breadcrumb a
 * post-sync qword write of done_value to done_address (qword aligned).
 * Ends with MI_BATCH_BUFFER_END, padded to a qword. */
v9x_status v9x_intel_hsw_init_workload(struct v9x_hsw_batch *batch,
                                       v9x_u32 state_base,
                                       v9x_u32 state_bytes,
                                       v9x_u32 done_address,
                                       v9x_u32 done_value);

/*
 * Phase D: the draw state's layout, after the init state in the same
 * image. Two render targets (n = 0, 1), each with a one-entry binding
 * table; the PS kernels, 64-byte aligned and 256 bytes apart, which leaves
 * room for the 128 bytes the EU may prefetch past a kernel's end (Vol 7);
 * three vertices of x, y, R, G, B, A floats.
 */
#define V9X_HSW_DRAW_RT_SURFACE(n)    ((v9x_u32)(0x240ul + 0x40ul * (n)))
#define V9X_HSW_DRAW_BINDING_TABLE(n) ((v9x_u32)(0x260ul + 0x40ul * (n)))
#define V9X_HSW_DRAW_KERNEL(n)        ((v9x_u32)(0x400ul + 0x100ul * (n)))
#define V9X_HSW_DRAW_KERNEL_BYTES     ((v9x_u32)0x100ul)
#define V9X_HSW_DRAW_VERTICES         ((v9x_u32)0x600ul)
#define V9X_HSW_DRAW_VERTEX_BYTES     ((v9x_u16)24u)
#define V9X_HSW_DRAW_STATE_BYTES      ((v9x_u32)0x700ul)

/* 3DSTATE_WM Barycentric Interpolation Mode bit 0 (Vol 2b). */
#define V9X_HSW_BARY_PERSPECTIVE_PIXEL ((v9x_u8)1u)

/* 3DSTATE_CLIP for pre-transformed vertices whose w is rhw: the unit on,
 * CLIPMODE_ACCEPT_ALL, Perspective Divide Disable, which Vol 2b requires
 * together for screen-space geometry (Phase F2). */
v9x_status v9x_intel_hsw_clip_screen(struct v9x_hsw_batch *batch);

/* 3DSTATE_SF for screen-space vertices: viewport transform off, solid
 * fill, CULLMODE_NONE (Vol 2b; the all-zero form is CULLMODE_BOTH). */
v9x_status v9x_intel_hsw_sf_screen(struct v9x_hsw_batch *batch);

/* The same with DW1 Depth Buffer Surface Format 14:12 set (F1b). */
v9x_status v9x_intel_hsw_sf_screen_depth(struct v9x_hsw_batch *batch,
                                         v9x_u8 depth_format);

/* 3DSTATE_SBE: number of attributes, and the VUE read offset and length
 * in 256-bit units (length 1-16; 0 is undefined, Vol 2b). */
v9x_status v9x_intel_hsw_sbe(struct v9x_hsw_batch *batch, v9x_u8 outputs,
                             v9x_u8 read_offset, v9x_u8 read_length);

/* The same with DW11 Constant Interpolation Enable, one bit per
 * attribute (Vol 2b). */
v9x_status v9x_intel_hsw_sbe_constant(struct v9x_hsw_batch *batch,
                                      v9x_u8 outputs, v9x_u8 read_offset,
                                      v9x_u8 read_length,
                                      v9x_u32 constant_mask);

/* 3DSTATE_WM with thread dispatch enabled and the barycentric bits. */
v9x_status v9x_intel_hsw_wm(struct v9x_hsw_batch *batch, v9x_u8 barycentric);

/* 3DSTATE_PS, SIMD8 dispatch only: kernel offset from the instruction
 * base (64-byte aligned), binding table entries, attribute enable, and the
 * GRF of the setup data. 64 threads, sample mask 1. */
v9x_status v9x_intel_hsw_ps_simd8(struct v9x_hsw_batch *batch,
                                  v9x_u32 kernel, v9x_u8 binding_entries,
                                  v9x_u8 samplers, v9x_u8 attributes,
                                  v9x_u8 grf_start);

/* The draw state: both targets' surface states (B8G8R8A8, linear) and
 * binding tables, and the 18 vertex dwords. Writes nothing else. */
v9x_status v9x_intel_hsw_draw_state(v9x_u32 *image, v9x_u32 dwords,
                                    const v9x_u32 rt[2], v9x_u16 width,
                                    v9x_u16 height, v9x_u32 pitch,
                                    const v9x_u32 vertices[18]);

/*
 * Phase E: the shaded draw's layout, in the same image. The render target
 * surfaces are D's; then a blend state with alpha test, its CC state, one
 * sampler with its (zeroed) border colour, two 1 KB kernels, two 8x8
 * B8G8R8A8 textures, three 56-byte vertices (x, y, diffuse RGBA,
 * specular RGBA, u0 v0, u1 v1), the textures' surface states, and a
 * three-entry binding table per target: target, texture 0, texture 1.
 */
#define V9X_HSW_SHADE_ATTRIBUTES       ((v9x_u8)4u)
#define V9X_HSW_SHADE_BINDING_ENTRIES  ((v9x_u8)3u)
#define V9X_HSW_SHADE_BLEND_ALPHA_TEST ((v9x_u32)0x2c0ul)
#define V9X_HSW_SHADE_CC               ((v9x_u32)0x300ul)
#define V9X_HSW_SHADE_SAMPLER          ((v9x_u32)0x340ul)
#define V9X_HSW_SHADE_BORDER_COLOR     ((v9x_u32)0x360ul)
#define V9X_HSW_SHADE_KERNEL(n)        ((v9x_u32)(0x400ul + 0x400ul * (n)))
#define V9X_HSW_SHADE_KERNEL_BYTES     ((v9x_u32)0x400ul)
#define V9X_HSW_SHADE_TEXTURE(t)       ((v9x_u32)(0x1000ul + 0x100ul * (t)))
#define V9X_HSW_SHADE_TEXTURE_SIDE     ((v9x_u16)8u)
#define V9X_HSW_SHADE_VERTICES         ((v9x_u32)0x1200ul)
#define V9X_HSW_SHADE_VERTEX_BYTES     ((v9x_u16)56u)
#define V9X_HSW_SHADE_TEX_SURFACE(t)   ((v9x_u32)(0x1300ul + 0x20ul * (t)))
#define V9X_HSW_SHADE_BINDING_TABLE(n) ((v9x_u32)(0x1340ul + 0x20ul * (n)))
/* Phase F1a, after E's state: samplers for bilinear (CLAMP), and nearest
 * with WRAP and with MIRROR, sharing E's border colour; and a blend state
 * SRC_ALPHA / INV_SRC_ALPHA, ADD. */
#define V9X_HSW_SHADE_SAMPLER_LINEAR   ((v9x_u32)0x1380ul)
#define V9X_HSW_SHADE_SAMPLER_WRAP     ((v9x_u32)0x13a0ul)
#define V9X_HSW_SHADE_SAMPLER_MIRROR   ((v9x_u32)0x13c0ul)
#define V9X_HSW_SHADE_BLEND_ALPHA      ((v9x_u32)0x1400ul)
/* Phase F1b: two DEPTH_STENCIL_STATEs, ALWAYS with write (the clear) and
 * LESS with write. */
#define V9X_HSW_SHADE_DS_ALWAYS        ((v9x_u32)0x1440ul)
#define V9X_HSW_SHADE_DS_LESS          ((v9x_u32)0x1480ul)
/* Phase F2b: LESSEQUAL with write. */
#define V9X_HSW_SHADE_DS_LEQUAL        ((v9x_u32)0x14c0ul)
/* Phase F2b: a blend state with every channel's write disabled, for the
 * engine's depth fills. */
#define V9X_HSW_SHADE_BLEND_NO_COLOUR  ((v9x_u32)0x1500ul)
#define V9X_HSW_SHADE_STATE_BYTES      ((v9x_u32)0x1540ul)
/*
 * Hardware T&L, step 3: what a draw with the vertex stage on adds after
 * the shaded state, inside the pipelined slot's 8 KB block
 * (intel_hsw_pipe.h): the SF_CLIP_VIEWPORT (64-byte aligned, 16 dwords),
 * the CC_VIEWPORT (32-byte aligned, 2 dwords), a dword marking the VS
 * kernel as written, the whole constant block (32-byte aligned, 1440
 * bytes), and the VS kernel (64-byte aligned) with the EU's 128-byte
 * prefetch clearance after it, all below V9X_HSW_SHADE_VS_END.
 */
#define V9X_HSW_SHADE_VS_SF_CLIP_VIEWPORT ((v9x_u32)0x1540ul)
#define V9X_HSW_SHADE_VS_CC_VIEWPORT      ((v9x_u32)0x1580ul)
#define V9X_HSW_SHADE_VS_KERNEL_MARK      ((v9x_u32)0x1590ul)
#define V9X_HSW_SHADE_VS_CONSTANTS        ((v9x_u32)0x15a0ul)
#define V9X_HSW_SHADE_VS_KERNEL           ((v9x_u32)0x1b40ul)
#define V9X_HSW_SHADE_VS_KERNEL_BYTES     ((v9x_u32)0x0400ul)
#define V9X_HSW_SHADE_VS_END              ((v9x_u32)0x1f40ul)
/* A vertex kernel's pulled constants (2026-12-22): its one-entry binding
 * table and the surface state, in the block's last bytes. */
#define V9X_HSW_SHADE_VS_PULL_TABLE       ((v9x_u32)0x1f40ul)
#define V9X_HSW_SHADE_VS_PULL_SURFACE     ((v9x_u32)0x1f60ul)
#define V9X_HSW_SHADE_VS_PULL_END         ((v9x_u32)0x1f80ul)
/*
 * Pixel shaders, step 5b: what a draw under a PS 1.1 kernel puts in the
 * same place, the vertex stage being off for it: a five-entry binding
 * table (32-byte aligned), stages 0-3's surface states, their four
 * samplers, and the seven push-constant GRFs (32-byte aligned).
 */
#define V9X_HSW_SHADE_PS11_BINDING_TABLE  ((v9x_u32)0x1540ul)
#define V9X_HSW_SHADE_PS11_TEX_SURFACE(s) ((v9x_u32)(0x1560ul + 0x20ul * (s)))
#define V9X_HSW_SHADE_PS11_SAMPLER        ((v9x_u32)0x15e0ul)
#define V9X_HSW_SHADE_PS11_CONSTANTS      ((v9x_u32)0x1620ul)
#define V9X_HSW_SHADE_PS11_END            ((v9x_u32)0x1700ul)
/*
 * A PS 2.0 draw (H4 of docs\plans\haswell-ps20-ps30-pixel-shaders.md)
 * in the same place: an eighteen-entry binding table, sixteen samplers'
 * surface states and sampler states, and sixteen push-constant GRFs
 * (c0-c31), each 32-byte aligned, below V9X_HSW_SHADE_VS_END; then
 * (H5e2) the surface state for a PS 3.0 kernel's pulled constants, at
 * binding table entry 17. Then (H5f3) sixteen 32-byte border colours, one a
 * sampler.
 */
#define V9X_HSW_SHADE_PS20_BINDING_TABLE  ((v9x_u32)0x1540ul)
#define V9X_HSW_SHADE_PS20_TEX_SURFACE(s) ((v9x_u32)(0x15a0ul + 0x20ul * (s)))
#define V9X_HSW_SHADE_PS20_SAMPLER        ((v9x_u32)0x17a0ul)
#define V9X_HSW_SHADE_PS20_CONSTANTS      ((v9x_u32)0x18a0ul)
#define V9X_HSW_SHADE_PS20_PULL_SURFACE   ((v9x_u32)0x1aa0ul)
#define V9X_HSW_SHADE_PS20_BORDER         ((v9x_u32)0x1ac0ul)
#define V9X_HSW_SHADE_PS20_END            ((v9x_u32)0x1cc0ul)
/* The depth draw: x, y, z, then RGBA, 28 bytes; 3 vertices of the clear
 * then 9 of the scene. */
#define V9X_HSW_DEPTH_VERTEX_BYTES     ((v9x_u16)28u)
#define V9X_HSW_DEPTH_CLEAR_VERTICES   ((v9x_u32)3ul)
#define V9X_HSW_DEPTH_SCENE_VERTICES   ((v9x_u32)9ul)
/* 3DSTATE_DEPTH_BUFFER Surface Format (Vol 2b): D32_FLOAT 1, D16_UNORM 5,
 * and D24_UNORM_X8_UINT 3, which the 3DSTATE_SF table marks HSW-only;
 * depth in bits 23:0 of a 32-bit cell (3DSTATE_CLEAR_PARAMS). */
#define V9X_HSW_DEPTH_D32_FLOAT        ((v9x_u8)1u)
#define V9X_HSW_DEPTH_D24_UNORM_X8     ((v9x_u8)3u)
#define V9X_HSW_DEPTH_D16_UNORM        ((v9x_u8)5u)
/* Phase F2: Direct3D's TL vertex. */
#define V9X_HSW_TL_VERTEX_BYTES        ((v9x_u16)32u)
/* Render interface step 4: the TL vertex with unit 1's tu1 tv1 after it. */
#define V9X_HSW_TL2_VERTEX_BYTES       ((v9x_u16)40u)
/* One SAMPLER_STATE (Vol 2d); a kernel's sampler n is at the pointer plus
 * n of these. */
#define V9X_HSW_SAMPLER_BYTES          ((v9x_u32)16ul)

/* The shaded draw's state: both targets' surface states (D's offsets),
 * both textures' surface states at state_base + V9X_HSW_SHADE_TEXTURE,
 * the binding tables, the sampler (NEAREST, no mips, CLAMP), and the
 * alpha-test blend (GREATER) with alpha_ref in its CC state. Texels,
 * kernels and vertices are the caller's. */
v9x_status v9x_intel_hsw_shade_state(v9x_u32 *image, v9x_u32 dwords,
                                     v9x_u32 state_base, const v9x_u32 rt[2],
                                     v9x_u16 width, v9x_u16 height,
                                     v9x_u32 pitch, v9x_u8 alpha_ref);

/* A zero blend, cc or sampler offset means the init state's. attributes
 * is 1 (D: one colour) or V9X_HSW_SHADE_ATTRIBUTES (E). */
struct v9x_hsw_draw {
    v9x_u32 binding_table; /* offset from the surface state base */
    v9x_u32 kernel;        /* offset from the instruction base */
    v9x_u32 vertices;      /* graphics address of the three vertices */
    v9x_u16 width;
    v9x_u16 height;
    v9x_u8 attributes;
    v9x_u32 blend;         /* offsets from the dynamic state base */
    v9x_u32 cc;
    v9x_u32 sampler;
    /* Phase F1b. A non-zero depth buffer (graphics address, D32_FLOAT,
     * 4 KB aligned, Y-tiled as Gen7 depth always is, pitch width * 4)
     * makes this a depth draw: the clear primitive under depth_clear,
     * then the scene under depth_test (offsets, as blend). */
    v9x_u32 depth_buffer;
    v9x_u32 depth_clear;
    v9x_u32 depth_test;
    /* Phase F2. tl_vertices: Direct3D's 32-byte TL vertices (sx sy sz
     * rhw, diffuse and specular B8G8R8A8, tu tv) fetched as they are, as
     * E's four attributes with tu tv twice; attributes must be
     * V9X_HSW_SHADE_ATTRIBUTES. vertex_count: a TRILIST of that many (a
     * multiple of 3; 0 means 3). flat: the V9X_HSW_DRAW_FLAT_* that take
     * the provoking vertex (SBE constant interpolation), Direct3D's flat
     * shading. */
    v9x_u8 tl_vertices;
    v9x_u32 vertex_count;
    v9x_u8 flat;
    /* Phase F2b. depth_format: V9X_HSW_DEPTH_D32_FLOAT (0 means it, F1b's)
     * or V9X_HSW_DEPTH_D16_UNORM. depth_pitch: bytes, a whole number of
     * 128-byte Y tiles; 0 means width x 4 (F1b's). depth_only: the kernel
     * runs but the blend state disables every colour channel's write, so
     * only depth is written - the engine's depth fill (blend is ignored).
     * With a depth buffer and depth_clear 0, the
     * whole draw runs under depth_test. */
    v9x_u8 depth_format;
    v9x_u32 depth_pitch;
    v9x_u8 depth_only;
    /* Render interface step 2. scissor: when set, 3DSTATE_DRAWING_RECTANGLE
     * is the inclusive rectangle scissor_x0..x1, scissor_y0..y1 instead of
     * the whole target; the hardware draws no pixel outside it (Vol 2b).
     * The origin stays 0 and the depth buffer keeps the target's extent. */
    v9x_u8 scissor;
    v9x_u16 scissor_x0;
    v9x_u16 scissor_y0;
    v9x_u16 scissor_x1;
    v9x_u16 scissor_y1;
    /* Render interface step 4, with tl_vertices only: the vertex is
     * V9X_HSW_TL2_VERTEX_BYTES and the second texture coordinate attribute
     * reads tu1 tv1 at 32 instead of tu tv again. */
    v9x_u8 tl_uv1;
    /* Indexed draws, with tl_vertices only (appended 2026-10-25). indices:
     * the graphics address of index_count 16-bit indices into the
     * vertex_count vertices at `vertices`, fetched through
     * 3DSTATE_INDEX_BUFFER by a RANDOM 3DPRIMITIVE; 0 keeps the
     * sequential TRILIST. strip: the indices are a TRISTRIP rather than a
     * TRILIST. cull: V9X_HSW_DRAW_CULL_*, 3DSTATE_SF's cull mode and front
     * winding; zero is no culling, for every draw that leaves it so. */
    v9x_u32 indices;
    v9x_u32 index_count;
    v9x_u8 strip;               /* 1 a triangle strip; 2 a line list */
    v9x_u8 cull;
    /* Appended 2026-12-04. alpha_test: the blend state enables the alpha
     * test, so 3DSTATE_WM says the pixel shader may kill pixels (Pixel
     * Shader Kill Pixel; Vol 2 requires it whenever the API alpha test is
     * on, as for a kernel's discard). Without it the depth test and write
     * may run before the alpha test, and a discarded pixel still writes
     * depth. Every site that sets cull sets this. A kernel with a colour
     * key (struct v9x_hsw_ps_desc) kills too, and sets it. */
    v9x_u8 alpha_test;
    /* Appended 2026-12-11 (H5f2): 3DSTATE_SF's global depth offset,
     * v9x_intel_hsw_sf_screen_cull's offset_constant and offset_scale;
     * both 0, which every site that sets alpha_test sets, leave it off. */
    v9x_u32 depth_offset_constant;
    v9x_u32 depth_offset_scale;
    /* Appended 2026-12-11 (H5f4), with depth_buffer only: a separate
     * stencil buffer's graphics address (0 for none, which every site
     * that sets alpha_test sets), its pitch in bytes as the plane is laid
     * out (whole 64 bytes; the command takes twice it), and whether the
     * draw writes it (3DSTATE_DEPTH_BUFFER DW1 27). */
    v9x_u32 stencil_buffer;
    v9x_u32 stencil_pitch;
    v9x_u8 stencil_write;
    /* Appended 2026-12-20: what depth_test's DEPTH_STENCIL_STATE says
     * (the caller's own key: test, function, write, stencil), so a draw
     * appended to an open batch stalls for a change of it and not for the
     * same state written at another address (v9x_hsw_depth_state_append). */
    v9x_u32 depth_key;
};

/*
 * A pre-transformed draw's vertices fetched in the application's own
 * format (2026-12-18), not converted to the TL vertex first: position (sx
 * sy sz rhw) at 0, then each of the TL vertex's four attributes from its
 * own byte offset - diffuse and specular as D3DCOLORs, the two texture
 * coordinate attributes as one or two floats - or, at V9X_HSW_FVF_ABSENT,
 * the TL conversion's default (diffuse white, specular black with alpha 1,
 * coordinates 0). A separate structure, as struct v9x_hsw_vs_draw is,
 * since struct v9x_hsw_draw is filled field by field at its call sites.
 *
 * The half-pixel move the TL copy makes on the CPU is SF's viewport
 * transform instead, through the SF_CLIP_VIEWPORT at
 * V9X_HSW_INIT_SF_CLIP_VIEWPORT, which the caller has filled with the
 * identity and a translation of +0.5 in x and y
 * (v9x_intel_hsw_sf_clip_viewport).
 */
#define V9X_HSW_FVF_ABSENT ((v9x_u16)0xffffu)

struct v9x_hsw_fvf {
    v9x_u16 stride;
    v9x_u16 diffuse;
    v9x_u16 specular;
    /* Sets 2 and 3 are read only when `wide`. */
    v9x_u16 tex[4];
    v9x_u8 tex_floats[4];
    /* Object-space vertices for a wide vertex kernel (V9X_R3D_TNL_WIDE,
     * 2026-12-18): the four sets in, read length four. 0 otherwise. */
    v9x_u8 wide;
    /* Object-space vertices for the vertex stage (2026-12-18): x y z at 0
     * with w 1.0, the normal at `normal` (V9X_HSW_FVF_ABSENT: none), and
     * the T&L conversion's defaults - diffuse white, specular and
     * coordinates 0 - in place of the TL ones. 0 for pre-transformed. */
    v9x_u8 object;
    v9x_u16 normal;
    /* Sized points through the vertex stage (2026-12-18): the vertex's
     * point size, one float, at `psize` (V9X_HSW_FVF_ABSENT: none), read
     * as the kernel's last input; `points` draws a point list, each point
     * the width the kernel wrote; `sprite` the SBE attributes replaced by
     * the point's (s, t, 0, 1), upper left at (0, 0). 0 otherwise. */
    v9x_u16 psize;
    v9x_u8 points;
    v9x_u8 sprite;
    /* A vertex shader's inputs (2026-12-19): element_count elements as
     * given, vertex buffer 0 at `stride`, in place of the ones above; the
     * VS reads them all (read length half the count, rounded up). Null
     * and 0 otherwise. */
    const struct v9x_hsw_vertex_element *elements;
    v9x_u8 element_count;
    /* With elements: those of buffer 1 read vertex buffer 1 at stream1 (a
     * graphics address), stream1_pitch bytes a vertex, numbered as buffer
     * 0's (a vertex shader's second stream, 2026-12-20). 0 for none. */
    v9x_u32 stream1;
    v9x_u16 stream1_pitch;
    /* With elements: the VS wrote user clip distances into the two slots
     * after the position, bit k tested for plane k (2026-12-20): the
     * attributes are read a 256-bit unit later. 0 for none. */
    v9x_u8 clip;
};

/* The format the next draw's vertices are fetched in, until called again
 * with null: the shared-batch open and append (and the one-batch draw
 * workload) read it for their SF and vertex elements. */
void v9x_intel_hsw_fvf_source(const struct v9x_hsw_fvf *fvf);

/*
 * A draw of object-space vertices through a wide vertex kernel
 * (V9X_R3D_TNL_WIDE) and a PS 1.x kernel (2026-12-18): the vertex
 * stage's form (struct v9x_hsw_vs_draw; v9x_intel_hsw_fvf_source a wide
 * format) with the pixel shader's (struct v9x_hsw_ps11_draw, not wide9).
 * draw->attributes is V9X_HSW_WIDE_ATTRIBUTES, tl_vertices 0; indexed.
 */
struct v9x_hsw_ps11_draw;
v9x_status v9x_intel_hsw_draw_workload_vs_ps(
    struct v9x_hsw_batch *batch, v9x_u32 state_base, v9x_u32 state_bytes,
    const struct v9x_hsw_draw *draw, const struct v9x_hsw_vs_draw *vs,
    const struct v9x_hsw_ps11_draw *ps, v9x_u32 done_address,
    v9x_u32 done_value);

/*
 * Hardware T&L, step 3 (docs\plans\hardware-tnl.md): what a draw with the
 * vertex stage on adds. A separate structure, not fields appended to
 * struct v9x_hsw_draw, because that one is filled field by field at most
 * of its call sites and an unset kernel would turn the stage on.
 *
 * The draw's vertices are object-space in the TL layout - x y z w where sx
 * sy sz rhw were - and the VF writes them to the VS without the STORE_0
 * header element. kernel: offset from the instruction base, 64-byte
 * aligned. constants: the graphics address of constant_grfs GRFs of push
 * constants, 32-byte aligned. sf_clip_viewport (64-byte aligned) and
 * cc_viewport (32-byte aligned): offsets from the dynamic state base.
 * provoking: the flat-shading vertex, 0-2.
 */
struct v9x_hsw_vs_segment;

struct v9x_hsw_vs_draw {
    v9x_u32 kernel;
    v9x_u32 constants;
    v9x_u8 constant_grfs;
    v9x_u32 sf_clip_viewport;
    v9x_u32 cc_viewport;
    v9x_u8 provoking;
    /* Hardware T&L step 3b: more draws in the same batch, after the
     * draw's own (which is segment 0 and must be indexed from index 0).
     * Null and 0 for one draw. */
    const struct v9x_hsw_vs_segment *segments;
    v9x_u8 segment_count;
    /* Step 4: the kernel reads a normal - a sixth input, R32G32B32_FLOAT
     * from vertex buffer 1 at `normals` (a graphics address, 12 bytes a
     * vertex, in the order of the draw's vertices); 0 for five inputs. */
    v9x_u32 normals;
    /* A kernel that pulls constants (intel_hsw_vs11.h): its binding
     * table, an offset from the surface state base, sent before
     * 3DSTATE_VS (3DSTATE_BINDING_TABLE_POINTERS_VS); 0 for none. */
    v9x_u32 binding_table;
};

/*
 * One further draw of a batch with the vertex stage on (step 3b): the
 * same target, depth buffer, vertices, index buffer, viewport and VS
 * kernel, its own pixel-shader kernel and fragment state - binding table
 * (surface state base offset), sampler, blend, CC and depth-stencil state
 * (dynamic state base offsets) - and push constants (a graphics address),
 * drawing index_count indices from first_index. Between draws the batch
 * changes only these pointers, 3DSTATE_PS and CONSTANT_VS, as Mesa does
 * per draw; the pipeline flushes, the URB, the VS and the rest are the
 * batch's, once. That is what a segment saves: the 2026-10-18 record
 * measured about 29 us of render-engine latency a batch, mostly fixed.
 */
struct v9x_hsw_vs_segment {
    v9x_u32 kernel;
    v9x_u32 binding_table;
    v9x_u32 sampler;
    v9x_u32 blend;
    v9x_u32 cc;
    v9x_u32 depth_test;
    v9x_u32 constants;
    v9x_u32 first_index;
    v9x_u32 index_count;
};

/* A normal in vertex buffer 1: three floats. */
#define V9X_HSW_VS_NORMAL_BYTES ((v9x_u16)12u)

/*
 * Pixel shaders 1.0/1.1, step 5 of docs\plans\haswell-ddi8-pixel-shaders.md:
 * what a draw whose kernel came from v9x_intel_hsw_ps11_build adds
 * (velocity9x/intel_hsw_ps11.h). Its own structure for the reason
 * struct v9x_hsw_vs_draw is one.
 *
 * The draw's vertices are the wide form, V9X_HSW_WIDE_VERTEX_BYTES each:
 * sx sy sz rhw as Direct3D's TL vertex has them (step 5b; 5a's probe had x
 * y alone), then V9X_HSW_WIDE_ATTRIBUTES attributes of four floats -
 * diffuse, specular, texture coordinate sets 0 to 3, the translator's
 * order - and draw->attributes must be V9X_HSW_WIDE_ATTRIBUTES, tl_vertices
 * and tl_uv1 0. CLIP takes the TL form's screen-space state. A depth
 * buffer draws under depth_test (depth_clear 0) and a scissor as the TL
 * form's; indices are refused, the caller expanding them.
 *
 * constants: the graphics address of constant_grfs GRFs of push
 * constants (32-byte aligned), which arrive at GRF 4 with the setup data
 * after them: the translator's const_grf 4, setup_grf 4 + constant_grfs.
 * stages: how many texture stages the binding table and samplers serve
 * (0-4): entry 0 the target, 1 + N stage N, sampler N for stage N. kill:
 * the kernel discards pixels (texkill), which 3DSTATE_WM must be told.
 */
#define V9X_HSW_WIDE_ATTRIBUTES   ((v9x_u8)6u)
#define V9X_HSW_WIDE_VERTEX_BYTES ((v9x_u16)112u)

/*
 * Pixel shaders 2.0 and 1.2-1.4 (H4 of docs\plans\haswell-ps20-ps30-
 * pixel-shaders.md) draw through the same workload with wide9 set: the
 * kernel came from v9x_intel_hsw_ps20_build (velocity9x/intel_hsw_ps20.h)
 * and the vertices are the core's DirectX 9 wide form,
 * V9X_HSW_WIDE9_VERTEX_BYTES each: sx sy sz rhw, then
 * V9X_HSW_WIDE9_ATTRIBUTES attributes of four floats - v0, v1, t0 to t7,
 * and the fog factor with three floats of padding (r3d.h's
 * V9X_R3D_SHADER9_FLOATS) - and draw->attributes must be
 * V9X_HSW_WIDE9_ATTRIBUTES. stages may then be 0-16: entry 1 + s and
 * sampler s for sampler s. The VUE is 52 dwords, four 512-bit rows, so the
 * VS URB takes two 8 KB units. depth: the write carries oDepth, and the
 * WM is told the pixel shader computes depth: a 2.0 kernel's, or since
 * 2026-12-20 a PS 1.x kernel with texm3x2depth (the PS 1.1 form, wide9
 * 0, here and through the vertex shader draws).
 *
 * fetch, null but for a wide9 draw whose vertices are the application's own
 * (velocity9x\intel_hsw_fetch.h): the thirteen elements that read the
 * wide9 vertex out of them, their stride and the 3DPRIMITIVE topology. The
 * draw's vertex_count is then the vertices readable, and its indices,
 * index_count of them, are optional.
 */
#define V9X_HSW_WIDE9_ATTRIBUTES   ((v9x_u8)11u)
#define V9X_HSW_WIDE9_VERTEX_BYTES ((v9x_u16)192u)

struct v9x_hsw_fetch {
    struct v9x_hsw_vertex_element elements[2u + 11u];
    v9x_u16 stride;
    v9x_u8 topology;    /* V9X_HSW_PRIM_TRILIST, _TRISTRIP or _TRIFAN */
};

struct v9x_hsw_ps11_draw {
    const struct v9x_hsw_fetch *fetch;
    v9x_u32 constants;
    v9x_u8 constant_grfs;
    v9x_u8 stages;
    v9x_u8 kill;
    v9x_u8 wide9;
    v9x_u8 depth;
};

v9x_status v9x_intel_hsw_draw_workload_ps11(struct v9x_hsw_batch *batch,
                                            v9x_u32 state_base,
                                            v9x_u32 state_bytes,
                                            const struct v9x_hsw_draw *draw,
                                            const struct v9x_hsw_ps11_draw *ps,
                                            v9x_u32 done_address,
                                            v9x_u32 done_value);

/* RENDER_SURFACE_STATE for a linear cube map of side x side texels, one
 * mip, the six faces (+X -X +Y -Y +Z -Z) one after another side rows
 * apart (Surface Array Spacing LOD0), pitch in bytes. */
v9x_status v9x_intel_hsw_surface_cube(v9x_u32 out[8], v9x_u16 format,
                                      v9x_u32 base, v9x_u16 side,
                                      v9x_u32 pitch);

/*
 * A cube with mips (Vol 5, surface arrays): each face a 2D tree as
 * v9x_intel_hsw_miptree lays it out, the faces +X -X +Y -Y +Z -Z in
 * order, QPitch rows apart. One level of an even side is
 * surface_cube's LOD0 spacing, QPitch the side (measured, step 5a).
 * More levels are Surface Array Spacing FULL, which Gen7 has no QPitch
 * field for: the sampler computes h0 + h1 + 12 j, h0 and h1 the first two
 * levels' heights aligned to VALIGN j = 2. That is Mesa's rule for Gen7
 * and later (brw_tex_layout.c, 11 j before Gen7), unmeasured until
 * V9XHSWMM /ps11:3. A one-level cube of side 1 has neither and is
 * refused.
 */
#define V9X_HSW_CUBE_FACES   6u
#define V9X_HSW_CUBE_QPITCH_J 12ul

/* QPitch in rows for a cube of side and levels; 0 when it is refused. */
v9x_u32 v9x_intel_hsw_cube_qpitch(v9x_u16 side, v9x_u8 levels);

struct v9x_hsw_cubetree {
    v9x_u32 pitch;      /* each face's tree's, bytes                   */
    v9x_u32 qpitch;     /* rows from one face to the next              */
    v9x_u32 rows;       /* the whole block: five QPitches and a tree   */
    v9x_u32 level_offset[V9X_HSW_MIP_LEVELS_MAX]; /* within a face     */
};

v9x_status v9x_intel_hsw_cubetree(v9x_u16 side, v9x_u8 levels,
                                  v9x_u8 bytes_per_texel,
                                  struct v9x_hsw_cubetree *tree);

/*
 * The same for a BC1-3 (DXT) cube: each face a block tree as
 * v9x_intel_hsw_miptree_bc lays it out; pitch in bytes per row of blocks,
 * qpitch and rows in rows of blocks. QPitch is the rule above with the
 * compressed j of 4, h0 + h1 + 12 x 4 pixel rows, divided by the block's 4
 * (Mesa's brw_tex_layout.c for a compressed array before Gen9); one level
 * is the side in blocks. The side must be whole blocks. Recalled from
 * Mesa, not from the PRM, and unmeasured until a DXT cube is sampled.
 */
v9x_status v9x_intel_hsw_cubetree_bc(v9x_u16 side, v9x_u8 levels,
                                     v9x_u8 block_bytes,
                                     struct v9x_hsw_cubetree *tree);

/* RENDER_SURFACE_STATE for the cube cubetree lays out: surface_cube for
 * one level, else SURFTYPE_CUBE, FULL spacing, six faces, MIP Count. */
v9x_status v9x_intel_hsw_surface_cube_mips(v9x_u32 out[8], v9x_u16 format,
                                           v9x_u32 base, v9x_u16 side,
                                           v9x_u32 pitch, v9x_u8 levels);

/*
 * A volume's layout (H5f5 of docs\plans\haswell-ps20-ps30-pixel-
 * shaders.md), Mesa's Gen4-8 3D rule: level L's slices in rows of 2^L,
 * each level's rows below the last. level_row is where level L's first
 * row of slices starts, level_width and level_height its edges aligned as
 * a 2D level's (HALIGN 4, VALIGN 2); pitch in bytes, 64-aligned; rows the
 * total. Levels must halve to the longest of the three edges.
 */
struct v9x_hsw_voltree {
    v9x_u32 pitch;
    v9x_u32 rows;
    v9x_u32 level_row[V9X_HSW_MIP_LEVELS_MAX];
    v9x_u32 level_width[V9X_HSW_MIP_LEVELS_MAX];
    v9x_u32 level_height[V9X_HSW_MIP_LEVELS_MAX];
};

v9x_status v9x_intel_hsw_voltree(v9x_u16 width, v9x_u16 height,
                                 v9x_u16 depth, v9x_u8 levels,
                                 v9x_u8 bytes_per_texel,
                                 struct v9x_hsw_voltree *tree);

/* Bytes from the tree's start to slice `slice` of level `level`: x (slice
 * mod 2^level) level_width, y level_row + (slice >> level) level_height. */
v9x_u32 v9x_intel_hsw_voltree_slice(const struct v9x_hsw_voltree *tree,
                                    v9x_u8 level, v9x_u32 slice,
                                    v9x_u8 bytes_per_texel);

/* RENDER_SURFACE_STATE for a volume the voltree lays out: SURFTYPE_3D, the
 * slices less one in DW3 31:21, MIP Count for more than one level. */
v9x_status v9x_intel_hsw_surface_3d(v9x_u32 out[8], v9x_u16 format,
                                    v9x_u32 base, v9x_u16 width,
                                    v9x_u16 height, v9x_u16 depth,
                                    v9x_u32 pitch, v9x_u8 levels);

/* The most further draws one batch takes: each is 39 dwords, and an
 * indexed T&L batch is built in 4 KB of its slot's vertex area
 * (d3d_hsw.c), which holds the draw's own 212 and 15 more
 * (test_vs_segments_fit). The slot's 2 KB batch area held 7. */
#define V9X_HSW_VS_SEGMENTS_MAX 15u

/* struct v9x_hsw_draw flat: which colours take the provoking vertex. */
#define V9X_HSW_DRAW_FLAT_DIFFUSE  ((v9x_u8)1u)
#define V9X_HSW_DRAW_FLAT_SPECULAR ((v9x_u8)2u)

/* struct v9x_hsw_draw cull: which screen-space winding is discarded. */
#define V9X_HSW_DRAW_CULL_NONE ((v9x_u8)0u)
#define V9X_HSW_DRAW_CULL_CW   ((v9x_u8)1u)
#define V9X_HSW_DRAW_CULL_CCW  ((v9x_u8)2u)

/* 3DSTATE_INDEX_BUFFER for 16-bit indices from start to end inclusive
 * (Vol 2b): end must be the last byte of a 64-byte cache line. */
v9x_status v9x_intel_hsw_index_buffer(struct v9x_hsw_batch *batch,
                                      v9x_u32 start, v9x_u32 end);

/* A RANDOM 3DPRIMITIVE: `indices` indices from the index buffer's start,
 * each added to base_vertex before the vertex fetch. */
v9x_status v9x_intel_hsw_3dprimitive_indexed(struct v9x_hsw_batch *batch,
                                             v9x_u8 topology,
                                             v9x_u32 indices,
                                             v9x_u32 base_vertex);

/* The same from index `start` of the index buffer (DW3 Start Vertex
 * Location, which a RANDOM primitive reads as the first index). */
v9x_status v9x_intel_hsw_3dprimitive_indexed_at(struct v9x_hsw_batch *batch,
                                                v9x_u8 topology,
                                                v9x_u32 indices,
                                                v9x_u32 start,
                                                v9x_u32 base_vertex);

/* 3DSTATE_SF as v9x_intel_hsw_sf_screen_depth, with a cull
 * (V9X_HSW_DRAW_CULL_*) and a global depth offset: offset_constant (in
 * steps of the depth format) and offset_scale (times the largest depth
 * slope), float bits; both 0 leave it off. H5f2. */
v9x_status v9x_intel_hsw_sf_screen_cull(struct v9x_hsw_batch *batch,
                                        v9x_u8 depth_format, v9x_u8 cull,
                                        v9x_u32 offset_constant,
                                        v9x_u32 offset_scale);

/*
 * Measurement only (docs\plans\intel-haswell-batch-cost.md, 2026-10-28):
 * what a draw batch leaves out, one bit per candidate for the GPU's fixed
 * cost a batch. Zero, the shipped batch, unless the HAL is handed a mask
 * by V9X_DDFLUSHVARIANT. The init workload ignores it. No bit removes a CS
 * stall the breadcrumb or a slot's reuse waits on: the closing scoreboard
 * stall and the breadcrumb's own stay.
 *
 *   ICACHE   the leading PIPE_CONTROL's instruction-cache invalidate
 *   TEXTURE  its texture-cache invalidate
 *   DEPTH    the depth stall, depth-cache flush, depth stall around the
 *            depth buffer
 *   RT2      the CC pointer and render-target flush that end the batch
 *   ALLOC    the push-constant and URB allocations
 *   LEAD     the first PIPE_CONTROL, the scoreboard stall before
 *            STATE_BASE_ADDRESS
 *
 * 40h was RT1, the first render-target flush; draw batches no longer send
 * it (docs\decisions\2026-10-28-haswell-flush-variants.md), so RT2 now
 * removes the batch's only one and with it the end Vol 2b asks for.
 */
#define V9X_HSW_OMIT_ICACHE   ((v9x_u32)0x01ul)
#define V9X_HSW_OMIT_TEXTURE  ((v9x_u32)0x02ul)
#define V9X_HSW_OMIT_DEPTH    ((v9x_u32)0x04ul)
#define V9X_HSW_OMIT_RT2      ((v9x_u32)0x08ul)
#define V9X_HSW_OMIT_ALLOC    ((v9x_u32)0x10ul)
#define V9X_HSW_OMIT_LEAD     ((v9x_u32)0x20ul)

/*
 * Measurement only, in the same mask: the Memory Object Control State
 * (Haswell's MEMORY_OBJECT_CONTROL_STATE: L3 cacheability bit 0, LLC/eLLC
 * cacheability 2:1, 0 meaning "the PTE's", 2 write-back) given to one class
 * of surface. Every class is 0 by default, so the GPU follows the GTT entry,
 * which the BIOS leaves uncached for stolen memory, and nothing is cached in
 * L3 (Mesa's brw_state.h: zero means uncached in L3 on Haswell).
 *
 *   MOCS_DEPTH_L3   the depth and stencil buffers in L3
 *   MOCS_DEPTH_LLC  the depth and stencil buffers write-back in the LLC
 *   MOCS_TEX_L3     sampled surfaces in L3
 *   MOCS_TEX_LLC    sampled surfaces write-back in the LLC
 *   MOCS_VB_L3      vertex and index buffers in L3
 *   MOCS_STATE_L3   STATE_BASE_ADDRESS's five bases in L3
 *   MOCS_RT_L3      the render target in L3
 */
#define V9X_HSW_MOCS_DEPTH_L3  ((v9x_u32)0x0100ul)
#define V9X_HSW_MOCS_DEPTH_LLC ((v9x_u32)0x0200ul)
#define V9X_HSW_MOCS_TEX_L3    ((v9x_u32)0x0400ul)
#define V9X_HSW_MOCS_TEX_LLC   ((v9x_u32)0x0800ul)
#define V9X_HSW_MOCS_VB_L3     ((v9x_u32)0x1000ul)
#define V9X_HSW_MOCS_STATE_L3  ((v9x_u32)0x2000ul)
#define V9X_HSW_MOCS_RT_L3     ((v9x_u32)0x4000ul)
/* The same three classes write-back in the LLC. */
#define V9X_HSW_MOCS_RT_LLC    ((v9x_u32)0x8000ul)
#define V9X_HSW_MOCS_VB_LLC    ((v9x_u32)0x10000ul)
#define V9X_HSW_MOCS_STATE_LLC ((v9x_u32)0x20000ul)
/* Measuring, Haswell only: 3DSTATE_PS's thread limit at GT2's 204 (Mesa's
 * max_wm_threads) instead of 64; clean only with the PSD's single port
 * dispatch (hsw_wa.c, hsw_3d.c's v9x_hsw_ps_simd8). */
#define V9X_HSW_PS_THREADS_204 ((v9x_u32)0x40000ul)
/* Measuring: 256 or 512 VS URB entries instead of GT2's minimum of 64. */
#define V9X_HSW_URB_256        ((v9x_u32)0x80000ul)
#define V9X_HSW_URB_512        ((v9x_u32)0x100000ul)
/* Measuring, and scrambles the picture: the render target described as X
 * tiled over its linear memory, to price a tiled target. */
#define V9X_HSW_RT_TILE_X      ((v9x_u32)0x200000ul)
/* Measuring, and blends twice: every draw's primitive sent twice, to price
 * a draw's GPU work against its batch's. */
#define V9X_HSW_DRAW_TWICE     ((v9x_u32)0x400000ul)
/* Measuring, and scrambles the picture: a tiled target walked as Y tiles. */
#define V9X_HSW_RT_TILE_Y      ((v9x_u32)0x800000ul)
/* Measuring, scrambles textures: every sampled surface described Y tiled. */
#define V9X_HSW_TEX_TILE_Y     ((v9x_u32)0x1000000ul)
/* Measuring: every draw a batch of its own, as before 2026-12-17. */
#define V9X_HSW_NO_SHARED_BATCHES ((v9x_u32)0x2000000ul)
/* Measuring: a shared batch held while 4 (or 1) batches are queued, not 2. */
#define V9X_HSW_HOLD_4         ((v9x_u32)0x4000000ul)
#define V9X_HSW_HOLD_1         ((v9x_u32)0x8000000ul)
/* The fixed-function pixel kernels built and dispatched 16 wide. */
#define V9X_HSW_PS_SIMD16      ((v9x_u32)0x10000000ul)
/* Measuring: every target drawn in its own rows, no tiled shadow. */
#define V9X_HSW_NO_SHADOWS     ((v9x_u32)0x20000000ul)
/* Measuring: every vsync-off flip drained, its present copied at once. */
#define V9X_HSW_NO_QUEUED_FLIPS ((v9x_u32)0x40000000ul)

/*
 * What Haswell itself runs with, OR'd into every mask the HAL hands over
 * (2026-12-17, docs\decisions\2026-12-17-hd4600m-tiled-render-targets.md):
 * GT2's 204 PS threads (Mesa's max_wm_threads), 256 VS URB entries, and L3
 * caching for what the render engine only reads and every batch
 * invalidates first - sampled surfaces, vertices and indices, and the
 * state, constants and kernels behind STATE_BASE_ADDRESS, and since the
 * eight-slot, shared-batch build the fixed-function kernels 16 wide
 * (V9X_HSW_PS_SIMD16, 8247 to 8445). Once the target
 * was tiled and seven batches could queue, these took 3DMark 2001 SE on the
 * M4800's HD 4600 from 6297 to about 6900; before, they moved nothing.
 * Not the depth buffer or the target, which the GPU writes and the CPU
 * may read after a drain, nor LLC caching, which the CPU's uncached
 * aperture writes would alias.
 */
#define V9X_HSW_TUNED_HASWELL (V9X_HSW_PS_THREADS_204 | V9X_HSW_URB_256 | \
                               V9X_HSW_MOCS_TEX_L3 | V9X_HSW_MOCS_VB_L3 | \
                               V9X_HSW_MOCS_STATE_L3 | V9X_HSW_PS_SIMD16)

/* Every STATE_BASE_ADDRESS from now on names ase as its instruction base
 * and ound as that base's upper bound, page aligned, whatever its caller
 * passed; 0 restores the caller's. The HAL keeps its kernels at reserve
 * offsets so that a draw slot's state may sit above them. */
void v9x_intel_hsw_set_instruction_base(v9x_u32 base, v9x_u32 bound);

/* Several draws in one batch (hsw_3d.c says what each sends): the first
 * draw's workload without its end, each further draw's commands, the end. */
v9x_status v9x_intel_hsw_draw_workload_open(struct v9x_hsw_batch *batch,
                                            v9x_u32 state_base,
                                            v9x_u32 state_bytes,
                                            const struct v9x_hsw_draw *draw);
v9x_status v9x_intel_hsw_draw_append(struct v9x_hsw_batch *batch,
                                     const struct v9x_hsw_draw *draw);
/* The same for draws through the vertex stage (2026-12-18): the batch
 * opened by a T&L draw's whole workload, each further draw sending its
 * SF, WM, PS, fragment pointers, viewports, 3DSTATE_VS, push constants,
 * vertices and primitive. A batch holds T&L draws or TL draws, not both. */
v9x_status v9x_intel_hsw_draw_workload_vs_open(
    struct v9x_hsw_batch *batch, v9x_u32 state_base, v9x_u32 state_bytes,
    const struct v9x_hsw_draw *draw, const struct v9x_hsw_vs_draw *vs);
v9x_status v9x_intel_hsw_draw_append_vs(struct v9x_hsw_batch *batch,
                                        const struct v9x_hsw_draw *draw,
                                        const struct v9x_hsw_vs_draw *vs);
/* And for T&L draws under a PS 1.x kernel (2026-12-19): the batch opened
 * by v9x_intel_hsw_draw_workload_vs_ps's workload, each further draw
 * sending its SF, WM, PS with its push constants, fragment pointers,
 * viewports, 3DSTATE_VS and its constants, vertices and primitive. Every
 * draw of such a batch is a wide one. */
v9x_status v9x_intel_hsw_draw_workload_vs_ps_open(
    struct v9x_hsw_batch *batch, v9x_u32 state_base, v9x_u32 state_bytes,
    const struct v9x_hsw_draw *draw, const struct v9x_hsw_vs_draw *vs,
    const struct v9x_hsw_ps11_draw *ps);
v9x_status v9x_intel_hsw_draw_append_vs_ps(
    struct v9x_hsw_batch *batch, const struct v9x_hsw_draw *draw,
    const struct v9x_hsw_vs_draw *vs, const struct v9x_hsw_ps11_draw *ps);
v9x_status v9x_intel_hsw_draw_close(struct v9x_hsw_batch *batch, v9x_u32 cc,
                                    v9x_u32 done_address,
                                    v9x_u32 done_value);

/* The omit mask the next draw workloads are built with (V9X_HSW_OMIT_*). */
void v9x_intel_hsw_set_omit(v9x_u32 omit);

/* A render target's RENDER_SURFACE_STATE takes the target's MOCS in place
 * of the sampled surfaces' one surface_2d wrote. */
void v9x_intel_hsw_surface_rt_mocs(v9x_u32 out[8]);

/* The init batch's state with the draw's in place of the zeroed stages,
 * one TRILIST of three vertices, then the same end and breadcrumb. */
v9x_status v9x_intel_hsw_draw_workload(struct v9x_hsw_batch *batch,
                                       v9x_u32 state_base,
                                       v9x_u32 state_bytes,
                                       const struct v9x_hsw_draw *draw,
                                       v9x_u32 done_address,
                                       v9x_u32 done_value);

/*
 * The draw workload with the vertex stage on (struct v9x_hsw_vs_draw).
 * The draw must have tl_vertices, no depth clear and no indices; the rest
 * of it is read as v9x_intel_hsw_draw_workload reads it.
 */
v9x_status v9x_intel_hsw_draw_workload_vs(struct v9x_hsw_batch *batch,
                                          v9x_u32 state_base,
                                          v9x_u32 state_bytes,
                                          const struct v9x_hsw_draw *draw,
                                          const struct v9x_hsw_vs_draw *vs,
                                          v9x_u32 done_address,
                                          v9x_u32 done_value);

/* Walk dwords[0..count) as a batch: every command must be in the table
 * with its fixed length (or a valid variable length), the batch must end
 * with MI_BATCH_BUFFER_END, optionally followed by one MI_NOOP, and count
 * must be even (a whole number of qwords; see hsw_3d.c for why). */
v9x_status v9x_intel_hsw_3d_check(const v9x_u32 *dwords, v9x_u32 count,
                                  struct v9x_hsw_check *check);

#endif
