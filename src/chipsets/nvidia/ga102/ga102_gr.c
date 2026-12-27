/*
 * GA102 graphics engine set-up as register steps; see
 * include\velocity9x\ga102_gr.h. Pure policy, no I/O. Each function names
 * the nouveau function it follows; nouveau's notice:
 *
 * Copyright 2010, 2012, 2018 Red Hat Inc.
 *
 * Permission is hereby granted, free of charge, to any person obtaining a
 * copy of this software and associated documentation files (the "Software"),
 * to deal in the Software without restriction, including without limitation
 * the rights to use, copy, modify, merge, publish, distribute, sublicense,
 * and/or sell copies of the Software, and to permit persons to whom the
 * Software is furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in
 * all copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT.  IN NO EVENT SHALL
 * THE COPYRIGHT HOLDER(S) OR AUTHOR(S) BE LIABLE FOR ANY CLAIM, DAMAGES OR
 * OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE,
 * ARISING FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR
 * OTHER DEALINGS IN THE SOFTWARE.
 */
#include "velocity9x/ga102_gr.h"

/* gf100.h's PPC_UNIT and TPC_UNIT. */
#define V9X_GA102_PPC_REG(gpc, ppc, offset) \
    V9X_GA102_GPC(gpc, 0x3000ul + (ppc) * 0x200ul + (offset))
#define V9X_GA102_TPC_REG(gpc, tpc, offset) \
    V9X_GA102_GPC(gpc, 0x4000ul + (tpc) * 0x800ul + (offset))

/* Clears an error register and lets it report. */
#define V9X_GA102_REPORT             0xc0000000ul
#define V9X_GA102_ALL                0xfffffffful
/* A tile no GPC draws. */
#define V9X_GA102_NO_TILE            0xfful

static v9x_u32 v9x_ga102_bits(v9x_u32 value)
{
    v9x_u32 count = 0ul;

    while (value != 0ul) {
        value &= value - 1ul;
        ++count;
    }
    return count;
}

/* ---- The units. ---- */

/* gm200_gr_oneinit_tiles: three maps it holds as tables. */
static int v9x_ga102_tiles_known(struct v9x_ga102_gr *gr)
{
    static const v9x_u8 map_6_24[24] = {
        0, 1, 2, 3, 4, 5, 3, 4, 5, 0, 1, 2, 0, 1, 2, 3, 4, 5, 3, 4, 5, 0, 1, 2
    };
    static const v9x_u8 map_4_16[16] = {
        0, 1, 2, 3, 2, 3, 0, 1, 3, 0, 1, 2, 1, 2, 3, 0
    };
    static const v9x_u8 map_2_8[8] = { 0, 1, 1, 0, 0, 1, 1, 0 };
    const v9x_u8 *map;
    v9x_u32 index;

    if (gr->read.gpcs == 2ul && gr->total == 8ul) {
        map = map_2_8;
        gr->row_offset = 1ul;
    } else if (gr->read.gpcs == 4ul && gr->total == 16ul) {
        map = map_4_16;
        gr->row_offset = 4ul;
    } else if (gr->read.gpcs == 6ul && gr->total == 24ul) {
        map = map_6_24;
        gr->row_offset = 5ul;
    } else {
        return 0;
    }
    for (index = 0ul; index < gr->total; ++index) {
        gr->tile[index] = map[index];
    }
    return 1;
}

/* The shift between rows of tiles: a table, then the first prime that does
 * not divide the count. */
static v9x_u32 v9x_ga102_row_offset(v9x_u32 total)
{
    static const v9x_u8 primes[17] = {
        3, 5, 7, 11, 13, 17, 19, 23, 29, 31, 37, 41, 43, 47, 53, 59, 61
    };
    v9x_u32 index;

    switch (total) {
    case 15ul:
    case 10ul:
        return 6ul;
    case 14ul:
        return 5ul;
    case 13ul:
    case 3ul:
        return 2ul;
    case 11ul:
        return 7ul;
    case 7ul:
    case 5ul:
    case 2ul:
    case 1ul:
        return 1ul;
    default:
        break;
    }
    for (index = 0ul; index < 17ul; ++index) {
        if (total % primes[index] != 0ul) {
            return primes[index];
        }
    }
    return 3ul;
}

/* gf100_gr_oneinit_tiles: GPCs take tiles in proportion to their TPCs. The
 * comparison is unsigned there, so it is here. */
