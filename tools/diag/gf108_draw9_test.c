/*
 * DirectX 9's draws on the GT 630, end to end on the build machine: the
 * driver's own d3d_gf108.c with DirectX 9 turned on, in front of a channel
 * that is only memory. What it submits is read back as the chip would read
 * it: the programs where the methods say they are, the constants bound to
 * each stage, each texture by the number the program fetches, the streams by
 * the attributes. Both programs then run in the model of the instructions
 * (tests\host\gf108_sh_sim.c), and what comes out is held to the shaders'
 * arithmetic done here.
 *
 * So it shows a constant, a table entry, a stream or a program in the wrong
 * place. It shows nothing of the chip: where the driver and the model are
 * wrong together it passes.
 *
 * scripts\build-gf108-channel-probe.ps1 -EngineTest builds and runs it.
 */
#include <math.h>
#include <stdio.h>
#include <string.h>

#define V9X_D3D_GF108_DX9 2
#include "d3d_gf108.c"
#include "gf108_sh_sim.h"

static unsigned int failures;
#define CHECK(e) do { if (!(e)) { \
    printf("FAIL line %u: %s\n", (unsigned int)__LINE__, #e); \
    ++failures; } } while (0)

/* ---- What the module asks of the rest of the driver. ---- */

static V9X_DD_SHARED shared;
V9X_DD_SHARED *v9x_hal = &shared;
int v9x_hal_tsc;

#define STREAM_AT   0x03c00000ul
#define CODE_AT     0x03e00000ul
#define REPORTS_AT  0x03f60000ul
#define HEAP_BYTES  0x00400000ul
static DWORD stream_memory[0x00200000ul / 4ul];
static DWORD code_memory[V9X_GF108_CODE_BYTES / 4ul];
static DWORD report_memory[V9X_GA102_3D_REPORTS_BYTES / 4ul];
static DWORD heap[HEAP_BYTES / 4ul];
static DWORD stream_next;
static DWORD generation = 1ul;
static DWORD submitted;
static DWORD completed;

static void chip(const v9x_u32 *words, v9x_u32 count);

int v9x_gf108_3d_possible(void) { return 1; }
int v9x_gf108_copies_done(void) { return 1; }
int v9x_gf108_3d_idle(void) { return 1; }
int v9x_gf108_3d_ready(DWORD *out)
{
    *out = generation;
    return 1;
}
int v9x_gf108_3d_take(DWORD bytes, volatile DWORD **memory, DWORD *address)
{
    bytes = (bytes + 255ul) & ~255ul;
    CHECK(bytes <= V9X_GA102_STREAM_SEGMENT);
    if (stream_next + bytes > sizeof stream_memory) {
        stream_next = 0ul;
    }
    *memory = stream_memory + stream_next / 4ul;
    *address = STREAM_AT + stream_next;
    /* What a draw forgets to write shows. */
    memset((void *)*memory, 0xcd, bytes);
    stream_next += bytes;
    return 1;
}
int v9x_gf108_3d_submit(volatile DWORD *memory, DWORD address,
                        struct v9x_ga102_push *push, int settle)
{
    (void)settle;
    CHECK(memory == stream_memory + (address - STREAM_AT) / 4ul);
    CHECK(push->overflow == 0ul);
    ++submitted;
    memcpy((void *)memory, push->words, push->count * 4ul);
    chip((const v9x_u32 *)memory, push->count);
    return 1;
}
volatile DWORD *v9x_gf108_3d_code(DWORD *address)
{
    *address = CODE_AT;
    return code_memory;
}
DWORD v9x_gf108_3d_last(void) { return submitted; }
int v9x_gf108_3d_reached(DWORD number) { return number <= completed; }
volatile DWORD *v9x_gf108_3d_reports(DWORD *address)
{
    *address = REPORTS_AT;
    return report_memory;
}

DWORD v9x_surface_offset(const V9X_DD_SURFACE_LCL *surface)
{
    return surface->lpGbl->fpVidMem - (DWORD)heap;
}
DWORD v9x_surface_sample_offset(const V9X_DD_SURFACE_LCL *surface)
{
    return v9x_surface_offset(surface);
}
void v9x_present_note_submission(void) { }
DWORD v9x_present_retiring_offset(void) { return V9X_D3D_GA102_NONE; }
int v9x_flip_pending(void) { return 0; }
int v9x_flip_wait_done(void) { return 1; }
DWORD v9x_d3d_depth_bytes_per_pixel(const V9X_DD_SURFACE_LCL *surface)
{
    (void)surface;
    return 4ul;
}
DWORD v9x_d3d_place_chain(V9X_DDHAL_CREATESURFACEDATA *data, DWORD align,
                          DWORD bytes, const v9x_u32 *offsets,
                          const v9x_u32 *pitches, DWORD *base_out)
{
    (void)data; (void)align; (void)bytes; (void)offsets; (void)pitches;
    (void)base_out;
    return 1ul;
}
DWORD v9x_d3d_place_each(V9X_DDHAL_CREATESURFACEDATA *data, DWORD align,
                         const v9x_u32 *pitches, const v9x_u32 *rows)
{
    (void)data; (void)align; (void)pitches; (void)rows;
    return 1ul;
}
int v9x_d3d_place_release(V9X_DDHAL_DESTROYSURFACEDATA *data, DWORD align)
{
    (void)data; (void)align;
    return 1;
}

