#include <stdio.h>
#include <string.h>

#include "velocity9x/intel_hsw_pipe.h"
#include "velocity9x/intel_hsw_3d.h"
#include "velocity9x/intel_gma.h"

static unsigned int failures = 0u;
#define CHECK(e) do { if (!(e)) { \
    printf("FAIL %s:%u: %s\n", __FILE__, (unsigned int)__LINE__, #e); \
    ++failures; } } while (0)

/* The kernel area: V9X_INTEL_HSW_KERNEL_OFF from the state area's start. */
#define KERNELS_AT (V9X_INTEL_HSW_STATE_OFF + V9X_INTEL_HSW_KERNEL_OFF)
#define KERNELS_END \
    (KERNELS_AT + V9X_INTEL_HSW_KERNEL_SLOTS * V9X_INTEL_HSW_KERNEL_SLOT)
#define STATE_END (V9X_INTEL_HSW_STATE_OFF + V9X_INTEL_HSW_STATE_BYTES)

/* Step 4's additions follow the first 128 KB, and the pages the mini-VDD
 * checks cover the whole reserve. */
typedef char test_pipe_assert_vs_after_vertices[
    V9X_INTEL_HSW_VERTEX_OFF + V9X_INTEL_HSW_VERTEX_BYTES <=
        V9X_INTEL_HSW_VS_KERNEL_OFF ? 1 : -1];
typedef char test_pipe_assert_tnl_area[
    V9X_INTEL_HSW_TNL_OFF + V9X_INTEL_HSW_TNL_BYTES <=
        V9X_INTEL_HSW_RESERVE_BYTES &&
    V9X_INTEL_HSW_TNL_BYTES == 2ul * V9X_HSW_PIPE_TNL_BYTES ? 1 : -1];
/* Pixel shaders step 5b: the PS 1.1 kernel cache after the T&L data, to
 * the reserve's end. */
typedef char test_pipe_assert_ps11_cache[
    V9X_INTEL_HSW_TNL_OFF + V9X_INTEL_HSW_TNL_BYTES <=
        V9X_INTEL_HSW_PS11_KERNEL_OFF &&
    V9X_INTEL_HSW_PS11_KERNEL_OFF +
            V9X_INTEL_HSW_PS11_KERNEL_SLOTS * V9X_INTEL_HSW_PS11_KERNEL_SLOT ==
        V9X_HSW_PIPE_EXTRA_OFF ? 1 : -1];
/* 2026-12-17: every slot after the PS kernel cache, to the reserve's end. */
typedef char test_pipe_assert_extra_slots[
    V9X_HSW_PIPE_EXTRA_OFF +
            V9X_HSW_PIPE_SLOTS * V9X_HSW_PIPE_EXTRA_REGION <=
        V9X_INTEL_HSW_RESERVE_BYTES &&
    V9X_HSW_PIPE_EXTRA_TNL + V9X_HSW_PIPE_TNL_BYTES <=
        V9X_HSW_PIPE_EXTRA_REGION ? 1 : -1];
typedef char test_pipe_assert_pages[
    V9X_INTEL_HSW_RESERVE_BYTES == V9X_INTEL_HSW_RESERVE_PAGES * 4096ul ? 1 : -1];

static int disjoint(v9x_u32 a, v9x_u32 a_bytes, v9x_u32 b, v9x_u32 b_bytes)
{
    return a + a_bytes <= b || b + b_bytes <= a;
}

/* Each slot's share of the reserve: inside it, clear of every other slot
 * and of the kernels, and big enough for what goes in it. */