static void v9x_ga102_tiles(struct v9x_ga102_gr *gr)
{
    v9x_u32 order[V9X_GA102_MAX_GPCS];
    v9x_u32 share[V9X_GA102_MAX_GPCS];
    v9x_u32 error[V9X_GA102_MAX_GPCS];
    v9x_u32 gpcs = gr->read.gpcs;
    v9x_u32 most = 0ul;
    v9x_u32 factor;
    v9x_u32 whole;
    v9x_u32 index;
    v9x_u32 at;
    v9x_u32 swap;
    int sorted = 0;

    for (index = 0ul; index < V9X_GA102_MAX_TPCS; ++index) {
        gr->tile[index] = V9X_GA102_NO_TILE;
    }
    if (v9x_ga102_tiles_known(gr)) {
        return;
    }
    gr->row_offset = v9x_ga102_row_offset(gr->total);

    for (index = 0ul; index < gpcs; ++index) {
        order[index] = index;
        if (gr->read.tpcs[index] > most) {
            most = gr->read.tpcs[index];
        }
    }
    while (!sorted) {
        sorted = 1;
        for (index = 0ul; index + 1ul < gpcs; ++index) {
            if (gr->read.tpcs[order[index + 1ul]] >
                gr->read.tpcs[order[index]]) {
                swap = order[index];
                order[index] = order[index + 1ul];
                order[index + 1ul] = swap;
                sorted = 0;
            }
        }
    }

    factor = ((gpcs * most) & 1ul) != 0ul ? 2ul : 1ul;
    whole = gpcs * most * factor;
    for (index = 0ul; index < gpcs; ++index) {
        share[index] = gr->read.tpcs[order[index]] * gpcs * factor;
        error[index] = share[index] + index * most * factor - whole / 2ul;
    }
    for (at = 0ul; at < gr->total; ) {
        for (index = 0ul; index < gpcs; ++index) {
            if (error[index] * 2ul >= whole) {
                /* nouveau's array is longer than the count; ours is not. */
                if (at < V9X_GA102_MAX_TPCS) {
                    gr->tile[at] = order[index];
                }
                ++at;
                error[index] -= whole;
            }
            error[index] += share[index];
        }
    }
}

/* gv100_gr_scg_estimate_perf: how good the units left would be with one TPC
 * taken away. Pixel rate counts most, then live PPCs, then balance. */
static v9x_u32 v9x_ga102_left(const struct v9x_ga102_gr *gr,
                              const v9x_u32 *have, v9x_u32 less_gpc,
                              v9x_u32 less_tpc)
{
    v9x_u32 counts[V9X_GA102_MAX_GPCS];
    v9x_u32 gpcs = gr->read.gpcs;
    v9x_u32 slowest = 512ul;
    v9x_u32 live = 0ul;
    v9x_u32 sum = 0ul;
    v9x_u32 most = 0ul;
    v9x_u32 apart = 0ul;
    v9x_u32 mask;
    v9x_u32 rate;
    v9x_u32 gpc;
    v9x_u32 ppc;

    for (gpc = 0ul; gpc < gpcs; ++gpc) {
        mask = have[gpc];
        if (gpc == less_gpc) {
            mask &= ~(1ul << less_tpc);
        }
        counts[gpc] = v9x_ga102_bits(mask);
        sum += counts[gpc];
        if (counts[gpc] > most) {
            most = counts[gpc];
        }
        rate = 512ul * counts[gpc] / gr->read.tpcs[gpc];
        if (rate < slowest) {
            slowest = rate;
        }
        for (ppc = 0ul; ppc < V9X_GA102_PPCS_PER_GPC; ++ppc) {
            if ((gr->read.masks[gpc][ppc] & mask) != 0ul) {
                ++live;
            }
        }
    }
    if (most == 0ul) {
        return 0ul;
    }
    sum = 512ul * sum / gpcs;
    for (gpc = 0ul; gpc < gpcs; ++gpc) {
        rate = 512ul * counts[gpc];
        apart += sum > rate ? sum - rate : rate - sum;
    }
    apart = apart / gpcs / most;
    return 1024ul * 1024ul * slowest +
           1024ul * (512ul * live / gr->ppcs) + (512ul - apart);
}

/* gv100_gr_oneinit_sm_id: numbers go to the TPCs whose loss would cost
 * least, one after another. */
