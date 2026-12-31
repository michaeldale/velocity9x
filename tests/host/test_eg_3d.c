#include <stdio.h>
#include <string.h>

#include "velocity9x/eg_3d.h"

static unsigned int failures = 0u;
#define CHECK(e) do { if (!(e)) { \
    printf("FAIL %s:%u: %s\n", __FILE__, (unsigned int)__LINE__, #e); \
    ++failures; } } while (0)

#define BUFFER_DWORDS 1024u
static v9x_u32 buffer[BUFFER_DWORDS];

/* A type-3 header's opcode and body length. */
static v9x_u32 op_of(v9x_u32 header)
{
    return (header >> 8) & 0xfful;
}

static v9x_u32 body_of(v9x_u32 header)
{
    return ((header >> 16) & 0x3ffful) + 1ul;
}

/*
 * Walks a stream packet by packet: every dword is a type-3 header whose
 * body lies inside the stream, or a type-2 pad. A miscounted packet throws
 * the walk off its headers and fails here, which is the check the Phase 3
 * stray write called for.
 */
static int walks(const v9x_u32 *dwords, v9x_u32 count)
{
    v9x_u32 at = 0ul;

    while (at < count) {
        if (dwords[at] == V9X_EG_PACKET2) {
            ++at;
            continue;
        }
        if ((dwords[at] >> 30) != 3ul) {
            return 0;
        }
        at += 1ul + body_of(dwords[at]);
    }
    return at == count;
}

/* The index of the first SET_*_REG packet writing reg, or count. */
static v9x_u32 find_reg(const v9x_u32 *dwords, v9x_u32 count, v9x_u32 reg)
{
    v9x_u32 at = 0ul;
    v9x_u32 start;

    while (at < count) {
        if (dwords[at] == V9X_EG_PACKET2) {
            ++at;
            continue;
        }
        start = 0xfffffffful;
        if (op_of(dwords[at]) == V9X_EG_P3_SET_CONTEXT_REG) {
            start = V9X_EG_SET_CONTEXT_START;
        } else if (op_of(dwords[at]) == V9X_EG_P3_SET_CONFIG_REG) {
            start = V9X_EG_SET_CONFIG_START;
        }
        if (start != 0xfffffffful &&
            reg >= start + dwords[at + 1ul] * 4ul &&
            reg < start + (dwords[at + 1ul] + body_of(dwords[at]) - 1ul) *
                          4ul) {
            return at;
        }
        at += 1ul + body_of(dwords[at]);
    }
    return count;
}

/* The value a stream last gives reg, or 0xdeadbeef if none. */
static v9x_u32 reg_value(const v9x_u32 *dwords, v9x_u32 count, v9x_u32 reg)
{
    v9x_u32 at = find_reg(dwords, count, reg);
    v9x_u32 start;

    if (at == count) {
        return 0xdeadbeeful;
    }
    start = op_of(dwords[at]) == V9X_EG_P3_SET_CONTEXT_REG ?
            V9X_EG_SET_CONTEXT_START : V9X_EG_SET_CONFIG_START;
    return dwords[at + 2ul + (reg - start) / 4ul - dwords[at + 1ul]];
}

static void test_packets(void)
{
    struct v9x_eg_pm4 stream;
    v9x_u32 values[8];
    v9x_u32 index;

    for (index = 0ul; index < 8ul; ++index) {
        values[index] = index;
    }
    v9x_eg_pm4_begin(&stream, buffer, BUFFER_DWORDS);
    /* Eight registers: a count of 8 in the header, offset then values. */
    v9x_eg_pm4_set_context(&stream, 0x28040ul, values, 8ul);
    CHECK(stream.count == 10ul);
    CHECK(buffer[0] == 0xc0086900ul && buffer[1] == 0x10ul);
    CHECK(buffer[9] == 7ul);
    /* The probe's single config write. */
    v9x_eg_pm4_set_config1(&stream, V9X_EG_SCRATCH_REG0, 0x3d3d3d3dul);
    CHECK(buffer[10] == 0xc0016800ul && buffer[11] == 0x140ul &&
          buffer[12] == 0x3d3d3d3dul);
    CHECK(walks(buffer, stream.count));
    CHECK(stream.overflow == 0ul);
    /* Out of the packet's range, misaligned, or empty: nothing written. */
    v9x_eg_pm4_set_context(&stream, V9X_EG_SCRATCH_REG0, values, 1ul);
    CHECK(stream.overflow == 1ul && stream.count == 13ul);
    stream.overflow = 0ul;
    v9x_eg_pm4_set_config(&stream, 0x8002ul, values, 1ul);
    CHECK(stream.overflow == 1ul && stream.count == 13ul);
    stream.overflow = 0ul;
    v9x_eg_pm4_set_context(&stream, 0x28000ul, values, 0ul);
    CHECK(stream.overflow == 1ul && stream.count == 13ul);
    /* Padding to the CP's 16-dword fetch. */
    stream.overflow = 0ul;
    v9x_eg_pm4_pad(&stream);
    CHECK(stream.count == 16ul && buffer[15] == V9X_EG_PACKET2);
    /* Capacity: past it, overflow and no write. */
    v9x_eg_pm4_begin(&stream, buffer, 2ul);
    v9x_eg_pm4_set_config1(&stream, V9X_EG_SCRATCH_REG0, 1ul);
    CHECK(stream.overflow == 1ul && stream.count == 2ul);
    /* A full surface sync and one of 300 bytes at 1000h. */
    v9x_eg_pm4_begin(&stream, buffer, BUFFER_DWORDS);
    v9x_eg_pm4_surface_sync(&stream, V9X_EG_SYNC_CB_ACTION, 0xfffffffful,
                            0ul, 0ul);
    v9x_eg_pm4_surface_sync(&stream, V9X_EG_SYNC_TC_ACTION, 300ul, 0ul,
                            0x1000ul);
    CHECK(buffer[0] == 0xc0034300ul && buffer[2] == 0xfffffffful &&
          buffer[3] == 0ul && buffer[4] == 10ul);
    CHECK(buffer[7] == 2ul && buffer[8] == 0x10ul);
    /* M-D7TFW4's Caicos: CP_COHER_BASE is the 40-bit address >> 8, bits
     * 39:32 in its top byte. */
    v9x_eg_pm4_begin(&stream, buffer, BUFFER_DWORDS);
    v9x_eg_pm4_surface_sync(&stream, V9X_EG_SYNC_TC_ACTION, 300ul, 0x0ful,
                            0x1000ul);
    CHECK(buffer[2] == 2ul && buffer[3] == 0x0f000010ul);
}

static void test_cp_streams(void)
{
    struct v9x_eg_pm4 stream;

    v9x_eg_pm4_begin(&stream, buffer, BUFFER_DWORDS);
    v9x_eg_3d_me_initialize(&stream, V9X_EG_CHIP_CEDAR);
    CHECK(stream.count == V9X_EG_ME_INITIALIZE_DWORDS);
    CHECK(buffer[0] == 0xc0054400ul && buffer[3] == 3ul &&
          buffer[4] == 0x10000ul);
    /* Juniper has 8 hardware contexts (evergreen_gpu_init). */
    v9x_eg_pm4_begin(&stream, buffer, BUFFER_DWORDS);
    v9x_eg_3d_me_initialize(&stream, V9X_EG_CHIP_JUNIPER);
    CHECK(stream.count == V9X_EG_ME_INITIALIZE_DWORDS && buffer[3] == 7ul);
    v9x_eg_pm4_begin(&stream, buffer, BUFFER_DWORDS);
    v9x_eg_3d_me_initialize(&stream, V9X_EG_CHIP_CAICOS);
    CHECK(buffer[3] == 3ul);
    /* Redwood has Juniper's 8. */
    v9x_eg_pm4_begin(&stream, buffer, BUFFER_DWORDS);
    v9x_eg_3d_me_initialize(&stream, V9X_EG_CHIP_REDWOOD);
    CHECK(stream.count == V9X_EG_ME_INITIALIZE_DWORDS && buffer[3] == 7ul);
    /* Turks has 8 too (evergreen_gpu_init, CHIP_TURKS). */
    v9x_eg_pm4_begin(&stream, buffer, BUFFER_DWORDS);
    v9x_eg_3d_me_initialize(&stream, V9X_EG_CHIP_TURKS);
    CHECK(stream.count == V9X_EG_ME_INITIALIZE_DWORDS && buffer[3] == 7ul);

    /* The preamble as V9XEG3D sent it: the default context (227 dwords)
     * between BEGIN and END_CLEAR_STATE, then 18 more. */
    v9x_eg_pm4_begin(&stream, buffer, BUFFER_DWORDS);
    v9x_eg_3d_preamble(&stream);
    CHECK(stream.overflow == 0ul && walks(buffer, stream.count));
    CHECK(buffer[0] == 0xc0004a00ul && buffer[1] == 0x20000000ul);
    CHECK(buffer[2] == 0xc0016900ul && buffer[3] == 0x23bul);
    CHECK(buffer[229] == 0xc0004a00ul && buffer[230] == 0x30000000ul);
    CHECK(buffer[231] == 0xc0001200ul);
    CHECK(buffer[233] == 0xc0026f00ul && buffer[237] == 0xc0036f00ul &&
          buffer[238] == 0xbc4ul);
    CHECK(stream.count == 246ul);
    CHECK(buffer[242] == 0xc0026900ul && buffer[243] == 0x316ul &&
          buffer[244] == 0xeul && buffer[245] == 0x10ul);

    /* set_default_state: 35 dwords of packets, then the 227. */
    v9x_eg_pm4_begin(&stream, buffer, BUFFER_DWORDS);
    v9x_eg_3d_default_state(&stream, V9X_EG_CHIP_CEDAR);
    CHECK(stream.overflow == 0ul && walks(buffer, stream.count));
    CHECK(stream.count == 35ul + 227ul);
    CHECK(buffer[0] == 0xc0001200ul);
    CHECK(buffer[2] == 0xc0016800ul && buffer[3] == 0x363ul);
    CHECK(buffer[5] == 0xc0016800ul && buffer[6] == 0x38bul &&
          buffer[7] == 0x10001000ul);
    CHECK(buffer[8] == 0xc00b6800ul && buffer[9] == 0x300ul &&
          buffer[10] == 0xe4000002ul && buffer[11] == 0x402e005dul);
    CHECK(buffer[16] == 0x10101060ul && buffer[17] == 0x00001010ul);
    CHECK(buffer[21] == 0xc0012800ul && buffer[22] == 0x80000000ul);
    CHECK(buffer[24] == 0xc0026f00ul);
    CHECK(buffer[28] == 0xc0036e00ul && buffer[30] == 0x12ul);
    CHECK(buffer[33] == 0xc0001800ul && buffer[34] == 1ul);
    CHECK(buffer[35] == 0xc0016900ul && buffer[36] == 0x23bul);

    /* Caicos: Linux 3.9's set_default_state gives the PS 128 threads and
     * every other stage 10; the rest is Cedar's. */
    v9x_eg_pm4_begin(&stream, buffer, BUFFER_DWORDS);
    v9x_eg_3d_default_state(&stream, V9X_EG_CHIP_CAICOS);
    CHECK(stream.overflow == 0ul && stream.count == 35ul + 227ul);
    CHECK(buffer[10] == 0xe4000002ul && buffer[11] == 0x402e005dul);
    CHECK(buffer[16] == 0x0a0a0a80ul && buffer[17] == 0x00000a0aul);

    /* Juniper: the vertex cache on (SQ_CONFIG bit 0), 128 PS threads and 20
     * for every other stage, 85 stack entries each (Linux 3.9's
     * set_default_state, CHIP_JUNIPER); the GPR split is Cedar's. */
    v9x_eg_pm4_begin(&stream, buffer, BUFFER_DWORDS);
    v9x_eg_3d_default_state(&stream, V9X_EG_CHIP_JUNIPER);
    CHECK(stream.overflow == 0ul && stream.count == 35ul + 227ul);
    CHECK(buffer[10] == 0xe4000003ul && buffer[11] == 0x402e005dul);
    CHECK(buffer[16] == 0x14141480ul && buffer[17] == 0x00001414ul);
    CHECK(buffer[18] == 0x00550055ul && buffer[19] == 0x00550055ul &&
          buffer[20] == 0x00550055ul);

    /* Redwood: Juniper's vertex cache and threads with 42 stack entries a
     * stage (Linux 3.9's set_default_state, CHIP_REDWOOD). */
    v9x_eg_pm4_begin(&stream, buffer, BUFFER_DWORDS);
    v9x_eg_3d_default_state(&stream, V9X_EG_CHIP_REDWOOD);
    CHECK(stream.overflow == 0ul && stream.count == 35ul + 227ul);
    CHECK(buffer[10] == 0xe4000003ul && buffer[11] == 0x402e005dul);
    CHECK(buffer[16] == 0x14141480ul && buffer[17] == 0x00001414ul);
    CHECK(buffer[18] == 0x002a002aul && buffer[19] == 0x002a002aul &&
          buffer[20] == 0x002a002aul);

    /* Turks: Linux 3.9's set_default_state for CHIP_TURKS is Redwood's
     * case value for value (vertex cache on, 128 PS threads, 20 for the
     * others, 42 stack entries a stage). */
    v9x_eg_pm4_begin(&stream, buffer, BUFFER_DWORDS);
    v9x_eg_3d_default_state(&stream, V9X_EG_CHIP_TURKS);
    CHECK(stream.overflow == 0ul && stream.count == 35ul + 227ul);
    CHECK(buffer[10] == 0xe4000003ul && buffer[11] == 0x402e005dul);
    CHECK(buffer[16] == 0x14141480ul && buffer[17] == 0x00001414ul);
    CHECK(buffer[18] == 0x002a002aul && buffer[19] == 0x002a002aul &&
          buffer[20] == 0x002a002aul);
}