static void test_slot_layout(void)
{
    struct v9x_hsw_pipe_slot s[V9X_HSW_PIPE_SLOTS];
    struct v9x_hsw_pipe_slot probe;
    v9x_u32 index;
    v9x_u32 other;
    /* Read through volatiles: a check of constants alone is folded, and
     * Open Watcom then warns that the failure branch is unreachable. */
    volatile v9x_u32 block = V9X_HSW_PIPE_STATE_BLOCK_BYTES;
    volatile v9x_u32 kernels_end = KERNELS_END;

    CHECK(block >= V9X_HSW_SHADE_STATE_BYTES);
    CHECK(kernels_end <= STATE_END);
    for (index = 0ul; index < V9X_HSW_PIPE_SLOTS; ++index) {
        CHECK(v9x_intel_hsw_pipe_slot(index, &s[index]) == V9X_STATUS_OK);
        CHECK(s[index].index == index);
    }
    CHECK(v9x_intel_hsw_pipe_slot(1ul, 0) == V9X_STATUS_INVALID_ARGUMENT);

    CHECK(s[0].state_off == V9X_HSW_PIPE_EXTRA_OFF);

    for (index = 0ul; index < V9X_HSW_PIPE_SLOTS; ++index) {
        /* The workload wants a page-aligned base and a whole-page size. */
        CHECK((s[index].state_off & 0xffful) == 0ul);
        CHECK((s[index].state_span & 0xffful) == 0ul);
        CHECK(s[index].state_off + s[index].state_span <=
              V9X_INTEL_HSW_RESERVE_BYTES);
        CHECK(s[index].state_span >= V9X_HSW_PIPE_STATE_BLOCK_BYTES);
        /* The per-draw block holds E's layout and stays off the kernels. */
        CHECK(disjoint(s[index].state_off, V9X_HSW_PIPE_STATE_BLOCK_BYTES,
                       KERNELS_AT, KERNELS_END - KERNELS_AT));
        CHECK(s[index].state_off >= V9X_INTEL_HSW_STATE_OFF);
        /* The kernels are where they are today, from the instruction base
         * every batch names: the reserve's start. */
        CHECK(s[index].kernel_base == KERNELS_AT);
        CHECK(s[index].batch_bytes >= V9X_HSW_PIPE_BATCH_BYTES);
        CHECK(s[index].state_area >= V9X_HSW_PIPE_STATE_BLOCK_BYTES);
        CHECK(s[index].vertex_area >= s[index].vertex_bytes);
        CHECK(s[index].vertex_off + s[index].vertex_area <=
              V9X_INTEL_HSW_RESERVE_BYTES);
        CHECK(s[index].vertex_bytes == V9X_HSW_PIPE_VERTEX_BYTES);
        CHECK(s[index].vertex_off + s[index].vertex_bytes <=
              V9X_INTEL_HSW_RESERVE_BYTES);
        CHECK(s[index].tnl_off + s[index].tnl_bytes <=
              V9X_INTEL_HSW_RESERVE_BYTES);
        /* Vertex fetch reads whole 32-byte vertices from a 4-byte base. */
        CHECK((s[index].vertex_off & 0x3ful) == 0ul);
        /* 682 TL triangles a slot, 546 with unit 1's pair: the whole
         * vertex area since 2026-12-17 (it was 298 and 238). */
        CHECK(s[index].vertex_bytes / (3ul * V9X_HSW_TL_VERTEX_BYTES) ==
              682ul);
        CHECK(s[index].vertex_bytes / (3ul * V9X_HSW_TL2_VERTEX_BYTES) ==
              546ul);
        /* T&L segments' state sits in the vertex area's tail, reached from
         * the state base, so the vertices come after the state block. */
        CHECK(s[index].vertex_off > s[index].state_off);
        for (other = 0ul; other < index; ++other) {
            CHECK(disjoint(s[index].state_off, V9X_HSW_PIPE_STATE_BLOCK_BYTES,
                           s[other].state_off,
                           V9X_HSW_PIPE_STATE_BLOCK_BYTES));
            CHECK(disjoint(s[index].batch_off, s[index].batch_bytes,
                           s[other].batch_off, s[other].batch_bytes));
            CHECK(disjoint(s[index].vertex_off, s[index].vertex_bytes,
                           s[other].vertex_off, s[other].vertex_bytes));
            CHECK(disjoint(s[index].tnl_off, s[index].tnl_bytes,
                           s[other].tnl_off, s[other].tnl_bytes));
        }
    }
    for (index = 0ul; index < V9X_HSW_PIPE_SLOTS; ++index) {
        CHECK(s[index].state_off >= V9X_HSW_PIPE_EXTRA_OFF);
    }
    CHECK(V9X_INTEL_HSW_PS11_KERNEL_OFF +
              V9X_INTEL_HSW_PS11_KERNEL_SLOTS * V9X_INTEL_HSW_PS11_KERNEL_SLOT <=
          s[0].state_off);

    /* The low bits, through the wrap. */
    CHECK(v9x_intel_hsw_pipe_slot(V9X_HSW_PIPE_SLOTS, &probe) ==
              V9X_STATUS_OK && probe.index == 0ul);
    CHECK(v9x_intel_hsw_pipe_slot(0xfffffffful, &probe) == V9X_STATUS_OK &&
          probe.index == V9X_HSW_PIPE_SLOTS - 1ul);
    CHECK(v9x_intel_hsw_pipe_slot(0ul - V9X_HSW_PIPE_SLOTS, &probe) ==
              V9X_STATUS_OK && probe.index == 0ul);
}
/* The biggest draw d3d_hsw.c builds - depth test, two texture units,
 * scissor, a full slot of vertices - fits a slot's batch area. */
