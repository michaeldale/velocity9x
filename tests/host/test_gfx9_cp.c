/*
 * The Cezanne's CP bring-up lists (gfx9_cp.c) against V9XRNPS `cp bcast
 * hub golden consts csb rlc mec` on M-VEYK4N, boot 88, the run in which
 * the CP executed its first ring
 * (docs\probe\2026-12-02-cezanne-audio-m-veyk4n\V9XRNPS-b88-cp-bcast-hub-
 * golden-consts-csb-rlc-mec.INI): GB_ADDR_CONFIG 24000011h before the
 * steps and 24000042h after, GRBM_CNTL FFh and SH_MEM_CONFIG 18h after,
 * GRBM_GFX_INDEX 0 before; the read pointer and its writeback 400h after
 * the program, so the program is 1024 dwords; the PFP's last header
 * C0021100h, SET_BASE, and the ME's C0004A00h, PREAMBLE_CNTL.
 */
#include <stdio.h>

#include "velocity9x/gfx9_cp.h"

static unsigned int cp_failures = 0u;

#define CPCHECK(expression) do { \
    if (!(expression)) { \
        printf("FAIL %s:%u: %s\n", __FILE__, (unsigned int)__LINE__, \
               #expression); \
        ++cp_failures; \
    } \
} while (0)

static const struct v9x_soc15_reg_op *cp_find(
    const struct v9x_soc15_reg_op *ops, unsigned int count, v9x_u32 offset)
{
    unsigned int index;

    for (index = 0u; index < count; ++index) {
        if (ops[index].offset == offset) {
            return &ops[index];
        }
    }
    return 0;
}

static v9x_u32 cp_apply(const struct v9x_soc15_reg_op *op, v9x_u32 before)
{
    return (before & op->keep) | op->set;
}

static void test_gfx9_cp_init_ops(void)
{
    struct v9x_soc15_reg_op ops[V9X_GFX9_CP_INIT_OP_MAX];
    struct v9x_soc15_addr clear_state;
    const struct v9x_soc15_reg_op *op;
    unsigned int count;

    /* Boot 88's buffer: carve-out 76 MiB + 12 KiB. */
    clear_state.lo = 0x04c03000ul;
    clear_state.hi = 0xf4ul;
    count = v9x_gfx9_cp_init_ops(&clear_state, ops);
    CPCHECK(count > 0u && count <= V9X_GFX9_CP_INIT_OP_MAX);

    /* Broadcast first, before anything per instance is written. */
    CPCHECK(ops[0].offset == V9X_GFX9_GRBM_GFX_INDEX &&
            ops[0].keep == 0ul && ops[0].set == 0xe0000000ul);

    op = cp_find(ops, count, 0x098f8ul);
    CPCHECK(op != 0 && cp_apply(op, 0x24000011ul) == 0x24000042ul);
    op = cp_find(ops, count, V9X_GFX9_GRBM_CNTL);
    CPCHECK(op != 0 && cp_apply(op, 0x00000000ul) == 0x000000fful);
    op = cp_find(ops, count, V9X_GFX9_SH_MEM_CONFIG);
    CPCHECK(op != 0 && cp_apply(op, 0x12345678ul) == 0x00000018ul);

    /* An all-ones golden mask is a plain write of the whole value. */
    op = cp_find(ops, count, 0x08bf4ul);
    CPCHECK(op != 0 && op->keep == 0ul && op->set == 0x04040000ul);

    op = cp_find(ops, count, V9X_GFX9_RLC_CSIB_ADDR_LO);
    CPCHECK(op != 0 && op->set == 0x04c03000ul);
    op = cp_find(ops, count, V9X_GFX9_RLC_CSIB_ADDR_HI);
    CPCHECK(op != 0 && op->set == 0xf4ul);
    op = cp_find(ops, count, V9X_GFX9_RLC_CSIB_LENGTH);
    CPCHECK(op != 0 && op->set == 904ul);
}

static void test_gfx9_cp_ring_program(void)
{
    static v9x_u32 program[V9X_GFX9_CP_PROGRAM_DWORDS];
    v9x_u32 nop;

    CPCHECK(v9x_gfx9_cp_ring_program(program) == 0x400ul);

    /* The clear-state stream opens and closes as gfx_v9_0_get_csb_buffer
     * builds it; the ME's last header was its PREAMBLE_CNTL. */
    CPCHECK(program[0] == 0xc0004a00ul && program[1] == 0x20000000ul);
    CPCHECK(program[900] == 0xc0004a00ul && program[901] == 0x30000000ul);
    CPCHECK(program[902] == 0xc0001200ul && program[903] == 0ul);

    /* SET_BASE, the PFP's last header; then the scratch write. */
    CPCHECK(program[904] == 0xc0021100ul && program[905] == 3ul);
    CPCHECK(program[911] == 0xc0017900ul && program[912] == 0x40ul &&
            program[913] == 0xdeadbeeful);

    /* One NOP to the end: count n spans n + 2 dwords. */
    nop = program[914];
    CPCHECK((nop & 0xc000fffful) == 0xc0001000ul);
    CPCHECK(914ul + ((nop >> 16) & 0x3ffful) + 2ul == 0x400ul);
}

/* Phase 1 of docs\plans\ati-cezanne-gfx9-3d.md: with the CP left running,
 * a later scratch test is one SET_UCONFIG_REG appended at the write
 * pointer. The pointer counts on past the ring's end, as Linux's
 * ring->wptr does; only the index into the ring wraps. */
static void test_gfx9_cp_scratch_append(void)
{
    static v9x_u32 ring[V9X_GFX9_CP_RING_DWORDS];
    v9x_u32 index;

    for (index = 0ul; index < V9X_GFX9_CP_RING_DWORDS; ++index) {
        ring[index] = 0x11111111ul;
    }

    /* After the first program: at 400h. */
    CPCHECK(v9x_gfx9_cp_scratch_append(ring, 0x400ul, 0x12345678ul) ==
            0x403ul);
    CPCHECK(ring[0x400] == 0xc0017900ul && ring[0x401] == 0x40ul &&
            ring[0x402] == 0x12345678ul);
    CPCHECK(ring[0x3ff] == 0x11111111ul && ring[0x403] == 0x11111111ul);

    /* Across the end: the last dword, then the first two. */
    CPCHECK(v9x_gfx9_cp_scratch_append(ring, 0x7fful, 0xabcdef01ul) ==
            0x802ul);
    CPCHECK(ring[0x7ff] == 0xc0017900ul && ring[0] == 0x40ul &&
            ring[1] == 0xabcdef01ul);

    /* Many laps on: the pointer is never folded back. */
    CPCHECK(v9x_gfx9_cp_scratch_append(ring, 0x10003ul, 1ul) == 0x10006ul);
    CPCHECK(ring[3] == 0xc0017900ul && ring[5] == 1ul);
}

unsigned int v9x_run_gfx9_cp_tests(void)
{
    test_gfx9_cp_init_ops();
    test_gfx9_cp_ring_program();
    test_gfx9_cp_scratch_append();
    if (cp_failures == 0u) {
        printf("gfx9_cp: ok\n");
    }
    return cp_failures;
}
