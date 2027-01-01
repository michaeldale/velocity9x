/*
 * GA102 shader header, first programs, graphics channel, state buffers and
 * 3D method words; see include\velocity9x\ga102_3d.h. Pure policy, no I/O.
 *
 * The register lists follow Linux nouveau's nvkm/engine/gr/ctxgf100.c,
 * ctxgm107.c, ctxgp100.c, ctxgp102.c, ctxgv100.c, ctxtu102.c and
 * ctxga102.c; the state follows Mesa's nvk_draw.c and nvc0_screen.c:
 *
 * Copyright 2010, 2013, 2016, 2018, 2019 Red Hat Inc.
 * Copyright 2010 Christoph Bumiller
 * Copyright 2022 Collabora Ltd. and Red Hat Inc.
 * Copyright 2022, 2023 Collabora, Ltd.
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
#include "velocity9x/ga102_3d.h"
#include "velocity9x/ga102_chan.h"
#include "velocity9x/ga102_shader.h"

/* ---- The shader header. ---- */

/*
 * Word 0: a type (1 before the rasterizer, 2 for pixels) in bits 4:0, the
 * header version in 9:5, the stage in 13:10, the instruction set version
 * in 20:17. NAK gives this chip version 4, the older Mesa driver version 3
 * with the same 32 words; we follow NAK, which is the tested one here.
 */
#define V9X_GA102_SPH_TYPE_VTG       1ul
#define V9X_GA102_SPH_TYPE_PS        2ul
#ifdef V9X_GA102_AS_GF108
#define V9X_GA102_SPH_VERSION        (3ul << 5)
#else
#define V9X_GA102_SPH_VERSION        (4ul << 5)
#endif
#define V9X_GA102_SPH_STAGE_SHIFT    10u
#define V9X_GA102_SPH_SASS           (1ul << 17)
/* Both Mesa drivers may set this for one colour target too. */
#define V9X_GA102_SPH_MRT            (1ul << 14)
#define V9X_GA102_SPH_KILLS          (1ul << 15)
/* StoreReqStart FFh, StoreReqEnd 0: an empty range. */
#define V9X_GA102_SPH_NO_STORE_REQ   0x000ff000ul
/* Pixels read position.w: nouveau notes a trap without it. */
#define V9X_GA102_SPH_POSITION_W     0x80000000ul
#define V9X_GA102_SPH_POSITION_XY    0x30000000ul

/* Bit 0 of word 5 is attribute address 0, for inputs. Outputs start 40h
 * bytes in at word 13. A pixel program's inputs take two bits each from
 * bit 0 of word 4. */
#define V9X_GA102_SPH_IN_WORD        5ul
#define V9X_GA102_SPH_OUT_WORD       13ul
#define V9X_GA102_SPH_OUT_BASE       0x40ul
#define V9X_GA102_SPH_PIXEL_WORD     4ul
#define V9X_GA102_SPH_TARGETS_WORD   18ul
#define V9X_GA102_SPH_DEPTH_WORD     19ul
#define V9X_GA102_SPH_DEPTH          2ul

/* The varying whose reciprocal is w. */
#define V9X_GA102_ATTR_W             0x07cul
/* Both Mesa drivers: two registers over those a program names, and at
 * least four. */
#define V9X_GA102_REGISTERS_KEPT     2ul
#define V9X_GA102_REGISTERS_MIN      4ul

void v9x_ga102_sph_init(v9x_u32 *header, v9x_u32 type)
{
    v9x_u32 index;

    for (index = 0ul; index < V9X_GA102_SPH_WORDS; ++index) {
        header[index] = 0ul;
    }
    header[0] = V9X_GA102_SPH_VERSION | V9X_GA102_SPH_SASS |
                (type << V9X_GA102_SPH_STAGE_SHIFT);
    if (type == V9X_GA102_SPH_PIXEL) {
        header[0] |= V9X_GA102_SPH_TYPE_PS | V9X_GA102_SPH_MRT;
        header[V9X_GA102_SPH_IN_WORD] = V9X_GA102_SPH_POSITION_W;
    } else {
        header[0] |= V9X_GA102_SPH_TYPE_VTG;
        header[4] = V9X_GA102_SPH_NO_STORE_REQ;
    }
}

static void v9x_ga102_sph_mark(v9x_u32 *words, v9x_u32 bit, v9x_u32 count,
                               v9x_u32 step, v9x_u32 value)
{
    while (count != 0ul) {
        words[bit >> 5] |= value << (bit & 31ul);
        bit += step;
        --count;
    }
}

void v9x_ga102_sph_vertex_in(v9x_u32 *header, v9x_u32 address,
                             v9x_u32 count)
{
    v9x_ga102_sph_mark(header + V9X_GA102_SPH_IN_WORD, address / 4ul, count,
                       1ul, 1ul);
}

void v9x_ga102_sph_vertex_out(v9x_u32 *header, v9x_u32 address,
                              v9x_u32 count)
{
    v9x_ga102_sph_mark(header + V9X_GA102_SPH_OUT_WORD,
                       (address - V9X_GA102_SPH_OUT_BASE) / 4ul, count, 1ul,
                       1ul);
}

void v9x_ga102_sph_pixel_in(v9x_u32 *header, v9x_u32 address,
                            v9x_u32 count, v9x_u32 interpolation)
{
    v9x_ga102_sph_mark(header + V9X_GA102_SPH_PIXEL_WORD, address / 2ul,
                       count, 2ul, interpolation);
}

void v9x_ga102_sph_pixel_colour(v9x_u32 *header)
{
    header[V9X_GA102_SPH_TARGETS_WORD] |= 0xful;
}

void v9x_ga102_sph_pixel_depth(v9x_u32 *header)
{
    header[V9X_GA102_SPH_DEPTH_WORD] |= V9X_GA102_SPH_DEPTH;
}

void v9x_ga102_sph_pixel_position(v9x_u32 *header)
{
    header[V9X_GA102_SPH_IN_WORD] |= V9X_GA102_SPH_POSITION_XY;
}

void v9x_ga102_sph_pixel_kill(v9x_u32 *header)
{
    header[0] |= V9X_GA102_SPH_KILLS;
}

/* ---- The first programs. ---- */

static v9x_status v9x_ga102_program_end(const struct v9x_ga102_sh *sh,
                                        struct v9x_ga102_program *program)
{
    if (sh->overflow) {
        return V9X_STATUS_INSUFFICIENT_MEMORY;
    }
    if (sh->invalid) {
        return V9X_STATUS_INVALID_ARGUMENT;
    }
    program->words = V9X_GA102_SPH_WORDS + sh->count;
    program->registers = sh->registers + V9X_GA102_REGISTERS_KEPT;
    if (program->registers < V9X_GA102_REGISTERS_MIN) {
        program->registers = V9X_GA102_REGISTERS_MIN;
    }
    return V9X_STATUS_OK;
}

v9x_status v9x_ga102_program_vertex(v9x_u32 *words, v9x_u32 max,
                                    struct v9x_ga102_program *program)
{
    struct v9x_ga102_sh sh;

    if (max < V9X_GA102_SPH_WORDS) {
        return V9X_STATUS_INSUFFICIENT_MEMORY;
    }
    v9x_ga102_sph_init(words, V9X_GA102_SPH_VERTEX);
    v9x_ga102_sph_vertex_in(words, V9X_GA102_ATTR_GENERIC(0ul), 8ul);
    v9x_ga102_sph_vertex_out(words, V9X_GA102_ATTR_POSITION, 8ul);

    v9x_ga102_sh_init(&sh, words + V9X_GA102_SPH_WORDS,
                      max - V9X_GA102_SPH_WORDS);
    v9x_ga102_sh_ald(&sh, V9X_GA102_SH_R(0), V9X_GA102_ATTR_GENERIC(0ul),
                     4ul);
    v9x_ga102_sh_ald(&sh, V9X_GA102_SH_R(4), V9X_GA102_ATTR_GENERIC(1ul),
                     4ul);
    v9x_ga102_sh_ast(&sh, V9X_GA102_ATTR_POSITION, V9X_GA102_SH_R(0), 4ul);
    v9x_ga102_sh_ast(&sh, V9X_GA102_ATTR_GENERIC(0ul), V9X_GA102_SH_R(4),
                     4ul);
    v9x_ga102_sh_exit(&sh);
    return v9x_ga102_program_end(&sh, program);
}

v9x_status v9x_ga102_program_pixel(v9x_u32 *words, v9x_u32 max,
                                   struct v9x_ga102_program *program)
{
    struct v9x_ga102_sh sh;
    v9x_u32 index;

    if (max < V9X_GA102_SPH_WORDS) {
        return V9X_STATUS_INSUFFICIENT_MEMORY;
    }
    v9x_ga102_sph_init(words, V9X_GA102_SPH_PIXEL);
    v9x_ga102_sph_pixel_in(words, V9X_GA102_ATTR_GENERIC(0ul), 4ul,
                           V9X_GA102_INTERP_PERSPECTIVE);
    v9x_ga102_sph_pixel_colour(words);