static void test_largest_batch_fits(void)
{
    static v9x_u32 dw[V9X_HSW_PIPE_BATCH_BYTES / 4ul];
    struct v9x_hsw_pipe_slot slot;
    struct v9x_hsw_batch batch;
    struct v9x_hsw_draw d;
    v9x_u32 base;

    CHECK(v9x_intel_hsw_pipe_slot(1ul, &slot) == V9X_STATUS_OK);
    base = V9X_INTEL_HSW_FALLBACK_RESERVE_OFFSET + slot.state_off;
    memset(&d, 0, sizeof(d));
    d.binding_table = V9X_HSW_SHADE_BINDING_TABLE(0);
    d.kernel = slot.kernel_base +
               (V9X_INTEL_HSW_KERNEL_SLOTS - 1ul) * V9X_INTEL_HSW_KERNEL_SLOT;
    d.vertices = V9X_INTEL_HSW_FALLBACK_RESERVE_OFFSET + slot.vertex_off;
    d.width = 1024u;
    d.height = 768u;
    d.attributes = V9X_HSW_SHADE_ATTRIBUTES;
    d.blend = V9X_HSW_SHADE_BLEND_ALPHA_TEST;
    d.cc = V9X_HSW_SHADE_CC;
    d.sampler = V9X_HSW_SHADE_SAMPLER;
    d.depth_buffer = 0x004a4000ul;
    d.depth_test = V9X_HSW_SHADE_DS_ALWAYS;
    d.tl_vertices = 1u;
    d.vertex_count = 238ul * 3ul;
    d.depth_format = V9X_HSW_DEPTH_D16_UNORM;
    d.depth_pitch = 2048ul;
    d.scissor = 1u;
    d.scissor_x1 = 1023u;
    d.scissor_y1 = 767u;
    d.tl_uv1 = 1u;
    d.indices = 0ul;
    d.index_count = 0ul;
    d.strip = 0u;
    d.cull = V9X_HSW_DRAW_CULL_NONE;
    d.alpha_test = 0u;
    d.depth_offset_constant = 0ul;
    d.depth_offset_scale = 0ul;
    d.stencil_buffer = 0ul;
    d.stencil_pitch = 0ul;
    d.stencil_write = 0u;
    v9x_intel_hsw_batch_init(&batch, dw, V9X_HSW_PIPE_BATCH_BYTES / 4ul);
    CHECK(v9x_intel_hsw_draw_workload(&batch, base, slot.state_span, &d,
                                      V9X_INTEL_HSW_FALLBACK_RESERVE_OFFSET +
                                      V9X_INTEL_HSW_RING_BYTES + 0x30ul,
                                      1ul) == V9X_STATUS_OK);
    CHECK(batch.overflow == 0u);
    /* Room to spare, not a near miss: under half the area. */
    CHECK(batch.used < V9X_HSW_PIPE_BATCH_BYTES / 8ul);
}

static void test_may_write(void)
{
    /* Up to SLOTS - 1 outstanding: the next slot is free. */
    CHECK(v9x_intel_hsw_pipe_may_write(0ul, 0ul) == V9X_TRUE);
    CHECK(v9x_intel_hsw_pipe_may_write(1ul, 0ul) == V9X_TRUE);
    CHECK(v9x_intel_hsw_pipe_may_write(9ul, 8ul) == V9X_TRUE);
    CHECK(v9x_intel_hsw_pipe_may_write(V9X_HSW_PIPE_SLOTS - 1ul, 0ul) ==
          V9X_TRUE);
    /* SLOTS outstanding: sequence 0 is still in the slot sequence SLOTS
     * needs. */
    CHECK(v9x_intel_hsw_pipe_may_write(V9X_HSW_PIPE_SLOTS, 0ul) == V9X_FALSE);
    CHECK(v9x_intel_hsw_pipe_may_write(V9X_HSW_PIPE_SLOTS + 3ul, 3ul) ==
          V9X_FALSE);
    CHECK(v9x_intel_hsw_pipe_may_write(V9X_HSW_PIPE_SLOTS + 3ul, 4ul) ==
          V9X_TRUE);
    /* Through the wrap. */
    CHECK(v9x_intel_hsw_pipe_may_write(0ul, 0xfffffffful) == V9X_TRUE);
    CHECK(v9x_intel_hsw_pipe_may_write(V9X_HSW_PIPE_SLOTS - 2ul,
                                       0xfffffffful) == V9X_TRUE);
    CHECK(v9x_intel_hsw_pipe_may_write(V9X_HSW_PIPE_SLOTS - 1ul,
                                       0xfffffffful) == V9X_FALSE);
    /* A done ahead of sent is a corrupted page, never a free slot. */
    CHECK(v9x_intel_hsw_pipe_may_write(3ul, 4ul) == V9X_FALSE);
    CHECK(v9x_intel_hsw_pipe_may_write(0ul, 1ul) == V9X_FALSE);
    CHECK(v9x_intel_hsw_pipe_idle(7ul, 7ul) == V9X_TRUE);
    CHECK(v9x_intel_hsw_pipe_idle(8ul, 7ul) == V9X_FALSE);
    CHECK(v9x_intel_hsw_pipe_idle(0ul, 0xfffffffful) == V9X_FALSE);
    CHECK(v9x_intel_hsw_pipe_idle(0ul, 0ul) == V9X_TRUE);
}