/* ---- The chip's side. ---- */

static v9x_u32 value[0x1000];
/* The constant buffer each stage has, and how long. */
static v9x_u32 bound[2];
static v9x_u32 bound_bytes[2];
static v9x_u32 header_of[16];
static v9x_u32 sampler_of[16];
static v9x_u32 draws;
static v9x_u32 drawn_count;
static v9x_u32 drawn_indexed;
/* What was copied where by the 2D class: a texture's tiled copy. */
static v9x_u32 copied_from[64];
static v9x_u32 copied_to[64];
static v9x_u32 copies;
/* The state as a draw found it. */
static v9x_u32 at_draw[0x1000];
static DWORD counting;
static DWORD pixels_seen;

static const DWORD *memory_at(v9x_u32 address)
{
    CHECK(address >= STREAM_AT &&
          address < STREAM_AT + sizeof stream_memory);
    return stream_memory + (address - STREAM_AT) / 4ul;
}

static void method_sent(v9x_u32 method, v9x_u32 word)
{
    value[method / 4ul] = word;
    switch (method) {
    case 0x2410ul:
    case 0x2490ul:
        bound[method == 0x2490ul ? 1 : 0] = value[0x2388ul / 4ul];
        bound_bytes[method == 0x2490ul ? 1 : 0] = value[0x2380ul / 4ul];
        break;
    case 0x2484ul:
        header_of[(word >> 1) & 15ul] = word >> 9;
        break;
    case 0x2480ul:
        sampler_of[(word >> 4) & 15ul] = word >> 12;
        break;
    case 0x0d78ul:
    case 0x17e0ul:
        ++draws;
        drawn_count = word;
        drawn_indexed = method == 0x17e0ul ? 1ul : 0ul;
        memcpy(at_draw, value, sizeof value);
        if (counting != 0ul) {
            pixels_seen += 100ul;
        }
        break;
    case 0x1514ul:
        counting = word;
        break;
    case 0x1b0cul:
        /* The count is the second of a report's four words. */
        if (word == 0x0100f002ul) {
            report_memory[(value[0x1b04ul / 4ul] - REPORTS_AT) / 4ul + 1ul] =
                pixels_seen;
        }
        break;
    default:
        break;
    }
}

static void chip(const v9x_u32 *words, v9x_u32 count)
{
    static v9x_u32 flat[0x1000];
    v9x_u32 at = 0ul;
    v9x_u32 left;
    v9x_u32 kind;
    v9x_u32 channel;
    v9x_u32 method;

    while (at < count) {
        kind = words[at] >> 29;
        left = (words[at] >> 16) & 0x1ffful;
        channel = (words[at] >> 13) & 7ul;
        method = (words[at] & 0x1ffful) * 4ul;
        ++at;
        CHECK(kind == 1ul || kind == 3ul);
        for (; left != 0ul && at < count; --left, ++at) {
            if (channel == 3ul) {
                flat[method / 4ul] = words[at];
                if (method == 0x08dcul && copies < 64ul) {
                    copied_from[copies] = flat[0x0254ul / 4ul];
                    copied_to[copies] = flat[0x0224ul / 4ul];
                    ++copies;
                }
            } else {
                method_sent(method, words[at]);
            }
            method += kind == 1ul ? 4ul : 0ul;
        }
    }
}

/* ---- The textures. ---- */

#define TEXTURES 16ul
static V9X_DD_SURFACE_GBL texture_gbl[TEXTURES];
static V9X_DD_SURFACE_LCL texture_lcl[TEXTURES];

static v9x_u32 texture_address(v9x_u32 n)
{
    return 0x00100000ul + n * 0x10000ul;
}

static void make_textures(void)
{
    v9x_u32 n;

    for (n = 0ul; n < TEXTURES; ++n) {
        memset(&texture_gbl[n], 0, sizeof texture_gbl[n]);
        memset(&texture_lcl[n], 0, sizeof texture_lcl[n]);
        texture_gbl[n].fpVidMem = (DWORD)heap + texture_address(n);
        texture_gbl[n].lPitch = 256l;
        texture_gbl[n].wWidth = (WORD)(64u >> (n & 1u));
        texture_gbl[n].wHeight = 32u;
        texture_gbl[n].ddpfSurface.dwFlags = V9X_DDPF_RGB |
                                             V9X_DDPF_ALPHAPIXELS;
        texture_gbl[n].ddpfSurface.dwRGBBitCount = 32ul;
        texture_gbl[n].ddpfSurface.dwRBitMask = 0x00ff0000ul;
        texture_gbl[n].ddpfSurface.dwGBitMask = 0x0000ff00ul;
        texture_gbl[n].ddpfSurface.dwBBitMask = 0x000000fful;
        texture_gbl[n].ddpfSurface.dwRGBAlphaBitMask = 0xff000000ul;
        texture_lcl[n].lpGbl = &texture_gbl[n];
        texture_lcl[n].dwFlags = V9X_DDRAWISURF_HASPIXELFORMAT;
        texture_lcl[n].ddsCaps = V9X_DDSCAPS_TEXTURE |
                                 V9X_DDSCAPS_VIDEOMEMORY;
    }
}