static void test_gpu_init(void)
{
    const struct v9x_eg_reg_update *table = v9x_eg_cedar_gpu_init;
    v9x_u32 index;

    CHECK(table[0].offset == V9X_EG_GRBM_CNTL && table[0].set == 0xfful);
    CHECK(table[1].offset == 0x98f8ul && table[1].set == 0x02010001ul);
    CHECK(table[20].offset == V9X_EG_SQ_CONFIG &&
          table[20].keep == 0x00fffffeul && table[20].set == 0xe4000002ul);
    CHECK(table[V9X_EG_CEDAR_GPU_INIT_COUNT - 1u].offset == 0x8a14ul);
    /* SMX_DC_CTL0 clears NUMBER_OF_SETS (bits 9:1) before setting 4. */
    CHECK(table[11].offset == 0xa020ul && (table[11].keep & 0x3feul) == 0ul &&
          table[11].set == 8ul);
    /* No register is written twice. */
    for (index = 0ul; index < V9X_EG_CEDAR_GPU_INIT_COUNT; ++index) {
        v9x_u32 other;

        for (other = index + 1ul; other < V9X_EG_CEDAR_GPU_INIT_COUNT;
             ++other) {
            CHECK(table[index].offset != table[other].offset);
        }
    }
}

/* Caicos's evergreen_gpu_init: Cedar's writes, but no SMX_SAR_CTL0 (only
 * parts up to SUMO2 take it) and 128 PS threads, each other stage
 * ((192 - 128) / 6 / 8) * 8 = 8. */
typedef char v9x_eg_caicos_init_one_shorter[
    V9X_EG_CAICOS_GPU_INIT_COUNT + 1u == V9X_EG_CEDAR_GPU_INIT_COUNT ? 1 : -1];
static void test_gpu_init_caicos(void)
{
    const struct v9x_eg_reg_update *cedar = v9x_eg_cedar_gpu_init;
    const struct v9x_eg_reg_update *caicos = v9x_eg_caicos_gpu_init;
    v9x_u32 index;
    v9x_u32 at;

    at = 0ul;
    for (index = 0ul; index < V9X_EG_CEDAR_GPU_INIT_COUNT; ++index) {
        if (cedar[index].offset == 0xa008ul) {
            continue;
        }
        CHECK(at < V9X_EG_CAICOS_GPU_INIT_COUNT);
        if (at >= V9X_EG_CAICOS_GPU_INIT_COUNT) {
            return;
        }
        CHECK(caicos[at].offset == cedar[index].offset &&
              caicos[at].keep == cedar[index].keep);
        if (cedar[index].offset == 0x8c18ul) {
            CHECK(caicos[at].set == 0x08080880ul);
        } else if (cedar[index].offset == 0x8c1cul) {
            CHECK(caicos[at].set == 0x00000808ul);
        } else {
            CHECK(caicos[at].set == cedar[index].set);
        }
        ++at;
    }
    CHECK(at == V9X_EG_CAICOS_GPU_INIT_COUNT);
}

/* Juniper's evergreen_gpu_init: Cedar's writes in Cedar's order, with
 * Juniper's numbers (4 pipes, 4 backends, 10 SIMDs, 248 threads, 512 stack
 * entries, export sizes 256/64/192, primitive FIFO 100h, two CF
 * instructions, a vertex cache) worked through evergreend.h's fields, and
 * the backend map r6xx_remap_render_backend gives four enabled backends
 * on four pipes. */
static void test_gpu_init_juniper(void)
{
    const struct v9x_eg_reg_update *cedar = v9x_eg_cedar_gpu_init;
    const struct v9x_eg_reg_update *juniper = v9x_eg_juniper_gpu_init;
    v9x_u32 index;
    v9x_u32 expected;

    for (index = 0ul; index < V9X_EG_JUNIPER_GPU_INIT_COUNT; ++index) {
        CHECK(juniper[index].offset == cedar[index].offset &&
              juniper[index].keep == cedar[index].keep);
        switch (cedar[index].offset) {
        case 0x98f8ul: expected = 0x02010002ul; break; /* GB_ADDR_CONFIG */
        case 0x98fcul: expected = 0x00003210ul; break; /* GB_BACKEND_MAP */
        case 0x900cul: expected = 0x002f0f3ful; break; /* SX_EXPORT_SIZES */
        case 0x8bccul: expected = 0x13030100ul; break; /* PA_SC_FIFO_SIZE */
        case 0x8cf0ul: expected = 0x08e00420ul; break; /* SQ_MS_FIFO_SIZES */
        case 0x8c00ul: expected = 0xe4000003ul; break; /* SQ_CONFIG, VC on */
        case 0x8c18ul: expected = 0x10101080ul; break; /* 128 PS, 16 each */
        case 0x8c1cul: expected = 0x00001010ul; break;
        case 0x8c20ul:
        case 0x8c24ul:
        case 0x8c28ul: expected = 0x00550055ul; break; /* 85 entries */
        case 0x88c4ul: expected = 0x000000c2ul; break; /* VC_AND_TC */
        default: expected = cedar[index].set; break;
        }
        CHECK(juniper[index].set == expected);
    }
}

/* Redwood's evergreen_gpu_init: Juniper's writes in Juniper's order, with
 * Redwood's 2 backends and 256 stack entries. r6xx_remap_render_backend
 * for 4 pipes and 2 of 8 backends gives each of RB 1 and RB 0 two pipes:
 * 00001100h. */
static void test_gpu_init_redwood(void)
{
    const struct v9x_eg_reg_update *juniper = v9x_eg_juniper_gpu_init;
    const struct v9x_eg_reg_update *redwood = v9x_eg_redwood_gpu_init;
    v9x_u32 index;
    v9x_u32 expected;

    for (index = 0ul; index < V9X_EG_REDWOOD_GPU_INIT_COUNT; ++index) {
        CHECK(redwood[index].offset == juniper[index].offset &&
              redwood[index].keep == juniper[index].keep);
        switch (juniper[index].offset) {
        case 0x98fcul: expected = 0x00001100ul; break; /* GB_BACKEND_MAP */
        case 0x8c20ul:
        case 0x8c24ul:
        case 0x8c28ul: expected = 0x002a002aul; break; /* 42 entries */
        default: expected = juniper[index].set; break;
        }
        CHECK(redwood[index].set == expected);
    }
}

/* Turks's evergreen_gpu_init: Linux's CHIP_TURKS numbers are Redwood's
 * (1 SE, 4 pipes, 2 backends, 248 threads, 256 stack entries, golden
 * GB_ADDR_CONFIG 02010002) apart from 6 SIMDs, which no write here uses.
 * As a BTC part it is past CHIP_SUMO2, so no SMX_SAR_CTL0, as on Caicos:
 * Redwood's writes in Redwood's order, that one left out, every value
 * Redwood's. */
typedef char v9x_eg_turks_init_one_shorter[
    V9X_EG_TURKS_GPU_INIT_COUNT + 1u == V9X_EG_REDWOOD_GPU_INIT_COUNT ?
        1 : -1];
static void test_gpu_init_turks(void)
{
    const struct v9x_eg_reg_update *redwood = v9x_eg_redwood_gpu_init;
    const struct v9x_eg_reg_update *turks = v9x_eg_turks_gpu_init;
    v9x_u32 index;
    v9x_u32 at;

    at = 0ul;
    for (index = 0ul; index < V9X_EG_REDWOOD_GPU_INIT_COUNT; ++index) {
        if (redwood[index].offset == 0xa008ul) {
            continue;
        }
        CHECK(at < V9X_EG_TURKS_GPU_INIT_COUNT);
        if (at >= V9X_EG_TURKS_GPU_INIT_COUNT) {
            return;
        }
        CHECK(turks[at].offset == redwood[index].offset &&
              turks[at].keep == redwood[index].keep &&
              turks[at].set == redwood[index].set);
        ++at;
    }
    CHECK(at == V9X_EG_TURKS_GPU_INIT_COUNT);
}