    /* The interpolator gives a perspective varying over w and 1 over w;
     * the division back is ours (nak_nir_lower_fs_inputs.c). */
    v9x_ga102_sh_init(&sh, words + V9X_GA102_SPH_WORDS,
                      max - V9X_GA102_SPH_WORDS);
    v9x_ga102_sh_ipa(&sh, V9X_GA102_SH_R(4), V9X_GA102_ATTR_W,
                     V9X_GA102_SH_IPA_PASS);
    v9x_ga102_sh_mufu(&sh, V9X_GA102_SH_R(4), V9X_GA102_SH_MUFU_RCP,
                      V9X_GA102_SH_R(4));
    for (index = 0ul; index < 4ul; ++index) {
        v9x_ga102_sh_ipa(&sh, V9X_GA102_SH_R(index),
                         V9X_GA102_ATTR_GENERIC(0ul) + index * 4ul,
                         V9X_GA102_SH_IPA_PASS);
    }
    for (index = 0ul; index < 4ul; ++index) {
        v9x_ga102_sh_fmul_rz(&sh, V9X_GA102_SH_R(index),
                             V9X_GA102_SH_R(index), V9X_GA102_SH_R(4));
    }
    v9x_ga102_sh_exit(&sh);
    return v9x_ga102_program_end(&sh, program);
}

v9x_status v9x_ga102_program_pixel_texture(v9x_u32 *words, v9x_u32 max,
                                           struct v9x_ga102_program *program)
{
    struct v9x_ga102_sh sh;
    v9x_u32 index;

    if (max < V9X_GA102_SPH_WORDS) {
        return V9X_STATUS_INSUFFICIENT_MEMORY;
    }
    v9x_ga102_sph_init(words, V9X_GA102_SPH_PIXEL);
    v9x_ga102_sph_pixel_in(words, V9X_GA102_ATTR_GENERIC(0ul), 2ul,
                           V9X_GA102_INTERP_PERSPECTIVE);
    v9x_ga102_sph_pixel_colour(words);

    v9x_ga102_sh_init(&sh, words + V9X_GA102_SPH_WORDS,
                      max - V9X_GA102_SPH_WORDS);
    v9x_ga102_sh_ipa(&sh, V9X_GA102_SH_R(6), V9X_GA102_ATTR_W,
                     V9X_GA102_SH_IPA_PASS);
    v9x_ga102_sh_mufu(&sh, V9X_GA102_SH_R(6), V9X_GA102_SH_MUFU_RCP,
                      V9X_GA102_SH_R(6));
    for (index = 0ul; index < 2ul; ++index) {
        v9x_ga102_sh_ipa(&sh, V9X_GA102_SH_R(4ul + index),
                         V9X_GA102_ATTR_GENERIC(0ul) + index * 4ul,
                         V9X_GA102_SH_IPA_PASS);
    }
    for (index = 4ul; index < 6ul; ++index) {
        v9x_ga102_sh_fmul_rz(&sh, V9X_GA102_SH_R(index),
                             V9X_GA102_SH_R(index), V9X_GA102_SH_R(6));
    }
    v9x_ga102_sh_tex(&sh, V9X_GA102_SH_R(0), V9X_GA102_SH_R(2),
                     V9X_GA102_SH_R(4), V9X_GA102_SH_RZ, 0ul, 0ul,
                     V9X_GA102_SH_TEX_2D, V9X_GA102_SH_LOD_AUTO, 0xful, 1ul);
    v9x_ga102_sh_exit(&sh);
    return v9x_ga102_program_end(&sh, program);
}

#ifndef V9X_GA102_AS_GF108
/* ---- The graphics channel (gv100_ectx_bind). ---- */

#define V9X_GA102_RAMFC_ENGINES      0x0acul
/* Bit 16: the drawing state at 210h is valid. Bit 17, the copy engine's
 * buffer at 220h, is off: this runlist has no copy engine of ours. */
#define V9X_GA102_RAMFC_ENGINES_GR   0x00010000ul
#define V9X_GA102_RAMFC_GR_LOW       0x210ul
#define V9X_GA102_RAMFC_GR_HIGH      0x214ul
#define V9X_GA102_RAMFC_GR_FLAG      0x00000004ul
#define V9X_GA102_RAMFC_COPY_CONTEXT 0x220ul
#define V9X_GA102_BUFFER_ALIGN       0x1000ul

v9x_status v9x_ga102_channel_graphics(v9x_u32 *region, v9x_u32 region_words,
                                      v9x_u32 context)
{
    v9x_u32 *instance;

    if (region == 0 || context == 0ul ||
        (context & (V9X_GA102_BUFFER_ALIGN - 1ul)) != 0ul) {
        return V9X_STATUS_INVALID_ARGUMENT;
    }
    if (region_words < V9X_GA102_STRUCT_WORDS) {
        return V9X_STATUS_INSUFFICIENT_MEMORY;
    }
    instance = region + V9X_GA102_INST / 4ul;
    instance[V9X_GA102_RAMFC_COPY_CONTEXT / 4ul] = 0ul;
    instance[V9X_GA102_RAMFC_GR_LOW / 4ul] =
        context | V9X_GA102_RAMFC_GR_FLAG;
    instance[V9X_GA102_RAMFC_GR_HIGH / 4ul] = 0ul;
    instance[V9X_GA102_RAMFC_ENGINES / 4ul] = V9X_GA102_RAMFC_ENGINES_GR;
    return V9X_STATUS_OK;
}

/* ---- The state buffers. ---- */

/* ctxga102.c ga102_grctx; the numbers count 32-byte entries. */
#define V9X_GA102_ALPHA_MAX          0xc00ul
#define V9X_GA102_ALPHA              0x800ul
#define V9X_GA102_ATTRIB             0x4a1ul
#define V9X_GA102_ATTRIB_GFXP        0xd28ul
#define V9X_GA102_ATTRIB_ENTRY_BYTES 0x20ul
#define V9X_GA102_BUNDLE_FIFO_DEPTH  0x180ul
#define V9X_GA102_BUNDLE_TOKENS      0x1140ul
#define V9X_GA102_MAX_BATCHES        0xfffful
#define V9X_GA102_VALID              0x80000000ul
/* PPC_UNIT (gf100.h). */
#define V9X_GA102_PPC(gpc, ppc) \
    (0x503000ul + (gpc) * 0x8000ul + (ppc) * 0x200ul)

/* The totals of units; false when they are not a chip we know. */
static int v9x_ga102_unit_totals(const struct v9x_ga102_units *units,
                                 v9x_u32 *total, v9x_u32 *most)
{
    v9x_u32 gpc;
    v9x_u32 ppc;
    v9x_u32 tpcs;

    *total = 0ul;
    *most = 0ul;
    if (units->gpcs == 0ul || units->gpcs > V9X_GA102_MAX_GPCS) {
        return 0;
    }
    for (gpc = 0ul; gpc < units->gpcs; ++gpc) {
        for (ppc = 0ul; ppc < V9X_GA102_PPCS_PER_GPC; ++ppc) {
            tpcs = units->tpcs[gpc][ppc];
            /* A GA102 has two behind each. */
            if (tpcs > 2ul) {
                return 0;
            }
            *total += tpcs;
            if (tpcs > *most) {
                *most = tpcs;
            }
        }
    }
    return *total != 0ul;
}

/* gp102_grctx_generate_attrib_cb_size. */
v9x_u32 v9x_ga102_attribute_bytes(const struct v9x_ga102_units *units)
{
    v9x_u32 total;
    v9x_u32 most;
    v9x_u32 entries;

    if (!v9x_ga102_unit_totals(units, &total, &most)) {
        return 0ul;
    }
    entries = V9X_GA102_ALPHA_MAX * total +
              units->gpcs * V9X_GA102_ATTRIB_GFXP * V9X_GA102_PPCS_PER_GPC *
              most;
    return (entries * V9X_GA102_ATTRIB_ENTRY_BYTES + 127ul) & ~127ul;
}

static void v9x_ga102_pair(v9x_u32 *list, v9x_u32 *pairs, v9x_u32 address,
                           v9x_u32 value)
{
    list[*pairs * 2ul] = address;
    list[*pairs * 2ul + 1ul] = value;
    ++*pairs;
}

/* gv100_grctx_generate_attrib: where each PPC's share of the attribute
 * buffer lies, alpha shares first. */