static void bind(V9X_R3D_TEXTURE *to, v9x_u32 n)
{
    memset(to, 0, sizeof *to);
    to->object = &texture_lcl[n];
    to->min_filter = V9X_R3D_FILTER_LINEAR;
    to->mag_filter = V9X_R3D_FILTER_NEAREST;
    to->address = V9X_R3D_ADDRESS_WRAP;
    /* So that samplers differ as the textures do. */
    to->address_u = n % 3ul + 1ul;
    to->address_v = V9X_R3D_ADDRESS_CLAMP;
}

/* What texture n gives at u, v. */
static float texel_of(v9x_u32 n, float u, float v, v9x_u32 c)
{
    return (float)(long)n * 0.0625f + u * 0.25f + v * 0.125f +
           (float)(long)c * 0.03125f;
}

/* The one whose memory, or whose copy's, the program's texture number leads
 * to. */
static v9x_u32 texture_by_number(v9x_u32 number)
{
    const DWORD *header = memory_at(at_draw[0x1578ul / 4ul]) +
                          header_of[number & 15ul] * 8ul;
    const DWORD *sampler = memory_at(at_draw[0x1560ul / 4ul]) +
                           sampler_of[number & 15ul] * 8ul;
    v9x_u32 address = header[1];
    v9x_u32 at;
    v9x_u32 n;

    CHECK(header_of[number & 15ul] <= at_draw[0x157cul / 4ul]);
    /* A number past what the stage may have reads black on the card (boot 7
     * of M-5F8HGW, sampler 15). */
    CHECK(number < (1ul << (at_draw[0x2240ul / 4ul] & 15ul)) &&
          number < (1ul << ((at_draw[0x2240ul / 4ul] >> 4) & 15ul)));
    for (at = copies; at-- != 0ul;) {
        if (copied_to[at] == address) {
            address = copied_from[at];
            break;
        }
    }
    for (n = 0ul; n < TEXTURES; ++n) {
        if (address == texture_address(n)) {
            CHECK((header[4] & 0xfffful) == texture_gbl[n].wWidth &&
                  (header[5] & 0xfffful) == texture_gbl[n].wHeight);
            CHECK((sampler[0] & 7ul) ==
                  (n % 3ul == 0ul ? 0ul : n % 3ul == 1ul ? 1ul : 2ul));
            return n;
        }
    }
    printf("FAIL texture number %lu leads to %08lx\n",
           (unsigned long)number, (unsigned long)address);
    ++failures;
    return 0ul;
}

static v9x_u32 fetched;

static void texel(v9x_u32 handle, v9x_u32 shape, v9x_u32 lod,
                  const float *coords, float rgba[4])
{
    v9x_u32 n = texture_by_number(handle);
    v9x_u32 c;

    CHECK(shape == V9X_GA102_SH_TEX_2D && lod == V9X_GA102_SH_LOD_AUTO);
    fetched |= 1ul << n;
    for (c = 0ul; c < 4ul; ++c) {
        rgba[c] = texel_of(n, coords[0], coords[1], c);
    }
}

/* ---- A vertex, and a pixel at it. ---- */

static float as_float(v9x_u32 bits)
{
    float f;

    memcpy(&f, &bits, 4u);
    return f;
}

static v9x_u32 as_bits(float f)
{
    v9x_u32 bits;

    memcpy(&bits, &f, 4u);
    return bits;
}

static void load_constants(struct ga102_sim *sim, int stage)
{
    v9x_u32 words = bound_bytes[stage] / 4ul;

    CHECK((bound[stage] & 255ul) == 0ul && (bound_bytes[stage] & 255ul) ==
          0ul);
    CHECK(words <= GA102_SIM_CONSTANTS);
    memcpy(sim->c, memory_at(bound[stage]), words * 4ul);
    sim->c_words = words;
}

static void run_program(struct ga102_sim *sim, v9x_u32 pipeline)
{
    const v9x_u32 *code = (const v9x_u32 *)code_memory +
                          at_draw[pipeline / 4ul + 1ul] / 4ul;
    v9x_u32 count = 0ul;
    v9x_u32 at = V9X_GA102_SPH_WORDS;

    CHECK((at_draw[pipeline / 4ul + 1ul] & 63ul) == 0ul);
    while (at < 32768ul && !(code[at] == 0x00001de7ul &&
                             code[at + 1ul] == 0x80000000ul)) {
        at += 2ul;
    }
    count = at + 2ul - V9X_GA102_SPH_WORDS;
    if (!gf108_sim_run(sim, code + V9X_GA102_SPH_WORDS, count, texel)) {
        printf("FAIL the model stopped at %lu: %s\n",
               (unsigned long)sim->error_at, sim->error);
        ++failures;
    }
}

