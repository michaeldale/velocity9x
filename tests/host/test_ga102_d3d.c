#include <stdio.h>
#include <string.h>

#include "velocity9x/ga102_d3d.h"
#include "velocity9x/ga102_shader.h"
#include "ga102_sh_sim.h"

/*
 * The GA102 Direct3D builders (src\chipsets\nvidia\ga102\ga102_d3d.c). The
 * shaders are run here, instruction by instruction, on known inputs; the
 * tables and methods are held against the class headers' numbers.
 */

static unsigned int failures = 0u;
#define CHECK(e) do { if (!(e)) { \
    printf("FAIL %s:%u: %s\n", __FILE__, (unsigned int)__LINE__, #e); \
    ++failures; } } while (0)

union cell {
    float f;
    v9x_u32 u;
};

/* ---- A reader of the encoder's instructions, values only. ---- */

struct machine {
    union cell reg[256];
    int pred[8];
    float in[256];           /* by byte address / 4 */
    float out[256];
    float texel[2][4];
    float seen_uv[2][2];
    v9x_u32 handles;         /* bits: texture fetches made */
    v9x_u32 constant[16];
    int killed;
};

static v9x_u32 bits(const v9x_u32 *w, unsigned int at, unsigned int count)
{
    v9x_u32 value = w[at >> 5] >> (at & 31u);

    if ((at & 31u) + count > 32u) {
        value |= w[(at >> 5) + 1u] << (32u - (at & 31u));
    }
    return count == 32u ? value : value & ((1ul << count) - 1ul);
}

static float signs(float value, v9x_u32 negate, v9x_u32 absolute)
{
    if (absolute && value < 0.0f) {
        value = -value;
    }
    return negate ? -value : value;
}

static float reg_value(const struct machine *m, v9x_u32 reg)
{
    return reg == 255ul ? 0.0f : m->reg[reg].f;
}

/* The field at 32: a register, 32 bits or a constant, by the form. */
static float middle(const struct machine *m, const v9x_u32 *w)
{
    v9x_u32 form = bits(w, 9u, 3u);
    union cell value;

    if (form == 1ul) {
        value.f = reg_value(m, bits(w, 32u, 8u));
    } else if (form == 2ul || form == 4ul) {
        value.u = bits(w, 32u, 32u);
        return value.f;
    } else {
        CHECK(bits(w, 54u, 5u) == 0ul);
        CHECK(bits(w, 38u, 16u) < sizeof m->constant);
        value.u = m->constant[(bits(w, 38u, 16u) / 4ul) & 15ul];
    }
    return signs(value.f, bits(w, 63u, 1u), bits(w, 62u, 1u));
}

static void put(struct machine *m, const v9x_u32 *w, float value,
                int saturate)
{
    if (saturate && bits(w, 77u, 1u) != 0ul) {
        value = value < 0.0f ? 0.0f : value > 1.0f ? 1.0f : value;
    }
    if (bits(w, 16u, 8u) != 255ul) {
        m->reg[bits(w, 16u, 8u)].f = value;
    }
}

static void run(struct machine *m, const v9x_u32 *code, v9x_u32 count)
{
    const v9x_u32 *w;
    v9x_u32 at;
    v9x_u32 n;
    v9x_u32 which;
    float a;
    float b;
    float c;

    for (at = 0ul; at + 4ul <= count; at += 4ul) {
        w = code + at;
        n = bits(w, 12u, 3u);
        if (n != 7ul && !m->pred[n]) {
            continue;
        }
        a = signs(reg_value(m, bits(w, 24u, 8u)), bits(w, 72u, 1u),
                  bits(w, 73u, 1u));
        switch (bits(w, 0u, 9u)) {
        case 0x002ul:
            put(m, w, middle(m, w), 0);
            break;
        case 0x009ul:
            b = middle(m, w);
            put(m, w, (a < b) == (bits(w, 90u, 1u) == 0ul) ? a : b, 0);
            break;
        case 0x00bul:
            CHECK(bits(w, 76u, 4u) == V9X_GA102_SH_CC_LE);
            m->pred[bits(w, 81u, 3u)] = a <= middle(m, w);
            break;
        case 0x020ul:
            put(m, w, a * middle(m, w), 1);
            break;
        case 0x021ul:
            put(m, w, a + middle(m, w), 1);
            break;
        case 0x023ul:
            c = signs(reg_value(m, bits(w, 64u, 8u)), bits(w, 75u, 1u),
                      bits(w, 74u, 1u));
            b = middle(m, w);
            n = bits(w, 9u, 3u);
            put(m, w, n == 2ul || n == 3ul ? a * c + b : a * b + c, 1);
            break;
        case 0x108ul:
            CHECK(bits(w, 74u, 4u) == V9X_GA102_SH_MUFU_RCP);
            put(m, w, 1.0f / middle(m, w), 0);
            break;
        case 0x121ul:
            for (n = 0ul; n <= bits(w, 74u, 2u); ++n) {
                m->reg[bits(w, 16u, 8u) + n].f =
                    m->in[bits(w, 40u, 10u) / 4ul + n];
            }
            break;
        case 0x122ul:
            for (n = 0ul; n <= bits(w, 74u, 2u); ++n) {
                m->out[bits(w, 40u, 10u) / 4ul + n] =
                    m->reg[bits(w, 32u, 8u) + n].f;
            }
            break;
        case 0x126ul:
            put(m, w, m->in[bits(w, 64u, 8u)], 0);
            break;
        case 0x160ul:
            which = bits(w, 40u, 14u);
            CHECK(which < 2ul && bits(w, 72u, 4u) == 0xful);
            which &= 1ul;
            m->handles |= 1ul << which;
            m->seen_uv[which][0] = m->reg[bits(w, 24u, 8u)].f;
            m->seen_uv[which][1] = m->reg[bits(w, 24u, 8u) + 1ul].f;
            m->reg[bits(w, 16u, 8u)].f = m->texel[which][0];
            m->reg[bits(w, 16u, 8u) + 1ul].f = m->texel[which][1];
            m->reg[bits(w, 64u, 8u)].f = m->texel[which][2];
            m->reg[bits(w, 64u, 8u) + 1ul].f = m->texel[which][3];
            break;
        case 0x15bul:
            m->killed = 1;
            break;
        case 0x14dul:
            return;
        default:
            CHECK(!"an instruction the reader knows");
            return;
        }
    }
    CHECK(!"an exit");
}

static int near_to(float a, float b)
{
    float difference = a - b;

    return difference < 0.0005f && difference > -0.0005f;
}

static v9x_u32 float_bits(float value)
{
    union cell convert;

    convert.f = value;
    return convert.u;
}

/* ---- The vertex program. ---- */

static v9x_u32 words[V9X_GA102_D3D_PROGRAM_WORDS];

static void test_vertex(void)
{
    static struct machine m;
    struct v9x_ga102_program program;
    v9x_u32 two;
    v9x_u32 index;

    for (two = 0ul; two < 2ul; ++two) {
        CHECK(v9x_ga102_d3d_vertex_program(words, V9X_GA102_D3D_PROGRAM_WORDS,
                                           two, &program) == V9X_STATUS_OK);
        CHECK(ga102_sh_hazard(words + 32, program.words - 32ul) == 0ul);
        CHECK(program.registers == 19ul);
        /* Attributes 0 to 2 whole, then pairs: 16 a word from bit 0 of
         * the word at 80h; outputs position, two colours, the pairs. */
        CHECK(words[6] == (two ? 0x00033ffful : 0x00003ffful));
        CHECK(words[13] == 0x00fff000ul + (two ? 0x0f000000ul :
                                                 0x03000000ul));

        memset(&m, 0, sizeof m);
        for (index = 0ul; index < 20ul; ++index) {
            m.in[0x80 / 4 + index] = 0.03125f * (float)(long)index;
        }
        m.in[0x80 / 4] = 160.0f;
        m.in[0x80 / 4 + 1] = 359.5f;
        m.in[0x80 / 4 + 2] = 0.25f;
        m.in[0x80 / 4 + 3] = 0.5f;
        v9x_ga102_d3d_vertex_constants(m.constant, 640ul, 480ul, 0.5f);
        run(&m, words + 32, program.words - 32ul);
        /* After the chip's division, 640 by 480 pixels from -1 to 1. */
        CHECK(near_to(m.out[0x70 / 4] / m.out[0x7c / 4],
                      160.5f / 320.0f - 1.0f));
        CHECK(near_to(m.out[0x74 / 4] / m.out[0x7c / 4], 0.5f));
        CHECK(near_to(m.out[0x78 / 4] / m.out[0x7c / 4], 0.25f));
        CHECK(m.out[0x7c / 4] == 2.0f);
        for (index = 0ul; index < 8ul; ++index) {
            CHECK(m.out[0x80 / 4 + index] == m.in[0x90 / 4 + index]);
        }
        CHECK(m.out[0xa0 / 4] == m.in[0xb0 / 4] &&
              m.out[0xa4 / 4] == m.in[0xb4 / 4]);
        CHECK(!two || (m.out[0xa8 / 4] == m.in[0xc0 / 4] &&
                       m.out[0xac / 4] == m.in[0xc4 / 4]));
    }
    CHECK(v9x_ga102_d3d_vertex_program(words, 40ul, 0ul, &program) ==
          V9X_STATUS_INSUFFICIENT_MEMORY);
}

/* The shader draw's: position as above, then six whole vectors. */
static void test_vertex_wide(void)
{
    static struct machine m;
    struct v9x_ga102_program program;
    v9x_u32 index;

    /* DirectX 9's: 48 inputs; position and 44 outputs. */
    CHECK(v9x_ga102_d3d_vertex_program_wide(
              words, V9X_GA102_D3D_PROGRAM_WORDS, V9X_GA102_D3D_WIDE9_VECTORS,
              &program) == V9X_STATUS_OK);
    CHECK(ga102_sh_hazard(words + 32, program.words - 32ul) == 0ul);
    CHECK(words[6] == 0xfffffffful && words[7] == 0x0000fffful &&
          words[8] == 0ul);
    CHECK(words[13] == 0xfffff000ul && words[14] == 0x0ffffffful);
    memset(&m, 0, sizeof m);
    for (index = 0ul; index < 48ul; ++index) {
        m.in[0x80 / 4 + index] = 0.03125f * (float)(long)(index + 1ul);
    }
    m.in[0x80 / 4 + 3] = 0.5f;
    v9x_ga102_d3d_vertex_constants(m.constant, 640ul, 480ul, 0.5f);
    run(&m, words + 32, program.words - 32ul);
    CHECK(m.out[0x7c / 4] == 2.0f);
    for (index = 0ul; index < 44ul; ++index) {
        CHECK(m.out[0x80 / 4 + index] == m.in[0x90 / 4 + index]);
    }
    CHECK(v9x_ga102_d3d_vertex_program_wide(
              words, V9X_GA102_D3D_PROGRAM_WORDS, 13ul, &program) ==
          V9X_STATUS_INVALID_ARGUMENT);

    CHECK(v9x_ga102_d3d_vertex_program_wide(
              words, V9X_GA102_D3D_PROGRAM_WORDS, V9X_GA102_D3D_WIDE_VECTORS,
              &program) == V9X_STATUS_OK);
    CHECK(ga102_sh_hazard(words + 32, program.words - 32ul) == 0ul);
    /* 28 inputs from the word at 80h; position and 24 outputs. */
    CHECK(words[6] == 0x0ffffffful && words[7] == 0ul);
    CHECK(words[13] == 0xfffff000ul && words[14] == 0x000000fful);

    memset(&m, 0, sizeof m);
    for (index = 0ul; index < 28ul; ++index) {
        m.in[0x80 / 4 + index] = 0.03125f * (float)(long)index;
    }
    m.in[0x80 / 4] = 160.0f;
    m.in[0x80 / 4 + 1] = 359.5f;
    m.in[0x80 / 4 + 2] = 0.25f;
    m.in[0x80 / 4 + 3] = 0.5f;
    v9x_ga102_d3d_vertex_constants(m.constant, 640ul, 480ul, 0.5f);
    run(&m, words + 32, program.words - 32ul);
    CHECK(near_to(m.out[0x70 / 4] / m.out[0x7c / 4], 160.5f / 320.0f - 1.0f));
    CHECK(near_to(m.out[0x74 / 4] / m.out[0x7c / 4], 0.5f));
    CHECK(near_to(m.out[0x78 / 4] / m.out[0x7c / 4], 0.25f));
    CHECK(m.out[0x7c / 4] == 2.0f);
    for (index = 0ul; index < 24ul; ++index) {
        CHECK(m.out[0x80 / 4 + index] == m.in[0x90 / 4 + index]);
    }
    CHECK(v9x_ga102_d3d_vertex_program_wide(
              words, 40ul, V9X_GA102_D3D_WIDE_VECTORS, &program) ==
          V9X_STATUS_INSUFFICIENT_MEMORY);
}

