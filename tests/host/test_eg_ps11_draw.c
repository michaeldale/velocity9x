/*
 * V9XEG3D /ps11's draws (tools\diag\eg_ps11_probe.h) run on the host before
 * a card runs them: step 3 of docs\plans\ati-terascale-ps11.md.
 *
 * The probe's bytes go into an array laid out as its VRAM window is, and
 * its packets are read back into a register file. Everything the draw then
 * uses is found through those registers and resources and nowhere else: the
 * shaders at SQ_PGM_START_*, the vertices, texels and constants at the
 * addresses their packets carry, a pixel shader input by the semantic it
 * asks for, the target's channels by its format and COMP_SWAP. The words
 * run in ts_sim.c's model of the shader core, and the probe's own judge
 * reads the result. So a wrong offset, count, unit or swizzle fails here.
 * What the packets do in silicon is the card's to say.
 *
 * Field positions are evergreend.h's, written out again rather than taken
 * from eg_3d.c.
 */
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "ts_sim.h"
#include "../../tools/diag/eg_ps11_probe.h"

static unsigned int failures;
#define CHECK(e) do { if (!(e)) { \
    printf("FAIL %s:%u: %s\n", __FILE__, (unsigned int)__LINE__, #e); \
    ++failures; } } while (0)

#define WINDOW_GPU      0x0f100000ul
#define WINDOW_DWORDS   16384ul
#define STREAM_DWORDS   1200u
#define CONTEXT_FIRST   0x28000ul
#define CONTEXT_COUNT   0x400ul
#define RESOURCE_DWORDS 0x600ul
#define SAMPLER_DWORDS  48ul
#define VERTEX_RESOURCE 0x580ul
#define FIELD(word, shift, bits) (((word) >> (shift)) & ((1ul << (bits)) - 1ul))

static v9x_u32 window[WINDOW_DWORDS];
static v9x_u32 packets[STREAM_DWORDS];
static v9x_u32 context[CONTEXT_COUNT];
static v9x_u32 resource[RESOURCE_DWORDS];
static v9x_u32 sampler[SAMPLER_DWORDS];
static v9x_u32 drawn;           /* vertices DRAW_INDEX_AUTO asked for */
static struct v9x_ts_sim sim;
static const char *wrong;

static v9x_u32 reg(v9x_u32 offset)
{
    return context[(offset - CONTEXT_FIRST) >> 2];
}

/* The window at a 256-byte-unit GPU address. */
static v9x_u32 *at_gpu(v9x_u32 units)
{
    v9x_u32 offset = units * 256ul - WINDOW_GPU;

    if (offset >= WINDOW_DWORDS * 4ul) {
        wrong = "an address outside the window";
        offset = 0ul;
    }
    return window + offset / 4ul;
}

static void load(v9x_u32 offset, const v9x_u32 *words, v9x_u32 count)
{
    memcpy(window + offset / 4ul, words, count * sizeof(words[0]));
}

/* The packets, into the register file. 1 when every one is accounted
 * for. */
static int read_packets(v9x_u32 count)
{
    v9x_u32 at = 0ul;
    v9x_u32 op;
    v9x_u32 body;
    v9x_u32 *file;
    v9x_u32 limit;
    v9x_u32 n;

    memset(context, 0, sizeof(context));
    memset(resource, 0, sizeof(resource));
    memset(sampler, 0, sizeof(sampler));
    drawn = 0ul;
    while (at < count) {
        if ((packets[at] >> 30) != 3ul) {
            return 0;
        }
        op = FIELD(packets[at], 8, 8);
        body = FIELD(packets[at], 16, 14) + 1ul;
        file = 0;
        limit = 0ul;
        if (op == 0x69ul) {
            file = context;
            limit = CONTEXT_COUNT;
        } else if (op == 0x6dul) {
            file = resource;
            limit = RESOURCE_DWORDS;
        } else if (op == 0x6eul) {
            file = sampler;
            limit = SAMPLER_DWORDS;
        } else if (op == 0x2dul) {
            drawn = packets[at + 1ul];
        }
        if (file != 0) {
            if (at + body >= count + 1ul ||
                packets[at + 1ul] + body - 1ul > limit) {
                return 0;
            }
            for (n = 0ul; n + 1ul < body; ++n) {
                file[packets[at + 1ul] + n] = packets[at + 2ul + n];
            }
        }
        at += 1ul + body;
    }
    return at == count;
}