/*
 * Which draws wait for their own sequence. The hazard is a draw into the
 * buffer GDI and the software cursor write with the CPU, which is the GDI
 * primary from offset 0; only while GDI may draw. A GL back buffer past it
 * runs on, which is what Quake 3's 70 % of wall time in flush waits was
 * (the HD 4600, 2026-10-23).
 */
static void test_draw_waits(void)
{
    /* 1024x768x32: the primary is 4096 * 768 = 0x300000 bytes. */
    const v9x_u32 primary = 0x300000ul;

    /* GDI may draw: on the primary, or a window on it, waits. */
    CHECK(v9x_intel_hsw_pipe_draw_waits(V9X_TRUE, 0ul, 4096ul, 768ul,
                                        primary) == V9X_TRUE);
    CHECK(v9x_intel_hsw_pipe_draw_waits(V9X_TRUE, 4096ul * 100ul + 400ul,
                                        4096ul, 480ul, primary) == V9X_TRUE);
    /* Its last row. */
    CHECK(v9x_intel_hsw_pipe_draw_waits(V9X_TRUE, primary - 4096ul, 4096ul,
                                        1ul, primary) == V9X_TRUE);
    /* A back buffer past the primary runs on: the Quake 3 case (target
     * 0x300000 in the snapshot of report V9X-WM1C1K). */
    CHECK(v9x_intel_hsw_pipe_draw_waits(V9X_TRUE, primary, 4096ul, 768ul,
                                        primary) == V9X_FALSE);
    CHECK(v9x_intel_hsw_pipe_draw_waits(V9X_TRUE, 0x00781000ul, 4096ul,
                                        768ul, primary) == V9X_FALSE);
    /* In exclusive mode with its own buffers shown, nothing waits, the
     * primary included (a flip chain's front is offset 0). */
    CHECK(v9x_intel_hsw_pipe_draw_waits(V9X_FALSE, 0ul, 4096ul, 768ul,
                                        primary) == V9X_FALSE);
    /* A primary of unknown size: every draw waits, as before. */
    CHECK(v9x_intel_hsw_pipe_draw_waits(V9X_TRUE, 0x00781000ul, 4096ul,
                                        768ul, 0ul) == V9X_TRUE);
    /* An extent that wraps 32 bits cannot be placed: it waits. */
    CHECK(v9x_intel_hsw_pipe_draw_waits(V9X_TRUE, 0xfff00000ul, 4096ul,
                                        768ul, primary) == V9X_TRUE);
}

/*
 * Two processes submitting in turn, from just below the wrap: each submit
 * waits until may_write says yes (a GPU retiring one sequence a step), and
 * no slot is ever written while the sequence last submitted from it is
 * outstanding. The sequence is the shared one, so which process submits
 * does not matter, which is the point.
 */
static void test_two_processes_interleave(void)
{
    struct v9x_hsw_pipe_slot slot;
    v9x_u32 sent = 0xfffffff0ul;
    v9x_u32 done = 0xfffffff0ul;
    v9x_u32 last_in_slot[V9X_HSW_PIPE_SLOTS];
    int used[V9X_HSW_PIPE_SLOTS];
    unsigned int step;
    unsigned int waits = 0u;

    memset(last_in_slot, 0, sizeof(last_in_slot));
    memset(used, 0, sizeof(used));
    for (step = 0u; step < 64u; ++step) {
        /* Process A on even steps, B on odd; B is slower, so the GPU
         * catches up a sequence before B's submit half the time. */
        if ((step & 3u) == 3u && done != sent) {
            ++done;
        }
        /* Bounded: the GPU here retires at most what was sent, so a
         * may_write that never says yes is a failure, not a hang. */
        while (v9x_intel_hsw_pipe_may_write(sent, done) != V9X_TRUE &&
               done != sent) {
            ++done;
            ++waits;
        }
        CHECK(v9x_intel_hsw_pipe_may_write(sent, done) == V9X_TRUE);
        CHECK(v9x_intel_hsw_pipe_slot(sent + 1ul, &slot) == V9X_STATUS_OK);
        if (used[slot.index]) {
            /* Its previous user has been stored back. */
            CHECK((v9x_s32)(done - last_in_slot[slot.index]) >= 0);
        }
        used[slot.index] = 1;
        last_in_slot[slot.index] = sent + 1ul;
        ++sent;
        CHECK((v9x_u32)(sent - done) <= V9X_HSW_PIPE_SLOTS);
    }
    CHECK(used[0] && used[1] && used[V9X_HSW_PIPE_SLOTS - 1ul]);
    (void)waits;
}

