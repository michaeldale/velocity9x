/*
 * Haswell (Gen7.5) render-engine command and state encoding. See
 * include\velocity9x\intel_hsw_3d.h for scope and sources.
 */
#include "velocity9x/intel_hsw_3d.h"
#include "velocity9x/intel_hsw_eu.h"
#include "velocity9x/hsw_blt_pack.h"

/* A GFXPIPE header: type 3 in 31:29, then subtype 28:27, opcode 26:24,
 * sub-opcode 23:16, and DWord Length (total - 2) in 7:0 (Vol 2b). */
#define V9X_HSW_GFXPIPE ((v9x_u32)0x60000000ul)

/* MI commands, type 0: opcode in 28:23 (Vol 2b). */
#define V9X_HSW_MI_NOOP             ((v9x_u32)0x00000000ul)
#define V9X_HSW_MI_BATCH_BUFFER_END ((v9x_u32)(0x0aul << 23))
#define V9X_HSW_MI_STORE_DATA_IMM   ((v9x_u32)(0x20ul << 23))
#define V9X_HSW_MI_LOAD_REGISTER_IMM ((v9x_u32)(0x22ul << 23))
/* INSTPM and its Constant Buffer Address Offset Disable, bit 6 (masked). */
#define V9X_HSW_INSTPM             ((v9x_u32)0x000020c0ul)
#define V9X_HSW_INSTPM_CB_ABSOLUTE ((v9x_u32)0x00000040ul)
#define V9X_HSW_MI_BATCH_BUFFER_START ((v9x_u32)(0x31ul << 23))
#define V9X_HSW_MI_USE_GGTT         ((v9x_u32)0x00400000ul) /* bit 22 */

/* Variable-length commands are 1 + per * n dwords. */
#define V9X_HSW_VARIABLE ((v9x_u8)0u)
#define V9X_HSW_VB_DWORDS ((v9x_u32)4ul)
#define V9X_HSW_VE_DWORDS ((v9x_u32)2ul)
#define V9X_HSW_VB_MAX    ((v9x_u8)33u)
#define V9X_HSW_VE_MAX    ((v9x_u8)34u)

struct v9x_hsw_command {
    v9x_u8 subtype;
    v9x_u8 opcode;
    v9x_u8 subop;
    v9x_u8 total;   /* fixed total dwords, or V9X_HSW_VARIABLE */
};

/*
 * Index = V9X_HSW_CMD_*. Subtype, opcode and sub-opcode from each
 * command's DWord 0 table in Vol 2b; total = DWord Length default + 2.
 * PIPELINE_SELECT is GFXPIPE_SINGLE_DW and has no length field.
 * 3DSTATE_MULTISAMPLE's default length is not printed in Vol 2b; its 4
 * dwords are from Vol 7's render context table.
 */
static const struct v9x_hsw_command v9x_hsw_commands[V9X_HSW_CMD_COUNT] = {
    { 1u, 1u, 0x04u, 1u },   /* PIPELINE_SELECT */
    { 0u, 1u, 0x01u, 10u },  /* STATE_BASE_ADDRESS */
    { 0u, 1u, 0x02u, 2u },   /* STATE_SIP */
    { 3u, 1u, 0x12u, 2u },   /* 3DSTATE_PUSH_CONSTANT_ALLOC_VS */
    { 3u, 1u, 0x13u, 2u },   /* _HS */
    { 3u, 1u, 0x14u, 2u },   /* _DS */
    { 3u, 1u, 0x15u, 2u },   /* _GS */
    { 3u, 1u, 0x16u, 2u },   /* _PS */
    { 3u, 0u, 0x30u, 2u },   /* 3DSTATE_URB_VS */
    { 3u, 0u, 0x31u, 2u },   /* _HS */
    { 3u, 0u, 0x32u, 2u },   /* _DS */
    { 3u, 0u, 0x33u, 2u },   /* _GS */
    { 3u, 0u, 0x10u, 6u },   /* 3DSTATE_VS */
    { 3u, 0u, 0x1bu, 7u },   /* 3DSTATE_HS */
    { 3u, 0u, 0x1cu, 4u },   /* 3DSTATE_TE */
    { 3u, 0u, 0x1du, 6u },   /* 3DSTATE_DS */
    { 3u, 0u, 0x11u, 7u },   /* 3DSTATE_GS */
    { 3u, 0u, 0x1eu, 3u },   /* 3DSTATE_STREAMOUT */
    { 3u, 0u, 0x12u, 4u },   /* 3DSTATE_CLIP */
    { 3u, 0u, 0x13u, 7u },   /* 3DSTATE_SF */
    { 3u, 0u, 0x1fu, 14u },  /* 3DSTATE_SBE */
    { 3u, 0u, 0x14u, 3u },   /* 3DSTATE_WM */
    { 3u, 0u, 0x20u, 8u },   /* 3DSTATE_PS */
    { 3u, 0u, 0x08u, V9X_HSW_VARIABLE }, /* 3DSTATE_VERTEX_BUFFERS */
    { 3u, 0u, 0x09u, V9X_HSW_VARIABLE }, /* 3DSTATE_VERTEX_ELEMENTS */
    { 3u, 3u, 0x00u, 7u },   /* 3DPRIMITIVE */
    { 3u, 2u, 0x00u, 5u },   /* PIPE_CONTROL */
    { 3u, 1u, 0x00u, 4u },   /* 3DSTATE_DRAWING_RECTANGLE */
    { 3u, 0u, 0x23u, 2u },   /* 3DSTATE_VIEWPORT_STATE_POINTERS_CC */
    { 3u, 0u, 0x21u, 2u },   /* 3DSTATE_VIEWPORT_STATE_POINTERS_SF_CLIP */
    { 3u, 0u, 0x0fu, 2u },   /* 3DSTATE_SCISSOR_STATE_POINTERS */
    { 3u, 0u, 0x24u, 2u },   /* 3DSTATE_BLEND_STATE_POINTERS */
    { 3u, 0u, 0x25u, 2u },   /* 3DSTATE_DEPTH_STENCIL_STATE_POINTERS */
    { 3u, 0u, 0x0eu, 2u },   /* 3DSTATE_CC_STATE_POINTERS */
    { 3u, 0u, 0x2au, 2u },   /* 3DSTATE_BINDING_TABLE_POINTERS_PS */
    { 3u, 0u, 0x2fu, 2u },   /* 3DSTATE_SAMPLER_STATE_POINTERS_PS */
    { 3u, 0u, 0x05u, 7u },   /* 3DSTATE_DEPTH_BUFFER */
    { 3u, 1u, 0x0du, 4u },   /* 3DSTATE_MULTISAMPLE */
    { 3u, 0u, 0x18u, 2u },   /* 3DSTATE_SAMPLE_MASK */
    { 3u, 0u, 0x17u, 7u },   /* 3DSTATE_CONSTANT_PS */
    { 3u, 0u, 0x07u, 3u },   /* 3DSTATE_HIER_DEPTH_BUFFER */
    { 3u, 0u, 0x06u, 3u },   /* 3DSTATE_STENCIL_BUFFER */
    { 3u, 0u, 0x04u, 3u },   /* 3DSTATE_CLEAR_PARAMS */
    { 3u, 0u, 0x0au, 3u },   /* 3DSTATE_INDEX_BUFFER */
    { 3u, 0u, 0x15u, 7u },   /* 3DSTATE_CONSTANT_VS (Vol 2b p766-767) */
    { 3u, 0u, 0x26u, 2u }    /* 3DSTATE_BINDING_TABLE_POINTERS_VS */
};

/* The chip the builders target, and the dword Ivy Bridge's workaround
 * PIPE_CONTROLs write (intel_hsw_3d.h). */
static v9x_u8 v9x_hsw_3d_chip = V9X_HSW_3D_CHIP_HASWELL;
static v9x_u32 v9x_hsw_3d_wa_address = 0ul;

v9x_status v9x_intel_hsw_3d_set_chip(v9x_u8 chip,
                                     v9x_u32 workaround_address)
{
    if (chip != V9X_HSW_3D_CHIP_HASWELL &&
        chip != V9X_HSW_3D_CHIP_IVYBRIDGE) {
        return V9X_STATUS_INVALID_ARGUMENT;
    }
    if (chip == V9X_HSW_3D_CHIP_IVYBRIDGE &&
        (workaround_address == 0ul || (workaround_address & 7ul) != 0ul)) {
        return V9X_STATUS_INVALID_ARGUMENT;
    }
    v9x_hsw_3d_chip = chip;
    v9x_hsw_3d_wa_address = workaround_address;
    return V9X_STATUS_OK;
}

static int v9x_hsw_3d_is_ivb(void)
{
    return v9x_hsw_3d_chip == V9X_HSW_3D_CHIP_IVYBRIDGE;
}

/* The MOCS each class of surface is given (V9X_HSW_MOCS_*): 0, the PTE's,
 * unless a measurement mask said otherwise (v9x_intel_hsw_set_omit). */
static v9x_u32 v9x_hsw_mocs_depth;
static v9x_u32 v9x_hsw_mocs_tex;
static v9x_u32 v9x_hsw_mocs_vb;
static v9x_u32 v9x_hsw_mocs_state;
static v9x_u32 v9x_hsw_mocs_rt;
/* V9X_HSW_PS_THREADS_204: GT2's 204 PS threads, not 64 (v9x_hsw_ps_simd8). */
static int v9x_hsw_ps_threads_204;
/* V9X_HSW_URB_*, measuring: the VS URB entries, 0 for the shipped 64. */
static v9x_u16 v9x_hsw_urb_entries;
static int v9x_hsw_rt_tile_x;
static int v9x_hsw_draw_twice;
static int v9x_hsw_tex_tile_y;
/* Set while v9x_intel_hsw_draw_workload_open builds: the batch's end is left
 * to v9x_intel_hsw_draw_close. */
static int v9x_hsw_leave_open;
/* The next draw's own vertex format (v9x_intel_hsw_fvf_source), or null. */
static const struct v9x_hsw_fvf *v9x_hsw_fvf_next;

/* 3DSTATE_VS's URB read length for the next draw's vertices: a vertex
 * shader's elements, half their count rounded up; the wide or sized
 * point form's four; else the T&L kernel's. */
static v9x_u8 v9x_hsw_vs_read_length(void);
/* V9X_HSW_PS_SIMD16: the fixed-function kernels run 16 wide. */
static int v9x_hsw_ps16;

/* GT1's thread limits, Ivy Bridge's or Haswell's (intel_hsw_3d.h). */
static int v9x_hsw_3d_gt1 = 0;

void v9x_intel_hsw_3d_set_gt1(int gt1)
{
    v9x_hsw_3d_gt1 = gt1 != 0;
}

static int v9x_hsw_3d_is_ivb_gt1(void)
{
    return v9x_hsw_3d_is_ivb() && v9x_hsw_3d_gt1;
}

void v9x_intel_hsw_batch_init(struct v9x_hsw_batch *batch, v9x_u32 *dw,
                              v9x_u32 capacity)
{
    if (batch == 0) {
        return;
    }
    batch->dw = dw;
    batch->capacity = dw != 0 ? capacity : 0ul;
    batch->used = 0ul;
    batch->overflow = 0u;
    batch->pc_since_cs_stall = 0u;
}

/* Reserve count dwords; on overflow the batch is marked and left as it
 * was, so a short buffer never holds half a command. */
static v9x_u32 *v9x_hsw_reserve(struct v9x_hsw_batch *batch, v9x_u32 count)
{
    v9x_u32 *at;

    if (batch == 0 || batch->dw == 0 || batch->overflow != 0u ||
        count > batch->capacity - batch->used) {
        if (batch != 0) {
            batch->overflow = 1u;
        }
        return 0;
    }
    at = batch->dw + batch->used;
    batch->used += count;
    return at;
}

v9x_status v9x_intel_hsw_3d_header(v9x_u16 command, v9x_u32 total_dwords,
                                   v9x_u32 *header)
{
    const struct v9x_hsw_command *cmd;

    if (header == 0 || command >= V9X_HSW_CMD_COUNT) {
        return V9X_STATUS_INVALID_ARGUMENT;
    }
    cmd = &v9x_hsw_commands[command];
    if (cmd->total != V9X_HSW_VARIABLE && total_dwords != cmd->total) {
        return V9X_STATUS_INVALID_ARGUMENT;
    }
    *header = V9X_HSW_GFXPIPE | ((v9x_u32)cmd->subtype << 27) |
              ((v9x_u32)cmd->opcode << 24) | ((v9x_u32)cmd->subop << 16);
    if (cmd->total == 1u) {
        return V9X_STATUS_OK;
    }
    if (total_dwords < 2ul || total_dwords - 2ul > 0xfful) {
        return V9X_STATUS_INVALID_ARGUMENT;
    }
    *header |= total_dwords - 2ul;
    return V9X_STATUS_OK;
}

v9x_status v9x_intel_hsw_3d_emit(struct v9x_hsw_batch *batch,
                                 v9x_u16 command, const v9x_u32 *payload,
                                 v9x_u32 count)
{
    v9x_u32 header;
    v9x_u32 *at;
    v9x_u32 index;

    if (command >= V9X_HSW_CMD_COUNT ||
        v9x_hsw_commands[command].total == V9X_HSW_VARIABLE ||
        (count != 0ul && payload == 0)) {
        return V9X_STATUS_INVALID_ARGUMENT;
    }
    if (v9x_intel_hsw_3d_header(command, count + 1ul, &header) !=
        V9X_STATUS_OK) {
        return V9X_STATUS_INVALID_ARGUMENT;
    }
    at = v9x_hsw_reserve(batch, count + 1ul);
    if (at == 0) {
        return V9X_STATUS_INSUFFICIENT_MEMORY;
    }
    at[0] = header;
    for (index = 0ul; index < count; ++index) {
        at[index + 1ul] = payload[index];
    }
    return V9X_STATUS_OK;
}

static v9x_status v9x_hsw_mi(struct v9x_hsw_batch *batch,
                             const v9x_u32 *dw, v9x_u32 count)
{
    v9x_u32 *at;
    v9x_u32 index;

    at = v9x_hsw_reserve(batch, count);
    if (at == 0) {
        return V9X_STATUS_INSUFFICIENT_MEMORY;
    }
    for (index = 0ul; index < count; ++index) {
        at[index] = dw[index];
    }
    return V9X_STATUS_OK;
}

v9x_status v9x_intel_hsw_mi_noop(struct v9x_hsw_batch *batch)
{
    v9x_u32 dw = V9X_HSW_MI_NOOP;

    return v9x_hsw_mi(batch, &dw, 1ul);
}

v9x_status v9x_intel_hsw_mi_batch_buffer_end(struct v9x_hsw_batch *batch)
{
    v9x_u32 dw = V9X_HSW_MI_BATCH_BUFFER_END;

    return v9x_hsw_mi(batch, &dw, 1ul);
}

/* Four dwords: DWord Length 2 "for DWord" (Vol 2b); DW1 reserved, DW2 the
 * address in 31:2, DW3 the data. */
v9x_status v9x_intel_hsw_mi_store_data_imm(struct v9x_hsw_batch *batch,
                                           v9x_u32 ggtt_address,
                                           v9x_u32 value)
{
    v9x_u32 dw[4];

    if ((ggtt_address & 3ul) != 0ul) {
        return V9X_STATUS_INVALID_ARGUMENT;
    }
    dw[0] = V9X_HSW_MI_STORE_DATA_IMM | V9X_HSW_MI_USE_GGTT | 2ul;
    dw[1] = 0ul;
    dw[2] = ggtt_address;
    dw[3] = value;
    return v9x_hsw_mi(batch, dw, 4ul);
}

/*
 * MI_FLUSH_DW with a DWord post-sync write (Vol 2b, BlitterCS): the parser
 * waits until every drawing engine on the ring has finished and its dirty
 * data is in memory, then writes `value` at `ggtt_address`. "After this
 * command is completed with a Store DWord enabled, CPU access to graphics
 * memory will be coherent." Three dwords, DWord Length 1 for a DWord, and a
 * no-op to keep the qword. The address can only be qword aligned.
 */
v9x_status v9x_intel_hsw_mi_flush_dw_store(struct v9x_hsw_batch *batch,
                                           v9x_u32 ggtt_address,
                                           v9x_u32 value)
{
    v9x_u32 dw[4];

    if ((ggtt_address & 7ul) != 0ul) {
        return V9X_STATUS_INVALID_ARGUMENT;
    }
    v9x_intel_hsw_pack_flush(dw, ggtt_address, value);
    return v9x_hsw_mi(batch, dw, 4ul);
}

/* Three dwords: register offset in 22:2, then the data. */
v9x_status v9x_intel_hsw_mi_load_register_imm(struct v9x_hsw_batch *batch,
                                              v9x_u32 offset,
                                              v9x_u32 value)
{
    v9x_u32 dw[3];

    if ((offset & ~(v9x_u32)0x007ffffcul) != 0ul) {
        return V9X_STATUS_INVALID_ARGUMENT;
    }
    dw[0] = V9X_HSW_MI_LOAD_REGISTER_IMM | 1ul;
    dw[1] = offset;
    dw[2] = value;
    return v9x_hsw_mi(batch, dw, 3ul);
}

/* Two dwords, every flag clear: first level, privileged, GGTT. A GGTT
 * batch must be privileged for its MI_STORE_DATA_IMM and post-sync writes
 * to be allowed (Vol 2b, Non-Privileged bit 13). */
v9x_status v9x_intel_hsw_mi_batch_buffer_start(struct v9x_hsw_batch *batch,
                                               v9x_u32 ggtt_address)
{
    v9x_u32 dw[2];

    if ((ggtt_address & 3ul) != 0ul) {
        return V9X_STATUS_INVALID_ARGUMENT;
    }
    dw[0] = V9X_HSW_MI_BATCH_BUFFER_START;
    dw[1] = ggtt_address;
    return v9x_hsw_mi(batch, dw, 2ul);
}

/* Pipeline Selection 1:0 = 0, the 3D pipeline. */
v9x_status v9x_intel_hsw_pipeline_select_3d(struct v9x_hsw_batch *batch)
{
    return v9x_intel_hsw_3d_emit(batch, V9X_HSW_CMD_PIPELINE_SELECT, 0, 0ul);
}

/* Each base is 31:12 with Modify Enable in bit 0; each bound 31:12 with
 * its Modify Enable in bit 0 (Vol 2b STATE_BASE_ADDRESS). Memory object
 * control is left 0. */
/* 0, or the instruction base and its upper bound every batch takes
 * (v9x_intel_hsw_set_instruction_base). */
static v9x_u32 v9x_hsw_instruction_base;
static v9x_u32 v9x_hsw_instruction_bound;

void v9x_intel_hsw_set_instruction_base(v9x_u32 base, v9x_u32 bound)
{
    v9x_hsw_instruction_base = base;
    v9x_hsw_instruction_bound = bound;
}

v9x_status v9x_intel_hsw_state_base_address(struct v9x_hsw_batch *batch,
                                            v9x_u32 general,
                                            v9x_u32 surface,
                                            v9x_u32 dynamic,
                                            v9x_u32 indirect,
                                            v9x_u32 instruction,
                                            v9x_u32 general_bound,
                                            v9x_u32 dynamic_bound,
                                            v9x_u32 indirect_bound,
                                            v9x_u32 instruction_bound)
{
    v9x_u32 payload[9];
    v9x_u32 all;

    all = general | surface | dynamic | indirect | instruction |
          general_bound | dynamic_bound | indirect_bound | instruction_bound;
    if ((all & 0xffful) != 0ul) {
        return V9X_STATUS_INVALID_ARGUMENT;
    }
    /* The instruction base the HAL set for every batch (its kernels are
     * reserve offsets), in place of the caller's. */
    if (v9x_hsw_instruction_base != 0ul) {
        instruction = v9x_hsw_instruction_base;
        instruction_bound = v9x_hsw_instruction_bound;
    }
    /* Each base's MOCS at 11:8 (0 unless measuring, V9X_HSW_MOCS_STATE_L3). */
    payload[0] = general | (v9x_hsw_mocs_state << 8) | 1ul;
    payload[1] = surface | (v9x_hsw_mocs_state << 8) | 1ul;
    payload[2] = dynamic | (v9x_hsw_mocs_state << 8) | 1ul;
    payload[3] = indirect | (v9x_hsw_mocs_state << 8) | 1ul;
    payload[4] = instruction | (v9x_hsw_mocs_state << 8) | 1ul;
    payload[5] = general_bound | 1ul;
    payload[6] = dynamic_bound | 1ul;
    payload[7] = indirect_bound | 1ul;
    payload[8] = instruction_bound | 1ul;
    return v9x_intel_hsw_3d_emit(batch, V9X_HSW_CMD_STATE_BASE_ADDRESS,
                                 payload, 9ul);
}

/* DW1: Constant Buffer Offset 20:16, Constant Buffer Size 5:0. */
v9x_status v9x_intel_hsw_push_constant_alloc(struct v9x_hsw_batch *batch,
                                             v9x_u16 stage,
                                             v9x_u8 offset_kb,
                                             v9x_u8 size_kb)
{
    v9x_u32 dw1;

    if (stage < V9X_HSW_CMD_PUSH_CONSTANT_ALLOC_VS ||
        stage > V9X_HSW_CMD_PUSH_CONSTANT_ALLOC_PS || offset_kb > 0x1fu ||
        size_kb > 0x3fu) {
        return V9X_STATUS_INVALID_ARGUMENT;
    }
    dw1 = ((v9x_u32)offset_kb << 16) | (v9x_u32)size_kb;
    return v9x_intel_hsw_3d_emit(batch, stage, &dw1, 1ul);
}

/* DW1: Starting Address 30:25, Entry Allocation Size 24:16, Number of
 * Entries 15:0. */
v9x_status v9x_intel_hsw_urb(struct v9x_hsw_batch *batch, v9x_u16 stage,
                             v9x_u8 start, v9x_u16 alloc_size,
                             v9x_u16 entries)
{
    v9x_u32 dw1;

    if (stage < V9X_HSW_CMD_URB_VS || stage > V9X_HSW_CMD_URB_GS ||
        start > 0x3fu || alloc_size > 0x1ffu) {
        return V9X_STATUS_INVALID_ARGUMENT;
    }
    dw1 = ((v9x_u32)start << 25) | ((v9x_u32)alloc_size << 16) |
          (v9x_u32)entries;
    return v9x_intel_hsw_3d_emit(batch, stage, &dw1, 1ul);
}

v9x_status v9x_intel_hsw_stage_disabled(struct v9x_hsw_batch *batch,
                                        v9x_u16 stage)
{
    static const v9x_u32 zero[13] = { 0ul };

    if (stage != V9X_HSW_CMD_VS && stage != V9X_HSW_CMD_HS &&
        stage != V9X_HSW_CMD_TE && stage != V9X_HSW_CMD_DS &&
        stage != V9X_HSW_CMD_GS && stage != V9X_HSW_CMD_STREAMOUT) {
        return V9X_STATUS_INVALID_ARGUMENT;
    }
    return v9x_intel_hsw_3d_emit(batch, stage, zero,
                                 (v9x_u32)v9x_hsw_commands[stage].total - 1ul);
}

/* A vertex kernel's binding table (pulled constants), before its
 * 3DSTATE_VS; nothing when it has none. */
static void v9x_hsw_vs_bindings(struct v9x_hsw_batch *batch,
                                const struct v9x_hsw_vs_draw *vs)
{
    if (vs->binding_table != 0ul) {
        (void)v9x_intel_hsw_3d_emit(batch, V9X_HSW_CMD_BINDING_TABLE_PTRS_VS,
                                    &vs->binding_table, 1ul);
    }
}

v9x_status v9x_intel_hsw_state_pointer(struct v9x_hsw_batch *batch,
                                       v9x_u16 command, v9x_u32 value)
{
    if (command < V9X_HSW_CMD_VIEWPORT_PTRS_CC ||
        command > V9X_HSW_CMD_SAMPLER_PTRS_PS) {
        return V9X_STATUS_INVALID_ARGUMENT;
    }
    return v9x_intel_hsw_3d_emit(batch, command, &value, 1ul);
}

/* DW1 Y min 31:16 / X min 15:0, DW2 the maxima, DW3 the origin (0). */
v9x_status v9x_intel_hsw_drawing_rectangle(struct v9x_hsw_batch *batch,
                                           v9x_u16 xmin, v9x_u16 ymin,
                                           v9x_u16 xmax, v9x_u16 ymax)
{
    v9x_u32 payload[3];

    if (xmax < xmin || ymax < ymin) {
        return V9X_STATUS_INVALID_ARGUMENT;
    }
    payload[0] = ((v9x_u32)ymin << 16) | (v9x_u32)xmin;
    payload[1] = ((v9x_u32)ymax << 16) | (v9x_u32)xmax;
    payload[2] = 0ul;
    return v9x_intel_hsw_3d_emit(batch, V9X_HSW_CMD_DRAWING_RECTANGLE,
                                 payload, 3ul);
}