static void v9x_ga102_attribute_list(const struct v9x_ga102_units *units,
                                     v9x_u32 total, v9x_u32 most,
                                     v9x_u32 *list, v9x_u32 *pairs)
{
    v9x_u32 alpha_at = 0ul;
    v9x_u32 attrib_at = V9X_GA102_ALPHA_MAX * total;
    v9x_u32 gpc;
    v9x_u32 ppc;
    v9x_u32 tpcs;
    v9x_u32 unit;

    v9x_ga102_pair(list, pairs, 0x405830ul, V9X_GA102_ATTRIB);
    v9x_ga102_pair(list, pairs, 0x40585cul, V9X_GA102_ALPHA);
    v9x_ga102_pair(list, pairs, 0x4064c4ul,
                   ((V9X_GA102_ALPHA / 4ul) << 16) | V9X_GA102_MAX_BATCHES);
    for (gpc = 0ul; gpc < units->gpcs; ++gpc) {
        for (ppc = 0ul; ppc < V9X_GA102_PPCS_PER_GPC; ++ppc) {
            tpcs = units->tpcs[gpc][ppc];
            if (tpcs == 0ul) {
                continue;
            }
            unit = V9X_GA102_PPC(gpc, ppc);
            v9x_ga102_pair(list, pairs, unit + 0xc0ul,
                           V9X_GA102_ATTRIB_GFXP * most);
            v9x_ga102_pair(list, pairs, unit + 0xf4ul, attrib_at);
            v9x_ga102_pair(list, pairs, unit + 0xf0ul,
                           V9X_GA102_ATTRIB * most);
            attrib_at += V9X_GA102_ATTRIB_GFXP * most;
            v9x_ga102_pair(list, pairs, unit + 0xe4ul,
                           V9X_GA102_ALPHA * tpcs);
            v9x_ga102_pair(list, pairs, unit + 0xf8ul, alpha_at);
            alpha_at += V9X_GA102_ALPHA_MAX * tpcs;
            /* Numbered by place, so an absent PPC leaves a gap. */
            v9x_ga102_pair(list, pairs,
                           0x418ea0ul +
                           (gpc * V9X_GA102_PPCS_PER_GPC + ppc) * 4ul,
                           V9X_GA102_ATTRIB * most);
        }
    }
    v9x_ga102_pair(list, pairs, 0x4181e4ul, 0x00000100ul);
    v9x_ga102_pair(list, pairs, 0x41befcul, 0x00000100ul);
}

v9x_status v9x_ga102_buffer_list(const struct v9x_ga102_units *units,
                                 const struct v9x_ga102_buffers *buffers,
                                 v9x_u32 *list, v9x_u32 max_pairs,
                                 v9x_u32 *pairs)
{
    v9x_u32 total;
    v9x_u32 most;
    v9x_u32 page;

    *pairs = 0ul;
    if (max_pairs < V9X_GA102_BUFFER_MAX_PAIRS) {
        return V9X_STATUS_INSUFFICIENT_MEMORY;
    }
    if (!v9x_ga102_unit_totals(units, &total, &most) ||
        ((buffers->pagepool | buffers->bundle | buffers->attribute |
          buffers->unknown) & (V9X_GA102_BUFFER_ALIGN - 1ul)) != 0ul) {
        return V9X_STATUS_INVALID_ARGUMENT;
    }

    /* gp100_grctx_generate_pagepool. */
    v9x_ga102_pair(list, pairs, 0x40800cul, buffers->pagepool >> 8);
    v9x_ga102_pair(list, pairs, 0x408010ul, 0x8007d800ul);
    v9x_ga102_pair(list, pairs, 0x419004ul, buffers->pagepool >> 8);
    v9x_ga102_pair(list, pairs, 0x419008ul, 0ul);

    /* gm107_grctx_generate_bundle. */
    v9x_ga102_pair(list, pairs, 0x408004ul, buffers->bundle >> 8);
    v9x_ga102_pair(list, pairs, 0x408008ul,
                   V9X_GA102_VALID | (V9X_GA102_BUNDLE_BYTES >> 8));
    v9x_ga102_pair(list, pairs, 0x418e24ul, buffers->bundle >> 8);
    v9x_ga102_pair(list, pairs, 0x418e28ul,
                   V9X_GA102_VALID | (V9X_GA102_BUNDLE_BYTES >> 8));
    v9x_ga102_pair(list, pairs, 0x4064c8ul,
                   (V9X_GA102_BUNDLE_FIFO_DEPTH << 16) |
                   V9X_GA102_BUNDLE_TOKENS);

    /* gf100_, gm107_ and gv100_grctx_generate_attrib_cb. */
    page = buffers->attribute >> 12;
    v9x_ga102_pair(list, pairs, 0x418810ul, V9X_GA102_VALID | page);
    v9x_ga102_pair(list, pairs, 0x419848ul, 0x10000000ul | page);
    v9x_ga102_pair(list, pairs, 0x419c2cul, 0x10000000ul | page);
    v9x_ga102_pair(list, pairs, 0x419e00ul, page);
    v9x_ga102_pair(list, pairs, 0x419e04ul,
                   V9X_GA102_VALID |
                   (v9x_ga102_attribute_bytes(units) >> 7));
    v9x_ga102_attribute_list(units, total, most, list, pairs);

    /* tu102_grctx_generate_unknown. */
    v9x_ga102_pair(list, pairs, 0x408070ul, buffers->unknown >> 8);
    v9x_ga102_pair(list, pairs, 0x408074ul, V9X_GA102_UNKNOWN_BYTES >> 8);
    v9x_ga102_pair(list, pairs, 0x419034ul, buffers->unknown >> 8);
    v9x_ga102_pair(list, pairs, 0x408078ul, 0ul);
    return V9X_STATUS_OK;
}

/* gf100_gr_chan_bind's words, by offset in the state. */
#define V9X_GA102_STATE_LIST_PAIRS   0x010ul
#define V9X_GA102_STATE_LIST_LOW     0x014ul
#define V9X_GA102_STATE_LIST_HIGH    0x018ul
#define V9X_GA102_STATE_LIST_ON      0x01cul
#define V9X_GA102_STATE_LIST_ALIGN   0x100ul

v9x_status v9x_ga102_state_bind(v9x_u32 *state, v9x_u32 state_words,
                                v9x_u32 list, v9x_u32 pairs)
{
    /* nouveau does not name these. */
    static const v9x_u32 zero[] = {
        V9X_GA102_STATE_LIST_HIGH, 0x020ul, 0x028ul, 0x02cul, 0x0f4ul,
        0x0f8ul
    };
    v9x_u32 index;

    if (state == 0 || pairs == 0ul || list == 0ul ||
        (list & (V9X_GA102_STATE_LIST_ALIGN - 1ul)) != 0ul) {
        return V9X_STATUS_INVALID_ARGUMENT;
    }
    if (state_words < V9X_GA102_STATE_HEAD_WORDS) {
        return V9X_STATUS_INSUFFICIENT_MEMORY;
    }
    for (index = 0ul; index < sizeof(zero) / sizeof(zero[0]); ++index) {
        state[zero[index] / 4ul] = 0ul;
    }
    state[V9X_GA102_STATE_LIST_PAIRS / 4ul] = pairs;
    state[V9X_GA102_STATE_LIST_LOW / 4ul] = list;
    state[V9X_GA102_STATE_LIST_ON / 4ul] = 1ul;
    return V9X_STATUS_OK;
}
#endif

/* ---- Method words. The names are clc797.h's. ---- */

/* An incrementing header for subchannel 0 (clc56f.h DMA_INCR). */
#define V9X_GA102_HEAD(method, count) \
    (0x20000000ul | ((v9x_u32)(count) << 16) | ((v9x_u32)(method) >> 2))