static void base_desc(struct v9x_hsw_ps_desc *desc)
{
    memset(desc, 0, sizeof(*desc));
    desc->stage0 = 2u;
    desc->stage1 = 0u;
    desc->specular = 1u;
}

static void test_kernel_signature(void)
{
    struct v9x_hsw_ps_desc a;
    struct v9x_hsw_ps_desc b;
    v9x_u32 sa[V9X_HSW_PIPE_SIG_DWORDS];
    v9x_u32 sb[V9X_HSW_PIPE_SIG_DWORDS];
    v9x_u32 zero[V9X_HSW_PIPE_SIG_DWORDS];
    volatile v9x_u32 table_start = V9X_HSW_PIPE_SIG_STATUS_DWORD;

    memset(zero, 0, sizeof(zero));
    base_desc(&a);
    base_desc(&b);
    v9x_intel_hsw_pipe_kernel_sig(&a, sa);
    v9x_intel_hsw_pipe_kernel_sig(&b, sb);
    CHECK(v9x_intel_hsw_pipe_kernel_sig_equal(sa, sb) == V9X_TRUE);
    /* The zeroed page a ring open leaves matches nothing. */
    CHECK((sa[0] & V9X_HSW_PIPE_SIG_VALID) != 0ul);
    CHECK(v9x_intel_hsw_pipe_kernel_sig_equal(sa, zero) == V9X_FALSE);
    memset(&a, 0, sizeof(a));
    v9x_intel_hsw_pipe_kernel_sig(&a, sa);
    CHECK(v9x_intel_hsw_pipe_kernel_sig_equal(sa, zero) == V9X_FALSE);

    /* Without fog, a stale fog colour is not a difference: the builder
     * does not read it. */
    base_desc(&a);
    base_desc(&b);
    b.fog_rgb[1] = 0x3f000000ul;
    v9x_intel_hsw_pipe_kernel_sig(&a, sa);
    v9x_intel_hsw_pipe_kernel_sig(&b, sb);
    CHECK(v9x_intel_hsw_pipe_kernel_sig_equal(sa, sb) == V9X_TRUE);
    CHECK(sb[1] == 0ul && sb[2] == 0ul && sb[3] == 0ul);

    /* With fog it is: the case the slot index cannot see. */
    a.fog = 1u;
    b.fog = 1u;
    v9x_intel_hsw_pipe_kernel_sig(&a, sa);
    v9x_intel_hsw_pipe_kernel_sig(&b, sb);
    CHECK(v9x_intel_hsw_pipe_kernel_sig_equal(sa, sb) == V9X_FALSE);
    b.fog_rgb[1] = 0ul;
    v9x_intel_hsw_pipe_kernel_sig(&b, sb);
    CHECK(v9x_intel_hsw_pipe_kernel_sig_equal(sa, sb) == V9X_TRUE);

    /* Every other field. */
    base_desc(&b);
    b.stage0 = 3u;
    v9x_intel_hsw_pipe_kernel_sig(&b, sb);
    base_desc(&a);
    v9x_intel_hsw_pipe_kernel_sig(&a, sa);
    CHECK(v9x_intel_hsw_pipe_kernel_sig_equal(sa, sb) == V9X_FALSE);
    base_desc(&b);
    b.stage1 = 1u;
    v9x_intel_hsw_pipe_kernel_sig(&b, sb);
    CHECK(v9x_intel_hsw_pipe_kernel_sig_equal(sa, sb) == V9X_FALSE);
    base_desc(&b);
    b.specular = 0u;
    v9x_intel_hsw_pipe_kernel_sig(&b, sb);
    CHECK(v9x_intel_hsw_pipe_kernel_sig_equal(sa, sb) == V9X_FALSE);
    base_desc(&b);
    b.fog = 1u;
    v9x_intel_hsw_pipe_kernel_sig(&b, sb);
    CHECK(v9x_intel_hsw_pipe_kernel_sig_equal(sa, sb) == V9X_FALSE);

    /* The colour key, black included, is a difference; so are two keys,
     * and each lands in the slot of the two-unit kernel beside its own, so
     * a scene that mixes keyed and unkeyed draws rewrites neither. */
    base_desc(&a);
    base_desc(&b);
    b.color_key = V9X_HSW_PS_KEY(V9X_HSW_PS_KEY_565, 0ul);
    v9x_intel_hsw_pipe_kernel_sig(&a, sa);
    v9x_intel_hsw_pipe_kernel_sig(&b, sb);
    CHECK(v9x_intel_hsw_pipe_kernel_sig_equal(sa, sb) == V9X_FALSE);
    CHECK(v9x_intel_hsw_pipe_kernel_slot(&a) !=
          v9x_intel_hsw_pipe_kernel_slot(&b));
    a.color_key = V9X_HSW_PS_KEY(V9X_HSW_PS_KEY_565, 0x07e0ul);
    v9x_intel_hsw_pipe_kernel_sig(&a, sa);
    CHECK(v9x_intel_hsw_pipe_kernel_sig_equal(sa, sb) == V9X_FALSE);

    /* The table fits the status page beside the sequences and the crumb
     * (volatile for the same reason as in test_slot_layout). */
    CHECK(table_start * 4ul > 0x38ul);
    CHECK((table_start + V9X_INTEL_HSW_KERNEL_SLOTS *
           V9X_HSW_PIPE_SIG_DWORDS) * 4ul <= 0x1000ul);
}

