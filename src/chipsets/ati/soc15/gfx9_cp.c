/*
 * The Cezanne's graphics CP bring-up lists (gfx9_cp.h).
 *
 * Pure: no register access. The lists are V9XRNPS's mode 6 with every
 * switch on (tools\diag\renoir_psp_ring.asm, PS_Cp_Steps, PSCpGolden,
 * PSCpTail), which ran the CP's first ring on M-VEYK4N at boot 88;
 * tests\host\test_gfx9_cp.c holds them to what that run read back.
 */
#include "velocity9x/gfx9_cp.h"

/* GRBM_GFX_INDEX: SE, SH and instance broadcast writes, as Linux leaves it
 * after every amdgpu_gfx_select_se_sh. Boot 70 found it 0. */
#define V9X_GFX9_GRBM_BROADCAST     0xe0000000ul

/* constants_init: GRBM_CNTL's READ_TIMEOUT all ones; VMID 0's
 * SH_MEM_CONFIG with ALIGNMENT_MODE unaligned (3 << 3), SH_MEM_BASES 0. */
#define V9X_GFX9_GRBM_READ_TIMEOUT  0x000000fful
#define V9X_GFX9_SH_MEM_UNALIGNED   0x00000018ul

/* soc15d.h: PACKET3(op, n) = 3 << 30 | n << 16 | op << 8. */
#define V9X_GFX9_PKT3_NOP           0xc0001000ul
#define V9X_GFX9_PKT3_COUNT_SHIFT   16

/* golden_settings_gc_9_1_rn as the probe applied it (soc15_program_
 * register_sequence): register, mask, value. */
#define V9X_GFX9_GOLDEN_COUNT       12u
static const v9x_u32 v9x_gfx9_golden[V9X_GFX9_GOLDEN_COUNT][3] = {
    { 0x09a00ul, 0xfffdf3cful, 0x00014104ul },  /* CB_HW_CONTROL */
    { 0x09a08ul, 0xff7ffffful, 0x0a000000ul },  /* CB_HW_CONTROL_2 */
    { 0x09834ul, 0xf00ffffful, 0x00000400ul },  /* DB_DEBUG2 */
    { 0x098f8ul, 0xf3e777fful, 0x24000042ul },  /* GB_ADDR_CONFIG */
    { 0x09908ul, 0xf3e777fful, 0x24000042ul },  /* GB_ADDR_CONFIG_READ */
    { 0x08bf0ul, 0x3ffffffful, 0x00000001ul },  /* PA_SC_ENHANCE */
    { 0x08bf4ul, 0xfffffffful, 0x04040000ul },  /* PA_SC_ENHANCE_1 */
    { 0x30a04ul, 0x0000ff0ful, 0x00000000ul },  /* PA_SC_LINE_STIPPLE_STATE */
    { 0x09508ul, 0xfffffeeful, 0x010b0000ul },  /* TA_CNTL_AUX */
    { 0x0ac10ul, 0xfffffffful, 0x00000000ul },  /* TCP_CHAN_STEER_HI */
    { 0x0ac0cul, 0xfffffffful, 0x00003120ul },  /* TCP_CHAN_STEER_LO */
    { 0x09c30ul, 0xfffffffful, 0x0000ccccul }   /* GCEA_PROBE_MAP */
};

/* gfx_v9_0_cp_gfx_start's packets after the clear-state stream, then the
 * ring test's scratch write (SCRATCH_REG0, C040h, less
 * SET_UCONFIG_REG_START C000h). */
#define V9X_GFX9_TAIL_DWORDS        10u
static const v9x_u32 v9x_gfx9_tail[V9X_GFX9_TAIL_DWORDS] = {
    0xc0021100ul, 0x00000003ul, 0x00008000ul, 0x00008000ul,  /* SET_BASE */
    0xc0017900ul, 0x20000243ul, 0x00000000ul,  /* VGT_INDEX_TYPE */
    0xc0017900ul, 0x00000040ul, V9X_GFX9_SCRATCH_VALUE
};

static unsigned int v9x_gfx9_put(struct v9x_soc15_reg_op *ops,
                                 unsigned int count, v9x_u32 offset,
                                 v9x_u32 keep, v9x_u32 set)
{
    ops[count].offset = offset;
    ops[count].keep = keep;
    ops[count].set = set;
    return count + 1u;
}

