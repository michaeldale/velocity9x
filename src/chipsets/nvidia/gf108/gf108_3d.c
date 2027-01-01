/*
 * The GF108's 3D class, 9197h: ga102_3d.c under GF108 names
 * (include\velocity9x\gf108_d3d.h), and what this class does its own way:
 * where programs are, how textures are bound, and the settings Mesa makes
 * for the chips before the GM107. Pure policy, no I/O.
 *
 * The names are cl9097.h's; the values and their order Mesa's
 * nvc0_screen.c, nvc0_shader_state.c and nvc0_tex.c.
 */
#include "velocity9x/gf108_d3d.h"
#include "velocity9x/gf108_gr.h"
#include "../ga102/ga102_3d.c"

#define V9X_GF108_SET_L2_ROP_PREFETCH           0x0218ul
#define V9X_GF108_INVALIDATE_SHADER_CACHES      0x021cul
#define V9X_GF108_SET_PRIM_BUFFER_THROTTLE      0x02d0ul
#define V9X_GF108_SET_PS_SAMPLE_MASK_USAGE      0x0300ul
#define V9X_GF108_SET_RENDER_ENABLE_CONTROL     0x030cul
#define V9X_GF108_SET_SUBTILING_KNOB_A          0x0360ul
#define V9X_GF108_SET_SUBTILING_KNOB_B          0x0364ul
#define V9X_GF108_SET_ALPHA_FRACTION            0x074cul
#define V9X_GF108_SET_BLEND_OPT_CONTROL         0x0fdcul
#define V9X_GF108_SET_REDUCE_UNORM8             0x10ccul
#define V9X_GF108_SET_REDUCE_UNORM10            0x10e0ul
#define V9X_GF108_SET_REDUCE_UNORM16            0x10e4ul
#define V9X_GF108_SET_REDUCE_FP16               0x10ecul
#define V9X_GF108_SET_REDUCE_SRGB8              0x10f0ul
#define V9X_GF108_SET_L2_ROP_READ               0x10fcul
#define V9X_GF108_SET_BLEND_PER_FORMAT          0x1140ul
#define V9X_GF108_SET_L2_ROP_INTERLOCKED_READ   0x1290ul
#define V9X_GF108_SET_L2_ROP_WRITE              0x12d8ul
#define V9X_GF108_SET_L2_ROP_INTERLOCKED_WRITE  0x12dcul
#define V9X_GF108_SET_PROGRAM_REGION_A          0x1608ul
#define V9X_GF108_SET_CUBE_INTER_FACE           0x1664ul
#define V9X_GF108_CHECK_SPH_VERSION             0x16a8ul
#define V9X_GF108_CHECK_AAM_VERSION             0x1794ul
#define V9X_GF108_SET_VAB_MEMORY_AREA_A         0x17bcul
#define V9X_GF108_SET_ZCULL_BOUNDS              0x196cul
#define V9X_GF108_SET_BLEND_FLOAT_OPTION        0x19c0ul
#define V9X_GF108_BIND_GROUP_SAMPLER            0x2400ul
#define V9X_GF108_BIND_GROUP_HEADER             0x2404ul

/* SET_BINDING_CONTROL_TEXTURE(j) is 2200h + 16 j; pixels are stage 4. The
 * most headers, as a power of two at bit 4, and the most samplers: 32 and
 * 16, as nvc0_screen.c's TEX_LIMITS. */
#define V9X_GF108_SET_BINDING_CONTROL_PIXEL     0x2240ul
#define V9X_GF108_TEXTURES_32_16                0x54ul

/* Instructions, data, uniforms and constants, as Mesa after an upload. */
#define V9X_GF108_CACHES_ALL                    0x00001111ul
/* The most the class names, 256 KiB; Mesa gives it a whole MiB. */
#define V9X_GF108_VAB_MEMORY_SIZE               3ul
/* Method words with a count that go to the one method again and again
 * (nouveau's NVC0_FIFO_PKHDR_NI). */
#define V9X_GF108_HEAD_SAME(method, count) \
    (0x60000000ul | ((v9x_u32)(count) << 16) | ((v9x_u32)(method) >> 2))
#define V9X_GF108_TEXTURES_MAX                  16ul

