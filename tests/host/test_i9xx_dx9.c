/*
 * DirectX 9's states on Gen3: the passes over a built block and the packets
 * ahead of it (src\chipsets\intel\i9xx_dx9.c), the decoder's licence for
 * them, Direct3D's values in the part's terms and the volume layouts
 * (src\display32\d3d\d3d_i9xx_dx9.c). Expected words are written out from
 * Mesa's i915_reg.h, not taken from the code under test.
 */
#include <stdio.h>
#include <string.h>

#include "../../src/display32/d3d/d3d_i9xx_dx9.h"
#include "velocity9x/intel_gma.h"
#include "velocity9x/i9xx_vbuf.h"
#include "velocity9x/i9xx_fs.h"

static unsigned int failures;

#define CHECK(condition) \
    do { \
        if (!(condition)) { \
            printf("FAIL: %s:%d: %s\n", __FILE__, __LINE__, #condition); \
            ++failures; \
        } \
    } while (0)

#define TARGET  0x00200000ul
#define DEPTH   0x00400000ul
#define MAP     0x00300000ul
#define PITCH   1024ul
#define WIDTH   512ul
#define HEIGHT  384ul
#define ONE     0x3f800000ul
#define HALF    0x3f000000ul
#define ROOM    600ul

struct dx9_case {
    struct v9x_i9xx_dx9_state state;
    struct v9x_i9xx_dx9_sampler samplers[V9X_I9XX_SHADER_STAGES];
    struct v9x_i9xx_decode_limits limits;
    struct v9x_i9xx_texture map;
    v9x_u32 blend_src;
    v9x_u32 blend_dst;
    v9x_u32 depthed;
    v9x_u32 textured;
    v9x_u32 stream[ROOM];
    v9x_u32 dwords;
    v9x_u32 packets_at;
    v9x_u32 load_at;        /* the S2..S6 header */
};

static void begin(struct dx9_case *c)
{
    memset(c, 0, sizeof(*c));
    c->map.offset = MAP;
    c->map.width = 64ul;
    c->map.height = 32ul;
    c->map.pitch = 128ul;
    c->map.format = V9X_I9XX_MAPSURF_16BIT_RGB565;
    c->map.wrap = V9X_I9XX_ADDRESS_CLAMP;
    c->map.mag_linear = 1ul;
    c->map.min_linear = 1ul;
}

/* A one-unit runtime stream with the case's states, and its licence. */
static v9x_status build(struct dx9_case *c)
{
    static const v9x_u32 xyzw[12] = {
        0x43204000ul, 0x42f00000ul, 0ul, ONE,
        0x43c80000ul, 0x42f00000ul, 0ul, ONE,
        0x43a00000ul, 0x43480000ul, 0ul, ONE
    };
    static const v9x_u32 colours[3] = {
        0x80fffffful, 0x80fffffful, 0x80fffffful
    };
    static const v9x_u32 uv[6] = { 0ul, 0ul, ONE, 0ul, HALF, ONE };
    struct v9x_i9xx_decode_limits *limits = &c->limits;
    v9x_u32 produced = 0ul;
    v9x_u32 at = 0ul;
    v9x_u32 block;

    c->stream[at++] = V9X_I9XX_MI_FLUSH_READ;
    c->packets_at = at;
    at += v9x_i9xx_dx9_emit_packets(&c->state, c->stream + at, ROOM - at);
    block = at;
    CHECK(v9x_i9xx_build_runtime_state(
              TARGET, PITCH, WIDTH, HEIGHT, c->textured ? &c->map : 0,
              c->depthed ? DEPTH : 0ul, c->depthed ? PITCH : 0ul, c->depthed,
              V9X_I9XX_COMPAREFUNC_LESS, c->blend_src, c->blend_dst, 0ul,
              0ul, c->stream + at, ROOM - at, &produced) == V9X_STATUS_OK);
    at += produced;
    c->load_at = at - 6ul;
    if (v9x_i9xx_dx9_apply_state(&c->state, c->stream + block, produced) !=
            V9X_STATUS_OK ||
        (c->textured &&
         v9x_i9xx_dx9_apply_samplers(c->samplers, 1ul, c->stream + block,
                                     produced) != V9X_STATUS_OK)) {
        return V9X_STATUS_INVALID_ARGUMENT;
    }
    if (c->textured) {
        CHECK(v9x_i9xx_build_texture_program(
                  V9X_I9XX_TEXPROG_MODULATE_ALPHA, c->stream + at, ROOM - at,
                  &produced) == V9X_STATUS_OK);
        at += produced;
        CHECK(v9x_i9xx_build_textured_runtime_run(
                  xyzw, colours, uv, 1ul, WIDTH, HEIGHT, c->stream + at,
                  ROOM - at, &produced) == V9X_STATUS_OK);
    } else {
        CHECK(v9x_i9xx_build_fragment_program(c->stream + at, ROOM - at,
                                              &produced) == V9X_STATUS_OK);
        at += produced;
        CHECK(v9x_i9xx_build_runtime_run(
                  xyzw, colours, 1ul, WIDTH, HEIGHT, c->stream + at,
                  ROOM - at, &produced) == V9X_STATUS_OK);
    }
    at += produced;
    c->dwords = at;

    v9x_i9xx_decode_limits_clear(limits);
    limits->target_offset = TARGET;
    limits->target_bytes = PITCH * HEIGHT;
    limits->target_pitch = PITCH;
    limits->target_width = WIDTH;
    limits->target_height = HEIGHT;
    limits->kind = V9X_I9XX_SCENE_RUNTIME;
    limits->blend_src = c->blend_src;
    limits->blend_dst = c->blend_dst;
    if (c->depthed) {
        limits->depth_offset = DEPTH;
        limits->depth_bytes = PITCH * HEIGHT;
        limits->depth_pitch = PITCH;
        limits->depth_writes = 1ul;
        limits->depth_compare = V9X_I9XX_COMPAREFUNC_LESS;
    }
    if (c->textured) {
        limits->texture_offset = c->map.offset;
        limits->texture_bytes = c->map.pitch * c->map.height;
        limits->texture_width = c->map.width;
        limits->texture_height = c->map.height;
        limits->texture_pitch = c->map.pitch;
        limits->texture_format = c->map.format;
        limits->texture_wrap = c->map.wrap;
        limits->texture_mag_linear = c->map.mag_linear;
        limits->texture_min_linear = c->map.min_linear;
        limits->texture_program = V9X_I9XX_TEXPROG_MODULATE_ALPHA;
    }
    limits->dx9 = &c->state;
    limits->dx9_samplers = c->textured ? c->samplers : 0;
    return V9X_STATUS_OK;
}

static v9x_u16 decode(const struct dx9_case *c)
{
    v9x_u32 rejected = 0ul;

    return v9x_i9xx_decode_phase5_stream(c->stream, c->dwords, &c->limits,
                                         &rejected);
}

/* Each dword of the block's last load and the packets changed by one bit
 * is refused. */
static void check_held(struct dx9_case *c, v9x_u32 at, v9x_u32 bit)
{
    c->stream[at] ^= bit;
    CHECK(decode(c) != V9X_I9XX_P5_OK);
    c->stream[at] ^= bit;
    CHECK(decode(c) == V9X_I9XX_P5_OK);
}

static void test_unused(void)
{
    static struct dx9_case with;
    static struct dx9_case without;
    v9x_u32 i;

    /* A draw with none of the states sends the dwords it always sent, and
     * passes with or without the declaration. */
    begin(&with);
    with.textured = 1ul;
    CHECK(build(&with) == V9X_STATUS_OK);
    CHECK(v9x_i9xx_dx9_packet_dwords(&with.state) == 0ul);
    CHECK(decode(&with) == V9X_I9XX_P5_OK);
    without = with;
    CHECK(v9x_i9xx_build_runtime_state(
              TARGET, PITCH, WIDTH, HEIGHT, &without.map, 0ul, 0ul, 0ul,
              V9X_I9XX_COMPAREFUNC_LESS, 0ul, 0ul, 0ul, 0ul,
              without.stream + 1, ROOM - 1ul, &i) == V9X_STATUS_OK);
    CHECK(memcmp(with.stream, without.stream, sizeof(with.stream)) == 0);
    with.limits.dx9 = 0;
    with.limits.dx9_samplers = 0;
    CHECK(decode(&with) == V9X_I9XX_P5_OK);
}

static void test_blend(void)
{
    static struct dx9_case c;
    v9x_u32 func;

    for (func = 0ul; func <= 4ul; ++func) {
        begin(&c);
        c.blend_src = V9X_I9XX_BLENDFACT_ONE;
        c.blend_dst = V9X_I9XX_BLENDFACT_ONE;
        c.state.blend_func = func;
        CHECK(build(&c) == V9X_STATUS_OK);
        CHECK(((c.stream[c.load_at + 5ul] >> 12) & 7ul) == func);
        CHECK(decode(&c) == V9X_I9XX_P5_OK);
        check_held(&c, c.load_at + 5ul, 0x00001000ul);
    }
    begin(&c);
    c.blend_src = V9X_I9XX_BLENDFACT_ONE;
    c.blend_dst = V9X_I9XX_BLENDFACT_ONE;
    c.state.blend_func = 5ul;
    CHECK(build(&c) != V9X_STATUS_OK);
    /* A function without blending. */
    begin(&c);
    c.state.blend_func = 1ul;
    CHECK(build(&c) != V9X_STATUS_OK);

    /* The constant colour: its packet, required and exact. */
    begin(&c);
    c.blend_src = 12ul;
    c.blend_dst = 13ul;
    c.state.blend_colour_set = 1ul;
    c.state.blend_colour = 0xff800000ul;
    CHECK(build(&c) == V9X_STATUS_OK);
    CHECK(c.stream[c.packets_at] == 0x7d880000ul &&
          c.stream[c.packets_at + 1ul] == 0xff800000ul);
    CHECK(decode(&c) == V9X_I9XX_P5_OK);
    check_held(&c, c.packets_at + 1ul, 1ul);
    c.limits.dx9 = 0;
    CHECK(decode(&c) != V9X_I9XX_P5_OK);
    c.limits.dx9 = &c.state;
    /* The packet missing: two stipple-sized dwords in its place. */
    c.stream[c.packets_at] = V9X_I9XX_3DSTATE_STIPPLE;
    c.stream[c.packets_at + 1ul] = V9X_I9XX_STIPPLE_OFF;
    CHECK(decode(&c) == V9X_I9XX_P5_MISSING_PACKET);

    /* The write disables, blended or not. */
    begin(&c);
    c.state.write_disable = 0x90000000ul;
    CHECK(build(&c) == V9X_STATUS_OK);
    CHECK((c.stream[c.load_at + 4ul] & 0xf0000000ul) == 0x90000000ul);
    CHECK(decode(&c) == V9X_I9XX_P5_OK);
    check_held(&c, c.load_at + 4ul, 0x40000000ul);
    c.state.write_disable = 0x08000000ul;
    CHECK(build(&c) != V9X_STATUS_OK);
}

static void test_offset(void)
{
    static struct dx9_case c;
    v9x_u32 i;

    begin(&c);
    c.depthed = 1ul;
    c.state.offset_set = 1ul;
    c.state.offset_constant = 0xc44ccccdul;
    c.state.offset_scale = 0x40c00000ul;
    CHECK(build(&c) == V9X_STATUS_OK);
    CHECK(c.stream[c.packets_at] == 0x7d970000ul &&
          c.stream[c.packets_at + 1ul] == 0x40c00000ul &&
          c.stream[c.packets_at + 2ul] == 0x7d040800ul &&
          c.stream[c.packets_at + 3ul] == 0xc44ccccdul);
    CHECK((c.stream[c.load_at + 4ul] & 0x02000000ul) != 0ul);
    CHECK(decode(&c) == V9X_I9XX_P5_OK);
    check_held(&c, c.packets_at + 1ul, 1ul);
    check_held(&c, c.packets_at + 3ul, 1ul);
    check_held(&c, c.load_at + 4ul, 0x02000000ul);
    for (i = 0ul; i < 4ul; i += 2ul) {
        v9x_u32 saved[2];

        saved[0] = c.stream[c.packets_at + i];
        saved[1] = c.stream[c.packets_at + i + 1ul];
        c.stream[c.packets_at + i] = V9X_I9XX_3DSTATE_STIPPLE;
        c.stream[c.packets_at + i + 1ul] = V9X_I9XX_STIPPLE_OFF;
        CHECK(decode(&c) == V9X_I9XX_P5_MISSING_PACKET);
        c.stream[c.packets_at + i] = saved[0];
        c.stream[c.packets_at + i + 1ul] = saved[1];
    }
    /* No depth test, or a number that is none. */
    c.depthed = 0ul;
    CHECK(build(&c) != V9X_STATUS_OK);
    c.depthed = 1ul;
    c.state.offset_scale = 0x7f800000ul;
    CHECK(build(&c) != V9X_STATUS_OK);
}

static void test_samplers(void)
{
    static struct dx9_case c;
    v9x_u32 blend;

    /* With and without the IAB disable between the sampler and the load. */
    for (blend = 0ul; blend < 2ul; ++blend) {
        v9x_u32 sampler;

        begin(&c);
        c.textured = 1ul;
        c.blend_src = blend ? V9X_I9XX_BLENDFACT_ONE : 0ul;
        c.blend_dst = blend ? V9X_I9XX_BLENDFACT_ONE : 0ul;
        c.samplers[0].set = 1ul;
        c.samplers[0].mode_u = 0ul;             /* WRAP */
        c.samplers[0].mode_v = 4ul;             /* CLAMP_BORDER */
        c.samplers[0].mode_w = 5ul;             /* MIRROR_ONCE */
        c.samplers[0].lod_bias = 0x1f0ul;       /* -1 */
        c.samplers[0].aniso = 4ul;
        c.samplers[0].border = 0xff2060a0ul;
        CHECK(build(&c) == V9X_STATUS_OK);
        sampler = c.load_at - blend - 3ul;
        /* mag and min ANISOTROPIC (2), the bias, 4:1. */
        CHECK(c.stream[sampler] ==
              ((2ul << 17) | (2ul << 14) | (0x1f0ul << 5) | 8ul));
        CHECK(((c.stream[sampler + 1ul] >> 12) & 7ul) == 0ul &&
              ((c.stream[sampler + 1ul] >> 9) & 7ul) == 4ul &&
              ((c.stream[sampler + 1ul] >> 6) & 7ul) == 5ul);
        CHECK(c.stream[sampler + 2ul] == 0xff2060a0ul);
        CHECK(decode(&c) == V9X_I9XX_P5_OK);
        check_held(&c, sampler, 0x20ul);
        check_held(&c, sampler + 1ul, 0x200ul);
        check_held(&c, sampler + 2ul, 1ul);
        c.limits.dx9_samplers = 0;
        CHECK(decode(&c) != V9X_I9XX_P5_OK);
    }
    /* 2:1 leaves the ratio bit clear; a point magnification stays. */
    c.map.mag_linear = 0ul;
    c.samplers[0].aniso = 2ul;
    c.samplers[0].lod_bias = 0ul;
    CHECK(build(&c) == V9X_STATUS_OK);
    CHECK(c.stream[c.load_at - 4ul] == (2ul << 14));
    CHECK(decode(&c) == V9X_I9XX_P5_OK);

    c.samplers[0].aniso = 3ul;
    CHECK(build(&c) != V9X_STATUS_OK);
    c.samplers[0].aniso = 0ul;
    c.samplers[0].mode_u = 3ul;                 /* CUBE */
    CHECK(build(&c) != V9X_STATUS_OK);
    c.samplers[0].mode_u = 0ul;
    c.samplers[0].lod_bias = 0x200ul;
    CHECK(build(&c) != V9X_STATUS_OK);
}

/* A shader stream sampling a 4 x 4 x 4 volume on unit 1. */
static void test_volume_stream(void)
{
    static v9x_u32 stream[ROOM];
    static float wide[3 * V9X_R3D_SHADER_FLOATS];
    static v9x_u32 constants[4];
    static struct v9x_i9xx_dx9_sampler samplers[V9X_I9XX_SHADER_STAGES];
    struct v9x_i9xx_texture maps[V9X_I9XX_SHADER_STAGES];
    struct v9x_i9xx_decode_shader shader;
    struct v9x_i9xx_decode_limits limits;
    struct v9x_i9xx_dx9_state state;
    struct v9x_i9xx_fs fs;
    v9x_u32 produced = 0ul;
    v9x_u32 rejected = 0ul;
    v9x_u32 at = 0ul;
    v9x_u32 ms4;
    v9x_u32 program;
    v9x_u32 v;

    memset(maps, 0, sizeof(maps));
    memset(&shader, 0, sizeof(shader));
    memset(&state, 0, sizeof(state));
    memset(samplers, 0, sizeof(samplers));
    maps[1].offset = MAP;
    maps[1].width = 4ul;
    maps[1].height = 4ul;
    maps[1].pitch = 16ul;
    maps[1].format = V9X_I9XX_MAPSURF_32BIT_ARGB8888;
    maps[1].wrap = V9X_I9XX_ADDRESS_CLAMP;
    samplers[1].set = 1ul;
    samplers[1].mode_u = 0ul;
    samplers[1].mode_v = V9X_I9XX_TEXCOORDMODE_CLAMP_EDGE;
    samplers[1].mode_w = 0ul;
    samplers[1].depth = 3ul;
    shader.units = 2ul;
    shader.volumes = 2ul;
    shader.sets = 1ul;
    shader.constants = 1ul;
    shader.maps[1].offset = MAP;
    shader.maps[1].bytes = 16ul * 16ul;
    shader.maps[1].width = 4ul;
    shader.maps[1].height = 4ul;
    shader.maps[1].pitch = 16ul;
    shader.maps[1].format = maps[1].format;
    shader.maps[1].wrap = maps[1].wrap;

    stream[at++] = V9X_I9XX_MI_FLUSH_READ;
    CHECK(v9x_i9xx_build_shader_state(
              TARGET, PITCH, WIDTH, HEIGHT, maps, 2ul, 0ul, 1ul, 0ul, 0ul,
              0ul, V9X_I9XX_COMPAREFUNC_LESS, 0ul, 0ul, 0ul, stream + at,
              ROOM - at, &produced) == V9X_STATUS_OK);
    CHECK(v9x_i9xx_dx9_apply_state(&state, stream + at, produced) ==
          V9X_STATUS_OK);
    /* A mask the block does not have changes nothing. */
    CHECK(v9x_i9xx_dx9_apply_samplers(samplers, 1ul, stream + at,
                                      produced) != V9X_STATUS_OK);
    CHECK(v9x_i9xx_dx9_apply_samplers(samplers, 2ul, stream + at,
                                      produced) == V9X_STATUS_OK);
    at += produced;
    /* The load, the sampler packet's five, then MS4 last of the map's. */
    ms4 = at - 6ul - 5ul - 1ul;
    CHECK((stream[ms4] & 0xfful) == 3ul);
    CHECK(v9x_i9xx_build_shader_constants(constants, 1ul, stream + at,
                                          ROOM - at, &produced) ==
          V9X_STATUS_OK);
    at += produced;
    program = at;
    v9x_i9xx_fs_begin(&fs, stream + at, ROOM - at);
    v9x_i9xx_fs_dcl_t(&fs, 0ul, V9X_I9XX_FS_MASK_XYZW);
    v9x_i9xx_fs_dcl_s(&fs, 1ul, V9X_I9XX_FS_D0_SAMPLE_VOLUME);
    v9x_i9xx_fs_tex(&fs, V9X_I9XX_T0_TEXLD, V9X_I9XX_FS_REG_TYPE_OC, 0ul,
                    1ul, V9X_I9XX_FS_REG_TYPE_T, 0ul);
    CHECK(v9x_i9xx_fs_end(&fs, &produced) == V9X_STATUS_OK);
    at += produced;
    for (v = 0ul; v < 3ul; ++v) {
        wide[v * V9X_R3D_SHADER_FLOATS] = v == 1ul ? 200.0f : 100.0f;
        wide[v * V9X_R3D_SHADER_FLOATS + 1ul] = v == 2ul ? 200.0f : 100.0f;
        wide[v * V9X_R3D_SHADER_FLOATS + 3ul] = 1.0f;
    }
    CHECK(v9x_i9xx_build_shader_run_wide(
              wide, V9X_R3D_SHADER_FLOATS, 1ul, 1ul, WIDTH, HEIGHT,
              stream + at, ROOM - at, &produced) == V9X_STATUS_OK);
    at += produced;

    v9x_i9xx_decode_limits_clear(&limits);
    limits.target_offset = TARGET;
    limits.target_bytes = PITCH * HEIGHT;
    limits.target_pitch = PITCH;
    limits.target_width = WIDTH;
    limits.target_height = HEIGHT;
    limits.kind = V9X_I9XX_SCENE_RUNTIME;
    limits.dx9 = &state;
    limits.dx9_samplers = samplers;
    CHECK(v9x_i9xx_decode_shader_stream(stream, at, &limits, &shader,
                                        &rejected) == V9X_I9XX_P5_OK);
    /* The depth, and the sampler's type, both ways. */
    stream[ms4] ^= 1ul;
    CHECK(v9x_i9xx_decode_shader_stream(stream, at, &limits, &shader,
                                        &rejected) != V9X_I9XX_P5_OK);
    stream[ms4] ^= 1ul;
    stream[program + 4ul] ^= V9X_I9XX_FS_D0_SAMPLE_VOLUME;
    CHECK(v9x_i9xx_decode_shader_stream(stream, at, &limits, &shader,
                                        &rejected) != V9X_I9XX_P5_OK);
    stream[program + 4ul] ^= V9X_I9XX_FS_D0_SAMPLE_VOLUME;
    shader.volumes = 0ul;
    CHECK(v9x_i9xx_decode_shader_stream(stream, at, &limits, &shader,
                                        &rejected) != V9X_I9XX_P5_OK);
    shader.volumes = 2ul;
    shader.cubes = 2ul;
    CHECK(v9x_i9xx_decode_shader_stream(stream, at, &limits, &shader,
                                        &rejected) != V9X_I9XX_P5_OK);
}

static v9x_u32 bits(float value)
{
    v9x_u32 word;

    memcpy(&word, &value, sizeof(word));
    return word;
}

static void test_map_blend(void)
{
    static const v9x_u32 codes[16] = {
        0ul, 1ul, 2ul, 3ul, 4ul, 5ul, 6ul, 7ul, 8ul, 9ul, 10ul, 11ul,
        0ul, 0ul, 12ul, 13ul
    };
    static V9X_R3D_DRAW draw;
    struct v9x_i9xx_dx9_state state;
    v9x_u32 src;
    v9x_u32 dst;
    v9x_u32 i;

    memset(&draw, 0, sizeof(draw));
    CHECK(v9x_d3d_i9xx_dx9_blend(&draw, V9X_TRUE, &state, &src, &dst));
    CHECK(src == 0ul && dst == 0ul && state.write_disable == 0ul);
    draw.blend_enable = 1ul;
    /* D3DBLEND 1-11 are S6's codes, 14 and 15 the constant's. */
    for (i = 1ul; i < 16ul; ++i) {
        if (codes[i] == 0ul) {
            continue;
        }
        draw.src_blend = i;
        draw.dst_blend = V9X_R3D_BLEND_ONE;
        draw.blend_factor = 0xff800000ul;
        CHECK(v9x_d3d_i9xx_dx9_blend(&draw, V9X_TRUE, &state, &src, &dst));
        CHECK(src == codes[i] && dst == 2ul);
        CHECK((state.blend_colour_set != 0ul) == (i >= 14ul));
        CHECK(state.blend_colour == (i >= 14ul ? 0xff800000ul : 0ul));
    }
    draw.src_blend = V9X_R3D_BLEND_BOTHINVSRCALPHA;
    draw.dst_blend = 0ul;
    CHECK(v9x_d3d_i9xx_dx9_blend(&draw, V9X_TRUE, &state, &src, &dst));
    CHECK(src == V9X_I9XX_BLENDFACT_INV_SRC_ALPHA &&
          dst == V9X_I9XX_BLENDFACT_SRC_ALPHA);
    draw.src_blend = V9X_R3D_BLEND_BOTHSRCALPHA;
    CHECK(v9x_d3d_i9xx_dx9_blend(&draw, V9X_TRUE, &state, &src, &dst));
    CHECK(src == V9X_I9XX_BLENDFACT_SRC_ALPHA &&
          dst == V9X_I9XX_BLENDFACT_INV_SRC_ALPHA);

    /* ONE, ZERO is off added, not subtracted from; MIN ignores factors. */
    draw.src_blend = V9X_R3D_BLEND_ONE;
    draw.dst_blend = V9X_R3D_BLEND_ZERO;
    CHECK(v9x_d3d_i9xx_dx9_blend(&draw, V9X_TRUE, &state, &src, &dst));
    CHECK(src == 0ul && dst == 0ul);
    draw.blend_op = V9X_R3D_BLENDOP_REVSUBTRACT;
    CHECK(v9x_d3d_i9xx_dx9_blend(&draw, V9X_TRUE, &state, &src, &dst));
    CHECK(src == 2ul && dst == 1ul && state.blend_func == 2ul);
    draw.blend_op = V9X_R3D_BLENDOP_MIN;
    CHECK(v9x_d3d_i9xx_dx9_blend(&draw, V9X_TRUE, &state, &src, &dst));
    CHECK(src == 2ul && dst == 2ul && state.blend_func == 3ul);
    /* Destination alpha on a target with none is one. */
    draw.blend_op = 0ul;
    draw.src_blend = V9X_R3D_BLEND_DESTALPHA;
    CHECK(v9x_d3d_i9xx_dx9_blend(&draw, V9X_FALSE, &state, &src, &dst));
    CHECK(src == 0ul && dst == 0ul);

    draw.blend_op = 6ul;
    draw.color_write_off = 1ul | V9X_R3D_COLOR_WRITE_OFF_ALPHA;
    CHECK(!v9x_d3d_i9xx_dx9_blend(&draw, V9X_TRUE, &state, &src, &dst));
    CHECK(src == 0ul && dst == 0ul && state.blend_func == 0ul);
    CHECK(state.write_disable == 0xc0000000ul);
    draw.color_write_off = 2ul | 4ul;
    (void)v9x_d3d_i9xx_dx9_blend(&draw, V9X_TRUE, &state, &src, &dst);
    CHECK(state.write_disable == 0x30000000ul);
    draw.blend_op = 0ul;
    draw.src_blend = 16ul;
    CHECK(!v9x_d3d_i9xx_dx9_blend(&draw, V9X_TRUE, &state, &src, &dst));
    /* An explicit draw with every colour masked. */
    draw.explicit_state = 1ul;
    CHECK(v9x_d3d_i9xx_dx9_blend(&draw, V9X_TRUE, &state, &src, &dst));
    CHECK(src == V9X_I9XX_BLENDFACT_ZERO && dst == V9X_I9XX_BLENDFACT_ONE);
}

static void test_map_offset(void)
{
    static V9X_R3D_DRAW draw;
    struct v9x_i9xx_dx9_state state;

    memset(&draw, 0, sizeof(draw));
    memset(&state, 0, sizeof(state));
    v9x_d3d_i9xx_dx9_offset(&draw, 1, &state);
    CHECK(state.offset_set == 0ul);
    draw.depth_bias = bits(-0.0125f);
    v9x_d3d_i9xx_dx9_offset(&draw, 1, &state);
    CHECK(state.offset_set == 1ul && state.offset_scale == 0ul);
    /* The bias as it is at either depth: S7 is added to a depth of 0 to
     * 1 (V9XD9 /biasunit on a GMA 950, 2026-12-29). */
    CHECK(state.offset_constant == bits(-0.0125f));
    draw.slope_bias = bits(6.0f);
    v9x_d3d_i9xx_dx9_offset(&draw, 1, &state);
    CHECK(state.offset_constant == bits(-0.0125f) &&
          state.offset_scale == bits(6.0f));
    v9x_d3d_i9xx_dx9_offset(&draw, 0, &state);
    CHECK(state.offset_set == 0ul);
    draw.depth_bias = 0x7fc00000ul;
    v9x_d3d_i9xx_dx9_offset(&draw, 1, &state);
    CHECK(state.offset_set == 0ul);
    draw.depth_bias = 0x80000000ul;
    draw.slope_bias = 0ul;
    v9x_d3d_i9xx_dx9_offset(&draw, 1, &state);
    CHECK(state.offset_set == 0ul);
}

static void test_map_sampler(void)
{
    static V9X_R3D_TEXTURE texture;
    struct v9x_i9xx_dx9_sampler s;

    memset(&texture, 0, sizeof(texture));
    texture.address = V9X_R3D_ADDRESS_WRAP;
    CHECK(v9x_d3d_i9xx_dx9_addresses(&texture));
    v9x_d3d_i9xx_dx9_sampler(&texture, 0ul, 0ul, 0ul, &s);
    CHECK(s.set == 0ul);
    texture.border = 0xff2060a0ul;
    texture.address_v = V9X_R3D_ADDRESS_BORDER;
    v9x_d3d_i9xx_dx9_sampler(&texture, 0ul, 0ul, 0ul, &s);
    CHECK(s.set != 0ul && s.mode_u == 0ul && s.mode_v == 4ul &&
          s.mode_w == 0ul && s.border == 0xff2060a0ul);
    texture.address_u = V9X_R3D_ADDRESS_MIRRORONCE;
    v9x_d3d_i9xx_dx9_sampler(&texture, 0ul, 0ul, 0ul, &s);
    CHECK(s.mode_u == 5ul);
    CHECK(v9x_d3d_i9xx_dx9_addresses(&texture));
    texture.address_u = 6ul;
    CHECK(!v9x_d3d_i9xx_dx9_addresses(&texture));
    texture.address_u = V9X_R3D_ADDRESS_WRAP;
    /* A map that only clamps. */
    v9x_d3d_i9xx_dx9_sampler(&texture, 2ul, 1ul, 0ul, &s);
    CHECK(s.set == 0ul && s.mode_u == 2ul && s.mode_v == 2ul &&
          s.border == 0ul);

    texture.lod_bias = bits(-1.0f);
    v9x_d3d_i9xx_dx9_sampler(&texture, 2ul, 1ul, 0ul, &s);
    CHECK(s.set != 0ul && s.lod_bias == 0x1f0ul);
    texture.lod_bias = bits(2.0f);
    v9x_d3d_i9xx_dx9_sampler(&texture, 2ul, 1ul, 0ul, &s);
    CHECK(s.lod_bias == 0x20ul);
    texture.lod_bias = bits(100.0f);
    v9x_d3d_i9xx_dx9_sampler(&texture, 2ul, 1ul, 0ul, &s);
    CHECK(s.lod_bias == 0xfful);
    texture.lod_bias = bits(-100.0f);
    v9x_d3d_i9xx_dx9_sampler(&texture, 2ul, 1ul, 0ul, &s);
    CHECK(s.lod_bias == 0x100ul);
    texture.lod_bias = 0x7fc00000ul;
    v9x_d3d_i9xx_dx9_sampler(&texture, 2ul, 1ul, 0ul, &s);
    CHECK(s.set == 0ul);
    texture.lod_bias = 0ul;

    texture.anisotropy = 1ul;
    v9x_d3d_i9xx_dx9_sampler(&texture, 2ul, 1ul, 0ul, &s);
    CHECK(s.set == 0ul && s.aniso == 0ul);
    texture.anisotropy = 3ul;
    v9x_d3d_i9xx_dx9_sampler(&texture, 2ul, 1ul, 0ul, &s);
    CHECK(s.set != 0ul && s.aniso == 2ul);
    texture.anisotropy = 16ul;
    v9x_d3d_i9xx_dx9_sampler(&texture, 2ul, 1ul, 0ul, &s);
    CHECK(s.aniso == 4ul);
    texture.anisotropy = 0ul;
    v9x_d3d_i9xx_dx9_sampler(&texture, 2ul, 1ul, 256ul, &s);
    CHECK(s.set != 0ul && s.depth == 255ul);
}

static void test_volume_layout(void)
{
    static v9x_u8 used[64ul * 150ul];
    struct v9x_d3d_i9xx_voltree t;
    v9x_u32 level;
    v9x_u32 z;
    v9x_u32 row;
    v9x_u32 x;

    /* The 945: V9XD9's 4 x 4 x 4 chain. */
    CHECK(v9x_d3d_i9xx_layout_volume(4ul, 4ul, 4ul, 2ul, V9X_FALSE, 4ul,
                                     &t) != V9X_FALSE);
    CHECK(t.pitch == 16ul && t.rows == 20ul);
    CHECK(v9x_d3d_i9xx_volume_offset(&t, 0ul, 3ul) == 12ul * 16ul);
    CHECK(v9x_d3d_i9xx_volume_offset(&t, 1ul, 1ul) == 18ul * 16ul);
    /* 16 x 16 x 8: level 1 two slices to a row, level 2 four. */
    CHECK(v9x_d3d_i9xx_layout_volume(16ul, 16ul, 8ul, 4ul, V9X_FALSE, 4ul,
                                     &t) != V9X_FALSE);
    CHECK(t.pitch == 64ul && t.rows == 150ul);
    CHECK(v9x_d3d_i9xx_volume_offset(&t, 1ul, 3ul) == 136ul * 64ul + 32ul);
    CHECK(v9x_d3d_i9xx_volume_offset(&t, 2ul, 1ul) == 144ul * 64ul + 16ul);
    /* No two slices share a byte, and none leaves the block. */
    memset(used, 0, sizeof(used));
    for (level = 0ul; level < 4ul; ++level) {
        for (z = 0ul; z < (8ul >> level); ++z) {
            v9x_u32 at = v9x_d3d_i9xx_volume_offset(&t, level, z);

            for (row = 0ul; row < (16ul >> level); ++row) {
                for (x = 0ul; x < 4ul * (16ul >> level); ++x) {
                    v9x_u32 byte = at + row * t.pitch + x;

                    CHECK(byte < sizeof(used) && used[byte] == 0u);
                    if (byte < sizeof(used)) {
                        used[byte] = 1u;
                    }
                }
            }
        }
    }
    /* The 915: nine levels' room a slice, 4 + 8 twos. */
    CHECK(v9x_d3d_i9xx_layout_volume(4ul, 4ul, 4ul, 2ul, V9X_TRUE, 4ul,
                                     &t) != V9X_FALSE);
    CHECK(t.pitch == 16ul && t.rows == 80ul);
    CHECK(v9x_d3d_i9xx_volume_offset(&t, 0ul, 1ul) == 20ul * 16ul);
    CHECK(v9x_d3d_i9xx_volume_offset(&t, 1ul, 1ul) == 24ul * 16ul);

    CHECK(v9x_d3d_i9xx_layout_volume(512ul, 4ul, 4ul, 1ul, V9X_FALSE, 4ul,
                                     &t) == V9X_FALSE);
    CHECK(t.rows == 0ul && t.levels == 0ul);
    CHECK(v9x_d3d_i9xx_layout_volume(4ul, 4ul, 0ul, 1ul, V9X_FALSE, 4ul,
                                     &t) == V9X_FALSE);
    CHECK(v9x_d3d_i9xx_layout_volume(4ul, 6ul, 4ul, 1ul, V9X_FALSE, 4ul,
                                     &t) == V9X_FALSE);
    CHECK(v9x_d3d_i9xx_layout_volume(4ul, 4ul, 4ul, 4ul, V9X_FALSE, 4ul,
                                     &t) == V9X_FALSE);
}

/* LockBox's one slice pitch: what a program writes by it is where the
 * sampler reads. */
static void test_volume_locked(void)
{
    static v9x_u8 used[64ul * 400ul];
    struct v9x_d3d_i9xx_voltree plain;
    struct v9x_d3d_i9xx_voltree t;
    v9x_u32 sampled = 0ul;
    v9x_u32 level;
    v9x_u32 z;
    v9x_u32 row;
    v9x_u32 x;

    /* The sampler's own layout: level 0 is even, level 1 is not. */
    CHECK(v9x_d3d_i9xx_layout_volume(16ul, 16ul, 8ul, 4ul, V9X_FALSE, 4ul,
                                     &plain) != V9X_FALSE);
    CHECK(v9x_d3d_i9xx_volume_slice_pitch(&plain, 0ul) == 16ul * 64ul);
    CHECK(v9x_d3d_i9xx_volume_slice_pitch(&plain, 1ul) == 0ul);

    /* The locked one: every slice of every level a slice pitch on. */
    CHECK(v9x_d3d_i9xx_layout_volume_locked(16ul, 16ul, 8ul, 4ul, V9X_FALSE,
                                            4ul, &t, &sampled) != V9X_FALSE);
    CHECK(sampled == 1ul && t.pitch == 64ul && t.levels == 4ul);
    memset(used, 0, sizeof(used));
    for (level = 0ul; level < 4ul; ++level) {
        v9x_u32 pitch = v9x_d3d_i9xx_volume_slice_pitch(&t, level);
        v9x_u32 first = v9x_d3d_i9xx_volume_offset(&t, level, 0ul);

        CHECK(pitch >= t.pitch * (16ul >> level));
        for (z = 0ul; z < (8ul >> level); ++z) {
            v9x_u32 at = v9x_d3d_i9xx_volume_offset(&t, level, z);

            CHECK(at == first + z * pitch);
            if (level == 0ul) {
                CHECK(at == v9x_d3d_i9xx_volume_offset(&plain, 0ul, z));
            }
            for (row = 0ul; row < (16ul >> level); ++row) {
                for (x = 0ul; x < 4ul * (16ul >> level); ++x) {
                    v9x_u32 byte = at + row * t.pitch + x;

                    CHECK(byte < sizeof(used) && used[byte] == 0u &&
                          byte < t.pitch * t.rows);
                    if (byte < sizeof(used)) {
                        used[byte] = 1u;
                    }
                }
            }
        }
    }

    /* One level needs no other layout; the 915 none for any. */
    CHECK(v9x_d3d_i9xx_layout_volume_locked(32ul, 32ul, 8ul, 1ul, V9X_FALSE,
                                            2ul, &t, &sampled) != V9X_FALSE);
    CHECK(sampled == 1ul && t.rows == 256ul);
    CHECK(v9x_d3d_i9xx_volume_slice_pitch(&t, 0ul) == 32ul * 64ul);
    CHECK(v9x_d3d_i9xx_layout_volume_locked(4ul, 4ul, 4ul, 2ul, V9X_TRUE,
                                            4ul, &t, &sampled) != V9X_FALSE);
    CHECK(sampled == 2ul && t.rows == 80ul);
    CHECK(v9x_d3d_i9xx_volume_slice_pitch(&t, 0ul) == 20ul * 16ul);
    CHECK(v9x_d3d_i9xx_volume_slice_pitch(&t, 1ul) == 20ul * 16ul);
    CHECK(v9x_d3d_i9xx_volume_offset(&t, 1ul, 1ul) == 24ul * 16ul);
    CHECK(v9x_d3d_i9xx_layout_volume_locked(4ul, 6ul, 4ul, 1ul, V9X_FALSE,
                                            4ul, &t, &sampled) == V9X_FALSE);
}

unsigned int v9x_run_i9xx_dx9_tests(void)
{
    failures = 0u;
    test_unused();
    test_blend();
    test_offset();
    test_samplers();
    test_volume_stream();
    test_map_blend();
    test_map_offset();
    test_map_sampler();
    test_volume_locked();
    test_volume_layout();
    return failures;
}