/* Where programs are kept: each on the chip's alignment, none over
 * another, and full before the end. */
static void test_store(void)
{
    struct v9x_ga102_d3d_store store;
    v9x_u32 offset;
    v9x_u32 end = 0ul;
    v9x_u32 taken = 0ul;

    v9x_ga102_d3d_store_reset(&store, 0x10000ul);
    while (v9x_ga102_d3d_store_take(&store, 852ul, &offset)) {
        CHECK((offset & 0x7ful) == 0ul && offset >= end);
        end = offset + 852ul * 4ul;
        ++taken;
        if (taken > 100ul) {
            break;
        }
    }
    /* 3456 bytes each, and a page the chip may read ahead into. */
    CHECK(taken == (0x10000ul - 0x1000ul) / 3456ul);
    CHECK(end <= 0x10000ul - 0x1000ul);
    CHECK(!v9x_ga102_d3d_store_take(&store, 0x4000ul, &offset));
    CHECK(!v9x_ga102_d3d_store_take(&store, 0ul, &offset));
    v9x_ga102_d3d_store_reset(&store, 0x10000ul);
    CHECK(v9x_ga102_d3d_store_take(&store, 1ul, &offset) && offset == 0ul);
    CHECK(v9x_ga102_d3d_store_take(&store, 1ul, &offset) && offset == 128ul);
}

/* ---- The pixel programs: every combine against Direct3D's arithmetic. ---- */

static const float diffuse[4] = { 0.75f, 0.5f, 0.25f, 0.625f };
static const float specular[4] = { 0.5f, 0.125f, 0.0625f, 0.25f };
static const float texels[2][4] = {
    { 0.5f, 1.0f, 0.125f, 0.5f }, { 0.25f, 0.875f, 0.75f, 0.375f }
};
static const float fog[3] = { 0.125f, 0.25f, 1.0f };

static float at_most_one(float value)
{
    return value > 1.0f ? 1.0f : value;
}

static void expect(const struct v9x_ga102_d3d_combine *c, float *rgba)
{
    v9x_u32 unit;
    v9x_u32 index;

    memcpy(rgba, diffuse, sizeof diffuse);
    for (unit = 0ul; unit < c->units; ++unit) {
        const float *t = texels[unit];

        for (index = 0ul; index < 3ul; ++index) {
            switch (c->color[unit]) {
            case V9X_GA102_D3D_COLOR_REPLACE:
                rgba[index] = t[index];
                break;
            case V9X_GA102_D3D_COLOR_MODULATE:
                rgba[index] *= t[index];
                break;
            case V9X_GA102_D3D_COLOR_DECAL:
                rgba[index] = t[index] * t[3] + rgba[index] * (1.0f - t[3]);
                break;
            case V9X_GA102_D3D_COLOR_MODULATE2X:
                rgba[index] = at_most_one(2.0f * rgba[index] * t[index]);
                break;
            case V9X_GA102_D3D_COLOR_INPUT:
                break;
            default:
                rgba[index] = at_most_one(rgba[index] + t[index]);
                break;
            }
        }
        if (c->alpha[unit] == V9X_GA102_D3D_ALPHA_REPLACE) {
            rgba[3] = t[3];
        } else if (c->alpha[unit] == V9X_GA102_D3D_ALPHA_MODULATE) {
            rgba[3] *= t[3];
        }
    }
    for (index = 0ul; index < 3ul; ++index) {
        if (c->specular != 0ul) {
            rgba[index] = at_most_one(rgba[index] + specular[index]);
        }
        if (c->fog != 0ul) {
            rgba[index] = rgba[index] * specular[3] +
                          fog[index] * (1.0f - specular[3]);
        }
    }
}

static void pixel_inputs(struct machine *m, v9x_u32 flat)
{
    static const float uv[4] = { 0.25f, 0.75f, 0.375f, 0.875f };
    const float rhw = 0.25f;
    v9x_u32 index;

    memset(m, 0, sizeof *m);
    /* The interpolator's: each over w, and 1 over w itself. */
    m->in[0x7c / 4] = rhw;
    for (index = 0ul; index < 4ul; ++index) {
        /* A flat triangle's come as they are, but for the fog factor. */
        m->in[0x80 / 4 + index] = diffuse[index] * (flat != 0ul ? 1.0f : rhw);
        m->in[0x90 / 4 + index] =
            specular[index] * (flat != 0ul && index < 3ul ? 1.0f : rhw);
        m->in[0xa0 / 4 + index] = uv[index] * rhw;
    }
    memcpy(m->texel, texels, sizeof texels);
    for (index = 0ul; index < 3ul; ++index) {
        m->constant[V9X_GA102_D3D_PC_FOG + index] = float_bits(fog[index]);
        m->constant[V9X_GA102_D3D_PC_KEY + index] =
            float_bits(texels[0][index]);
    }
    m->constant[V9X_GA102_D3D_PC_KEY + 3ul] = float_bits(1.0f / 126.0f);
}

/* Combine number n of all of them; 0 past the last. */
static int nth(v9x_u32 n, struct v9x_ga102_d3d_combine *c)
{
    v9x_u32 unit;

    memset(c, 0, sizeof *c);
    c->specular = n & 1ul;
    c->fog = (n >> 1) & 1ul;
    n >>= 2;
    if (n == 0ul) {
        return 1;
    }
    n -= 1ul;
    c->units = 1ul;
    if (n >= 36ul) {
        n -= 36ul;
        c->units = 2ul;
    }
    c->key = n & 1ul;
    n >>= 1;
    for (unit = 0ul; unit < c->units; ++unit) {
        c->color[unit] = n % 6ul;
        n /= 6ul;
        c->alpha[unit] = n % 3ul;
        n /= 3ul;
    }
    return n == 0ul;
}

static void test_pixel(void)
{
    static struct machine m;
    static v9x_u32 keys[8192];
    struct v9x_ga102_d3d_combine c;
    struct v9x_ga102_program program;
    float rgba[4];
    v9x_u32 count;
    v9x_u32 index;
    v9x_u32 key;

    /* Each as it is, then flat. */
    for (count = 0ul; nth(count / 2ul, &c); ++count) {
        c.flat = count & 1ul;
        CHECK(v9x_ga102_d3d_pixel_program(words, V9X_GA102_D3D_PROGRAM_WORDS,
                                          &c, &program) == V9X_STATUS_OK);
        CHECK(ga102_sh_hazard(words + 32, program.words - 32ul) == 0ul);
        CHECK(((words[0] >> 15) & 1ul) == (c.units != 0ul ? c.key : 0ul));
        /* Each word the header says is read, two bits a word from 80h:
         * diffuse, specular, coordinates. */
        CHECK(words[6] == ((c.flat ? 0x55ul : 0xaaul) |
                           (c.specular | c.fog ? c.flat ? 0x9500ul : 0xaa00ul
                                               : 0ul) |
                           (c.units > 0ul ? 0x000a0000ul : 0ul) |
                           (c.units > 1ul ? 0x00a00000ul : 0ul)));

        pixel_inputs(&m, c.flat);
        run(&m, words + 32, program.words - 32ul);
        CHECK(m.killed == (int)(c.units != 0ul ? c.key : 0ul));
        CHECK(m.handles == (1ul << c.units) - 1ul);
        CHECK(c.units < 1ul || (near_to(m.seen_uv[0][0], 0.25f) &&
                                near_to(m.seen_uv[0][1], 0.75f)));
        CHECK(c.units < 2ul || (near_to(m.seen_uv[1][0], 0.375f) &&
                                near_to(m.seen_uv[1][1], 0.875f)));
        expect(&c, rgba);
        for (index = 0ul; index < 4ul; ++index) {
            CHECK(near_to(m.reg[index].f, rgba[index]));
        }
        if (c.key != 0ul) {
            /* One step of green away is kept. */
            pixel_inputs(&m, c.flat);
            m.constant[V9X_GA102_D3D_PC_KEY + 1ul] =
                float_bits(62.0f / 63.0f);
            run(&m, words + 32, program.words - 32ul);
            CHECK(!m.killed);
        }
        key = v9x_ga102_d3d_combine_key(&c);
        CHECK(key < 0x10000ul);
        for (index = 0ul; index < count && index < 8192ul; ++index) {
            CHECK(keys[index] != key);
        }
        if (count < 8192ul) {
            keys[count] = key;
        }
        if (failures > 20u) {
            return;
        }
    }
    CHECK(count == 8ul * (1ul + 36ul + 648ul));
    c.units = 3ul;
    CHECK(v9x_ga102_d3d_pixel_program(words, V9X_GA102_D3D_PROGRAM_WORDS, &c,
                                      &program) ==
          V9X_STATUS_INVALID_ARGUMENT);
}

/* ---- Layout and tables. ---- */

static void test_layout(void)
{
    v9x_u32 offsets[V9X_GA102_D3D_LEVELS_MAX];
    v9x_u32 blocks[V9X_GA102_D3D_LEVELS_MAX];
    v9x_u32 pitch;
    v9x_u32 block;
    v9x_u32 total;

    v9x_ga102_d3d_tiled(640ul, 480ul, 2ul, &pitch, &block, &total);
    CHECK(pitch == 1280ul && block == 4ul && total == 1280ul * 512ul);
    v9x_ga102_d3d_tiled(100ul, 129ul, 4ul, &pitch, &block, &total);
    CHECK(pitch == 448ul && block == 4ul && total == 448ul * 256ul);
    /* A short one in a block that fits it, as the card reads it whatever it
     * is told (V9XD32's T4 on M-Y594FB, 64 by 64, 2026-12-28). */
    v9x_ga102_d3d_tiled(64ul, 64ul, 4ul, &pitch, &block, &total);
    CHECK(pitch == 256ul && block == 3ul && total == 256ul * 64ul);

    /* 256 by 256, 32-bit: blocks of 128 lines, then smaller as the level
     * is: 128, 64, 32, 16, 8, 8, 8, 8. */
    CHECK(v9x_ga102_d3d_chain(256ul, 256ul, 9ul, 4ul, 1ul, offsets, blocks,
                              &total));
    CHECK(blocks[0] == 4ul && blocks[1] == 4ul && blocks[2] == 3ul &&
          blocks[3] == 2ul && blocks[4] == 1ul && blocks[5] == 0ul &&
          blocks[8] == 0ul);
    CHECK(offsets[1] == 0x40000ul && offsets[2] == 0x50000ul &&
          offsets[3] == 0x54000ul && offsets[4] == 0x55000ul &&
          offsets[5] == 0x55400ul && offsets[6] == 0x55600ul &&
          offsets[8] == 0x55a00ul);
    CHECK(total == 0x56000ul);

    /* DXT1, 64 by 32: 16 by 8 cells of 8 bytes, one tile tall. */
    CHECK(v9x_ga102_d3d_chain(64ul, 32ul, 7ul, 8ul, 4ul, offsets, blocks,
                              &total));
    CHECK(blocks[0] == 0ul && offsets[1] == 0x400ul &&
          offsets[2] == 0x600ul && offsets[6] == 0xe00ul &&
          total == 0x1000ul);

    CHECK(!v9x_ga102_d3d_chain(64ul, 32ul, 8ul, 4ul, 1ul, offsets, blocks,
                               &total));
    CHECK(!v9x_ga102_d3d_chain(0ul, 32ul, 1ul, 4ul, 1ul, offsets, blocks,
                               &total));
}