/* VERTEX_BUFFER_STATE (Vol 2d): DW0 index 31:26, Address Modify Enable 14,
 * pitch 11:0; DW1 start; DW2 inclusive end; DW3 instance step rate 0. */
v9x_status v9x_intel_hsw_vertex_buffer(struct v9x_hsw_batch *batch,
                                       v9x_u8 index, v9x_u16 pitch,
                                       v9x_u32 start, v9x_u32 end)
{
    v9x_u32 header;
    v9x_u32 *at;

    if (index >= V9X_HSW_VB_MAX || pitch > 0x7ffu || end < start) {
        return V9X_STATUS_INVALID_ARGUMENT;
    }
    if (v9x_intel_hsw_3d_header(V9X_HSW_CMD_VERTEX_BUFFERS,
                                1ul + V9X_HSW_VB_DWORDS, &header) !=
        V9X_STATUS_OK) {
        return V9X_STATUS_INVALID_ARGUMENT;
    }
    at = v9x_hsw_reserve(batch, 1ul + V9X_HSW_VB_DWORDS);
    if (at == 0) {
        return V9X_STATUS_INSUFFICIENT_MEMORY;
    }
    at[0] = header;
    at[1] = ((v9x_u32)index << 26) | (v9x_hsw_mocs_vb << 12) | 0x00004000ul |
            (v9x_u32)pitch;
    at[2] = start;
    at[3] = end;
    at[4] = 0ul;
    return V9X_STATUS_OK;
}

/* VERTEX_ELEMENT_STATE (Vol 2d): DW0 buffer 31:26, Valid 25, format
 * 24:16, offset 11:0; DW1 component controls 30:28, 26:24, 22:20,
 * 18:16. */
v9x_status v9x_intel_hsw_vertex_elements(
    struct v9x_hsw_batch *batch,
    const struct v9x_hsw_vertex_element *elements, v9x_u8 count)
{
    v9x_u32 header;
    v9x_u32 *at;
    v9x_u32 total;
    v9x_u8 index;
    const struct v9x_hsw_vertex_element *e;

    if (elements == 0 || count == 0u || count > V9X_HSW_VE_MAX) {
        return V9X_STATUS_INVALID_ARGUMENT;
    }
    for (index = 0u; index < count; ++index) {
        e = &elements[index];
        if (e->buffer >= V9X_HSW_VB_MAX || e->format > 0x1ffu ||
            e->offset > 0x7ffu || e->component[0] > 7u ||
            e->component[1] > 7u || e->component[2] > 7u ||
            e->component[3] > 7u) {
            return V9X_STATUS_INVALID_ARGUMENT;
        }
    }
    total = 1ul + V9X_HSW_VE_DWORDS * (v9x_u32)count;
    if (v9x_intel_hsw_3d_header(V9X_HSW_CMD_VERTEX_ELEMENTS, total,
                                &header) != V9X_STATUS_OK) {
        return V9X_STATUS_INVALID_ARGUMENT;
    }
    at = v9x_hsw_reserve(batch, total);
    if (at == 0) {
        return V9X_STATUS_INSUFFICIENT_MEMORY;
    }
    at[0] = header;
    for (index = 0u; index < count; ++index) {
        e = &elements[index];
        at[1u + index * 2u] = ((v9x_u32)e->buffer << 26) | 0x02000000ul |
                              ((v9x_u32)e->format << 16) |
                              (v9x_u32)e->offset;
        at[2u + index * 2u] = ((v9x_u32)e->component[0] << 28) |
                              ((v9x_u32)e->component[1] << 24) |
                              ((v9x_u32)e->component[2] << 20) |
                              ((v9x_u32)e->component[3] << 16);
    }
    return V9X_STATUS_OK;
}

/* DW1 Vertex Access Type 8 (0 = sequential) and topology 5:0; DW2 vertex
 * count, DW3 start vertex, DW4 instance count, DW5 start instance, DW6
 * base vertex. */
v9x_status v9x_intel_hsw_3dprimitive(struct v9x_hsw_batch *batch,
                                     v9x_u8 topology, v9x_u32 vertices,
                                     v9x_u32 start)
{
    v9x_u32 payload[6];

    if (topology == 0u || topology > 0x3fu) {
        return V9X_STATUS_INVALID_ARGUMENT;
    }
    payload[0] = (v9x_u32)topology;
    payload[1] = vertices;
    payload[2] = start;
    payload[3] = 1ul;
    payload[4] = 0ul;
    payload[5] = 0ul;
    return v9x_intel_hsw_3d_emit(batch, V9X_HSW_CMD_3DPRIMITIVE,
                                 payload, 6ul);
}

/* 3DPRIMITIVE DW1 Vertex Access Type, bit 8: RANDOM fetches each vertex
 * through the index buffer (Vol 2b). */
#define V9X_HSW_PRIM_ACCESS_RANDOM ((v9x_u32)0x00000100ul)

/* The same command with Vertex Access Type RANDOM: DW2 the index count,
 * DW3 the first index, 0, and DW6 the base vertex added to each. */
v9x_status v9x_intel_hsw_3dprimitive_indexed(struct v9x_hsw_batch *batch,
                                             v9x_u8 topology,
                                             v9x_u32 indices,
                                             v9x_u32 base_vertex)
{
    return v9x_intel_hsw_3dprimitive_indexed_at(batch, topology, indices,
                                                0ul, base_vertex);
}

v9x_status v9x_intel_hsw_3dprimitive_indexed_at(struct v9x_hsw_batch *batch,
                                                v9x_u8 topology,
                                                v9x_u32 indices,
                                                v9x_u32 start,
                                                v9x_u32 base_vertex)
{
    v9x_u32 payload[6];

    if (topology == 0u || topology > 0x3fu || indices == 0ul) {
        return V9X_STATUS_INVALID_ARGUMENT;
    }
    payload[0] = V9X_HSW_PRIM_ACCESS_RANDOM | (v9x_u32)topology;
    payload[1] = indices;
    payload[2] = start;
    payload[3] = 1ul;
    payload[4] = 0ul;
    payload[5] = base_vertex;
    return v9x_intel_hsw_3d_emit(batch, V9X_HSW_CMD_3DPRIMITIVE,
                                 payload, 6ul);
}

/* 3DSTATE_INDEX_BUFFER DW0 Index Format 9:8, INDEX_WORD = 1 (Vol 2b). */
#define V9X_HSW_INDEX_WORD ((v9x_u32)0x00000100ul)

/*
 * DW0 Memory Object Control State 15:12 left 0 as the vertex buffer's is,
 * the format WORD; DW1 the first index's address, DW2 the last valid
 * byte. Vol 2b's Haswell note: the ending address must be the last byte
 * of a cache line, the bytes past the last index zero - the caller pads,
 * this refuses an end that is not so placed, and a start that is not word
 * aligned.
 */
v9x_status v9x_intel_hsw_index_buffer(struct v9x_hsw_batch *batch,
                                      v9x_u32 start, v9x_u32 end)
{
    v9x_u32 header;
    v9x_u32 *at;

    if ((start & 1ul) != 0ul || end <= start || (end & 0x3ful) != 0x3ful) {
        return V9X_STATUS_INVALID_ARGUMENT;
    }
    if (v9x_intel_hsw_3d_header(V9X_HSW_CMD_INDEX_BUFFER, 3ul, &header) !=
        V9X_STATUS_OK) {
        return V9X_STATUS_INVALID_ARGUMENT;
    }
    at = v9x_hsw_reserve(batch, 3ul);
    if (at == 0) {
        return V9X_STATUS_INSUFFICIENT_MEMORY;
    }
    at[0] = header | (v9x_hsw_mocs_vb << 12) | V9X_HSW_INDEX_WORD;
    at[1] = start;
    at[2] = end;
    return V9X_STATUS_OK;
}

/* DW1 flags, DW2 address 31:2, DW3/DW4 immediate data. */
v9x_status v9x_intel_hsw_pipe_control(struct v9x_hsw_batch *batch,
                                      v9x_u32 flags, v9x_u32 address,
                                      v9x_u32 data)
{
    v9x_u32 payload[4];

    if ((address & 3ul) != 0ul || (flags & 0xf0000000ul) != 0ul) {
        return V9X_STATUS_INVALID_ARGUMENT;
    }
    /*
     * Ivy Bridge, WaCsStallAtEveryFourthPipecontrol (crocus, i965): every
     * fourth PIPE_CONTROL carries CS stall. A CS stall needs a companion
     * bit (Vol 7, as above), so one is added where none of the allowed
     * ones is set: stall at scoreboard, which every other CS stall here
     * already uses.
     */
    if (v9x_hsw_3d_is_ivb() && batch != 0) {
        if ((flags & V9X_HSW_PC_CS_STALL) != 0ul) {
            batch->pc_since_cs_stall = 0u;
        } else if (++batch->pc_since_cs_stall >= 4u) {
            flags |= V9X_HSW_PC_CS_STALL;
            if ((flags & (V9X_HSW_PC_RT_CACHE_FLUSH |
                          V9X_HSW_PC_DEPTH_CACHE_FLUSH |
                          V9X_HSW_PC_DEPTH_STALL |
                          V9X_HSW_PC_STALL_AT_SCOREBOARD |
                          V9X_HSW_PC_WRITE_IMMEDIATE)) == 0ul) {
                flags |= V9X_HSW_PC_STALL_AT_SCOREBOARD;
            }
            batch->pc_since_cs_stall = 0u;
        }
    }
    payload[0] = flags;
    payload[1] = address;
    payload[2] = data;
    payload[3] = 0ul;
    return v9x_intel_hsw_3d_emit(batch, V9X_HSW_CMD_PIPE_CONTROL,
                                 payload, 4ul);
}

/*
 * RENDER_SURFACE_STATE (Vol 2d): DW0 type 31:29, format 26:18; DW1 base;
 * DW2 height-1 29:16, width-1 13:0; DW3 pitch-1 17:0; DW7 shader channel
 * selects R 27:25, G 24:22, B 21:19, A 18:16. The rest 0: linear, one mip,
 * no array, memory object control 0.
 */
v9x_status v9x_intel_hsw_surface_2d(v9x_u32 out[8], v9x_u16 format,
                                    v9x_u32 base, v9x_u16 width,
                                    v9x_u16 height, v9x_u32 pitch)
{
    v9x_u32 index;

    if (out == 0 || format > 0x1ffu || width == 0u || height == 0u ||
        width > 0x4000u || height > 0x4000u || pitch == 0ul ||
        pitch > 0x40000ul) {
        return V9X_STATUS_INVALID_ARGUMENT;
    }
    for (index = 0ul; index < V9X_HSW_SURFACE_STATE_DWORDS; ++index) {
        out[index] = 0ul;
    }
    out[0] = ((v9x_u32)V9X_HSW_SURFTYPE_2D << 29) | ((v9x_u32)format << 18);
    out[1] = base;
    out[2] = ((v9x_u32)(height - 1u) << 16) | (v9x_u32)(width - 1u);
    out[3] = pitch - 1ul;
    /* DW5 19:16 Surface Object Control State: the sampled surfaces' (0
     * unless measuring); a target's is put in by surface_rt_mocs. */
    out[5] = v9x_hsw_mocs_tex << 16;
    /* Measuring only, scrambles every sampled surface: described as Y
     * tiled where the base and pitch allow (V9X_HSW_TEX_TILE_Y). */
    if (v9x_hsw_tex_tile_y && (base & 0xffful) == 0ul &&
        (pitch & 0x7ful) == 0ul) {
        out[0] |= (v9x_u32)0x00006000ul;
    }
    /* Ivy Bridge has no channel selects: DW7 is its clear colours and min
     * LOD, all 0. */
    if (v9x_hsw_3d_is_ivb()) {
        return V9X_STATUS_OK;
    }
    /* The one- and two-channel float formats read their missing green and
     * blue as 1, as Direct3D 9 has them (R16F reads r, 1, 1, 1), where
     * the sampler would give 0. Alpha is already 1. A render target
     * ignores the selects. */
    out[7] = ((v9x_u32)V9X_HSW_SCS_RED << 25) |
             ((v9x_u32)(format == V9X_HSW_FMT_R16_FLOAT ||
                                format == V9X_HSW_FMT_R32_FLOAT
                            ? V9X_HSW_SCS_ONE
                            : V9X_HSW_SCS_GREEN)
              << 22) |
             ((v9x_u32)(format == V9X_HSW_FMT_R16_FLOAT ||
                                format == V9X_HSW_FMT_R32_FLOAT ||
                                format == V9X_HSW_FMT_R16G16_FLOAT ||
                                format == V9X_HSW_FMT_R32G32_FLOAT
                            ? V9X_HSW_SCS_ONE
                            : V9X_HSW_SCS_BLUE)
              << 19) |
             ((v9x_u32)V9X_HSW_SCS_ALPHA << 16);
    return V9X_STATUS_OK;
}

/* RENDER_SURFACE_STATE DW5 3:0, MIP Count/LOD (Vol 2d): for a sampled
 * surface, the levels reachable from Surface Min LOD (0), less one. */
v9x_status v9x_intel_hsw_surface_mips(v9x_u32 out[8], v9x_u8 levels)
{
    if (out == 0 || levels == 0u || levels > 16u) {
        return V9X_STATUS_INVALID_ARGUMENT;
    }
    out[5] = (out[5] & ~0xful) | (v9x_u32)(levels - 1u);
    return V9X_STATUS_OK;
}

/* RENDER_SURFACE_STATE DW0 (Vol 2d): SURFTYPE_CUBE 3 at 31:29; Surface
 * Array Spacing 10, ARYSPC_LOD0, allowed with one LOD, makes QPitch the
 * first level's height aligned to VALIGN (2), so faces sit side rows
 * apart; Cube Face Enables 5:0, all six. An odd side would leave a gap
 * row, so it is refused rather than described wrongly. */
#define V9X_HSW_SURFTYPE_CUBE       ((v9x_u32)3ul)
#define V9X_HSW_SURFACE_ARYSPC_LOD0 ((v9x_u32)0x00000400ul)
#define V9X_HSW_SURFACE_CUBE_FACES  ((v9x_u32)0x0000003ful)

v9x_status v9x_intel_hsw_surface_cube(v9x_u32 out[8], v9x_u16 format,
                                      v9x_u32 base, v9x_u16 side,
                                      v9x_u32 pitch)
{
    v9x_status status;

    if (side == 0u || (side & 1u) != 0u) {
        return V9X_STATUS_INVALID_ARGUMENT;
    }
    status = v9x_intel_hsw_surface_2d(out, format, base, side, side, pitch);
    if (status != V9X_STATUS_OK) {
        return status;
    }
    out[0] = (out[0] & ~((v9x_u32)7ul << 29)) | (V9X_HSW_SURFTYPE_CUBE << 29) |
             V9X_HSW_SURFACE_ARYSPC_LOD0 | V9X_HSW_SURFACE_CUBE_FACES;
    return V9X_STATUS_OK;
}

/* The i and j of Vol 5's 2D layout for the alignments surface_2d encodes
 * (DW0 15 HALIGN_4, 17:16 VALIGN_2), and the linear pitch granule Mesa's
 * i965 uses. */
#define V9X_HSW_MIP_ALIGN_W     4ul
#define V9X_HSW_MIP_ALIGN_H     2ul
#define V9X_HSW_MIP_PITCH_ALIGN 64ul

static v9x_u32 v9x_hsw_mip_align(v9x_u32 value, v9x_u32 unit)
{
    return (value + unit - 1ul) & ~(unit - 1ul);
}

/* A compressed format's block edge, which is also its i and j. */
#define V9X_HSW_BC_BLOCK 4ul

/*
 * The 2D layout in pixels, with alignments align_w and align_h, stored in
 * block x block cells of unit bytes each: block 1 for an uncompressed
 * surface, whose cell is a texel; 4 for BC1-3. Offsets, pitch and rows are
 * in cells.
 */
static v9x_status v9x_hsw_mip_layout(v9x_u16 width, v9x_u16 height,
                                     v9x_u8 levels, v9x_u32 align_w,
                                     v9x_u32 align_h, v9x_u32 block,
                                     v9x_u32 unit,
                                     struct v9x_hsw_miptree *tree)
{
    v9x_u32 w = (v9x_u32)width;
    v9x_u32 h = (v9x_u32)height;
    v9x_u32 x = 0ul;
    v9x_u32 y = 0ul;
    v9x_u32 total_width;
    v9x_u32 longest;
    v9x_u32 reachable = 1ul;
    v9x_u32 image_height;
    v9x_u32 bottom = 0ul;
    v9x_u32 level;

    if (tree == 0 || width == 0u || height == 0u || levels == 0u ||
        levels > V9X_HSW_MIP_LEVELS_MAX || unit == 0ul) {
        return V9X_STATUS_INVALID_ARGUMENT;
    }
    longest = w > h ? w : h;
    while ((longest >> reachable) != 0ul) {
        ++reachable;
    }
    if ((v9x_u32)levels > reachable) {
        return V9X_STATUS_INVALID_ARGUMENT;
    }

    /* Level 1 and level 2 side by side can be wider than level 0. */
    total_width = w;
    if (levels > 1u) {
        v9x_u32 w1 = w > 1ul ? w >> 1 : 1ul;
        v9x_u32 w2 = w1 > 1ul ? w1 >> 1 : 1ul;
        v9x_u32 pair = v9x_hsw_mip_align(w1, align_w);

        if (levels > 2u) {
            pair += v9x_hsw_mip_align(w2, align_w);
        }
        if (pair > total_width) {
            total_width = pair;
        }
    }
    tree->pitch = v9x_hsw_mip_align(
        (total_width + block - 1ul) / block * unit, V9X_HSW_MIP_PITCH_ALIGN);

    /* The rule as Mesa's brw_miptree_layout_2d states it: after level 1
     * step right by its aligned width, after every other level step down
     * by its aligned height. The last level placed need not be the lowest,
     * so the rows are the deepest any level reaches. */
    for (level = 0ul; level < (v9x_u32)levels; ++level) {
        tree->level_offset[level] = y / block * tree->pitch +
                                    x / block * unit;
        image_height = v9x_hsw_mip_align(h, align_h);
        if (y + image_height > bottom) {
            bottom = y + image_height;
        }
        if (level == 1ul) {
            x += v9x_hsw_mip_align(w, align_w);
        } else {
            y += image_height;
        }
        w = w > 1ul ? w >> 1 : 1ul;
        h = h > 1ul ? h >> 1 : 1ul;
    }
    tree->rows = (bottom + block - 1ul) / block;
    return V9X_STATUS_OK;
}

v9x_status v9x_intel_hsw_miptree(v9x_u16 width, v9x_u16 height,
                                 v9x_u8 levels, v9x_u8 bytes_per_texel,
                                 struct v9x_hsw_miptree *tree)
{
    return v9x_hsw_mip_layout(width, height, levels, V9X_HSW_MIP_ALIGN_W,
                              V9X_HSW_MIP_ALIGN_H, 1ul,
                              (v9x_u32)bytes_per_texel, tree);
}

/*
 * The Gen4-8 3D layout as Mesa's brw_miptree_layout_texture_3d states it
 * (recalled, not read in the PRM here): level L's slices in rows of 2^L,
 * slice q at x (q mod 2^L) wL and y (q >> L) hL from the level's start,
 * each level below the last row of the one before; wL and hL its edges
 * aligned as a 2D level's. H5f5 of docs\plans\haswell-ps20-ps30-pixel-
 * shaders.md.
 */
v9x_status v9x_intel_hsw_voltree(v9x_u16 width, v9x_u16 height,
                                 v9x_u16 depth, v9x_u8 levels,
                                 v9x_u8 bytes_per_texel,
                                 struct v9x_hsw_voltree *tree)
{
    v9x_u32 w = (v9x_u32)width;
    v9x_u32 h = (v9x_u32)height;
    v9x_u32 d = (v9x_u32)depth;
    v9x_u32 longest;
    v9x_u32 reachable = 1ul;
    v9x_u32 widest = 0ul;
    v9x_u32 y = 0ul;
    v9x_u32 level;

    if (tree == 0 || width == 0u || height == 0u || depth == 0u ||
        levels == 0u || levels > V9X_HSW_MIP_LEVELS_MAX ||
        bytes_per_texel == 0u) {
        return V9X_STATUS_INVALID_ARGUMENT;
    }
    longest = w > h ? w : h;
    longest = longest > d ? longest : d;
    while ((longest >> reachable) != 0ul) {
        ++reachable;
    }
    if ((v9x_u32)levels > reachable) {
        return V9X_STATUS_INVALID_ARGUMENT;
    }
    for (level = 0ul; level < (v9x_u32)levels; ++level) {
        v9x_u32 across = 1ul << level;
        v9x_u32 wl = v9x_hsw_mip_align(w, V9X_HSW_MIP_ALIGN_W);
        v9x_u32 hl = v9x_hsw_mip_align(h, V9X_HSW_MIP_ALIGN_H);
        v9x_u32 per_row = d < across ? d : across;

        tree->level_row[level] = y;
        tree->level_width[level] = wl;
        tree->level_height[level] = hl;
        if (per_row * wl > widest) {
            widest = per_row * wl;
        }
        y += (d + across - 1ul) / across * hl;
        w = w > 1ul ? w >> 1 : 1ul;
        h = h > 1ul ? h >> 1 : 1ul;
        d = d > 1ul ? d >> 1 : 1ul;
    }
    tree->pitch = v9x_hsw_mip_align(widest * (v9x_u32)bytes_per_texel,
                                    V9X_HSW_MIP_PITCH_ALIGN);
    tree->rows = y;
    return V9X_STATUS_OK;
}

v9x_u32 v9x_intel_hsw_voltree_slice(const struct v9x_hsw_voltree *tree,
                                    v9x_u8 level, v9x_u32 slice,
                                    v9x_u8 bytes_per_texel)
{
    v9x_u32 across = 1ul << level;

    return (tree->level_row[level] +
            (slice >> level) * tree->level_height[level]) * tree->pitch +
           (slice & (across - 1ul)) * tree->level_width[level] *
               (v9x_u32)bytes_per_texel;
}

v9x_status v9x_intel_hsw_miptree_bc(v9x_u16 width, v9x_u16 height,
                                    v9x_u8 levels, v9x_u8 block_bytes,
                                    struct v9x_hsw_miptree *tree)
{
    if (block_bytes != 8u && block_bytes != 16u) {
        return V9X_STATUS_INVALID_ARGUMENT;
    }
    return v9x_hsw_mip_layout(width, height, levels, V9X_HSW_BC_BLOCK,
                              V9X_HSW_BC_BLOCK, V9X_HSW_BC_BLOCK,
                              (v9x_u32)block_bytes, tree);
}

v9x_u32 v9x_intel_hsw_cube_qpitch(v9x_u16 side, v9x_u8 levels)
{
    v9x_u32 h0 = (v9x_u32)side;
    v9x_u32 h1 = h0 > 1ul ? h0 >> 1 : 1ul;
    v9x_u32 reachable = 1ul;

    if (side == 0u || levels == 0u || levels > V9X_HSW_MIP_LEVELS_MAX) {
        return 0ul;
    }
    while ((h0 >> reachable) != 0ul) {
        ++reachable;
    }
    if ((v9x_u32)levels > reachable) {
        return 0ul;
    }
    /* One level: LOD0 spacing, which surface_cube allows only for an even
     * side. */
    if (levels == 1u) {
        return (h0 & 1ul) == 0ul ? h0 : 0ul;
    }
    return v9x_hsw_mip_align(h0, V9X_HSW_MIP_ALIGN_H) +
           v9x_hsw_mip_align(h1, V9X_HSW_MIP_ALIGN_H) +
           V9X_HSW_CUBE_QPITCH_J * V9X_HSW_MIP_ALIGN_H;
}

v9x_status v9x_intel_hsw_cubetree(v9x_u16 side, v9x_u8 levels,
                                  v9x_u8 bytes_per_texel,
                                  struct v9x_hsw_cubetree *tree)
{
    struct v9x_hsw_miptree face;
    v9x_u32 level;

    if (tree == 0) {
        return V9X_STATUS_INVALID_ARGUMENT;
    }
    tree->qpitch = v9x_intel_hsw_cube_qpitch(side, levels);
    if (tree->qpitch == 0ul ||
        v9x_intel_hsw_miptree(side, side, levels, bytes_per_texel, &face) !=
            V9X_STATUS_OK) {
        return V9X_STATUS_INVALID_ARGUMENT;
    }
    tree->pitch = face.pitch;
    tree->rows = (V9X_HSW_CUBE_FACES - 1ul) * tree->qpitch + face.rows;
    for (level = 0ul; level < (v9x_u32)levels; ++level) {
        tree->level_offset[level] = face.level_offset[level];
    }
    return V9X_STATUS_OK;
}