/* A nearest, clamped sample of the resource bound to a unit. */
static void sample(void *user, v9x_u32 unit, v9x_u32 normalised,
                   const float coords[4], float rgba[4])
{
    const v9x_u32 *word = resource + unit * 8ul;
    float memory[6];
    double u;
    double v;
    v9x_u32 pitch;
    v9x_u32 texel;
    v9x_u32 size[2];
    long at[2];
    v9x_u32 n;

    (void)user;
    if (FIELD(word[7], 30, 2) != 2ul || FIELD(word[0], 0, 3) != 1ul ||
        FIELD(word[7], 0, 6) != 0x1aul || FIELD(word[1], 28, 4) != 0ul ||
        (normalised & 3ul) != 3ul || (sampler[unit * 3ul] & 0x3ful) != 0x12ul) {
        wrong = "a texture not bound as the draw needs it";
        rgba[0] = rgba[1] = rgba[2] = rgba[3] = 0.0f;
        return;
    }
    pitch = (FIELD(word[0], 6, 12) + 1ul) * 8ul;
    size[0] = FIELD(word[0], 18, 14) + 1ul;
    size[1] = FIELD(word[1], 0, 14) + 1ul;
    u = floor((double)coords[0] * (double)size[0]);
    v = floor((double)coords[1] * (double)size[1]);
    at[0] = u < 0.0 ? 0l : u >= (double)size[0] ? (long)size[0] - 1l : (long)u;
    at[1] = v < 0.0 ? 0l : v >= (double)size[1] ? (long)size[1] - 1l : (long)v;
    texel = at_gpu(word[2])[(v9x_u32)at[1] * pitch + (v9x_u32)at[0]];
    for (n = 0ul; n < 4ul; ++n) {
        memory[n] = (float)FIELD(texel, n * 8ul, 8) / 255.0f;
    }
    memory[4] = 0.0f;
    memory[5] = 1.0f;
    for (n = 0ul; n < 4ul; ++n) {
        rgba[n] = memory[FIELD(word[4], 16ul + n * 3ul, 3)];
    }
}

/* The colour buffer's bytes for one exported colour: COMP_SWAP 0 puts x
 * lowest, 1 (ALT) exchanges x and z, 2 (STD_REV) reverses them all, which
 * for three channels is the same exchange. */
static void write_pixel(v9x_u32 index, const float colour[4])
{
    v9x_u32 info = reg(0x28c70ul);
    v9x_u32 format = FIELD(info, 2, 6);
    v9x_u32 swap = FIELD(info, 15, 2);
    v9x_u32 *target = at_gpu(reg(0x28c60ul));
    double value[4];
    v9x_u32 n;

    for (n = 0ul; n < 4ul; ++n) {
        value[n] = colour[n] < 0.0f ? 0.0 : colour[n] > 1.0f ? 1.0
                                          : (double)colour[n];
    }
    if (swap != 0ul) {
        double x = value[0];

        value[0] = value[2];
        value[2] = x;
    }
    if (format == 0x1aul && swap < 2ul) {
        target[index] = (v9x_u32)(value[0] * 255.0 + 0.5) |
                        ((v9x_u32)(value[1] * 255.0 + 0.5) << 8) |
                        ((v9x_u32)(value[2] * 255.0 + 0.5) << 16) |
                        ((v9x_u32)(value[3] * 255.0 + 0.5) << 24);
    } else if (format == 0x08ul && (swap == 0ul || swap == 2ul)) {
        ((v9x_u16 *)target)[index] =
            (v9x_u16)((v9x_u32)(value[0] * 31.0 + 0.5) |
                      ((v9x_u32)(value[1] * 63.0 + 0.5) << 5) |
                      ((v9x_u32)(value[2] * 31.0 + 0.5) << 11));
    } else {
        wrong = "a target format or swap not modelled";
    }
}