/* Bits 39:32 of every address in a batch (M-D7TFW4's VRAM is at GPU
 * F_00000000): each 256-byte address field takes them in its top byte,
 * the vertex buffer in word 2 bits 7:0, and nothing else changes. */
static v9x_u32 high_buffer[BUFFER_DWORDS];

static void fill_state(struct v9x_eg_3d_state *state);

static void test_state_high(void)
{
    struct v9x_eg_pm4 low_stream;
    struct v9x_eg_pm4 high_stream;
    struct v9x_eg_3d_state state;
    v9x_u32 index;
    v9x_u32 shifted;
    v9x_u32 vertex;

    fill_state(&state);
    v9x_eg_pm4_begin(&low_stream, buffer, BUFFER_DWORDS);
    CHECK(v9x_eg_3d_build_state(&state, &low_stream) == V9X_STATUS_OK);
    state.gpu_high = 0x0ful;
    v9x_eg_pm4_begin(&high_stream, high_buffer, BUFFER_DWORDS);
    CHECK(v9x_eg_3d_build_state(&state, &high_stream) == V9X_STATUS_OK);
    CHECK(low_stream.count == high_stream.count);

    shifted = 0ul;
    vertex = 0ul;
    for (index = 0ul; index < low_stream.count; ++index) {
        if (high_buffer[index] == buffer[index]) {
            continue;
        }
        if (high_buffer[index] == (buffer[index] | 0x0f000000ul) &&
            (buffer[index] & 0xff000000ul) == 0ul) {
            ++shifted;
        } else if (high_buffer[index] == (buffer[index] | 0x0ful) &&
                   buffer[index] == (state.vertex_stride << 8)) {
            ++vertex;
        } else {
            CHECK(0);
        }
    }
    /* VS and PS starts, texture base and mip base, the colour base, four
     * depth bases, and the vertex cache sync's CP_COHER_BASE. */
    CHECK(shifted == 10ul);
    CHECK(vertex == 1ul);
}

/* A part with a vertex cache (Juniper) syncs the vertices through it, as
 * Linux 3.9's set_vtx_resource does: VC_ACTION, not TC_ACTION. Nothing
 * else in the stream changes. */
static void test_state_vertex_cache(void)
{
    struct v9x_eg_pm4 tc_stream;
    struct v9x_eg_pm4 vc_stream;
    struct v9x_eg_3d_state state;
    v9x_u32 index;
    v9x_u32 differ;

    fill_state(&state);
    v9x_eg_pm4_begin(&tc_stream, buffer, BUFFER_DWORDS);
    CHECK(v9x_eg_3d_build_state(&state, &tc_stream) == V9X_STATUS_OK);
    state.vertex_cache = 1ul;
    v9x_eg_pm4_begin(&vc_stream, high_buffer, BUFFER_DWORDS);
    CHECK(v9x_eg_3d_build_state(&state, &vc_stream) == V9X_STATUS_OK);
    CHECK(tc_stream.count == vc_stream.count);
    differ = 0ul;
    for (index = 0ul; index < tc_stream.count; ++index) {
        if (high_buffer[index] != buffer[index]) {
            CHECK(buffer[index] == V9X_EG_SYNC_TC_ACTION &&
                  high_buffer[index] == V9X_EG_SYNC_VC_ACTION);
            ++differ;
        }
    }
    CHECK(differ == 1ul);
}

static void test_words(void)
{
    /* The probe's depth test: Z on, writes, LESS. */
    CHECK(v9x_eg_3d_depth_control(1ul, 1ul, V9X_EG_FUNC_LESS) == 0x16ul);
    CHECK(v9x_eg_3d_depth_control(1ul, 0ul, V9X_EG_FUNC_ALWAYS) == 0x72ul);
    CHECK(v9x_eg_3d_blend(0ul, V9X_EG_BLEND_SRC_ALPHA,
                          V9X_EG_BLEND_ONE_MINUS_SRC_ALPHA) == 0x00010001ul);
    CHECK(v9x_eg_3d_blend(1ul, V9X_EG_BLEND_SRC_ALPHA,
                          V9X_EG_BLEND_ONE_MINUS_SRC_ALPHA) == 0x45040504ul);
    CHECK(v9x_eg_3d_alpha_test(1ul, 4ul) == 0x0cul);
    CHECK(v9x_eg_3d_alpha_test(0ul, 7ul) == 0x07ul);
    /* Linux's sampler 0 is CLAMP_X and _Y at the last texel, point. */
    CHECK((v9x_eg_3d_sampler(0ul, 0ul, V9X_EG_TEX_CLAMP_LAST_TEXEL,
                             V9X_EG_TEX_CLAMP_LAST_TEXEL) & 0x3ful) == 0x12ul);
    CHECK(v9x_eg_3d_sampler(1ul, 1ul, V9X_EG_TEX_WRAP, V9X_EG_TEX_WRAP) ==
          ((2ul << 6) | (1ul << 9) | (1ul << 11)));
    /* Magnification and minification apart. */
    CHECK(v9x_eg_3d_sampler(1ul, 0ul, V9X_EG_TEX_MIRROR, V9X_EG_TEX_WRAP) ==
          (1ul | (2ul << 6) | (1ul << 9)));
}

static void fill_state(struct v9x_eg_3d_state *state)
{
    memset(state, 0, sizeof(*state));
    state->target_gpu = 0x00100000ul;
    state->target_pitch = 640ul;
    state->target_height = 480ul;
    state->target_format = V9X_EG_COLOR_5_6_5;
    state->scissor_right = 640ul;
    state->scissor_bottom = 480ul;
    state->has_depth = 1ul;
    state->depth_gpu = 0x00200000ul;
    state->depth_pitch = 640ul;
    state->depth_height = 480ul;
    state->depth_control = v9x_eg_3d_depth_control(1ul, 1ul, 3ul);
    state->blend_control = v9x_eg_3d_blend(0ul, 0ul, 0ul);
    state->perspective = 1ul;
    state->vs_gpu = 0x0f010000ul;
    state->vs_gprs = 3ul;
    state->ps_gpu = 0x0f010100ul;
    state->ps_gprs = 2ul;
    state->interpolants = 2ul;
    state->has_texture = 1ul;
    state->texture_levels = 1ul;
    state->texture_gpu = 0x00300000ul;
    state->texture_width = 60ul;
    state->texture_height = 30ul;
    state->texture_pitch = 64ul;
    state->texture_format = V9X_EG_COLOR_8_8_8_8;
    state->sampler_word0 = v9x_eg_3d_sampler(1ul, 1ul, 0ul, 0ul);
    state->vertex_gpu = 0x0f200000ul;
    state->vertex_stride = 32ul;
    state->vertex_bytes = 96ul;
}