v9x_status v9x_intel_hsw_cubetree_bc(v9x_u16 side, v9x_u8 levels,
                                     v9x_u8 block_bytes,
                                     struct v9x_hsw_cubetree *tree)
{
    struct v9x_hsw_miptree face;
    v9x_u32 h0 = (v9x_u32)side;
    v9x_u32 h1 = h0 > 1ul ? h0 >> 1 : 1ul;
    v9x_u32 level;

    /* A side of whole blocks: a smaller top face has no QPitch in rows of
     * blocks. miptree_bc refuses the block sizes and level counts. */
    if (tree == 0 || side == 0u || (h0 & (V9X_HSW_BC_BLOCK - 1ul)) != 0ul ||
        v9x_intel_hsw_miptree_bc(side, side, levels, block_bytes, &face) !=
            V9X_STATUS_OK) {
        return V9X_STATUS_INVALID_ARGUMENT;
    }

    /* The sampler's spacing between faces is in pixel rows; the block is
     * stored a quarter as deep. Every term is a multiple of the block. */
    if (levels == 1u) {
        tree->qpitch = h0 / V9X_HSW_BC_BLOCK;
    } else {
        tree->qpitch = (v9x_hsw_mip_align(h0, V9X_HSW_BC_BLOCK) +
                        v9x_hsw_mip_align(h1, V9X_HSW_BC_BLOCK) +
                        V9X_HSW_CUBE_QPITCH_J * V9X_HSW_BC_BLOCK) /
                       V9X_HSW_BC_BLOCK;
    }
    tree->pitch = face.pitch;
    tree->rows = (V9X_HSW_CUBE_FACES - 1ul) * tree->qpitch + face.rows;
    for (level = 0ul; level < (v9x_u32)levels; ++level) {
        tree->level_offset[level] = face.level_offset[level];
    }
    return V9X_STATUS_OK;
}

v9x_status v9x_intel_hsw_surface_cube_mips(v9x_u32 out[8], v9x_u16 format,
                                           v9x_u32 base, v9x_u16 side,
                                           v9x_u32 pitch, v9x_u8 levels)
{
    v9x_status status;

    if (v9x_intel_hsw_cube_qpitch(side, levels) == 0ul) {
        return V9X_STATUS_INVALID_ARGUMENT;
    }
    if (levels == 1u) {
        return v9x_intel_hsw_surface_cube(out, format, base, side, pitch);
    }
    status = v9x_intel_hsw_surface_2d(out, format, base, side, side, pitch);
    if (status != V9X_STATUS_OK) {
        return status;
    }
    /* FULL spacing is bit 10 clear, as surface_2d leaves it. */
    out[0] = (out[0] & ~((v9x_u32)7ul << 29)) | (V9X_HSW_SURFTYPE_CUBE << 29) |
             V9X_HSW_SURFACE_CUBE_FACES;
    return v9x_intel_hsw_surface_mips(out, levels);
}

/* SURFTYPE_3D 2 at DW0 31:29; DW3 Depth 31:21, the slices less one
 * (Vol 2d RENDER_SURFACE_STATE). H5f5. */
#define V9X_HSW_SURFTYPE_3D         ((v9x_u32)2ul)
#define V9X_HSW_SURFACE_DEPTH_SHIFT 21u
#define V9X_HSW_SURFACE_DEPTH_MAX   2048ul

v9x_status v9x_intel_hsw_surface_3d(v9x_u32 out[8], v9x_u16 format,
                                    v9x_u32 base, v9x_u16 width,
                                    v9x_u16 height, v9x_u16 depth,
                                    v9x_u32 pitch, v9x_u8 levels)
{
    v9x_status status;

    if (depth == 0u || (v9x_u32)depth > V9X_HSW_SURFACE_DEPTH_MAX ||
        levels == 0u) {
        return V9X_STATUS_INVALID_ARGUMENT;
    }
    status = v9x_intel_hsw_surface_2d(out, format, base, width, height,
                                      pitch);
    if (status != V9X_STATUS_OK) {
        return status;
    }
    out[0] = (out[0] & ~((v9x_u32)7ul << 29)) | (V9X_HSW_SURFTYPE_3D << 29);
    out[3] |= ((v9x_u32)depth - 1ul) << V9X_HSW_SURFACE_DEPTH_SHIFT;
    if (levels == 1u) {
        return V9X_STATUS_OK;
    }
    return v9x_intel_hsw_surface_mips(out, levels);
}

/* SAMPLER_STATE (Vol 2d): DW0 mip 21:20, mag 19:17, min 16:14, LOD bias
 * 13:1 (S4.8; genxml gen75.xml, Mesa's GEN7 sampler); DW1 min LOD 31:20,
 * max LOD 19:8; DW2 border colour pointer 31:5; DW3 raw. */
v9x_status v9x_intel_hsw_sampler(v9x_u32 out[4],
                                 const struct v9x_hsw_sampler *sampler)
{
    if (out == 0 || sampler == 0 || sampler->mip_filter > 3u ||
        sampler->mag_filter > 7u || sampler->min_filter > 7u ||
        sampler->min_lod > 0xfffu || sampler->max_lod > 0xfffu ||
        sampler->lod_bias > 0x1fffu ||
        (sampler->border_color_pointer & 0x1ful) != 0ul) {
        return V9X_STATUS_INVALID_ARGUMENT;
    }
    out[0] = ((v9x_u32)sampler->mip_filter << 20) |
             ((v9x_u32)sampler->mag_filter << 17) |
             ((v9x_u32)sampler->min_filter << 14) |
             ((v9x_u32)sampler->lod_bias << 1);
    out[1] = ((v9x_u32)sampler->min_lod << 20) |
             ((v9x_u32)sampler->max_lod << 8);
    out[2] = sampler->border_color_pointer;
    out[3] = sampler->dw3;
    return V9X_STATUS_OK;
}

/* BLEND_STATE (Vol 2d): DW0 enable 31, independent alpha 30, alpha
 * function 28:26, source/destination alpha factors 24:20 and 19:15, colour
 * function 13:11, source/destination factors 9:5 and 4:0; DW1 write
 * disables 27:24 (A R G B), alpha test enable 16, function 15:13. */
v9x_status v9x_intel_hsw_blend(v9x_u32 out[2],
                               const struct v9x_hsw_blend *blend)
{
    if (out == 0 || blend == 0 || blend->color_function > 7u ||
        blend->alpha_function > 7u || blend->src_factor > 0x1fu ||
        blend->dst_factor > 0x1fu || blend->src_alpha_factor > 0x1fu ||
        blend->dst_alpha_factor > 0x1fu || blend->write_disable > 0xfu ||
        blend->alpha_function_test > 7u) {
        return V9X_STATUS_INVALID_ARGUMENT;
    }
    out[0] = ((v9x_u32)(blend->enable != 0u) << 31) |
             ((v9x_u32)(blend->independent_alpha != 0u) << 30) |
             ((v9x_u32)blend->alpha_function << 26) |
             ((v9x_u32)blend->src_alpha_factor << 20) |
             ((v9x_u32)blend->dst_alpha_factor << 15) |
             ((v9x_u32)blend->color_function << 11) |
             ((v9x_u32)blend->src_factor << 5) |
             (v9x_u32)blend->dst_factor;
    out[1] = ((v9x_u32)blend->write_disable << 24) |
             ((v9x_u32)(blend->alpha_test != 0u) << 16) |
             ((v9x_u32)blend->alpha_function_test << 13);
    return V9X_STATUS_OK;
}

/* DEPTH_STENCIL_STATE (Vol 2d): DW2 depth test 31, function 29:27, write
 * 26; stencil off. */
v9x_status v9x_intel_hsw_depth_stencil(v9x_u32 out[3], v9x_u8 depth_test,
                                       v9x_u8 depth_function,
                                       v9x_u8 depth_write)
{
    if (out == 0 || depth_function > 7u) {
        return V9X_STATUS_INVALID_ARGUMENT;
    }
    out[0] = 0ul;
    out[1] = 0ul;
    out[2] = ((v9x_u32)(depth_test != 0u) << 31) |
             ((v9x_u32)depth_function << 27) |
             ((v9x_u32)(depth_write != 0u) << 26);
    return V9X_STATUS_OK;
}

/*
 * DEPTH_STENCIL_STATE's stencil words (H5f4 of docs\plans\haswell-ps20-
 * ps30-pixel-shaders.md), recalled from Mesa's Gen6-7 depth-stencil
 * state, not read in the PRM here: DW0 test enable 31, function 30:28,
 * fail 27:25, depth fail 24:22, pass 21:19, buffer write enable 18,
 * double-sided 15, the back face's function 14:12 and ops 11:9, 8:6, 5:3;
 * DW1 test mask 31:24, write mask 23:16, the back's 15:8 and 7:0. Ops are
 * 3D_Stencil_Operation, functions 3D_Compare_Function, 3 bits each.
 */
v9x_status v9x_intel_hsw_depth_stencil_ops(
    v9x_u32 out[3], const struct v9x_hsw_stencil *stencil)
{
    if (out == 0 || stencil == 0 || stencil->function > 7u ||
        stencil->fail > 7u || stencil->depth_fail > 7u ||
        stencil->pass > 7u || stencil->back_function > 7u ||
        stencil->back_fail > 7u || stencil->back_depth_fail > 7u ||
        stencil->back_pass > 7u) {
        return V9X_STATUS_INVALID_ARGUMENT;
    }
    out[0] = 0ul;
    out[1] = 0ul;
    if (stencil->enable == 0u) {
        return V9X_STATUS_OK;
    }
    out[0] = ((v9x_u32)1ul << 31) |
             ((v9x_u32)stencil->function << 28) |
             ((v9x_u32)stencil->fail << 25) |
             ((v9x_u32)stencil->depth_fail << 22) |
             ((v9x_u32)stencil->pass << 19);
    if (stencil->write_mask != 0u) {
        out[0] |= (v9x_u32)1ul << 18;
    }
    out[1] = ((v9x_u32)stencil->test_mask << 24) |
             ((v9x_u32)stencil->write_mask << 16);
    if (stencil->two_sided != 0u) {
        out[0] |= ((v9x_u32)1ul << 15) |
                  ((v9x_u32)stencil->back_function << 12) |
                  ((v9x_u32)stencil->back_fail << 9) |
                  ((v9x_u32)stencil->back_depth_fail << 6) |
                  ((v9x_u32)stencil->back_pass << 3);
        out[1] |= ((v9x_u32)stencil->test_mask << 8) |
                  (v9x_u32)stencil->write_mask;
    }
    return V9X_STATUS_OK;
}

/* COLOR_CALC_STATE (Vol 2d): DW0 Alpha Test Format bit 0 = 0 (UNORM8),
 * DW1 the reference in 7:0 of the UNORM8 form, DW2-5 blend constant red,
 * green, blue, alpha as floats. */
v9x_status v9x_intel_hsw_cc_state(v9x_u32 out[6], v9x_u8 alpha_ref,
                                  const v9x_u32 *constant)
{
    v9x_u32 index;

    if (out == 0) {
        return V9X_STATUS_INVALID_ARGUMENT;
    }
    for (index = 0ul; index < V9X_HSW_CC_STATE_DWORDS; ++index) {
        out[index] = 0ul;
    }
    out[1] = (v9x_u32)alpha_ref;
    if (constant != 0) {
        for (index = 0ul; index < 4ul; ++index) {
            out[2ul + index] = constant[index];
        }
    }
    return V9X_STATUS_OK;
}

/* COLOR_CALC_STATE DW0 Stencil Reference Value 31:24 and the back face's
 * 23:16 (Mesa's Gen6-7 cc state, recalled): Direct3D has one reference
 * for both. H5f4. */
v9x_status v9x_intel_hsw_cc_stencil_ref(v9x_u32 out[6], v9x_u8 ref)
{
    if (out == 0) {
        return V9X_STATUS_INVALID_ARGUMENT;
    }
    out[0] = (out[0] & 0x0000fffful) | ((v9x_u32)ref << 24) |
             ((v9x_u32)ref << 16);
    return V9X_STATUS_OK;
}

/* 2D client 2 at 31:29, opcode at 28:22; the 32 bpp byte mask is 21:20. */
#define V9X_HSW_BLT_ROP_PATCOPY ((v9x_u32)0xf0ul)

/* BR13 colour depth for bytes per pixel: 00b 8, 01b 565, 11b 32. */
static int v9x_hsw_blt_depth(v9x_u8 bytes_per_pixel, v9x_u32 *depth)
{
    switch (bytes_per_pixel) {
    case 1u:
        *depth = 0ul;
        return 1;
    case 2u:
        *depth = 1ul;
        return 1;
    case 4u:
        *depth = 3ul;
        return 1;
    default:
        return 0;
    }
}

v9x_status v9x_intel_hsw_xy_color_blt(struct v9x_hsw_batch *batch,
                                      v9x_u8 bytes_per_pixel,
                                      v9x_u16 pitch_field,
                                      v9x_u16 x1, v9x_u16 y1,
                                      v9x_u16 x2, v9x_u16 y2,
                                      v9x_u32 base, v9x_u32 color)
{
    v9x_u32 dw[6];
    v9x_u32 depth;

    if (x2 <= x1 || y2 <= y1 || pitch_field == 0u ||
        !v9x_hsw_blt_depth(bytes_per_pixel, &depth)) {
        return V9X_STATUS_INVALID_ARGUMENT;
    }
    dw[0] = V9X_HSW_XY_COLOR_BLT;
    if (bytes_per_pixel == 4u) {
        dw[0] |= V9X_HSW_BLT_BYTE_MASK;
    }
    dw[1] = (depth << 24) | (V9X_HSW_BLT_ROP_PATCOPY << 16) |
            (v9x_u32)pitch_field;
    dw[2] = ((v9x_u32)y1 << 16) | (v9x_u32)x1;
    dw[3] = ((v9x_u32)y2 << 16) | (v9x_u32)x2;
    dw[4] = base;
    dw[5] = color;
    return v9x_hsw_mi(batch, dw, 6ul);
}

v9x_status v9x_intel_hsw_xy_src_copy_blt(struct v9x_hsw_batch *batch,
                                         v9x_u8 bytes_per_pixel,
                                         v9x_u16 dst_pitch,
                                         v9x_u16 dx1, v9x_u16 dy1,
                                         v9x_u16 dx2, v9x_u16 dy2,
                                         v9x_u32 dst_base,
                                         v9x_u16 src_pitch,
                                         v9x_u16 sx1, v9x_u16 sy1,
                                         v9x_u32 src_base)
{
    v9x_u32 dw[8];
    v9x_u32 depth;

    if (dx2 <= dx1 || dy2 <= dy1 || dst_pitch == 0u || src_pitch == 0u ||
        !v9x_hsw_blt_depth(bytes_per_pixel, &depth)) {
        return V9X_STATUS_INVALID_ARGUMENT;
    }
    v9x_intel_hsw_pack_copy(dw, depth, dst_pitch, dx1, dy1, dx2, dy2, dst_base,
                            src_pitch, sx1, sy1, src_base);
    return v9x_hsw_mi(batch, dw, 8ul);
}

/* The table entry whose header this is, or V9X_HSW_CMD_COUNT. */
static v9x_u16 v9x_hsw_lookup(v9x_u32 header)
{
    v9x_u16 index;
    v9x_u8 subtype;
    v9x_u8 opcode;
    v9x_u8 subop;

    subtype = (v9x_u8)((header >> 27) & 3ul);
    opcode = (v9x_u8)((header >> 24) & 7ul);
    subop = (v9x_u8)((header >> 16) & 0xfful);
    for (index = 0u; index < V9X_HSW_CMD_COUNT; ++index) {
        if (v9x_hsw_commands[index].subtype == subtype &&
            v9x_hsw_commands[index].opcode == opcode &&
            v9x_hsw_commands[index].subop == subop) {
            return index;
        }
    }
    return V9X_HSW_CMD_COUNT;
}

static v9x_status v9x_hsw_refuse(struct v9x_hsw_check *check,
                                 v9x_u16 result, v9x_u32 at,
                                 v9x_u32 header)
{
    check->result = result;
    check->at = at;
    check->header = header;
    return V9X_STATUS_INVALID_STATE;
}

/*
 * Ending on MI_BATCH_BUFFER_END with the total a whole number of qwords
 * (an MI_NOOP after it as padding) is i915's discipline for batch
 * buffers; the public PRM excerpts read here do not state it, and it is
 * kept as the conservative rule.
 */
v9x_status v9x_intel_hsw_3d_check(const v9x_u32 *dwords, v9x_u32 count,
                                  struct v9x_hsw_check *check)
{
    v9x_u32 at;
    v9x_u32 header;
    v9x_u32 length;
    v9x_u32 type;
    v9x_u32 mi;
    v9x_u16 command;

    if (dwords == 0 || check == 0) {
        return V9X_STATUS_INVALID_ARGUMENT;
    }
    check->result = V9X_HSW_CHECK_OK;
    check->at = 0ul;
    check->commands = 0ul;
    check->header = 0ul;

    at = 0ul;
    while (at < count) {
        header = dwords[at];
        type = header >> 29;
        if (type == 0ul) {
            mi = (header >> 23) & 0x3ful;
            if (header == V9X_HSW_MI_NOOP) {
                length = 1ul;
            } else if (header == V9X_HSW_MI_BATCH_BUFFER_END) {
                ++check->commands;
                ++at;
                /* At most one MI_NOOP may pad the end to a qword. */
                if (at < count && dwords[at] == V9X_HSW_MI_NOOP) {
                    ++at;
                }
                if (at != count) {
                    return v9x_hsw_refuse(check, V9X_HSW_CHECK_TRUNCATED, at,
                                          dwords[at]);
                }
                if ((count & 1ul) != 0ul) {
                    return v9x_hsw_refuse(check, V9X_HSW_CHECK_NOT_QWORD,
                                          at - 1ul, header);
                }
                return V9X_STATUS_OK;
            } else if (mi == 0x20ul && (header & 0xfful) == 2ul) {
                length = 4ul;
            } else if (mi == 0x22ul && (header & 0xfful) == 1ul) {
                length = 3ul;
            } else if (mi == 0x26ul && (header & 0x3ful) == 1ul) {
                /* MI_FLUSH_DW with a DWord write. */
                length = 3ul;
            } else if (header == V9X_HSW_MI_BATCH_BUFFER_START) {
                /* Only the flag-free form the builder emits. */
                length = 2ul;
            } else {
                return v9x_hsw_refuse(check, V9X_HSW_CHECK_UNKNOWN_COMMAND,
                                      at, header);
            }
        } else if (type == 3ul) {
            command = v9x_hsw_lookup(header);
            if (command == V9X_HSW_CMD_COUNT) {
                return v9x_hsw_refuse(check, V9X_HSW_CHECK_UNKNOWN_COMMAND,
                                      at, header);
            }
            if (v9x_hsw_commands[command].total == 1u) {
                length = 1ul;
            } else {
                length = (header & 0xfful) + 2ul;
                if (command == V9X_HSW_CMD_VERTEX_BUFFERS) {
                    if ((length - 1ul) % V9X_HSW_VB_DWORDS != 0ul) {
                        return v9x_hsw_refuse(check,
                                              V9X_HSW_CHECK_BAD_LENGTH, at,
                                              header);
                    }
                } else if (command == V9X_HSW_CMD_VERTEX_ELEMENTS) {
                    if ((length - 1ul) % V9X_HSW_VE_DWORDS != 0ul) {
                        return v9x_hsw_refuse(check,
                                              V9X_HSW_CHECK_BAD_LENGTH, at,
                                              header);
                    }
                } else if (length != v9x_hsw_commands[command].total) {
                    return v9x_hsw_refuse(check, V9X_HSW_CHECK_BAD_LENGTH,
                                          at, header);
                }
            }
        } else if (type == 2ul) {
            /* 2D client: XY_COLOR_BLT and XY_SRC_COPY_BLT, at their own
             * lengths; the byte mask and tiling bits may vary. */
            if ((header & 0xffc000fful) == V9X_HSW_XY_COLOR_BLT) {
                length = 6ul;
            } else if ((header & 0xffc000fful) == V9X_HSW_XY_SRC_COPY_BLT) {
                length = 8ul;
            } else {
                return v9x_hsw_refuse(check, V9X_HSW_CHECK_UNKNOWN_COMMAND,
                                      at, header);
            }
        } else {
            return v9x_hsw_refuse(check, V9X_HSW_CHECK_UNKNOWN_COMMAND, at,
                                  header);
        }
        if (length > count - at) {
            return v9x_hsw_refuse(check, V9X_HSW_CHECK_TRUNCATED, at, header);
        }
        at += length;
        ++check->commands;
    }
    return v9x_hsw_refuse(check, V9X_HSW_CHECK_NO_END, at, 0ul);
}

/* Phase C state values. */
#define V9X_HSW_FLOAT_ONE            ((v9x_u32)0x3f800000ul)
#define V9X_HSW_DEPTH_FORMAT_D32_FLOAT ((v9x_u32)1ul) /* Vol 2b 20:18 */
#define V9X_HSW_DEPTH_WRITE_ENABLE   ((v9x_u32)0x10000000ul) /* DW1 28 */
/* H5f4: 3DSTATE_DEPTH_BUFFER DW1 27 Stencil Write Enable; 3DSTATE_
 * STENCIL_BUFFER DW1 31 Stencil Buffer Enable (Haswell; recalled from
 * Mesa's Gen7 depth-stencil emit, not read in the PRM here). */
#define V9X_HSW_DEPTH_STENCIL_WRITE_ENABLE ((v9x_u32)0x08000000ul)
#define V9X_HSW_STENCIL_BUFFER_ENABLE      ((v9x_u32)0x80000000ul)
#define V9X_HSW_POINTER_MBO          ((v9x_u32)1ul)
#define V9X_HSW_NO_BOUND             ((v9x_u32)0xfffff000ul)
#define V9X_HSW_PAGE_MASK            ((v9x_u32)0x00000ffful)
#define V9X_HSW_INIT_WIDTH           ((v9x_u16)640u)
#define V9X_HSW_INIT_HEIGHT          ((v9x_u16)480u)

/*
 * GT2's push constant space is 16 KB (Vol 2b 3DSTATE_PUSH_CONSTANT_ALLOC_*:
 * offset 0-15 KB, size 0-16 KB). VS and PS take 8 KB each, HS, DS and GS
 * none, Mesa's Gen7 split. The URB starts after it, in 8 KB units, so at
 * 2. The VS URB takes 64 entries of one 512-bit row: GT2's minimum is 64
 * ("[64,1664]", divisible by 8 below 9 rows). HS, DS and GS get 0 entries,
 * valid while they are disabled, starting after VS's 4 KB.
 */
#define V9X_HSW_INIT_PUSH_KB         ((v9x_u8)8u)
#define V9X_HSW_INIT_URB_START       ((v9x_u8)2u)
#define V9X_HSW_INIT_URB_NEXT        ((v9x_u8)3u)
#define V9X_HSW_INIT_VS_ENTRIES      ((v9x_u16)64u)

v9x_status v9x_intel_hsw_init_state(v9x_u32 *image, v9x_u32 dwords)
{
    v9x_u32 index;

    if (image == 0 || dwords < V9X_HSW_INIT_STATE_BYTES / 4ul) {
        return V9X_STATUS_INVALID_ARGUMENT;
    }
    for (index = 0ul; index < dwords; ++index) {
        image[index] = 0ul;
    }
    /* CC_VIEWPORT (Vol 2d): minimum depth 0.0, maximum depth 1.0. */
    image[V9X_HSW_INIT_CC_VIEWPORT / 4ul + 1ul] = V9X_HSW_FLOAT_ONE;
    /* A NULL RENDER_SURFACE_STATE, the format Mesa gives its null
     * surface; binding table entry 0 is its offset from the surface state
     * base, which is the state base. */
    image[V9X_HSW_INIT_NULL_SURFACE / 4ul] =
        ((v9x_u32)V9X_HSW_SURFTYPE_NULL << 29) |
        ((v9x_u32)V9X_HSW_FMT_B8G8R8A8_UNORM << 18);
    image[V9X_HSW_INIT_BINDING_TABLE / 4ul] = V9X_HSW_INIT_NULL_SURFACE;
    return V9X_STATUS_OK;
}