static void v9x_ga102_shaders(struct v9x_ga102_gr *gr)
{
    v9x_u32 have[V9X_GA102_MAX_GPCS];
    v9x_u32 index;
    v9x_u32 gpc;
    v9x_u32 tpc;
    v9x_u32 value;
    v9x_u32 best;
    int any;

    for (gpc = 0ul; gpc < gr->read.gpcs; ++gpc) {
        have[gpc] = (1ul << gr->read.tpcs[gpc]) - 1ul;
    }
    for (index = 0ul; index < gr->total; ++index) {
        any = 0;
        best = 0ul;
        for (gpc = 0ul; gpc < gr->read.gpcs; ++gpc) {
            for (tpc = 0ul; tpc < gr->read.tpcs[gpc]; ++tpc) {
                if ((have[gpc] & (1ul << tpc)) == 0ul) {
                    continue;
                }
                value = v9x_ga102_left(gr, have, gpc, tpc);
                if (!any || value > best) {
                    any = 1;
                    best = value;
                    gr->sm_gpc[index] = gpc;
                    gr->sm_tpc[index] = tpc;
                }
            }
        }
        have[gr->sm_gpc[index]] &= ~(1ul << gr->sm_tpc[index]);
    }
}

v9x_status v9x_ga102_gr_units(const struct v9x_ga102_gr_read *read,
                              struct v9x_ga102_gr *gr)
{
    v9x_u32 gpc;
    v9x_u32 ppc;
    v9x_u32 seen;
    v9x_u32 mask;
    v9x_u32 count;

    if (read->gpcs == 0ul || read->gpcs > V9X_GA102_MAX_GPCS) {
        return V9X_STATUS_INVALID_ARGUMENT;
    }
    gr->read = *read;
    gr->units.gpcs = read->gpcs;
    gr->total = 0ul;
    gr->ppcs = 0ul;
    gr->fewest = V9X_GA102_TPCS_PER_GPC;
    for (gpc = 0ul; gpc < V9X_GA102_MAX_GPCS; ++gpc) {
        for (ppc = 0ul; ppc < V9X_GA102_PPCS_PER_GPC; ++ppc) {
            gr->units.tpcs[gpc][ppc] = 0ul;
        }
    }
    for (gpc = 0ul; gpc < read->gpcs; ++gpc) {
        if (read->tpcs[gpc] == 0ul ||
            read->tpcs[gpc] > V9X_GA102_TPCS_PER_GPC) {
            return V9X_STATUS_INVALID_ARGUMENT;
        }
        /* Every TPC is behind exactly one PPC, and they are numbered
         * without gaps: the shader numbering depends on both. */
        seen = 0ul;
        for (ppc = 0ul; ppc < V9X_GA102_PPCS_PER_GPC; ++ppc) {
            mask = read->masks[gpc][ppc];
            count = v9x_ga102_bits(mask);
            if ((mask & seen) != 0ul || count > 2ul) {
                return V9X_STATUS_INVALID_ARGUMENT;
            }
            seen |= mask;
            gr->units.tpcs[gpc][ppc] = count;
            if (count != 0ul) {
                ++gr->ppcs;
                if (count < gr->fewest) {
                    gr->fewest = count;
                }
            }
        }
        if (seen != (1ul << read->tpcs[gpc]) - 1ul) {
            return V9X_STATUS_INVALID_ARGUMENT;
        }
        gr->total += read->tpcs[gpc];
    }
    v9x_ga102_tiles(gr);
    v9x_ga102_shaders(gr);
    return V9X_STATUS_OK;
}

/* ---- The steps. ---- */

void v9x_ga102_steps_init(struct v9x_ga102_steps *list,
                          struct v9x_ga102_step *steps, v9x_u32 max)
{
    list->steps = steps;
    list->max = max;
    list->count = 0ul;
    list->overflow = 0ul;
}

static void v9x_ga102_step(struct v9x_ga102_steps *list, v9x_u32 op,
                           v9x_u32 address, v9x_u32 mask, v9x_u32 value)
{
    struct v9x_ga102_step *step;

    if (list->count >= list->max) {
        list->overflow = 1ul;
        return;
    }
    step = &list->steps[list->count++];
    step->op = op;
    step->address = address;
    step->mask = mask;
    step->value = value;
}

static void v9x_ga102_set(struct v9x_ga102_steps *list, v9x_u32 address,
                          v9x_u32 value)
{
    v9x_ga102_step(list, V9X_GA102_STEP_WRITE, address, 0ul, value);
}