unsigned int v9x_gfx9_cp_init_ops(const struct v9x_soc15_addr *clear_state,
                                  struct v9x_soc15_reg_op *ops)
{
    unsigned int count;
    unsigned int index;
    v9x_u32 mask;

    count = v9x_gfx9_put(ops, 0u, V9X_GFX9_GRBM_GFX_INDEX, 0ul,
                         V9X_GFX9_GRBM_BROADCAST);

    /* An all-ones mask writes the value; any other replaces only the
     * masked bits. */
    for (index = 0u; index < V9X_GFX9_GOLDEN_COUNT; ++index) {
        mask = v9x_gfx9_golden[index][1];
        count = v9x_gfx9_put(ops, count, v9x_gfx9_golden[index][0],
                             mask == 0xfffffffful ? 0ul : ~mask,
                             v9x_gfx9_golden[index][2] & mask);
    }

    count = v9x_gfx9_put(ops, count, V9X_GFX9_GRBM_CNTL, 0xfffffffful,
                         V9X_GFX9_GRBM_READ_TIMEOUT);
    count = v9x_gfx9_put(ops, count, V9X_GFX9_SH_MEM_CONFIG, 0ul,
                         V9X_GFX9_SH_MEM_UNALIGNED);
    count = v9x_gfx9_put(ops, count, V9X_GFX9_SH_MEM_BASES, 0ul, 0ul);

    /* gfx_v9_0_init_csb: address low dword-aligned, length in dwords. */
    count = v9x_gfx9_put(ops, count, V9X_GFX9_RLC_CSIB_ADDR_HI, 0ul,
                         clear_state->hi);
    count = v9x_gfx9_put(ops, count, V9X_GFX9_RLC_CSIB_ADDR_LO, 0ul,
                         clear_state->lo & ~3ul);
    count = v9x_gfx9_put(ops, count, V9X_GFX9_RLC_CSIB_LENGTH, 0ul,
                         V9X_GFX9_CLEAR_STATE_DWORDS);
    return count;
}

v9x_u32 v9x_gfx9_cp_ring_program(v9x_u32 *out)
{
    v9x_u32 at;
    v9x_u32 index;

    at = 0ul;
    for (index = 0ul; index < V9X_GFX9_CLEAR_STATE_DWORDS; ++index) {
        out[at++] = v9x_gfx9_clear_state[index];
    }
    for (index = 0ul; index < V9X_GFX9_TAIL_DWORDS; ++index) {
        out[at++] = v9x_gfx9_tail[index];
    }

    /* One NOP over the rest: a NOP of count n is n + 2 dwords. */
    out[at] = V9X_GFX9_PKT3_NOP |
              ((V9X_GFX9_CP_PROGRAM_DWORDS - at - 2ul)
               << V9X_GFX9_PKT3_COUNT_SHIFT);
    for (index = at + 1ul; index < V9X_GFX9_CP_PROGRAM_DWORDS; ++index) {
        out[index] = 0ul;
    }
    return V9X_GFX9_CP_PROGRAM_DWORDS;
}

/* The ring test's packet (gfx_v9_0_ring_test_ring): PACKET3(SET_UCONFIG_REG,
 * 1), SCRATCH_REG0 less SET_UCONFIG_REG_START, the value. The same three
 * dwords as the first program's last packet (v9x_gfx9_tail). */
#define V9X_GFX9_PKT3_SET_UCONFIG_1 0xc0017900ul
#define V9X_GFX9_SCRATCH_UCONFIG    0x00000040ul

v9x_u32 v9x_gfx9_cp_scratch_append(v9x_u32 *ring, v9x_u32 wptr,
                                   v9x_u32 value)
{
    const v9x_u32 mask = V9X_GFX9_CP_RING_DWORDS - 1ul;

    ring[wptr & mask] = V9X_GFX9_PKT3_SET_UCONFIG_1;
    ring[(wptr + 1ul) & mask] = V9X_GFX9_SCRATCH_UCONFIG;
    ring[(wptr + 2ul) & mask] = value;
    return wptr + V9X_GFX9_CP_SCRATCH_DWORDS;
}