static int run_words(v9x_u32 stage, v9x_u32 start, v9x_u32 gprs)
{
    const v9x_u32 *code = at_gpu(reg(start));

    (void)gprs;
    if (!v9x_ts_sim_run(&sim, code, stage == V9X_TS_SIM_VERTEX ?
                        v9x_egp_vs_dwords : v9x_egp_ps_dwords)) {
        wrong = sim.error;
        return 0;
    }
    return 1;
}

static float exported[V9X_EGP_VERTEX_COUNT][V9X_TS_SIM_PARAMS][4];
static float position[V9X_EGP_VERTEX_COUNT][4];

/* Each input's place among the exports: the semantic it asks for, looked
 * for in SPI_VS_OUT_ID. */
static v9x_u32 export_of(v9x_u32 input)
{
    v9x_u32 semantic = FIELD(reg(0x28644ul + input * 4ul), 0, 8);
    v9x_u32 count = FIELD(reg(0x286c4ul), 1, 5) + 1ul;
    v9x_u32 n;

    for (n = 0ul; n < count; ++n) {
        if (FIELD(reg(0x2861cul + (n / 4ul) * 4ul), (n % 4ul) * 8ul, 8) ==
            semantic) {
            return n;
        }
    }
    wrong = "an input with no export";
    return 0ul;
}

static void run_draw(void)
{
    const v9x_u32 *vertex = resource + VERTEX_RESOURCE;
    v9x_u32 stride = FIELD(vertex[2], 8, 11);
    v9x_u32 inputs = FIELD(reg(0x286ccul), 0, 6);
    v9x_u32 gprs;
    v9x_u32 from[V9X_TS_SIM_PARAMS];
    v9x_u32 n;
    v9x_u32 a;
    v9x_u32 c;
    v9x_u32 x;
    v9x_u32 y;

    if (drawn != V9X_EGP_VERTEX_COUNT || vertex[7] != 0xc0000000ul ||
        vertex[1] + 1ul != stride * drawn || inputs == 0ul ||
        inputs > V9X_TS_SIM_PARAMS) {
        wrong = "the vertices or the inputs are not the draw's";
        return;
    }
    gprs = FIELD(reg(0x28860ul), 0, 8);
    for (n = 0ul; n < drawn && wrong == 0; ++n) {
        v9x_ts_sim_reset(&sim, V9X_TS_SIM_VERTEX, gprs);
        sim.vertex = (const v9x_u8 *)window + (vertex[0] - WINDOW_GPU) +
                     n * stride;
        sim.vertex_bytes = stride;
        if (!run_words(V9X_TS_SIM_VERTEX, 0x2885cul, gprs)) {
            return;
        }
        if (sim.params_exported != 0x3ful || sim.pos_exported == 0ul) {
            wrong = "not every parameter exported";
        }
        memcpy(exported[n], sim.param, sizeof(exported[n]));
        memcpy(position[n], sim.pos, sizeof(position[n]));
    }
    for (n = 0ul; n < inputs; ++n) {
        from[n] = export_of(n);
    }

    gprs = FIELD(reg(0x28844ul), 0, 8);
    for (y = 0ul; y < V9X_EGP_HEIGHT; ++y) {
        for (x = 0ul; x < V9X_EGP_PITCH && wrong == 0; ++x) {
            /* Within the rectangle, the triangle whose barycentrics are
             * all positive; w is 1, so they are the interpolants'. */
            float px = (float)x + 0.5f;
            float py = (float)y + 0.5f;
            float weight[3];
            v9x_u32 t;
            int inside = 0;

            for (t = 0ul; t < drawn && !inside; t += 3ul) {
                const float *p0 = position[t];
                const float *p1 = position[t + 1ul];
                const float *p2 = position[t + 2ul];
                float area = (p1[0] - p0[0]) * (p2[1] - p0[1]) -
                             (p2[0] - p0[0]) * (p1[1] - p0[1]);

                weight[1] = ((px - p0[0]) * (p2[1] - p0[1]) -
                             (p2[0] - p0[0]) * (py - p0[1])) / area;
                weight[2] = ((p1[0] - p0[0]) * (py - p0[1]) -
                             (px - p0[0]) * (p1[1] - p0[1])) / area;
                weight[0] = 1.0f - weight[1] - weight[2];
                inside = weight[0] >= 0.0f && weight[1] >= 0.0f &&
                         weight[2] >= 0.0f;
            }
            if (!inside) {
                continue;
            }
            t -= 3ul;
            v9x_ts_sim_reset(&sim, V9X_TS_SIM_PIXEL, gprs);
            sim.params_in = inputs;
            for (a = 0ul; a < inputs; ++a) {
                for (c = 0ul; c < 4ul; ++c) {
                    sim.param_in[a][c] =
                        exported[t][from[a]][c] * weight[0] +
                        exported[t + 1ul][from[a]][c] * weight[1] +
                        exported[t + 2ul][from[a]][c] * weight[2];
                }
            }
            sim.constants[0] = (const float *)at_gpu(reg(0x28940ul));
            sim.constant_count[0] = reg(0x28140ul) * 16ul;
            sim.sample = sample;
            if (!run_words(V9X_TS_SIM_PIXEL, 0x28840ul, gprs)) {
                return;
            }
            /* KILL_ENABLE, without which a killed pixel is written. */
            if (sim.killed == 0ul || FIELD(reg(0x2880cul), 6, 1) == 0ul) {
                write_pixel(y * V9X_EGP_PITCH + x, sim.colour);
            }
        }
    }
}