/*
 * The render ring with one six-dword submission outstanding, through Gen3's
 * planner (the plan's "ring space"): a wrap pads only what the engine has
 * passed, an exact fit ends at 0, and a ring the engine has not drained is
 * refused rather than overwritten.
 */
static void test_ring_with_one_outstanding(void)
{
    struct v9x_i9xx_ring_plan plan;

    /* 24 bytes outstanding ending at 4080; 16 left before the end. */
    CHECK(v9x_i9xx_ring_plan(4056ul, 4080ul, V9X_INTEL_HSW_RING_BYTES, 6ul,
                             &plan) == V9X_STATUS_OK);
    CHECK(plan.pad_dwords == 4ul && plan.command_tail == 0ul &&
          plan.next_tail == 24ul);

    /* Exactly 24 bytes left: no padding, the tail wraps to 0. */
    CHECK(v9x_i9xx_ring_plan(4048ul, 4072ul, V9X_INTEL_HSW_RING_BYTES, 6ul,
                             &plan) == V9X_STATUS_OK);
    CHECK(plan.pad_dwords == 0ul && plan.command_tail == 4072ul &&
          plan.next_tail == 0ul);

    /* The padding would reach the head the engine is still behind. */
    CHECK(v9x_i9xx_ring_plan(8ul, 4080ul, V9X_INTEL_HSW_RING_BYTES, 6ul,
                             &plan) == V9X_STATUS_INSUFFICIENT_MEMORY);
    /* An idle ring, as today. */
    CHECK(v9x_i9xx_ring_plan(96ul, 96ul, V9X_INTEL_HSW_RING_BYTES, 6ul,
                             &plan) == V9X_STATUS_OK);
    CHECK(plan.command_tail == 96ul && plan.next_tail == 120ul);
}

/*
 * Every pixel-shader description the builder accepts builds within a kernel
 * slot, and each has a slot of its own. 3DMark 2001 SE on the 4570 refused
 * 4,979 batches because specular with fog needs 112 dwords and a 512-byte
 * slot held 96 (2026-10-20); a refused batch draws nothing.
 */
static void test_every_kernel_fits(void)
{
    static v9x_u32 words[V9X_HSW_PIPE_KERNEL_DWORDS];
    static int taken[V9X_INTEL_HSW_KERNEL_SLOTS];
    struct v9x_hsw_ps_desc desc;
    unsigned int s0;
    unsigned int s1;
    unsigned int spec;
    unsigned int fog;
    v9x_u32 used;
    v9x_u32 slot;
    v9x_u32 index;

    for (index = 0ul; index < V9X_INTEL_HSW_KERNEL_SLOTS; ++index) {
        taken[index] = 0;
    }
    for (s0 = 0u; s0 <= V9X_HSW_PS_MODULATE_TEXALPHA; ++s0) {
        for (s1 = 0u; s1 <= V9X_HSW_PS_MODULATE_TEX1; ++s1) {
            for (spec = 0u; spec <= 1u; ++spec) {
                for (fog = 0u; fog <= 1u; ++fog) {
                    memset(&desc, 0, sizeof(desc));
                    desc.stage0 = (v9x_u8)s0;
                    desc.stage1 = (v9x_u8)s1;
                    desc.specular = (v9x_u8)spec;
                    desc.fog = (v9x_u8)fog;
                    desc.fog_rgb[0] = 0x3f000000ul;
                    used = 0ul;
                    CHECK(v9x_intel_hsw_ps_kernel_build(
                              words, V9X_HSW_PIPE_KERNEL_DWORDS, &desc,
                              &used) == V9X_STATUS_OK);
                    slot = v9x_intel_hsw_pipe_kernel_slot(&desc);
                    CHECK(slot < V9X_INTEL_HSW_KERNEL_SLOTS);
                    if (slot < V9X_INTEL_HSW_KERNEL_SLOTS) {
                        CHECK(taken[slot] == 0);
                        taken[slot] = 1;
                    }
                }
            }
        }
    }
}