static void test_state(void)
{
    struct v9x_eg_pm4 stream;
    struct v9x_eg_3d_state state;
    v9x_u32 count;
    v9x_u32 at;

    fill_state(&state);
    v9x_eg_pm4_begin(&stream, buffer, BUFFER_DWORDS);
    CHECK(v9x_eg_3d_build_state(&state, &stream) == V9X_STATUS_OK);
    count = stream.count;
    CHECK(walks(buffer, count));
    /* The shaders, GPRs and the PS's one colour export. */
    CHECK(reg_value(buffer, count, 0x2885cul) == 0x0f0100ul);
    CHECK(reg_value(buffer, count, 0x28860ul) == 3ul);
    CHECK(reg_value(buffer, count, 0x28840ul) == 0x0f0101ul);
    CHECK(reg_value(buffer, count, 0x28844ul) == 2ul);
    CHECK(reg_value(buffer, count, 0x2884cul) == 2ul);
    /* Two interpolants, perspective. */
    CHECK(reg_value(buffer, count, 0x2861cul) == 0x100ul);
    CHECK(reg_value(buffer, count, 0x28648ul) == 0x101ul);
    CHECK(reg_value(buffer, count, 0x286c4ul) == 2ul);
    CHECK(reg_value(buffer, count, 0x286ccul) == 0x10000002ul);
    CHECK(reg_value(buffer, count, 0x286e0ul) == 1ul);
    /* W0_FMT clear: measured perspective-correct (d3dpersp, run b1). */
    CHECK(reg_value(buffer, count, 0x28818ul) == 0x300ul);
    CHECK(reg_value(buffer, count, 0x28c08ul) == 4ul);
    /* The colour buffer: base, pitch 640 / 8 - 1, slices, linear general
     * COLOR_5_6_5 with SOURCE_FORMAT 1, NON_DISP_TILING_ORDER, 640x480. */
    at = find_reg(buffer, count, 0x28c60ul);
    CHECK(at != count && buffer[at] == 0xc00f6900ul && buffer[at + 1ul] ==
          0x318ul);
    CHECK(buffer[at + 2ul] == 0x1000ul && buffer[at + 3ul] == 79ul &&
          buffer[at + 4ul] == 4799ul && buffer[at + 6ul] == 0x01000020ul &&
          buffer[at + 7ul] == 0x10ul &&
          buffer[at + 8ul] == (639ul | (479ul << 16)));
    /* Z16 1D tiled at 2000h (256-byte units), 80x60 tiles. */
    at = find_reg(buffer, count, 0x28040ul);
    CHECK(at != count && buffer[at] == 0xc0086900ul);
    CHECK(buffer[at + 2ul] == 0x21ul && buffer[at + 4ul] == 0x2000ul &&
          buffer[at + 6ul] == 0x2000ul &&
          buffer[at + 8ul] == (79ul | (59ul << 11)) &&
          buffer[at + 9ul] == 4799ul);
    CHECK(reg_value(buffer, count, 0x28800ul) == 0x36ul);
    /* The scissors, window offset disabled. */
    CHECK(reg_value(buffer, count, 0x28240ul) == 0x80000000ul);
    CHECK(reg_value(buffer, count, 0x28244ul) == (640ul | (480ul << 16)));
    /* The texture: pitch 64 / 8 - 1 and width 59 in word 0, height 29 and
     * linear general in word 1, FMT_8_8_8_8 valid in word 7. */
    for (at = 0ul; at < count; ++at) {
        if (buffer[at] == 0xc0086d00ul && buffer[at + 1ul] == 0ul) {
            break;
        }
    }
    CHECK(at < count);
    CHECK(buffer[at + 2ul] == (1ul | (7ul << 6) | (59ul << 18)));
    CHECK(buffer[at + 3ul] == 29ul && buffer[at + 4ul] == 0x3000ul &&
          buffer[at + 9ul] == 0x8000001aul);
    /* The vertex buffer, resource 580h, 96 bytes at stride 32. */
    for (at = 0ul; at < count; ++at) {
        if (buffer[at] == 0xc0086d00ul && buffer[at + 1ul] == 0x580ul) {
            break;
        }
    }
    CHECK(at < count && buffer[at + 2ul] == 0x0f200000ul &&
          buffer[at + 3ul] == 95ul && buffer[at + 4ul] == 0x2000ul &&
          buffer[at + 9ul] == 0xc0000000ul);

    /* Without depth or texture: no DB block, DB_DEPTH_CONTROL 0, no
     * texture resource; one interpolant, linear. */
    fill_state(&state);
    state.has_depth = 0ul;
    state.has_texture = 0ul;
    state.interpolants = 1ul;
    state.perspective = 0ul;
    v9x_eg_pm4_begin(&stream, buffer, BUFFER_DWORDS);
    CHECK(v9x_eg_3d_build_state(&state, &stream) == V9X_STATUS_OK);
    count = stream.count;
    CHECK(walks(buffer, count));
    CHECK(find_reg(buffer, count, 0x28040ul) == count);
    CHECK(reg_value(buffer, count, 0x28800ul) == 0ul);
    CHECK(find_reg(buffer, count, 0x28648ul) == count);
    CHECK(reg_value(buffer, count, 0x286ccul) == 0x20000001ul);
    CHECK(reg_value(buffer, count, 0x286e0ul) == 0x10000ul);
    CHECK(reg_value(buffer, count, 0x28818ul) == 0x300ul);

    /* The CB's channel mask: all four with write_alpha, B, G and R alone
     * without, so an XRGB8888 target's X byte keeps what it held (V9XD32
     * at 32 bpp read FF13579B for 0013579B, boot 15). */
    fill_state(&state);
    state.target_format = V9X_EG_COLOR_8_8_8_8;
    state.write_alpha = 0ul;
    v9x_eg_pm4_begin(&stream, buffer, BUFFER_DWORDS);
    CHECK(v9x_eg_3d_build_state(&state, &stream) == V9X_STATUS_OK);
    CHECK(reg_value(buffer, stream.count, 0x28238ul) == 7ul);
    state.write_alpha = 1ul;
    v9x_eg_pm4_begin(&stream, buffer, BUFFER_DWORDS);
    CHECK(v9x_eg_3d_build_state(&state, &stream) == V9X_STATUS_OK);
    CHECK(reg_value(buffer, stream.count, 0x28238ul) == 0xful);

    /* An OpenGL write mask: a masked channel's bit is cleared, x, y and z
     * being B, G and R. */
    state.write_alpha = 0ul;
    state.masked_channels = V9X_EG_CHANNEL_RED | V9X_EG_CHANNEL_BLUE;
    v9x_eg_pm4_begin(&stream, buffer, BUFFER_DWORDS);
    CHECK(v9x_eg_3d_build_state(&state, &stream) == V9X_STATUS_OK);
    CHECK(reg_value(buffer, stream.count, 0x28238ul) == 2ul);
    state.masked_channels = 0ul;

    /* DB_SHADER_CONTROL: the default state's 210h, and for a PS that
     * kills, KILL_ENABLE with Z late, after the shader (evergreend.h). */
    v9x_eg_pm4_begin(&stream, buffer, BUFFER_DWORDS);
    CHECK(v9x_eg_3d_build_state(&state, &stream) == V9X_STATUS_OK);
    CHECK(reg_value(buffer, stream.count, 0x2880cul) == 0x210ul);
    state.kill = 1ul;
    v9x_eg_pm4_begin(&stream, buffer, BUFFER_DWORDS);
    CHECK(v9x_eg_3d_build_state(&state, &stream) == V9X_STATUS_OK);
    CHECK(reg_value(buffer, stream.count, 0x2880cul) == 0x240ul);
    state.kill = 0ul;

    /* 32-bit cells: FORMAT Z_24 in the same tile mode, the sizes in
     * pixels and tiles unchanged. */
    fill_state(&state);
    state.depth_32 = 1ul;
    v9x_eg_pm4_begin(&stream, buffer, BUFFER_DWORDS);
    CHECK(v9x_eg_3d_build_state(&state, &stream) == V9X_STATUS_OK);
    count = stream.count;
    at = find_reg(buffer, count, 0x28040ul);
    CHECK(at != count && buffer[at + 2ul] == 0x22ul &&
          buffer[at + 8ul] == (79ul | (59ul << 11)) &&
          buffer[at + 9ul] == 4799ul);

    /* GPU address 0 is memory like any other: on M-BXMFA8 the heap starts
     * there, and after a flip the back buffer is the surface at offset 0
     * (V9XD32 at 32 bpp, boot 14). Depth and texture are switched by their
     * flags, not by a zero address. */
    fill_state(&state);
    state.target_gpu = 0ul;
    state.depth_gpu = 0ul;
    v9x_eg_pm4_begin(&stream, buffer, BUFFER_DWORDS);
    CHECK(v9x_eg_3d_build_state(&state, &stream) == V9X_STATUS_OK);
    count = stream.count;
    at = find_reg(buffer, count, 0x28c60ul);
    CHECK(at != count && buffer[at + 2ul] == 0ul);
    at = find_reg(buffer, count, 0x28040ul);
    CHECK(at != count && buffer[at + 2ul] == 0x21ul &&
          buffer[at + 4ul] == 0ul);

    /* Refusals write nothing. */
    fill_state(&state);
    state.target_gpu = 0x00100080ul;
    v9x_eg_pm4_begin(&stream, buffer, BUFFER_DWORDS);
    CHECK(v9x_eg_3d_build_state(&state, &stream) ==
          V9X_STATUS_INVALID_ARGUMENT && stream.count == 0ul);
    fill_state(&state);
    state.target_pitch = 644ul;
    CHECK(v9x_eg_3d_build_state(&state, &stream) ==
          V9X_STATUS_INVALID_ARGUMENT);
    fill_state(&state);
    state.depth_height = 476ul;
    CHECK(v9x_eg_3d_build_state(&state, &stream) ==
          V9X_STATUS_INVALID_ARGUMENT);
    fill_state(&state);
    state.scissor_right = 641ul;
    CHECK(v9x_eg_3d_build_state(&state, &stream) ==
          V9X_STATUS_INVALID_ARGUMENT);
    fill_state(&state);
    state.texture_format = 0x06ul;
    CHECK(v9x_eg_3d_build_state(&state, &stream) ==
          V9X_STATUS_INVALID_ARGUMENT);
    /* A texture row is a whole number of 64 bytes, measured on M-BXMFA8
     * (V9XEG3D /d3d1555, boot 20): 32, 48, 80 and 96 bytes read odd rows
     * wrong; 64, 128 and 192 were exact in 1555 and in 8888. So 16
     * texels of 1555 are refused and 32 taken; 16 of 8888 taken. */
    fill_state(&state);
    state.texture_format = V9X_EG_COLOR_1_5_5_5;
    state.texture_width = 16ul;
    state.texture_pitch = 16ul;
    CHECK(v9x_eg_3d_build_state(&state, &stream) ==
          V9X_STATUS_INVALID_ARGUMENT);
    state.texture_pitch = 32ul;
    v9x_eg_pm4_begin(&stream, buffer, BUFFER_DWORDS);
    CHECK(v9x_eg_3d_build_state(&state, &stream) == V9X_STATUS_OK);
    state.texture_pitch = 24ul;
    state.texture_format = V9X_EG_COLOR_8_8_8_8;
    CHECK(v9x_eg_3d_build_state(&state, &stream) ==
          V9X_STATUS_INVALID_ARGUMENT);
    state.texture_pitch = 16ul;
    v9x_eg_pm4_begin(&stream, buffer, BUFFER_DWORDS);
    CHECK(v9x_eg_3d_build_state(&state, &stream) == V9X_STATUS_OK);
    CHECK(v9x_eg_3d_texture_pitch(V9X_EG_COLOR_5_6_5, 16ul) == 32ul);
    CHECK(v9x_eg_3d_texture_pitch(V9X_EG_COLOR_8_8_8_8, 1ul) == 16ul);
    CHECK(v9x_eg_3d_texture_pitch(V9X_EG_COLOR_4_4_4_4, 33ul) == 64ul);

    /* A 565 texture has no alpha: its W reads 1 (DST_SEL_W 5), not the
     * missing fourth component, which read 0 and blended a texture away
     * under SRCALPHA (V9XDDP's untagged texture, boot 21). Formats with
     * alpha keep W. */
    fill_state(&state);
    state.texture_format = V9X_EG_COLOR_5_6_5;
    state.texture_pitch = 64ul;
    v9x_eg_pm4_begin(&stream, buffer, BUFFER_DWORDS);
    CHECK(v9x_eg_3d_build_state(&state, &stream) == V9X_STATUS_OK);
    for (at = 0ul; at < stream.count; ++at) {
        if (buffer[at] == 0xc0086d00ul && buffer[at + 1ul] == 0ul) {
            break;
        }
    }
    CHECK(at < stream.count &&
          buffer[at + 6ul] == ((0ul << 16) | (1ul << 19) | (2ul << 22) |
                               (5ul << 25)));
    fill_state(&state);
    v9x_eg_pm4_begin(&stream, buffer, BUFFER_DWORDS);
    CHECK(v9x_eg_3d_build_state(&state, &stream) == V9X_STATUS_OK);
    for (at = 0ul; at < stream.count; ++at) {
        if (buffer[at] == 0xc0086d00ul && buffer[at + 1ul] == 0ul) {
            break;
        }
    }
    CHECK(at < stream.count && ((buffer[at + 6ul] >> 25) & 7ul) == 3ul);

    /* An XRGB8888 texture: 8888's layout with an opaque fourth byte, so
     * W reads 1 as a 565's does (V9XD32 T22X drew black on Trinity,
     * M-D7TFW4 boot 74). */
    fill_state(&state);
    state.texture_format = V9X_EG_COLOR_8_8_8_8;
    state.texture_opaque = 1ul;
    v9x_eg_pm4_begin(&stream, buffer, BUFFER_DWORDS);
    CHECK(v9x_eg_3d_build_state(&state, &stream) == V9X_STATUS_OK);
    for (at = 0ul; at < stream.count; ++at) {
        if (buffer[at] == 0xc0086d00ul && buffer[at + 1ul] == 0ul) {
            break;
        }
    }
    CHECK(at < stream.count && ((buffer[at + 6ul] >> 25) & 7ul) == 5ul);

    /* 1555 and 4444 are taken, with their format in word 7. */
    fill_state(&state);
    state.texture_format = V9X_EG_COLOR_1_5_5_5;
    v9x_eg_pm4_begin(&stream, buffer, BUFFER_DWORDS);
    CHECK(v9x_eg_3d_build_state(&state, &stream) == V9X_STATUS_OK);
    for (at = 0ul; at < stream.count; ++at) {
        if (buffer[at] == 0xc0086d00ul && buffer[at + 1ul] == 0ul) {
            break;
        }
    }
    CHECK(at < stream.count && buffer[at + 9ul] == 0x8000000aul);
    fill_state(&state);
    state.texture_format = V9X_EG_COLOR_4_4_4_4;
    v9x_eg_pm4_begin(&stream, buffer, BUFFER_DWORDS);
    CHECK(v9x_eg_3d_build_state(&state, &stream) == V9X_STATUS_OK);
    /* Too small a buffer: overflow reported, not an overrun. */
    fill_state(&state);
    v9x_eg_pm4_begin(&stream, buffer, 40ul);
    CHECK(v9x_eg_3d_build_state(&state, &stream) ==
          V9X_STATUS_INSUFFICIENT_MEMORY && stream.count <= 40ul);
}