#define V9X_GA102_SET_OBJECT                    0x0000ul
#define V9X_GA102_SET_RASTER_ENABLE             0x037cul
#define V9X_GA102_SET_VERTEX_STREAM_SIZE_A      0x0600ul
#define V9X_GA102_SET_SHADER_LOCAL_MEMORY_WINDOW 0x077cul
#define V9X_GA102_SET_COLOR_TARGET_A            0x0800ul
#define V9X_GA102_SET_VIEWPORT_SCALE_X          0x0a00ul
#define V9X_GA102_SET_VIEWPORT_CLIP_HORIZONTAL  0x0c00ul
#define V9X_GA102_SET_API_VISIBLE_CALL_LIMIT    0x0d64ul
#define V9X_GA102_SET_CLEAR_RECT_HORIZONTAL     0x0d6cul
#define V9X_GA102_SET_VERTEX_ARRAY_START        0x0d74ul
#define V9X_GA102_SET_COLOR_CLEAR_VALUE         0x0d80ul
#define V9X_GA102_SET_Z_CLEAR_VALUE             0x0d90ul
#define V9X_GA102_SET_REDUCE_COLOR_THRESHOLDS   0x0d9cul
#define V9X_GA102_INVALIDATE_SHADER_CACHES      0x0da4ul
#define V9X_GA102_SET_FRONT_POLYGON_MODE        0x0dacul
#define V9X_GA102_SET_BACK_POLYGON_MODE         0x0db0ul
#define V9X_GA102_SET_POLY_OFFSET_FILL          0x0dc8ul
#define V9X_GA102_SET_RESTART_VERTEX_ARRAY      0x0de8ul
#define V9X_GA102_SET_WINDOW_OFFSET_X           0x0df8ul
#define V9X_GA102_SET_WINDOW_OFFSET_Y           0x0dfcul
#define V9X_GA102_SET_SCISSOR_ENABLE            0x0e00ul
#define V9X_GA102_SET_SINGLE_CT_WRITE_CONTROL   0x0f90ul
#define V9X_GA102_SET_CT_MRT_ENABLE             0x0facul
#define V9X_GA102_SET_SURFACE_CLIP_HORIZONTAL   0x0ff4ul
#define V9X_GA102_SET_ZT_A                      0x0fe0ul
#define V9X_GA102_SET_CLEAR_SURFACE_CONTROL     0x10f8ul
#define V9X_GA102_SET_POST_PS_INITIAL_COVERAGE  0x1138ul
#define V9X_GA102_SET_MESH_CONTROL              0x114cul
#define V9X_GA102_SET_VERTEX_ATTRIBUTE_A        0x1160ul
#define V9X_GA102_SET_ZT_SPARSE                 0x1208ul
#define V9X_GA102_SET_CT_SELECT                 0x121cul
#define V9X_GA102_SET_ZT_SIZE_A                 0x1228ul
#define V9X_GA102_SET_SAMPLER_BINDING           0x1234ul
#define V9X_GA102_SET_DEPTH_TEST                0x12ccul
#define V9X_GA102_SET_SHADE_MODE                0x12d4ul
#define V9X_GA102_SET_BLEND_STATE_PER_TARGET    0x12e4ul
#define V9X_GA102_SET_DEPTH_WRITE               0x12e8ul
#define V9X_GA102_SET_ALPHA_TEST                0x12ecul
#define V9X_GA102_SET_DEPTH_FUNC                0x130cul
#define V9X_GA102_INVALIDATE_SAMPLER_CACHE      0x1330ul
#define V9X_GA102_INVALIDATE_HEADER_CACHE       0x1334ul
#define V9X_GA102_INVALIDATE_TEXTURE_CACHE      0x1338ul
#define V9X_GA102_SET_BLEND_SEPARATE_FOR_ALPHA  0x133cul
#define V9X_GA102_SET_SINGLE_ROP_CONTROL        0x135cul
#define V9X_GA102_SET_BLEND                     0x1360ul
#define V9X_GA102_SET_STENCIL_TEST              0x1380ul
#define V9X_GA102_SET_PS_SATURATE               0x13a8ul
#define V9X_GA102_SET_WINDOW_ORIGIN             0x13acul
#define V9X_GA102_SET_USER_CLIP_ENABLE          0x1510ul
#define V9X_GA102_SET_ANTI_ALIAS_ENABLE         0x1534ul
#define V9X_GA102_SET_ZT_SELECT                 0x1538ul
#define V9X_GA102_SET_ANTI_ALIAS_ALPHA_CONTROL  0x153cul
#define V9X_GA102_SET_RENDER_ENABLE_C           0x1558ul
#define V9X_GA102_SET_TEX_SAMPLER_POOL_A        0x155cul
#define V9X_GA102_SET_TEX_HEADER_POOL_A         0x1574ul
#define V9X_GA102_SET_ACTIVE_ZCULL_REGION       0x1590ul
#define V9X_GA102_SET_RT_LAYER                  0x15ccul
#define V9X_GA102_SET_ANTI_ALIAS                0x15d0ul
#define V9X_GA102_SET_EDGE_FLAG                 0x15e4ul
#define V9X_GA102_SET_ATTRIBUTE_DEFAULT         0x1610ul
#define V9X_GA102_END                           0x1614ul
#define V9X_GA102_BEGIN                         0x1618ul
#define V9X_GA102_SET_DA_PRIMITIVE_RESTART      0x1644ul
#define V9X_GA102_SET_TWO_SIDED_LIGHT           0x1688ul
#define V9X_GA102_SET_ZT_LAYER                  0x179cul
#define V9X_GA102_OGL_SET_CULL                  0x1918ul
#define V9X_GA102_SET_VIEWPORT_PIXEL            0x1924ul
#define V9X_GA102_SET_VIEWPORT_SCALE_OFFSET     0x192cul
#define V9X_GA102_SET_VIEWPORT_CLIP_CONTROL     0x193cul
#define V9X_GA102_SET_TOPOLOGY_CONTROL          0x1948ul
#define V9X_GA102_SET_WINDOW_CLIP_ENABLE        0x194cul
#define V9X_GA102_SET_CLIP_ID_TEST              0x197cul
#define V9X_GA102_SET_DEPTH_BOUNDS_TEST         0x19bcul
#define V9X_GA102_SET_LOGIC_OP                  0x19c4ul
#define V9X_GA102_SET_Z_COMPRESSION             0x19ccul
#define V9X_GA102_CLEAR_SURFACE                 0x19d0ul
#define V9X_GA102_SET_COLOR_COMPRESSION         0x19e0ul
#define V9X_GA102_SET_CT_WRITE                  0x1a00ul
#define V9X_GA102_SET_REPORT_SEMAPHORE_A        0x1b00ul
#define V9X_GA102_SET_VERTEX_STREAM_A_FORMAT    0x1c00ul
#define V9X_GA102_SET_PIPELINE_SHADER           0x2000ul
#define V9X_GA102_SET_PIPELINE_REGISTER_COUNT   0x200cul
#define V9X_GA102_SET_PIPELINE_ADDRESS_A        0x2014ul
#define V9X_GA102_PIPELINE_STRIDE               0x40ul
#define V9X_GA102_SET_CONSTANT_BUFFER_A         0x2380ul
#define V9X_GA102_BIND_GROUP_CONSTANT_BUFFER    0x2410ul
#define V9X_GA102_BIND_GROUP_STRIDE             0x20ul
#define V9X_GA102_SET_COLOR_CLAMP               0x2600ul

#define V9X_GA102_POLYGON_FILL                  0x1b02ul
#define V9X_GA102_SHADE_OGL_SMOOTH              0x1d01ul
#define V9X_GA102_CALL_LIMIT_128                8ul
#define V9X_GA102_ZCULL_NO_REGION               0x3ful
/* Pixel z clamped at both ends, a 256-wide guard band, clipping at w = 0
 * only, as nvk sets it: triangles are cut by the scissor-like clip. */
#define V9X_GA102_CLIP_CONTROL                  0x00000018ul
/* 0, 0, 0, 1 for components a vertex does not supply. */
#define V9X_GA102_ATTRIBUTE_DEFAULT             0x0000000eul
#define V9X_GA102_CT_WRITE_ALL                  0x00001111ul
#define V9X_GA102_CLEAR_COLOUR                  0x0000003cul
#define V9X_GA102_CLEAR_Z                       0x00000001ul
#define V9X_GA102_CLEAR_USE_RECT                0x00000010ul
#define V9X_GA102_FORMAT_A8R8G8B8               0x000000cful
#define V9X_GA102_MEMORY_PITCH                  0x00001000ul
/* Blocks 16 tiles tall, the same field for colour, Z and 2D. */
#define V9X_GA102_BLOCK_SIXTEEN                 0x00000040ul
#define V9X_GA102_ZT_FORMAT_ZF32                0x0000000aul
#define V9X_GA102_CACHES_INSTRUCTION_CONSTANT   0x00001001ul
#define V9X_GA102_BEGIN_TRIANGLES               4ul
/* Four 32-bit floats: widths 1 at 26:21, type 7 at 29:27; the offset goes
 * in 20:7, the stream, 0, in 4:0. */
#define V9X_GA102_ATTRIBUTE_FLOAT4              0x38200000ul
#define V9X_GA102_ATTRIBUTE_OFFSET_SHIFT        7u
#define V9X_GA102_STREAM_ENABLE                 0x00001000ul
/* Release after writes, from the whole pipeline, one word. */
#define V9X_GA102_REPORT_RELEASE                0x1000f010ul
/* clc797.h: SET_ZPASS_PIXEL_COUNT, and SET_REPORT_SEMAPHORE_D's REPORT_ONLY
 * of ZPASS_PIXEL_CNT64 once all before it is through the pipeline. nouveau's
 * nvc0_query_hw.c sends the same word, and reads the count as the second. */
#define V9X_GA102_SET_ZPASS_PIXEL_COUNT         0x1514ul
#define V9X_GA102_REPORT_PIXELS                 0x0100f002ul
#define V9X_GA102_SURFACE_ALIGN                 128ul
#define V9X_GA102_TILE_WIDTH                    64ul
#define V9X_GA102_TILE_LINES                    8ul
#define V9X_GA102_TILE_BYTES                    512ul
#define V9X_GA102_BLOCK_LINES                   128ul
#define V9X_GA102_BLOCK_BYTES                   0x2000ul
#define V9X_GA102_CONSTANT_ALIGN                256ul
#define V9X_GA102_CONSTANT_MAX                  0x10000ul
#define V9X_GA102_TABLE_ALIGN                   32ul
#define V9X_GA102_TABLE_MAX                     0x100000ul
#define V9X_GA102_MAX_EXTENT                    16384ul
#define V9X_GA102_FLOAT_ONE                     0x3f800000ul
#define V9X_GA102_PIPELINE_STAGES               6ul
/* Constant buffer binding groups (nvk_pipeline_bind_group). */
#define V9X_GA102_GROUP_VERTEX                  0ul
#define V9X_GA102_GROUP_PIXEL                   4ul
/* Code the chip may fetch ahead, in 256-byte blocks. */
#define V9X_GA102_PREFETCH_MAX                  127ul

void v9x_ga102_push_init(struct v9x_ga102_push *push, v9x_u32 *words,
                         v9x_u32 max)
{
    push->words = words;
    push->max = max;
    push->count = 0ul;
    push->overflow = 0ul;
}