/* Vertex number, as the attributes fetch it, through the vertex program. */
static void run_vertex(struct ga102_sim *sim, v9x_u32 number)
{
    v9x_u32 n;
    v9x_u32 c;
    v9x_u32 word;
    v9x_u32 stream;
    v9x_u32 at;
    v9x_u32 type;
    const DWORD *from;

    if (drawn_indexed != 0ul) {
        from = memory_at(at_draw[0x17ccul / 4ul] & ~3ul);
        CHECK(at_draw[0x17d4ul / 4ul] ==
              at_draw[0x17ccul / 4ul] + drawn_count * 2ul - 1ul);
        number = (from[number / 2ul] >> ((number & 1ul) * 16ul)) & 0xfffful;
    }
    memset(sim, 0, sizeof *sim);
    for (n = 0ul; n < 16ul; ++n) {
        word = at_draw[0x1160ul / 4ul + n];
        sim->in[V9X_GA102_ATTR_GENERIC(n) / 4ul + 3ul] = as_bits(1.0f);
        if ((word & 0x40ul) != 0ul) {
            continue;
        }
        stream = word & 31ul;
        CHECK((at_draw[0x1c00ul / 4ul + stream * 4ul] & 0x1000ul) != 0ul);
        at = at_draw[0x1c08ul / 4ul + stream * 4ul] +
             number * (at_draw[0x1c00ul / 4ul + stream * 4ul] & 0xffful) +
             ((word >> 7) & 0x3ffful);
        type = word & 0x3fe00000ul;
        CHECK(at + (type == 0x38200000ul ? 15ul : 3ul) <=
              at_draw[0x1f04ul / 4ul + stream * 2ul]);
        from = memory_at(at);
        for (c = 0ul; c < 4ul; ++c) {
            if (type == 0x38200000ul ||
                (type == 0x38400000ul && c < 3ul) ||
                (type == 0x38800000ul && c < 2ul)) {
                sim->in[V9X_GA102_ATTR_GENERIC(n) / 4ul + c] = from[c];
            } else if (type == 0x11400000ul) {
                sim->in[V9X_GA102_ATTR_GENERIC(n) / 4ul + c] = as_bits(
                    (float)(long)((from[0] >> (c == 3ul ? 24ul :
                                               16ul - c * 8ul)) & 255ul) /
                    255.0f);
            } else if (type != 0x38400000ul && type != 0x38800000ul) {
                printf("FAIL attribute %lu is %08lx\n", (unsigned long)n,
                       (unsigned long)word);
                ++failures;
            }
        }
    }
    load_constants(sim, 0);
    run_program(sim, 0x2040ul);
}

/* The pixel right at a vertex: its varyings are the vertex's. */
static void run_pixel(struct ga102_sim *pixel, const struct ga102_sim *vertex)
{
    float over = 1.0f / as_float(vertex->out[0x7cul / 4ul]);
    v9x_u32 at;

    memset(pixel, 0xcc, sizeof *pixel);
    pixel->killed = 0;
    memset(pixel->in_read, 0, sizeof pixel->in_read);
    pixel->in[0x7cul / 4ul] = as_bits(over);
    for (at = 0x80ul / 4ul; at < 0x130ul / 4ul; ++at) {
        pixel->in[at] = as_bits(as_float(vertex->out[at]) * over);
    }
    fetched = 0ul;
    load_constants(pixel, 1);
    run_program(pixel, 0x2140ul);
    /* Nothing is read that the vertex program does not give. */
    for (at = 0x80ul / 4ul; at < 0x130ul / 4ul; ++at) {
        CHECK(pixel->in_read[at] == 0ul || vertex->out_written[at] != 0ul);
    }
}

static int near_to(float a, float b)
{
    return fabs((double)a - (double)b) < 1.0e-4;
}

/* ---- The shaders. ---- */

#define OP(op, length) ((v9x_u32)(op) | ((v9x_u32)(length) << 24))
#define FILE_BITS(file) ((((v9x_u32)(file) & 7ul) << 28) | \
                         (((v9x_u32)(file) >> 3) << 11))
#define DST(file, n, mask) (0x80000000ul | FILE_BITS(file) | \
                            ((v9x_u32)(mask) << 16) | (v9x_u32)(n))
#define SRC(file, n) (0x80000000ul | FILE_BITS(file) | 0x00e40000ul | \
                      (v9x_u32)(n))
#define END 0x0000fffful

typedef struct shader {
    V9X_SM_PROGRAM program;
    V9X_SM_INST inst[64];
    v9x_u32 token[256];
    v9x_u32 used;
} SHADER;

static void put(SHADER *s, v9x_u32 word)
{
    s->token[s->used++] = word;
}