/* One table command with an all-zero payload of its fixed length. */
static v9x_status v9x_hsw_emit_zero(struct v9x_hsw_batch *batch,
                                    v9x_u16 command)
{
    static const v9x_u32 zero[13] = { 0ul };

    return v9x_intel_hsw_3d_emit(batch, command, zero,
                                 (v9x_u32)v9x_hsw_commands[command].total -
                                     1ul);
}

/*
 * The order is i915's and Mesa's: pipeline, bases, URB, stages, then the
 * pointers. Every PIPE_CONTROL with CS stall also sets one of the bits
 * Vol 7 requires beside it (RT flush, scoreboard stall or a post-sync
 * operation). Vol 2b's MI_BATCH_BUFFER_START note fixes the end of every
 * 3D batch: CC pointers, then an RT-flush CS-stall PIPE_CONTROL. The
 * breadcrumb follows a CS-stall scoreboard PIPE_CONTROL, as i915 orders a
 * Gen7 post-sync write.
 */
/* 3DSTATE_SF DW2 Cull Mode 30:29, CULLMODE_NONE = 1 (Vol 2b). */
#define V9X_HSW_SF_CULL_NONE         ((v9x_u32)0x20000000ul)
/* 3DSTATE_WM DW1: Thread Dispatch Enable 29, Pixel Shader Kill Pixel 25,
 * Barycentric Mode 16:11. */
#define V9X_HSW_WM_DISPATCH          ((v9x_u32)0x20000000ul)
#define V9X_HSW_WM_KILL_PIXEL        ((v9x_u32)0x02000000ul)
/* PS Computed Depth Mode 24:23, PSCDEPTH_ON 1: the kernel writes the
 * depth in its render target write (oDepth). Recalled from Mesa's Gen7
 * WM upload (GEN7_WM_COMPUTED_DEPTH_MODE_SHIFT 23), not read in the PRM
 * here; first used by H4 of docs\plans\haswell-ps20-ps30-pixel-
 * shaders.md. */
#define V9X_HSW_WM_COMPUTED_DEPTH    ((v9x_u32)0x00800000ul)
/* 3DSTATE_PS DW4: Maximum Number of Threads 31:23 is the count minus 1
 * and must be odd; GT2 allows 7-203. 63 = 64 threads. */
#define V9X_HSW_PS_MAX_THREADS_FIELD ((v9x_u32)63ul)
/* Ivy Bridge GT1: 48 threads, Mesa's max_wm_threads - 1 (intel_hsw_3d.h). */
#define V9X_IVB_GT1_PS_MAX_THREADS_FIELD ((v9x_u32)47ul)
/* Ivy Bridge GT2 with Haswell's tuning (V9X_HSW_PS_THREADS_204): Mesa's
 * 172, as GT2's 204 is Haswell's. */
#define V9X_IVB_GT2_PS_MAX_THREADS_FIELD ((v9x_u32)171ul)
#define V9X_HSW_PS_SAMPLE_MASK_ONE   ((v9x_u32)0x00001000ul) /* 19:12 = 1 */
#define V9X_HSW_PS_PUSH_CONSTANTS    ((v9x_u32)0x00000800ul) /* 11 */
#define V9X_HSW_PS_ATTRIBUTE_ENABLE  ((v9x_u32)0x00000400ul)
#define V9X_HSW_PS_SIMD8             ((v9x_u32)0x00000001ul)
#define V9X_HSW_DRAW_SETUP_GRF       ((v9x_u8)4u)

/* 3DSTATE_CLIP DW2: Clip Enable 31, Clip Mode 15:13 (ACCEPT_ALL 4),
 * Perspective Divide Disable 9 (Vol 2b). With the divide on, the unit
 * divided x and y by the rhw D3D puts in w, even with clipping off: the
 * 4570 drew V9XDDP's rhw 0.05-8 scenes moved or not at all. */
#define V9X_HSW_CLIP_SCREEN_DW2 ((v9x_u32)0x80008200ul)

v9x_status v9x_intel_hsw_clip_screen(struct v9x_hsw_batch *batch)
{
    v9x_u32 payload[3];

    payload[0] = 0ul;
    payload[1] = V9X_HSW_CLIP_SCREEN_DW2;
    payload[2] = 0ul;
    return v9x_intel_hsw_3d_emit(batch, V9X_HSW_CMD_CLIP, payload, 3ul);
}

v9x_status v9x_intel_hsw_sf_screen(struct v9x_hsw_batch *batch)
{
    return v9x_intel_hsw_sf_screen_depth(batch, 0u);
}

/* DW1 Depth Buffer Surface Format 14:12 matches the depth buffer's. */
v9x_status v9x_intel_hsw_sf_screen_depth(struct v9x_hsw_batch *batch,
                                         v9x_u8 depth_format)
{
    return v9x_intel_hsw_sf_screen_cull(batch, depth_format,
                                        V9X_HSW_DRAW_CULL_NONE, 0ul, 0ul);
}

/* 3DSTATE_SF DW2 CULLMODE_BACK = 3, and DW1 Front Winding, bit 0:
 * FRONTWINDING_CW = 0, CCW = 1 (Vol 2b). */
#define V9X_HSW_SF_CULL_BACK         ((v9x_u32)0x60000000ul)
#define V9X_HSW_SF_FRONT_CCW         ((v9x_u32)0x00000001ul)
/* CULLMODE_FRONT = 2 (Vol 2b 3D_CullMode). Since H5f4 a clockwise cull
 * culls the front face rather than making counter-clockwise the front
 * and culling the back: the front stays clockwise for every draw, which
 * two-sided stencil's faces and vFace read. FRONT_CCW is no longer set. */
#define V9X_HSW_SF_CULL_FRONT        ((v9x_u32)0x40000000ul)

/* 3DSTATE_SF DW1 Global Depth Offset Enable Solid 9, Wireframe 8, Point 7
 * (Mesa's GEN6_SF_GLOBAL_DEPTH_OFFSET_*, from memory, not read in the PRM
 * here); DW4 the constant and DW5 the scale as floats, DW6 the clamp, 0
 * for none. H5f2. */
#define V9X_HSW_SF_DEPTH_OFFSET_ALL  ((v9x_u32)0x00000380ul)

/* Depth bias on for a nonzero constant or scale (payload[0] is DW1). */
static void v9x_hsw_sf_offset(v9x_u32 payload[6], v9x_u32 constant,
                              v9x_u32 scale)
{
    if (constant == 0ul && scale == 0ul) {
        return;
    }
    payload[0] |= V9X_HSW_SF_DEPTH_OFFSET_ALL;
    payload[3] = constant;
    payload[4] = scale;
}

/*
 * The cull with the front face clockwise: Direct3D's CCW cull is a
 * back-face cull, its CW cull a front-face cull (H5f4). Screen-space
 * winding, the same space the core's list path judges it in
 * (v9x_d3d_triangle_culled); V9XD32 T11's cull matrix checks the
 * direction on the chip, which is where the Rage 128's was found reversed
 * (c696d43a).
 */
v9x_status v9x_intel_hsw_sf_screen_cull(struct v9x_hsw_batch *batch,
                                        v9x_u8 depth_format, v9x_u8 cull,
                                        v9x_u32 offset_constant,
                                        v9x_u32 offset_scale)
{
    v9x_u32 payload[6];
    v9x_u32 index;

    if (depth_format > 7u || cull > V9X_HSW_DRAW_CULL_CCW) {
        return V9X_STATUS_INVALID_ARGUMENT;
    }
    for (index = 0ul; index < 6ul; ++index) {
        payload[index] = 0ul;
    }
    payload[0] = (v9x_u32)depth_format << 12;
    /* A draw in its own vertex format: the half pixel is the viewport
     * transform's (struct v9x_hsw_fvf), DW1 bit 1. */
    if (v9x_hsw_fvf_next != 0 && !v9x_hsw_fvf_next->object) {
        payload[0] |= (v9x_u32)0x00000002ul;
    }
    payload[1] = V9X_HSW_SF_CULL_NONE;
    if (cull == V9X_HSW_DRAW_CULL_CW) {
        payload[1] = V9X_HSW_SF_CULL_FRONT;
    } else if (cull == V9X_HSW_DRAW_CULL_CCW) {
        payload[1] = V9X_HSW_SF_CULL_BACK;
    }
    v9x_hsw_sf_offset(payload, offset_constant, offset_scale);
    return v9x_intel_hsw_3d_emit(batch, V9X_HSW_CMD_SF, payload, 6ul);
}

void v9x_intel_hsw_fvf_source(const struct v9x_hsw_fvf *fvf)
{
    v9x_hsw_fvf_next = fvf;
}

/* The TL attributes' elements (2 to 5) from the draw's own format: each
 * field where the format has it, else the TL conversion's default. */
static void v9x_hsw_fvf_elements(const struct v9x_hsw_fvf *fvf,
                                 struct v9x_hsw_vertex_element *elements)
{
    v9x_u32 index;
    v9x_u32 unit;

    for (index = 2ul; index < 6ul; ++index) {
        elements[index].buffer = 0u;
        elements[index].offset = 0u;
        elements[index].format = V9X_HSW_FMT_R32_FLOAT;
        elements[index].component[0] = V9X_HSW_VFCOMP_STORE_0;
        elements[index].component[1] = V9X_HSW_VFCOMP_STORE_0;
        elements[index].component[2] = V9X_HSW_VFCOMP_STORE_0;
        elements[index].component[3] = V9X_HSW_VFCOMP_STORE_1_FP;
    }
    if (fvf->diffuse != V9X_HSW_FVF_ABSENT) {
        elements[2].format = V9X_HSW_FMT_B8G8R8A8_UNORM;
        elements[2].offset = fvf->diffuse;
        for (index = 0ul; index < 4ul; ++index) {
            elements[2].component[index] = V9X_HSW_VFCOMP_STORE_SRC;
        }
    } else {
        for (index = 0ul; index < 4ul; ++index) {
            elements[2].component[index] = V9X_HSW_VFCOMP_STORE_1_FP;
        }
    }
    if (fvf->specular != V9X_HSW_FVF_ABSENT) {
        elements[3].format = V9X_HSW_FMT_B8G8R8A8_UNORM;
        elements[3].offset = fvf->specular;
        for (index = 0ul; index < 4ul; ++index) {
            elements[3].component[index] = V9X_HSW_VFCOMP_STORE_SRC;
        }
    }
    for (unit = 0ul; unit < 2ul; ++unit) {
        struct v9x_hsw_vertex_element *e = &elements[4ul + unit];

        if (fvf->tex[unit] == V9X_HSW_FVF_ABSENT ||
            fvf->tex_floats[unit] == 0u) {
            continue;
        }
        e->offset = fvf->tex[unit];
        e->component[0] = V9X_HSW_VFCOMP_STORE_SRC;
        if (fvf->tex_floats[unit] >= 2u) {
            e->format = V9X_HSW_FMT_R32G32_FLOAT;
            e->component[1] = V9X_HSW_VFCOMP_STORE_SRC;
        }
    }
}

/* The vertex stage's inputs (v9x_hsw_vs_elements' order) from the draw's
 * own object-space format: position, diffuse, specular, the two
 * coordinate pairs, then the normal when there is one. Returns the count. */
static v9x_u32 v9x_hsw_fvf_vs_elements(const struct v9x_hsw_fvf *fvf,
                                       struct v9x_hsw_vertex_element *elements)
{
    v9x_u32 index;
    v9x_u32 unit;
    v9x_u32 count;

    for (index = 0ul; index < 6ul; ++index) {
        elements[index].buffer = 0u;
        elements[index].offset = 0u;
        elements[index].format = V9X_HSW_FMT_R32_FLOAT;
        elements[index].component[0] = V9X_HSW_VFCOMP_STORE_0;
        elements[index].component[1] = V9X_HSW_VFCOMP_STORE_0;
        elements[index].component[2] = V9X_HSW_VFCOMP_STORE_0;
        elements[index].component[3] = V9X_HSW_VFCOMP_STORE_0;
    }
    elements[0].format = V9X_HSW_FMT_R32G32B32_FLOAT;
    elements[0].component[0] = V9X_HSW_VFCOMP_STORE_SRC;
    elements[0].component[1] = V9X_HSW_VFCOMP_STORE_SRC;
    elements[0].component[2] = V9X_HSW_VFCOMP_STORE_SRC;
    elements[0].component[3] = V9X_HSW_VFCOMP_STORE_1_FP;
    for (index = 0ul; index < 4ul; ++index) {
        elements[1].component[index] = V9X_HSW_VFCOMP_STORE_1_FP;
    }
    if (fvf->diffuse != V9X_HSW_FVF_ABSENT) {
        elements[1].format = V9X_HSW_FMT_B8G8R8A8_UNORM;
        elements[1].offset = fvf->diffuse;
        for (index = 0ul; index < 4ul; ++index) {
            elements[1].component[index] = V9X_HSW_VFCOMP_STORE_SRC;
        }
    }
    if (fvf->specular != V9X_HSW_FVF_ABSENT) {
        elements[2].format = V9X_HSW_FMT_B8G8R8A8_UNORM;
        elements[2].offset = fvf->specular;
        for (index = 0ul; index < 4ul; ++index) {
            elements[2].component[index] = V9X_HSW_VFCOMP_STORE_SRC;
        }
    }
    /* A set of n floats as Direct3D extends it for its texture matrix:
     * 1 after the last float, 0 past it - (u, 1, 0, 0), (u, v, 1, 0),
     * (u, v, w, 1). An absent set is (0, 0, 0, 1). */
    for (unit = 0ul; unit < 2ul; ++unit) {
        struct v9x_hsw_vertex_element *e = &elements[3ul + unit];
        v9x_u32 floats = fvf->tex_floats[unit];
        v9x_u32 k;

        e->component[3] = V9X_HSW_VFCOMP_STORE_1_FP;
        if (fvf->tex[unit] == V9X_HSW_FVF_ABSENT || floats == 0ul) {
            continue;
        }
        if (floats > 4ul) {
            floats = 4ul;
        }
        e->offset = fvf->tex[unit];
        e->format = floats == 1ul ? V9X_HSW_FMT_R32_FLOAT
                  : floats == 2ul ? V9X_HSW_FMT_R32G32_FLOAT
                  : floats == 3ul ? V9X_HSW_FMT_R32G32B32_FLOAT
                                  : V9X_HSW_FMT_R32G32B32A32_FLOAT;
        for (k = 0ul; k < 4ul; ++k) {
            e->component[k] = k < floats ? V9X_HSW_VFCOMP_STORE_SRC
                            : k == floats ? V9X_HSW_VFCOMP_STORE_1_FP
                                          : V9X_HSW_VFCOMP_STORE_0;
        }
    }
    count = (v9x_u32)V9X_HSW_VS_INPUTS;
    if (fvf->normal != V9X_HSW_FVF_ABSENT) {
        elements[5].format = V9X_HSW_FMT_R32G32B32_FLOAT;
        elements[5].offset = fvf->normal;
        elements[5].component[0] = V9X_HSW_VFCOMP_STORE_SRC;
        elements[5].component[1] = V9X_HSW_VFCOMP_STORE_SRC;
        elements[5].component[2] = V9X_HSW_VFCOMP_STORE_SRC;
        ++count;
    }
    /* A wide kernel's sets 2 and 3, extended as sets 0 and 1 are. */
    for (unit = 2ul; fvf->wide && unit < 4ul; ++unit) {
        struct v9x_hsw_vertex_element *e = &elements[count++];
        v9x_u32 floats = fvf->tex_floats[unit];
        v9x_u32 k;

        e->buffer = 0u;
        e->offset = 0u;
        e->format = V9X_HSW_FMT_R32_FLOAT;
        e->component[0] = V9X_HSW_VFCOMP_STORE_0;
        e->component[1] = V9X_HSW_VFCOMP_STORE_0;
        e->component[2] = V9X_HSW_VFCOMP_STORE_0;
        e->component[3] = V9X_HSW_VFCOMP_STORE_1_FP;
        if (fvf->tex[unit] == V9X_HSW_FVF_ABSENT || floats == 0ul) {
            continue;
        }
        if (floats > 4ul) {
            floats = 4ul;
        }
        e->offset = fvf->tex[unit];
        e->format = floats == 1ul ? V9X_HSW_FMT_R32_FLOAT
                  : floats == 2ul ? V9X_HSW_FMT_R32G32_FLOAT
                  : floats == 3ul ? V9X_HSW_FMT_R32G32B32_FLOAT
                                  : V9X_HSW_FMT_R32G32B32A32_FLOAT;
        for (k = 0ul; k < 4ul; ++k) {
            e->component[k] = k < floats ? V9X_HSW_VFCOMP_STORE_SRC
                            : k == floats ? V9X_HSW_VFCOMP_STORE_1_FP
                                          : V9X_HSW_VFCOMP_STORE_0;
        }
    }
    /* A point size, the last input (V9X_R3D_TNL_IN_PSIZE). */
    if (fvf->points && fvf->psize != V9X_HSW_FVF_ABSENT) {
        struct v9x_hsw_vertex_element *e = &elements[count++];

        e->buffer = 0u;
        e->offset = fvf->psize;
        e->format = V9X_HSW_FMT_R32_FLOAT;
        e->component[0] = V9X_HSW_VFCOMP_STORE_SRC;
        e->component[1] = V9X_HSW_VFCOMP_STORE_0;
        e->component[2] = V9X_HSW_VFCOMP_STORE_0;
        e->component[3] = V9X_HSW_VFCOMP_STORE_1_FP;
    }
    return count;
}

/* DW1: Number of SF Output Attributes 27:22, Vertex URB Entry Read
 * Length 15:11, Read Offset 9:4; DW2-13 swizzles and enables, all 0. */
v9x_status v9x_intel_hsw_sbe(struct v9x_hsw_batch *batch, v9x_u8 outputs,
                             v9x_u8 read_offset, v9x_u8 read_length)
{
    return v9x_intel_hsw_sbe_constant(batch, outputs, read_offset,
                                      read_length, 0ul);
}

v9x_status v9x_intel_hsw_sbe_constant(struct v9x_hsw_batch *batch,
                                      v9x_u8 outputs, v9x_u8 read_offset,
                                      v9x_u8 read_length,
                                      v9x_u32 constant_mask)
{
    v9x_u32 payload[13];
    v9x_u32 index;

    if (outputs > 32u || read_offset > 0x3fu || read_length == 0u ||
        read_length > 16u) {
        return V9X_STATUS_INVALID_ARGUMENT;
    }
    for (index = 0ul; index < 13ul; ++index) {
        payload[index] = 0ul;
    }
    payload[0] = ((v9x_u32)outputs << 22) | ((v9x_u32)read_length << 11) |
                 ((v9x_u32)read_offset << 4);
    payload[10] = constant_mask;
    return v9x_intel_hsw_3d_emit(batch, V9X_HSW_CMD_SBE, payload, 13ul);
}

/* SBE for a point list: DW10 Point Sprite Texture Coordinate Enable, one
 * bit an attribute, the origin (DW1 bit 20) upper left, Direct3D's. */
static v9x_status v9x_hsw_sbe_sprite(struct v9x_hsw_batch *batch,
                                     v9x_u8 outputs, v9x_u8 read_length,
                                     v9x_u32 constant_mask,
                                     v9x_u32 sprite_mask)
{
    v9x_u32 payload[13];
    v9x_u32 index;

    for (index = 0ul; index < 13ul; ++index) {
        payload[index] = 0ul;
    }
    payload[0] = ((v9x_u32)outputs << 22) | ((v9x_u32)read_length << 11) |
                 ((v9x_u32)1u << 4);
    payload[9] = sprite_mask;
    payload[10] = constant_mask;
    return v9x_intel_hsw_3d_emit(batch, V9X_HSW_CMD_SBE, payload, 13ul);
}

/* kill: V9X_HSW_WM_KILL_PIXEL when the kernel can discard pixels, which
 * Vol 2b requires the WM to know of; 0 otherwise. */
static v9x_status v9x_hsw_wm(struct v9x_hsw_batch *batch, v9x_u8 barycentric,
                             v9x_u32 kill)
{
    v9x_u32 payload[2];

    if (barycentric > 0x3fu) {
        return V9X_STATUS_INVALID_ARGUMENT;
    }
    payload[0] = V9X_HSW_WM_DISPATCH | kill | ((v9x_u32)barycentric << 11);
    payload[1] = 0ul;
    return v9x_intel_hsw_3d_emit(batch, V9X_HSW_CMD_WM, payload, 2ul);
}

/*
 * Kill Pixel for a draw: for a kernel's discard and the blend state's alpha
 * test, and on Haswell for every draw with a depth buffer, so its depth
 * test and write are made after the shader (2026-12-21). Made before it,
 * the early test let surfaces drawn at nearly one depth win and lose
 * pixels from frame to frame: a paused UT2003's held weapon flickered
 * along its parts' edges, 20 pixels a frame at 102 PS threads, 110 at
 * 204, 7 at 64 - a race that more threads in flight make more of. With
 * every draw late, eight paused frames agreed on every weapon pixel;
 * synchronous batches, unshared batches, a depth stall before every
 * appended draw, and the HiZ raw stall optimisation off each left it.
 * Final Reality's robot specks (v9x_hsw_depth_state_append) were the same
 * kind. 3DMark 2001 SE 28990 and 28802 against 29184 (about -1 %). The
 * PSD's single port dispatch (hsw_wa.c), which cured the HUD's and the
 * foliage's specks, does not stand in for it: with it and the early test
 * the weapon flickered again, 9 pixels a frame at 204 threads. Ivy Bridge
 * too since it runs 172 threads, not 64 (2026-12-27): the race grows with
 * the threads, and no game has been run there to say it is absent.
 */
static v9x_u32 v9x_hsw_wm_kill(const struct v9x_hsw_draw *draw, int kills)
{
    return kills || draw->alpha_test || draw->depth_buffer != 0ul
               ? V9X_HSW_WM_KILL_PIXEL : 0ul;
}

/*
 * The depth-stencil state pointer of a draw appended to an open batch.
 * When it changes the depth test or write the draw before made, the depth
 * stall, depth cache flush and depth stall the workload sends before its
 * depth buffer state come first: without them the two draws' depth tests
 * disagreed. Final Reality's robots draw each triangle opaque with depth
 * writes, then again adding a highlight with writes off and LESSEQUAL;
 * the first was appended, and the second failed against it in specks and
 * wedges that changed every frame (the M4800, 2026-12-20). Compared by
 * what the state says (depth_key), not where it is: each change of any
 * state writes a new block, and a stall for every such draw cost 3DMark
 * 2000 3.5 %. The workload notes what it sent (v9x_hsw_depth_state_last;
 * all ones when unknown).
 */
static v9x_u32 v9x_hsw_depth_state_last = 0xfffffffful;

static void v9x_hsw_depth_state_append(struct v9x_hsw_batch *batch,
                                       const struct v9x_hsw_draw *draw)
{
    v9x_u32 state = draw->depth_buffer != 0ul ? draw->depth_test
                                              : V9X_HSW_INIT_DEPTH_STENCIL;
    v9x_u32 key = draw->depth_buffer != 0ul ? draw->depth_key : 0ul;

    if (key != v9x_hsw_depth_state_last && draw->depth_buffer != 0ul) {
        v9x_intel_hsw_pipe_control(batch, V9X_HSW_PC_DEPTH_STALL, 0ul, 0ul);
        v9x_intel_hsw_pipe_control(batch, V9X_HSW_PC_DEPTH_CACHE_FLUSH, 0ul,
                                   0ul);
        v9x_intel_hsw_pipe_control(batch, V9X_HSW_PC_DEPTH_STALL, 0ul, 0ul);
    }
    v9x_hsw_depth_state_last = key;
    v9x_intel_hsw_state_pointer(batch, V9X_HSW_CMD_DEPTH_STENCIL_PTRS,
                                state | V9X_HSW_POINTER_MBO);
}

v9x_status v9x_intel_hsw_wm(struct v9x_hsw_batch *batch, v9x_u8 barycentric)
{
    return v9x_hsw_wm(batch, barycentric, 0ul);
}

/* DW1 Kernel Start Pointer[0] 31:6; DW2 Sampler Count 29:27 (in fours),
 * Binding Table Entry Count 25:18; DW3 no scratch; DW4 threads, sample
 * mask (HSW, matching 3DSTATE_SAMPLE_MASK), attribute enable, 8 Pixel
 * Dispatch Enable; DW5 Dispatch GRF Start Register for Constant/Setup
 * Data [0] 22:16. push: V9X_HSW_PS_PUSH_CONSTANTS (DW4 11) when CONSTANT_PS
 * supplies registers ahead of the setup data, else 0. */
/* Set while v9x_intel_hsw_ps_simd8 emits a SIMD16 fixed-function PS. */
static int v9x_hsw_ps_dispatch16;