void v9x_gf108_push_3d_memory(struct v9x_ga102_push *push,
                              v9x_u32 code_base, v9x_u32 vertex_cache)
{
    /* nvc0_magic_3d_init, and what else its screen sets that
     * v9x_ga102_push_3d_setup does not. */
    static const v9x_u32 state[][2] = {
        { V9X_GF108_SET_REDUCE_UNORM8, 0xfful },
        { V9X_GF108_SET_REDUCE_UNORM10, 0xfful },
        { V9X_GF108_SET_REDUCE_UNORM16, 0xfful },
        { V9X_GF108_SET_REDUCE_FP16, 0xfful },
        { V9X_GF108_SET_REDUCE_SRGB8, 0xfful },
        { V9X_GF108_SET_ALPHA_FRACTION, 0x3ful },
        /* The header and the attribute layout are of versions 3 and 2. */
        { V9X_GF108_CHECK_SPH_VERSION, 0x00030003ul },
        { V9X_GF108_CHECK_AAM_VERSION, 0x00020002ul },
        { V9X_GF108_SET_L2_ROP_PREFETCH, 0x10ul },
        { V9X_GF108_SET_L2_ROP_READ, 0x10ul },
        { V9X_GF108_SET_L2_ROP_INTERLOCKED_READ, 0x10ul },
        { V9X_GF108_SET_L2_ROP_WRITE, 0x10ul },
        { V9X_GF108_SET_L2_ROP_INTERLOCKED_WRITE, 0x10ul },
        { V9X_GF108_SET_BLEND_PER_FORMAT, 0x10ul },
        { V9X_GF108_SET_RENDER_ENABLE_CONTROL, 0ul },
        { V9X_GF108_SET_PS_SAMPLE_MASK_USAGE, 3ul },
        { V9X_GF108_SET_PRIM_BUFFER_THROTTLE, 0x003ffffful },
        { V9X_GF108_SET_BLEND_OPT_CONTROL, 1ul },
        { V9X_GF108_SET_BLEND_FLOAT_OPTION, 1ul },
        { V9X_GF108_SET_SUBTILING_KNOB_A, 0x20164010ul },
        { V9X_GF108_SET_SUBTILING_KNOB_B, 0x20ul },
        /* Pixels may move their depth, so none is judged by its tile. */
        { V9X_GF108_SET_ZCULL_BOUNDS, 0x11ul },
        /* A cube's edges are filtered across: the mode, bits 2:1, is 2,
         * AUTO_SPAN_SEAM. The class stops at a value with bit 0. */
        { V9X_GF108_SET_CUBE_INTER_FACE, 4ul },
        /* The engine starts with four textures a stage; a number past them
         * reads black (docs\decisions\2027-01-01-gf108-pixel-shaders-2-on-
         * the-card.md). */
        { V9X_GF108_SET_BINDING_CONTROL_PIXEL, V9X_GF108_TEXTURES_32_16 }
    };
    v9x_u32 index;

    for (index = 0ul; index < sizeof(state) / sizeof(state[0]); ++index) {
        v9x_ga102_set(push, state[index][0], state[index][1]);
    }
    v9x_ga102_word(push, V9X_GA102_HEAD(V9X_GF108_SET_PROGRAM_REGION_A,
                                        2ul));
    v9x_ga102_word(push, 0ul);
    v9x_ga102_word(push, code_base);
    v9x_ga102_word(push, V9X_GA102_HEAD(V9X_GF108_SET_VAB_MEMORY_AREA_A,
                                        3ul));
    v9x_ga102_word(push, 0ul);
    v9x_ga102_word(push, vertex_cache);
    v9x_ga102_word(push, V9X_GF108_VAB_MEMORY_SIZE);
}

/* One stage's program, by its place in the region, and its registers. */
static void v9x_gf108_push_stage(struct v9x_ga102_push *push, v9x_u32 stage,
                                 v9x_u32 offset, v9x_u32 registers)
{
    v9x_u32 at = stage * V9X_GA102_PIPELINE_STRIDE;

    v9x_ga102_word(push, V9X_GA102_HEAD(V9X_GA102_SET_PIPELINE_SHADER + at,
                                        2ul));
    v9x_ga102_word(push, (stage << 4) | 1ul);
    v9x_ga102_word(push, offset);
    v9x_ga102_set(push, V9X_GA102_SET_PIPELINE_REGISTER_COUNT + at,
                  registers);
}