static void parse(SHADER *s)
{
    v9x_u32 where;

    put(s, END);
    memset(&s->program, 0, sizeof s->program);
    s->program.inst = s->inst;
    s->program.room = 64ul;
    CHECK(v9x_sm_parse(s->token, s->used, &s->program, &where) == V9X_SM_OK);
}

/* ps_2_0: every sampler of mask, each by t(n & 7), added up; times v0, plus
 * c31. */
static void make_pixel(SHADER *s, v9x_u32 version, v9x_u32 mask)
{
    v9x_u32 n;
    v9x_u32 first = 1ul;

    s->used = 0ul;
    put(s, version);
    put(s, OP(V9X_SM_OP_DCL, 2ul));
    put(s, 0x80000000ul);
    put(s, DST(V9X_SM_FILE_INPUT, 0ul, 15ul));
    for (n = 0ul; n < 8ul; ++n) {
        put(s, OP(V9X_SM_OP_DCL, 2ul));
        put(s, 0x80000000ul);
        put(s, DST(V9X_SM_FILE_TEXTURE, n, 15ul));
    }
    for (n = 0ul; n < 16ul; ++n) {
        if ((mask & (1ul << n)) != 0ul) {
            put(s, OP(V9X_SM_OP_DCL, 2ul));
            put(s, 0x90000000ul);
            put(s, DST(V9X_SM_FILE_SAMPLER, n, 15ul));
        }
    }
    for (n = 0ul; n < 16ul; ++n) {
        if ((mask & (1ul << n)) == 0ul) {
            continue;
        }
        put(s, OP(V9X_SM_OP_TEX, 3ul));
        put(s, DST(V9X_SM_FILE_TEMP, first != 0ul ? 0ul : 1ul, 15ul));
        put(s, SRC(V9X_SM_FILE_TEXTURE, n & 7ul));
        put(s, SRC(V9X_SM_FILE_SAMPLER, n));
        if (first == 0ul) {
            put(s, OP(V9X_SM_OP_ADD, 3ul));
            put(s, DST(V9X_SM_FILE_TEMP, 0ul, 15ul));
            put(s, SRC(V9X_SM_FILE_TEMP, 0ul));
            put(s, SRC(V9X_SM_FILE_TEMP, 1ul));
        }
        first = 0ul;
    }
    put(s, OP(V9X_SM_OP_MAD, 4ul));
    put(s, DST(V9X_SM_FILE_TEMP, 0ul, 15ul));
    put(s, SRC(V9X_SM_FILE_TEMP, 0ul));
    put(s, SRC(V9X_SM_FILE_INPUT, 0ul));
    put(s, SRC(V9X_SM_FILE_CONST, 31ul));
    put(s, OP(V9X_SM_OP_MOV, 2ul));
    put(s, DST(V9X_SM_FILE_COLOROUT, 0ul, 15ul));
    put(s, SRC(V9X_SM_FILE_TEMP, 0ul));
    parse(s);
}

static float constant[256][4];
static v9x_s32 ints[16][4];
static v9x_u32 bools[16];

static void expect_pixel(const struct ga102_sim *sim, v9x_u32 mask,
                         const float *colour, const float (*set)[4])
{
    float sum;
    v9x_u32 n;
    v9x_u32 c;

    CHECK(fetched == mask);
    for (c = 0ul; c < 4ul; ++c) {
        sum = 0.0f;
        for (n = 0ul; n < 16ul; ++n) {
            if ((mask & (1ul << n)) != 0ul) {
                sum += texel_of(n, set[n & 7ul][0], set[n & 7ul][1], c);
            }
        }
        sum = sum * colour[c] + constant[31][c];
        if (!near_to(gf108_sim_reg(sim, c), sum)) {
            printf("FAIL channel %lu is %g, not %g\n", (unsigned long)c,
                   (double)gf108_sim_reg(sim, c), (double)sum);
            ++failures;
        }
    }
}

static void base_draw(V9X_R3D_DRAW *draw, V9X_R3D_SHADER9 *shader,
                      SHADER *pixel, v9x_u32 mask, v9x_u32 serial)
{
    v9x_u32 n;

    memset(draw, 0, sizeof *draw);
    draw->target.offset = 0ul;
    draw->target.pitch = 2560ul;
    draw->target.width = 640ul;
    draw->target.height = 480ul;
    draw->target.format = V9X_R3D_FORMAT_XRGB8888;
    draw->shade_mode = V9X_R3D_SHADE_GOURAUD;
    draw->centre_offset = 0.5f;
    memset(shader, 0, sizeof *shader);
    shader->program = &pixel->program;
    shader->serial = serial;
    shader->constants = (const float (*)[4])constant;
    shader->ints = (const v9x_s32 (*)[4])ints;
    shader->bools = bools;
    for (n = 0ul; n < 16ul; ++n) {
        if ((mask & (1ul << n)) != 0ul) {
            bind(&shader->texture[n], n);
        }
    }
}