/*
 * Every one-unit kernel with a colour key builds within a slot on Haswell
 * and, with the header's pixel mask, on Ivy Bridge. Sandy Bridge's sends
 * take more instructions: its MODULATE with specular and fog, 43 of them,
 * does not fit, and a keyed draw of it stays refused.
 */
static void test_keyed_kernels_fit(void)
{
    static v9x_u32 words[V9X_HSW_PIPE_KERNEL_DWORDS];
    struct v9x_hsw_ps_desc desc;
    unsigned int s0;
    unsigned int flags;
    v9x_u32 used;

    for (s0 = V9X_HSW_PS_TEXTURE; s0 <= V9X_HSW_PS_STAGE0_LAST; ++s0) {
        if (s0 >= V9X_HSW_PS_STAGE0_OPS(V9X_HSW_PS_OP_DECALALPHA, 0u) &&
            s0 <= V9X_HSW_PS_STAGE0_OPS(V9X_HSW_PS_OP_DECALALPHA, 2u)) {
            continue; /* no one-unit draw maps to it (d3d_hsw.c) */
        }
        for (flags = 0u; flags < 8u; ++flags) {
            memset(&desc, 0, sizeof(desc));
            desc.stage0 = (v9x_u8)s0;
            desc.specular = (v9x_u8)(flags & 1u);
            desc.fog = (v9x_u8)((flags >> 1) & 1u);
            desc.kill_by_mask = (v9x_u8)(flags >> 2);
            desc.color_key = V9X_HSW_PS_KEY(V9X_HSW_PS_KEY_565, 0ul);
            used = 0ul;
            CHECK(v9x_intel_hsw_ps_kernel_build(
                      words, V9X_HSW_PIPE_KERNEL_DWORDS, &desc, &used) ==
                  V9X_STATUS_OK);
        }
    }
    memset(&desc, 0, sizeof(desc));
    desc.stage0 = V9X_HSW_PS_MODULATE;
    desc.color_key = V9X_HSW_PS_KEY(V9X_HSW_PS_KEY_565, 0ul);
    desc.specular = 1u;
    CHECK(v9x_intel_snb_ps_kernel_build(words, V9X_HSW_PIPE_KERNEL_DWORDS,
                                        &desc, &used) == V9X_STATUS_OK);
    desc.fog = 1u;
    CHECK(v9x_intel_snb_ps_kernel_build(words, V9X_HSW_PIPE_KERNEL_DWORDS,
                                        &desc, &used) ==
          V9X_STATUS_INVALID_ARGUMENT);
}

/* Instructions a general combine's colour op takes per component: one,
 * DECALALPHA four, MODULATE2X two (a mul and a saturated add), INPUT one
 * at stage 0 (the diffuse moved to the output) and none at stage 1, whose
 * input is already the output. */
static unsigned int v9x_test_colour_cost(unsigned int op, unsigned int stage)
{
    if (op == V9X_HSW_PS_OP_DECALALPHA) {
        return 4u;
    }
    if (op == V9X_HSW_PS_OP_MODULATE2X) {
        return 2u;
    }
    if (op == V9X_HSW_PS_OP_INPUT) {
        return stage == 0u ? 1u : 0u;
    }
    return 1u;
}

/*
 * The instructions a kernel takes, counted from hsw_eu.c's generator: the
 * write; the diffuse plns unless stage 0 is TEXTURE; two plns and a sample
 * per texture; fog's pln and three add-mul-adds; specular's three plns and
 * three adds; stage 0's four (a named code) or three colour ops and an
 * alpha instruction (general); stage 1's three colour ops and an alpha
 * instruction unless it keeps its input, which it already holds.
 */