/* The probe's window and packets for one run, as its op list lays them
 * out. */
static int lay_out(v9x_u32 variant, v9x_u32 bpp16)
{
    struct v9x_eg_pm4 stream;
    v9x_u32 n;

    if (v9x_egp_prepare(variant) != 0ul) {
        return 0;
    }
    memset(window, 0, sizeof(window));
    load(V9X_EGP_VS, v9x_egp_vs, v9x_egp_vs_dwords);
    load(V9X_EGP_PS, v9x_egp_ps, v9x_egp_ps_dwords);
    load(V9X_EGP_TABLE, v9x_egp_table, V9X_TS_PS11_TABLE_DWORDS);
    load(V9X_EGP_VERTICES, v9x_egp_vertices,
         V9X_EGP_VERTEX_COUNT * V9X_EGP_VERTEX_FLOATS);
    load(V9X_EGP_TEXTURES, v9x_egp_texels,
         V9X_EGP_STAGES * V9X_EGP_TEXTURE_DWORDS);
    for (n = 0ul; n < V9X_EGP_READBACK_DWORDS; ++n) {
        window[V9X_EGP_TARGET / 4ul + n] = V9X_EGP_GUARD;
    }
    v9x_eg_pm4_begin(&stream, packets, STREAM_DWORDS);
    if (v9x_egp_stream(WINDOW_GPU, bpp16, &stream) != V9X_STATUS_OK ||
        stream.overflow != 0ul) {
        return 0;
    }
    wrong = 0;
    return read_packets(stream.count);
}

static void draw_and_judge(v9x_u32 variant, v9x_u32 bpp16,
                           struct v9x_egp_verdict *verdict)
{
    run_draw();
    v9x_egp_judge(variant, bpp16, window + V9X_EGP_TARGET / 4ul, verdict);
}

static void test_draws(void)
{
    struct v9x_egp_verdict verdict;
    v9x_u32 most_gprs = 0ul;
    v9x_u32 least_judged = 0xfffffffful;
    v9x_u32 variant;
    v9x_u32 bpp16;

    for (variant = 0ul; variant < V9X_EGP_VARIANTS; ++variant) {
        for (bpp16 = 0ul; bpp16 < 2ul; ++bpp16) {
            if (!lay_out(variant, bpp16)) {
                printf("FAIL eg_ps11_draw %s: not laid out\n",
                       v9x_egp_programs[variant].name);
                ++failures;
                continue;
            }
            draw_and_judge(variant, bpp16, &verdict);
            if (wrong != 0 || verdict.bad != 0ul ||
                verdict.outside_bad != 0ul || verdict.judged < 800ul) {
                printf("FAIL eg_ps11_draw %s %s: %s; judged %lu, bad %lu, "
                       "outside %lu, first %lu got %08lx want %08lx\n",
                       v9x_egp_programs[variant].name,
                       bpp16 != 0ul ? "565" : "8888",
                       wrong != 0 ? wrong : "ran",
                       (unsigned long)verdict.judged,
                       (unsigned long)verdict.bad,
                       (unsigned long)verdict.outside_bad,
                       (unsigned long)verdict.first_bad,
                       (unsigned long)verdict.first_bad_pixel,
                       (unsigned long)verdict.first_bad_expected);
                ++failures;
            }
            /* Kill must both kill and keep. */
            CHECK((verdict.killed != 0ul) == (variant == 2ul));
            CHECK(verdict.killed < verdict.judged);
            if (v9x_egp_list.gprs > most_gprs) {
                most_gprs = v9x_egp_list.gprs;
            }
            if (verdict.judged < least_judged) {
                least_judged = verdict.judged;
            }
        }
    }
    /* Step 3 must try the most registers a program was found to need. */
    CHECK(most_gprs == 21ul);
    printf("INFO eg_ps11_draw: %lu programs at two depths, at least %lu of "
           "1920 pixels judged, at most %lu registers\n",
           (unsigned long)V9X_EGP_VARIANTS, (unsigned long)least_judged,
           (unsigned long)most_gprs);
}