/* Transformed vertices, wide: position, v0, v1, t0 to t7, fog. */
static void test_wide(const V9X_D3D_ENGINE_OPS *ops, v9x_u32 mask,
                      v9x_u32 serial)
{
    static SHADER pixel;
    static struct ga102_sim vertex;
    static struct ga102_sim sim;
    static float corner[3][V9X_R3D_SHADER9_FLOATS];
    V9X_R3D_DRAW draw;
    V9X_R3D_SHADER9 shader;
    v9x_u32 v;
    v9x_u32 n;

    make_pixel(&pixel, 0xffff0200ul, mask);
    base_draw(&draw, &shader, &pixel, mask, serial);
    for (v = 0ul; v < 3ul; ++v) {
        for (n = 0ul; n < V9X_R3D_SHADER9_FLOATS; ++n) {
            corner[v][n] = (float)(long)((n * 5ul + v * 3ul) % 32ul) *
                           0.03125f;
        }
        corner[v][0] = 100.0f + 50.0f * (float)(long)v;
        corner[v][1] = 200.0f;
        corner[v][2] = 0.5f;
        corner[v][3] = 0.5f + 0.25f * (float)(long)v;
    }
    draws = 0ul;
    CHECK(ops->draw_shader9(&draw, &shader, &corner[0][0], 1ul) == 1);
    CHECK(draws == 1ul && drawn_count == 3ul && drawn_indexed == 0ul);
    for (v = 0ul; v < 3ul; ++v) {
        run_vertex(&vertex, v);
        CHECK(near_to(as_float(vertex.out[0x7cul / 4ul]),
                      1.0f / corner[v][3]));
        CHECK(near_to(as_float(vertex.out[0x70ul / 4ul]) * corner[v][3],
                      (corner[v][0] + 0.5f) / 320.0f - 1.0f));
        run_pixel(&sim, &vertex);
        expect_pixel(&sim, mask, &corner[v][4],
                     (const float (*)[4])&corner[v][12]);
    }
}

/* ---- Vertices the chip transforms. ---- */

typedef struct vertex {
    float position[3];
    DWORD colour;
} VERTEX;

/* vs_2_0: the position by c4 to c7, its colour times c200, the second
 * stream's coordinates in every set, set n plus c8 + n. */
static void make_vertex(SHADER *s)
{
    static const v9x_u32 dcl[3] = { 0ul, 10ul, 5ul };
    v9x_u32 n;

    s->used = 0ul;
    put(s, 0xfffe0200ul);
    for (n = 0ul; n < 3ul; ++n) {
        put(s, OP(V9X_SM_OP_DCL, 2ul));
        put(s, 0x80000000ul | dcl[n]);
        put(s, DST(V9X_SM_FILE_INPUT, n, 15ul));
    }
    put(s, OP(V9X_SM_OP_M4X4, 3ul));
    put(s, DST(V9X_SM_FILE_RASTOUT, 0ul, 15ul));
    put(s, SRC(V9X_SM_FILE_INPUT, 0ul));
    put(s, SRC(V9X_SM_FILE_CONST, 4ul));
    put(s, OP(V9X_SM_OP_MUL, 3ul));
    put(s, DST(V9X_SM_FILE_ATTROUT, 0ul, 15ul));
    put(s, SRC(V9X_SM_FILE_INPUT, 1ul));
    put(s, SRC(V9X_SM_FILE_CONST, 200ul));
    for (n = 0ul; n < 8ul; ++n) {
        put(s, OP(V9X_SM_OP_ADD, 3ul));
        put(s, DST(6ul, n, 15ul));
        put(s, SRC(V9X_SM_FILE_INPUT, 2ul));
        put(s, SRC(V9X_SM_FILE_CONST, 8ul + n));
    }
    parse(s);
}