/* A cube's faces: each a chain, one after another at the step the sampler
 * works out, level 0's block and no more. */
static void test_cube(void)
{
    v9x_u32 offsets[V9X_GA102_D3D_LEVELS_MAX];
    v9x_u32 blocks[V9X_GA102_D3D_LEVELS_MAX];
    v9x_u32 total;
    v9x_u32 step;

    CHECK(v9x_ga102_d3d_cube(64ul, 7ul, 4ul, 1ul, offsets, blocks, &step));
    CHECK(step == 24576ul && offsets[1] == 16384ul && offsets[2] == 20480ul &&
          blocks[0] == 3ul && blocks[1] == 2ul);
    /* A small one is not rounded up to a texture's page. */
    CHECK(v9x_ga102_d3d_cube(16ul, 5ul, 4ul, 1ul, offsets, blocks, &step));
    CHECK(step == 3072ul && offsets[1] == 1024ul);
    CHECK(v9x_ga102_d3d_chain(16ul, 16ul, 5ul, 4ul, 1ul, offsets, blocks,
                              &total) && total == 4096ul);
    /* One level, and DXT: 16 bytes a block of 4 by 4. */
    CHECK(v9x_ga102_d3d_cube(128ul, 1ul, 2ul, 1ul, offsets, blocks, &step) &&
          step == 32768ul);
    CHECK(v9x_ga102_d3d_cube(256ul, 1ul, 16ul, 4ul, offsets, blocks, &step) &&
          step == 65536ul && blocks[0] == 3ul);
    CHECK(!v9x_ga102_d3d_cube(0ul, 1ul, 4ul, 1ul, offsets, blocks, &step));
}

/* A volume: each slice a surface of 8-line blocks, end to end. */
static void test_volume(void)
{
    v9x_u32 offsets[V9X_GA102_D3D_LEVELS_MAX];
    v9x_u32 slices[V9X_GA102_D3D_LEVELS_MAX];
    v9x_u32 total;

    CHECK(v9x_ga102_d3d_volume(32ul, 20ul, 5ul, 6ul, 4ul, offsets, slices,
                               &total));
    /* 128 by 24, five; 64 by 16, two; then 64 by 8, one each. */
    CHECK(slices[0] == 3072ul && offsets[1] == 15360ul &&
          slices[1] == 1024ul && offsets[2] == 17408ul &&
          slices[2] == 512ul && offsets[3] == 17920ul &&
          offsets[5] == 18944ul && total == 20480ul);
    /* The depth may be the longest side. */
    CHECK(v9x_ga102_d3d_volume(4ul, 4ul, 16ul, 5ul, 2ul, offsets, slices,
                               &total));
    CHECK(!v9x_ga102_d3d_volume(4ul, 4ul, 16ul, 6ul, 2ul, offsets, slices,
                                &total));
    CHECK(!v9x_ga102_d3d_volume(4ul, 4ul, 0ul, 1ul, 2ul, offsets, slices,
                                &total));
}

static void test_tables(void)
{
    static const v9x_u32 linear[8] = {
        0x54e24908ul, 0x04010000ul, 0x00400000ul, 0x0007000cul,
        0xe380003ful, 0x8000001ful, 0x03000000ul, 0ul
    };
    /* R16F to A32B32G32R32F: clc797tex.h's sizes, all four types 7, and
     * one for a channel the format has not. */
    static const v9x_u32 floats[6] = {
        0x7fd7ff9bul, 0x7ed7ff8cul, 0x58d7ff83ul,
        0x7fd7ff8ful, 0x7ed7ff84ul, 0x58d7ff81ul
    };
    static const v9x_u32 float_bytes[6] = {
        2ul, 4ul, 8ul, 4ul, 8ul, 16ul
    };
    v9x_u32 index;
    struct v9x_ga102_d3d_texture texture;
    struct v9x_ga102_d3d_sampler sampler;
    v9x_u32 header[8];

    memset(&texture, 0, sizeof texture);
    texture.format = V9X_GA102_D3D_TEX_A8R8G8B8;
    texture.address = 0x04010000ul;
    texture.pitch = 384ul;
    texture.width = 64ul;
    texture.height = 32ul;
    CHECK(v9x_ga102_d3d_header(header, &texture));
    /* What the card read in Step 3, at another address. */
    CHECK(memcmp(header, linear, sizeof header) == 0);
    /* sRGB: bit 150, and nothing else. */
    texture.srgb = 1ul;
    CHECK(v9x_ga102_d3d_header(header, &texture));
    for (index = 0ul; index < 8ul; ++index) {
        CHECK(header[index] ==
              (linear[index] ^ (index == 4ul ? 0x00400000ul : 0ul)));
    }
    texture.srgb = 0ul;
    texture.format = V9X_GA102_D3D_TEX_R5G6B5;
    CHECK(v9x_ga102_d3d_header(header, &texture) &&
          header[0] == 0x74e24915ul);
    texture.format = V9X_GA102_D3D_TEX_X8R8G8B8;
    CHECK(v9x_ga102_d3d_header(header, &texture) &&
          header[0] == 0x74e24908ul);
    texture.format = V9X_GA102_D3D_TEX_A1R5G5B5;
    CHECK(v9x_ga102_d3d_header(header, &texture) &&
          header[0] == 0x54e24914ul);
    texture.format = V9X_GA102_D3D_TEX_A4R4G4B4;
    CHECK(v9x_ga102_d3d_header(header, &texture) &&
          header[0] == 0x54e24912ul);
    /* The signed ones: all four types 1 for 2; U and V then 0 and 1. */
    texture.format = V9X_GA102_D3D_TEX_Q8W8V8U8;
    CHECK(v9x_ga102_d3d_header(header, &texture) &&
          header[0] == 0x58d12488ul);
    /* L8, A8 and A8L8: R8 or G8R8, and where each component comes from. */
    texture.format = V9X_GA102_D3D_TEX_L8;
    CHECK(v9x_ga102_d3d_texel_bytes(texture.format) == 1ul &&
          v9x_ga102_d3d_header(header, &texture) &&
          header[0] == (0x1dul | 0x00024900ul | 0x74900000ul));
    texture.format = V9X_GA102_D3D_TEX_A8;
    CHECK(v9x_ga102_d3d_header(header, &texture) &&
          header[0] == (0x1dul | 0x00024900ul | 0x20000000ul));
    texture.format = V9X_GA102_D3D_TEX_A8L8;
    CHECK(v9x_ga102_d3d_texel_bytes(texture.format) == 2ul &&
          v9x_ga102_d3d_header(header, &texture) &&
          header[0] == (0x18ul | 0x00024900ul | 0x34900000ul));
    texture.format = V9X_GA102_D3D_TEX_V8U8;
    CHECK(v9x_ga102_d3d_header(header, &texture) &&
          header[0] == 0x70d12498ul);
    /* L16: one component three times, then one. */
    texture.format = V9X_GA102_D3D_TEX_L16;
    CHECK(v9x_ga102_d3d_header(header, &texture) &&
          header[0] == 0x7492491bul);
    for (index = 0ul; index < 6ul; ++index) {
        texture.format = V9X_GA102_D3D_TEX_R16F + index;
        CHECK(v9x_ga102_d3d_header(header, &texture) &&
              header[0] == floats[index]);
        CHECK(v9x_ga102_d3d_texel_bytes(texture.format) ==
              float_bytes[index]);
    }
    /* DXT only tiled. */
    texture.format = V9X_GA102_D3D_TEX_DXT5;
    CHECK(!v9x_ga102_d3d_header(header, &texture));
    texture.tiled = 1ul;
    texture.levels = 7ul;
    texture.block = 2ul;
    CHECK(v9x_ga102_d3d_header(header, &texture));
    CHECK(header[0] == 0x58d24926ul && header[2] == 0x00600000ul &&
          header[3] == 0x60070010ul && header[4] == 0xe080003ful &&
          header[5] == 0x8000001ful && header[7] == 0x00000060ul);
    texture.srgb = 1ul;
    CHECK(v9x_ga102_d3d_header(header, &texture) &&
          header[4] == 0xe0c0003ful);
    texture.srgb = 0ul;
    /* A cube: type 3 in place of 1, square, and never linear. */
    texture.cube = 1ul;
    CHECK(!v9x_ga102_d3d_header(header, &texture));     /* 64 by 32 */
    texture.height = 64ul;
    CHECK(v9x_ga102_d3d_header(header, &texture));
    CHECK(header[0] == 0x58d24926ul && header[2] == 0x00600000ul &&
          header[4] == 0xe180003ful && header[5] == 0x8000003ful &&
          header[7] == 0x00000060ul);
    texture.tiled = 0ul;
    texture.format = V9X_GA102_D3D_TEX_A8R8G8B8;
    CHECK(!v9x_ga102_d3d_header(header, &texture));
    texture.tiled = 1ul;
    texture.cube = 0ul;
    /* A volume: type 2, its slices less one over the height; blocks of one
     * tile, and never linear or DXT. */
    texture.depth = 16ul;
    CHECK(!v9x_ga102_d3d_header(header, &texture));     /* block 2 */
    texture.block = 0ul;
    CHECK(v9x_ga102_d3d_header(header, &texture));
    CHECK(header[3] == 0x60070000ul && header[4] == 0xe100003ful &&
          header[5] == 0x800f003ful && header[7] == 0x00000060ul);
    texture.format = V9X_GA102_D3D_TEX_DXT5;
    CHECK(!v9x_ga102_d3d_header(header, &texture));
    texture.format = V9X_GA102_D3D_TEX_A8R8G8B8;
    texture.tiled = 0ul;
    CHECK(!v9x_ga102_d3d_header(header, &texture));
    texture.tiled = 1ul;
    texture.depth = 0ul;
    texture.block = 2ul;
    texture.height = 32ul;
    texture.format = V9X_GA102_D3D_TEX_DXT5;
    texture.address += 32ul;
    CHECK(!v9x_ga102_d3d_header(header, &texture));
    texture.address -= 32ul;
    texture.format = V9X_GA102_D3D_TEX_NONE;
    CHECK(!v9x_ga102_d3d_header(header, &texture));

    memset(&sampler, 0, sizeof sampler);
    v9x_ga102_d3d_sampler_words(header, &sampler);
    CHECK(header[0] == 0x00026000ul && header[1] == 0x00000251ul &&
          header[2] == 0ul);
    sampler.wrap_u = V9X_GA102_D3D_CLAMP;
    sampler.wrap_v = V9X_GA102_D3D_CLAMP;
    sampler.mag_linear = 1ul;
    sampler.min_linear = 1ul;
    sampler.mip = V9X_GA102_D3D_MIP_LINEAR;
    sampler.levels = 9ul;
    v9x_ga102_d3d_sampler_words(header, &sampler);
    CHECK(header[0] == 0x00026092ul && header[1] == 0x000002e2ul &&
          header[2] == 0x00800000ul);
    sampler.wrap_v = V9X_GA102_D3D_MIRROR;
    v9x_ga102_d3d_sampler_words(header, &sampler);
    CHECK(header[0] == 0x0002608aul);

    /* The border and one mirroring; the third axis follows the first. */
    sampler.wrap_u = V9X_GA102_D3D_BORDER;
    sampler.wrap_v = V9X_GA102_D3D_MIRROR_ONCE;
    sampler.border[0] = 0x3f800000ul;
    sampler.border[3] = 0x3f000000ul;
    v9x_ga102_d3d_sampler_words(header, &sampler);
    CHECK(header[0] == 0x000260ebul && header[4] == 0x3f800000ul &&
          header[5] == 0ul && header[6] == 0ul && header[7] == 0x3f000000ul);

    /* Anisotropy: the ratio's code, its own minifying filter and nvk's
     * trilinear hint; a ratio of one is none. */
    sampler.wrap_u = V9X_GA102_D3D_WRAP;
    sampler.wrap_v = V9X_GA102_D3D_WRAP;
    sampler.anisotropy = 1ul;
    v9x_ga102_d3d_sampler_words(header, &sampler);
    CHECK(header[0] == 0x00026000ul && header[1] == 0x000002e2ul);
    sampler.anisotropy = 2ul;
    v9x_ga102_d3d_sampler_words(header, &sampler);
    CHECK(header[0] == 0x00126000ul && header[1] == 0x100002f2ul);
    sampler.anisotropy = 8ul;
    v9x_ga102_d3d_sampler_words(header, &sampler);
    CHECK(header[0] == 0x00426000ul && header[1] == 0x180002f2ul);
    sampler.anisotropy = 12ul;
    v9x_ga102_d3d_sampler_words(header, &sampler);
    CHECK(header[0] == 0x00626000ul && header[1] == 0x000002f2ul);
    sampler.anisotropy = 16ul;
    v9x_ga102_d3d_sampler_words(header, &sampler);
    CHECK(header[0] == 0x00726000ul && header[1] == 0x000002f2ul);

    /* The bias, 5.8 signed at bit 12, from a float's bits. */
    sampler.anisotropy = 0ul;
    sampler.lod_bias = 0x3f800000ul;    /* 1 */
    v9x_ga102_d3d_sampler_words(header, &sampler);
    CHECK(header[1] == 0x001002e2ul);
    sampler.lod_bias = 0xbf000000ul;    /* -0.5 */
    v9x_ga102_d3d_sampler_words(header, &sampler);
    CHECK(header[1] == 0x01f802e2ul);
    sampler.lod_bias = 0xc1800000ul;    /* -16, the least */
    v9x_ga102_d3d_sampler_words(header, &sampler);
    CHECK(header[1] == 0x010002e2ul);
    sampler.lod_bias = 0x42c80000ul;    /* 100: the most, 15 and 255/256 */
    v9x_ga102_d3d_sampler_words(header, &sampler);
    CHECK(header[1] == 0x00fff2e2ul);
    sampler.lod_bias = 0xff800000ul;    /* minus infinity */
    v9x_ga102_d3d_sampler_words(header, &sampler);
    CHECK(header[1] == 0x010002e2ul);
    sampler.lod_bias = 0x7fc00000ul;    /* not a number: none */
    v9x_ga102_d3d_sampler_words(header, &sampler);
    CHECK(header[1] == 0x000002e2ul);
    sampler.lod_bias = 0x3a000000ul;    /* under a 256th */
    v9x_ga102_d3d_sampler_words(header, &sampler);
    CHECK(header[1] == 0x000002e2ul);
}