static void v9x_ga102_change(struct v9x_ga102_steps *list, v9x_u32 address,
                             v9x_u32 mask, v9x_u32 value)
{
    v9x_ga102_step(list, V9X_GA102_STEP_MASK, address, mask, value);
}

/* gv100_gr_nonpes_aware_tpc: a TPC's number counted PPC by PPC, which is
 * how the TPC registers are laid out. */
static v9x_u32 v9x_ga102_place(const struct v9x_ga102_gr *gr, v9x_u32 gpc,
                               v9x_u32 tpc)
{
    v9x_u32 before = 0ul;
    v9x_u32 ppc;
    v9x_u32 mask;

    for (ppc = 0ul; ppc < V9X_GA102_PPCS_PER_GPC; ++ppc) {
        mask = gr->read.masks[gpc][ppc];
        if ((mask & (1ul << tpc)) != 0ul) {
            return before + v9x_ga102_bits(mask & ((1ul << tpc) - 1ul));
        }
        before += v9x_ga102_bits(mask);
    }
    return before;
}

/* tu102_gr_init_zcull: which depth-cull bank each tile uses. */
static void v9x_ga102_depth_cull(const struct v9x_ga102_gr *gr,
                                 struct v9x_ga102_steps *list)
{
    v9x_u32 banks[V9X_GA102_MAX_GPCS];
    v9x_u32 inverse = (0x00800000ul + gr->total - 1ul) / gr->total;
    v9x_u32 at;
    v9x_u32 index;
    v9x_u32 data;

    for (index = 0ul; index < V9X_GA102_MAX_GPCS; ++index) {
        banks[index] = 0ul;
    }
    for (at = 0ul; at < V9X_GA102_MAX_TPCS; at += 8ul) {
        data = 0ul;
        for (index = 0ul; index < 8ul && at + index < gr->total; ++index) {
            data |= banks[gr->tile[at + index]]++ << (index * 4ul);
        }
        v9x_ga102_set(list, 0x418980ul + at / 2ul, data);
    }
    for (index = 0ul; index < gr->read.gpcs; ++index) {
        v9x_ga102_set(list, V9X_GA102_GPC(index, 0x0914ul),
                      (gr->row_offset << 8) | gr->read.tpcs[index]);
        v9x_ga102_set(list, V9X_GA102_GPC(index, 0x0910ul),
                      0x00040000ul | gr->total);
        v9x_ga102_set(list, V9X_GA102_GPC(index, 0x0918ul), inverse);
    }
    v9x_ga102_set(list, 0x41bfd4ul, inverse);
}

/* gf100_gr_init_num_tpc_per_gpc: always to 405870h, to 406028h too when the
 * engine is set up. */
static void v9x_ga102_tpc_counts(const struct v9x_ga102_gr *gr, int both,
                                 struct v9x_ga102_steps *list)
{
    v9x_u32 data = 0ul;
    v9x_u32 index;

    for (index = 0ul; index < gr->read.gpcs; ++index) {
        data |= gr->read.tpcs[index] << (index * 4ul);
    }
    /* Seven GPCs at most, so the last three of the four are zero. */
    for (index = 0ul; index < 4ul; ++index) {
        if (both) {
            v9x_ga102_set(list, 0x406028ul + index * 4ul, data);
        }
        v9x_ga102_set(list, 0x405870ul + index * 4ul, data);
        data = 0ul;
    }
}

/* tu102_gr_init_fs: the shader numbers, the tables that spread work, the
 * counts. */
static void v9x_ga102_work_maps(const struct v9x_ga102_gr *gr,
                                struct v9x_ga102_steps *list)
{
    v9x_u32 spread[(V9X_GA102_MAX_TPCS + 3ul) / 4ul];
    v9x_u32 numbers[16];
    v9x_u32 skip[8];
    v9x_u32 index;
    v9x_u32 gpc;
    v9x_u32 tpc;
    v9x_u32 ppc;
    v9x_u32 count;
    v9x_u32 mask;

    /* gp100_grctx_generate_smid_config. */
    for (index = 0ul; index < (V9X_GA102_MAX_TPCS + 3ul) / 4ul; ++index) {
        spread[index] = 0ul;
    }
    for (index = 0ul; index < 16ul; ++index) {
        numbers[index] = 0ul;
    }
    for (index = 0ul; index < gr->total; ++index) {
        gpc = gr->sm_gpc[index];
        tpc = gr->sm_tpc[index];
        spread[index / 4ul] |= ((gpc << 4) | tpc) << ((index % 4ul) * 8ul);
        numbers[gpc + V9X_GA102_MAX_GPCS * (tpc / 4ul)] |=
            index << ((tpc % 4ul) * 8ul);
    }
    for (index = 0ul; index < (gr->total + 3ul) / 4ul; ++index) {
        v9x_ga102_set(list, 0x405b60ul + index * 4ul, spread[index]);
    }
    for (index = 0ul; index < 16ul; ++index) {
        v9x_ga102_set(list, 0x405ba0ul + index * 4ul, numbers[index]);
    }

