/*
 * AMD Evergreen (Cedar) 3D command streams: PM4 packets for the command
 * processor, the GPU's configuration for Cedar, the clear-state preamble,
 * and the state and draw of one Direct3D batch.
 *
 * Pure policy, no I/O; host-tested (tests\host\test_eg_3d.c). Every
 * sequence here ran on M-BXMFA8's HD 5450 through V9XEG3D first:
 * evergreen_gpu_init's writes, ME_INITIALIZE and the preamble
 * (docs\decisions\2026-10-26-cedar-cp-runs-amd-microcode.md), Linux 3.9's
 * set_default_state and its render target, scissor, shader and resource
 * packets (docs\decisions\2026-10-27-cedar-first-3d-draw.md), the linear
 * colour buffer's NON_DISP_TILING_ORDER
 * (docs\decisions\2026-10-27-cedar-linear-colour-buffer.md), and the Z16
 * depth buffer and second interpolant
 * (docs\decisions\2026-10-27-cedar-gouraud-depth-modulate.md). Register
 * offsets and fields are Mesa r600's evergreend.h.
 *
 * A packet's count is derived from the number of values it is given, never
 * written by hand: a hand-written count of 9 for 8 values sent the CP into
 * a stray register write on that card (the last record above).
 */
#ifndef VELOCITY9X_EG_3D_H
#define VELOCITY9X_EG_3D_H

#include "velocity9x/status.h"

/* Config registers (MMIO and SET_CONFIG_REG). */
#define V9X_EG_GRBM_CNTL            0x8000ul
#define V9X_EG_GRBM_STATUS          0x8010ul
#define V9X_EG_GRBM_SOFT_RESET      0x8020ul
#define V9X_EG_SCRATCH_REG0         0x8500ul
#define V9X_EG_SCRATCH_UMSK         0x8540ul
#define V9X_EG_SCRATCH_ADDR         0x8544ul
#define V9X_EG_CP_SEM_WAIT_TIMER    0x85bcul
#define V9X_EG_CP_SEM_INCOMPLETE    0x85c8ul
#define V9X_EG_CP_STALLED_STAT1     0x8674ul
#define V9X_EG_CP_STALLED_STAT2     0x8678ul
#define V9X_EG_CP_BUSY_STAT         0x867cul
#define V9X_EG_CP_STAT              0x8680ul
#define V9X_EG_CP_ME_CNTL           0x86d8ul
#define V9X_EG_CP_RB_RPTR           0x8700ul
#define V9X_EG_CP_RB_WPTR_DELAY     0x8704ul
#define V9X_EG_VGT_PRIMITIVE_TYPE   0x8958ul
#define V9X_EG_SQ_CONFIG            0x8c00ul
#define V9X_EG_SQ_DYN_GPR_FLUSH     0x8d8cul
#define V9X_EG_SQ_LDS_RESOURCE_MGMT 0x8e2cul
#define V9X_EG_CP_RB_BASE           0xc100ul
#define V9X_EG_CP_RB_CNTL           0xc104ul
#define V9X_EG_CP_RB_RPTR_WR        0xc108ul
#define V9X_EG_CP_RB_RPTR_ADDR      0xc10cul
#define V9X_EG_CP_RB_RPTR_ADDR_HI   0xc110ul
#define V9X_EG_CP_RB_WPTR           0xc114ul
#define V9X_EG_CP_PFP_UCODE_ADDR    0xc150ul
#define V9X_EG_CP_PFP_UCODE_DATA    0xc154ul
#define V9X_EG_CP_ME_RAM_RADDR      0xc158ul
#define V9X_EG_CP_ME_RAM_WADDR      0xc15cul
#define V9X_EG_CP_ME_RAM_DATA       0xc160ul
#define V9X_EG_CP_DEBUG             0xc1fcul

/* CP control values, as V9XEGCP and V9XEG3D measured them. */
#define V9X_EG_CP_HALT              0x14000000ul
#define V9X_EG_CP_RUN               0x000000fful
#define V9X_EG_RB_NO_UPDATE         0x08000000ul
#define V9X_EG_RB_RPTR_WR_ENA       0x80000000ul
#define V9X_EG_GRBM_RESET_CP_BLOCKS 0x00004721ul
#define V9X_EG_CP_DEBUG_VALUE       0x18000000ul
#define V9X_EG_RB_CNTL_LOADING      0x08000f03ul
#define V9X_EG_GUI_ACTIVE           0x80000000ul
/* RB_BUFSZ 15 (2^15 quadwords, 256 KiB) and RB_BLKSZ 9, the probe's. It
 * was 16 KiB, about six DirectX 9 draws, and the CPU waited for room. */
#define V9X_EG_CP_RING_BYTES        0x40000ul
#define V9X_EG_CP_RING_DWORDS       (V9X_EG_CP_RING_BYTES / 4ul)
#define V9X_EG_CP_RB_CNTL_VALUE     ((9ul << 8) | 15ul)
/* The CP fetches the ring in 16-dword blocks; each submission is padded
 * to one with type-2 packets, as Linux's ring commit pads. */
#define V9X_EG_CP_ALIGN_DWORDS      16ul
#define V9X_EG_PFP_DWORDS           1120ul
#define V9X_EG_ME_DWORDS            1376ul

/*
 * The driver's VRAM window at BAR0 + 240 MiB, which the mini-VDD maps
 * (V9X_EG_RING_BYTES in loader.asm): the DMA ring and its fence in the
 * first 64 KiB (eg_dma.h), then the CP's write-back slots and the shaders,
 * and the vertex arena in the top half. The CP's ring is at + 1 MiB, where
 * the probes have their scratch window, and below it are the HAL's
 * translated pixel shaders (d3d_eg.c), each in a slot of 4 KiB: the largest
 * a 1.1 program was found to need is 844 dwords. The 16 KiB at 10000h, the
 * ring's until it grew, are free.
 */