/* ---- Methods. ---- */

/* The value a push gives a method on a subchannel, the last time it does;
 * *times counts them. */
static v9x_u32 value_of(const struct v9x_ga102_push *push, v9x_u32 subchannel,
                        v9x_u32 method, v9x_u32 *times)
{
    v9x_u32 at = 0ul;
    v9x_u32 value = 0x5a5a5a5aul;
    v9x_u32 count;
    v9x_u32 index;
    v9x_u32 first;

    *times = 0ul;
    while (at < push->count) {
        count = (push->words[at] >> 16) & 0x1ffful;
        first = (push->words[at] & 0x1ffful) << 2;
        CHECK((push->words[at] >> 29) == 1ul && count != 0ul);
        if (count == 0ul) {
            return value;
        }
        for (index = 0ul; index < count; ++index) {
            if (first + index * 4ul == method &&
                ((push->words[at] >> 13) & 7ul) == subchannel) {
                value = push->words[at + 1ul + index];
                ++*times;
            }
        }
        at += count + 1ul;
    }
    CHECK(at == push->count);
    return value;
}

/* The same, the first time. */
static v9x_u32 first_of(const struct v9x_ga102_push *push,
                        v9x_u32 subchannel, v9x_u32 method)
{
    struct v9x_ga102_push part = *push;
    v9x_u32 value;
    v9x_u32 times;

    for (part.count = 0ul; part.count < push->count;
         part.count += ((push->words[part.count] >> 16) & 0x1ffful) + 1ul) {
        value = value_of(&part, subchannel, method, &times);
        if (times != 0ul) {
            return value;
        }
    }
    return value_of(push, subchannel, method, &times);
}

static v9x_u32 once(const struct v9x_ga102_push *push, v9x_u32 subchannel,
                    v9x_u32 method)
{
    v9x_u32 times;
    v9x_u32 value = value_of(push, subchannel, method, &times);

    if (times != 1ul) {
        printf("FAIL method %04lx given %lu times\n", (unsigned long)method,
               (unsigned long)times);
        ++failures;
    }
    return value;
}

static void base_state(struct v9x_ga102_d3d_state *state)
{
    memset(state, 0, sizeof *state);
    state->target.address = 0x10000000ul;
    state->target.pitch = 1280ul;
    state->target.width = 640ul;
    state->target.height = 480ul;
    state->target.tiled = 1ul;
    state->target.block = 4ul;
    state->target_format = V9X_GA102_D3D_TEX_R5G6B5;
    state->color_mask = V9X_GA102_D3D_MASK_RGB;
    state->scissor.x1 = 640ul;
    state->scissor.y1 = 480ul;
}