static void test_mip(void)
{
    struct v9x_eg_pm4 stream;
    struct v9x_eg_3d_state state;
    v9x_u32 offsets[V9X_EG_MIP_LEVELS_MAX];
    v9x_u32 pitches[V9X_EG_MIP_LEVELS_MAX];
    v9x_u32 total = 0ul;
    v9x_u32 at;

    /* The chain V9XEG3D /d3dmip measured on M-BXMFA8 (boot 23): 32x32
     * 8888, every level at 64 texels a row, back to back. */
    CHECK(v9x_eg_3d_mip_layout(V9X_EG_COLOR_8_8_8_8, 32ul, 32ul, 6ul,
                               offsets, pitches, &total) == 1);
    CHECK(offsets[0] == 0ul && offsets[1] == 0x2000ul &&
          offsets[2] == 0x3000ul && offsets[3] == 0x3800ul &&
          offsets[4] == 0x3c00ul && offsets[5] == 0x3e00ul);
    CHECK(pitches[0] == 64ul && pitches[5] == 64ul && total == 0x3f00ul);
    /* 16-bit texels: MAX(64, 256 / 2) = 128 a row; a 256-wide level is
     * its own width. A non-square chain runs to 1x1. */
    CHECK(v9x_eg_3d_mip_layout(V9X_EG_COLOR_1_5_5_5, 256ul, 16ul, 9ul,
                               offsets, pitches, &total) == 1);
    CHECK(pitches[0] == 256ul && pitches[1] == 128ul && pitches[8] == 128ul);
    CHECK(offsets[1] == 256ul * 2ul * 16ul &&
          offsets[2] == offsets[1] + 128ul * 2ul * 8ul &&
          offsets[5] == offsets[4] + 256ul * 1ul);
    /* 512-byte rows, the HD 4670's group size: T21's 32x32 565 chain, 256
     * texels a row, level 1 read 16 KiB in. */
    CHECK(v9x_eg_3d_mip_layout_rows(512ul, V9X_EG_COLOR_5_6_5, 32ul, 32ul,
                                    6ul, offsets, pitches, &total) == 1);
    CHECK(pitches[0] == 256ul && pitches[5] == 256ul &&
          offsets[1] == 0x4000ul && offsets[2] == 0x6000ul &&
          offsets[3] == 0x7000ul && total == 0x7e00ul);
    /* Too many levels for the edges, or an unsampled format: refused. */
    CHECK(v9x_eg_3d_mip_layout(V9X_EG_COLOR_8_8_8_8, 32ul, 32ul, 7ul,
                               offsets, pitches, &total) == 0);
    CHECK(v9x_eg_3d_mip_layout(0x06ul, 32ul, 32ul, 2ul, offsets, pitches,
                               &total) == 0);

    /* A chained texture: linear aligned, MIP_ADDRESS, LAST_LEVEL, the mip
     * filter in the sampler and MAX_LOD 4.8. */
    fill_state(&state);
    state.texture_width = 32ul;
    state.texture_height = 32ul;
    state.texture_pitch = 64ul;
    state.texture_levels = 6ul;
    state.texture_mip_gpu = 0x00302000ul;
    state.mip_filter = V9X_EG_MIP_LINEAR;
    v9x_eg_pm4_begin(&stream, buffer, BUFFER_DWORDS);
    CHECK(v9x_eg_3d_build_state(&state, &stream) == V9X_STATUS_OK);
    for (at = 0ul; at < stream.count; ++at) {
        if (buffer[at] == 0xc0086d00ul && buffer[at + 1ul] == 0ul) {
            break;
        }
    }
    CHECK(at < stream.count);
    CHECK((buffer[at + 3ul] >> 28) == V9X_EG_ARRAY_LINEAR_ALIGNED);
    CHECK(buffer[at + 5ul] == 0x3020ul && buffer[at + 7ul] == 5ul);
    CHECK(buffer[at + 10ul] == 0xc0036e00ul);
    CHECK((buffer[at + 12ul] >> 15 & 3ul) == V9X_EG_MIP_LINEAR &&
          buffer[at + 13ul] == (5ul * 256ul) << 12);
    /* A chain whose pitch is not the layout's is refused. */
    state.texture_pitch = 32ul;
    CHECK(v9x_eg_3d_build_state(&state, &stream) ==
          V9X_STATUS_INVALID_ARGUMENT);
    /* One level: linear general, no MIP_ADDRESS, no LOD range. */
    fill_state(&state);
    v9x_eg_pm4_begin(&stream, buffer, BUFFER_DWORDS);
    CHECK(v9x_eg_3d_build_state(&state, &stream) == V9X_STATUS_OK);
    for (at = 0ul; at < stream.count; ++at) {
        if (buffer[at] == 0xc0086d00ul && buffer[at + 1ul] == 0ul) {
            break;
        }
    }
    CHECK((buffer[at + 3ul] >> 28) == V9X_EG_ARRAY_LINEAR_GENERAL &&
          buffer[at + 7ul] == 0ul && buffer[at + 13ul] == 0ul);
}

/* A cube's levels: each its six faces, a slice apart, and with levels two
 * slots more that hold nothing. */
static void test_cube(void)
{
    v9x_u32 offsets[V9X_EG_MIP_LEVELS_MAX];
    v9x_u32 slices[V9X_EG_MIP_LEVELS_MAX];
    v9x_u32 pitches[V9X_EG_MIP_LEVELS_MAX];
    v9x_u32 total = 0ul;

    CHECK(v9x_eg_3d_cube_layout(V9X_EG_COLOR_8_8_8_8, 8ul, 4ul, offsets,
                                slices, pitches, &total) == 1);
    CHECK(slices[0] == 0x800ul && slices[1] == 0x400ul &&
          slices[2] == 0x200ul && slices[3] == 0x100ul);
    CHECK(offsets[0] == 0ul && offsets[1] == 0x4000ul &&
          offsets[2] == 0x6000ul && offsets[3] == 0x7000ul &&
          total == 0x7800ul);
    CHECK(pitches[0] == 64ul && pitches[3] == 64ul);
    /* One level: the six faces alone, its rows still a chain's. */
    CHECK(v9x_eg_3d_cube_layout(V9X_EG_COLOR_5_6_5, 16ul, 1ul, offsets,
                                slices, pitches, &total) == 1);
    CHECK(pitches[0] == 128ul && slices[0] == 0x1000ul && total == 0x6000ul);
    CHECK(v9x_eg_3d_cube_layout(V9X_EG_COLOR_8_8_8_8, 8ul, 5ul, offsets,
                                slices, pitches, &total) == 0);
    CHECK(v9x_eg_3d_cube_layout(0x34ul, 8ul, 1ul, offsets, slices, pitches,
                                &total) == 0);
}

/* DXT: the offsets and block places are the ones V9XEG3D /bcmap read on
 * the HD 5450 (docs\decisions\2026-12-28-terascale-ps11-step7-dxt.md). */