#define V9X_EG_WINDOW_BYTES         0x00400000ul
#define V9X_EG_WINDOW_CP_RING       0x00100000ul
#define V9X_EG_WINDOW_CP_WRITEBACK  0x00014000ul
/* The drains' fence, between the read pointer's slot and SCRATCH_ADDR's. */
#define V9X_EG_WINDOW_CP_FENCE      0x00014040ul
#define V9X_EG_WINDOW_SHADERS       0x00015000ul
#define V9X_EG_WINDOW_SHADER_BYTES  0x00000100ul
#define V9X_EG_WINDOW_PROGRAMS      0x00020000ul
#define V9X_EG_WINDOW_PROGRAM_BYTES 0x00001000ul
#define V9X_EG_WINDOW_PROGRAM_COUNT 128ul
/* DirectX 9's, packed one after another: the longest 2.0 one found takes
 * 7.2 KB. When the room is used up all of them go (d3d_eg.c). */
#define V9X_EG_WINDOW_PROGRAMS9     0x000a0000ul
#define V9X_EG_WINDOW_PROGRAMS9_BYTES 0x00060000ul
#define V9X_EG_WINDOW_VERTICES      0x00200000ul
#define V9X_EG_WINDOW_VERTEX_BYTES  0x00200000ul

/* EVENT_WRITE_EOP's event dword, CACHE_FLUSH_AND_INV_EVENT_TS at index 5,
 * and DATA_SEL 1 beside the address's high byte: the low dword written, no
 * interrupt. */
#define V9X_EG_EOP_CACHE_FLUSH_AND_INV_TS 0x00000514ul
#define V9X_EG_EOP_DATA_SEL_LOW           0x20000000ul

/* PM4 (evergreend.h). */
#define V9X_EG_PACKET2              0x80000000ul
#define V9X_EG_P3_CLEAR_STATE       0x12ul
#define V9X_EG_P3_MODE_CONTROL      0x18ul
#define V9X_EG_P3_CONTEXT_CONTROL   0x28ul
#define V9X_EG_P3_INDEX_TYPE        0x2aul
#define V9X_EG_P3_DRAW_INDEX        0x2bul
#define V9X_EG_P3_DRAW_INDEX_AUTO   0x2dul
#define V9X_EG_P3_NUM_INSTANCES     0x2ful
#define V9X_EG_P3_SURFACE_SYNC      0x43ul
#define V9X_EG_P3_ME_INITIALIZE     0x44ul
#define V9X_EG_P3_EVENT_WRITE_EOP   0x47ul
#define V9X_EG_P3_PREAMBLE_CNTL     0x4aul
#define V9X_EG_P3_SET_CONFIG_REG    0x68ul
#define V9X_EG_P3_SET_LOOP_CONST    0x6cul
#define V9X_EG_P3_SET_CONTEXT_REG   0x69ul
#define V9X_EG_P3_SET_RESOURCE      0x6dul
#define V9X_EG_P3_SET_SAMPLER       0x6eul
#define V9X_EG_P3_SET_CTL_CONST     0x6ful
#define V9X_EG_SET_CONFIG_START     0x00008000ul
#define V9X_EG_SET_CONFIG_END       0x0000ac00ul
#define V9X_EG_SET_CONTEXT_START    0x00028000ul
#define V9X_EG_SET_CONTEXT_END      0x00029000ul
/* A type-3 packet carries at most this many dwords after its header. */
#define V9X_EG_PACKET3_BODY_MAX     0x3ffful

/* SURFACE_SYNC actions (cp_set_surface_sync). */
#define V9X_EG_SYNC_CB0_DEST_BASE   0x00000040ul
#define V9X_EG_SYNC_DB_DEST_BASE    0x00004000ul
#define V9X_EG_SYNC_TC_ACTION       0x00800000ul
#define V9X_EG_SYNC_VC_ACTION       0x01000000ul
#define V9X_EG_SYNC_CB_ACTION       0x02000000ul
#define V9X_EG_SYNC_DB_ACTION       0x04000000ul
#define V9X_EG_SYNC_SH_ACTION       0x08000000ul

/* Colour buffer and texture formats (V_028C70_COLOR_*; the texture's
 * FMT_ numbers are the same). */
#define V9X_EG_FORMAT_16            0x05ul /* L16, sampled only */
#define V9X_EG_COLOR_8_8            0x07ul /* sampled signed only */
#define V9X_EG_COLOR_5_6_5          0x08ul
#define V9X_EG_COLOR_1_5_5_5        0x0aul
#define V9X_EG_COLOR_4_4_4_4        0x0bul
#define V9X_EG_COLOR_8_8_8_8        0x1aul

/* DXT1, DXT3 and DXT5 (FMT_BC1 to FMT_BC3), sampled only. */
#define V9X_EG_FORMAT_BC1           0x31ul
#define V9X_EG_FORMAT_BC2           0x32ul
#define V9X_EG_FORMAT_BC3           0x33ul
#define V9X_EG_FORMAT_IS_BC(format) \
    ((format) >= V9X_EG_FORMAT_BC1 && (format) <= V9X_EG_FORMAT_BC3)

/* Array modes. */
#define V9X_EG_ARRAY_LINEAR_GENERAL 0ul
#define V9X_EG_ARRAY_LINEAR_ALIGNED 1ul
#define V9X_EG_ARRAY_1D_TILED_THIN1 2ul