static void test_draw(void)
{
    static v9x_u32 buffer[V9X_GA102_D3D_DRAW_WORDS];
    struct v9x_ga102_push push;
    struct v9x_ga102_d3d_state state;
    struct v9x_ga102_d3d_parts parts;
    struct v9x_ga102_program vertex;
    struct v9x_ga102_program pixel;
    v9x_u32 times;

    memset(&parts, 0, sizeof parts);
    parts.vertex_program = 0x08f00000ul;
    parts.pixel_program = 0x08f00800ul;
    parts.vertex_constants = 0x08300000ul;
    parts.pixel_constants = 0x08300100ul;
    parts.headers = 0x08300200ul;
    parts.samplers = 0x08300240ul;
    parts.vertices = 0x08300300ul;
    parts.coordinates = 0x08310000ul;
    parts.count = 6ul;
    vertex.words = 100ul;
    vertex.registers = 19ul;
    pixel = vertex;

    base_state(&state);
    v9x_ga102_push_init(&push, buffer, V9X_GA102_D3D_DRAW_WORDS);
    CHECK(v9x_ga102_d3d_push_draw(&push, &state, &parts, &vertex, &pixel) ==
          V9X_STATUS_OK);
    CHECK(once(&push, 0ul, 0x0804ul) == 0x10000000ul);
    CHECK(once(&push, 0ul, 0x0808ul) == 640ul);     /* pixels across */
    CHECK(once(&push, 0ul, 0x0810ul) == 0xe8ul);
    CHECK(once(&push, 0ul, 0x0814ul) == 0x40ul);
    CHECK(once(&push, 0ul, 0x081cul) == 1280ul / 4ul * 512ul);
    CHECK(once(&push, 0ul, 0x0a00ul) == float_bits(320.0f));
    CHECK(once(&push, 0ul, 0x0a04ul) == float_bits(240.0f));
    CHECK(once(&push, 0ul, 0x0e00ul) == 1ul);
    CHECK(once(&push, 0ul, 0x0e04ul) == 0x02800000ul);
    CHECK(once(&push, 0ul, 0x0e08ul) == 0x01e00000ul);
    CHECK(once(&push, 0ul, 0x1538ul) == 0ul);       /* no Z buffer */
    CHECK(once(&push, 0ul, 0x1380ul) == 0ul);       /* no stencil */
    CHECK(once(&push, 0ul, 0x191cul) == 0x900ul);   /* for vFace even so */
    CHECK(once(&push, 0ul, 0x0dc8ul) == 0ul);       /* no depth bias */
    (void)value_of(&push, 0ul, 0x15bcul, &times);
    CHECK(times == 0ul);
    CHECK(once(&push, 0ul, 0x12ccul) == 0ul);
    CHECK(once(&push, 0ul, 0x12ecul) == 0ul);
    CHECK(once(&push, 0ul, 0x1360ul) == 0ul);
    CHECK(once(&push, 0ul, 0x1a00ul) == 0x111ul);
    CHECK(once(&push, 0ul, 0x1160ul) == 0x38200000ul);
    CHECK(once(&push, 0ul, 0x1164ul) == 0x91400800ul);
    CHECK(once(&push, 0ul, 0x1168ul) == 0x91400a00ul);
    CHECK(once(&push, 0ul, 0x116cul) == 0x38800c00ul);
    CHECK(once(&push, 0ul, 0x1170ul) == 0x38200040ul);
    CHECK(once(&push, 0ul, 0x1c00ul) == 0x1020ul);
    CHECK(once(&push, 0ul, 0x1c08ul) == parts.vertices);
    CHECK(once(&push, 0ul, 0x0604ul) == 6ul * 32ul);
    CHECK(once(&push, 0ul, 0x1c10ul) == 0ul);
    CHECK(once(&push, 0ul, 0x2410ul) == 1ul);
    CHECK(once(&push, 0ul, 0x2490ul) == 1ul);
    CHECK(value_of(&push, 0ul, 0x2388ul, &times) == parts.pixel_constants &&
          times == 2ul);
    CHECK(once(&push, 0ul, 0x1618ul) == 4ul);
    CHECK(once(&push, 0ul, 0x0d78ul) == 6ul);
    (void)value_of(&push, 0ul, 0x1574ul, &times);
    CHECK(times == 0ul);

    /* sRGB: the target's other number and the write enable, together. */
    state.target.pitch = 2560ul;
    state.target_format = V9X_GA102_D3D_TEX_A8R8G8B8;
    state.target_srgb = 1ul;
    v9x_ga102_push_init(&push, buffer, V9X_GA102_D3D_DRAW_WORDS);
    CHECK(v9x_ga102_d3d_push_draw(&push, &state, &parts, &vertex, &pixel) ==
          V9X_STATUS_OK);
    CHECK(once(&push, 0ul, 0x0810ul) == 0xd0ul);
    CHECK(once(&push, 0ul, 0x15b8ul) == 1ul);
    state.target_srgb = 0ul;

    /* Everything on. */
    state.target.pitch = 2560ul;
    state.target_format = V9X_GA102_D3D_TEX_A8R8G8B8;
    state.has_zeta = 1ul;
    state.zeta = state.target;
    state.zeta.address = 0x18000000ul;
    state.zeta_bytes = 4ul;
    state.depth_func = 4ul;
    state.depth_write = 1ul;
    state.depth_offset = 1ul;
    state.depth_units = float_bits(-4.0f);
    state.depth_slope = float_bits(1.5f);
    state.blend = 1ul;
    state.blend_op = V9X_GA102_D3D_BLEND_OP_REVSUBTRACT;
    state.blend_color[0] = float_bits(0.25f);
    state.blend_color[3] = float_bits(0.75f);
    state.blend_src = V9X_GA102_D3D_BLEND_SRC_ALPHA;
    state.blend_dst = V9X_GA102_D3D_BLEND_INV_SRC_ALPHA;
    state.alpha_test = 1ul;
    state.alpha_func = 5ul;
    state.alpha_ref = float_bits(0.5f);
    state.combine.units = 2ul;
    v9x_ga102_push_init(&push, buffer, V9X_GA102_D3D_DRAW_WORDS);
    CHECK(v9x_ga102_d3d_push_draw(&push, &state, &parts, &vertex, &pixel) ==
          V9X_STATUS_OK);
    CHECK(once(&push, 0ul, 0x0808ul) == 640ul);
    CHECK(once(&push, 0ul, 0x0810ul) == 0xcful);
    CHECK(once(&push, 0ul, 0x15b8ul) == 0ul);
    CHECK(once(&push, 0ul, 0x0fe4ul) == 0x18000000ul);
    /* S8Z24: depth the low 24 bits, stencil the top byte. */
    CHECK(once(&push, 0ul, 0x0fe8ul) == 0x16ul);
    CHECK(once(&push, 0ul, 0x1380ul) == 0ul);
    CHECK(once(&push, 0ul, 0x1228ul) == 640ul);
    CHECK(once(&push, 0ul, 0x1538ul) == 1ul);
    CHECK(once(&push, 0ul, 0x130cul) == 4ul);
    CHECK(once(&push, 0ul, 0x12ccul) == 1ul);
    CHECK(once(&push, 0ul, 0x12e8ul) == 1ul);
    CHECK(once(&push, 0ul, 0x12ecul) == 1ul);
    CHECK(once(&push, 0ul, 0x1310ul) == float_bits(0.5f));
    CHECK(once(&push, 0ul, 0x1314ul) == 5ul);
    CHECK(once(&push, 0ul, 0x12e4ul) == 0ul);
    CHECK(once(&push, 0ul, 0x1360ul) == 1ul);
    CHECK(once(&push, 0ul, 0x0dc8ul) == 1ul);
    CHECK(once(&push, 0ul, 0x1110ul) == 0ul);
    CHECK(once(&push, 0ul, 0x15bcul) == float_bits(-4.0f));
    CHECK(once(&push, 0ul, 0x156cul) == float_bits(1.5f));
    CHECK(once(&push, 0ul, 0x187cul) == 0ul);
    CHECK(once(&push, 0ul, 0x131cul) == float_bits(0.25f));
    CHECK(once(&push, 0ul, 0x1328ul) == float_bits(0.75f));
    CHECK(once(&push, 0ul, 0x1340ul) == 0x800bul);
    CHECK(once(&push, 0ul, 0x134cul) == 0x800bul);
    CHECK(once(&push, 0ul, 0x1344ul) == 0x4302ul);
    CHECK(once(&push, 0ul, 0x1348ul) == 0x4303ul);
    CHECK(once(&push, 0ul, 0x1350ul) == 0x4302ul);
    CHECK(once(&push, 0ul, 0x1358ul) == 0x4303ul);
    CHECK(once(&push, 0ul, 0x1170ul) == 0x38800001ul);
    CHECK(once(&push, 0ul, 0x1c10ul) == 0x1008ul);
    CHECK(once(&push, 0ul, 0x1c18ul) == parts.coordinates);
    CHECK(once(&push, 0ul, 0x060cul) == 6ul * 8ul);
    CHECK(once(&push, 0ul, 0x157cul) == 1ul);
    /* What a shader draw adds is off again. */
    CHECK(once(&push, 0ul, 0x1174ul) == 0x38200040ul);
    CHECK(once(&push, 0ul, 0x1178ul) == 0x38200040ul);

    /* A shader draw: seven vectors of one stream, four tables, and the
     * translator's constants. */
    state.combine.units = 0ul;
    parts.wide = V9X_GA102_D3D_WIDE_VECTORS;
    parts.tables = 4ul;
    parts.constant_bytes = 256ul;
    v9x_ga102_push_init(&push, buffer, V9X_GA102_D3D_DRAW_WORDS);
    CHECK(v9x_ga102_d3d_push_draw(&push, &state, &parts, &vertex, &pixel) ==
          V9X_STATUS_OK);
    CHECK(once(&push, 0ul, 0x1160ul) == 0x38200000ul);
    CHECK(once(&push, 0ul, 0x1164ul) == 0x38200800ul);
    CHECK(once(&push, 0ul, 0x1178ul) == 0x38203000ul);
    CHECK(once(&push, 0ul, 0x117cul) == 0x38200040ul);
    CHECK(once(&push, 0ul, 0x1c00ul) == 0x1070ul);
    CHECK(once(&push, 0ul, 0x0604ul) == 6ul * 112ul);
    CHECK(once(&push, 0ul, 0x1c10ul) == 0ul);
    CHECK(once(&push, 0ul, 0x157cul) == 3ul);
    CHECK(value_of(&push, 0ul, 0x2380ul, &times) == 256ul && times == 2ul);
    /* DirectX 9's: twelve vectors, sixteen tables. */
    parts.wide = V9X_GA102_D3D_WIDE9_VECTORS;
    parts.tables = 16ul;
    v9x_ga102_push_init(&push, buffer, V9X_GA102_D3D_DRAW_WORDS);
    CHECK(v9x_ga102_d3d_push_draw(&push, &state, &parts, &vertex, &pixel) ==
          V9X_STATUS_OK);
    CHECK(once(&push, 0ul, 0x118cul) == 0x38205800ul);
    CHECK(once(&push, 0ul, 0x1c00ul) == 0x10c0ul);
    CHECK(once(&push, 0ul, 0x157cul) == 15ul);
    parts.wide = 13ul;
    CHECK(v9x_ga102_d3d_push_draw(&push, &state, &parts, &vertex, &pixel) ==
          V9X_STATUS_INVALID_ARGUMENT);
    parts.wide = V9X_GA102_D3D_WIDE9_VECTORS;
    /* A stencil on both sides, the longest draw there is: clockwise is
     * the front, so the back's methods are Direct3D's CCW states. */
    state.stencil.enable = 1ul;
    state.stencil.two_sided = 1ul;
    state.stencil.front.fail = 1ul;
    state.stencil.front.zfail = 7ul;
    state.stencil.front.pass = 3ul;
    state.stencil.front.func = 8ul;
    state.stencil.back.fail = 2ul;
    state.stencil.back.zfail = 8ul;
    state.stencil.back.pass = 6ul;
    state.stencil.back.func = 4ul;
    state.stencil.ref = 0x12ul;
    state.stencil.mask = 0x34ul;
    state.stencil.write_mask = 0x56ul;
    v9x_ga102_push_init(&push, buffer, V9X_GA102_D3D_DRAW_WORDS);
    CHECK(v9x_ga102_d3d_push_draw(&push, &state, &parts, &vertex, &pixel) ==
          V9X_STATUS_OK);
    CHECK(once(&push, 0ul, 0x1380ul) == 1ul);
    CHECK(once(&push, 0ul, 0x1384ul) == 1ul);
    CHECK(once(&push, 0ul, 0x1388ul) == 7ul);
    CHECK(once(&push, 0ul, 0x138cul) == 3ul);
    CHECK(once(&push, 0ul, 0x1390ul) == 8ul);
    CHECK(once(&push, 0ul, 0x1394ul) == 0x12ul);
    CHECK(once(&push, 0ul, 0x1398ul) == 0x34ul);
    CHECK(once(&push, 0ul, 0x139cul) == 0x56ul);
    CHECK(once(&push, 0ul, 0x1594ul) == 1ul);
    CHECK(once(&push, 0ul, 0x191cul) == 0x900ul);
    CHECK(once(&push, 0ul, 0x1598ul) == 2ul);
    CHECK(once(&push, 0ul, 0x159cul) == 8ul);
    CHECK(once(&push, 0ul, 0x15a0ul) == 6ul);
    CHECK(once(&push, 0ul, 0x15a4ul) == 4ul);
    CHECK(once(&push, 0ul, 0x0f54ul) == 0x12ul);
    CHECK(once(&push, 0ul, 0x0f58ul) == 0x56ul);
    CHECK(once(&push, 0ul, 0x0f5cul) == 0x34ul);
    /* One side: the other's test is off, not left as it was. */
    state.stencil.two_sided = 0ul;
    v9x_ga102_push_init(&push, buffer, V9X_GA102_D3D_DRAW_WORDS);
    CHECK(v9x_ga102_d3d_push_draw(&push, &state, &parts, &vertex, &pixel) ==
          V9X_STATUS_OK);
    CHECK(once(&push, 0ul, 0x1594ul) == 0ul);
    /* The stencil without the depth test: the buffer is bound still. */
    state.depth_func = 0ul;
    state.depth_write = 0ul;
    v9x_ga102_push_init(&push, buffer, V9X_GA102_D3D_DRAW_WORDS);
    CHECK(v9x_ga102_d3d_push_draw(&push, &state, &parts, &vertex, &pixel) ==
          V9X_STATUS_OK);
    CHECK(once(&push, 0ul, 0x1538ul) == 1ul);
    CHECK(once(&push, 0ul, 0x12ccul) == 0ul);
    CHECK(once(&push, 0ul, 0x12e8ul) == 0ul);
    CHECK(once(&push, 0ul, 0x1380ul) == 1ul);
    state.depth_func = 4ul;
    state.depth_write = 1ul;
    /* Not without a buffer that has one. */
    state.has_zeta = 0ul;
    CHECK(v9x_ga102_d3d_push_draw(&push, &state, &parts, &vertex, &pixel) ==
          V9X_STATUS_INVALID_ARGUMENT);
    state.has_zeta = 1ul;
    state.zeta_bytes = 2ul;
    CHECK(v9x_ga102_d3d_push_draw(&push, &state, &parts, &vertex, &pixel) ==
          V9X_STATUS_INVALID_ARGUMENT);
    state.zeta_bytes = 4ul;
    state.stencil.enable = 0ul;
    /* No texture bound: no tables. */
    parts.tables = 0ul;
    v9x_ga102_push_init(&push, buffer, V9X_GA102_D3D_DRAW_WORDS);
    CHECK(v9x_ga102_d3d_push_draw(&push, &state, &parts, &vertex, &pixel) ==
          V9X_STATUS_OK);
    (void)value_of(&push, 0ul, 0x157cul, &times);
    CHECK(times == 0ul);
    parts.wide = 0ul;
    state.combine.units = 2ul;

    /* A 16-bit Z buffer holds 16 bits: surfaces a program draws at one
     * depth tie in it, as they do on the cards it was written for. */
    state.zeta.address = 0x0d000000ul;
    state.zeta.pitch = 1280ul;
    v9x_ga102_push_init(&push, buffer, V9X_GA102_D3D_DRAW_WORDS);
    CHECK(v9x_ga102_d3d_push_draw(&push, &state, &parts, &vertex, &pixel) ==
          V9X_STATUS_INVALID_ARGUMENT);     /* too narrow for 4 bytes */
    state.zeta_bytes = 2ul;
    v9x_ga102_push_init(&push, buffer, V9X_GA102_D3D_DRAW_WORDS);
    CHECK(v9x_ga102_d3d_push_draw(&push, &state, &parts, &vertex, &pixel) ==
          V9X_STATUS_OK);
    CHECK(once(&push, 0ul, 0x0fe4ul) == 0x0d000000ul);
    CHECK(once(&push, 0ul, 0x0fe8ul) == 0x13ul);
    CHECK(once(&push, 0ul, 0x0ff0ul) == 1280ul / 4ul * 512ul);
    CHECK(once(&push, 0ul, 0x1228ul) == 640ul);
    state.zeta_bytes = 3ul;
    CHECK(v9x_ga102_d3d_push_draw(&push, &state, &parts, &vertex, &pixel) ==
          V9X_STATUS_INVALID_ARGUMENT);
    state.zeta_bytes = 2ul;

    /* Refused: a linear target, a Z buffer smaller than the scissor, a
     * scissor past the target, no triangle; and no room. */
    state.zeta.height = 400ul;
    CHECK(v9x_ga102_d3d_push_draw(&push, &state, &parts, &vertex, &pixel) ==
          V9X_STATUS_INVALID_ARGUMENT);
    /* A short target, in the smaller block v9x_ga102_d3d_tiled gives it. */
    base_state(&state);
    state.target.width = 64ul;
    state.target.height = 64ul;
    state.target.pitch = 256ul;
    state.target.block = 3ul;
    state.scissor.x1 = 64ul;
    state.scissor.y1 = 64ul;
    v9x_ga102_push_init(&push, buffer, V9X_GA102_D3D_DRAW_WORDS);
    CHECK(v9x_ga102_d3d_push_draw(&push, &state, &parts, &vertex, &pixel) ==
          V9X_STATUS_OK);
    CHECK(once(&push, 0ul, 0x0814ul) == 0x30ul);
    base_state(&state);
    state.target.tiled = 0ul;
    CHECK(v9x_ga102_d3d_push_draw(&push, &state, &parts, &vertex, &pixel) ==
          V9X_STATUS_INVALID_ARGUMENT);
    base_state(&state);
    state.scissor.x1 = 641ul;
    CHECK(v9x_ga102_d3d_push_draw(&push, &state, &parts, &vertex, &pixel) ==
          V9X_STATUS_INVALID_ARGUMENT);
    base_state(&state);
    parts.count = 0ul;
    CHECK(v9x_ga102_d3d_push_draw(&push, &state, &parts, &vertex, &pixel) ==
          V9X_STATUS_INVALID_ARGUMENT);
    parts.count = 3ul;
    v9x_ga102_push_init(&push, buffer, 20ul);
    CHECK(v9x_ga102_d3d_push_draw(&push, &state, &parts, &vertex, &pixel) ==
          V9X_STATUS_INSUFFICIENT_MEMORY);
}