static void test_bc(void)
{
    static const v9x_u32 bc1_row1[8] = {
        0x10ul, 0x18ul, 0x30ul, 0x38ul, 0x50ul, 0x58ul, 0x70ul, 0x78ul };
    static const v9x_u32 bc3_row3[8] = {
        0x110ul, 0x130ul, 0x150ul, 0x170ul, 0x190ul, 0x1b0ul, 0x1d0ul,
        0x1f0ul };
    static v9x_u32 tiled[0x1000 / 4];
    static v9x_u32 linear[0x1000 / 4];
    static v9x_u32 back[0x1000 / 4];
    struct v9x_eg_pm4 stream;
    struct v9x_eg_3d_state state;
    v9x_u32 offsets[V9X_EG_MIP_LEVELS_MAX];
    v9x_u32 slices[V9X_EG_MIP_LEVELS_MAX];
    v9x_u32 pitches[V9X_EG_MIP_LEVELS_MAX];
    v9x_u32 total = 0ul;
    v9x_u32 at;

    for (at = 0ul; at < 8ul; ++at) {
        CHECK(v9x_eg_3d_bc_block_offset(8ul, 8ul, at, 1ul) == bc1_row1[at]);
        CHECK(v9x_eg_3d_bc_block_offset(16ul, 8ul, at, 3ul) ==
              bc3_row3[at]);
    }
    CHECK(v9x_eg_3d_bc_block_offset(8ul, 16ul, 15ul, 11ul) == 0x6f8ul);
    CHECK(v9x_eg_3d_bc_block_offset(8ul, 16ul, 0ul, 8ul) == 0x400ul);
    CHECK(v9x_eg_3d_bc_block_offset(16ul, 16ul, 15ul, 11ul) == 0xdf0ul);
    CHECK(v9x_eg_3d_bc_block_offset(8ul, 32ul, 16ul, 0ul) == 0x400ul);

    /* Levels, each whole tiles: 64x64 BC1 and BC3, 256x64, 16x64. */
    CHECK(v9x_eg_3d_mip_layout(V9X_EG_FORMAT_BC1, 64ul, 64ul, 7ul, offsets,
                               pitches, &total) == 1);
    CHECK(offsets[1] == 0x800ul && offsets[2] == 0xa00ul &&
          offsets[3] == 0xc00ul && offsets[6] == 0x1200ul &&
          total == 0x1400ul && pitches[0] == 64ul && pitches[1] == 32ul &&
          pitches[6] == 32ul);
    CHECK(v9x_eg_3d_mip_layout(V9X_EG_FORMAT_BC3, 64ul, 64ul, 7ul, offsets,
                               pitches, &total) == 1);
    CHECK(offsets[1] == 0x1000ul && offsets[2] == 0x1400ul &&
          offsets[3] == 0x1800ul);
    CHECK(v9x_eg_3d_mip_layout(V9X_EG_FORMAT_BC1, 256ul, 64ul, 9ul, offsets,
                               pitches, &total) == 1);
    CHECK(offsets[2] - offsets[1] == 0x800ul &&
          offsets[3] - offsets[1] == 0xc00ul &&
          offsets[4] - offsets[1] == 0xe00ul);
    CHECK(v9x_eg_3d_mip_layout(V9X_EG_FORMAT_BC1, 16ul, 64ul, 7ul, offsets,
                               pitches, &total) == 1);
    CHECK(offsets[1] == 0x400ul && offsets[2] == 0x600ul &&
          pitches[0] == 32ul);
    CHECK(v9x_eg_3d_texture_pitch(V9X_EG_FORMAT_BC2, 40ul) == 64ul &&
          v9x_eg_3d_texture_pitch(V9X_EG_FORMAT_BC1, 1ul) == 32ul);
    /* A chain whose sides are not powers of two was not measured. */
    CHECK(v9x_eg_3d_mip_layout(V9X_EG_FORMAT_BC1, 48ul, 64ul, 2ul, offsets,
                               pitches, &total) == 0);

    /* Cubes: six face slots at one level, eight with levels. */
    CHECK(v9x_eg_3d_cube_layout(V9X_EG_FORMAT_BC1, 32ul, 1ul, offsets,
                                slices, pitches, &total) == 1);
    CHECK(slices[0] == 0x200ul && total == 0xc00ul);
    CHECK(v9x_eg_3d_cube_layout(V9X_EG_FORMAT_BC1, 32ul, 6ul, offsets,
                                slices, pitches, &total) == 1);
    CHECK(offsets[1] == 0x1000ul && offsets[2] == 0x2000ul &&
          offsets[3] == 0x3000ul && slices[3] == 0x200ul);
    CHECK(v9x_eg_3d_cube_layout(V9X_EG_FORMAT_BC3, 32ul, 6ul, offsets,
                                slices, pitches, &total) == 1);
    CHECK(slices[1] == 0x400ul && offsets[2] - offsets[1] == 0x2000ul);

    /* Rows of blocks into the tiles and out again, whole and in part. */
    for (at = 0ul; at < 0x400ul; ++at) {
        linear[at] = 0x01000193ul * (at + 1ul);
        back[at] = 0ul;
        tiled[at] = 0ul;
    }
    v9x_eg_3d_bc_copy(tiled, linear, 128ul, 8ul, 16ul, 0ul, 0ul, 16ul, 16ul,
                      1ul);
    CHECK(tiled[0x10ul / 4ul] == linear[128ul / 4ul] &&
          tiled[0x6f8ul / 4ul + 1ul] == linear[(11ul * 128ul + 15ul * 8ul) /
                                               4ul + 1ul]);
    v9x_eg_3d_bc_copy(tiled, back, 128ul, 8ul, 16ul, 0ul, 0ul, 16ul, 16ul,
                      0ul);
    CHECK(memcmp(back, linear, 0x800) == 0);
    v9x_eg_3d_bc_copy(tiled, back, 16ul, 16ul, 8ul, 3ul, 5ul, 1ul, 2ul, 0ul);
    CHECK(back[0] == tiled[v9x_eg_3d_bc_block_offset(16ul, 8ul, 3ul, 5ul) /
                           4ul] &&
          back[4] == tiled[v9x_eg_3d_bc_block_offset(16ul, 8ul, 3ul, 6ul) /
                           4ul]);

    /* The fixed function's texture: 1D tiled, one level or a chain, red
     * decoded into x so exchanged with z to where memory order has it. */
    fill_state(&state);
    state.texture_format = V9X_EG_FORMAT_BC2;
    state.texture_width = 16ul;
    state.texture_height = 64ul;
    state.texture_pitch = 32ul;
    v9x_eg_pm4_begin(&stream, buffer, BUFFER_DWORDS);
    CHECK(v9x_eg_3d_build_state(&state, &stream) == V9X_STATUS_OK);
    for (at = 0ul; at < stream.count; ++at) {
        if (buffer[at] == 0xc0086d00ul && buffer[at + 1ul] == 0ul) {
            break;
        }
    }
    CHECK(at < stream.count);
    CHECK((buffer[at + 2ul] & 0xffful) == 0x0c1ul &&
          (buffer[at + 3ul] >> 28) == V9X_EG_ARRAY_1D_TILED_THIN1 &&
          buffer[at + 6ul] == 0x060a0000ul &&
          (buffer[at + 9ul] & 0x3ful) == 0x32ul);
    state.texture_levels = 7ul;
    state.texture_mip_gpu = 0x00302000ul;
    v9x_eg_pm4_begin(&stream, buffer, BUFFER_DWORDS);
    CHECK(v9x_eg_3d_build_state(&state, &stream) == V9X_STATUS_OK);
    CHECK((buffer[at + 3ul] >> 28) == V9X_EG_ARRAY_1D_TILED_THIN1 &&
          buffer[at + 5ul] == 0x3020ul && buffer[at + 7ul] == 6ul);
    /* Rows that are not whole tiles. */
    state.texture_pitch = 16ul;
    CHECK(v9x_eg_3d_build_state(&state, &stream) ==
          V9X_STATUS_INVALID_ARGUMENT);
}

static void test_draw(void)
{
    struct v9x_eg_pm4 stream;

    v9x_eg_pm4_begin(&stream, buffer, BUFFER_DWORDS);
    v9x_eg_3d_draw(&stream, 6ul);
    v9x_eg_3d_flush(&stream);
    v9x_eg_3d_fence(&stream, 0x12345678ul);
    CHECK(walks(buffer, stream.count));
    CHECK(buffer[0] == 0xc0016800ul && buffer[1] == 0x256ul &&
          buffer[2] == 4ul);
    CHECK(buffer[3] == 0xc0002a00ul && buffer[5] == 0xc0002f00ul &&
          buffer[7] == 0xc0012d00ul && buffer[8] == 6ul && buffer[9] == 2ul);
    CHECK(buffer[10] == 0xc0034300ul && buffer[11] == 0x06804040ul);
    CHECK(buffer[15] == 0xc0016800ul && buffer[16] == 0x140ul &&
          buffer[17] == 0x12345678ul);

    /* evergreen_fence_ring_emit's packet: CACHE_FLUSH_AND_INV_EVENT_TS at
     * event index 5, DATA_SEL 1 (the low dword), no interrupt. */
    v9x_eg_pm4_begin(&stream, buffer, BUFFER_DWORDS);
    v9x_eg_3d_fence_memory(&stream, 0x0ful, 0x0f014040ul, 0x9abcdef0ul);
    CHECK(stream.overflow == 0ul && stream.count == 6ul);
    CHECK(walks(buffer, stream.count));
    CHECK(buffer[0] == 0xc0044700ul && buffer[1] == 0x514ul &&
          buffer[2] == 0x0f014040ul && buffer[3] == 0x2000000ful &&
          buffer[4] == 0x9abcdef0ul && buffer[5] == 0ul);
}

/* The states DirectX 9 adds: each written when asked for, and not else. */
static void test_state9(void)
{
    struct v9x_eg_3d_state state;
    struct v9x_eg_pm4 stream;
    v9x_u32 at;

    fill_state(&state);
    state.blend_constant = 0ul;
    v9x_eg_pm4_begin(&stream, buffer, BUFFER_DWORDS);
    CHECK(v9x_eg_3d_build_state(&state, &stream) == V9X_STATUS_OK);
    CHECK(find_reg(buffer, stream.count, 0x28414ul) == stream.count &&
          find_reg(buffer, stream.count, 0x28430ul) == stream.count &&
          find_reg(buffer, stream.count, 0x28814ul) == stream.count &&
          find_reg(buffer, stream.count, 0x28b78ul) == stream.count &&
          find_reg(buffer, stream.count, 0xa400ul) == stream.count);

    state.has_depth = 1ul;
    state.depth_32 = 1ul;
    state.depth_gpu = 0x00300000ul;
    state.has_stencil = 1ul;
    state.stencil_gpu = 0x00380000ul;
    state.stencil_ref = 0x11ul;
    state.stencil_mask = 0x22ul;
    state.stencil_write_mask = 0x33ul;
    state.blend_constant = 1ul;
    state.blend_color[0] = 1ul;
    state.blend_color[1] = 2ul;
    state.blend_color[2] = 3ul;
    state.blend_color[3] = 4ul;
    state.poly_offset = 1ul;
    state.poly_scale = 5ul;
    state.poly_units = 6ul;
    state.poly_db_bits = 0xe8ul;
    state.ps_stack = 9ul;
    v9x_eg_pm4_begin(&stream, buffer, BUFFER_DWORDS);
    CHECK(v9x_eg_3d_build_state(&state, &stream) == V9X_STATUS_OK);
    CHECK(walks(buffer, stream.count));
    CHECK(reg_value(buffer, stream.count, 0x28044ul) == 1ul &&
          reg_value(buffer, stream.count, 0x28048ul) == 0x3000ul &&
          reg_value(buffer, stream.count, 0x2804cul) == 0x3800ul &&
          reg_value(buffer, stream.count, 0x28050ul) == 0x3000ul &&
          reg_value(buffer, stream.count, 0x28054ul) == 0x3800ul);
    CHECK(reg_value(buffer, stream.count, 0x28430ul) == 0x332211ul &&
          reg_value(buffer, stream.count, 0x28434ul) == 0x332211ul);
    for (at = 0ul; at < 4ul; ++at) {
        CHECK(reg_value(buffer, stream.count, 0x28414ul + 4ul * at) ==
              at + 1ul);
    }
    CHECK(reg_value(buffer, stream.count, 0x28b78ul) == 0xe8ul &&
          reg_value(buffer, stream.count, 0x28b7cul) == 0ul &&
          reg_value(buffer, stream.count, 0x28b80ul) == 5ul &&
          reg_value(buffer, stream.count, 0x28b84ul) == 6ul &&
          reg_value(buffer, stream.count, 0x28b88ul) == 5ul &&
          reg_value(buffer, stream.count, 0x28b8cul) == 6ul &&
          reg_value(buffer, stream.count, 0x28814ul) == 0x1804ul);
    CHECK(reg_value(buffer, stream.count, 0x28844ul) ==
          (state.ps_gprs | 0x900ul));
    for (at = 0ul; at + 2ul < stream.count; ++at) {
        if (buffer[at] == 0xc0016c00ul) {
            break;
        }
    }
    CHECK(buffer[at + 1ul] == 0ul && buffer[at + 2ul] == 0x01000ffful);

    /* A stencil wants a 24-bit depth beside it and 256 bytes. */
    state.depth_32 = 0ul;
    CHECK(v9x_eg_3d_build_state(&state, &stream) ==
          V9X_STATUS_INVALID_ARGUMENT);
    state.depth_32 = 1ul;
    state.stencil_gpu = 0x00380080ul;
    CHECK(v9x_eg_3d_build_state(&state, &stream) ==
          V9X_STATUS_INVALID_ARGUMENT);
}

/* What a vertex shader adds: its buffers in the vertex shader's slots, its
 * constants, and the card's clipping, division, viewport and culling. */