static void v9x_ga102_word(struct v9x_ga102_push *push, v9x_u32 word)
{
    if (push->count >= push->max) {
        push->overflow = 1ul;
        return;
    }
    push->words[push->count] = word;
    ++push->count;
}

static void v9x_ga102_set(struct v9x_ga102_push *push, v9x_u32 method,
                          v9x_u32 value)
{
    v9x_ga102_word(push, V9X_GA102_HEAD(method, 1ul));
    v9x_ga102_word(push, value);
}

void v9x_ga102_push_3d_setup(struct v9x_ga102_push *push)
{
    static const v9x_u32 state[][2] = {
        { V9X_GA102_SET_OBJECT, V9X_GA102_3D_CLASS },
        { V9X_GA102_SET_RENDER_ENABLE_C, 1ul },
        /* The surface is linear, so nothing in it is compressed. */
        { V9X_GA102_SET_COLOR_COMPRESSION, 0ul },
        { V9X_GA102_SET_CT_SELECT, 1ul },
        { V9X_GA102_SET_CT_MRT_ENABLE, 1ul },
        { V9X_GA102_SET_RT_LAYER, 0ul },
        { V9X_GA102_SET_ZT_SELECT, 0ul },
        { V9X_GA102_SET_ACTIVE_ZCULL_REGION, V9X_GA102_ZCULL_NO_REGION },
        { V9X_GA102_SET_DEPTH_TEST, 0ul },
        { V9X_GA102_SET_DEPTH_WRITE, 0ul },
        { V9X_GA102_SET_DEPTH_BOUNDS_TEST, 0ul },
        { V9X_GA102_SET_STENCIL_TEST, 0ul },
        { V9X_GA102_SET_ALPHA_TEST, 0ul },
        { V9X_GA102_SET_BLEND_SEPARATE_FOR_ALPHA, 1ul },
        { V9X_GA102_SET_BLEND_STATE_PER_TARGET, 1ul },
        { V9X_GA102_SET_BLEND, 0ul },
        { V9X_GA102_SET_LOGIC_OP, 0ul },
        { V9X_GA102_SET_SINGLE_CT_WRITE_CONTROL, 1ul },
        { V9X_GA102_SET_CT_WRITE, V9X_GA102_CT_WRITE_ALL },
        { V9X_GA102_SET_SINGLE_ROP_CONTROL, 0ul },
        { V9X_GA102_SET_REDUCE_COLOR_THRESHOLDS, 0ul },
        { V9X_GA102_SET_CLEAR_SURFACE_CONTROL, 0ul },
        { V9X_GA102_SET_ANTI_ALIAS_ENABLE, 0ul },
        { V9X_GA102_SET_ANTI_ALIAS, 0ul },
        { V9X_GA102_SET_ANTI_ALIAS_ALPHA_CONTROL, 0ul },
#ifndef V9X_GA102_AS_GF108
        { V9X_GA102_SET_POST_PS_INITIAL_COVERAGE, 1ul },
#endif
        { V9X_GA102_SET_PS_SATURATE, 0ul },
        { V9X_GA102_SET_COLOR_CLAMP, 1ul },
        { V9X_GA102_SET_TWO_SIDED_LIGHT, 0ul },
        { V9X_GA102_SET_SHADE_MODE, V9X_GA102_SHADE_OGL_SMOOTH },
        { V9X_GA102_SET_RASTER_ENABLE, 1ul },
        { V9X_GA102_OGL_SET_CULL, 0ul },
        { V9X_GA102_SET_FRONT_POLYGON_MODE, V9X_GA102_POLYGON_FILL },
        { V9X_GA102_SET_BACK_POLYGON_MODE, V9X_GA102_POLYGON_FILL },
        { V9X_GA102_SET_POLY_OFFSET_FILL, 0ul },
        { V9X_GA102_SET_EDGE_FLAG, 1ul },
        { V9X_GA102_SET_WINDOW_ORIGIN, 0ul },
        { V9X_GA102_SET_WINDOW_OFFSET_X, 0ul },
        { V9X_GA102_SET_WINDOW_OFFSET_Y, 0ul },
        { V9X_GA102_SET_WINDOW_CLIP_ENABLE, 0ul },
        { V9X_GA102_SET_CLIP_ID_TEST, 0ul },
        { V9X_GA102_SET_USER_CLIP_ENABLE, 0ul },
        { V9X_GA102_SET_SCISSOR_ENABLE, 0ul },
        { V9X_GA102_SET_VIEWPORT_PIXEL, 0ul },
        { V9X_GA102_SET_VIEWPORT_SCALE_OFFSET, 1ul },
        { V9X_GA102_SET_VIEWPORT_CLIP_CONTROL, V9X_GA102_CLIP_CONTROL },
        { V9X_GA102_SET_API_VISIBLE_CALL_LIMIT, V9X_GA102_CALL_LIMIT_128 },
        { V9X_GA102_SET_SHADER_LOCAL_MEMORY_WINDOW, 0xff000000ul },
#ifndef V9X_GA102_AS_GF108
        { V9X_GA102_SET_MESH_CONTROL, 0ul },
#endif
        { V9X_GA102_SET_ATTRIBUTE_DEFAULT, V9X_GA102_ATTRIBUTE_DEFAULT },
        { V9X_GA102_SET_DA_PRIMITIVE_RESTART, 0ul },
        { V9X_GA102_SET_RESTART_VERTEX_ARRAY, 0ul },
        /* The topology comes with BEGIN. */
        { V9X_GA102_SET_TOPOLOGY_CONTROL, 0ul }
    };
    v9x_u32 index;

    for (index = 0ul; index < sizeof(state) / sizeof(state[0]); ++index) {
        v9x_ga102_set(push, state[index][0], state[index][1]);
    }
}

/* n / 2 as a float's bits, for n from 1 to 16384. */
static v9x_u32 v9x_ga102_half(v9x_u32 n)
{
    v9x_u32 exponent = 126ul + 23ul;

    while ((n & 0x00800000ul) == 0ul) {
        n <<= 1;
        --exponent;
    }
    return (exponent << 23) | (n & 0x007ffffful);
}

static int v9x_ga102_target_valid(const struct v9x_ga102_target *target)
{
    if (target->width == 0ul || target->height == 0ul ||
        target->width > V9X_GA102_MAX_EXTENT ||
        target->height > V9X_GA102_MAX_EXTENT ||
        target->pitch < target->width * 4ul) {
        return 0;
    }
    if (target->tiled != 0ul) {
        return (target->address & (V9X_GA102_BLOCK_BYTES - 1ul)) == 0ul &&
               (target->pitch & (V9X_GA102_TILE_WIDTH - 1ul)) == 0ul;
    }
    return ((target->address | target->pitch) &
            (V9X_GA102_SURFACE_ALIGN - 1ul)) == 0ul;
}

/*
 * A block is a column of tiles, one 64-byte tile wide, and blocks run
 * across. In a tile (Mesa's nil_copy.rs, CopyGOBTuring2D) each 16 bytes of
 * a line lie together; those of a line and column go by the bits, low to
 * high: line 0 and 1, column 0, line 2, column 1.
 */
v9x_u32 v9x_ga102_tiled_offset(v9x_u32 pitch, v9x_u32 x, v9x_u32 y)
{
    v9x_u32 column = x * 4ul;
    v9x_u32 in_block = y % V9X_GA102_BLOCK_LINES;
    v9x_u32 at;

    at = y / V9X_GA102_BLOCK_LINES * V9X_GA102_BLOCK_LINES * pitch;
    at += column / V9X_GA102_TILE_WIDTH * V9X_GA102_BLOCK_BYTES;
    at += in_block / V9X_GA102_TILE_LINES * V9X_GA102_TILE_BYTES;
    column %= V9X_GA102_TILE_WIDTH;
    return at + (column & 15ul) + ((y & 3ul) << 4) +
           ((column & 16ul) << 2) + ((y & 4ul) << 5) +
           ((column & 32ul) << 3);
}

/* The words of memory one layer of a tiled surface takes. */
static v9x_u32 v9x_ga102_layer_words(const struct v9x_ga102_target *target)
{
    return (target->height + V9X_GA102_BLOCK_LINES - 1ul) /
           V9X_GA102_BLOCK_LINES * V9X_GA102_BLOCK_LINES *
           (target->pitch / 4ul);
}

/* Not empty, and inside a valid target. */
static int v9x_ga102_rect_valid(const struct v9x_ga102_target *target,
                                const struct v9x_ga102_rect *rect)
{
    return v9x_ga102_target_valid(target) &&
           rect->x0 < rect->x1 && rect->x1 <= target->width &&
           rect->y0 < rect->y1 && rect->y1 <= target->height;
}