/* Comparison functions, shared by DB_DEPTH_CONTROL's ZFUNC and
 * SX_ALPHA_TEST_CONTROL's ALPHA_FUNC: NEVER 0 ... ALWAYS 7, Direct3D's
 * D3DCMP_* less one. */
#define V9X_EG_FUNC_NEVER           0ul
#define V9X_EG_FUNC_LESS            1ul
#define V9X_EG_FUNC_ALWAYS          7ul

/* CB_BLEND0_CONTROL factors (V_028780_BLEND_*). */
#define V9X_EG_BLEND_ZERO                0ul
#define V9X_EG_BLEND_ONE                 1ul
#define V9X_EG_BLEND_SRC_COLOR           2ul
#define V9X_EG_BLEND_ONE_MINUS_SRC_COLOR 3ul
#define V9X_EG_BLEND_SRC_ALPHA           4ul
#define V9X_EG_BLEND_ONE_MINUS_SRC_ALPHA 5ul
#define V9X_EG_BLEND_DST_ALPHA           6ul
#define V9X_EG_BLEND_ONE_MINUS_DST_ALPHA 7ul
#define V9X_EG_BLEND_DST_COLOR           8ul
#define V9X_EG_BLEND_ONE_MINUS_DST_COLOR 9ul
#define V9X_EG_BLEND_SRC_ALPHA_SATURATE  10ul
#define V9X_EG_BLEND_CONSTANT            13ul
#define V9X_EG_BLEND_ONE_MINUS_CONSTANT  14ul
/* COLOR_COMB_FCN and ALPHA_COMB_FCN: how the two products go together. */
#define V9X_EG_COMB_ADD           0ul
#define V9X_EG_COMB_SRC_MINUS_DST 1ul
#define V9X_EG_COMB_MIN           2ul
#define V9X_EG_COMB_MAX           3ul
#define V9X_EG_COMB_DST_MINUS_SRC 4ul
/* DB_DEPTH_CONTROL's stencil operations. */
#define V9X_EG_STENCIL_KEEP      0ul
#define V9X_EG_STENCIL_ZERO      1ul
#define V9X_EG_STENCIL_REPLACE   2ul
#define V9X_EG_STENCIL_INCR      3ul
#define V9X_EG_STENCIL_DECR      4ul
#define V9X_EG_STENCIL_INVERT    5ul
#define V9X_EG_STENCIL_INCR_WRAP 6ul
#define V9X_EG_STENCIL_DECR_WRAP 7ul

/* Sampler addressing (V_03C000_SQ_TEX_*). */
#define V9X_EG_TEX_WRAP             0ul
#define V9X_EG_TEX_MIRROR           1ul
#define V9X_EG_TEX_CLAMP_LAST_TEXEL 2ul
#define V9X_EG_TEX_MIRROR_ONCE      3ul     /* then the last texel */
#define V9X_EG_TEX_CLAMP_BORDER     6ul
/* SQ_TEX_SAMPLER_WORD0's BORDER_COLOR_TYPE: three colours, or the
 * sampler's own. */
#define V9X_EG_BORDER_TRANS_BLACK  0ul
#define V9X_EG_BORDER_OPAQUE_BLACK 1ul
#define V9X_EG_BORDER_OPAQUE_WHITE 2ul
#define V9X_EG_BORDER_REGISTER     3ul

/* A PM4 stream being built: dwords up to capacity; past it, nothing is
 * written and overflow is set, so a caller checks once at the end. */
struct v9x_eg_pm4 {
    v9x_u32 *dwords;
    v9x_u32 count;
    v9x_u32 capacity;
    v9x_u32 overflow;
    /* Null after v9x_eg_pm4_begin, and every packet is put. Not null: a
     * draw's stream, begun by v9x_eg_3d_default_state and ended by one of
     * the draws, states only what differs from what the card holds; it must
     * then reach the card, or the shadow be forgotten. */
    struct v9x_eg_pm4_shadow *shadow;
};

/*
 * What the card's context registers, pixel shader resources and samplers
 * hold after the streams sent so far, each known when its stamp is epoch.
 *
 * A draw's stream used to clear the state, send the default context, some
 * 230 dwords, and then set its own over it. Its registers' last values are
 * what counts, so with a shadow they are gathered in want, and the draw
 * puts those that differ. A register the default context has and this draw
 * does not set goes back to the default, as the clear had it. One the
 * default context has not is left: the draws that read it set it.
 *
 * now and last are the registers this draw and the one before set, and
 * differ those of now whose last value is not the card's, a bit each; dirty
 * and before the bytes of now and last that are not zero, a bit each. So
 * the draw looks only at differ and at what is in last and not in now. All
 * zeros is a forgotten one.
 */
#define V9X_EG_SHADOW_REGS      1024ul
#define V9X_EG_SHADOW_WORDS     4ul     /* of 32 bits, 8 registers a bit */
#define V9X_EG_SHADOW_BLOCKS    128ul
#define V9X_EG_SHADOW_SLOTS     16ul
#define V9X_EG_SHADOW_RESOURCE  8ul
#define V9X_EG_SHADOW_SAMPLER   3ul