static v9x_status v9x_hsw_ps_simd8(struct v9x_hsw_batch *batch,
                                   v9x_u32 kernel, v9x_u8 binding_entries,
                                   v9x_u8 samplers, v9x_u8 attributes,
                                   v9x_u8 grf_start, v9x_u32 push)
{
    v9x_u32 payload[7];

    if ((kernel & 0x3ful) != 0ul || grf_start > 0x7fu || samplers > 4u) {
        return V9X_STATUS_INVALID_ARGUMENT;
    }
    payload[0] = kernel;
    payload[1] = ((v9x_u32)samplers << 27) |
                 ((v9x_u32)binding_entries << 18);
    payload[2] = 0ul;
    if (v9x_hsw_3d_is_ivb()) {
        /* IVB: threads at 31:24 (GT2 has 172, GT1 48, Mesa), no Sample
         * Mask. */
        payload[3] = ((v9x_hsw_3d_is_ivb_gt1() ?
                           V9X_IVB_GT1_PS_MAX_THREADS_FIELD :
                       v9x_hsw_ps_threads_204 ?
                           V9X_IVB_GT2_PS_MAX_THREADS_FIELD :
                           V9X_HSW_PS_MAX_THREADS_FIELD) << 24) |
                     V9X_HSW_PS_SIMD8;
    } else {
        /* V9X_HSW_PS_THREADS_204: GT2's 204 (Mesa's max_wm_threads). At
         * 204, with the PSD dispatching on both ports, a paused UT2003
         * frame changed in 2x2 subspans from one frame to the next - its
         * HUD's layers, its foliage; 102 only made that rarer. The PSD's
         * single port dispatch (hsw_wa.c) drew it clean at 204, where
         * 102 and 204 then score alike in 3DMark 2001 SE (28553, 28502;
         * 2026-12-21). */
        payload[3] = (((v9x_hsw_ps_threads_204 && !v9x_hsw_3d_gt1) ?
                           203ul :
                           V9X_HSW_PS_MAX_THREADS_FIELD)
                      << 23) |
                     V9X_HSW_PS_SAMPLE_MASK_ONE | V9X_HSW_PS_SIMD8;
    }
    if (attributes != 0u) {
        payload[3] |= V9X_HSW_PS_ATTRIBUTE_ENABLE;
    }
    payload[3] |= push;
    /* The fixed-function kernel built 16 wide: 16 Pixel Dispatch Enable
     * (DW4 1) alone, set here rather than read back out of the batch,
     * which is write-combining memory (2026-12-17). */
    if (v9x_hsw_ps_dispatch16) {
        payload[3] = (payload[3] & ~V9X_HSW_PS_SIMD8) | 0x2ul;
    }
    payload[4] = (v9x_u32)grf_start << 16;
    payload[5] = 0ul;
    payload[6] = 0ul;
    return v9x_intel_hsw_3d_emit(batch, V9X_HSW_CMD_PS, payload, 7ul);
}

v9x_status v9x_intel_hsw_ps_simd8(struct v9x_hsw_batch *batch,
                                  v9x_u32 kernel, v9x_u8 binding_entries,
                                  v9x_u8 samplers, v9x_u8 attributes,
                                  v9x_u8 grf_start)
{
    v9x_status status;

    if (!v9x_hsw_ps16 || v9x_hsw_3d_is_ivb()) {
        return v9x_hsw_ps_simd8(batch, kernel, binding_entries, samplers,
                                attributes, grf_start, 0ul);
    }
    /* The fixed-function kernel built 16 wide (hsw_eu.c): 16 Pixel
     * Dispatch Enable (DW4 1) alone, so KSP0 is the SIMD16 kernel, and its
     * setup data after the SIMD16 payload's four barycentric registers. */
    v9x_hsw_ps_dispatch16 = 1;
    status = v9x_hsw_ps_simd8(batch, kernel, binding_entries, samplers,
                              attributes, (v9x_u8)(grf_start + 2u), 0ul);
    v9x_hsw_ps_dispatch16 = 0;
    return status;
}

v9x_status v9x_intel_hsw_draw_state(v9x_u32 *image, v9x_u32 dwords,
                                    const v9x_u32 rt[2], v9x_u16 width,
                                    v9x_u16 height, v9x_u32 pitch,
                                    const v9x_u32 vertices[18])
{
    v9x_u32 index;
    v9x_u32 n;

    if (image == 0 || rt == 0 || vertices == 0 ||
        dwords < V9X_HSW_DRAW_STATE_BYTES / 4ul) {
        return V9X_STATUS_INVALID_ARGUMENT;
    }
    for (n = 0ul; n < 2ul; ++n) {
        if (v9x_intel_hsw_surface_2d(
                image + V9X_HSW_DRAW_RT_SURFACE(n) / 4ul,
                V9X_HSW_FMT_B8G8R8A8_UNORM, rt[n], width, height, pitch) !=
            V9X_STATUS_OK) {
            return V9X_STATUS_INVALID_ARGUMENT;
        }
        image[V9X_HSW_DRAW_BINDING_TABLE(n) / 4ul] =
            V9X_HSW_DRAW_RT_SURFACE(n);
    }
    for (index = 0ul; index < 18ul; ++index) {
        image[V9X_HSW_DRAW_VERTICES / 4ul + index] = vertices[index];
    }
    return V9X_STATUS_OK;
}

/* SAMPLER_STATE DW3 TCX 8:6, TCY 5:3, TCZ 2:0 (Vol 2d); TEXCOORDMODE_CLAMP
 * is 2 (Vol 2a). BLEND_STATE's alpha test function is COMPAREFUNCTION_
 * GREATER, 5 (Vol 2a 3D_Compare_Function). */
#define V9X_HSW_TEXCOORD_CLAMP_ALL   ((v9x_u32)((2ul << 6) | (2ul << 3) | 2ul))
#define V9X_HSW_TEXCOORD_WRAP_ALL    ((v9x_u32)0ul)
#define V9X_HSW_TEXCOORD_MIRROR_ALL  ((v9x_u32)((1ul << 6) | (1ul << 3) | 1ul))
#define V9X_HSW_COMPARE_GREATER      ((v9x_u8)5u)
/* MAPFILTER_LINEAR (Vol 2d), BLENDFACTOR_SRC_ALPHA and INV_SRC_ALPHA,
 * BLENDFUNCTION_ADD (Vol 2a). */
#define V9X_HSW_MAPFILTER_LINEAR     ((v9x_u8)1u)
#define V9X_HSW_BLENDFACTOR_SRC_ALPHA ((v9x_u8)0x03u)
#define V9X_HSW_BLENDFACTOR_INV_SRC_ALPHA ((v9x_u8)0x13u)

/* One SAMPLER_STATE of E's kind - no mips, the shared border colour - as
 * samplers 0 and 1 of the set at offset: the generator samples texture 1
 * with sampler 1 since render interface step 4, and the probe's two-stage
 * draws were measured with one sampler for both. */
static void v9x_hsw_shade_sampler(v9x_u32 *image, v9x_u32 offset,
                                  v9x_u8 filter, v9x_u32 address)
{
    struct v9x_hsw_sampler sampler;

    sampler.mip_filter = 0u;
    sampler.mag_filter = filter;
    sampler.min_filter = filter;
    sampler.min_lod = 0u;
    sampler.max_lod = 0u;
    sampler.border_color_pointer = V9X_HSW_SHADE_BORDER_COLOR;
    sampler.dw3 = address;
    sampler.lod_bias = 0u;
    v9x_intel_hsw_sampler(image + offset / 4ul, &sampler);
    v9x_intel_hsw_sampler(image + (offset + V9X_HSW_SAMPLER_BYTES) / 4ul,
                          &sampler);
}

v9x_status v9x_intel_hsw_shade_state(v9x_u32 *image, v9x_u32 dwords,
                                     v9x_u32 state_base, const v9x_u32 rt[2],
                                     v9x_u16 width, v9x_u16 height,
                                     v9x_u32 pitch, v9x_u8 alpha_ref)
{
    struct v9x_hsw_blend blend;
    v9x_u32 n;

    if (image == 0 || rt == 0 || dwords < V9X_HSW_SHADE_STATE_BYTES / 4ul) {
        return V9X_STATUS_INVALID_ARGUMENT;
    }
    for (n = 0ul; n < 2ul; ++n) {
        if (v9x_intel_hsw_surface_2d(
                image + V9X_HSW_DRAW_RT_SURFACE(n) / 4ul,
                V9X_HSW_FMT_B8G8R8A8_UNORM, rt[n], width, height, pitch) !=
                V9X_STATUS_OK ||
            v9x_intel_hsw_surface_2d(
                image + V9X_HSW_SHADE_TEX_SURFACE(n) / 4ul,
                V9X_HSW_FMT_B8G8R8A8_UNORM,
                state_base + V9X_HSW_SHADE_TEXTURE(n),
                V9X_HSW_SHADE_TEXTURE_SIDE, V9X_HSW_SHADE_TEXTURE_SIDE,
                (v9x_u32)V9X_HSW_SHADE_TEXTURE_SIDE * 4ul) !=
                V9X_STATUS_OK) {
            return V9X_STATUS_INVALID_ARGUMENT;
        }
        image[V9X_HSW_SHADE_BINDING_TABLE(n) / 4ul] =
            V9X_HSW_DRAW_RT_SURFACE(n);
        image[V9X_HSW_SHADE_BINDING_TABLE(n) / 4ul + 1ul] =
            V9X_HSW_SHADE_TEX_SURFACE(0);
        image[V9X_HSW_SHADE_BINDING_TABLE(n) / 4ul + 2ul] =
            V9X_HSW_SHADE_TEX_SURFACE(1);
    }

    v9x_hsw_shade_sampler(image, V9X_HSW_SHADE_SAMPLER, 0u,
                          V9X_HSW_TEXCOORD_CLAMP_ALL);

    blend.enable = 0u;
    blend.color_function = 0u;
    blend.src_factor = 0u;
    blend.dst_factor = 0u;
    blend.independent_alpha = 0u;
    blend.alpha_function = 0u;
    blend.src_alpha_factor = 0u;
    blend.dst_alpha_factor = 0u;
    blend.write_disable = 0u;
    blend.alpha_test = 1u;
    blend.alpha_function_test = V9X_HSW_COMPARE_GREATER;
    v9x_intel_hsw_blend(image + V9X_HSW_SHADE_BLEND_ALPHA_TEST / 4ul, &blend);

    v9x_hsw_shade_sampler(image, V9X_HSW_SHADE_SAMPLER_LINEAR,
                          V9X_HSW_MAPFILTER_LINEAR,
                          V9X_HSW_TEXCOORD_CLAMP_ALL);
    v9x_hsw_shade_sampler(image, V9X_HSW_SHADE_SAMPLER_WRAP, 0u,
                          V9X_HSW_TEXCOORD_WRAP_ALL);
    v9x_hsw_shade_sampler(image, V9X_HSW_SHADE_SAMPLER_MIRROR, 0u,
                          V9X_HSW_TEXCOORD_MIRROR_ALL);
    /* Alpha uses the colour's factors while Independent Alpha Blend is
     * off (Vol 2d BLEND_STATE). */
    blend.alpha_test = 0u;
    blend.alpha_function_test = 0u;
    blend.enable = 1u;
    blend.color_function = 0u;
    blend.src_factor = V9X_HSW_BLENDFACTOR_SRC_ALPHA;
    blend.dst_factor = V9X_HSW_BLENDFACTOR_INV_SRC_ALPHA;
    v9x_intel_hsw_blend(image + V9X_HSW_SHADE_BLEND_ALPHA / 4ul, &blend);
    /* Phase F2b: blending off, every channel's write disabled. */
    blend.enable = 0u;
    blend.src_factor = 0u;
    blend.dst_factor = 0u;
    blend.write_disable = 0xfu;
    v9x_intel_hsw_blend(image + V9X_HSW_SHADE_BLEND_NO_COLOUR / 4ul, &blend);

    /* COMPAREFUNCTION_ALWAYS 0, LESS 2 (Vol 2a). */
    v9x_intel_hsw_depth_stencil(image + V9X_HSW_SHADE_DS_ALWAYS / 4ul, 1u,
                                0u, 1u);
    v9x_intel_hsw_depth_stencil(image + V9X_HSW_SHADE_DS_LESS / 4ul, 1u,
                                2u, 1u);
    /* LEQUAL 4 (Vol 2a), Phase F2b. */
    v9x_intel_hsw_depth_stencil(image + V9X_HSW_SHADE_DS_LEQUAL / 4ul, 1u,
                                4u, 1u);
    return v9x_intel_hsw_cc_state(image + V9X_HSW_SHADE_CC / 4ul, alpha_ref,
                                  0);
}

/*
 * The VUE the VF writes with the VS disabled: a header of four zeros,
 * position (x, y, 0, 1.0), then the attributes (Vol 7 VUE layout; the
 * order i915's Gen7 render copy uses). One attribute is D's colour; four
 * are E's diffuse, specular and two texture coordinate pairs (u, v, 0,
 * 1.0).
 */
/*
 * With the vertex stage on, the VF writes the VS's five inputs and no
 * header (Vol 7 p450-451: a VUE the VF writes needs none when the VS is
 * enabled): the TL vertex's first four floats as the object position x y
 * z w, then the same diffuse, specular and texture coordinates the TL form
 * fetches (spec note, "Vertex elements").
 */
static void v9x_hsw_vs_elements(const struct v9x_hsw_draw *draw,
                                struct v9x_hsw_vertex_element *elements)
{
    v9x_u32 index;

    for (index = 0ul; index < (v9x_u32)V9X_HSW_VS_INPUTS; ++index) {
        elements[index].buffer = 0u;
        elements[index].offset = 0u;
        elements[index].component[0] = V9X_HSW_VFCOMP_STORE_SRC;
        elements[index].component[1] = V9X_HSW_VFCOMP_STORE_SRC;
        elements[index].component[2] = V9X_HSW_VFCOMP_STORE_SRC;
        elements[index].component[3] = V9X_HSW_VFCOMP_STORE_SRC;
    }
    elements[0].format = V9X_HSW_FMT_R32G32B32A32_FLOAT;
    elements[1].format = V9X_HSW_FMT_B8G8R8A8_UNORM;
    elements[1].offset = 16u;
    elements[2].format = V9X_HSW_FMT_B8G8R8A8_UNORM;
    elements[2].offset = 20u;
    for (index = 3ul; index < 5ul; ++index) {
        elements[index].format = V9X_HSW_FMT_R32G32_FLOAT;
        elements[index].offset = 24u;
        elements[index].component[2] = V9X_HSW_VFCOMP_STORE_0;
        elements[index].component[3] = V9X_HSW_VFCOMP_STORE_1_FP;
    }
    if (draw->tl_uv1) {
        elements[4].offset = V9X_HSW_TL_VERTEX_BYTES;
    }
    /* Step 4: the normal from its own buffer, w zero. */
    elements[5].buffer = 1u;
    elements[5].offset = 0u;
    elements[5].format = V9X_HSW_FMT_R32G32B32_FLOAT;
    elements[5].component[0] = V9X_HSW_VFCOMP_STORE_SRC;
    elements[5].component[1] = V9X_HSW_VFCOMP_STORE_SRC;
    elements[5].component[2] = V9X_HSW_VFCOMP_STORE_SRC;
    elements[5].component[3] = V9X_HSW_VFCOMP_STORE_0;
}

/* The setup GRF and binding count the shaded draw's PS takes, defined with
 * the workload below. */
#define V9X_HSW_DRAW_SETUP_GRF_SEG ((v9x_u8)4u)

/*
 * Step 3b: each further draw of the batch, after the first. Its fragment
 * state pointers, its PS kernel (the shaded draw's binding and sampler
 * counts), its push constants behind the PRM's dummy primitive, then its
 * indices. Nothing between them flushes: these are the commands Mesa
 * changes between draws.
 */
static void v9x_hsw_vs_segments(struct v9x_hsw_batch *batch,
                                const struct v9x_hsw_draw *draw,
                                const struct v9x_hsw_vs_draw *vs)
{
    const struct v9x_hsw_vs_segment *seg;
    v9x_u32 index;

    for (index = 0ul; index < (v9x_u32)vs->segment_count; ++index) {
        seg = &vs->segments[index];
        v9x_intel_hsw_state_pointer(batch, V9X_HSW_CMD_BINDING_TABLE_PTRS_PS,
                                    seg->binding_table);
        v9x_intel_hsw_state_pointer(batch, V9X_HSW_CMD_SAMPLER_PTRS_PS,
                                    seg->sampler);
        v9x_intel_hsw_state_pointer(batch, V9X_HSW_CMD_BLEND_PTRS,
                                    seg->blend | V9X_HSW_POINTER_MBO);
        v9x_hsw_depth_state_last = 0xfffffffful;  /* unknown: stall */
        v9x_intel_hsw_state_pointer(batch, V9X_HSW_CMD_DEPTH_STENCIL_PTRS,
                                    (draw->depth_buffer != 0ul ?
                                         seg->depth_test :
                                         V9X_HSW_INIT_DEPTH_STENCIL) |
                                        V9X_HSW_POINTER_MBO);
        v9x_intel_hsw_state_pointer(batch, V9X_HSW_CMD_CC_PTRS,
                                    seg->cc | V9X_HSW_POINTER_MBO);
        v9x_intel_hsw_ps_simd8(batch, seg->kernel,
                               V9X_HSW_SHADE_BINDING_ENTRIES, 1u, 1u,
                               V9X_HSW_DRAW_SETUP_GRF_SEG);
        v9x_intel_hsw_constant_vs(batch, vs->constant_grfs, seg->constants);
        v9x_intel_hsw_3dprimitive_indexed_at(batch, V9X_HSW_PRIM_TRILIST,
                                             seg->index_count,
                                             seg->first_index, 0ul);
    }
}

static v9x_status v9x_hsw_draw_vertices(struct v9x_hsw_batch *batch,
                                        const struct v9x_hsw_draw *draw,
                                        const struct v9x_hsw_vs_draw *vs)
{
    struct v9x_hsw_vertex_element elements[16];
    v9x_u32 index;
    v9x_u32 count;
    v9x_u32 vertices;
    v9x_u16 stride;
    int wide;
    int wide9;

    wide9 = draw->attributes == V9X_HSW_WIDE9_ATTRIBUTES;
    wide = draw->attributes == V9X_HSW_WIDE_ATTRIBUTES || wide9;
    count = wide9 ? 2ul + (v9x_u32)V9X_HSW_WIDE9_ATTRIBUTES :
            wide ? 8ul :
            draw->attributes == V9X_HSW_SHADE_ATTRIBUTES ? 6ul : 3ul;
    stride = draw->tl_vertices ? (draw->tl_uv1 ? V9X_HSW_TL2_VERTEX_BYTES :
                                                 V9X_HSW_TL_VERTEX_BYTES) :
             wide9 ? V9X_HSW_WIDE9_VERTEX_BYTES :
             wide ? V9X_HSW_WIDE_VERTEX_BYTES :
             draw->attributes == V9X_HSW_SHADE_ATTRIBUTES ?
                 V9X_HSW_SHADE_VERTEX_BYTES :
             draw->depth_buffer != 0ul ? V9X_HSW_DEPTH_VERTEX_BYTES :
                                         V9X_HSW_DRAW_VERTEX_BYTES;
    for (index = 0ul; index < count; ++index) {
        elements[index].buffer = 0u;
        elements[index].format = V9X_HSW_FMT_R32G32B32A32_FLOAT;
        elements[index].offset = 0u;
        elements[index].component[0] = V9X_HSW_VFCOMP_STORE_SRC;
        elements[index].component[1] = V9X_HSW_VFCOMP_STORE_SRC;
        elements[index].component[2] = V9X_HSW_VFCOMP_STORE_SRC;
        elements[index].component[3] = V9X_HSW_VFCOMP_STORE_SRC;
    }
    for (index = 0ul; index < 4ul; ++index) {
        elements[0].component[index] = V9X_HSW_VFCOMP_STORE_0;
    }
    elements[1].format = V9X_HSW_FMT_R32G32_FLOAT;
    elements[1].component[2] = V9X_HSW_VFCOMP_STORE_0;
    elements[1].component[3] = V9X_HSW_VFCOMP_STORE_1_FP;
    elements[2].offset = 8u;
    if (draw->depth_buffer != 0ul) {
        /* Position x, y, z, 1.0; colour after it. */
        elements[1].format = V9X_HSW_FMT_R32G32B32_FLOAT;
        elements[1].component[2] = V9X_HSW_VFCOMP_STORE_SRC;
        elements[2].offset = 12u;
    }
    if (draw->tl_vertices) {
        /* sx sy sz rhw as the position, so w carries rhw; the colours as
         * B8G8R8A8_UNORM, D3DCOLOR's byte order; tu tv for both texture
         * attributes. */
        elements[1].format = V9X_HSW_FMT_R32G32B32A32_FLOAT;
        elements[1].component[2] = V9X_HSW_VFCOMP_STORE_SRC;
        elements[1].component[3] = V9X_HSW_VFCOMP_STORE_SRC;
        elements[2].format = V9X_HSW_FMT_B8G8R8A8_UNORM;
        elements[2].offset = 16u;
        elements[3].format = V9X_HSW_FMT_B8G8R8A8_UNORM;
        elements[3].offset = 20u;
        for (index = 4ul; index < 6ul; ++index) {
            elements[index].format = V9X_HSW_FMT_R32G32_FLOAT;
            elements[index].offset = 24u;
            elements[index].component[2] = V9X_HSW_VFCOMP_STORE_0;
            elements[index].component[3] = V9X_HSW_VFCOMP_STORE_1_FP;
        }
        /* Two units: tu1 tv1 follow the TL vertex. */
        if (draw->tl_uv1) {
            elements[5].offset = V9X_HSW_TL_VERTEX_BYTES;
        }
        /* Or the draw's own vertices, as they lie. */
        if (vs == 0 && v9x_hsw_fvf_next != 0) {
            stride = v9x_hsw_fvf_next->stride;
            v9x_hsw_fvf_elements(v9x_hsw_fvf_next, elements);
        }
        if (vs != 0) {
            v9x_hsw_vs_elements(draw, elements);
            count = (v9x_u32)V9X_HSW_VS_INPUTS +
                    (vs->normals != 0ul ? 1ul : 0ul);
            if (v9x_hsw_fvf_next != 0 && v9x_hsw_fvf_next->elements != 0 &&
                v9x_hsw_fvf_next->element_count != 0u &&
                v9x_hsw_fvf_next->element_count <= 16u) {
                stride = v9x_hsw_fvf_next->stride;
                count = v9x_hsw_fvf_next->element_count;
                for (index = 0ul; index < count; ++index) {
                    elements[index] = v9x_hsw_fvf_next->elements[index];
                }
            } else if (v9x_hsw_fvf_next != 0 && v9x_hsw_fvf_next->object) {
                stride = v9x_hsw_fvf_next->stride;
                count = v9x_hsw_fvf_vs_elements(v9x_hsw_fvf_next, elements);
            }
        }
    } else if (wide) {
        /* sx sy sz rhw, w carrying rhw as the TL form's does, then six
         * (eleven for the DirectX 9 form) four-float attributes. */
        elements[1].format = V9X_HSW_FMT_R32G32B32A32_FLOAT;
        elements[1].component[2] = V9X_HSW_VFCOMP_STORE_SRC;
        elements[1].component[3] = V9X_HSW_VFCOMP_STORE_SRC;
        for (index = 2ul; index < count; ++index) {
            elements[index].offset = (v9x_u16)(16u + 16u * (index - 2ul));
        }
    } else if (count == 6ul) {
        elements[3].offset = 24u;
        for (index = 4ul; index < 6ul; ++index) {
            elements[index].format = V9X_HSW_FMT_R32G32_FLOAT;
            elements[index].offset = (v9x_u16)(40u + 8u * (index - 4ul));
            elements[index].component[2] = V9X_HSW_VFCOMP_STORE_0;
            elements[index].component[3] = V9X_HSW_VFCOMP_STORE_1_FP;
        }
    }
    /* The wide form through a wide vertex kernel: the draw's own
     * object-space vertices in (v9x_intel_hsw_draw_workload_vs_ps). */
    if (vs != 0 && wide && v9x_hsw_fvf_next != 0 &&
        v9x_hsw_fvf_next->object && v9x_hsw_fvf_next->wide) {
        stride = v9x_hsw_fvf_next->stride;
        if (v9x_hsw_fvf_next->elements != 0 &&
            v9x_hsw_fvf_next->element_count != 0u &&
            v9x_hsw_fvf_next->element_count <= 16u) {
            /* A vertex shader's own inputs (2026-12-19). */
            count = v9x_hsw_fvf_next->element_count;
            for (index = 0ul; index < count; ++index) {
                elements[index] = v9x_hsw_fvf_next->elements[index];
            }
        } else {
            count = v9x_hsw_fvf_vs_elements(v9x_hsw_fvf_next, elements);
        }
    }

    if (draw->depth_buffer != 0ul && draw->depth_clear != 0ul) {
        /* The clear, then the scene under the depth test; a pointer change
         * between primitives needs no flush. */
        v9x_intel_hsw_vertex_buffer(
            batch, 0u, stride, draw->vertices,
            draw->vertices +
                (V9X_HSW_DEPTH_CLEAR_VERTICES + V9X_HSW_DEPTH_SCENE_VERTICES) *
                    stride - 1ul);
        v9x_intel_hsw_vertex_elements(batch, elements, (v9x_u8)count);
        v9x_intel_hsw_3dprimitive(batch, V9X_HSW_PRIM_TRILIST,
                                  V9X_HSW_DEPTH_CLEAR_VERTICES, 0ul);
        v9x_hsw_depth_state_last = 0xfffffffful;  /* unknown: stall */
        v9x_intel_hsw_state_pointer(batch, V9X_HSW_CMD_DEPTH_STENCIL_PTRS,
                                    draw->depth_test | V9X_HSW_POINTER_MBO);
        return v9x_intel_hsw_3dprimitive(batch, V9X_HSW_PRIM_TRILIST,
                                         V9X_HSW_DEPTH_SCENE_VERTICES,
                                         V9X_HSW_DEPTH_CLEAR_VERTICES);
    }
    vertices = draw->vertex_count != 0ul ? draw->vertex_count : 3ul;
    v9x_intel_hsw_vertex_buffer(batch, 0u, stride, draw->vertices,
                                draw->vertices + vertices * stride - 1ul);
    if (vs != 0 && vs->normals != 0ul) {
        v9x_intel_hsw_vertex_buffer(batch, 1u, V9X_HSW_VS_NORMAL_BYTES,
                                    vs->normals,
                                    vs->normals +
                                        vertices * V9X_HSW_VS_NORMAL_BYTES -
                                        1ul);
    } else if (vs != 0 && v9x_hsw_fvf_next != 0 &&
               v9x_hsw_fvf_next->elements != 0 &&
               v9x_hsw_fvf_next->stream1 != 0ul) {
        /* A vertex shader's second stream (2026-12-20). */
        v9x_intel_hsw_vertex_buffer(
            batch, 1u, v9x_hsw_fvf_next->stream1_pitch,
            v9x_hsw_fvf_next->stream1,
            v9x_hsw_fvf_next->stream1 +
                vertices * (v9x_u32)v9x_hsw_fvf_next->stream1_pitch - 1ul);
    }
    v9x_intel_hsw_vertex_elements(batch, elements, (v9x_u8)count);
    if (draw->indices != 0ul) {
        v9x_u32 last = draw->index_count;

        /* Every segment's indices are in the same buffer (step 3b). */
        if (vs != 0) {
            for (index = 0ul; index < (v9x_u32)vs->segment_count; ++index) {
                v9x_u32 end = vs->segments[index].first_index +
                              vs->segments[index].index_count;

                if (end > last) {
                    last = end;
                }
            }
        }
        /* The index buffer to the end of the cache line holding its last
         * index, which the caller has zeroed (Vol 2b's Haswell note). */
        v9x_intel_hsw_index_buffer(
            batch, draw->indices,
            ((draw->indices + last * 2ul + 0x3ful) & ~(v9x_u32)0x3ful) -
                1ul);
        v9x_intel_hsw_3dprimitive_indexed(
            batch,
            vs != 0 && v9x_hsw_fvf_next != 0 && v9x_hsw_fvf_next->points
                ? V9X_HSW_PRIM_POINTLIST
                : draw->strip == 2u ? V9X_HSW_PRIM_LINELIST
                : draw->strip ? V9X_HSW_PRIM_TRISTRIP : V9X_HSW_PRIM_TRILIST,
            draw->index_count, 0ul);
        if (v9x_hsw_draw_twice && vs == 0) {
            /* Measuring (V9X_HSW_DRAW_TWICE): the same primitive again. */
            v9x_intel_hsw_3dprimitive_indexed(
                batch,
                draw->strip ? V9X_HSW_PRIM_TRISTRIP : V9X_HSW_PRIM_TRILIST,
                draw->index_count, 0ul);
        }
        if (vs != 0) {
            v9x_hsw_vs_segments(batch, draw, vs);
        }
        return batch->overflow != 0u ? V9X_STATUS_INSUFFICIENT_MEMORY
                                     : V9X_STATUS_OK;
    }
    if (v9x_hsw_draw_twice && vs == 0) {
        v9x_intel_hsw_3dprimitive(batch, V9X_HSW_PRIM_TRILIST, vertices, 0ul);
    }
    return v9x_intel_hsw_3dprimitive(batch, V9X_HSW_PRIM_TRILIST, vertices,
                                     0ul);
}