v9x_status v9x_ga102_push_target(struct v9x_ga102_push *push,
                                 const struct v9x_ga102_target *target)
{
    v9x_u32 half_width;
    v9x_u32 half_height;

    if (!v9x_ga102_target_valid(target)) {
        return V9X_STATUS_INVALID_ARGUMENT;
    }
    half_width = v9x_ga102_half(target->width);
    half_height = v9x_ga102_half(target->height);

    v9x_ga102_word(push, V9X_GA102_HEAD(V9X_GA102_SET_SURFACE_CLIP_HORIZONTAL,
                                        2ul));
    v9x_ga102_word(push, target->width << 16);
    v9x_ga102_word(push, target->height << 16);

    /* A linear target's width is its pitch in bytes; a tiled one's is the
     * same in pixels (nvk_cmd_draw.c). */
    v9x_ga102_word(push, V9X_GA102_HEAD(V9X_GA102_SET_COLOR_TARGET_A, 9ul));
    v9x_ga102_word(push, 0ul);
    v9x_ga102_word(push, target->address);
    v9x_ga102_word(push, target->tiled != 0ul ? target->pitch / 4ul :
                                                target->pitch);
    v9x_ga102_word(push, target->height);
    v9x_ga102_word(push, V9X_GA102_FORMAT_A8R8G8B8);
    v9x_ga102_word(push, target->tiled != 0ul ? V9X_GA102_BLOCK_SIXTEEN :
                                                V9X_GA102_MEMORY_PITCH);
    v9x_ga102_word(push, 1ul);
    v9x_ga102_word(push, target->tiled != 0ul ?
                         v9x_ga102_layer_words(target) : 0ul);
    v9x_ga102_word(push, 0ul);

    /* Clip space to pixels: scale, then offset. */
    v9x_ga102_word(push, V9X_GA102_HEAD(V9X_GA102_SET_VIEWPORT_SCALE_X,
                                        6ul));
    v9x_ga102_word(push, half_width);
    v9x_ga102_word(push, half_height);
    v9x_ga102_word(push, V9X_GA102_FLOAT_ONE);
    v9x_ga102_word(push, half_width);
    v9x_ga102_word(push, half_height);
    v9x_ga102_word(push, 0ul);

    v9x_ga102_word(push, V9X_GA102_HEAD(V9X_GA102_SET_VIEWPORT_CLIP_HORIZONTAL,
                                        4ul));
    v9x_ga102_word(push, target->width << 16);
    v9x_ga102_word(push, target->height << 16);
    v9x_ga102_word(push, 0ul);
    v9x_ga102_word(push, V9X_GA102_FLOAT_ONE);
    return V9X_STATUS_OK;
}

#ifndef V9X_GA102_AS_GF108
static void v9x_ga102_push_stage(struct v9x_ga102_push *push, v9x_u32 stage,
                                 v9x_u32 address,
                                 const struct v9x_ga102_program *program,
                                 v9x_u32 group)
{
    v9x_u32 at = stage * V9X_GA102_PIPELINE_STRIDE;
    v9x_u32 blocks = (program->words * 4ul + 255ul) / 256ul;

    if (blocks > V9X_GA102_PREFETCH_MAX) {
        blocks = V9X_GA102_PREFETCH_MAX;
    }
    v9x_ga102_set(push, V9X_GA102_SET_PIPELINE_SHADER + at,
                  (stage << 4) | 1ul);
    v9x_ga102_word(push, V9X_GA102_HEAD(V9X_GA102_SET_PIPELINE_REGISTER_COUNT
                                        + at, 2ul));
    v9x_ga102_word(push, program->registers);
    v9x_ga102_word(push, group);
    v9x_ga102_word(push, V9X_GA102_HEAD(V9X_GA102_SET_PIPELINE_ADDRESS_A +
                                        at, 3ul));
    v9x_ga102_word(push, 0ul);
    v9x_ga102_word(push, address);
    v9x_ga102_word(push, blocks);
}

v9x_status v9x_ga102_push_programs(struct v9x_ga102_push *push,
                                   v9x_u32 vertex_address,
                                   const struct v9x_ga102_program *vertex,
                                   v9x_u32 pixel_address,
                                   const struct v9x_ga102_program *pixel)
{
    v9x_u32 stage;

    if (((vertex_address | pixel_address) &
         (V9X_GA102_PROGRAM_ALIGN - 1ul)) != 0ul) {
        return V9X_STATUS_INVALID_ARGUMENT;
    }
    v9x_ga102_set(push, V9X_GA102_INVALIDATE_SHADER_CACHES,
                  V9X_GA102_CACHES_INSTRUCTION_CONSTANT);
    for (stage = 0ul; stage < V9X_GA102_PIPELINE_STAGES; ++stage) {
        if (stage == V9X_GA102_SPH_VERTEX) {
            v9x_ga102_push_stage(push, stage, vertex_address, vertex,
                                 V9X_GA102_GROUP_VERTEX);
        } else if (stage == V9X_GA102_SPH_PIXEL) {
            v9x_ga102_push_stage(push, stage, pixel_address, pixel,
                                 V9X_GA102_GROUP_PIXEL);
        } else {
            v9x_ga102_set(push, V9X_GA102_SET_PIPELINE_SHADER +
                          stage * V9X_GA102_PIPELINE_STRIDE, stage << 4);
        }
    }
    return V9X_STATUS_OK;
}
#endif

void v9x_ga102_push_clear(struct v9x_ga102_push *push,
                          const v9x_u32 rgba[4])
{
    v9x_u32 index;

    v9x_ga102_word(push, V9X_GA102_HEAD(V9X_GA102_SET_COLOR_CLEAR_VALUE,
                                        4ul));
    for (index = 0ul; index < 4ul; ++index) {
        v9x_ga102_word(push, rgba[index]);
    }
    v9x_ga102_set(push, V9X_GA102_CLEAR_SURFACE, V9X_GA102_CLEAR_COLOUR);
}

v9x_status v9x_ga102_push_clear_rect(struct v9x_ga102_push *push,
                                     const struct v9x_ga102_target *target,
                                     const struct v9x_ga102_rect *rect,
                                     const v9x_u32 rgba[4])
{
    if (!v9x_ga102_rect_valid(target, rect)) {
        return V9X_STATUS_INVALID_ARGUMENT;
    }
    v9x_ga102_set(push, V9X_GA102_SET_CLEAR_SURFACE_CONTROL,
                  V9X_GA102_CLEAR_USE_RECT);
    v9x_ga102_word(push, V9X_GA102_HEAD(V9X_GA102_SET_CLEAR_RECT_HORIZONTAL,
                                        2ul));
    v9x_ga102_word(push, (rect->x1 << 16) | rect->x0);
    v9x_ga102_word(push, (rect->y1 << 16) | rect->y0);
    v9x_ga102_push_clear(push, rgba);
    /* As v9x_ga102_push_3d_setup left it, so a later clear is whole. */
    v9x_ga102_set(push, V9X_GA102_SET_CLEAR_SURFACE_CONTROL, 0ul);
    return V9X_STATUS_OK;
}

v9x_status v9x_ga102_push_depth_target(struct v9x_ga102_push *push,
                                       const struct v9x_ga102_target *target,
                                       v9x_u32 address)
{
    if (!v9x_ga102_target_valid(target) || target->tiled == 0ul ||
        (address & (V9X_GA102_BLOCK_BYTES - 1ul)) != 0ul) {
        return V9X_STATUS_INVALID_ARGUMENT;
    }
    v9x_ga102_word(push, V9X_GA102_HEAD(V9X_GA102_SET_ZT_A, 5ul));
    v9x_ga102_word(push, 0ul);
    v9x_ga102_word(push, address);
    v9x_ga102_word(push, V9X_GA102_ZT_FORMAT_ZF32);
    v9x_ga102_word(push, V9X_GA102_BLOCK_SIXTEEN);
    v9x_ga102_word(push, v9x_ga102_layer_words(target));

    v9x_ga102_word(push, V9X_GA102_HEAD(V9X_GA102_SET_ZT_SIZE_A, 3ul));
    v9x_ga102_word(push, target->pitch / 4ul);
    v9x_ga102_word(push, target->height);
    v9x_ga102_word(push, 1ul);

    v9x_ga102_set(push, V9X_GA102_SET_ZT_LAYER, 0ul);
    /* The page kind is the uncompressed one. */
    v9x_ga102_set(push, V9X_GA102_SET_Z_COMPRESSION, 0ul);
#ifndef V9X_GA102_AS_GF108
    v9x_ga102_set(push, V9X_GA102_SET_ZT_SPARSE, 0ul);
#endif
    v9x_ga102_set(push, V9X_GA102_SET_ZT_SELECT, 1ul);
    return V9X_STATUS_OK;
}

void v9x_ga102_push_clear_depth(struct v9x_ga102_push *push, v9x_u32 z)
{
    v9x_ga102_set(push, V9X_GA102_SET_Z_CLEAR_VALUE, z);
    v9x_ga102_set(push, V9X_GA102_CLEAR_SURFACE, V9X_GA102_CLEAR_Z);
}