    /* gk104_grctx_generate_gpc_tpc_nr. */
    v9x_ga102_set(list, 0x405b00ul, (gr->total << 8) | gr->read.gpcs);

    for (index = 0ul; index < gr->total; ++index) {
        gpc = gr->sm_gpc[index];
        tpc = v9x_ga102_place(gr, gpc, gr->sm_tpc[index]);
        v9x_ga102_set(list, V9X_GA102_GPC(gpc, 0x0c10ul + tpc * 4ul), index);
    }

    /* gm200_grctx_generate_dist_skip_table: the TPCs a PPC has above the
     * fewest any PPC has. */
    for (index = 0ul; index < 8ul; ++index) {
        skip[index] = 0ul;
    }
    for (gpc = 0ul; gpc < gr->read.gpcs; ++gpc) {
        for (ppc = 0ul; ppc < V9X_GA102_PPCS_PER_GPC; ++ppc) {
            mask = gr->read.masks[gpc][ppc];
            for (count = gr->units.tpcs[gpc][ppc]; count > gr->fewest;
                 --count) {
                mask &= mask - 1ul;
            }
            mask ^= gr->read.masks[gpc][ppc];
            skip[gpc / 4ul] |= mask << ((gpc % 4ul) * 8ul);
        }
    }
    for (index = 0ul; index < 8ul; ++index) {
        v9x_ga102_set(list, 0x4064d0ul + index * 4ul, skip[index]);
    }

    v9x_ga102_tpc_counts(gr, 1, list);
}

/* The error registers inside each GPC, then the interrupts. */
static void v9x_ga102_reports(const struct v9x_ga102_gr *gr,
                              struct v9x_ga102_steps *list)
{
    v9x_u32 gpc;
    v9x_u32 ppc;
    v9x_u32 tpc;

    /* gk104_gr_init_ppc_exceptions. */
    for (gpc = 0ul; gpc < gr->read.gpcs; ++gpc) {
        for (ppc = 0ul; ppc < V9X_GA102_PPCS_PER_GPC; ++ppc) {
            if (gr->units.tpcs[gpc][ppc] != 0ul) {
                v9x_ga102_set(list, V9X_GA102_PPC_REG(gpc, ppc, 0x038ul),
                              V9X_GA102_REPORT);
            }
        }
    }
    for (gpc = 0ul; gpc < gr->read.gpcs; ++gpc) {
        v9x_ga102_set(list, V9X_GA102_GPC(gpc, 0x0420ul), V9X_GA102_REPORT);
        v9x_ga102_set(list, V9X_GA102_GPC(gpc, 0x0900ul), V9X_GA102_REPORT);
        v9x_ga102_set(list, V9X_GA102_GPC(gpc, 0x1028ul), V9X_GA102_REPORT);
        v9x_ga102_set(list, V9X_GA102_GPC(gpc, 0x0824ul), V9X_GA102_REPORT);
        for (tpc = 0ul; tpc < gr->read.tpcs[gpc]; ++tpc) {
            v9x_ga102_set(list, V9X_GA102_TPC_REG(gpc, tpc, 0x508ul),
                          V9X_GA102_ALL);
            v9x_ga102_set(list, V9X_GA102_TPC_REG(gpc, tpc, 0x50cul),
                          V9X_GA102_ALL);
            v9x_ga102_set(list, V9X_GA102_TPC_REG(gpc, tpc, 0x084ul),
                          V9X_GA102_REPORT);
            v9x_ga102_set(list, V9X_GA102_TPC_REG(gpc, tpc, 0x430ul),
                          0x403f0000ul);
            /* gv100_gr_init_shader_exceptions, both halves of a TPC; it
             * writes the first of the two registers twice. */
            v9x_ga102_set(list, V9X_GA102_TPC_REG(gpc, tpc, 0x610ul), 1ul);
            v9x_ga102_set(list, V9X_GA102_TPC_REG(gpc, tpc, 0x72cul), 4ul);
            v9x_ga102_set(list, V9X_GA102_TPC_REG(gpc, tpc, 0x610ul), 1ul);
            v9x_ga102_set(list, V9X_GA102_TPC_REG(gpc, tpc, 0x7acul), 4ul);
        }
        v9x_ga102_set(list, V9X_GA102_GPC(gpc, 0x2c90ul), V9X_GA102_ALL);
        v9x_ga102_set(list, V9X_GA102_GPC(gpc, 0x2c94ul), V9X_GA102_ALL);
    }