/* A wide9 draw from the application's vertices (ps->fetch): its own
 * elements, stride and topology in place of v9x_hsw_draw_vertices'. */
static void v9x_hsw_fetch_vertices(struct v9x_hsw_batch *batch,
                                   const struct v9x_hsw_draw *draw,
                                   const struct v9x_hsw_fetch *fetch)
{
    v9x_intel_hsw_vertex_buffer(
        batch, 0u, fetch->stride, draw->vertices,
        draw->vertices + draw->vertex_count * (v9x_u32)fetch->stride - 1ul);
    v9x_intel_hsw_vertex_elements(
        batch, fetch->elements,
        (v9x_u8)(sizeof(fetch->elements) / sizeof(fetch->elements[0])));
    if (draw->indices == 0ul) {
        v9x_intel_hsw_3dprimitive(batch, fetch->topology, draw->vertex_count,
                                  0ul);
        return;
    }
    /* To the end of the last index's cache line, as v9x_hsw_draw_vertices'
     * index buffer. */
    v9x_intel_hsw_index_buffer(
        batch, draw->indices,
        ((draw->indices + draw->index_count * 2ul + 0x3ful) &
         ~(v9x_u32)0x3ful) - 1ul);
    v9x_intel_hsw_3dprimitive_indexed(batch, fetch->topology,
                                      draw->index_count, 0ul);
}

/* Ivy Bridge's two workaround PIPE_CONTROLs (intel_hsw_3d.h): crocus's
 * gen7_emit_cs_stall_flush and gen7_emit_vs_workaround_flush, both writing
 * 0 to the workaround dword. */
static void v9x_hsw_ivb_cs_stall_flush(struct v9x_hsw_batch *batch)
{
    v9x_intel_hsw_pipe_control(batch, V9X_HSW_PC_CS_STALL |
                               V9X_HSW_PC_WRITE_IMMEDIATE | V9X_HSW_PC_GGTT,
                               v9x_hsw_3d_wa_address, 0ul);
}

static void v9x_hsw_ivb_vs_flush(struct v9x_hsw_batch *batch)
{
    v9x_intel_hsw_pipe_control(batch, V9X_HSW_PC_DEPTH_STALL |
                               V9X_HSW_PC_WRITE_IMMEDIATE | V9X_HSW_PC_GGTT,
                               v9x_hsw_3d_wa_address, 0ul);
}

/* V9X_HSW_OMIT_*: measurement only, zero unless the HAL was handed a mask
 * (intel_hsw_3d.h). */
static v9x_u32 v9x_hsw_omit;

void v9x_intel_hsw_set_omit(v9x_u32 omit)
{
    v9x_hsw_omit = omit;
    v9x_hsw_mocs_depth = ((omit & V9X_HSW_MOCS_DEPTH_L3) != 0ul ? 1ul : 0ul) |
                         ((omit & V9X_HSW_MOCS_DEPTH_LLC) != 0ul ? 4ul : 0ul);
    v9x_hsw_mocs_tex = ((omit & V9X_HSW_MOCS_TEX_L3) != 0ul ? 1ul : 0ul) |
                       ((omit & V9X_HSW_MOCS_TEX_LLC) != 0ul ? 4ul : 0ul);
    v9x_hsw_mocs_vb = ((omit & V9X_HSW_MOCS_VB_L3) != 0ul ? 1ul : 0ul) |
                      ((omit & V9X_HSW_MOCS_VB_LLC) != 0ul ? 4ul : 0ul);
    v9x_hsw_mocs_state = ((omit & V9X_HSW_MOCS_STATE_L3) != 0ul ? 1ul : 0ul) |
                         ((omit & V9X_HSW_MOCS_STATE_LLC) != 0ul ? 4ul : 0ul);
    v9x_hsw_mocs_rt = ((omit & V9X_HSW_MOCS_RT_L3) != 0ul ? 1ul : 0ul) |
                      ((omit & V9X_HSW_MOCS_RT_LLC) != 0ul ? 4ul : 0ul);
    v9x_hsw_ps_threads_204 = (omit & V9X_HSW_PS_THREADS_204) != 0ul;
    v9x_hsw_urb_entries = (omit & V9X_HSW_URB_512) != 0ul ? 512u :
                          (omit & V9X_HSW_URB_256) != 0ul ? 256u : 0u;
    v9x_hsw_rt_tile_x = (omit & V9X_HSW_RT_TILE_X) != 0ul;
    v9x_hsw_draw_twice = (omit & V9X_HSW_DRAW_TWICE) != 0ul;
    v9x_hsw_tex_tile_y = (omit & V9X_HSW_TEX_TILE_Y) != 0ul;
    v9x_hsw_ps16 = (omit & V9X_HSW_PS_SIMD16) != 0ul && !v9x_hsw_3d_is_ivb();
    v9x_intel_hsw_ps_set_simd16(v9x_hsw_ps16);
}

void v9x_intel_hsw_surface_rt_mocs(v9x_u32 out[8])
{
    if (out != 0) {
        out[5] = (out[5] & ~((v9x_u32)0xful << 16)) | (v9x_hsw_mocs_rt << 16);
        out[0] &= ~(v9x_u32)0x00006000ul;
        /* Measuring only (V9X_HSW_RT_TILE_X): the target described as X
         * tiled, where its pitch and base allow, though its memory is laid
         * out linearly - the picture is scrambled, the GPU's cost is the
         * tiled target's. DW0 Tiled Surface 14, Tile Walk 13 (0 = X). */
        if (v9x_hsw_rt_tile_x && (out[3] & 0x1fful) == 0x1fful &&
            (out[1] & 0xffful) == 0ul) {
            out[0] |= (v9x_u32)0x4000ul;
        }
    }
}

/* The push-constant and URB allocations every batch makes, vue_rows the VS
 * entry's 512-bit rows less one (V9X_HSW_OMIT_ALLOC leaves them out). */
static void v9x_hsw_allocate(struct v9x_hsw_batch *batch, v9x_u16 vue_rows)
{
    v9x_intel_hsw_push_constant_alloc(batch,
                                      V9X_HSW_CMD_PUSH_CONSTANT_ALLOC_VS, 0u,
                                      V9X_HSW_INIT_PUSH_KB);
    v9x_intel_hsw_push_constant_alloc(batch,
                                      V9X_HSW_CMD_PUSH_CONSTANT_ALLOC_HS,
                                      V9X_HSW_INIT_PUSH_KB, 0u);
    v9x_intel_hsw_push_constant_alloc(batch,
                                      V9X_HSW_CMD_PUSH_CONSTANT_ALLOC_DS,
                                      V9X_HSW_INIT_PUSH_KB, 0u);
    v9x_intel_hsw_push_constant_alloc(batch,
                                      V9X_HSW_CMD_PUSH_CONSTANT_ALLOC_GS,
                                      V9X_HSW_INIT_PUSH_KB, 0u);
    v9x_intel_hsw_push_constant_alloc(batch,
                                      V9X_HSW_CMD_PUSH_CONSTANT_ALLOC_PS,
                                      V9X_HSW_INIT_PUSH_KB,
                                      V9X_HSW_INIT_PUSH_KB);
    if (v9x_hsw_3d_is_ivb()) {
        /* IVB PRM 3DSTATE_PUSH_CONSTANT_ALLOC_PS (crocus): "A PIPE_CONTROL
         * command with the CS Stall bit set must be programmed in the ring
         * after this instruction"; then the VS workaround before URB_VS. */
        v9x_hsw_ivb_cs_stall_flush(batch);
        v9x_hsw_ivb_vs_flush(batch);
    }
    {
        v9x_u16 entries = V9X_HSW_INIT_VS_ENTRIES;
        /* 64 entries of up to two rows fill one 8 KB unit; the DirectX 9
         * wide vertex's four rows (vue_rows 3) fill two, so HS, DS and GS
         * start a unit later. */
        v9x_u8 next = (v9x_u8)(V9X_HSW_INIT_URB_NEXT +
                               (vue_rows > 1u ? 1u : 0u));

        if (v9x_hsw_urb_entries != 0u) {
            /* Measuring (V9X_HSW_URB_*): more VS entries, each of
             * vue_rows + 1 64-byte rows, in whole 8 KB units. */
            entries = v9x_hsw_urb_entries;
            next = (v9x_u8)(V9X_HSW_INIT_URB_START +
                            ((v9x_u32)entries * 64ul *
                                 ((v9x_u32)vue_rows + 1ul) +
                             8191ul) / 8192ul);
        }
        v9x_intel_hsw_urb(batch, V9X_HSW_CMD_URB_VS, V9X_HSW_INIT_URB_START,
                          vue_rows, entries);

        v9x_intel_hsw_urb(batch, V9X_HSW_CMD_URB_HS, next, 0u, 0u);
        v9x_intel_hsw_urb(batch, V9X_HSW_CMD_URB_DS, next, 0u, 0u);
        v9x_intel_hsw_urb(batch, V9X_HSW_CMD_URB_GS, next, 0u, 0u);
    }
}

/*
 * The init batch (draw == 0) and the draw batch share one sequence; the
 * draw replaces the zeroed CLIP-PS block with real state, the drawing
 * rectangle and binding table with the target's, and adds the vertices
 * and the primitive before the end.
 */
static v9x_status v9x_hsw_constant(struct v9x_hsw_batch *batch,
                                   v9x_u16 command, v9x_u8 grfs,
                                   v9x_u32 address);