/* The addresses are counted from v9x_gf108_push_3d_memory's code_base. */
v9x_status v9x_ga102_push_programs(struct v9x_ga102_push *push,
                                   v9x_u32 vertex_address,
                                   const struct v9x_ga102_program *vertex,
                                   v9x_u32 pixel_address,
                                   const struct v9x_ga102_program *pixel)
{
    v9x_u32 stage;

    if (((vertex_address | pixel_address) &
         (V9X_GA102_PROGRAM_ALIGN - 1ul)) != 0ul ||
        vertex->registers > V9X_GA102_SH_REGS ||
        pixel->registers > V9X_GA102_SH_REGS) {
        return V9X_STATUS_INVALID_ARGUMENT;
    }
    v9x_ga102_set(push, V9X_GF108_INVALIDATE_SHADER_CACHES,
                  V9X_GF108_CACHES_ALL);
    for (stage = 0ul; stage < V9X_GA102_PIPELINE_STAGES; ++stage) {
        if (stage == V9X_GA102_SPH_VERTEX) {
            v9x_gf108_push_stage(push, stage, vertex_address,
                                 vertex->registers);
        } else if (stage == V9X_GA102_SPH_PIXEL) {
            v9x_gf108_push_stage(push, stage, pixel_address,
                                 pixel->registers);
        } else {
            v9x_ga102_set(push, V9X_GA102_SET_PIPELINE_SHADER +
                          stage * V9X_GA102_PIPELINE_STRIDE, stage << 4);
        }
    }
    return V9X_STATUS_OK;
}

/*
 * There are no handles: the pixel stage's texture n and sampler n are bound
 * to the tables' entry n, which is what gf108_shader.c's fetch names. An
 * empty entry is bound like the rest: no program fetches from it.
 */
v9x_status v9x_ga102_push_textures(struct v9x_ga102_push *push,
                                   v9x_u32 headers, v9x_u32 samplers,
                                   v9x_u32 count)
{
    v9x_u32 group = V9X_GA102_GROUP_PIXEL * V9X_GA102_BIND_GROUP_STRIDE;
    v9x_u32 index;

    if (((headers | samplers) & (V9X_GA102_TABLE_ALIGN - 1ul)) != 0ul ||
        count == 0ul || count > V9X_GF108_TEXTURES_MAX) {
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
    v9x_ga102_set(push, V9X_GA102_SET_SAMPLER_BINDING, 0ul);
    v9x_ga102_set(push, V9X_GA102_INVALIDATE_SAMPLER_CACHE, 0ul);
    v9x_ga102_set(push, V9X_GA102_INVALIDATE_HEADER_CACHE, 0ul);
    v9x_ga102_set(push, V9X_GA102_INVALIDATE_TEXTURE_CACHE, 0ul);
    v9x_ga102_word(push, V9X_GF108_HEAD_SAME(V9X_GF108_BIND_GROUP_HEADER +
                                             group, count));
    for (index = 0ul; index < count; ++index) {
        v9x_ga102_word(push, (index << 9) | (index << 1) | 1ul);
    }
    v9x_ga102_word(push, V9X_GF108_HEAD_SAME(V9X_GF108_BIND_GROUP_SAMPLER +
                                             group, count));
    for (index = 0ul; index < count; ++index) {
        v9x_ga102_word(push, (index << 12) | (index << 4) | 1ul);
    }
    return V9X_STATUS_OK;
}

#define V9X_GF108_IDLE_RELEASE_WORDS            5ul

void v9x_ga102_push_release(struct v9x_ga102_push *push, v9x_u32 address,
                            v9x_u32 payload)
{
    v9x_u32 words[V9X_GF108_IDLE_RELEASE_WORDS];
    v9x_u32 count = v9x_gf108_push_idle_release(words, address, payload);
    v9x_u32 index;

    for (index = 0ul; index < count; ++index) {
        v9x_ga102_word(push, words[index]);
    }
}