static void test_fetched(const V9X_D3D_ENGINE_OPS *ops, v9x_u32 mask,
                         v9x_u32 planes, v9x_u32 fog)
{
    static const v9x_u16 index[5] = { 4u, 1u, 3u, 0u, 2u };
    static SHADER pixel;
    static SHADER transform;
    static struct ga102_sim vertex;
    static struct ga102_sim sim;
    VERTEX corner[5];
    float sets[5][2];
    float colour[4];
    float set[8][4];
    float clip[4];
    V9X_R3D_DRAW draw;
    V9X_R3D_SHADER9 shader;
    static V9X_D3D_VS9 vs;
    v9x_u32 i;
    v9x_u32 v;
    v9x_u32 n;
    v9x_u32 c;
    float sum;

    make_vertex(&transform);
    make_pixel(&pixel, 0xffff0200ul, mask);
    base_draw(&draw, &shader, &pixel, mask, 900ul + planes);
    for (v = 0ul; v < 5ul; ++v) {
        corner[v].position[0] = (float)(long)v * 0.25f - 0.5f;
        corner[v].position[1] = 0.25f;
        corner[v].position[2] = 0.125f * (float)(long)v;
        corner[v].colour = 0xff204080ul + v * 0x00101010ul;
        sets[v][0] = 0.0625f * (float)(long)v;
        sets[v][1] = 0.5f;
    }
    memset(&vs, 0, sizeof vs);
    vs.program = &transform.program;
    vs.owner = &transform;
    vs.serial = 77ul;
    vs.inputs.inputs = 7ul;
    vs.inputs.type[0] = 2ul;                    /* FLOAT3 */
    vs.inputs.type[1] = 4ul;                    /* D3DCOLOR */
    vs.inputs.offset[1] = 12ul;
    vs.inputs.type[2] = 1ul;                    /* FLOAT2 */
    vs.inputs.stream[2] = 5ul;
    vs.stream_data[0] = (const v9x_u8 *)corner;
    vs.stream_bytes[0] = sizeof corner;
    vs.stream_stride[0] = sizeof corner[0];
    vs.stream_data[5] = (const v9x_u8 *)sets;
    vs.stream_bytes[5] = sizeof sets;
    vs.stream_stride[5] = sizeof sets[0];
    vs.vertex_count = 5ul;
    vs.indices = index;
    vs.index_count = 5ul;
    vs.primitive = V9X_D3DPT_TRIANGLESTRIP;
    vs.constants = (const v9x_u32 (*)[4])constant;
    vs.viewport[2] = 640.0f;
    vs.viewport[3] = 480.0f;
    vs.viewport[5] = 1.0f;
    vs.vport_rect[2] = 640ul;
    vs.vport_rect[3] = 480ul;
    vs.cull = V9X_D3D_VS9_CULL_NONE;
    vs.z_clip = 1ul;
    vs.planes = planes;
    vs.fog = fog;
    vs.fog_fig[0] = 0.75f;
    vs.fog_fig[1] = -0.25f;
    for (n = 0ul; n < planes; ++n) {
        for (c = 0ul; c < 4ul; ++c) {
            vs.plane[n][c] = 0.25f * (float)(long)(n + c) - 0.5f;
        }
    }
    draws = 0ul;
    CHECK(ops->draw_shader9_vs(&draw, &shader, &vs) == 1);
    CHECK(draws == 1ul && drawn_count == 5ul && drawn_indexed == 1ul);
    CHECK(at_draw[0x1510ul / 4ul] == (1ul << planes) - 1ul);
    CHECK(at_draw[0x1618ul / 4ul] == 5ul);
    for (i = 0ul; i < 5ul; ++i) {
        v = index[i];
        run_vertex(&vertex, i);
        for (c = 0ul; c < 4ul; ++c) {
            clip[c] = corner[v].position[0] * constant[4ul + c][0] +
                      corner[v].position[1] * constant[4ul + c][1] +
                      corner[v].position[2] * constant[4ul + c][2] +
                      constant[4ul + c][3];
            CHECK(near_to(as_float(vertex.out[0x70ul / 4ul + c]), clip[c]));
            colour[c] = (float)(long)((corner[v].colour >>
                            (c == 3ul ? 24ul : 16ul - c * 8ul)) & 255ul) /
                        255.0f * constant[200][c];
            /* An output colour is held to 0 to 1. */
            colour[c] = colour[c] > 1.0f ? 1.0f : colour[c] < 0.0f ? 0.0f :
                                                  colour[c];
        }
        for (n = 0ul; n < planes; ++n) {
            sum = 0.0f;
            for (c = 0ul; c < 4ul; ++c) {
                sum += clip[c] * vs.plane[n][c];
            }
            CHECK(near_to(as_float(vertex.out[
                              V9X_GA102_VS_ATTR_DISTANCE / 4ul + n]), sum));
        }
        for (n = 0ul; n < 8ul; ++n) {
            set[n][0] = sets[v][0] + constant[8ul + n][0];
            set[n][1] = sets[v][1] + constant[8ul + n][1];
        }
        run_pixel(&sim, &vertex);
        expect_pixel(&sim, mask, colour, (const float (*)[4])set);
    }
}

/* ---- The rest. ---- */

static void test_queries(const V9X_D3D_ENGINE_OPS *ops)
{
    DWORD first;
    DWORD end;
    v9x_u32 pixels = 0ul;

    /* Two at once, the second inside the first. */
    CHECK(ops->query_mark(3ul, 0, 0) != 0ul);
    test_wide(ops, 1ul, 5ul);
    CHECK(ops->query_mark(9ul, 0, 0) != 0ul);
    test_wide(ops, 1ul, 5ul);
    first = ops->query_mark(9ul, 1, 0);
    test_wide(ops, 1ul, 5ul);
    end = ops->query_mark(3ul, 1, 1);
    CHECK(first != 0ul && end > first && counting == 0ul);
    completed = first - 1ul;
    CHECK(ops->query_read(9ul, first, &pixels) == 0);
    completed = first;
    CHECK(ops->query_read(9ul, first, &pixels) == 1 && pixels == 100ul);
    CHECK(ops->query_read(3ul, end, &pixels) == 0);
    completed = end;
    CHECK(ops->query_read(3ul, end, &pixels) == 1 && pixels == 300ul);
}