static v9x_status v9x_hsw_workload(struct v9x_hsw_batch *batch,
                                   v9x_u32 state_base, v9x_u32 state_bytes,
                                   const struct v9x_hsw_draw *draw,
                                   const struct v9x_hsw_vs_draw *vs,
                                   const struct v9x_hsw_ps11_draw *ps,
                                   v9x_u32 done_address, v9x_u32 done_value)
{
    static const v9x_u16 disabled[6] = {
        V9X_HSW_CMD_VS, V9X_HSW_CMD_HS, V9X_HSW_CMD_TE,
        V9X_HSW_CMD_DS, V9X_HSW_CMD_GS, V9X_HSW_CMD_STREAMOUT
    };
    static const v9x_u16 zeroed[8] = {
        V9X_HSW_CMD_CLIP, V9X_HSW_CMD_SF, V9X_HSW_CMD_SBE, V9X_HSW_CMD_WM,
        V9X_HSW_CMD_PS, V9X_HSW_CMD_MULTISAMPLE, V9X_HSW_CMD_CONSTANT_PS,
        V9X_HSW_CMD_COUNT
    };
    v9x_u32 depth[6];
    v9x_u32 bound;
    v9x_u32 mask;
    v9x_u32 index;
    v9x_u32 blend;
    v9x_u32 cc;
    v9x_u32 sampler;
    v9x_u16 vue_rows;
    v9x_u8 depth_format;
    v9x_u8 ucp;
    int shade;
    v9x_u32 omit;
    v9x_u32 invalidate;
    v9x_status status;

    if (batch == 0 || (state_base & V9X_HSW_PAGE_MASK) != 0ul ||
        (state_bytes & V9X_HSW_PAGE_MASK) != 0ul ||
        state_bytes < V9X_HSW_INIT_STATE_BYTES ||
        (done_address & 7ul) != 0ul) {
        return V9X_STATUS_INVALID_ARGUMENT;
    }
    bound = state_base + state_bytes;
    status = V9X_STATUS_OK;
    /* A zero offset in the draw means the init state's. E's four
     * attributes make a 24-dword VUE, two 512-bit rows (field 1); D's
     * 12 dwords fit one (field 0). */
    shade = draw != 0 && draw->attributes == V9X_HSW_SHADE_ATTRIBUTES;
    blend = draw != 0 && draw->depth_only ? V9X_HSW_SHADE_BLEND_NO_COLOUR :
            draw != 0 && draw->blend != 0ul ? draw->blend :
                                              V9X_HSW_INIT_BLEND;
    cc = draw != 0 && draw->cc != 0ul ? draw->cc : V9X_HSW_INIT_CC;
    sampler = draw != 0 && draw->sampler != 0ul ? draw->sampler :
                                                  V9X_HSW_INIT_SAMPLER;
    /* The wide vertex's eight slots are 32 dwords: two rows as well. */
    vue_rows = ps != 0 && ps->wide9 ? 3u : (shade || ps != 0 ? 1u : 0u);
    /* With the vertex stage on, four rows (2026-12-19): a vertex
     * shader's sixteen inputs fit, so its draws join any shared batch
     * (as the DirectX 9 wide vertex's entries, measured on the 4570). */
    if (vs != 0) {
        vue_rows = 3u;
    }
    /* A vertex shader's user clip distances (v9x_hsw_fvf.clip). */
    ucp = vs != 0 && v9x_hsw_fvf_next != 0 &&
                  v9x_hsw_fvf_next->elements != 0 &&
                  v9x_hsw_fvf_next->element_count != 0u
              ? v9x_hsw_fvf_next->clip : (v9x_u8)0u;
    depth_format = draw != 0 && draw->depth_format != 0u ?
                       draw->depth_format : V9X_HSW_DEPTH_D32_FLOAT;

    v9x_intel_hsw_pipeline_select_3d(batch);
    if (v9x_hsw_3d_is_ivb()) {
        /* IVB PRM PIPELINE_SELECT, as i965 quotes it: "a pipe_control with
         * a CS stall and a post sync operation and then a dummy DRAW ...
         * after any PIPELINE_SELECT that is enabling 3D mode". */
        v9x_hsw_ivb_cs_stall_flush(batch);
        v9x_intel_hsw_3dprimitive(batch, V9X_HSW_PRIM_POINTLIST, 0ul, 0ul);
        /* Ivy Bridge pushes constants only from buffer 0 (Mesa's gen7
         * paths use no other), whose pointer is relative to the dynamic
         * state base unless INSTPM's Constant Buffer Address Offset
         * Disable is set: set it, so the pointer is the GGTT address the
         * callers give (v9x_hsw_constant). */
        v9x_intel_hsw_mi_load_register_imm(batch, V9X_HSW_INSTPM,
                                           V9X_HSW_INSTPM_CB_ABSOLUTE |
                                               (V9X_HSW_INSTPM_CB_ABSOLUTE
                                                << 16));
    }
    omit = draw != 0 ? v9x_hsw_omit : 0ul;
    if ((omit & V9X_HSW_OMIT_LEAD) == 0ul) {
        v9x_intel_hsw_pipe_control(batch, V9X_HSW_PC_CS_STALL |
                                   V9X_HSW_PC_STALL_AT_SCOREBOARD, 0ul, 0ul);
    }
    v9x_intel_hsw_state_base_address(batch, state_base, state_base,
                                     state_base, 0ul, state_base,
                                     V9X_HSW_NO_BOUND, bound,
                                     V9X_HSW_NO_BOUND, bound);
    /* The VF cache too: without it the 4570 fetched the previous run's
     * vertices from the same address (Phase F1a, docs\decisions\
     * 2026-10-17-haswell-phase-f1a-filter-wrap-blend.md). */
    invalidate = V9X_HSW_PC_CS_STALL | V9X_HSW_PC_STALL_AT_SCOREBOARD |
                 V9X_HSW_PC_STATE_CACHE_INVALIDATE |
                 V9X_HSW_PC_CONST_CACHE_INVALIDATE |
                 V9X_HSW_PC_VF_CACHE_INVALIDATE;
    if ((omit & V9X_HSW_OMIT_TEXTURE) == 0ul) {
        invalidate |= V9X_HSW_PC_TEXTURE_CACHE_INVALIDATE;
    }
    if ((omit & V9X_HSW_OMIT_ICACHE) == 0ul) {
        invalidate |= V9X_HSW_PC_INSTRUCTION_CACHE_INVALIDATE;
    }
    v9x_intel_hsw_pipe_control(batch, invalidate, 0ul, 0ul);

    if ((omit & V9X_HSW_OMIT_ALLOC) == 0ul) {
        v9x_hsw_allocate(batch, vue_rows);
    }

    /* IVB: the VS workaround before 3DSTATE_VS too (crocus). */
    if (v9x_hsw_3d_is_ivb()) {
        v9x_hsw_ivb_vs_flush(batch);
    }
    for (index = 0ul; index < 6ul; ++index) {
        if (vs != 0 && disabled[index] == V9X_HSW_CMD_VS) {
            /* Step 3: the stage on, then its push constants, which must
             * follow the VS allocation above and be preceded by the dummy
             * primitive (v9x_intel_hsw_constant_vs). */
            v9x_hsw_vs_bindings(batch, vs);
            v9x_intel_hsw_vs(batch, vs->kernel, v9x_hsw_vs_read_length());
            v9x_intel_hsw_constant_vs(batch, vs->constant_grfs,
                                      vs->constants);
            continue;
        }
        v9x_intel_hsw_stage_disabled(batch, disabled[index]);
    }
    if (draw == 0) {
        for (index = 0ul; zeroed[index] != V9X_HSW_CMD_COUNT; ++index) {
            v9x_hsw_emit_zero(batch, zeroed[index]);
        }
    } else {
        /* CLIP stays zero: clipping off, so the triangle passes through.
         * The attributes follow the VUE's header and position: read
         * offset 1, in 256-bit units, two attributes per unit. Setup data
         * follows r0, r1 and the SIMD8 barycentrics r2-r3. */
        if (vs != 0) {
            /* Clip-space vertices: the clipper clips, SF transforms;
             * against a vertex shader's user clip distances too. */
            v9x_intel_hsw_clip_vertex_ucp(batch, vs->provoking, ucp);
            v9x_intel_hsw_sf_vertex(
                batch, draw->depth_buffer != 0ul ? depth_format : (v9x_u8)0u,
                draw->cull, vs->provoking, draw->depth_offset_constant,
                draw->depth_offset_scale);
        } else {
            if (draw->tl_vertices || ps != 0) {
                v9x_intel_hsw_clip_screen(batch);
            } else {
                v9x_hsw_emit_zero(batch, V9X_HSW_CMD_CLIP);
            }
            v9x_intel_hsw_sf_screen_cull(
                batch, draw->depth_buffer != 0ul ? depth_format : (v9x_u8)0u,
                draw->cull, draw->depth_offset_constant,
                draw->depth_offset_scale);
        }
        if (vs != 0 && v9x_hsw_fvf_next != 0 && v9x_hsw_fvf_next->points) {
            /* A point list through the vertex stage: its sprite's
             * attributes replaced by the point's coordinates. */
            v9x_hsw_sbe_sprite(batch,
                               ps != 0 ? V9X_HSW_WIDE_ATTRIBUTES
                                       : V9X_HSW_SHADE_ATTRIBUTES,
                               ps != 0 ? 3u : 2u,
                               ps == 0 ? (v9x_u32)draw->flat : 0ul,
                               v9x_hsw_fvf_next->sprite);
        } else if (ps != 0) {
            /* Six attributes, three 256-bit units after the header and
             * position (and the clip distances' unit). */
            if (ps->wide9) {
                /* Eleven attributes, six 256-bit units, after the clip
                 * distances' unit when there are some. */
                v9x_intel_hsw_sbe(batch, V9X_HSW_WIDE9_ATTRIBUTES,
                                  ucp != 0u ? 2u : 1u, 6u);
            } else {
                v9x_intel_hsw_sbe(batch, V9X_HSW_WIDE_ATTRIBUTES,
                                  ucp != 0u ? 2u : 1u, 3u);
            }
        } else if (shade) {
            /* Flat: diffuse and specular are attributes 0 and 1, after the
             * clip distances' unit where there is one. */
            v9x_intel_hsw_sbe_constant(batch, V9X_HSW_SHADE_ATTRIBUTES,
                                       ucp != 0u ? 2u : 1u, 2u,
                                       (v9x_u32)draw->flat);
        } else {
            v9x_intel_hsw_sbe(batch, 1u, 1u, 1u);
        }
        /* A depth-only draw still dispatches the shader; its colour
         * writes are masked by the blend state below. A zero WM and PS,
         * with or without SBE's attribute, never retired on the 4570
         * (Phase F2b, runs 1 and 2). */
        /* Kill Pixel for a kernel's discard and for the blend state's
         * alpha test alike (struct v9x_hsw_draw, alpha_test). */
        if (ps != 0) {
            v9x_hsw_wm(batch, V9X_HSW_BARY_PERSPECTIVE_PIXEL,
                       v9x_hsw_wm_kill(draw, ps->kill) |
                       (ps->depth ? V9X_HSW_WM_COMPUTED_DEPTH : 0ul));
            /* The sampler count field is in groups of four. */
            v9x_hsw_ps_simd8(batch, draw->kernel, (v9x_u8)(1u + ps->stages),
                             (v9x_u8)((ps->stages + 3u) / 4u), 1u,
                             V9X_HSW_DRAW_SETUP_GRF,
                             V9X_HSW_PS_PUSH_CONSTANTS);
        } else {
            v9x_hsw_wm(batch, V9X_HSW_BARY_PERSPECTIVE_PIXEL,
                       v9x_hsw_wm_kill(draw, 0));
            v9x_intel_hsw_ps_simd8(batch, draw->kernel,
                                   shade ? V9X_HSW_SHADE_BINDING_ENTRIES : 1u,
                                   shade ? 1u : 0u, 1u,
                                   V9X_HSW_DRAW_SETUP_GRF);
        }
        v9x_hsw_emit_zero(batch, V9X_HSW_CMD_MULTISAMPLE);
        if (ps != 0) {
            /* After the PS allocation, behind the dummy primitive, as the
             * VS's are (v9x_intel_hsw_constant_vs). */
            v9x_hsw_constant(batch, V9X_HSW_CMD_CONSTANT_PS,
                             ps->constant_grfs, ps->constants);
        } else {
            v9x_hsw_emit_zero(batch, V9X_HSW_CMD_CONSTANT_PS);
        }
    }

    /* A NULL depth buffer: SURFTYPE_NULL 31:29, D32_FLOAT 20:18. */
    for (index = 0ul; index < 6ul; ++index) {
        depth[index] = 0ul;
    }
    depth[0] = ((v9x_u32)V9X_HSW_SURFTYPE_NULL << 29) |
               (V9X_HSW_DEPTH_FORMAT_D32_FLOAT << 18);
    if (draw != 0 && draw->depth_buffer != 0ul) {
        /* Vol 2b: before changing depth buffer state, a depth stall, a
         * depth cache flush, another depth stall. Then a 2D D32_FLOAT or
         * D16_UNORM buffer with depth write (DW1 31:29, 28, 20:18, pitch -
         * 1 17:0),
         * its base, height - 1 31:18 and width - 1 17:4; then HiZ,
         * stencil and clear parameters, all off. */
        if ((omit & V9X_HSW_OMIT_DEPTH) == 0ul) {
            v9x_intel_hsw_pipe_control(batch, V9X_HSW_PC_DEPTH_STALL, 0ul,
                                       0ul);
            v9x_intel_hsw_pipe_control(batch, V9X_HSW_PC_DEPTH_CACHE_FLUSH,
                                       0ul, 0ul);
            v9x_intel_hsw_pipe_control(batch, V9X_HSW_PC_DEPTH_STALL, 0ul,
                                       0ul);
        }
        depth[0] = ((v9x_u32)V9X_HSW_SURFTYPE_2D << 29) |
                   V9X_HSW_DEPTH_WRITE_ENABLE |
                   ((v9x_u32)depth_format << 18) |
                   (draw->depth_pitch != 0ul ? draw->depth_pitch - 1ul :
                                               (v9x_u32)draw->width * 4ul -
                                                   1ul);
        depth[1] = draw->depth_buffer;
        /* DW4 3:0 Depth Buffer Object Control State (0 unless measuring). */
        depth[3] = v9x_hsw_mocs_depth;
        depth[2] = ((v9x_u32)(draw->height - 1u) << 18) |
                   ((v9x_u32)(draw->width - 1u) << 4);
        if (draw->stencil_buffer != 0ul && draw->stencil_write != 0u) {
            depth[0] |= V9X_HSW_DEPTH_STENCIL_WRITE_ENABLE;
        }
    }
    v9x_intel_hsw_3d_emit(batch, V9X_HSW_CMD_DEPTH_BUFFER, depth, 6ul);
    if (draw != 0 && draw->depth_buffer != 0ul) {
        v9x_hsw_emit_zero(batch, V9X_HSW_CMD_HIER_DEPTH_BUFFER);
        if (draw->stencil_buffer != 0ul) {
            /* H5f4: Haswell's enable 31, the pitch at twice the plane's
             * less one (W tiles hold two rows interleaved, as Mesa's Gen7
             * code notes from the BSpec), the address. Ivy Bridge has no
             * enable bit: the depth buffer's stencil write enable and
             * the stencil test are all it reads (Mesa's gen7 path). */
            v9x_u32 stencil[2];

            stencil[0] = (v9x_hsw_3d_is_ivb() ? 0ul
                                              : V9X_HSW_STENCIL_BUFFER_ENABLE) |
                         (2ul * draw->stencil_pitch - 1ul);
            stencil[1] = draw->stencil_buffer;
            v9x_intel_hsw_3d_emit(batch, V9X_HSW_CMD_STENCIL_BUFFER, stencil,
                                  2ul);
        } else {
            v9x_hsw_emit_zero(batch, V9X_HSW_CMD_STENCIL_BUFFER);
        }
        v9x_hsw_emit_zero(batch, V9X_HSW_CMD_CLEAR_PARAMS);
    }
    mask = 1ul;
    v9x_intel_hsw_3d_emit(batch, V9X_HSW_CMD_SAMPLE_MASK, &mask, 1ul);
    if (draw == 0) {
        v9x_intel_hsw_drawing_rectangle(batch, 0u, 0u,
                                        (v9x_u16)(V9X_HSW_INIT_WIDTH - 1u),
                                        (v9x_u16)(V9X_HSW_INIT_HEIGHT - 1u));
    } else if (draw->scissor) {
        /* Render interface step 2: the drawing rectangle clips every pixel
         * (Vol 2b), so the scissor is this rectangle, with the origin 0. */
        v9x_intel_hsw_drawing_rectangle(batch, draw->scissor_x0,
                                        draw->scissor_y0, draw->scissor_x1,
                                        draw->scissor_y1);
    } else {
        v9x_intel_hsw_drawing_rectangle(batch, 0u, 0u,
                                        (v9x_u16)(draw->width - 1u),
                                        (v9x_u16)(draw->height - 1u));
    }

    v9x_intel_hsw_state_pointer(batch, V9X_HSW_CMD_VIEWPORT_PTRS_CC,
                                vs != 0 ? vs->cc_viewport :
                                          V9X_HSW_INIT_CC_VIEWPORT);
    v9x_intel_hsw_state_pointer(batch, V9X_HSW_CMD_VIEWPORT_PTRS_SF_CLIP,
                                vs != 0 ? vs->sf_clip_viewport :
                                          V9X_HSW_INIT_SF_CLIP_VIEWPORT);
    v9x_intel_hsw_state_pointer(batch, V9X_HSW_CMD_SCISSOR_PTRS,
                                V9X_HSW_INIT_SCISSOR);
    /* Bit 0 of these three is printed "MB0" in Vol 2b; Mesa writes 1. */
    v9x_intel_hsw_state_pointer(batch, V9X_HSW_CMD_BLEND_PTRS,
                                blend | V9X_HSW_POINTER_MBO);
    v9x_hsw_depth_state_last = draw != 0 && draw->depth_buffer != 0ul ?
                                   (draw->depth_clear != 0ul ?
                                        0xfffffffful : draw->depth_key) :
                                   0ul;
    v9x_intel_hsw_state_pointer(batch, V9X_HSW_CMD_DEPTH_STENCIL_PTRS,
                                (draw != 0 && draw->depth_buffer != 0ul ?
                                     (draw->depth_clear != 0ul ?
                                          draw->depth_clear :
                                          draw->depth_test) :
                                     V9X_HSW_INIT_DEPTH_STENCIL) |
                                    V9X_HSW_POINTER_MBO);
    v9x_intel_hsw_state_pointer(batch, V9X_HSW_CMD_CC_PTRS,
                                cc | V9X_HSW_POINTER_MBO);
    v9x_intel_hsw_state_pointer(batch, V9X_HSW_CMD_BINDING_TABLE_PTRS_PS,
                                draw == 0 ? V9X_HSW_INIT_BINDING_TABLE :
                                            draw->binding_table);
    v9x_intel_hsw_state_pointer(batch, V9X_HSW_CMD_SAMPLER_PTRS_PS,
                                sampler);
    if (draw != 0) {
        if (ps != 0 && ps->fetch != 0) {
            v9x_hsw_fetch_vertices(batch, draw, ps->fetch);
        } else {
            v9x_hsw_draw_vertices(batch, draw, vs);
        }
    }
    /* A batch left open for more draws (v9x_intel_hsw_draw_workload_open)
     * ends later, in v9x_intel_hsw_draw_close. */
    if (v9x_hsw_leave_open && draw != 0) {
        return batch->overflow != 0u ? V9X_STATUS_INSUFFICIENT_MEMORY
                                     : V9X_STATUS_OK;
    }

    /* Vol 2b's MI_BATCH_BUFFER_START note ends a 3D batch with the CC
     * pointers, then an RT-flush CS-stall PIPE_CONTROL. A draw batch sends
     * only that pair; the init batch keeps the RT flush before it that
     * Phase C ran. Leaving that first flush out of draw batches made DB3D's
     * small batches 4-5% cheaper on the 4570 with every check passing
     * (docs\decisions\2026-10-28-haswell-flush-variants.md). */
    if (draw == 0) {
        v9x_intel_hsw_pipe_control(batch, V9X_HSW_PC_RT_CACHE_FLUSH |
                                   V9X_HSW_PC_CS_STALL, 0ul, 0ul);
    }
    if ((omit & V9X_HSW_OMIT_RT2) == 0ul) {
        v9x_intel_hsw_state_pointer(batch, V9X_HSW_CMD_CC_PTRS,
                                    cc | V9X_HSW_POINTER_MBO);
        v9x_intel_hsw_pipe_control(batch, V9X_HSW_PC_RT_CACHE_FLUSH |
                                   V9X_HSW_PC_CS_STALL, 0ul, 0ul);
    }

    v9x_intel_hsw_pipe_control(batch, V9X_HSW_PC_CS_STALL |
                               V9X_HSW_PC_STALL_AT_SCOREBOARD, 0ul, 0ul);
    v9x_intel_hsw_pipe_control(batch, V9X_HSW_PC_CS_STALL |
                               V9X_HSW_PC_WRITE_IMMEDIATE | V9X_HSW_PC_GGTT,
                               done_address, done_value);
    v9x_intel_hsw_mi_batch_buffer_end(batch);
    if ((batch->used & 1ul) != 0ul) {
        v9x_intel_hsw_mi_noop(batch);
    }

    /* Each builder above refuses only on overflow with these arguments,
     * and overflow is sticky, so one test covers them all. */
    if (batch->overflow != 0u) {
        status = V9X_STATUS_INSUFFICIENT_MEMORY;
    }
    return status;
}

/*
 * A batch that several draws share (2026-12-17). The first draw is the
 * whole draw workload without its end; each further draw sends only the
 * commands Mesa changes between draws - SF (cull, depth offset), WM (kill),
 * PS (kernel), the five state pointers, its vertices and primitive - which
 * nothing between them flushes, as the T&L segments' draws already do
 * (v9x_hsw_vs_segments). The caller keeps every draw's other state the
 * first's: the target, depth and stencil buffers, the drawing rectangle,
 * the vertex layout and shading. The close is the draw batch's own end.
 */
v9x_status v9x_intel_hsw_draw_workload_open(struct v9x_hsw_batch *batch,
                                            v9x_u32 state_base,
                                            v9x_u32 state_bytes,
                                            const struct v9x_hsw_draw *draw)
{
    v9x_status status;

    if (draw == 0) {
        return V9X_STATUS_INVALID_ARGUMENT;
    }
    v9x_hsw_leave_open = 1;
    status = v9x_hsw_workload(batch, state_base, state_bytes, draw, 0, 0,
                              0ul, 0ul);
    v9x_hsw_leave_open = 0;
    return status;
}

v9x_status v9x_intel_hsw_draw_append(struct v9x_hsw_batch *batch,
                                     const struct v9x_hsw_draw *draw)
{
    int shade;
    v9x_u8 depth_format;

    /* Ivy Bridge too (2026-12-27): nothing appended here has a workaround
     * of its own, and pipe_control keeps WaCsStallAtEveryFourthPipecontrol
     * across the batch (pc_since_cs_stall). */
    if (batch == 0 || draw == 0) {
        return V9X_STATUS_INVALID_ARGUMENT;
    }
    shade = draw->attributes == V9X_HSW_SHADE_ATTRIBUTES;
    depth_format = draw->depth_format != 0u ? draw->depth_format
                                            : V9X_HSW_DEPTH_D32_FLOAT;
    v9x_intel_hsw_sf_screen_cull(
        batch, draw->depth_buffer != 0ul ? depth_format : (v9x_u8)0u,
        draw->cull, draw->depth_offset_constant, draw->depth_offset_scale);
    v9x_hsw_wm(batch, V9X_HSW_BARY_PERSPECTIVE_PIXEL,
               v9x_hsw_wm_kill(draw, 0));
    v9x_intel_hsw_ps_simd8(batch, draw->kernel,
                           shade ? V9X_HSW_SHADE_BINDING_ENTRIES : 1u,
                           shade ? 1u : 0u, 1u, V9X_HSW_DRAW_SETUP_GRF);
    v9x_intel_hsw_state_pointer(batch, V9X_HSW_CMD_BLEND_PTRS,
                                (draw->blend != 0ul ? draw->blend
                                                    : V9X_HSW_INIT_BLEND) |
                                    V9X_HSW_POINTER_MBO);
    v9x_hsw_depth_state_append(batch, draw);
    v9x_intel_hsw_state_pointer(batch, V9X_HSW_CMD_CC_PTRS,
                                (draw->cc != 0ul ? draw->cc
                                                 : V9X_HSW_INIT_CC) |
                                    V9X_HSW_POINTER_MBO);
    v9x_intel_hsw_state_pointer(batch, V9X_HSW_CMD_BINDING_TABLE_PTRS_PS,
                                draw->binding_table);
    v9x_intel_hsw_state_pointer(batch, V9X_HSW_CMD_SAMPLER_PTRS_PS,
                                draw->sampler != 0ul ? draw->sampler
                                                     : V9X_HSW_INIT_SAMPLER);
    v9x_hsw_draw_vertices(batch, draw, 0);
    return batch->overflow != 0u ? V9X_STATUS_INSUFFICIENT_MEMORY
                                 : V9X_STATUS_OK;
}

v9x_status v9x_intel_hsw_draw_workload_vs_ps(
    struct v9x_hsw_batch *batch, v9x_u32 state_base, v9x_u32 state_bytes,
    const struct v9x_hsw_draw *draw, const struct v9x_hsw_vs_draw *vs,
    const struct v9x_hsw_ps11_draw *ps, v9x_u32 done_address,
    v9x_u32 done_value)
{
    if (draw == 0 || vs == 0 || ps == 0 ||
        vs->segment_count != 0u || (vs->kernel & 0x3ful) != 0ul ||
        (vs->sf_clip_viewport & 0x3ful) != 0ul ||
        (vs->cc_viewport & 0x1ful) != 0ul || vs->provoking > 2u ||
        (ps->constants & 0x1ful) != 0ul || ps->constant_grfs == 0u ||
        ps->constant_grfs > 64u || ps->stages > (ps->wide9 ? 16u : 4u) ||
        draw->attributes != (ps->wide9 ? V9X_HSW_WIDE9_ATTRIBUTES
                                       : V9X_HSW_WIDE_ATTRIBUTES) ||
        draw->tl_vertices ||
        draw->tl_uv1 || (draw->kernel & 0x3ful) != 0ul ||
        (draw->binding_table & 0x1ful) != 0ul || draw->width == 0u ||
        draw->height == 0u || (draw->vertices & 3ul) != 0ul ||
        state_bytes < V9X_HSW_DRAW_STATE_BYTES || draw->indices == 0ul ||
        (draw->indices & 1ul) != 0ul ||
        (draw->strip == 2u ? draw->index_count < 2ul ||
                                 draw->index_count % 2ul != 0ul
                           : draw->index_count < 3ul ||
                                 draw->index_count % 3ul != 0ul) ||
        (draw->depth_buffer != 0ul && draw->depth_clear != 0ul) ||
        draw->cull > V9X_HSW_DRAW_CULL_CCW || v9x_hsw_fvf_next == 0 ||
        !v9x_hsw_fvf_next->wide || !v9x_hsw_fvf_next->object ||
        /* The DirectX 9 form is a vertex shader's own inputs, and no
         * points. */
        (ps->wide9 && (v9x_hsw_fvf_next->elements == 0 ||
                       v9x_hsw_fvf_next->points))) {
        return V9X_STATUS_INVALID_ARGUMENT;
    }
    if (draw->scissor &&
        (draw->scissor_x1 < draw->scissor_x0 ||
         draw->scissor_y1 < draw->scissor_y0 ||
         draw->scissor_x1 >= draw->width ||
         draw->scissor_y1 >= draw->height)) {
        return V9X_STATUS_INVALID_ARGUMENT;
    }
    return v9x_hsw_workload(batch, state_base, state_bytes, draw, vs, ps,
                            done_address, done_value);
}

v9x_status v9x_intel_hsw_draw_workload_vs_open(
    struct v9x_hsw_batch *batch, v9x_u32 state_base, v9x_u32 state_bytes,
    const struct v9x_hsw_draw *draw, const struct v9x_hsw_vs_draw *vs)
{
    v9x_status status;

    if (vs == 0 || vs->segment_count != 0u) {
        return V9X_STATUS_INVALID_ARGUMENT;
    }
    v9x_hsw_leave_open = 1;
    status = v9x_intel_hsw_draw_workload_vs(batch, state_base, state_bytes,
                                            draw, vs, 0ul, 0ul);
    v9x_hsw_leave_open = 0;
    return status;
}

v9x_status v9x_intel_hsw_draw_append_vs(struct v9x_hsw_batch *batch,
                                        const struct v9x_hsw_draw *draw,
                                        const struct v9x_hsw_vs_draw *vs)
{
    v9x_u8 depth_format;

    if (batch == 0 || draw == 0 || vs == 0 ||
        vs->segment_count != 0u || (vs->kernel & 0x3ful) != 0ul ||
        (vs->sf_clip_viewport & 0x3ful) != 0ul ||
        (vs->cc_viewport & 0x1ful) != 0ul || vs->provoking > 2u ||
        draw->attributes != V9X_HSW_SHADE_ATTRIBUTES) {
        return V9X_STATUS_INVALID_ARGUMENT;
    }
    depth_format = draw->depth_format != 0u ? draw->depth_format
                                            : V9X_HSW_DEPTH_D32_FLOAT;
    v9x_intel_hsw_sf_vertex(
        batch, draw->depth_buffer != 0ul ? depth_format : (v9x_u8)0u,
        draw->cull, vs->provoking, draw->depth_offset_constant,
        draw->depth_offset_scale);
    v9x_hsw_wm(batch, V9X_HSW_BARY_PERSPECTIVE_PIXEL,
               v9x_hsw_wm_kill(draw, 0));
    v9x_intel_hsw_ps_simd8(batch, draw->kernel, V9X_HSW_SHADE_BINDING_ENTRIES,
                           1u, 1u, V9X_HSW_DRAW_SETUP_GRF);
    v9x_intel_hsw_state_pointer(batch, V9X_HSW_CMD_BLEND_PTRS,
                                (draw->blend != 0ul ? draw->blend
                                                    : V9X_HSW_INIT_BLEND) |
                                    V9X_HSW_POINTER_MBO);
    v9x_hsw_depth_state_append(batch, draw);
    v9x_intel_hsw_state_pointer(batch, V9X_HSW_CMD_CC_PTRS,
                                (draw->cc != 0ul ? draw->cc
                                                 : V9X_HSW_INIT_CC) |
                                    V9X_HSW_POINTER_MBO);
    v9x_intel_hsw_state_pointer(batch, V9X_HSW_CMD_BINDING_TABLE_PTRS_PS,
                                draw->binding_table);
    v9x_intel_hsw_state_pointer(batch, V9X_HSW_CMD_SAMPLER_PTRS_PS,
                                draw->sampler != 0ul ? draw->sampler
                                                     : V9X_HSW_INIT_SAMPLER);
    v9x_intel_hsw_state_pointer(batch, V9X_HSW_CMD_VIEWPORT_PTRS_CC,
                                vs->cc_viewport);
    v9x_intel_hsw_state_pointer(batch, V9X_HSW_CMD_VIEWPORT_PTRS_SF_CLIP,
                                vs->sf_clip_viewport);
    v9x_hsw_vs_bindings(batch, vs);
    /* IVB: the VS workaround before 3DSTATE_VS (crocus), as the workload's. */
    if (v9x_hsw_3d_is_ivb()) {
        v9x_hsw_ivb_vs_flush(batch);
    }
    v9x_intel_hsw_vs(batch, vs->kernel, v9x_hsw_vs_read_length());
    v9x_intel_hsw_constant_vs(batch, vs->constant_grfs, vs->constants);
    v9x_hsw_draw_vertices(batch, draw, vs);
    return batch->overflow != 0u ? V9X_STATUS_INSUFFICIENT_MEMORY
                                 : V9X_STATUS_OK;
}

v9x_status v9x_intel_hsw_draw_workload_vs_ps_open(
    struct v9x_hsw_batch *batch, v9x_u32 state_base, v9x_u32 state_bytes,
    const struct v9x_hsw_draw *draw, const struct v9x_hsw_vs_draw *vs,
    const struct v9x_hsw_ps11_draw *ps)
{
    v9x_status status;

    v9x_hsw_leave_open = 1;
    status = v9x_intel_hsw_draw_workload_vs_ps(batch, state_base,
                                               state_bytes, draw, vs, ps,
                                               0ul, 0ul);
    v9x_hsw_leave_open = 0;
    return status;
}

v9x_status v9x_intel_hsw_draw_append_vs_ps(
    struct v9x_hsw_batch *batch, const struct v9x_hsw_draw *draw,
    const struct v9x_hsw_vs_draw *vs, const struct v9x_hsw_ps11_draw *ps)
{
    v9x_u8 depth_format;

    if (batch == 0 || draw == 0 || vs == 0 || ps == 0 ||
        vs->segment_count != 0u ||
        (vs->kernel & 0x3ful) != 0ul ||
        (vs->sf_clip_viewport & 0x3ful) != 0ul ||
        (vs->cc_viewport & 0x1ful) != 0ul || vs->provoking > 2u ||
        (ps->constants & 0x1ful) != 0ul ||
        ps->constant_grfs == 0u || ps->constant_grfs > 64u ||
        ps->stages > (ps->wide9 ? 16u : 4u) ||
        (draw->kernel & 0x3ful) != 0ul ||
        (draw->binding_table & 0x1ful) != 0ul ||
        draw->attributes != (ps->wide9 ? V9X_HSW_WIDE9_ATTRIBUTES
                                       : V9X_HSW_WIDE_ATTRIBUTES) ||
        (ps->wide9 && (v9x_hsw_fvf_next == 0 ||
                       v9x_hsw_fvf_next->elements == 0 ||
                       v9x_hsw_fvf_next->clip != 0u)) ||
        v9x_hsw_fvf_next == 0 || !v9x_hsw_fvf_next->wide ||
        !v9x_hsw_fvf_next->object || v9x_hsw_fvf_next->points) {
        return V9X_STATUS_INVALID_ARGUMENT;
    }
    depth_format = draw->depth_format != 0u ? draw->depth_format
                                            : V9X_HSW_DEPTH_D32_FLOAT;
    v9x_intel_hsw_sf_vertex(
        batch, draw->depth_buffer != 0ul ? depth_format : (v9x_u8)0u,
        draw->cull, vs->provoking, draw->depth_offset_constant,
        draw->depth_offset_scale);
    v9x_hsw_wm(batch, V9X_HSW_BARY_PERSPECTIVE_PIXEL,
               v9x_hsw_wm_kill(draw, ps->kill) |
               (ps->depth ? V9X_HSW_WM_COMPUTED_DEPTH : 0ul));
    v9x_hsw_ps_simd8(batch, draw->kernel, (v9x_u8)(1u + ps->stages),
                     (v9x_u8)((ps->stages + 3u) / 4u), 1u,
                     V9X_HSW_DRAW_SETUP_GRF, V9X_HSW_PS_PUSH_CONSTANTS);
    v9x_intel_hsw_state_pointer(batch, V9X_HSW_CMD_BLEND_PTRS,
                                (draw->blend != 0ul ? draw->blend
                                                    : V9X_HSW_INIT_BLEND) |
                                    V9X_HSW_POINTER_MBO);
    v9x_hsw_depth_state_append(batch, draw);
    v9x_intel_hsw_state_pointer(batch, V9X_HSW_CMD_CC_PTRS,
                                (draw->cc != 0ul ? draw->cc
                                                 : V9X_HSW_INIT_CC) |
                                    V9X_HSW_POINTER_MBO);
    v9x_intel_hsw_state_pointer(batch, V9X_HSW_CMD_BINDING_TABLE_PTRS_PS,
                                draw->binding_table);
    v9x_intel_hsw_state_pointer(batch, V9X_HSW_CMD_SAMPLER_PTRS_PS,
                                draw->sampler != 0ul ? draw->sampler
                                                     : V9X_HSW_INIT_SAMPLER);
    v9x_intel_hsw_state_pointer(batch, V9X_HSW_CMD_VIEWPORT_PTRS_CC,
                                vs->cc_viewport);
    v9x_intel_hsw_state_pointer(batch, V9X_HSW_CMD_VIEWPORT_PTRS_SF_CLIP,
                                vs->sf_clip_viewport);
    v9x_hsw_vs_bindings(batch, vs);
    if (v9x_hsw_3d_is_ivb()) {
        v9x_hsw_ivb_vs_flush(batch);
    }
    v9x_intel_hsw_vs(batch, vs->kernel,
                     v9x_hsw_fvf_next != 0 && v9x_hsw_fvf_next->elements != 0
                         ? v9x_hsw_vs_read_length() : (v9x_u8)4u);
    v9x_intel_hsw_constant_vs(batch, vs->constant_grfs, vs->constants);
    v9x_hsw_constant(batch, V9X_HSW_CMD_CONSTANT_PS, ps->constant_grfs,
                     ps->constants);
    v9x_hsw_draw_vertices(batch, draw, vs);
    return batch->overflow != 0u ? V9X_STATUS_INSUFFICIENT_MEMORY
                                 : V9X_STATUS_OK;
}