v9x_status v9x_ga102_push_depth_state(struct v9x_ga102_push *push,
                                      v9x_u32 func, v9x_u32 write)
{
    if (func > V9X_GA102_DEPTH_ALWAYS || write > 1ul ||
        (func == V9X_GA102_DEPTH_OFF && write != 0ul)) {
        return V9X_STATUS_INVALID_ARGUMENT;
    }
    if (func != V9X_GA102_DEPTH_OFF) {
        /* The method takes Direct3D's numbers as they are. */
        v9x_ga102_set(push, V9X_GA102_SET_DEPTH_FUNC, func);
    }
    v9x_ga102_set(push, V9X_GA102_SET_DEPTH_TEST,
                  func != V9X_GA102_DEPTH_OFF ? 1ul : 0ul);
    v9x_ga102_set(push, V9X_GA102_SET_DEPTH_WRITE, write);
    return V9X_STATUS_OK;
}

#ifndef V9X_GA102_AS_GF108
/* ---- Textures. The names are clc797tex.h's. ---- */

/* Components 8:8:8:8, each a normalised integer; memory order is blue,
 * green, red, alpha, so x comes from the third, z from the first. */
#define V9X_GA102_HEAD_A8R8G8B8                 0x54e24908ul
#define V9X_GA102_HEAD_VERSION_PITCH            0x00400000ul
#define V9X_GA102_HEAD_PITCH_SHIFT              5u
/* The three level of detail qualities high, as Mesa's NIL sets them. */
#define V9X_GA102_HEAD_QUALITY                  0x00070000ul
/* Two-dimensional without mipmaps; the border from the sampler. */
#define V9X_GA102_HEAD_2D_NO_MIPMAP             0xe3800000ul
#define V9X_GA102_HEAD_NORMALIZED               0x80000000ul
/* Anisotropic spread functions two and one, NIL's. */
#define V9X_GA102_HEAD_SPREAD                   0x03000000ul

/* Wrapped, linear light conversion on, and two font filter bits this class
 * no longer names but both Mesa drivers still set. */
#define V9X_GA102_SAMPLER_WRAP                  0x00026000ul
/* Nearest texel both ways, no mipmaps, cube edges spanned. */
#define V9X_GA102_SAMPLER_NEAREST               0x00000251ul

v9x_status v9x_ga102_texture_header(v9x_u32 *header,
                                    const struct v9x_ga102_target *texture)
{
    if (!v9x_ga102_target_valid(texture) || texture->tiled != 0ul) {
        return V9X_STATUS_INVALID_ARGUMENT;
    }
    header[0] = V9X_GA102_HEAD_A8R8G8B8;
    header[1] = texture->address;
    header[2] = V9X_GA102_HEAD_VERSION_PITCH;
    header[3] = V9X_GA102_HEAD_QUALITY |
                (texture->pitch >> V9X_GA102_HEAD_PITCH_SHIFT);
    header[4] = V9X_GA102_HEAD_2D_NO_MIPMAP | (texture->width - 1ul);
    header[5] = V9X_GA102_HEAD_NORMALIZED | (texture->height - 1ul);
    header[6] = V9X_GA102_HEAD_SPREAD;
    header[7] = 0ul;
    return V9X_STATUS_OK;
}

void v9x_ga102_sampler_point(v9x_u32 *sampler)
{
    v9x_u32 index;

    for (index = 0ul; index < V9X_GA102_TABLE_WORDS; ++index) {
        sampler[index] = 0ul;
    }
    sampler[0] = V9X_GA102_SAMPLER_WRAP;
    sampler[1] = V9X_GA102_SAMPLER_NEAREST;
}

v9x_status v9x_ga102_push_textures(struct v9x_ga102_push *push,
                                   v9x_u32 headers, v9x_u32 samplers,
                                   v9x_u32 count)
{
    if (((headers | samplers) & (V9X_GA102_TABLE_ALIGN - 1ul)) != 0ul ||
        count == 0ul || count > V9X_GA102_TABLE_MAX) {
        return V9X_STATUS_INVALID_ARGUMENT;
    }
    v9x_ga102_word(push, V9X_GA102_HEAD(V9X_GA102_SET_TEX_HEADER_POOL_A,
                                        3ul));
    v9x_ga102_word(push, 0ul);
    v9x_ga102_word(push, headers);
    v9x_ga102_word(push, count - 1ul);
    v9x_ga102_word(push, V9X_GA102_HEAD(V9X_GA102_SET_TEX_SAMPLER_POOL_A,
                                        3ul));
    v9x_ga102_word(push, 0ul);
    v9x_ga102_word(push, samplers);
    v9x_ga102_word(push, count - 1ul);
    /* The handle carries both numbers. */
    v9x_ga102_set(push, V9X_GA102_SET_SAMPLER_BINDING, 0ul);
    v9x_ga102_set(push, V9X_GA102_INVALIDATE_SAMPLER_CACHE, 0ul);
    v9x_ga102_set(push, V9X_GA102_INVALIDATE_HEADER_CACHE, 0ul);
    v9x_ga102_set(push, V9X_GA102_INVALIDATE_TEXTURE_CACHE, 0ul);
    return V9X_STATUS_OK;
}
#endif

v9x_status v9x_ga102_push_constants(struct v9x_ga102_push *push,
                                    v9x_u32 address, v9x_u32 bytes)
{
    if ((address & (V9X_GA102_CONSTANT_ALIGN - 1ul)) != 0ul ||
        (bytes & 15ul) != 0ul || bytes == 0ul ||
        bytes > V9X_GA102_CONSTANT_MAX) {
        return V9X_STATUS_INVALID_ARGUMENT;
    }
    v9x_ga102_word(push, V9X_GA102_HEAD(V9X_GA102_SET_CONSTANT_BUFFER_A,
                                        3ul));
    v9x_ga102_word(push, V9X_GA102_CONSTANT_SIZE(bytes));
    v9x_ga102_word(push, 0ul);
    v9x_ga102_word(push, address);
    /* Valid, as buffer 0. */
    v9x_ga102_set(push, V9X_GA102_BIND_GROUP_CONSTANT_BUFFER +
                  V9X_GA102_GROUP_PIXEL * V9X_GA102_BIND_GROUP_STRIDE, 1ul);
    return V9X_STATUS_OK;
}

#ifndef V9X_GA102_AS_GF108
v9x_status v9x_ga102_push_triangles(struct v9x_ga102_push *push,
                                    v9x_u32 vertices, v9x_u32 count)
{
    if (count == 0ul || count % 3ul != 0ul || (vertices & 3ul) != 0ul ||
        count > 0x00100000ul) {
        return V9X_STATUS_INVALID_ARGUMENT;
    }
    v9x_ga102_word(push, V9X_GA102_HEAD(V9X_GA102_SET_VERTEX_ATTRIBUTE_A,
                                        2ul));
    v9x_ga102_word(push, V9X_GA102_ATTRIBUTE_FLOAT4);
    v9x_ga102_word(push, V9X_GA102_ATTRIBUTE_FLOAT4 |
                   (16ul << V9X_GA102_ATTRIBUTE_OFFSET_SHIFT));
    v9x_ga102_word(push, V9X_GA102_HEAD(V9X_GA102_SET_VERTEX_STREAM_A_FORMAT,
                                        3ul));
    v9x_ga102_word(push, V9X_GA102_STREAM_ENABLE | V9X_GA102_VERTEX_BYTES);
    v9x_ga102_word(push, 0ul);
    v9x_ga102_word(push, vertices);
    v9x_ga102_word(push, V9X_GA102_HEAD(V9X_GA102_SET_VERTEX_STREAM_SIZE_A,
                                        2ul));
    v9x_ga102_word(push, 0ul);
    v9x_ga102_word(push, count * V9X_GA102_VERTEX_BYTES);

    v9x_ga102_set(push, V9X_GA102_BEGIN, V9X_GA102_BEGIN_TRIANGLES);
    v9x_ga102_word(push, V9X_GA102_HEAD(V9X_GA102_SET_VERTEX_ARRAY_START,
                                        2ul));
    v9x_ga102_word(push, 0ul);
    v9x_ga102_word(push, count);
    v9x_ga102_set(push, V9X_GA102_END, 0ul);
    return V9X_STATUS_OK;
}
#endif

void v9x_ga102_push_pixel_count(struct v9x_ga102_push *push, v9x_u32 on)
{
    v9x_ga102_word(push, V9X_GA102_HEAD(V9X_GA102_SET_ZPASS_PIXEL_COUNT,
                                        1ul));
    v9x_ga102_word(push, on != 0ul ? 1ul : 0ul);
}

void v9x_ga102_push_pixel_report(struct v9x_ga102_push *push,
                                 v9x_u32 address, v9x_u32 payload)
{
    v9x_ga102_word(push, V9X_GA102_HEAD(V9X_GA102_SET_REPORT_SEMAPHORE_A,
                                        4ul));
    v9x_ga102_word(push, 0ul);
    v9x_ga102_word(push, address);
    v9x_ga102_word(push, payload);
    v9x_ga102_word(push, V9X_GA102_REPORT_PIXELS);
}

void v9x_ga102_push_3d_release(struct v9x_ga102_push *push, v9x_u32 address,
                               v9x_u32 payload)
{
    v9x_ga102_word(push, V9X_GA102_HEAD(V9X_GA102_SET_REPORT_SEMAPHORE_A,
                                        4ul));
    v9x_ga102_word(push, 0ul);
    v9x_ga102_word(push, address);
    v9x_ga102_word(push, payload);
    v9x_ga102_word(push, V9X_GA102_REPORT_RELEASE);
}