    /* ga102_gr_init_rop_exceptions. */
    v9x_ga102_set(list, 0x41bcbcul, 0x40000000ul);
    v9x_ga102_set(list, 0x41bc38ul, 0x40000000ul);
    v9x_ga102_step(list, V9X_GA102_STEP_COPY, 0x41ac94ul, 0x502c94ul, 0ul);

    v9x_ga102_set(list, 0x400108ul, V9X_GA102_ALL);
    v9x_ga102_set(list, 0x400138ul, V9X_GA102_ALL);
    v9x_ga102_set(list, 0x400118ul, V9X_GA102_ALL);
    v9x_ga102_set(list, 0x400130ul, V9X_GA102_ALL);
}

void v9x_ga102_gr_init_steps(const struct v9x_ga102_gr *gr,
                             struct v9x_ga102_steps *list)
{
    v9x_u32 pes = 0ul;
    v9x_u32 gpc;

    /* gk104_gr_init_vsc_stream_master. */
    v9x_ga102_set(list, V9X_GA102_GPC(0ul, 0x3018ul), 1ul);
    v9x_ga102_depth_cull(gr, list);
    /* gf100_gr_init_num_active_ltcs. */
    v9x_ga102_step(list, V9X_GA102_STEP_COPY, 0x4188acul, 0x100800ul, 0ul);
    /* gp102_gr_init_swdx_pes_mask. */
    for (gpc = 0ul; gpc < gr->read.gpcs; ++gpc) {
        pes |= (gr->read.pes[gpc] & V9X_GA102_GPC_PES_MASK) << (gpc * 4ul);
    }
    v9x_ga102_set(list, 0x4181d0ul, pes);
    v9x_ga102_work_maps(gr, list);

    /* On, and its errors reported (gf100_gr_init). */
    v9x_ga102_set(list, 0x400500ul, 0x00010001ul);
    v9x_ga102_set(list, 0x400100ul, V9X_GA102_ALL);
    v9x_ga102_set(list, 0x40013cul, V9X_GA102_ALL);
    v9x_ga102_set(list, 0x400124ul, 2ul);
    v9x_ga102_set(list, 0x409c24ul, 0x006e0003ul);
    v9x_ga102_set(list, 0x40a790ul, V9X_GA102_REPORT);
    v9x_ga102_set(list, 0x405848ul, V9X_GA102_REPORT);
    v9x_ga102_change(list, 0x40584cul, 1ul, 1ul);
    v9x_ga102_set(list, 0x404000ul, V9X_GA102_REPORT);
    v9x_ga102_set(list, 0x404600ul, V9X_GA102_REPORT);
    v9x_ga102_set(list, 0x408030ul, V9X_GA102_REPORT);
    v9x_ga102_set(list, 0x406018ul, V9X_GA102_REPORT);
    v9x_ga102_set(list, 0x404490ul, V9X_GA102_REPORT);
    v9x_ga102_set(list, 0x407020ul, 0x40000000ul);
    v9x_ga102_set(list, 0x405840ul, V9X_GA102_REPORT);
    v9x_ga102_set(list, 0x405844ul, 0x00fffffful);
    v9x_ga102_reports(gr, list);
    /* gv100_gr_init_4188a4. */
    v9x_ga102_change(list, 0x4188a4ul, 0x03000000ul, 0x03000000ul);
}

/* gv100_grctx_generate_rop_mapping: the tile map, five bits a tile, in the
 * three units that need it. */
static void v9x_ga102_tile_maps(const struct v9x_ga102_gr *gr,
                                struct v9x_ga102_steps *list)
{
    v9x_u32 size = (gr->total << 8) | gr->row_offset;
    v9x_u32 index;
    v9x_u32 part;
    v9x_u32 data;