v9x_status v9x_intel_hsw_draw_close(struct v9x_hsw_batch *batch, v9x_u32 cc,
                                    v9x_u32 done_address,
                                    v9x_u32 done_value)
{
    if (batch == 0 || (done_address & 7ul) != 0ul) {
        return V9X_STATUS_INVALID_ARGUMENT;
    }
    if ((v9x_hsw_omit & V9X_HSW_OMIT_RT2) == 0ul) {
        v9x_intel_hsw_state_pointer(batch, V9X_HSW_CMD_CC_PTRS,
                                    (cc != 0ul ? cc : V9X_HSW_INIT_CC) |
                                        V9X_HSW_POINTER_MBO);
        v9x_intel_hsw_pipe_control(batch, V9X_HSW_PC_RT_CACHE_FLUSH |
                                   V9X_HSW_PC_CS_STALL, 0ul, 0ul);
    }
    v9x_intel_hsw_pipe_control(batch, V9X_HSW_PC_CS_STALL |
                               V9X_HSW_PC_STALL_AT_SCOREBOARD, 0ul, 0ul);
    v9x_intel_hsw_pipe_control(batch, V9X_HSW_PC_CS_STALL |
                               V9X_HSW_PC_WRITE_IMMEDIATE | V9X_HSW_PC_GGTT,
                               done_address, done_value);
    v9x_intel_hsw_mi_batch_buffer_end(batch);
    if ((batch->used & 1ul) != 0ul) {
        v9x_intel_hsw_mi_noop(batch);
    }
    return batch->overflow != 0u ? V9X_STATUS_INSUFFICIENT_MEMORY
                                 : V9X_STATUS_OK;
}
v9x_status v9x_intel_hsw_init_workload(struct v9x_hsw_batch *batch,
                                       v9x_u32 state_base,
                                       v9x_u32 state_bytes,
                                       v9x_u32 done_address,
                                       v9x_u32 done_value)
{
    return v9x_hsw_workload(batch, state_base, state_bytes, 0, 0, 0,
                            done_address, done_value);
}

v9x_status v9x_intel_hsw_draw_workload(struct v9x_hsw_batch *batch,
                                       v9x_u32 state_base,
                                       v9x_u32 state_bytes,
                                       const struct v9x_hsw_draw *draw,
                                       v9x_u32 done_address,
                                       v9x_u32 done_value)
{
    if (draw == 0 || (draw->kernel & 0x3ful) != 0ul ||
        (draw->binding_table & 0x1ful) != 0ul || draw->width == 0u ||
        draw->height == 0u || (draw->vertices & 3ul) != 0ul ||
        state_bytes < V9X_HSW_DRAW_STATE_BYTES ||
        (draw->indices == 0ul && draw->vertex_count % 3ul != 0ul) ||
        (draw->tl_vertices &&
         draw->attributes != V9X_HSW_SHADE_ATTRIBUTES) ||
        (draw->tl_uv1 && !draw->tl_vertices) ||
        draw->cull > V9X_HSW_DRAW_CULL_CCW ||
        draw->attributes == V9X_HSW_WIDE_ATTRIBUTES ||
        draw->attributes == V9X_HSW_WIDE9_ATTRIBUTES) {
        return V9X_STATUS_INVALID_ARGUMENT;
    }
    /* Indexed: TL vertices only, outside the depth-clear form, word
     * aligned, at least one triangle, and a list a whole number of them. */
    if (draw->indices != 0ul &&
        (!draw->tl_vertices || draw->vertex_count == 0ul ||
         (draw->depth_buffer != 0ul && draw->depth_clear != 0ul) ||
         (draw->indices & 1ul) != 0ul || draw->index_count < 3ul ||
         (!draw->strip && draw->index_count % 3ul != 0ul))) {
        return V9X_STATUS_INVALID_ARGUMENT;
    }
    /* A scissor inside the target, not inverted: the drawing rectangle
     * is inclusive. */
    if (draw->scissor &&
        (draw->scissor_x1 < draw->scissor_x0 ||
         draw->scissor_y1 < draw->scissor_y0 ||
         draw->scissor_x1 >= draw->width ||
         draw->scissor_y1 >= draw->height)) {
        return V9X_STATUS_INVALID_ARGUMENT;
    }
    return v9x_hsw_workload(batch, state_base, state_bytes, draw, 0, 0,
                            done_address, done_value);
}

/* CONSTANT_PS's buffers together read at most 64 GRFs (Vol 2d), as the
 * VS's do (V9X_HSW_CONSTANT_GRFS_MAX, below). */
#define V9X_HSW_PS11_GRFS_MAX 64u

v9x_status v9x_intel_hsw_draw_workload_ps11(struct v9x_hsw_batch *batch,
                                            v9x_u32 state_base,
                                            v9x_u32 state_bytes,
                                            const struct v9x_hsw_draw *draw,
                                            const struct v9x_hsw_ps11_draw *ps,
                                            v9x_u32 done_address,
                                            v9x_u32 done_value)
{
    if (draw == 0 || ps == 0 || (ps->constants & 0x1ful) != 0ul ||
        ps->constant_grfs == 0u || ps->constant_grfs > V9X_HSW_PS11_GRFS_MAX ||
        ps->stages > (ps->wide9 ? 16u : 4u)) {
        return V9X_STATUS_INVALID_ARGUMENT;
    }
    /* The application's vertices: a triangle topology, a stride the packet
     * holds, and whole triangles of whichever drives the draw. */
    if (ps->fetch != 0) {
        v9x_u32 corners = draw->indices != 0ul ? draw->index_count
                                               : draw->vertex_count;

        if (!ps->wide9 || ps->fetch->stride < 16u ||
            ps->fetch->stride > 0x7ffu || (ps->fetch->stride & 3u) != 0u ||
            ps->fetch->topology < V9X_HSW_PRIM_TRILIST ||
            ps->fetch->topology > V9X_HSW_PRIM_TRIFAN ||
            draw->vertex_count == 0ul || (draw->indices & 0x3ful) != 0ul ||
            corners < 3ul ||
            (ps->fetch->topology == V9X_HSW_PRIM_TRILIST &&
             corners % 3ul != 0ul)) {
            return V9X_STATUS_INVALID_ARGUMENT;
        }
    } else if (draw->indices != 0ul || draw->vertex_count % 3ul != 0ul) {
        return V9X_STATUS_INVALID_ARGUMENT;
    }
    /* Else sequential wide vertices, a list of whole triangles; depth under
     * depth_test alone, and a scissor inside the target, not inverted. */
    if ((draw->kernel & 0x3ful) != 0ul ||
        (draw->binding_table & 0x1ful) != 0ul || draw->width == 0u ||
        draw->height == 0u || (draw->vertices & 3ul) != 0ul ||
        state_bytes < V9X_HSW_DRAW_STATE_BYTES ||
        draw->attributes != (ps->wide9 ? V9X_HSW_WIDE9_ATTRIBUTES
                                       : V9X_HSW_WIDE_ATTRIBUTES) ||
        draw->tl_vertices ||
        draw->tl_uv1 ||
        (draw->depth_buffer != 0ul && draw->depth_clear != 0ul) ||
        draw->cull > V9X_HSW_DRAW_CULL_CCW) {
        return V9X_STATUS_INVALID_ARGUMENT;
    }
    if (draw->scissor &&
        (draw->scissor_x1 < draw->scissor_x0 ||
         draw->scissor_y1 < draw->scissor_y0 ||
         draw->scissor_x1 >= draw->width ||
         draw->scissor_y1 >= draw->height)) {
        return V9X_STATUS_INVALID_ARGUMENT;
    }
    return v9x_hsw_workload(batch, state_base, state_bytes, draw, 0, ps,
                            done_address, done_value);
}

/* 3DSTATE_VS (Vol 2b p724-730): DW4 Dispatch GRF Start 24:20, Vertex URB
 * Entry Read Length 16:11 (pairs of elements, 1-63); DW5 Maximum Number of
 * Threads 31:23 as the count less one (GT2: 280), Statistics Enable 10,
 * VS Function Enable 0. */
#define V9X_HSW_VS_MAX_THREADS_FIELD ((v9x_u32)279ul)
/* Haswell GT1: "[0,69] indicating thread count of [1,70]", the same field. */
#define V9X_HSW_GT1_VS_MAX_THREADS_FIELD ((v9x_u32)69ul)
/* Ivy Bridge GT1: 36 threads (Mesa max_vs_threads - 1) in Gen7's field,
 * 31:25 (gen7.xml bits 185-191; Gen7.5's is 31:23). GT2 keeps the word
 * above, which Gen7 reads as 70 threads, under its 128. */
#define V9X_IVB_GT1_VS_MAX_THREADS_FIELD ((v9x_u32)35ul)
#define V9X_IVB_VS_MAX_THREADS_SHIFT     25u
/* Ivy Bridge GT2: 128 threads (Mesa's ivb_gt2 max_vs_threads). */
#define V9X_IVB_GT2_VS_MAX_THREADS_FIELD ((v9x_u32)127ul)
#define V9X_HSW_VS_STATISTICS        ((v9x_u32)0x00000400ul)
#define V9X_HSW_VS_ENABLE            ((v9x_u32)0x00000001ul)

static v9x_u8 v9x_hsw_vs_read_length(void)
{
    const struct v9x_hsw_fvf *f = v9x_hsw_fvf_next;

    if (f != 0 && f->elements != 0 && f->element_count != 0u) {
        return (v9x_u8)((f->element_count + 1u) / 2u);
    }
    return f != 0 && (f->wide || (f->points && f->psize != V9X_HSW_FVF_ABSENT))
               ? (v9x_u8)4u : V9X_HSW_VS_READ_LENGTH;
}

v9x_status v9x_intel_hsw_vs(struct v9x_hsw_batch *batch, v9x_u32 kernel,
                            v9x_u8 read_length)
{
    v9x_u32 payload[5];
    v9x_u32 threads;

    if ((kernel & 0x3ful) != 0ul || read_length == 0u || read_length > 63u) {
        return V9X_STATUS_INVALID_ARGUMENT;
    }
    if (v9x_hsw_3d_is_ivb_gt1()) {
        threads = V9X_IVB_GT1_VS_MAX_THREADS_FIELD <<
                  V9X_IVB_VS_MAX_THREADS_SHIFT;
    } else if (v9x_hsw_3d_is_ivb()) {
        threads = V9X_IVB_GT2_VS_MAX_THREADS_FIELD <<
                  V9X_IVB_VS_MAX_THREADS_SHIFT;
    } else if (v9x_hsw_3d_gt1) {
        threads = V9X_HSW_GT1_VS_MAX_THREADS_FIELD << 23;
    } else {
        threads = V9X_HSW_VS_MAX_THREADS_FIELD << 23;
    }
    payload[0] = kernel;
    payload[1] = 0ul;   /* dual dispatch, IEEE, no samplers or bindings */
    payload[2] = 0ul;   /* no scratch */
    payload[3] = ((v9x_u32)V9X_HSW_VS_DISPATCH_GRF << 20) |
                 ((v9x_u32)read_length << 11);
    payload[4] = threads | V9X_HSW_VS_STATISTICS | V9X_HSW_VS_ENABLE;
    return v9x_intel_hsw_3d_emit(batch, V9X_HSW_CMD_VS, payload, 5ul);
}

/* The four constant buffers' read lengths together fit 64 GRFs (Vol 2d
 * p9-11); CONSTANT_VS body DW1 31:16 is buffer 3's length, DW5 its
 * pointer. 3DPRIMITIVE DW1 topology 5:0, POINTLIST 1, sequential. */
#define V9X_HSW_CONSTANT_GRFS_MAX 64u
#define V9X_HSW_DUMMY_POINTLIST   ((v9x_u32)0x00000001ul)

v9x_status v9x_intel_hsw_constant_vs(struct v9x_hsw_batch *batch,
                                     v9x_u8 grfs, v9x_u32 address)
{
    return v9x_hsw_constant(batch, V9X_HSW_CMD_CONSTANT_VS, grfs, address);
}

/* command: CONSTANT_VS or CONSTANT_PS, which share the layout (Vol 2b). */
static v9x_status v9x_hsw_constant(struct v9x_hsw_batch *batch,
                                   v9x_u16 command, v9x_u8 grfs,
                                   v9x_u32 address)
{
    v9x_u32 primitive[6];
    v9x_u32 body[6];
    v9x_u32 index;
    v9x_status status;

    if (grfs == 0u || grfs > V9X_HSW_CONSTANT_GRFS_MAX ||
        (address & 0x1ful) != 0ul) {
        return V9X_STATUS_INVALID_ARGUMENT;
    }
    /* The dummy as Vol 2b p766 lists it: zero vertices, zero instances. */
    for (index = 0ul; index < 6ul; ++index) {
        primitive[index] = 0ul;
        body[index] = 0ul;
    }
    primitive[0] = V9X_HSW_DUMMY_POINTLIST;
    status = v9x_intel_hsw_3d_emit(batch, V9X_HSW_CMD_3DPRIMITIVE, primitive,
                                   6ul);
    if (status != V9X_STATUS_OK) {
        return status;
    }
    if (v9x_hsw_3d_is_ivb()) {
        /* Buffer 0: read length 15:0 of body DW0, pointer DW2. */
        body[0] = (v9x_u32)grfs;
        body[2] = address;
    } else {
        body[1] = (v9x_u32)grfs << 16;
        body[5] = address;
    }
    return v9x_intel_hsw_3d_emit(batch, command, body, 6ul);
}

/* 3DSTATE_CLIP (Vol 2b p741-747; genxml gen7.xml for API Mode's values). */
#define V9X_HSW_CLIP_ENABLE        ((v9x_u32)0x80000000ul)
#define V9X_HSW_CLIP_API_D3D       ((v9x_u32)0x40000000ul)
#define V9X_HSW_CLIP_TEST_XY       ((v9x_u32)0x10000000ul)
#define V9X_HSW_CLIP_TEST_Z        ((v9x_u32)0x08000000ul)
#define V9X_HSW_CLIP_TEST_GUARD    ((v9x_u32)0x04000000ul)
#define V9X_HSW_CLIP_POINT_MIN     ((v9x_u32)0x00000001ul) /* 0.125, U8.3 */
#define V9X_HSW_CLIP_POINT_MAX     ((v9x_u32)0x000007fful) /* 255.875 */
#define V9X_HSW_CLIP_FORCE_ZERO_RTA ((v9x_u32)0x00000020ul)

v9x_status v9x_intel_hsw_clip_vertex(struct v9x_hsw_batch *batch,
                                     v9x_u8 provoking)
{
    return v9x_intel_hsw_clip_vertex_ucp(batch, provoking, 0u);
}

v9x_status v9x_intel_hsw_clip_vertex_ucp(struct v9x_hsw_batch *batch,
                                         v9x_u8 provoking, v9x_u8 planes)
{
    v9x_u32 payload[3];

    if (provoking > 2u) {
        return V9X_STATUS_INVALID_ARGUMENT;
    }
    payload[0] = 0ul;
    /* NORMAL mode (15:13 zero) and the divide on (9 clear); the provoking
     * vertex for lists at 5:4 and fans at 1:0. */
    payload[1] = V9X_HSW_CLIP_ENABLE | V9X_HSW_CLIP_API_D3D |
                 V9X_HSW_CLIP_TEST_XY | V9X_HSW_CLIP_TEST_Z |
                 V9X_HSW_CLIP_TEST_GUARD | ((v9x_u32)planes << 16) |
                 ((v9x_u32)provoking << 4) | (v9x_u32)provoking;
    payload[2] = (V9X_HSW_CLIP_POINT_MIN << 17) |
                 (V9X_HSW_CLIP_POINT_MAX << 6) | V9X_HSW_CLIP_FORCE_ZERO_RTA;
    return v9x_intel_hsw_3d_emit(batch, V9X_HSW_CMD_CLIP, payload, 3ul);
}

/* 3DSTATE_SF DW1 Viewport Transform Enable 1 (genxml gen75.xml bit 33). */
#define V9X_HSW_SF_VIEWPORT_TRANSFORM ((v9x_u32)0x00000002ul)

v9x_status v9x_intel_hsw_sf_vertex(struct v9x_hsw_batch *batch,
                                   v9x_u8 depth_format, v9x_u8 cull,
                                   v9x_u8 provoking,
                                   v9x_u32 offset_constant,
                                   v9x_u32 offset_scale)
{
    v9x_u32 payload[6];
    v9x_u32 index;

    if (depth_format > 7u || cull > V9X_HSW_DRAW_CULL_CCW || provoking > 2u) {
        return V9X_STATUS_INVALID_ARGUMENT;
    }
    for (index = 0ul; index < 6ul; ++index) {
        payload[index] = 0ul;
    }
    payload[0] = ((v9x_u32)depth_format << 12) |
                 V9X_HSW_SF_VIEWPORT_TRANSFORM;
    payload[1] = V9X_HSW_SF_CULL_NONE;
    if (cull == V9X_HSW_DRAW_CULL_CW) {
        payload[1] = V9X_HSW_SF_CULL_FRONT;
    } else if (cull == V9X_HSW_DRAW_CULL_CCW) {
        payload[1] = V9X_HSW_SF_CULL_BACK;
    }
    payload[2] = ((v9x_u32)provoking << 29) | ((v9x_u32)provoking << 25);
    v9x_hsw_sf_offset(payload, offset_constant, offset_scale);
    return v9x_intel_hsw_3d_emit(batch, V9X_HSW_CMD_SF, payload, 6ul);
}

/* An IEEE float's sign and exponent, as bits. */
#define V9X_HSW_FLOAT_SIGN     ((v9x_u32)0x80000000ul)
#define V9X_HSW_FLOAT_EXPONENT ((v9x_u32)0x7f800000ul)

v9x_status v9x_intel_hsw_sf_clip_viewport(v9x_u32 out[16], v9x_u32 m00,
                                          v9x_u32 m11, v9x_u32 m22,
                                          v9x_u32 m30, v9x_u32 m31,
                                          v9x_u32 m32, v9x_u32 guard_x,
                                          v9x_u32 guard_y)
{
    v9x_u32 index;

    /* The band is a magnitude: positive and finite. */
    if (out == 0 || (guard_x & V9X_HSW_FLOAT_SIGN) != 0ul ||
        (guard_y & V9X_HSW_FLOAT_SIGN) != 0ul ||
        (guard_x & V9X_HSW_FLOAT_EXPONENT) == V9X_HSW_FLOAT_EXPONENT ||
        (guard_y & V9X_HSW_FLOAT_EXPONENT) == V9X_HSW_FLOAT_EXPONENT) {
        return V9X_STATUS_INVALID_ARGUMENT;
    }
    for (index = 0ul; index < 16ul; ++index) {
        out[index] = 0ul;
    }
    out[0] = m00;
    out[1] = m11;
    out[2] = m22;
    out[3] = m30;
    out[4] = m31;
    out[5] = m32;
    out[8] = guard_x | V9X_HSW_FLOAT_SIGN;
    out[9] = guard_x;
    out[10] = guard_y | V9X_HSW_FLOAT_SIGN;
    out[11] = guard_y;
    return V9X_STATUS_OK;
}

v9x_status v9x_intel_hsw_draw_workload_vs(struct v9x_hsw_batch *batch,
                                          v9x_u32 state_base,
                                          v9x_u32 state_bytes,
                                          const struct v9x_hsw_draw *draw,
                                          const struct v9x_hsw_vs_draw *vs,
                                          v9x_u32 done_address,
                                          v9x_u32 done_value)
{
    if (draw == 0 || vs == 0 || (vs->kernel & 0x3ful) != 0ul ||
        (vs->constants & 0x1ful) != 0ul || vs->constant_grfs == 0u ||
        vs->constant_grfs > V9X_HSW_CONSTANT_GRFS_MAX ||
        (vs->sf_clip_viewport & 0x3ful) != 0ul ||
        (vs->cc_viewport & 0x1ful) != 0ul || vs->provoking > 2u ||
        (vs->normals & 3ul) != 0ul || !draw->tl_vertices ||
        (draw->depth_buffer != 0ul && draw->depth_clear != 0ul)) {
        return V9X_STATUS_INVALID_ARGUMENT;
    }
    if ((draw->kernel & 0x3ful) != 0ul ||
        (draw->binding_table & 0x1ful) != 0ul || draw->width == 0u ||
        draw->height == 0u || (draw->vertices & 3ul) != 0ul ||
        state_bytes < V9X_HSW_DRAW_STATE_BYTES ||
        (draw->indices == 0ul && draw->vertex_count % 3ul != 0ul) ||
        draw->attributes != V9X_HSW_SHADE_ATTRIBUTES ||
        draw->cull > V9X_HSW_DRAW_CULL_CCW) {
        return V9X_STATUS_INVALID_ARGUMENT;
    }
    /* Indexed as the TL form is (v9x_intel_hsw_draw_workload): a list of
     * whole triangles, word aligned, over at least one vertex. */
    if (draw->indices != 0ul &&
        (draw->vertex_count == 0ul || (draw->indices & 1ul) != 0ul ||
         draw->index_count < (draw->strip == 2u ? 2ul : 3ul) ||
         (draw->strip == 2u ? draw->index_count % 2ul != 0ul
                            : !draw->strip && draw->index_count % 3ul != 0ul))) {
        return V9X_STATUS_INVALID_ARGUMENT;
    }
    /* Further draws (step 3b): indexed, a list, each aligned as the draw's
     * own state is and whole triangles. */
    if (vs->segment_count != 0u) {
        v9x_u32 index;

        if (vs->segment_count > V9X_HSW_VS_SEGMENTS_MAX ||
            vs->segments == 0 || draw->indices == 0ul || draw->strip) {
            return V9X_STATUS_INVALID_ARGUMENT;
        }
        for (index = 0ul; index < (v9x_u32)vs->segment_count; ++index) {
            const struct v9x_hsw_vs_segment *seg = &vs->segments[index];

            if ((seg->kernel & 0x3ful) != 0ul ||
                (seg->binding_table & 0x1ful) != 0ul ||
                (seg->constants & 0x1ful) != 0ul ||
                seg->index_count < 3ul || seg->index_count % 3ul != 0ul) {
                return V9X_STATUS_INVALID_ARGUMENT;
            }
        }
    }
    if (draw->scissor &&
        (draw->scissor_x1 < draw->scissor_x0 ||
         draw->scissor_y1 < draw->scissor_y0 ||
         draw->scissor_x1 >= draw->width ||
         draw->scissor_y1 >= draw->height)) {
        return V9X_STATUS_INVALID_ARGUMENT;
    }
    return v9x_hsw_workload(batch, state_base, state_bytes, draw, vs, 0,
                            done_address, done_value);
}