/* A colour clear: the target, no Z buffer, its rectangle, and all four
 * channels; the clear's own switch is off again after. */
static void test_clear_colour(void)
{
    static const v9x_u32 rgba[4] = {
        0x3f800000ul, 0x3f000000ul, 0ul, 0x3e800000ul
    };
    static v9x_u32 buffer[96];
    struct v9x_ga102_push push;
    struct v9x_ga102_d3d_state state;
    struct v9x_ga102_rect rect;
    v9x_u32 times;

    base_state(&state);
    rect.x0 = 10ul;
    rect.y0 = 20ul;
    rect.x1 = 110ul;
    rect.y1 = 70ul;
    v9x_ga102_push_init(&push, buffer, 96ul);
    CHECK(v9x_ga102_d3d_push_clear_colour(&push, &state.target,
                                          V9X_GA102_D3D_TEX_R5G6B5, &rect,
                                          rgba) == V9X_STATUS_OK);
    CHECK(once(&push, 0ul, 0x0ff4ul) == 0x02800000ul);
    CHECK(once(&push, 0ul, 0x0804ul) == 0x10000000ul);
    CHECK(once(&push, 0ul, 0x0808ul) == 640ul);
    CHECK(once(&push, 0ul, 0x0810ul) == 0xe8ul);
    CHECK(once(&push, 0ul, 0x121cul) == 1ul);
    CHECK(once(&push, 0ul, 0x1538ul) == 0ul);
    CHECK(once(&push, 0ul, 0x0d6cul) == 0x006e000aul);
    CHECK(once(&push, 0ul, 0x0d70ul) == 0x00460014ul);
    CHECK(once(&push, 0ul, 0x0d80ul) == rgba[0]);
    CHECK(once(&push, 0ul, 0x0d84ul) == rgba[1]);
    CHECK(once(&push, 0ul, 0x0d8cul) == rgba[3]);
    CHECK(once(&push, 0ul, 0x19d0ul) == 0x3cul);
    CHECK(value_of(&push, 0ul, 0x10f8ul, &times) == 0ul && times == 2ul);
    state.target.pitch = 2560ul;
    v9x_ga102_push_init(&push, buffer, 96ul);
    CHECK(v9x_ga102_d3d_push_clear_colour(&push, &state.target,
                                          V9X_GA102_D3D_TEX_A8R8G8B8, &rect,
                                          rgba) == V9X_STATUS_OK);
    CHECK(once(&push, 0ul, 0x0808ul) == 640ul);
    CHECK(once(&push, 0ul, 0x0810ul) == 0xcful);
    rect.y1 = 481ul;
    CHECK(v9x_ga102_d3d_push_clear_colour(&push, &state.target,
                                          V9X_GA102_D3D_TEX_A8R8G8B8, &rect,
                                          rgba) ==
          V9X_STATUS_INVALID_ARGUMENT);
    rect.y1 = 20ul;
    CHECK(v9x_ga102_d3d_push_clear_colour(&push, &state.target,
                                          V9X_GA102_D3D_TEX_A8R8G8B8, &rect,
                                          rgba) ==
          V9X_STATUS_INVALID_ARGUMENT);
    rect.y1 = 70ul;
    state.target.tiled = 0ul;
    CHECK(v9x_ga102_d3d_push_clear_colour(&push, &state.target,
                                          V9X_GA102_D3D_TEX_A8R8G8B8, &rect,
                                          rgba) ==
          V9X_STATUS_INVALID_ARGUMENT);
}

/* The seventeen element types, D3DDECLTYPE's order, by clc797.h's widths and
 * numerical types; and that the 10-bit two have no w of their own. */
static void test_attributes(void)
{
    static const v9x_u32 words[17] = {
        0x3a400000ul, 0x38800000ul, 0x38400000ul, 0x38200000ul,
        0x91400000ul, 0x29400000ul, 0x31e00000ul, 0x30600000ul,
        0x11400000ul, 0x09e00000ul, 0x08600000ul, 0x11e00000ul,
        0x10600000ul, 0x2e000000ul, 0x0e000000ul, 0x39e00000ul,
        0x38600000ul
    };
    v9x_u32 word;
    v9x_u32 type;

    for (type = 0ul; type < 17ul; ++type) {
        CHECK(v9x_ga102_d3d_attribute(type, 0ul, 0ul, &word) &&
              word == words[type]);
        CHECK(v9x_ga102_d3d_attribute(type, 15ul, 20ul, &word) &&
              word == (words[type] | 0x0000000ful | (20ul << 7)));
        CHECK(V9X_GA102_D3D_TYPE_HAS_ONE(type) ==
              (type == 13ul || type == 14ul));
    }
    CHECK(!v9x_ga102_d3d_attribute(17ul, 0ul, 0ul, &word));
    CHECK(!v9x_ga102_d3d_attribute(0ul, 16ul, 0ul, &word));
    CHECK(!v9x_ga102_d3d_attribute(0ul, 0ul, 0x4000ul, &word));
}

/* A draw whose vertices the chip transforms: the streams as they lie, the
 * viewport, clipping and culling, and what the next draw of another kind
 * relies on put back. */
static void test_vertex_draw(void)
{
    static v9x_u32 buffer[V9X_GA102_D3D_VERTEX_DRAW_WORDS];
    struct v9x_ga102_push push;
    struct v9x_ga102_d3d_state state;
    struct v9x_ga102_d3d_parts parts;
    struct v9x_ga102_d3d_fetch fetch;
    struct v9x_ga102_program vertex;
    struct v9x_ga102_program pixel;
    v9x_u32 times;
    v9x_u32 n;

    base_state(&state);
    memset(&parts, 0, sizeof parts);
    memset(&fetch, 0, sizeof fetch);
    parts.vertex_program = 0x08300000ul;
    parts.pixel_program = 0x08301000ul;
    parts.vertex_constants = 0x08400000ul;
    parts.pixel_constants = 0x08400800ul;
    parts.constant_bytes = 592ul;
    vertex.words = 64ul;
    vertex.registers = 40ul;
    pixel = vertex;
    for (n = 0ul; n < V9X_GA102_D3D_FETCHES; ++n) {
        fetch.attribute[n] = V9X_GA102_D3D_ATTRIBUTE_NONE;
    }
    CHECK(v9x_ga102_d3d_attribute(2ul, 0ul, 0ul, &fetch.attribute[0]));
    CHECK(v9x_ga102_d3d_attribute(1ul, 3ul, 12ul, &fetch.attribute[5]));
    fetch.streams = 9ul;
    fetch.stream[0].address = 0x08410000ul;
    fetch.stream[0].stride = 32ul;
    fetch.stream[0].bytes = 3200ul;
    fetch.stream[3].address = 0x08420000ul;
    fetch.stream[3].stride = 0ul;       /* one vertex for all */
    fetch.stream[3].bytes = 20ul;
    fetch.constant_bytes = 208ul;
    fetch.topology = V9X_GA102_D3D_TOPOLOGY_STRIP;
    fetch.index_address = 0x08430002ul;
    fetch.count = 77ul;
    fetch.viewport[0] = float_bits(100.0f);
    fetch.viewport[1] = float_bits(-50.0f);
    fetch.viewport[2] = float_bits(0.5f);
    fetch.viewport[3] = float_bits(110.5f);
    fetch.viewport[4] = float_bits(70.5f);
    fetch.viewport[5] = float_bits(0.25f);
    fetch.rect.x0 = 10ul;
    fetch.rect.y0 = 20ul;
    fetch.rect.x1 = 210ul;
    fetch.rect.y1 = 120ul;
    fetch.z_min = float_bits(0.25f);
    fetch.z_max = float_bits(0.75f);
    fetch.z_clip = 1ul;
    fetch.cull = V9X_GA102_D3D_CULL_CW;
    v9x_ga102_push_init(&push, buffer, V9X_GA102_D3D_VERTEX_DRAW_WORDS);
    CHECK(v9x_ga102_d3d_push_draw_fetched(&push, &state, &parts, &fetch,
                                          &vertex, &pixel) == V9X_STATUS_OK);

    CHECK(once(&push, 0ul, 0x1160ul) == fetch.attribute[0]);
    CHECK(once(&push, 0ul, 0x1174ul) == (0x38800003ul | (12ul << 7)));
    /* Off as the wide vertices' are, all sixteen. */
    CHECK(once(&push, 0ul, 0x1164ul) == 0x38200040ul &&
          once(&push, 0ul, 0x119cul) == 0x38200040ul);
    CHECK(value_of(&push, 0ul, 0x1c00ul, &times) == 0x1020ul &&
          times == 1ul);
    CHECK(once(&push, 0ul, 0x1c08ul) == 0x08410000ul);
    CHECK(once(&push, 0ul, 0x0604ul) == 3200ul);
    CHECK(once(&push, 0ul, 0x1c38ul) == 0x08420000ul);
    CHECK(once(&push, 0ul, 0x061cul) == 20ul);
    /* Stream 3 on for the draw and off after it; 0 is always given. */
    CHECK(value_of(&push, 0ul, 0x1c30ul, &times) == 0ul && times == 2ul);
    (void)value_of(&push, 0ul, 0x1c10ul, &times);
    CHECK(times == 1ul);

    CHECK(value_of(&push, 0ul, 0x0a00ul, &times) == fetch.viewport[0] &&
          times == 2ul);
    CHECK(value_of(&push, 0ul, 0x0a04ul, &times) == fetch.viewport[1]);
    CHECK(value_of(&push, 0ul, 0x0a14ul, &times) == fetch.viewport[5]);
    CHECK(value_of(&push, 0ul, 0x0c00ul, &times) == 0x00c8000aul);
    CHECK(value_of(&push, 0ul, 0x0c04ul, &times) == 0x00640014ul);
    CHECK(value_of(&push, 0ul, 0x0c08ul, &times) == fetch.z_min);
    CHECK(value_of(&push, 0ul, 0x0c0cul, &times) == fetch.z_max);
    CHECK(once(&push, 0ul, 0x0d7cul) == 1ul);
    CHECK(value_of(&push, 0ul, 0x193cul, &times) == 0x18ul && times == 2ul);
    CHECK(first_of(&push, 0ul, 0x193cul) == 0x181dul);
    CHECK(value_of(&push, 0ul, 0x1918ul, &times) == 0ul && times == 2ul);
    CHECK(first_of(&push, 0ul, 0x1918ul) == 1ul);
    CHECK(once(&push, 0ul, 0x1920ul) == 0x404ul);
    CHECK(once(&push, 0ul, 0x1684ul) == 0ul);

    CHECK(once(&push, 0ul, 0x1618ul) == 5ul);
    CHECK(once(&push, 0ul, 0x17ccul) == 0x08430002ul);
    CHECK(once(&push, 0ul, 0x023cul) == 154ul);
    CHECK(once(&push, 0ul, 0x17d8ul) == 1ul);
    CHECK(once(&push, 0ul, 0x17dcul) == 0ul);
    CHECK(once(&push, 0ul, 0x17e0ul) == 77ul);
    (void)value_of(&push, 0ul, 0x0d78ul, &times);
    CHECK(times == 0ul);

    /* No indices, nothing culled, and nothing cut in z. */
    fetch.index_address = 0ul;
    fetch.cull = 0ul;
    fetch.z_clip = 0ul;
    fetch.topology = V9X_GA102_D3D_TOPOLOGY_LINES;
    v9x_ga102_push_init(&push, buffer, V9X_GA102_D3D_VERTEX_DRAW_WORDS);
    CHECK(v9x_ga102_d3d_push_draw_fetched(&push, &state, &parts, &fetch,
                                          &vertex, &pixel) == V9X_STATUS_OK);
    CHECK(once(&push, 0ul, 0x0d78ul) == 77ul);
    CHECK(once(&push, 0ul, 0x1618ul) == 1ul);
    CHECK(first_of(&push, 0ul, 0x193cul) == 0x101bul);
    /* No user clip planes, and the switch not touched; three, on for the
     * draw and off after it. */
    (void)value_of(&push, 0ul, 0x1510ul, &times);
    CHECK(times == 0ul);
    fetch.planes = 3ul;
    v9x_ga102_push_init(&push, buffer, V9X_GA102_D3D_VERTEX_DRAW_WORDS);
    CHECK(v9x_ga102_d3d_push_draw_fetched(&push, &state, &parts, &fetch,
                                          &vertex, &pixel) == V9X_STATUS_OK);
    CHECK(first_of(&push, 0ul, 0x1510ul) == 7ul);
    CHECK(value_of(&push, 0ul, 0x1510ul, &times) == 0ul && times == 2ul);
    CHECK(first_of(&push, 0ul, 0x1940ul) == 0ul);
    fetch.planes = 0ul;
    CHECK(value_of(&push, 0ul, 0x1918ul, &times) == 0ul);
    (void)value_of(&push, 0ul, 0x17e0ul, &times);
    CHECK(times == 0ul);

    /* Every stream and attribute there can be fits. */
    fetch.streams = 0xfffful;
    fetch.index_address = 0x08430000ul;
    fetch.cull = V9X_GA102_D3D_CULL_CCW;
    for (n = 0ul; n < V9X_GA102_D3D_FETCHES; ++n) {
        fetch.stream[n] = fetch.stream[0];
        CHECK(v9x_ga102_d3d_attribute(3ul, n, 0ul, &fetch.attribute[n]));
    }
    state.blend = 1ul;
    state.blend_op = V9X_GA102_D3D_BLEND_OP_ADD;
    state.alpha_test = 1ul;
    state.depth_offset = 1ul;
    state.has_zeta = 1ul;
    state.zeta = state.target;
    state.zeta.pitch = 2560ul;
    state.zeta_bytes = 4ul;
    state.stencil.enable = 1ul;
    state.stencil.two_sided = 1ul;
    parts.tables = 16ul;
    parts.headers = 0x08401000ul;
    parts.samplers = 0x08401200ul;
    v9x_ga102_push_init(&push, buffer, V9X_GA102_D3D_VERTEX_DRAW_WORDS);
    CHECK(v9x_ga102_d3d_push_draw_fetched(&push, &state, &parts, &fetch,
                                          &vertex, &pixel) == V9X_STATUS_OK);
    CHECK(first_of(&push, 0ul, 0x1920ul) == 0x405ul);
    printf("INFO ga102_d3d: the most words of a fetched draw are %lu of "
           "%lu\n", (unsigned long)push.count,
           (unsigned long)V9X_GA102_D3D_VERTEX_DRAW_WORDS);

    /* What it is not given. */
    fetch.stream[2].stride = 4096ul;
    CHECK(v9x_ga102_d3d_push_draw_fetched(&push, &state, &parts, &fetch,
                                          &vertex, &pixel) ==
          V9X_STATUS_INVALID_ARGUMENT);
    fetch.stream[2].stride = 4095ul;
    fetch.index_address = 0x08430001ul;
    CHECK(v9x_ga102_d3d_push_draw_fetched(&push, &state, &parts, &fetch,
                                          &vertex, &pixel) ==
          V9X_STATUS_INVALID_ARGUMENT);
    fetch.index_address = 0ul;
    fetch.count = 0ul;
    CHECK(v9x_ga102_d3d_push_draw_fetched(&push, &state, &parts, &fetch,
                                          &vertex, &pixel) ==
          V9X_STATUS_INVALID_ARGUMENT);
}