struct v9x_eg_pm4_shadow {
    v9x_u32 known;
    v9x_u32 epoch;
    v9x_u32 have_stamp[V9X_EG_SHADOW_REGS];
    v9x_u32 have[V9X_EG_SHADOW_REGS];
    v9x_u32 want[V9X_EG_SHADOW_REGS];
    v9x_u32 dirty[V9X_EG_SHADOW_WORDS];
    v9x_u32 before[V9X_EG_SHADOW_WORDS];
    v9x_u8 now[V9X_EG_SHADOW_BLOCKS];
    v9x_u8 last[V9X_EG_SHADOW_BLOCKS];
    v9x_u8 differ[V9X_EG_SHADOW_BLOCKS];
    v9x_u32 defaults;                           /* the two below are made */
    v9x_u32 has_default[V9X_EG_SHADOW_REGS];
    v9x_u32 value[V9X_EG_SHADOW_REGS];
    v9x_u32 resource_stamp[V9X_EG_SHADOW_SLOTS];
    v9x_u32 resource[V9X_EG_SHADOW_SLOTS * V9X_EG_SHADOW_RESOURCE];
    v9x_u32 sampler_stamp[V9X_EG_SHADOW_SLOTS];
    v9x_u32 sampler[V9X_EG_SHADOW_SLOTS * V9X_EG_SHADOW_SAMPLER];
};

/* The next stream states everything again. */
void v9x_eg_pm4_shadow_forget(struct v9x_eg_pm4_shadow *shadow);

void v9x_eg_pm4_begin(struct v9x_eg_pm4 *stream, v9x_u32 *buffer,
                      v9x_u32 capacity);
void v9x_eg_pm4_put(struct v9x_eg_pm4 *stream, v9x_u32 value);
/* SET_CONFIG_REG or SET_CONTEXT_REG of count consecutive registers from
 * offset. A register outside the packet's range, or no values, sets
 * overflow and writes nothing. */
void v9x_eg_pm4_set_config(struct v9x_eg_pm4 *stream, v9x_u32 offset,
                           const v9x_u32 *values, v9x_u32 count);
void v9x_eg_pm4_set_context(struct v9x_eg_pm4 *stream, v9x_u32 offset,
                            const v9x_u32 *values, v9x_u32 count);
void v9x_eg_pm4_set_config1(struct v9x_eg_pm4 *stream, v9x_u32 offset,
                            v9x_u32 value);
void v9x_eg_pm4_set_context1(struct v9x_eg_pm4 *stream, v9x_u32 offset,
                             v9x_u32 value);
/* cp_set_surface_sync, Evergreen form. size 0xffffffff syncs everything
 * (CP_COHER_SIZE all ones, base 0); otherwise size bytes from the 40-bit
 * address whose bits 39:32 are address_high. */
void v9x_eg_pm4_surface_sync(struct v9x_eg_pm4 *stream, v9x_u32 actions,
                             v9x_u32 size, v9x_u32 address_high,
                             v9x_u32 address);
/* Type-2 padding to the next V9X_EG_CP_ALIGN_DWORDS boundary. */
void v9x_eg_pm4_pad(struct v9x_eg_pm4 *stream);

/*
 * evergreen_gpu_init's register writes for Cedar, in order: each register
 * is written (value read & keep) | set, where keep is zero for a plain
 * write. The CP must be halted. GB_BACKEND_MAP is 0 (one render backend);
 * DMIF_, HDP_ and DMA_TILING_CONFIG keep the BIOS's values, which the
 * display, the host path and the running DMA engine use.
 */
struct v9x_eg_reg_update {
    v9x_u32 offset;
    v9x_u32 keep;
    v9x_u32 set;
};
#define V9X_EG_CEDAR_GPU_INIT_COUNT 45u
extern const struct v9x_eg_reg_update
    v9x_eg_cedar_gpu_init[V9X_EG_CEDAR_GPU_INIT_COUNT];
/* Caicos's: Cedar's writes in the same order without SMX_SAR_CTL0, which
 * evergreen_gpu_init writes only up to SUMO2, and with 128 PS threads
 * where Cedar has 96. Linux's numbers are otherwise Cedar's. */
#define V9X_EG_CAICOS_GPU_INIT_COUNT 44u
extern const struct v9x_eg_reg_update
    v9x_eg_caicos_gpu_init[V9X_EG_CAICOS_GPU_INIT_COUNT];

/* Juniper's: Cedar's writes in Cedar's order with Juniper's numbers (4
 * pipes, 4 backends, 10 SIMDs, 248 threads, 512 stack entries, a vertex
 * cache, golden GB_ADDR_CONFIG 02010002) and the backend map for four
 * enabled backends. */
#define V9X_EG_JUNIPER_GPU_INIT_COUNT 45u
extern const struct v9x_eg_reg_update
    v9x_eg_juniper_gpu_init[V9X_EG_JUNIPER_GPU_INIT_COUNT];

/* Redwood's: Juniper's table with Redwood's numbers where they differ (2
 * backends, so the backend map for two, and 256 stack entries, Cedar's
 * 42 a stage). Not yet run on a card. */
#define V9X_EG_REDWOOD_GPU_INIT_COUNT 45u
extern const struct v9x_eg_reg_update
    v9x_eg_redwood_gpu_init[V9X_EG_REDWOOD_GPU_INIT_COUNT];

/* Turks's (BTC): Redwood's table less SMX_SAR_CTL0, which Linux writes
 * only up to CHIP_SUMO2, as Caicos's omits it. Linux's CHIP_TURKS numbers
 * are otherwise Redwood's but for 6 SIMDs, written nowhere here. Not yet
 * run on a card. */
#define V9X_EG_TURKS_GPU_INIT_COUNT 44u
extern const struct v9x_eg_reg_update
    v9x_eg_turks_gpu_init[V9X_EG_TURKS_GPU_INIT_COUNT];