static unsigned int v9x_test_kernel_instructions(unsigned int s0,
                                                 unsigned int s1,
                                                 unsigned int flags)
{
    unsigned int n = 1u + 3u + 3u;

    if (s0 != V9X_HSW_PS_TEXTURE) {
        n += 4u;
    }
    if ((flags & 2u) != 0u) {
        n += 10u;
    }
    if ((flags & 1u) != 0u) {
        n += 6u;
    }
    if (s0 >= V9X_HSW_PS_OPS_FIRST0) {
        n += 3u * v9x_test_colour_cost((s0 - V9X_HSW_PS_OPS_FIRST0) / 3u,
                                       0u) +
             1u;
    } else {
        n += 4u;
    }
    n += 3u * v9x_test_colour_cost((s1 - V9X_HSW_PS_OPS_FIRST1) / 3u, 1u);
    if ((s1 - V9X_HSW_PS_OPS_FIRST1) % 3u != V9X_HSW_PS_AOP_INPUT) {
        n += 1u;
    }
    return n;
}

/*
 * The general combines of the second Direct3D stage: every pair of a
 * stage-0 code (named or general) and a general stage-1 code builds inside
 * a kernel slot, lands in one of the 48 slots, and has a signature of its
 * own, since several now share a slot - except a kernel past the slot's
 * 160 dwords (40 instructions), which is refused (the core then draws that
 * batch's stage 0 alone, counted). Before MODULATE2X those were DECALALPHA
 * in both stages beside fog or specular, or in one beside both unless
 * stage 0 is TEXTURE, which reads no diffuse colour; the count below gives
 * the same answer for them, and MODULATE2X beside DECALALPHA and fog, or
 * in both stages beside fog and specular, overflows too.
 */
static void test_general_kernels_fit(void)
{
    struct v9x_hsw_ps_desc desc;
    struct v9x_hsw_ps_desc other;
    v9x_u32 words[V9X_HSW_PIPE_KERNEL_DWORDS];
    v9x_u32 sig[V9X_HSW_PIPE_SIG_DWORDS];
    v9x_u32 sig_other[V9X_HSW_PIPE_SIG_DWORDS];
    v9x_u32 used;
    unsigned int s0;
    unsigned int s1;
    unsigned int flags;
    int overflows;

    for (s0 = 1u; s0 <= V9X_HSW_PS_STAGE0_LAST; ++s0) {
        for (s1 = V9X_HSW_PS_OPS_FIRST1; s1 <= V9X_HSW_PS_STAGE1_LAST;
             ++s1) {
            for (flags = 0u; flags < 4u; ++flags) {
                memset(&desc, 0, sizeof(desc));
                desc.stage0 = (v9x_u8)s0;
                desc.stage1 = (v9x_u8)s1;
                desc.specular = (v9x_u8)(flags & 1u);
                desc.fog = (v9x_u8)(flags >> 1);
                desc.fog_rgb[0] = 0x3f000000ul;
                used = 0ul;
                overflows = v9x_test_kernel_instructions(s0, s1, flags) *
                                4u > V9X_HSW_PIPE_KERNEL_DWORDS;
                CHECK(v9x_intel_hsw_ps_kernel_build(
                          words, V9X_HSW_PIPE_KERNEL_DWORDS, &desc, &used) ==
                      (overflows ? V9X_STATUS_INVALID_ARGUMENT
                                 : V9X_STATUS_OK));
                CHECK(overflows ||
                      used == v9x_test_kernel_instructions(s0, s1, flags) *
                                  4ul);
                CHECK(v9x_intel_hsw_pipe_kernel_slot(&desc) <
                      V9X_INTEL_HSW_KERNEL_SLOTS);
                other = desc;
                other.stage1 = (v9x_u8)(s1 == V9X_HSW_PS_OPS_FIRST1
                                            ? s1 + 1u : V9X_HSW_PS_OPS_FIRST1);
                v9x_intel_hsw_pipe_kernel_sig(&desc, sig);
                v9x_intel_hsw_pipe_kernel_sig(&other, sig_other);
                CHECK(v9x_intel_hsw_pipe_kernel_slot(&desc) ==
                      v9x_intel_hsw_pipe_kernel_slot(&other));
                CHECK(!v9x_intel_hsw_pipe_kernel_sig_equal(sig, sig_other));
            }
        }
    }
}

unsigned int v9x_run_intel_hsw_pipe_tests(void)
{
    failures = 0u;
    test_general_kernels_fit();
    test_slot_layout();
    test_largest_batch_fits();
    test_may_write();
    test_draw_waits();
    test_two_processes_interleave();
    test_kernel_signature();
    test_ring_with_one_outstanding();
    test_every_kernel_fits();
    test_keyed_kernels_fit();
    return failures;
}