/* A 3.0 shader is refused and counted, and nothing of it is drawn. */
static void test_refused(const V9X_D3D_ENGINE_OPS *ops)
{
    static SHADER s;
    static float corner[3][V9X_R3D_SHADER9_FLOATS];
    V9X_R3D_DRAW draw;
    V9X_R3D_SHADER9 shader;
    DWORD counted;
    v9x_u32 v;

    s.used = 0ul;
    put(&s, 0xffff0300ul);
    put(&s, OP(V9X_SM_OP_MOV, 2ul));
    put(&s, DST(V9X_SM_FILE_COLOROUT, 0ul, 15ul));
    put(&s, SRC(V9X_SM_FILE_CONST, 0ul));
    parse(&s);
    base_draw(&draw, &shader, &s, 0ul, 99ul);
    for (v = 0ul; v < 3ul; ++v) {
        corner[v][0] = (float)(long)(v * 10ul);
        corner[v][3] = 1.0f;
    }
    counted = shared.d3d_diagnostics.m64_policy_counts[
        V9X_D3D_GA102_REFUSE_PROGRAMS];
    draws = 0ul;
    CHECK(ops->draw_shader9(&draw, &shader, &corner[0][0], 1ul) == 0);
    CHECK(draws == 0ul);
    CHECK(shared.d3d_diagnostics.m64_policy_counts[
              V9X_D3D_GA102_REFUSE_PROGRAMS] == counted + 1ul);
}

int main(void)
{
    const V9X_D3D_ENGINE_OPS *ops = &v9x_d3d_engine_gf108;
    v9x_u32 n;
    v9x_u32 c;

    shared.fb.flags = V9X_DD_FB_VALID;
    shared.fb.linear_base = (DWORD)heap;
    shared.fb.vram_bytes = HEAP_BYTES;
    shared.engine.flags = V9X_DD_ENGINE_VALID;
    shared.engine.engine_type = V9X_DD_ENGINE_TYPE_GF100;
    for (n = 0ul; n < 256ul; ++n) {
        for (c = 0ul; c < 4ul; ++c) {
            constant[n][c] = (float)(long)((n * 7ul + c * 3ul) % 16ul) *
                             0.0625f;
        }
    }
    constant[7][3] = 1.5f;
    /* As the engine's own start leaves them (gf108_gr_lists.c, 1160h). */
    for (n = 0ul; n < 32ul; ++n) {
        value[0x1160ul / 4ul + n] = 0x25e00040ul;
    }
    /* And each stage's textures: four (2200h). */
    for (n = 0ul; n < 5ul; ++n) {
        value[0x2200ul / 4ul + n * 4ul] = 0x22ul;
    }
    make_textures();

    CHECK(ops->ddi9 == 1ul && ops->draw_shader9 != 0 &&
          ops->draw_shader9_vs != 0 && ops->query_mark != 0);
    CHECK((ops->limits->dx9_features & V9X_D3D_DX9_PS30) == 0ul);
    CHECK(v9x_d3d_engine_gf108_waiting.ddi9 == 0ul &&
          v9x_d3d_engine_gf108_waiting.draw_shader9 == 0 &&
          v9x_d3d_engine_gf108_waiting.limits->dx9_features == 0ul);

    test_wide(ops, 0x0001ul, 1ul);
    test_wide(ops, 0xfffful, 2ul);
    test_wide(ops, 0x8104ul, 3ul);
    /* The first one's program again, among the others'. */
    test_wide(ops, 0x0001ul, 1ul);
    test_fetched(ops, 0x0021ul, 0ul, 0ul);
    test_fetched(ops, 0xfffful, 6ul, 0ul);
    /* Fog by the vertex program has figures, a row before the planes'. */
    test_fetched(ops, 0x0003ul, 3ul, V9X_GA102_VS_FOG_LINEAR);
    test_wide(ops, 0x8001ul, 4ul);
    /* A new channel: every program is put there again. */
    ++generation;
    memset(code_memory, 0, sizeof code_memory);
    test_fetched(ops, 0x8001ul, 2ul, 0ul);
    test_wide(ops, 0x0101ul, 6ul);
    test_queries(ops);
    test_refused(ops);
    for (n = 0ul; n < 20ul; ++n) {
        if (shared.d3d_diagnostics.m64_policy_counts[n] !=
            (n == V9X_D3D_GA102_REFUSE_PROGRAMS ? 1ul : 0ul)) {
            printf("FAIL %lu draws refused for reason %lu\n",
                   (unsigned long)
                       shared.d3d_diagnostics.m64_policy_counts[n],
                   (unsigned long)n);
            ++failures;
        }
    }
    printf("%s: DirectX 9 draws, %lu submissions, %u failures\n",
           failures == 0u ? "PASS" : "FAIL", (unsigned long)submitted,
           failures);
    return failures == 0u ? 0 : 1;
}