static void test_vertex(void)
{
    struct v9x_eg_3d_state state;
    struct v9x_eg_3d_ps11 ps11;
    struct v9x_eg_3d_vertex vertex;
    struct v9x_eg_pm4 stream;
    v9x_u32 at;
    v9x_u32 n;

    fill_state(&state);
    state.gpu_high = 0xful;
    state.vertex_stride = 0ul;
    CHECK(v9x_eg_3d_build_state(&state, &stream) ==
          V9X_STATUS_INVALID_ARGUMENT);
    state.own_vertices = 1ul;
    v9x_eg_pm4_begin(&stream, buffer, BUFFER_DWORDS);
    CHECK(v9x_eg_3d_build_state(&state, &stream) == V9X_STATUS_OK);
    /* No vertex buffer from the state itself. */
    for (at = 0ul; at + 1ul < stream.count; ++at) {
        CHECK(buffer[at] != 0xc0086d00ul || buffer[at + 1ul] != 0x580ul);
    }

    memset(&ps11, 0, sizeof(ps11));
    ps11.input_count = 3ul;
    ps11.input[0] = 5u;
    ps11.input[1] = 1u;
    ps11.input[2] = 0u;
    memset(&vertex, 0, sizeof(vertex));
    vertex.buffers = 0x10002ul;
    vertex.buffer[1].gpu = 0x0f200404ul;
    vertex.buffer[1].stride = 36ul;
    vertex.buffer[1].bytes = 3600ul;
    vertex.buffer[16].gpu = 0x0f1ff000ul;
    vertex.buffer[16].stride = 16ul;
    vertex.buffer[16].bytes = 8192ul;
    vertex.constants_gpu = 0x0f200000ul;
    vertex.constants_bytes = 272ul;
    for (n = 0ul; n < 6ul; ++n) {
        vertex.viewport[n] = 0x40ul + n;
    }
    vertex.z_range[1] = 0x3f800000ul;
    vertex.z_clip = 1ul;
    vertex.cull = 2ul;
    vertex.flat = 1ul;
    vertex.primitive = V9X_EG_PRIM_TRIANGLE_STRIP;
    vertex.count = 9ul;
    v9x_eg_pm4_begin(&stream, buffer, BUFFER_DWORDS);
    CHECK(v9x_eg_3d_build_vertex(&state, &ps11, &vertex, &stream) ==
          V9X_STATUS_OK);
    CHECK(walks(buffer, stream.count));
    CHECK(buffer[0] == 0xc0086d00ul && buffer[1] == 0x588ul &&
          buffer[2] == 0x0f200404ul && buffer[3] == 3599ul &&
          buffer[4] == ((36ul << 8) | 0xful) && buffer[9] == 0xc0000000ul);
    CHECK(buffer[10] == 0xc0086d00ul && buffer[11] == 0x600ul &&
          buffer[12] == 0x0f1ff000ul);
    CHECK(reg_value(buffer, stream.count, 0x28180ul) == 2ul &&
          reg_value(buffer, stream.count, 0x28980ul) == 0x0f0f2000ul);
    for (n = 0ul; n < 6ul; ++n) {
        CHECK(reg_value(buffer, stream.count, 0x2843cul + 4ul * n) ==
              0x40ul + n);
    }
    CHECK(reg_value(buffer, stream.count, 0x282d4ul) == 0x3f800000ul &&
          reg_value(buffer, stream.count, 0x28818ul) == 0x43ful &&
          reg_value(buffer, stream.count, 0x28810ul) == 0x01080000ul &&
          reg_value(buffer, stream.count, 0x28814ul) == 5ul &&
          reg_value(buffer, stream.count, 0x286d4ul) == 1ul);
    CHECK(find_reg(buffer, stream.count, 0x28644ul) == stream.count &&
          reg_value(buffer, stream.count, 0x28648ul) == 0x501ul &&
          reg_value(buffer, stream.count, 0x2864cul) == 0x500ul);

    vertex.z_clip = 0ul;
    vertex.cull = 3ul;
    vertex.flat = 0ul;
    state.poly_offset = 1ul;
    v9x_eg_pm4_begin(&stream, buffer, BUFFER_DWORDS);
    CHECK(v9x_eg_3d_build_vertex(&state, &ps11, &vertex, &stream) ==
          V9X_STATUS_OK);
    CHECK(reg_value(buffer, stream.count, 0x28810ul) == 0x0d080000ul &&
          reg_value(buffer, stream.count, 0x28814ul) == 0x1806ul &&
          find_reg(buffer, stream.count, 0x286d4ul) == stream.count);

    /* User clip planes: PA_CL_UCP_0_X on, and UCP_ENA a bit each. */
    CHECK(find_reg(buffer, stream.count, 0x285bcul) == stream.count);
    vertex.planes = 2ul;
    for (n = 0ul; n < 8ul; ++n) {
        vertex.plane[n / 4ul][n % 4ul] = 0x51ul + n;
    }
    v9x_eg_pm4_begin(&stream, buffer, BUFFER_DWORDS);
    CHECK(v9x_eg_3d_build_vertex(&state, &ps11, &vertex, &stream) ==
          V9X_STATUS_OK);
    CHECK(walks(buffer, stream.count) &&
          reg_value(buffer, stream.count, 0x28810ul) == 0x0d080003ul);
    for (n = 0ul; n < 8ul; ++n) {
        CHECK(reg_value(buffer, stream.count, 0x285bcul + 4ul * n) ==
              0x51ul + n);
    }
    vertex.planes = 7ul;
    CHECK(v9x_eg_3d_build_vertex(&state, &ps11, &vertex, &stream) ==
          V9X_STATUS_INVALID_ARGUMENT);
    vertex.planes = 0ul;

    /* The draw, from the vertices in order and by indices. */
    v9x_eg_pm4_begin(&stream, buffer, BUFFER_DWORDS);
    v9x_eg_3d_draw_vertex(&stream, &vertex, 0xful);
    CHECK(walks(buffer, stream.count) && buffer[2] == 6ul &&
          buffer[7] == 0xc0012d00ul && buffer[8] == 9ul &&
          buffer[9] == 2ul);
    vertex.indexed = 1ul;
    vertex.index_gpu = 0x0f200802ul;
    v9x_eg_pm4_begin(&stream, buffer, BUFFER_DWORDS);
    v9x_eg_3d_draw_vertex(&stream, &vertex, 0xful);
    CHECK(walks(buffer, stream.count) && buffer[7] == 0xc0032b00ul &&
          buffer[8] == 0x0f200802ul && buffer[9] == 0xful &&
          buffer[10] == 9ul && buffer[11] == 0ul);

    /* What the hardware cannot take writes nothing. */
    v9x_eg_pm4_begin(&stream, buffer, BUFFER_DWORDS);
    vertex.buffer[1].stride = 2048ul;
    CHECK(v9x_eg_3d_build_vertex(&state, &ps11, &vertex, &stream) ==
          V9X_STATUS_INVALID_ARGUMENT);
    vertex.buffer[1].stride = 36ul;
    vertex.primitive = 1ul;
    CHECK(v9x_eg_3d_build_vertex(&state, &ps11, &vertex, &stream) ==
          V9X_STATUS_INVALID_ARGUMENT);
    vertex.primitive = V9X_EG_PRIM_TRIANGLE_LIST;
    state.own_vertices = 0ul;
    CHECK(v9x_eg_3d_build_vertex(&state, &ps11, &vertex, &stream) ==
          V9X_STATUS_INVALID_ARGUMENT && stream.count == 0ul);
}

/* A volume: 8888 rows on 256 bytes, each level's slices together. */
static void test_volume(void)
{
    v9x_u32 offsets[V9X_EG_MIP_LEVELS_MAX];
    v9x_u32 slices[V9X_EG_MIP_LEVELS_MAX];
    v9x_u32 pitches[V9X_EG_MIP_LEVELS_MAX];
    v9x_u32 total = 0ul;

    CHECK(v9x_eg_3d_volume_layout(V9X_EG_COLOR_8_8_8_8, 8ul, 4ul, 16ul, 5ul,
                                  offsets, slices, pitches, &total) == 1);
    CHECK(slices[0] == 0x400ul && slices[1] == 0x200ul &&
          slices[2] == 0x100ul && slices[4] == 0x100ul);
    CHECK(offsets[0] == 0ul && offsets[1] == 0x4000ul &&
          offsets[2] == 0x5000ul && offsets[3] == 0x5400ul &&
          offsets[4] == 0x5600ul && total == 0x5700ul);
    CHECK(pitches[0] == 64ul && pitches[4] == 64ul);
    CHECK(v9x_eg_3d_volume_layout(V9X_EG_COLOR_5_6_5, 256ul, 1ul, 1ul, 1ul,
                                  offsets, slices, pitches, &total) == 1 &&
          pitches[0] == 256ul && total == 0x200ul);
    CHECK(v9x_eg_3d_volume_layout(V9X_EG_COLOR_8_8_8_8, 8ul, 4ul, 16ul, 6ul,
                                  offsets, slices, pitches, &total) == 0);
    CHECK(v9x_eg_3d_volume_layout(V9X_EG_COLOR_8_8_8_8, 8ul, 4ul, 6ul, 1ul,
                                  offsets, slices, pitches, &total) == 0);
    CHECK(v9x_eg_3d_volume_layout(V9X_EG_FORMAT_BC1, 32ul, 32ul, 4ul, 1ul,
                                  offsets, slices, pitches, &total) == 0);
}

/* ---- Only what changes ----------------------------------------------- */

/* A card as far as its state goes. A clear leaves each register a value of
 * its own that no draw sets. */
struct card {
    v9x_u32 context[1024];
    v9x_u32 written[1024];
    v9x_u32 resource[16][8];
    v9x_u32 sampler[16][3];
};

static void card_takes(struct card *card, const v9x_u32 *dwords,
                       v9x_u32 count)
{
    v9x_u32 at = 0ul;
    v9x_u32 n;

    memset(card->written, 0, sizeof(card->written));
    while (at < count) {
        v9x_u32 op = op_of(dwords[at]);
        v9x_u32 body = body_of(dwords[at]);

        if (dwords[at] == V9X_EG_PACKET2) {
            ++at;
            continue;
        }
        for (n = 0ul; op == V9X_EG_P3_CLEAR_STATE && n < 1024ul; ++n) {
            card->context[n] = 0xc1ea0000ul | n;
        }
        for (n = 0ul; op == V9X_EG_P3_SET_CONTEXT_REG && n + 1ul < body;
             ++n) {
            card->context[dwords[at + 1ul] + n] = dwords[at + 2ul + n];
            card->written[dwords[at + 1ul] + n] = 1ul;
        }
        if (op == V9X_EG_P3_SET_RESOURCE && dwords[at + 1ul] < 128ul) {
            memcpy(card->resource[dwords[at + 1ul] / 8ul], &dwords[at + 2ul],
                   32u);
        }
        if (op == V9X_EG_P3_SET_SAMPLER && dwords[at + 1ul] < 48ul) {
            memcpy(card->sampler[dwords[at + 1ul] / 3ul], &dwords[at + 2ul],
                   12u);
        }
        at += 1ul + body;
    }
}