    v9x_ga102_set(list, 0x418bb8ul, size);
    for (index = 0ul; index < V9X_GA102_MAX_TPCS / 6ul; ++index) {
        data = 0ul;
        for (part = 0ul; part < 6ul; ++part) {
            data |= (gr->tile[index * 6ul + part] & 0x1ful) << (part * 5ul);
        }
        v9x_ga102_set(list, 0x418b08ul + index * 4ul, data);
        v9x_ga102_set(list, 0x41bf00ul + index * 4ul, data);
        v9x_ga102_set(list, 0x40780cul + index * 4ul, data);
    }
    v9x_ga102_set(list, 0x41bfd0ul, size);
    for (index = 0ul; index < 5ul; ++index) {
        data = 0ul;
        for (part = 0ul; part < 4ul; ++part) {
            data |= ((1ul << (index * 4ul + part + 1ul)) % gr->total) <<
                    (part * 8ul);
        }
        v9x_ga102_set(list, 0x41bfb0ul + index * 4ul, data);
    }
    v9x_ga102_set(list, 0x4078bcul, size);
}

/* gf100_grctx_generate_main, up to its bundles. */
v9x_status v9x_ga102_gr_state_begin(const struct v9x_ga102_gr *gr,
                                    const struct v9x_ga102_buffers *buffers,
                                    struct v9x_ga102_steps *list)
{
    v9x_u32 pairs[V9X_GA102_BUFFER_MAX_PAIRS * 2ul];
    v9x_u32 count;
    v9x_u32 index;
    v9x_status status;

    status = v9x_ga102_buffer_list(&gr->units, buffers, pairs,
                                   V9X_GA102_BUFFER_MAX_PAIRS, &count);
    if (status != V9X_STATUS_OK) {
        return status;
    }
    /* gv100_gr_init_419bd8, ga102_grctx_generate_r419ea8. */
    v9x_ga102_change(list, 0x419bd8ul, 0x00000700ul, 0ul);
    v9x_ga102_step(list, V9X_GA102_STEP_COPY, 0x419ea8ul, 0x504728ul,
                   0x08000000ul);
    v9x_ga102_step(list, V9X_GA102_STEP_IDLE, 0ul, 0ul, 0ul);
    v9x_ga102_set(list, V9X_GA102_GR_IDLE_LIMIT, 0ul);
    for (index = 0ul; index < count; ++index) {
        v9x_ga102_set(list, pairs[index * 2ul], pairs[index * 2ul + 1ul]);
    }
    /* ga102_grctx_generate_unkn. */
    v9x_ga102_change(list, 0x41980cul, 0x00000010ul, 0x00000010ul);
    v9x_ga102_change(list, 0x41be08ul, 0x00000004ul, 0x00000004ul);

    /* gf100_grctx_generate_floorsweep with ga102_grctx's functions. */
    for (index = 0ul; index < gr->total; ++index) {
        v9x_ga102_set(list,
                      V9X_GA102_TPC_REG(gr->sm_gpc[index],
                                        v9x_ga102_place(gr,
                                                        gr->sm_gpc[index],
                                                        gr->sm_tpc[index]),
                                        0x608ul), index);
    }
    v9x_ga102_tpc_counts(gr, 0, list);
    v9x_ga102_tile_maps(gr, list);
    v9x_ga102_set(list, 0x406500ul, 0ul);

    v9x_ga102_step(list, V9X_GA102_STEP_IDLE, 0ul, 0ul, 0ul);
    /* gv100_grctx_generate_r400088, off. */
    v9x_ga102_change(list, 0x400088ul, 0x00060000ul, 0ul);
    return V9X_STATUS_OK;
}

void v9x_ga102_gr_state_end(v9x_u32 idle_limit, struct v9x_ga102_steps *list)
{
    v9x_ga102_change(list, 0x400088ul, 0x00060000ul, 0x00060000ul);
    v9x_ga102_set(list, V9X_GA102_GR_IDLE_LIMIT, idle_limit);
}

/* ---- NVIDIA's lists. ---- */

/* Bundles go in through these (gf100_gr_icmd). */
#define V9X_GA102_BUNDLE_ADDRESS     0x400200ul
#define V9X_GA102_BUNDLE_DATA        0x400204ul
#define V9X_GA102_BUNDLE_CONTROL     0x400208ul
#define V9X_GA102_BUNDLE_HIGH        0x40020cul
/* The bundle that waits for the engine; never repeated. */
#define V9X_GA102_BUNDLE_IDLE        0xe100ul
/* List 28 is for each of 64 address spaces (tu102_gr_av_to_init_veid). */
#define V9X_GA102_VEID_COUNT         64ul
#define V9X_GA102_VEID_STEP          0x00100000ul
/* Methods go in through these (gf100_gr_mthd). */
#define V9X_GA102_METHOD_ADDRESS     0x404488ul
#define V9X_GA102_METHOD_DATA        0x40448cul
#define V9X_GA102_METHOD_SEND        0x80000000ul