/* The Evergreen chips whose state differs: the HAL picks by the engine's
 * V9X_DD_ENGINE_CAP_EG_CAICOS, _EG_JUNIPER and _EG_REDWOOD, and Turks by
 * its PCI id (V9X_DD_ENGINE.pci_device, 1002:675D), every cap bit being
 * taken. */
#define V9X_EG_CHIP_CEDAR   0ul
#define V9X_EG_CHIP_CAICOS  1ul
#define V9X_EG_CHIP_JUNIPER 2ul
#define V9X_EG_CHIP_REDWOOD 3ul
#define V9X_EG_CHIP_TURKS   4ul

/* ME_INITIALIZE for the chip's hardware contexts (4, Juniper, Redwood and
 * Turks 8): 7 dwords. */
#define V9X_EG_ME_INITIALIZE_DWORDS 7ul
void v9x_eg_3d_me_initialize(struct v9x_eg_pm4 *stream, v9x_u32 chip);
/* evergreen_cp_start after ME_INITIALIZE: the clear-state preamble. */
void v9x_eg_3d_preamble(struct v9x_eg_pm4 *stream);
/* The same preamble around another default context (dwords of PM4), for
 * a chip whose clear state is not Evergreen's: cayman_cp_start sends the
 * same packets around cayman_default_state (cm_3d.c). */
void v9x_eg_3d_preamble_context(struct v9x_eg_pm4 *stream,
                                const v9x_u32 *context, v9x_u32 dwords);
/* Linux 3.9 set_default_state after its SQ block: CONTEXT_CONTROL, the
 * vertex base, sampler 0, MODE_CONTROL and the default context inline.
 * v9x_eg_3d_default_state ends with this; Cayman's has no SQ block and
 * its own context (cm_3d.c). */
void v9x_eg_3d_default_state_tail(struct v9x_eg_pm4 *stream,
                                  const v9x_u32 *context, v9x_u32 dwords);
/* Linux 3.9's set_default_state for chip (V9X_EG_CHIP_*), the default
 * context state inline: CLEAR_STATE, the SQ resource split, CONTEXT_CONTROL,
 * sampler 0 and Evergreen's default context. The SQ thread split differs
 * between the chips, and Juniper's vertex cache and stack entries. */
void v9x_eg_3d_default_state(struct v9x_eg_pm4 *stream, v9x_u32 chip);

/*
 * One batch's state. GPU addresses are 256-byte aligned; pitches are in
 * elements and multiples of 8; the scissor's right and bottom are
 * exclusive. has_depth and has_texture say whether there is a depth buffer
 * and a texture: zero is a valid GPU address, where the heap starts on
 * M-BXMFA8, so it cannot mean "none". The vertex buffer is resource 0 of
 * the fetch shader slots. The *_gpu fields are bits 31:0 of each address;
 * gpu_high is bits 39:32 of all of them, which share one 4 GiB span of
 * VRAM: 0 on M-BXMFA8's Cedar, 0Fh on M-D7TFW4's Caicos.
 */
#define V9X_EG_INTERPOLANTS_MAX     3ul
/* CB_TARGET_MASK's target-0 bits: x, y and z are B, G and R in memory
 * order. */
#define V9X_EG_CHANNEL_BLUE         0x1ul
#define V9X_EG_CHANNEL_GREEN        0x2ul
#define V9X_EG_CHANNEL_RED          0x4ul
struct v9x_eg_3d_state {
    v9x_u32 target_gpu;
    v9x_u32 target_pitch;
    v9x_u32 target_height;
    v9x_u32 target_format;       /* V9X_EG_COLOR_5_6_5 or _8_8_8_8 */
    /* Nonzero writes the target's alpha (its fourth channel); zero leaves
     * it, which an XRGB8888 target's X byte needs. */
    v9x_u32 write_alpha;
    /* Colour channels not written, V9X_EG_CHANNEL_*: an OpenGL write
     * mask. Zero writes all of them. */
    v9x_u32 masked_channels;
    v9x_u32 scissor_left;
    v9x_u32 scissor_top;
    v9x_u32 scissor_right;
    v9x_u32 scissor_bottom;
    v9x_u32 has_depth;
    v9x_u32 depth_gpu;           /* 1D tiled */
    /* Nonzero: 24-bit depth in the low bits of 32-bit cells. Zero: Z16. */
    v9x_u32 depth_32;
    v9x_u32 depth_pitch;         /* pixels */
    v9x_u32 depth_height;        /* a multiple of 8 */
    v9x_u32 depth_control;       /* v9x_eg_3d_depth_control, _stencil */
    /* Nonzero: an 8-bit stencil plane, 1D tiled and of the depth's pitch
     * and height, at stencil_gpu; the reference and the two masks. */
    v9x_u32 has_stencil;
    v9x_u32 stencil_gpu;
    v9x_u32 stencil_ref;
    v9x_u32 stencil_mask;
    v9x_u32 stencil_write_mask;
    /* Nonzero: a polygon offset, front and back alike: the scale and the
     * units as floats' bits, and the depth's bits negated, as a byte. */
    v9x_u32 poly_offset;
    v9x_u32 poly_scale;
    v9x_u32 poly_units;
    v9x_u32 poly_db_bits;
    v9x_u32 blend_control;       /* v9x_eg_3d_blend, _comb */
    /* Nonzero: the constant colour, floats' bits, blue first as the
     * fixed-function shaders export. */
    v9x_u32 blend_constant;
    v9x_u32 blend_color[4];
    v9x_u32 alpha_test_control;  /* v9x_eg_3d_alpha_test */
    v9x_u32 alpha_ref;           /* a float's bits */
    v9x_u32 perspective;         /* nonzero: rhw in w, perspective-correct */
    v9x_u32 pixel_centre_half;   /* nonzero: centres at +0.5 */
    v9x_u32 vs_gpu;
    v9x_u32 vs_gprs;
    v9x_u32 ps_gpu;
    v9x_u32 ps_gprs;
    v9x_u32 interpolants;        /* 1 to V9X_EG_INTERPOLANTS_MAX */
    v9x_u32 kill;                /* nonzero: the PS may kill pixels */
    v9x_u32 ps_depth;            /* nonzero: it exports the depth */
    v9x_u32 ps_stack;            /* the entries its flow control needs */
    v9x_u32 has_texture;
    v9x_u32 texture_gpu;
    v9x_u32 texture_width;
    v9x_u32 texture_height;
    v9x_u32 texture_pitch;
    v9x_u32 texture_format;      /* V9X_EG_COLOR_5_6_5, _1_5_5_5, _4_4_4_4
                                    or _8_8_8_8 */
    /* Nonzero: the texture's fourth field is not alpha (an XRGB8888
     * texture), so W reads the constant 1, as a 565 texture's always
     * does. */
    v9x_u32 texture_opaque;
    v9x_u32 sampler_word0;       /* v9x_eg_3d_sampler, _aniso, _border */
    v9x_u32 lod_bias;            /* signed 5.8 fixed point, 14 bits */
    v9x_u32 border[4];           /* BORDER_REGISTER's, blue first */
    /* 1 for a single level (linear general, 64-byte rows); more for a
     * chain laid out by v9x_eg_3d_mip_layout, level 1 at mip_gpu, sampled
     * with mip_filter (V9X_EG_MIP_*) over LODs 0 to levels - 1. */
    v9x_u32 texture_levels;
    v9x_u32 texture_mip_gpu;
    v9x_u32 mip_filter;
    v9x_u32 vertex_gpu;
    v9x_u32 vertex_stride;
    v9x_u32 vertex_bytes;
    v9x_u32 gpu_high;
    /* Nonzero on a part with a vertex cache (Juniper): the vertices are
     * synced through it, as Linux 3.9's set_vtx_resource does. */
    v9x_u32 vertex_cache;
    /* Nonzero: the vertices are v9x_eg_3d_build_vertex's, and vertex_gpu,
     * _stride and _bytes unused. */
    v9x_u32 own_vertices;
};