static v9x_u32 shadow_seed;

static v9x_u32 roll(v9x_u32 count)
{
    shadow_seed = shadow_seed * 1664525ul + 1013904223ul;
    return ((shadow_seed >> 16) & 0x7ffful) % count;
}

struct any_draw {
    struct v9x_eg_3d_state state;
    struct v9x_eg_3d_ps11 ps11;
    struct v9x_eg_3d_vertex vertex;
    v9x_u32 translated;
    v9x_u32 transformed;
};

/* A few values of each thing, so that many draws agree and many do not. */
static void roll_draw(struct any_draw *draw)
{
    v9x_u32 n;

    fill_state(&draw->state);
    draw->state.ps_gpu += 256ul * roll(3ul);
    draw->state.target_gpu += 0x100000ul * roll(2ul) * 8ul;
    draw->state.has_depth = roll(4ul) != 0ul ? 1ul : 0ul;
    draw->state.depth_control = v9x_eg_3d_depth_control(1ul, roll(2ul), 3ul);
    draw->state.blend_control = v9x_eg_3d_blend(roll(2ul), 5ul, 6ul);
    draw->state.blend_constant = roll(4ul) == 0ul ? 1ul : 0ul;
    draw->state.blend_color[1] = roll(3ul);
    draw->state.masked_channels = roll(4ul) == 0ul ? 2ul : 0ul;
    draw->state.write_alpha = roll(2ul);
    draw->state.kill = roll(2ul);
    draw->state.scissor_left = roll(3ul);
    draw->state.alpha_ref = roll(3ul);
    draw->state.has_texture = roll(2ul);
    draw->state.texture_gpu += 0x10000ul * roll(3ul);
    if (draw->state.has_depth != 0ul && roll(3ul) == 0ul) {
        draw->state.depth_32 = 1ul;
        draw->state.has_stencil = 1ul;
        draw->state.stencil_gpu = 0x00380000ul;
        draw->state.stencil_ref = roll(3ul);
    }
    if (roll(4ul) == 0ul) {
        draw->state.poly_offset = 1ul;
        draw->state.poly_units = roll(3ul);
    }
    memset(&draw->ps11, 0, sizeof(draw->ps11));
    memset(&draw->vertex, 0, sizeof(draw->vertex));
    draw->translated = roll(4ul) != 0ul ? 1ul : 0ul;
    draw->transformed = draw->translated != 0ul ? roll(2ul) : 0ul;
    draw->state.has_texture &= 1ul - draw->translated;
    draw->ps11.export_count = 11ul;
    draw->ps11.input_count = 1ul + roll(4ul);
    for (n = 0ul; n < draw->ps11.input_count; ++n) {
        draw->ps11.input[n] = (v9x_u8)roll(11ul);
    }
    draw->ps11.position = roll(4ul) == 0ul ? 2ul : 0ul;
    draw->ps11.face = roll(4ul) == 0ul ? 3ul : 0ul;
    draw->ps11.constants_gpu = 0x0f200000ul + 256ul * roll(4ul);
    draw->ps11.constants_bytes = 256ul;
    draw->ps11.textures = roll(16ul);
    for (n = 0ul; n < 4ul; ++n) {
        struct v9x_eg_3d_texture *texture = &draw->ps11.texture[n];

        texture->gpu = 0x00400000ul + 0x10000ul * roll(3ul);
        texture->width = texture->height = 64ul;
        texture->pitch = 64ul;
        texture->levels = 1ul;
        texture->format = V9X_EG_COLOR_8_8_8_8;
        texture->sampler_word0 = v9x_eg_3d_sampler(roll(2ul), 1ul, 0ul, 0ul);
    }
    if (draw->transformed == 0ul) {
        return;
    }
    draw->state.own_vertices = 1ul;
    draw->vertex.buffers = 1ul;
    draw->vertex.buffer[0].gpu = 0x0f210000ul;
    draw->vertex.buffer[0].stride = 32ul;
    draw->vertex.buffer[0].bytes = 320ul;
    draw->vertex.constants_gpu = 0x0f220000ul + 256ul * roll(4ul);
    draw->vertex.constants_bytes = roll(4ul) != 0ul ? 512ul : 0ul;
    draw->vertex.viewport[0] = roll(3ul);
    draw->vertex.z_range[1] = roll(2ul);
    draw->vertex.z_clip = roll(2ul);
    draw->vertex.cull = 1ul + roll(3ul);
    draw->vertex.flat = roll(4ul) == 0ul ? 1ul : 0ul;
    draw->vertex.planes = roll(4ul) == 0ul ? 1ul + roll(6ul) : 0ul;
    for (n = 0ul; n < 4ul * draw->vertex.planes; ++n) {
        draw->vertex.plane[n / 4ul][n % 4ul] = roll(3ul);
    }
    draw->vertex.primitive = V9X_EG_PRIM_TRIANGLE_LIST;
    draw->vertex.count = 9ul;
}

static int build_draw(const struct any_draw *draw, struct v9x_eg_pm4 *stream)
{
    v9x_eg_3d_default_state(stream, 0ul);
    if (v9x_eg_3d_build_state(&draw->state, stream) != V9X_STATUS_OK ||
        (draw->translated != 0ul &&
         v9x_eg_3d_build_ps11(&draw->state, &draw->ps11, stream) !=
             V9X_STATUS_OK) ||
        (draw->transformed != 0ul &&
         v9x_eg_3d_build_vertex(&draw->state, &draw->ps11, &draw->vertex,
                                stream) != V9X_STATUS_OK)) {
        return 0;
    }
    if (draw->transformed != 0ul) {
        v9x_eg_3d_draw_vertex(stream, &draw->vertex, 0ul);
    } else {
        v9x_eg_3d_draw(stream, 9ul);
    }
    v9x_eg_pm4_pad(stream);
    return stream->overflow == 0ul;
}

/* Two cards, one sent whole streams and one what differs, are alike at each
 * draw: in every register the draw or the default context sets, and in the
 * textures and samplers it reads. */
static void test_shadow(void)
{
    static struct v9x_eg_pm4_shadow shadow;
    static struct card whole;
    static struct card less;
    static v9x_u32 other[BUFFER_DWORDS];
    static struct any_draw draw;
    static struct any_draw last;
    struct v9x_eg_pm4 a;
    struct v9x_eg_pm4 b;
    v9x_u32 whole_dwords = 0ul;
    v9x_u32 less_dwords = 0ul;
    v9x_u32 wrong = 0ul;
    v9x_u32 n;
    v9x_u32 reg;
    v9x_u32 used;

    memset(&shadow, 0, sizeof(shadow));
    memset(&less, 0xee, sizeof(less));
    shadow_seed = 0x68f9ul;
    for (n = 0ul; n < 4000ul && wrong == 0ul; ++n) {
        roll_draw(&draw);
        v9x_eg_pm4_begin(&a, buffer, BUFFER_DWORDS);
        v9x_eg_pm4_begin(&b, other, BUFFER_DWORDS);
        b.shadow = &shadow;
        /* Whatever the card holds by then. */
        if (roll(20ul) == 0ul) {
            v9x_eg_pm4_shadow_forget(&shadow);
            memset(&less, 0xdd, sizeof(less));
        }
        if (!build_draw(&draw, &a) || !build_draw(&draw, &b)) {
            CHECK(!"a random draw does not build");
            return;
        }
        /* One that is built and never sent. */
        if (roll(20ul) == 0ul) {
            v9x_eg_pm4_shadow_forget(&shadow);
            continue;
        }
        CHECK(walks(buffer, a.count) && walks(other, b.count));
        card_takes(&whole, buffer, a.count);
        card_takes(&less, other, b.count);
        whole_dwords += a.count;
        less_dwords += b.count;
        for (reg = 0ul; reg < 1024ul; ++reg) {
            if (whole.written[reg] != 0ul &&
                whole.context[reg] != less.context[reg]) {
                printf("draw %lu register %lx: %lx, whole %lx\n",
                       (unsigned long)n,
                       (unsigned long)(0x28000ul + 4ul * reg),
                       (unsigned long)less.context[reg],
                       (unsigned long)whole.context[reg]);
                ++wrong;
            }
        }
        /* The constant buffers whole and ahead of the last sync, as a
         * card needs them though a register keeps its value. */
        if (draw.translated != 0ul) {
            CHECK(less.written[0x50] != 0ul && less.written[0x250] != 0ul);
        }
        if (draw.transformed != 0ul &&
            draw.vertex.constants_bytes != 0ul) {
            CHECK(less.written[0x60] != 0ul && less.written[0x260] != 0ul);
            CHECK(find_reg(other, b.count, 0x28980ul) <
                  find_reg(other, b.count, 0x8958ul));
        }
        used = draw.translated != 0ul ? draw.ps11.textures
                                      : draw.state.has_texture;
        for (reg = 0ul; reg < 4ul; ++reg) {
            if ((used & (1ul << reg)) != 0ul &&
                (memcmp(whole.resource[reg], less.resource[reg], 32u) != 0 ||
                 memcmp(whole.sampler[reg], less.sampler[reg], 12u) != 0)) {
                printf("draw %lu texture %lu\n", (unsigned long)n,
                       (unsigned long)reg);
                ++wrong;
            }
        }
    }
    CHECK(wrong == 0ul);
    CHECK(less_dwords * 2ul < whole_dwords);

    /* The same draw again: the caches, the vertices and the draw. */
    last = draw;
    v9x_eg_pm4_begin(&b, other, BUFFER_DWORDS);
    b.shadow = &shadow;
    CHECK(build_draw(&last, &b));
    v9x_eg_pm4_begin(&b, other, BUFFER_DWORDS);
    b.shadow = &shadow;
    CHECK(build_draw(&last, &b) && b.count <= 64ul &&
          find_reg(other, b.count, 0x28c60ul) == b.count);
    printf("eg_3d shadow: %lu dwords for %lu\n", (unsigned long)less_dwords,
           (unsigned long)whole_dwords);
}

unsigned int v9x_run_eg_3d_tests(void)
{
    failures = 0u;
    test_shadow();
    test_state9();
    test_vertex();
    test_volume();
    test_packets();
    test_cp_streams();
    test_gpu_init();
    test_gpu_init_caicos();
    test_gpu_init_juniper();
    test_gpu_init_redwood();
    test_gpu_init_turks();
    test_words();
    test_state();
    test_state_high();
    test_state_vertex_cache();
    test_mip();
    test_cube();
    test_bc();
    test_draw();
    return failures;
}