/* A float target's format, its width still in pixels, in a clear and in a
 * draw's state alike; and no other of the texture formats as a target. */
static void test_float_target(void)
{
    static const v9x_u32 formats[6] = {
        0xf2ul, 0xdeul, 0xcaul, 0xe5ul, 0xcbul, 0xc0ul
    };
    static const v9x_u32 bytes[6] = { 2ul, 4ul, 8ul, 4ul, 8ul, 16ul };
    static const v9x_u32 rgba[4] = {
        0x3f800000ul, 0x3f000000ul, 0ul, 0x3e800000ul
    };
    static v9x_u32 buffer[96];
    struct v9x_ga102_push push;
    struct v9x_ga102_d3d_state state;
    struct v9x_ga102_rect rect;
    v9x_u32 index;

    base_state(&state);
    rect.x0 = 0ul;
    rect.y0 = 0ul;
    rect.x1 = 640ul;
    rect.y1 = 480ul;
    for (index = 0ul; index < 6ul; ++index) {
        state.target.pitch = 640ul * bytes[index];
        v9x_ga102_push_init(&push, buffer, 96ul);
        CHECK(v9x_ga102_d3d_push_clear_colour(
                  &push, &state.target, V9X_GA102_D3D_TEX_R16F + index, &rect,
                  rgba) == V9X_STATUS_OK);
        CHECK(once(&push, 0ul, 0x0808ul) == 640ul);
        CHECK(once(&push, 0ul, 0x0810ul) == formats[index]);
        /* A layer in words, 480 lines in four blocks of 128. */
        CHECK(once(&push, 0ul, 0x081cul) ==
              state.target.pitch / 4ul * 512ul);
        state.target.pitch -= 64ul;
        CHECK(v9x_ga102_d3d_push_clear_colour(
                  &push, &state.target, V9X_GA102_D3D_TEX_R16F + index, &rect,
                  rgba) == V9X_STATUS_INVALID_ARGUMENT);
    }
    state.target.pitch = 640ul * 16ul;
    CHECK(v9x_ga102_d3d_push_clear_colour(
              &push, &state.target, V9X_GA102_D3D_TEX_L16, &rect, rgba) ==
          V9X_STATUS_INVALID_ARGUMENT);
    CHECK(v9x_ga102_d3d_push_clear_colour(
              &push, &state.target, V9X_GA102_D3D_TEX_DXT5, &rect, rgba) ==
          V9X_STATUS_INVALID_ARGUMENT);
}

/* Eight and sixteen bytes a pixel are copied as pixels of four, so that no
 * float is converted on the way. */
static void test_wide_copy(void)
{
    static v9x_u32 buffer[128];
    struct v9x_ga102_push push;
    struct v9x_ga102_d3d_state state;
    struct v9x_ga102_d3d_surface linear;
    v9x_u32 bytes;

    base_state(&state);
    memset(&linear, 0, sizeof linear);
    linear.address = 0x04020000ul;
    linear.width = 640ul;
    linear.height = 480ul;
    for (bytes = 8ul; bytes <= 16ul; bytes <<= 1) {
        linear.pitch = 640ul * bytes;
        state.target.pitch = linear.pitch;
        v9x_ga102_push_init(&push, buffer, 128ul);
        CHECK(v9x_ga102_d3d_push_copy(&push, &linear, &state.target, bytes,
                                      bytes, 600ul, 480ul) == V9X_STATUS_OK);
        CHECK(once(&push, 3ul, 0x0230ul) == 0xcful);
        CHECK(once(&push, 3ul, 0x0200ul) == 0xcful);
        CHECK(once(&push, 3ul, 0x0244ul) == 640ul * bytes);
        CHECK(once(&push, 3ul, 0x0248ul) == 160ul * bytes);
        CHECK(once(&push, 3ul, 0x0214ul) == 640ul * bytes);
        CHECK(once(&push, 3ul, 0x0218ul) == 160ul * bytes);
        CHECK(once(&push, 3ul, 0x08b8ul) == 150ul * bytes);
        CHECK(once(&push, 3ul, 0x08bcul) == 480ul);
        /* What the caller passed is its own still. */
        CHECK(linear.width == 640ul && state.target.width == 640ul);
        CHECK(v9x_ga102_d3d_push_copy(&push, &linear, &state.target, bytes,
                                      4ul, 600ul, 480ul) ==
              V9X_STATUS_INVALID_ARGUMENT);
        CHECK(v9x_ga102_d3d_push_copy(&push, &linear, &state.target, bytes,
                                      bytes, 641ul, 480ul) ==
              V9X_STATUS_INVALID_ARGUMENT);
    }
}

/* Slots for a target: a free one, else the longest unused; as many in a row
 * as it needs, a wide owner counting for all it covers. */
static void test_slots(void)
{
    v9x_u32 stamps[8];
    v9x_u32 spans[8];
    v9x_u32 index;

    for (index = 0ul; index < 8ul; ++index) {
        stamps[index] = 100ul + index;
        spans[index] = 0ul;
    }
    CHECK(v9x_ga102_d3d_slots_pick(stamps, spans, 8ul, 1ul) == 0ul);
    CHECK(v9x_ga102_d3d_slots_pick(stamps, spans, 8ul, 4ul) == 0ul);
    CHECK(v9x_ga102_d3d_slots_pick(stamps, spans, 8ul, 9ul) == 8ul);
    CHECK(v9x_ga102_d3d_slots_pick(stamps, spans, 8ul, 0ul) == 8ul);
    spans[0] = 1ul;
    spans[1] = 1ul;
    CHECK(v9x_ga102_d3d_slots_pick(stamps, spans, 8ul, 1ul) == 2ul);
    /* Slot 2 a wide one's, to 5. */
    spans[2] = 4ul;
    CHECK(v9x_ga102_d3d_slots_pick(stamps, spans, 8ul, 1ul) == 6ul);
    CHECK(v9x_ga102_d3d_slots_pick(stamps, spans, 8ul, 2ul) == 6ul);
    /* Three: slots 0 to 2 cost the wide one's 102, 5 to 7 the same. */
    CHECK(v9x_ga102_d3d_slots_pick(stamps, spans, 8ul, 3ul) == 0ul);
    stamps[1] = 500ul;
    CHECK(v9x_ga102_d3d_slots_pick(stamps, spans, 8ul, 3ul) == 2ul);
    /* All taken: the longest unused. */
    spans[6] = 1ul;
    spans[7] = 1ul;
    stamps[7] = 50ul;
    CHECK(v9x_ga102_d3d_slots_pick(stamps, spans, 8ul, 1ul) == 7ul);
    stamps[2] = 40ul;
    CHECK(v9x_ga102_d3d_slots_pick(stamps, spans, 8ul, 1ul) == 2ul);
}