/* Register words. func is V9X_EG_FUNC_*; factors V9X_EG_BLEND_*. */
v9x_u32 v9x_eg_3d_depth_control(v9x_u32 enable, v9x_u32 write,
                                v9x_u32 func);
v9x_u32 v9x_eg_3d_blend(v9x_u32 enable, v9x_u32 src, v9x_u32 dst);
/* These add bits to the words above and below: V9X_EG_COMB_* to a blend; to
 * a depth control the stencil test (V9X_EG_FUNC_* and V9X_EG_STENCIL_*), or
 * with back that of the back faces, when they have their own; to a sampler
 * the anisotropic filters, ratio 1 to 4 for 2x to 16x, and its border's
 * type. */
v9x_u32 v9x_eg_3d_blend_comb(v9x_u32 comb);
v9x_u32 v9x_eg_3d_stencil(v9x_u32 back, v9x_u32 func, v9x_u32 fail,
                          v9x_u32 zfail, v9x_u32 pass);
v9x_u32 v9x_eg_3d_sampler_aniso(v9x_u32 ratio);
v9x_u32 v9x_eg_3d_sampler_border(v9x_u32 type);
v9x_u32 v9x_eg_3d_alpha_test(v9x_u32 enable, v9x_u32 func);
v9x_u32 v9x_eg_3d_sampler(v9x_u32 mag_bilinear, v9x_u32 min_bilinear,
                          v9x_u32 clamp_u, v9x_u32 clamp_v);

/*
 * A texture row is a whole number of 64 bytes: measured on M-BXMFA8
 * (V9XEG3D /d3d1555, boot 20), rows of 32, 48, 80 and 96 bytes read
 * every odd row wrong, while 64, 128 and 192 bytes were exact, in 1555
 * and in 8888 alike. The pitch, in texels, of a texture `width` texels
 * wide in a V9X_EG_COLOR_* format; 0 for a format not sampled here. A
 * DXT texture's is whole tiles (below), 32 texels.
 */
#define V9X_EG_TEXTURE_ROW_ALIGN 64ul
v9x_u32 v9x_eg_3d_texture_pitch(v9x_u32 format, v9x_u32 width);

/*
 * A mip chain as the sampler addresses it: linear aligned, every level's
 * pitch its width rounded up to MAX(64, 256 / bytes per texel) texels, its
 * rows unpadded, the levels one after another, level 0 at the base and
 * level 1 at MIP_ADDRESS. That is Linux evergreen_cs.c's sizing, and
 * V9XEG3D /d3dmip read every level of a 32x32 8888 chain exactly at it on
 * M-BXMFA8 (boot 23, docs\decisions\2026-10-27-cedar-texture-pitch-and-
 * 565-alpha.md). levels counts level 0, and each level halves to 1. Fills
 * offsets (bytes from the base) and pitches (texels) for each level and
 * the chain's bytes; 1, or 0 for a format not sampled here, more levels
 * than the edges allow, or more than V9X_EG_MIP_LEVELS_MAX.
 *
 * A DXT chain's levels are 1D tiled, each its blocks rounded up to whole
 * tiles both ways and end to end, level 1 at MIP_ADDRESS; its sides must
 * be powers of two.
 */