/* ---- The 2D class. The names are cl902d.h's. ---- */

/* Mesa's subchannel for this class (nvc0_winsys.h SUBC_2D). */
#define V9X_GA102_SUBC_2D                       3ul
#define V9X_GA102_HEAD_2D(method, count) \
    (V9X_GA102_HEAD(method, count) | (V9X_GA102_SUBC_2D << 13))

#define V9X_GA102_2D_WAIT_FOR_IDLE              0x0110ul
#define V9X_GA102_2D_SET_DST_FORMAT             0x0200ul
#define V9X_GA102_2D_SET_SRC_FORMAT             0x0230ul
#define V9X_GA102_2D_INVALIDATE_TEXTURE_CACHE   0x0240ul
#define V9X_GA102_2D_SET_SRC_PITCH              0x0244ul
#define V9X_GA102_2D_SET_NUM_PROCESSING_CLUSTERS 0x0260ul
#define V9X_GA102_2D_SET_RENDER_ENABLE_C        0x026cul
#define V9X_GA102_2D_SET_CLIP_ENABLE            0x0290ul
#define V9X_GA102_2D_SET_COLOR_KEY_ENABLE       0x029cul
#define V9X_GA102_2D_SET_OPERATION              0x02acul
#define V9X_GA102_2D_RENDER_SOLID_PRIM_MODE     0x0580ul
#define V9X_GA102_2D_RENDER_SOLID_PRIM_POINT    0x0600ul

#define V9X_GA102_2D_COPY_SAMPLE_MODE           0x088cul
#define V9X_GA102_2D_COPY_DST_X0                0x08b0ul

#define V9X_GA102_2D_OPERATION_SRCCOPY          3ul
#define V9X_GA102_2D_LAYOUT_PITCH               1ul
#define V9X_GA102_2D_PRIM_RECTS                 4ul
#define V9X_GA102_HOST_RELEASE_WORDS            6ul

/* As Mesa's nvc0_screen.c sets the class up, less what only its uploads
 * use. */
void v9x_ga102_push_2d_setup(struct v9x_ga102_push *push)
{
    static const v9x_u32 state[][2] = {
        { V9X_GA102_SET_OBJECT, V9X_GA102_2D_CLASS },
        { V9X_GA102_2D_SET_NUM_PROCESSING_CLUSTERS, 0ul },
        { V9X_GA102_2D_SET_OPERATION, V9X_GA102_2D_OPERATION_SRCCOPY },
        { V9X_GA102_2D_SET_CLIP_ENABLE, 0ul },
        { V9X_GA102_2D_SET_COLOR_KEY_ENABLE, 0ul },
        { V9X_GA102_2D_SET_RENDER_ENABLE_C, 1ul }
    };
    v9x_u32 index;

    for (index = 0ul; index < sizeof(state) / sizeof(state[0]); ++index) {
        v9x_ga102_word(push, V9X_GA102_HEAD_2D(state[index][0], 1ul));
        v9x_ga102_word(push, state[index][1]);
    }
}

/* Format, layout, block size, depth, layer, pitch, width, height, address. */
static void v9x_ga102_push_2d_dest(struct v9x_ga102_push *push,
                                   const struct v9x_ga102_target *target)
{
    v9x_ga102_word(push, V9X_GA102_HEAD_2D(V9X_GA102_2D_SET_DST_FORMAT,
                                           10ul));
    v9x_ga102_word(push, V9X_GA102_FORMAT_A8R8G8B8);
    v9x_ga102_word(push, V9X_GA102_2D_LAYOUT_PITCH);
    v9x_ga102_word(push, 0ul);
    v9x_ga102_word(push, 1ul);
    v9x_ga102_word(push, 0ul);
    v9x_ga102_word(push, target->pitch);
    v9x_ga102_word(push, target->width);
    v9x_ga102_word(push, target->height);
    v9x_ga102_word(push, 0ul);
    v9x_ga102_word(push, target->address);
}

v9x_status v9x_ga102_push_2d_fill(struct v9x_ga102_push *push,
                                  const struct v9x_ga102_target *target,
                                  const struct v9x_ga102_rect *rect,
                                  v9x_u32 colour)
{
    if (!v9x_ga102_rect_valid(target, rect) || target->tiled != 0ul) {
        return V9X_STATUS_INVALID_ARGUMENT;
    }
    v9x_ga102_push_2d_dest(push, target);

    /* The primitive, the colour's format, the colour. */
    v9x_ga102_word(push, V9X_GA102_HEAD_2D(
                             V9X_GA102_2D_RENDER_SOLID_PRIM_MODE, 3ul));
    v9x_ga102_word(push, V9X_GA102_2D_PRIM_RECTS);
    v9x_ga102_word(push, V9X_GA102_FORMAT_A8R8G8B8);
    v9x_ga102_word(push, colour);

    /* The last word draws. */
    v9x_ga102_word(push, V9X_GA102_HEAD_2D(
                             V9X_GA102_2D_RENDER_SOLID_PRIM_POINT, 4ul));
    v9x_ga102_word(push, rect->x0);
    v9x_ga102_word(push, rect->y0);
    v9x_ga102_word(push, rect->x1);
    v9x_ga102_word(push, rect->y1);
    return V9X_STATUS_OK;
}

/* As Mesa's nvc0_2d_texture_do_copy, less what only scaling needs. */
v9x_status v9x_ga102_push_2d_copy(struct v9x_ga102_push *push,
                                  const struct v9x_ga102_target *source,
                                  const struct v9x_ga102_target *dest,
                                  const struct v9x_ga102_rect *rect)
{
    if (!v9x_ga102_rect_valid(source, rect) ||
        !v9x_ga102_rect_valid(dest, rect) || dest->tiled != 0ul) {
        return V9X_STATUS_INVALID_ARGUMENT;
    }
    /* This class reads the source as a texture: the drawing has to be in
     * memory, and nothing older in the texture cache. */
    v9x_ga102_word(push, V9X_GA102_HEAD_2D(V9X_GA102_2D_WAIT_FOR_IDLE, 1ul));
    v9x_ga102_word(push, 0ul);
    v9x_ga102_word(push, V9X_GA102_HEAD_2D(
                             V9X_GA102_2D_INVALIDATE_TEXTURE_CACHE, 1ul));
    v9x_ga102_word(push, 0ul);

    /* Format, layout, block size, depth; pitch, width, height, address. */
    v9x_ga102_word(push, V9X_GA102_HEAD_2D(V9X_GA102_2D_SET_SRC_FORMAT,
                                           4ul));
    v9x_ga102_word(push, V9X_GA102_FORMAT_A8R8G8B8);
    v9x_ga102_word(push, source->tiled != 0ul ? 0ul :
                                                V9X_GA102_2D_LAYOUT_PITCH);
    v9x_ga102_word(push, source->tiled != 0ul ? V9X_GA102_BLOCK_SIXTEEN :
                                                0ul);
    v9x_ga102_word(push, 1ul);
    v9x_ga102_word(push, V9X_GA102_HEAD_2D(V9X_GA102_2D_SET_SRC_PITCH,
                                           5ul));
    v9x_ga102_word(push, source->pitch);
    v9x_ga102_word(push, source->width);
    v9x_ga102_word(push, source->height);
    v9x_ga102_word(push, 0ul);
    v9x_ga102_word(push, source->address);
    v9x_ga102_push_2d_dest(push, dest);

    /* From pixel centres, unfiltered. */
    v9x_ga102_word(push, V9X_GA102_HEAD_2D(V9X_GA102_2D_COPY_SAMPLE_MODE,
                                           1ul));
    v9x_ga102_word(push, 0ul);
    /* The destination, one source pixel a step each way (fraction, whole),
     * the source; the last word draws. */
    v9x_ga102_word(push, V9X_GA102_HEAD_2D(V9X_GA102_2D_COPY_DST_X0, 12ul));
    v9x_ga102_word(push, rect->x0);
    v9x_ga102_word(push, rect->y0);
    v9x_ga102_word(push, rect->x1 - rect->x0);
    v9x_ga102_word(push, rect->y1 - rect->y0);
    v9x_ga102_word(push, 0ul);
    v9x_ga102_word(push, 1ul);
    v9x_ga102_word(push, 0ul);
    v9x_ga102_word(push, 1ul);
    v9x_ga102_word(push, 0ul);
    v9x_ga102_word(push, rect->x0);
    v9x_ga102_word(push, 0ul);
    v9x_ga102_word(push, rect->y0);
    return V9X_STATUS_OK;
}

#ifndef V9X_GA102_AS_GF108
void v9x_ga102_push_release(struct v9x_ga102_push *push, v9x_u32 address,
                            v9x_u32 payload)
{
    v9x_u32 words[V9X_GA102_HOST_RELEASE_WORDS];
    v9x_u32 count = v9x_ga102_push_host_release(words, address, payload);
    v9x_u32 index;

    for (index = 0ul; index < count; ++index) {
        v9x_ga102_word(push, words[index]);
    }
}
#endif