/* The judge sees each of the packets' parts go wrong. */
static void test_faults(void)
{
    struct v9x_egp_verdict verdict;
    v9x_u32 fault;

    for (fault = 0ul; fault < 6ul; ++fault) {
        CHECK(lay_out(fault == 5ul ? 2ul : 1ul, 0ul));
        switch (fault) {
        case 0ul:       /* red and blue exchanged */
            context[(0x28c70ul - CONTEXT_FIRST) >> 2] &= ~0x00018000ul;
            break;
        case 1ul:       /* the second coordinate set read as the first */
            context[(0x28648ul - CONTEXT_FIRST) >> 2] = reg(0x28644ul);
            break;
        case 2ul:       /* stage 2 given stage 1's texture */
            resource[2ul * 8ul + 2ul] = resource[8ul + 2ul];
            break;
        case 3ul:       /* a texture's own channel order */
            resource[3ul * 8ul + 4ul] = 0x06880000ul;
            break;
        case 4ul:       /* the constants a table along */
            ++context[(0x28940ul - CONTEXT_FIRST) >> 2];
            break;
        default:        /* kills not enabled */
            context[(0x2880cul - CONTEXT_FIRST) >> 2] = 0x210ul;
            break;
        }
        draw_and_judge(fault == 5ul ? 2ul : 1ul, 0ul, &verdict);
        if (wrong != 0 || verdict.bad == 0ul) {
            printf("FAIL eg_ps11_draw: fault %lu not seen (%s)\n",
                   (unsigned long)fault, wrong != 0 ? wrong : "judged good");
            ++failures;
        }
    }
}