#define V9X_EG_MIP_LEVELS_MAX 13u
int v9x_eg_3d_mip_layout(v9x_u32 format, v9x_u32 width, v9x_u32 height,
                         v9x_u32 levels, v9x_u32 *offsets,
                         v9x_u32 *pitches, v9x_u32 *total_bytes);
/* The same with rows of at least row_bytes in place of 256: R6xx and R7xx
 * take them from GB_TILING_CONFIG's group size (r6_3d.h,
 * v9x_r6_3d_group_bytes). */
int v9x_eg_3d_mip_layout_rows(v9x_u32 row_bytes, v9x_u32 format,
                              v9x_u32 width, v9x_u32 height, v9x_u32 levels,
                              v9x_u32 *offsets, v9x_u32 *pitches,
                              v9x_u32 *total_bytes);

/*
 * A cube map of side x side texels: linear aligned like a chain, whatever
 * its levels, each level its faces one after another from +X in
 * D3DCUBEMAP_FACES order, level 1 at MIP_ADDRESS. With more than one level
 * a level takes eight faces' room, as GCN's does (vi_3d.h,
 * v9x_vi_3d_cube_slots). Fills each level's offset, the bytes from one of
 * its faces to the next, and its pitch in texels; 1, or 0 for what
 * v9x_eg_3d_mip_layout refuses.
 */
#define V9X_EG_CUBE_FACES 6ul
int v9x_eg_3d_cube_layout(v9x_u32 format, v9x_u32 side, v9x_u32 levels,
                          v9x_u32 *offsets, v9x_u32 *slices,
                          v9x_u32 *pitches, v9x_u32 *total_bytes);

/*
 * A volume, linear aligned: each level its slices one after another, of
 * the pitch and rows v9x_eg_3d_mip_layout gives a level of that width and
 * height, level 1 at MIP_ADDRESS (Linux evergreen_cs.c,
 * evergreen_cs_track_validate_texture). The sides are powers of two. Fills
 * each level's offset, a slice's bytes and its pitch in texels; 0 for DXT
 * and for more levels than the sides allow.
 */
int v9x_eg_3d_volume_layout(v9x_u32 format, v9x_u32 width, v9x_u32 height,
                            v9x_u32 depth, v9x_u32 levels, v9x_u32 *offsets,
                            v9x_u32 *slices, v9x_u32 *pitches,
                            v9x_u32 *total_bytes);

/*
 * DXT textures, 1D_TILED_THIN1 as V9XEG3D /bcmap read them on the HD 5450
 * (docs\decisions\2026-12-28-terascale-ps11-step7-dxt.md): 8 x 8 blocks a
 * tile, tiles in rows, and a tile's blocks in the display order, not GCN's
 * Morton order. From bit 0 the block's number in its tile is x0 y0 x1 x2
 * y1 y2 for 8-byte blocks and y0 x0 x1 x2 y1 y2 for 16-byte ones. Linear
 * aligned, the sampler read none of the blocks by rows.
 */
#define V9X_EG_BC_TILE_BLOCKS 8ul
#define V9X_EG_BC_TILE_TEXELS 32ul
/* Block (bx, by)'s bytes from its level's start; pitch_blocks is whole
 * tiles. */
v9x_u32 v9x_eg_3d_bc_block_offset(v9x_u32 block_bytes, v9x_u32 pitch_blocks,
                                  v9x_u32 bx, v9x_u32 by);
/* across x down blocks between the tiles, from block (bx, by), and rows of
 * blocks linear_pitch bytes apart; into the tiles when to_tiled. */
void v9x_eg_3d_bc_copy(v9x_u32 *tiled, v9x_u32 *linear, v9x_u32 linear_pitch,
                       v9x_u32 block_bytes, v9x_u32 pitch_blocks, v9x_u32 bx,
                       v9x_u32 by, v9x_u32 across, v9x_u32 down,
                       v9x_u32 to_tiled);

/* SQ_TEX_SAMPLER_WORD0's MIP_FILTER (bits 16:15). */
#define V9X_EG_MIP_NONE   0ul
#define V9X_EG_MIP_POINT  1ul
#define V9X_EG_MIP_LINEAR 2ul

/* The batch's state after v9x_eg_3d_default_state. INVALID_ARGUMENT for a
 * state the hardware cannot take as given, with nothing written. */
v9x_status v9x_eg_3d_build_state(const struct v9x_eg_3d_state *state,
                                 struct v9x_eg_pm4 *stream);

/*
 * What a translated pixel shader (ts_ps11.h) adds to a batch, sent after
 * v9x_eg_3d_build_state, whose values for the same registers it replaces:
 * the vertex shader's exports, each pixel shader input the export the
 * program names, its textures, and constant buffer 0.
 *
 * Such a shader has red in x and blue in z, as Direct3D's registers do,
 * where the fixed-function ones keep memory order. So a texture's x and z
 * are exchanged as it is sampled and the target's as it is written
 * (COMP_SWAP: ALT for 8888, STD_REV for 565, r600_translate_colorswap's).
 */