v9x_u32 v9x_ga102_net_entry(v9x_u32 id)
{
    switch (id) {
    case V9X_GA102_NET_BUNDLES:
    case V9X_GA102_NET_BUNDLES_VEID:
    case V9X_GA102_NET_METHODS:
        return 2ul;             /* address, data */
    case V9X_GA102_NET_STATE:
        return 3ul;             /* address, index, data */
    case V9X_GA102_NET_BUNDLES_64:
        return 3ul;             /* address, data high, data low */
    default:
        return 0ul;
    }
}

/* One bundle, its data only when it differs from the last. */
static void v9x_ga102_bundle(v9x_u32 id, const v9x_u32 *entry,
                             struct v9x_ga102_net_cursor *cursor,
                             struct v9x_ga102_steps *list)
{
    int wide = id == V9X_GA102_NET_BUNDLES_64;
    v9x_u32 low = wide ? entry[2] : entry[1];
    v9x_u32 high = wide ? entry[1] : 0ul;
    int first = cursor->entry == 0ul && cursor->repeat == 0ul;
    int waits = (entry[0] & 0xfffful) == V9X_GA102_BUNDLE_IDLE;

    if (first) {
        v9x_ga102_set(list, V9X_GA102_BUNDLE_CONTROL, 0x80000000ul);
    }
    if (first || low != cursor->low || high != cursor->high) {
        v9x_ga102_set(list, V9X_GA102_BUNDLE_DATA, low);
        if (wide) {
            v9x_ga102_set(list, V9X_GA102_BUNDLE_HIGH, high);
        }
        cursor->low = low;
        cursor->high = high;
    }
    v9x_ga102_set(list, V9X_GA102_BUNDLE_ADDRESS,
                  entry[0] + cursor->repeat * V9X_GA102_VEID_STEP);
    if (waits) {
        v9x_ga102_step(list, V9X_GA102_STEP_IDLE, 0ul, 0ul, 0ul);
    }
    v9x_ga102_step(list, V9X_GA102_STEP_READY, 0ul, 0ul, 0ul);

    if (id == V9X_GA102_NET_BUNDLES_VEID && !waits &&
        cursor->repeat + 1ul < V9X_GA102_VEID_COUNT) {
        ++cursor->repeat;
        return;
    }
    cursor->repeat = 0ul;
    ++cursor->entry;
}

v9x_u16 v9x_ga102_net_steps(v9x_u32 id, const v9x_u32 *words,
                            v9x_u32 entries,
                            struct v9x_ga102_net_cursor *cursor,
                            struct v9x_ga102_steps *list)
{
    v9x_u32 size = v9x_ga102_net_entry(id);
    const v9x_u32 *entry;
    int first;

    if (size == 0ul || entries == 0ul || cursor->done != 0ul) {
        return V9X_FALSE;
    }
    while (list->max - list->count >= V9X_GA102_NET_MIN_ROOM) {
        if (cursor->entry == entries) {
            if (id != V9X_GA102_NET_STATE && id != V9X_GA102_NET_METHODS) {
                v9x_ga102_set(list, V9X_GA102_BUNDLE_CONTROL, 0ul);
            }
            cursor->done = 1ul;
            break;
        }
        entry = words + cursor->entry * size;
        first = cursor->entry == 0ul;
        if (id == V9X_GA102_NET_STATE) {
            v9x_ga102_set(list, entry[0], entry[2]);
            ++cursor->entry;
        } else if (id == V9X_GA102_NET_METHODS) {
            /* gk20a_gr_av_to_method: class in the low half, the method's
             * address shifted into the high half already. */
            if (first || entry[1] != cursor->low) {
                v9x_ga102_set(list, V9X_GA102_METHOD_DATA, entry[1]);
                cursor->low = entry[1];
            }
            v9x_ga102_set(list, V9X_GA102_METHOD_ADDRESS,
                          V9X_GA102_METHOD_SEND | entry[0]);
            ++cursor->entry;
        } else {
            v9x_ga102_bundle(id, entry, cursor, list);
        }
    }
    return V9X_TRUE;
}