/* What v9x_eg_3d_build_ps11 refuses, writing nothing. */
static void test_refusals(void)
{
    struct v9x_eg_3d_state state;
    struct v9x_eg_3d_ps11 good;
    struct v9x_eg_3d_ps11 ps11;
    struct v9x_eg_pm4 stream;
    v9x_u32 n;

    memset(&state, 0, sizeof(state));
    state.target_format = V9X_EG_COLOR_8_8_8_8;
    memset(&good, 0, sizeof(good));
    good.export_count = 6ul;
    good.input_count = 1ul;
    good.constants_bytes = 256ul;
    good.textures = 2ul;
    good.texture[1].width = 8ul;
    good.texture[1].height = 8ul;
    good.texture[1].pitch = 16ul;
    good.texture[1].format = V9X_EG_COLOR_8_8_8_8;
    good.texture[1].levels = 1ul;
    v9x_eg_pm4_begin(&stream, packets, STREAM_DWORDS);
    CHECK(v9x_eg_3d_build_ps11(&state, &good, &stream) == V9X_STATUS_OK);

    /* A channel left alone and the constant colour, both in the shader's
     * order, red first, where the state's is blue first. */
    for (n = 0ul; n < 8ul; ++n) {
        state.masked_channels = n;
        state.blend_constant = 1ul;
        state.blend_color[0] = 0x10ul;
        state.blend_color[1] = 0x11ul;
        state.blend_color[2] = 0x12ul;
        state.blend_color[3] = 0x13ul;
        v9x_eg_pm4_begin(&stream, packets, STREAM_DWORDS);
        CHECK(v9x_eg_3d_build_ps11(&state, &good, &stream) == V9X_STATUS_OK);
        CHECK(read_packets(stream.count));
        CHECK(context[0x105ul] == 0x12ul && context[0x106ul] == 0x11ul &&
              context[0x107ul] == 0x10ul && context[0x108ul] == 0x13ul);
        CHECK(n == 0ul ||
              context[0x8eul] == (((n & 1ul) != 0ul ? 0ul : 4ul) |
                                  ((n & 2ul) != 0ul ? 0ul : 2ul) |
                                  ((n & 4ul) != 0ul ? 0ul : 1ul)));
    }
    state.masked_channels = 0ul;
    state.blend_constant = 0ul;
    v9x_eg_pm4_begin(&stream, packets, STREAM_DWORDS);
    for (n = 0ul; n < 17ul; ++n) {
        ps11 = good;
        switch (n) {
        case 0ul: ps11.input_count = 0ul; break;
        case 1ul: ps11.input_count = V9X_EG_PS11_INPUTS_MAX + 1ul; break;
        case 2ul: ps11.input[0] = 6u; break;
        case 3ul: ps11.constants_gpu = 0x10ul; break;
        case 4ul: ps11.constants_bytes = 0ul; break;
        case 5ul: ps11.texture[1].pitch = 8ul; break;
        case 6ul: ps11.texture[1].gpu = 0x80ul; break;
        case 7ul: ps11.texture[1].format = 0x34ul; break;
        case 8ul: ps11.export_count = 0ul; break;
        case 9ul: ps11.export_count = 12ul; break;
        /* An input past the exports there are. */
        case 10ul: ps11.export_count = 4ul; ps11.input[0] = 4u; break;
        case 11ul: ps11.texture[1].levels = 0ul; break;
        /* An unsigned 8_8, and a signed 565. */
        case 12ul: ps11.texture[1].format = V9X_EG_COLOR_8_8; break;
        case 13ul:
            ps11.texture[1].format = V9X_EG_COLOR_5_6_5;
            ps11.texture[1].snorm = 1ul;
            break;
        /* A DXT texture's rows are whole tiles, 32 texels; none is
         * signed. */
        case 14ul: ps11.texture[1].format = V9X_EG_FORMAT_BC1; break;
        case 15ul:
            ps11.texture[1].format = V9X_EG_FORMAT_BC3;
            ps11.texture[1].pitch = 32ul;
            ps11.texture[1].snorm = 1ul;
            break;
        /* A chain's rows are 64 texels. */
        default: ps11.texture[1].levels = 2ul; break;
        }
        CHECK(v9x_eg_3d_build_ps11(&state, &ps11, &stream) ==
              V9X_STATUS_INVALID_ARGUMENT);
    }
    CHECK(stream.count == 0ul);

    /* A chain as v9x_eg_3d_build_state sends one (test_eg_3d.c): linear
     * aligned, level 1's address, the last level, the mip filter and
     * MAX_LOD. */
    ps11 = good;
    ps11.texture[1].width = 32ul;
    ps11.texture[1].height = 32ul;
    ps11.texture[1].pitch = 64ul;
    ps11.texture[1].levels = 6ul;
    ps11.texture[1].gpu = 0x10000ul;
    ps11.texture[1].mip_gpu = 0x12000ul;
    ps11.texture[1].mip_filter = V9X_EG_MIP_LINEAR;
    v9x_eg_pm4_begin(&stream, packets, STREAM_DWORDS);
    CHECK(v9x_eg_3d_build_ps11(&state, &ps11, &stream) == V9X_STATUS_OK);
    CHECK(read_packets(stream.count));
    CHECK(FIELD(resource[8ul + 1ul], 28, 4) == 1ul &&
          resource[8ul + 2ul] == 0x100ul && resource[8ul + 3ul] == 0x120ul &&
          resource[8ul + 5ul] == 5ul);
    CHECK(FIELD(sampler[3], 15, 2) == 2ul &&
          sampler[4] == ((5ul * 256ul) << 12));

    /* A volume: dimension 3D, its slices, linear aligned at one level
     * too; its bias; and a border colour of its own, written to sampler
     * 1's registers behind the pixels before. */
    ps11 = good;
    ps11.texture[1].width = 16ul;
    ps11.texture[1].height = 16ul;
    ps11.texture[1].pitch = 64ul;
    ps11.texture[1].depth = 8ul;
    ps11.texture[1].lod_bias = 0x3e80ul;
    ps11.texture[1].sampler_word0 = v9x_eg_3d_sampler(1ul, 1ul, 6ul, 6ul) |
                                    v9x_eg_3d_sampler_border(3ul);
    for (n = 0ul; n < 4ul; ++n) {
        ps11.texture[1].border[n] = 0x100ul + n;
    }
    ps11.position = 5ul;
    ps11.face = 6ul;
    v9x_eg_pm4_begin(&stream, packets, STREAM_DWORDS);
    CHECK(v9x_eg_3d_build_ps11(&state, &ps11, &stream) == V9X_STATUS_OK);
    CHECK(read_packets(stream.count));
    CHECK(FIELD(resource[8ul], 0, 3) == 2ul &&
          FIELD(resource[8ul + 1ul], 0, 14) == 15ul &&
          FIELD(resource[8ul + 1ul], 14, 13) == 7ul &&
          FIELD(resource[8ul + 1ul], 28, 4) == 1ul &&
          resource[8ul + 5ul] == 0ul && sampler[5] == 0x3e80ul);
    {
        v9x_u32 border = 0ul;
        v9x_u32 loaded = 0ul;

        for (n = 0ul; n + 8ul < stream.count; ++n) {
            if (packets[n] == 0xc0004600ul && packets[n + 1ul] == 0x410ul &&
                packets[n + 2ul] == 0xc0056800ul &&
                packets[n + 3ul] == (0xa400ul - 0x8000ul) / 4ul &&
                packets[n + 4ul] == 1ul && packets[n + 5ul] == 0x100ul &&
                packets[n + 8ul] == 0x103ul) {
                ++border;
            }
            /* POSITION_ENA and register 4; FRONT_FACE_ENA and 5. */
            if (packets[n] == 0xc0016900ul &&
                ((packets[n + 1ul] == 0x1b3ul &&
                  FIELD(packets[n + 2ul], 8, 7) == (1ul | (4ul << 2))) ||
                 (packets[n + 1ul] == 0x1b4ul &&
                  packets[n + 2ul] == 0x5100ul) ||
                 (packets[n + 1ul] == 0x1b6ul &&
                  packets[n + 2ul] == 1ul))) {
                ++loaded;
            }
        }
        CHECK(border == 1ul && loaded == 3ul);
    }
    ps11.texture[1].cube = 1ul;
    CHECK(v9x_eg_3d_build_ps11(&state, &ps11, &stream) ==
          V9X_STATUS_INVALID_ARGUMENT);
    ps11.texture[1].cube = 0ul;
    ps11.position = 33ul;
    CHECK(v9x_eg_3d_build_ps11(&state, &ps11, &stream) ==
          V9X_STATUS_INVALID_ARGUMENT);

    /* L16: its one channel in red, green and blue, alpha 1. */
    ps11 = good;
    ps11.texture[1].format = V9X_EG_FORMAT_16;
    ps11.texture[1].pitch = 32ul;           /* 64-byte rows */
    v9x_eg_pm4_begin(&stream, packets, STREAM_DWORDS);
    CHECK(v9x_eg_3d_build_ps11(&state, &ps11, &stream) == V9X_STATUS_OK);
    CHECK(read_packets(stream.count));
    CHECK(resource[8ul + 4ul] == 0x0a000000ul &&
          FIELD(resource[8ul + 7ul], 0, 6) == 5ul);

    /* Signed: all four FORMAT_COMPs, red from the low byte, and an 8_8's
     * blue 0 and alpha 1. */
    ps11 = good;
    ps11.texture[1].snorm = 1ul;
    v9x_eg_pm4_begin(&stream, packets, STREAM_DWORDS);
    CHECK(v9x_eg_3d_build_ps11(&state, &ps11, &stream) == V9X_STATUS_OK);
    CHECK(read_packets(stream.count));
    CHECK(resource[8ul + 4ul] == 0x06880055ul);
    ps11.texture[1].format = V9X_EG_COLOR_8_8;
    ps11.texture[1].pitch = 32ul;           /* 64-byte rows */
    v9x_eg_pm4_begin(&stream, packets, STREAM_DWORDS);
    CHECK(v9x_eg_3d_build_ps11(&state, &ps11, &stream) == V9X_STATUS_OK);
    CHECK(read_packets(stream.count));
    CHECK(resource[8ul + 4ul] == 0x0b080055ul &&
          FIELD(resource[8ul + 7ul], 0, 6) == V9X_EG_COLOR_8_8);

    /* DXT: 1D tiled at one level, in a chain and as a cube, red already
     * in x. */
    ps11 = good;
    ps11.texture[1].format = V9X_EG_FORMAT_BC1;
    ps11.texture[1].pitch = 32ul;
    ps11.texture[1].gpu = 0x10000ul;
    for (n = 0ul; n < 3ul; ++n) {
        ps11.texture[1].levels = n == 0ul ? 1ul : 4ul;
        ps11.texture[1].mip_gpu = n == 0ul ? 0ul : 0x10200ul;
        ps11.texture[1].cube = n == 2ul ? 1ul : 0ul;
        v9x_eg_pm4_begin(&stream, packets, STREAM_DWORDS);
        CHECK(v9x_eg_3d_build_ps11(&state, &ps11, &stream) ==
              V9X_STATUS_OK);
        CHECK(read_packets(stream.count));
        CHECK(FIELD(resource[8ul], 0, 3) == (n == 2ul ? 3ul : 1ul) &&
              FIELD(resource[8ul], 6, 12) == 3ul &&
              FIELD(resource[8ul + 1ul], 28, 4) == 2ul &&
              resource[8ul + 3ul] == (n == 0ul ? 0x100ul : 0x102ul) &&
              resource[8ul + 4ul] == 0x06880000ul &&
              FIELD(resource[8ul + 7ul], 0, 6) == 0x31ul);
    }

    /* A cube: DIM 3, linear aligned whether or not it has levels, one
     * cube deep, array slices 0 to 5. */
    ps11 = good;
    ps11.texture[1].cube = 1ul;
    ps11.texture[1].pitch = 64ul;
    ps11.texture[1].gpu = 0x10000ul;
    v9x_eg_pm4_begin(&stream, packets, STREAM_DWORDS);
    CHECK(v9x_eg_3d_build_ps11(&state, &ps11, &stream) == V9X_STATUS_OK);
    CHECK(read_packets(stream.count));
    CHECK(FIELD(resource[8ul], 0, 3) == 3ul &&
          FIELD(resource[8ul], 6, 12) == 7ul &&
          FIELD(resource[8ul + 1ul], 28, 4) == 1ul &&
          FIELD(resource[8ul + 1ul], 14, 13) == 0ul &&
          resource[8ul + 5ul] == (5ul << 17));
    ps11.texture[1].levels = 4ul;
    ps11.texture[1].mip_gpu = 0x14000ul;
    v9x_eg_pm4_begin(&stream, packets, STREAM_DWORDS);
    CHECK(v9x_eg_3d_build_ps11(&state, &ps11, &stream) == V9X_STATUS_OK);
    CHECK(read_packets(stream.count));
    CHECK(resource[8ul + 3ul] == 0x140ul &&
          resource[8ul + 5ul] == ((5ul << 17) | 3ul));
    /* Not square, and rows that are not a chain's: refused. */
    v9x_eg_pm4_begin(&stream, packets, STREAM_DWORDS);
    ps11.texture[1].height = 4ul;
    CHECK(v9x_eg_3d_build_ps11(&state, &ps11, &stream) ==
          V9X_STATUS_INVALID_ARGUMENT);
    ps11.texture[1].height = 8ul;
    ps11.texture[1].levels = 1ul;
    ps11.texture[1].pitch = 16ul;
    CHECK(v9x_eg_3d_build_ps11(&state, &ps11, &stream) ==
          V9X_STATUS_INVALID_ARGUMENT);
    CHECK(stream.count == 0ul);
}

unsigned int v9x_run_eg_ps11_draw_tests(void)
{
    failures = 0u;
    test_draws();
    test_faults();
    test_refusals();
    return failures;
}