#define V9X_EG_PS11_STAGES          16ul   /* DirectX 9's; 8 has 4 */
#define V9X_EG_PS11_INPUTS_MAX      11ul
#define V9X_EG_CONSTANTS_ALIGN      256ul
struct v9x_eg_3d_texture {
    v9x_u32 gpu;
    v9x_u32 width;
    v9x_u32 height;
    v9x_u32 pitch;
    v9x_u32 format;         /* V9X_EG_COLOR_* or V9X_EG_FORMAT_BC* */
    v9x_u32 opaque;         /* nonzero: the fourth field is not alpha */
    v9x_u32 sampler_word0;  /* v9x_eg_3d_sampler, _aniso, _border */
    v9x_u32 lod_bias;       /* v9x_eg_3d_state's */
    v9x_u32 border[4];      /* the same, but red first */
    /* As v9x_eg_3d_state's texture_levels, texture_mip_gpu and
     * mip_filter. */
    v9x_u32 levels;
    v9x_u32 mip_gpu;
    v9x_u32 mip_filter;
    /* Texels read as signed, -1 to 1, the low byte red: 8_8 (V8U8) and
     * 8_8_8_8 (Q8W8V8U8). */
    v9x_u32 snorm;
    /* A cube map laid out by v9x_eg_3d_cube_layout. */
    v9x_u32 cube;
    /* A volume's slices, laid out by v9x_eg_3d_volume_layout; or 0. */
    v9x_u32 depth;
};
struct v9x_eg_3d_ps11 {
    v9x_u32 export_count;   /* the vertex shader's, export n semantic n */
    v9x_u32 input_count;
    v9x_u8 input[V9X_EG_PS11_INPUTS_MAX];   /* the export each input is */
    v9x_u32 textures;       /* bit N: stage N has a texture */
    struct v9x_eg_3d_texture texture[V9X_EG_PS11_STAGES];
    v9x_u32 constants_gpu;  /* 256-byte aligned */
    v9x_u32 constants_bytes;
    /* Nonzero: the register the pixel's position, or the sign of its
     * triangle's facing, is loaded in, plus one. */
    v9x_u32 position;
    v9x_u32 face;
};
/* state is the one v9x_eg_3d_build_state was given. INVALID_ARGUMENT, with
 * nothing written, for what the hardware cannot take. */
v9x_status v9x_eg_3d_build_ps11(const struct v9x_eg_3d_state *state,
                                const struct v9x_eg_3d_ps11 *ps11,
                                struct v9x_eg_pm4 *stream);
/*
 * What an application's vertex shader (ts_vs.h) adds, sent last: its
 * vertex buffers and constants, and the card's own clipping, division and
 * viewport, which every other batch has off, its vertices being placed.
 */
#define V9X_EG_VERTEX_BUFFERS       17ul
#define V9X_EG_VERTEX_STRIDE_MAX    2047ul
#define V9X_EG_PRIM_LINE_LIST       2ul
#define V9X_EG_PRIM_LINE_STRIP      3ul
#define V9X_EG_PRIM_TRIANGLE_LIST   4ul
#define V9X_EG_PRIM_TRIANGLE_FAN    5ul
#define V9X_EG_PRIM_TRIANGLE_STRIP  6ul
struct v9x_eg_3d_vertex {
    v9x_u32 buffers;            /* bit n: buffer n is read */
    struct {
        v9x_u32 gpu;            /* dword aligned */
        v9x_u32 stride;         /* bytes; 0 reads every vertex alike */
        v9x_u32 bytes;
    } buffer[V9X_EG_VERTEX_BUFFERS];
    v9x_u32 constants_gpu;      /* 256-byte aligned */
    v9x_u32 constants_bytes;    /* 0: it reads none */
    /* Floats' bits: x's scale and offset, y's and z's, and z's range. */
    v9x_u32 viewport[6];
    v9x_u32 z_range[2];
    v9x_u32 z_clip;             /* nonzero: cut at the near and far planes */
    v9x_u32 cull;               /* D3DCULL: 2 clockwise, 3 the other */
    v9x_u32 flat;               /* nonzero: exports 0 and 1 are the first
                                 * vertex's */
    v9x_u32 primitive;          /* V9X_EG_PRIM_* */
    v9x_u32 count;              /* vertices, or indices */
    v9x_u32 indexed;            /* nonzero: 16-bit ones, at index_gpu */
    v9x_u32 index_gpu;
    /* User clip planes, 6 at most, each as floats' bits in clip space:
     * what gives less than 0 against one is cut, z_clip or not. */
    v9x_u32 planes;
    v9x_u32 plane[6][4];
};
/* After v9x_eg_3d_build_ps11, with the same state and ps11.
 * INVALID_ARGUMENT, with nothing written, for what the hardware cannot
 * take. */
v9x_status v9x_eg_3d_build_vertex(const struct v9x_eg_3d_state *state,
                                  const struct v9x_eg_3d_ps11 *ps11,
                                  const struct v9x_eg_3d_vertex *vertex,
                                  struct v9x_eg_pm4 *stream);
void v9x_eg_3d_draw_vertex(struct v9x_eg_pm4 *stream,
                           const struct v9x_eg_3d_vertex *vertex,
                           v9x_u32 gpu_high);
/* A triangle list of vertex_count vertices from the bound buffer. */
void v9x_eg_3d_draw(struct v9x_eg_pm4 *stream, v9x_u32 vertex_count);
/* The colour and depth caches flushed to memory, and the texture cache
 * invalidated, over all of it. */
void v9x_eg_3d_flush(struct v9x_eg_pm4 *stream);
/* SCRATCH_REG0 written through the ring once what precedes it is done. */
void v9x_eg_3d_fence(struct v9x_eg_pm4 *stream, v9x_u32 value);
/* value written to memory once what precedes it has left the pipe and the
 * colour and depth caches are flushed (evergreen_fence_ring_emit). */
void v9x_eg_3d_fence_memory(struct v9x_eg_pm4 *stream, v9x_u32 gpu_high,
                            v9x_u32 gpu_low, v9x_u32 value);

#endif