static void test_clear_copy(void)
{
    static v9x_u32 buffer[128];
    struct v9x_ga102_push push;
    struct v9x_ga102_d3d_state state;
    struct v9x_ga102_d3d_surface linear;
    struct v9x_ga102_rect rect;
    v9x_u32 times;

    base_state(&state);
    state.target.pitch = 2560ul;
    rect.x0 = 10ul;
    rect.y0 = 20ul;
    rect.x1 = 110ul;
    rect.y1 = 70ul;
    v9x_ga102_push_init(&push, buffer, 128ul);
    CHECK(v9x_ga102_d3d_push_clear_zeta(
              &push, &state.target, 4ul, &rect, V9X_GA102_D3D_CLEAR_DEPTH,
              0x3f800000ul, 0x5aul) == V9X_STATUS_OK);
    CHECK(once(&push, 0ul, 0x0fe8ul) == 0x16ul);
    CHECK(once(&push, 0ul, 0x0fe4ul) == 0x10000000ul);
    CHECK(once(&push, 0ul, 0x121cul) == 0ul);
    CHECK(once(&push, 0ul, 0x0d6cul) == 0x006e000aul);
    CHECK(once(&push, 0ul, 0x0d70ul) == 0x00460014ul);
    CHECK(once(&push, 0ul, 0x0d90ul) == 0x3f800000ul);
    CHECK(once(&push, 0ul, 0x19d0ul) == 1ul);
    /* The stencil alone, and both. */
    v9x_ga102_push_init(&push, buffer, 128ul);
    CHECK(v9x_ga102_d3d_push_clear_zeta(
              &push, &state.target, 4ul, &rect, V9X_GA102_D3D_CLEAR_STENCIL,
              0x3f800000ul, 0x5aul) == V9X_STATUS_OK);
    CHECK(once(&push, 0ul, 0x0da0ul) == 0x5aul);
    CHECK(once(&push, 0ul, 0x19d0ul) == 2ul);
    v9x_ga102_push_init(&push, buffer, 128ul);
    CHECK(v9x_ga102_d3d_push_clear_zeta(
              &push, &state.target, 4ul, &rect,
              V9X_GA102_D3D_CLEAR_DEPTH | V9X_GA102_D3D_CLEAR_STENCIL,
              0x3f800000ul, 0x5aul) == V9X_STATUS_OK);
    CHECK(once(&push, 0ul, 0x0d90ul) == 0x3f800000ul);
    CHECK(once(&push, 0ul, 0x0da0ul) == 0x5aul);
    CHECK(once(&push, 0ul, 0x19d0ul) == 3ul);
    CHECK(v9x_ga102_d3d_push_clear_zeta(
              &push, &state.target, 4ul, &rect, 0ul, 0ul, 0ul) ==
          V9X_STATUS_INVALID_ARGUMENT);
    rect.x1 = 641ul;
    CHECK(v9x_ga102_d3d_push_clear_zeta(
              &push, &state.target, 4ul, &rect, V9X_GA102_D3D_CLEAR_DEPTH,
              0ul, 0ul) == V9X_STATUS_INVALID_ARGUMENT);
    /* The same of a 16-bit one; the value is a float's bits still. */
    rect.x1 = 110ul;
    state.target.pitch = 1280ul;
    v9x_ga102_push_init(&push, buffer, 128ul);
    CHECK(v9x_ga102_d3d_push_clear_zeta(
              &push, &state.target, 2ul, &rect, V9X_GA102_D3D_CLEAR_STENCIL,
              0x3f800000ul, 0ul) == V9X_STATUS_INVALID_ARGUMENT);
    v9x_ga102_push_init(&push, buffer, 128ul);
    CHECK(v9x_ga102_d3d_push_clear_zeta(
              &push, &state.target, 2ul, &rect, V9X_GA102_D3D_CLEAR_DEPTH,
              0x3f800000ul, 0ul) == V9X_STATUS_OK);
    CHECK(once(&push, 0ul, 0x0fe8ul) == 0x13ul);
    CHECK(once(&push, 0ul, 0x1228ul) == 640ul);
    CHECK(once(&push, 0ul, 0x0d90ul) == 0x3f800000ul);

    /* Linear to tiled, 16 bits. */
    memset(&linear, 0, sizeof linear);
    linear.address = 0x04020000ul;
    linear.pitch = 1280ul;
    linear.width = 640ul;
    linear.height = 480ul;
    state.target.pitch = 1280ul;
    v9x_ga102_push_init(&push, buffer, 128ul);
    CHECK(v9x_ga102_d3d_push_copy(&push, &linear, &state.target, 2ul, 2ul,
                                  640ul,
                                  480ul) == V9X_STATUS_OK);
    CHECK(once(&push, 3ul, 0x0230ul) == 0xe8ul);
    CHECK(once(&push, 3ul, 0x0234ul) == 1ul);
    CHECK(once(&push, 3ul, 0x0254ul) == 0x04020000ul);
    CHECK(once(&push, 3ul, 0x0200ul) == 0xe8ul);
    CHECK(once(&push, 3ul, 0x0204ul) == 0ul);
    CHECK(once(&push, 3ul, 0x0208ul) == 0x40ul);
    CHECK(once(&push, 3ul, 0x0214ul) == 1280ul);
    CHECK(once(&push, 3ul, 0x0224ul) == 0x10000000ul);
    CHECK(once(&push, 3ul, 0x08b8ul) == 640ul);
    CHECK(once(&push, 3ul, 0x08dcul) == 0ul);
    CHECK(v9x_ga102_d3d_push_copy(&push, &linear, &state.target, 3ul, 3ul,
                                  640ul,
                                  480ul) == V9X_STATUS_INVALID_ARGUMENT);
    CHECK(v9x_ga102_d3d_push_copy(&push, &linear, &state.target, 2ul, 2ul,
                                  641ul,
                                  480ul) == V9X_STATUS_INVALID_ARGUMENT);
    linear.address += 16ul;
    CHECK(v9x_ga102_d3d_push_copy(&push, &linear, &state.target, 2ul, 2ul,
                                  640ul,
                                  480ul) == V9X_STATUS_INVALID_ARGUMENT);

    /* Tiled to linear rows of 1600 bytes, 800x600's at 16 bits, which the
     * class refuses to write (3DMark 99 on M-Y594FB, 2026-12-28): every
     * second row in one go, then the others, whose first starts 64 bytes
     * past a multiple of 128. */
    linear.address = 0x040ea600ul;
    linear.pitch = 1600ul;
    linear.width = 800ul;
    linear.height = 599ul;
    state.target.width = 800ul;
    state.target.height = 599ul;
    state.target.pitch = 1600ul;
    v9x_ga102_push_init(&push, buffer, 128ul);
    CHECK(v9x_ga102_d3d_push_copy(&push, &state.target, &linear, 2ul, 2ul,
                                  800ul,
                                  599ul) == V9X_STATUS_OK);
    CHECK(value_of(&push, 3ul, 0x0214ul, &times) == 3200ul && times == 2ul);
    CHECK(value_of(&push, 3ul, 0x0218ul, &times) == 832ul && times == 2ul);
    CHECK(value_of(&push, 3ul, 0x021cul, &times) == 299ul && times == 2ul);
    CHECK(value_of(&push, 3ul, 0x0224ul, &times) == 0x040eac00ul &&
          times == 2ul);
    CHECK(value_of(&push, 3ul, 0x08b0ul, &times) == 32ul && times == 2ul);
    CHECK(value_of(&push, 3ul, 0x08bcul, &times) == 299ul && times == 2ul);
    CHECK(value_of(&push, 3ul, 0x08ccul, &times) == 2ul && times == 2ul);
    CHECK(value_of(&push, 3ul, 0x08dcul, &times) == 1ul && times == 2ul);
    /* Read, such a surface is taken as it is. */
    v9x_ga102_push_init(&push, buffer, 128ul);
    CHECK(v9x_ga102_d3d_push_copy(&push, &linear, &state.target, 2ul, 2ul,
                                  800ul,
                                  599ul) == V9X_STATUS_OK);
    CHECK(once(&push, 3ul, 0x0244ul) == 1600ul);
    CHECK(once(&push, 3ul, 0x08dcul) == 0ul);

    /* A 16-bit picture to a 32-bit screen: a format a side, the rows of the
     * screen its own. Narrowing is refused. */
    linear.address = 0x05000000ul;
    linear.pitch = 4096ul;
    linear.width = 1024ul;
    linear.height = 768ul;
    state.target.width = 1024ul;
    state.target.height = 768ul;
    state.target.pitch = 2048ul;
    v9x_ga102_push_init(&push, buffer, 128ul);
    CHECK(v9x_ga102_d3d_push_copy(&push, &state.target, &linear, 2ul, 4ul,
                                  1024ul, 768ul) == V9X_STATUS_OK);
    CHECK(once(&push, 3ul, 0x0230ul) == 0xe8ul);
    CHECK(once(&push, 3ul, 0x0244ul) == 2048ul);
    CHECK(once(&push, 3ul, 0x0200ul) == 0xcful);
    CHECK(once(&push, 3ul, 0x0214ul) == 4096ul);
    CHECK(once(&push, 3ul, 0x0224ul) == 0x05000000ul);
    CHECK(once(&push, 3ul, 0x08b8ul) == 1024ul);
    CHECK(v9x_ga102_d3d_push_copy(&push, &linear, &state.target, 4ul, 2ul,
                                  1024ul, 768ul) ==
          V9X_STATUS_INVALID_ARGUMENT);
    linear.pitch = 2048ul;
    CHECK(v9x_ga102_d3d_push_copy(&push, &state.target, &linear, 2ul, 4ul,
                                  1024ul, 768ul) ==
          V9X_STATUS_INVALID_ARGUMENT);
}

/* A card that is always behind: no piece may be handed out while a
 * submission that used the same bytes is unfinished, the numbers wrapping
 * on the way. */
static void test_stream(void)
{
    static v9x_u32 used[V9X_GA102_STREAM_BYTES / V9X_GA102_STREAM_ALIGN];
    struct v9x_ga102_stream stream;
    v9x_u32 completed = 0xffffff00ul;
    v9x_u32 offset = 0ul;
    v9x_u32 number = 0ul;
    v9x_u32 bytes;
    v9x_u32 index;
    v9x_u32 round;
    v9x_u32 answer;
    v9x_u32 waits = 0ul;

    CHECK(v9x_ga102_stream_done(5ul, 5ul));
    CHECK(v9x_ga102_stream_done(0xfffffffful, 3ul));
    CHECK(!v9x_ga102_stream_done(3ul, 0xfffffffful));

    for (index = 0ul; index < sizeof used / sizeof used[0]; ++index) {
        used[index] = completed;
    }
    v9x_ga102_stream_reset(&stream, completed);
    CHECK(v9x_ga102_stream_take(&stream, V9X_GA102_STREAM_SEGMENT + 1ul,
                                completed, &offset, &number) ==
          V9X_GA102_STREAM_TOO_BIG);
    for (round = 0ul; round < 4000ul; ++round) {
        /* Small pieces for a while, so the queue is what fills up. */
        bytes = round < 1200ul ? 100ul : (round * 7919ul) % 200000ul + 1ul;
        do {
            answer = v9x_ga102_stream_take(&stream, bytes, completed,
                                           &offset, &number);
            if (answer == V9X_GA102_STREAM_WAIT) {
                CHECK(!v9x_ga102_stream_done(number, completed));
                CHECK(v9x_ga102_stream_done(number, stream.submitted));
                completed = number;
                ++waits;
            }
        } while (answer == V9X_GA102_STREAM_WAIT);
        CHECK(answer == V9X_GA102_STREAM_OK);
        CHECK(offset % V9X_GA102_STREAM_ALIGN == 0ul);
        CHECK(offset + bytes <= V9X_GA102_STREAM_BYTES);
        CHECK(offset / V9X_GA102_STREAM_SEGMENT ==
              (offset + bytes - 1ul) / V9X_GA102_STREAM_SEGMENT);
        number = v9x_ga102_stream_note(&stream);
        CHECK(number == 0xffffff01ul + round);
        CHECK(number - completed <= V9X_GA102_STREAM_QUEUE);
        for (index = offset / V9X_GA102_STREAM_ALIGN;
             index * V9X_GA102_STREAM_ALIGN < offset + bytes; ++index) {
            CHECK(v9x_ga102_stream_done(used[index], completed));
            used[index] = number;
        }
    }
    CHECK(waits > 100ul);
}

unsigned int v9x_run_ga102_d3d_tests(void)
{
    test_stream();
    test_vertex();
    test_vertex_wide();
    test_store();
    test_cube();
    test_volume();
    test_pixel();
    test_layout();
    test_tables();
    test_draw();
    test_clear_colour();
    test_attributes();
    test_vertex_draw();
    test_float_target();
    test_wide_copy();
    test_slots();
    test_clear_copy();
    return failures;
}
