/*
 * Tests for the render interface's validators (src\display32\r3d\
 * r3d_validate.c): every refusal the plan's Phase 3 names - malformed
 * descriptors, arithmetic overflow, stale generations, batch bounds - and
 * the acceptance of a well-formed request next to each, so a validator that
 * refused everything would fail as surely as one that refused nothing.
 */
#include <stdio.h>
#include "../../src/display32/r3d/r3d_validate.h"

static unsigned int validate_failures;

#define VCHECK(condition) do { \
    if (!(condition)) { \
        printf("FAIL %s:%u: %s\n", __FILE__, (unsigned int)__LINE__, \
               #condition); \
        ++validate_failures; \
    } \
} while (0)

#define VRAM 0x00800000ul       /* 8 MiB */
#define DIM_MAX 2048ul

static void surface_reset(V9X_R3D_SURFACE *surface)
{
    surface->offset = 0x00100000ul;
    surface->pitch = 1280ul;
    surface->width = 640ul;
    surface->height = 480ul;
    surface->format = V9X_R3D_FORMAT_RGB565;
    surface->object = 0;
}

static void test_surface_layout_and_extent(void)
{
    V9X_R3D_SURFACE s;

    surface_reset(&s);
    VCHECK(v9x_r3d_validate_surface(&s, VRAM, DIM_MAX) == V9X_R3D_RESULT_OK);
    VCHECK(v9x_r3d_validate_surface(0, VRAM, DIM_MAX) ==
           V9X_R3D_RESULT_INVALID);

    s.format = V9X_R3D_FORMAT_XRGB1555;
    VCHECK(v9x_r3d_validate_surface(&s, VRAM, DIM_MAX) == V9X_R3D_RESULT_OK);
    s.format = 3ul;
    VCHECK(v9x_r3d_validate_surface(&s, VRAM, DIM_MAX) ==
           V9X_R3D_RESULT_INVALID);

    /* XRGB8888 rows are four bytes a pixel: the 16 bpp pitch is short, a
     * pitch that is not a whole number of pixels is refused, and the last
     * row is measured at four bytes against the end of memory. */
    surface_reset(&s);
    s.format = V9X_R3D_FORMAT_XRGB8888;
    VCHECK(v9x_r3d_validate_surface(&s, VRAM, DIM_MAX) ==
           V9X_R3D_RESULT_INVALID);
    s.pitch = 2560ul;
    VCHECK(v9x_r3d_validate_surface(&s, VRAM, DIM_MAX) == V9X_R3D_RESULT_OK);
    s.pitch = 2562ul;
    VCHECK(v9x_r3d_validate_surface(&s, VRAM, DIM_MAX) ==
           V9X_R3D_RESULT_INVALID);
    s.pitch = 2560ul;
    s.offset = VRAM - 479ul * 2560ul - 640ul * 4ul;
    VCHECK(v9x_r3d_validate_surface(&s, VRAM, DIM_MAX) == V9X_R3D_RESULT_OK);
    s.offset += 4ul;
    VCHECK(v9x_r3d_validate_surface(&s, VRAM, DIM_MAX) ==
           V9X_R3D_RESULT_INVALID);

    surface_reset(&s);
    s.width = 0ul;
    VCHECK(v9x_r3d_validate_surface(&s, VRAM, DIM_MAX) ==
           V9X_R3D_RESULT_INVALID);
    surface_reset(&s);
    s.height = DIM_MAX + 1ul;
    VCHECK(v9x_r3d_validate_surface(&s, VRAM, DIM_MAX) ==
           V9X_R3D_RESULT_INVALID);

    /* A pitch that does not hold the row, and an odd one. */
    surface_reset(&s);
    s.pitch = 1278ul;
    VCHECK(v9x_r3d_validate_surface(&s, VRAM, DIM_MAX) ==
           V9X_R3D_RESULT_INVALID);
    s.pitch = 1281ul;
    VCHECK(v9x_r3d_validate_surface(&s, VRAM, DIM_MAX) ==
           V9X_R3D_RESULT_INVALID);

    /* The extent exactly at the end of VRAM, then one byte past it: the last
     * row starts at offset + pitch * 479 and holds 1280 bytes. */
    surface_reset(&s);
    s.offset = VRAM - 1280ul * 480ul;
    VCHECK(v9x_r3d_validate_surface(&s, VRAM, DIM_MAX) == V9X_R3D_RESULT_OK);
    s.offset += 2ul;
    VCHECK(v9x_r3d_validate_surface(&s, VRAM, DIM_MAX) ==
           V9X_R3D_RESULT_INVALID);

    /* A pitch padded past the row needs only the last row's pixels, not a
     * whole last pitch. */
    surface_reset(&s);
    s.pitch = 2048ul;
    s.offset = VRAM - (2048ul * 479ul + 1280ul);
    VCHECK(v9x_r3d_validate_surface(&s, VRAM, DIM_MAX) == V9X_R3D_RESULT_OK);

    /* Arithmetic that would wrap in 32 bits: a pitch * rows product past
     * 2^32, and an offset whose sum wraps. Both must be refused, not wrap
     * round to something that fits. */
    surface_reset(&s);
    s.pitch = 0x00400000ul;   /* x 2047 rows = 2^33 - 2^22 */
    s.height = 2048ul;
    s.offset = 0ul;
    VCHECK(v9x_r3d_validate_surface(&s, 0xfffffffful, DIM_MAX) ==
           V9X_R3D_RESULT_INVALID);
    surface_reset(&s);
    s.offset = 0xfffff000ul;
    VCHECK(v9x_r3d_validate_surface(&s, 0xfffffffful, DIM_MAX) ==
           V9X_R3D_RESULT_INVALID);
}

static void test_depth_against_target(void)
{
    V9X_R3D_SURFACE target;
    V9X_R3D_SURFACE depth;

    surface_reset(&target);
    surface_reset(&depth);
    depth.offset = 0x00300000ul;
    depth.format = 0ul;         /* a depth surface carries no colour format */
    VCHECK(v9x_r3d_validate_depth(&depth, &target, VRAM, DIM_MAX) ==
           V9X_R3D_RESULT_OK);
    depth.width = 639ul;
    VCHECK(v9x_r3d_validate_depth(&depth, &target, VRAM, DIM_MAX) ==
           V9X_R3D_RESULT_INVALID);
    depth.width = 1024ul;
    depth.pitch = 2048ul;
    VCHECK(v9x_r3d_validate_depth(&depth, &target, VRAM, DIM_MAX) ==
           V9X_R3D_RESULT_OK);
    depth.height = 479ul;
    VCHECK(v9x_r3d_validate_depth(&depth, &target, VRAM, DIM_MAX) ==
           V9X_R3D_RESULT_INVALID);
    depth.height = 480ul;
    depth.offset = VRAM - 1000ul;
    VCHECK(v9x_r3d_validate_depth(&depth, &target, VRAM, DIM_MAX) ==
           V9X_R3D_RESULT_INVALID);
    VCHECK(v9x_r3d_validate_depth(0, &target, VRAM, DIM_MAX) ==
           V9X_R3D_RESULT_INVALID);
}

static v9x_u16 level_cells[64 * 16 + 32 * 8 + 16 * 4 + 8 * 2 + 4 + 2 + 1];

static void levels_reset(V9X_R3D_ABI_LEVEL *levels)
{
    unsigned int level;
    v9x_u32 width = 64ul;
    v9x_u32 height = 16ul;
    v9x_u32 offset = 0ul;

    for (level = 0u; level < 7u; ++level) {
        levels[level].pixels = &level_cells[offset];
        levels[level].pitch = width * 2ul;
        levels[level].width = width;
        levels[level].height = height;
        levels[level].bytes = width * height * 2ul;
        offset += width * height;
        width = width > 1ul ? width / 2ul : 1ul;
        height = height > 1ul ? height / 2ul : 1ul;
    }
}

static void test_cpu_levels(void)
{
    V9X_R3D_ABI_LEVEL levels[7];

    levels_reset(levels);
    VCHECK(v9x_r3d_validate_levels(levels, 7ul, 512ul) == V9X_R3D_RESULT_OK);
    VCHECK(v9x_r3d_validate_levels(levels, 1ul, 512ul) == V9X_R3D_RESULT_OK);
    VCHECK(v9x_r3d_validate_levels(levels, 0ul, 512ul) ==
           V9X_R3D_RESULT_INVALID);
    VCHECK(v9x_r3d_validate_levels(0, 1ul, 512ul) == V9X_R3D_RESULT_INVALID);
    VCHECK(v9x_r3d_validate_levels(levels, 8ul, 512ul) ==
           V9X_R3D_RESULT_INVALID);   /* past the 1x1 level */
    VCHECK(v9x_r3d_validate_levels(levels, V9X_R3D_ABI_LEVELS_MAX + 1ul,
                                   512ul) == V9X_R3D_RESULT_INVALID);
    VCHECK(v9x_r3d_validate_levels(levels, 7ul, 32ul) ==
           V9X_R3D_RESULT_INVALID);   /* level 0 wider than the limit */

    /* Declared storage one byte short of the level. */
    levels_reset(levels);
    levels[2].bytes -= 1ul;
    VCHECK(v9x_r3d_validate_levels(levels, 7ul, 512ul) ==
           V9X_R3D_RESULT_INVALID);
    /* A padded pitch needs pitch * (h - 1) + w * 2. */
    levels_reset(levels);
    levels[0].pitch = 256ul;
    levels[0].bytes = 256ul * 15ul + 128ul;
    VCHECK(v9x_r3d_validate_levels(levels, 7ul, 512ul) == V9X_R3D_RESULT_OK);
    levels[0].pitch = 126ul;
    VCHECK(v9x_r3d_validate_levels(levels, 7ul, 512ul) ==
           V9X_R3D_RESULT_INVALID);
    /* A skipped level, a non-power-of-two top, a null level. */
    levels_reset(levels);
    levels[3].width = 4ul;
    VCHECK(v9x_r3d_validate_levels(levels, 7ul, 512ul) ==
           V9X_R3D_RESULT_INVALID);
    levels_reset(levels);
    levels[0].width = 48ul;
    VCHECK(v9x_r3d_validate_levels(levels, 1ul, 512ul) ==
           V9X_R3D_RESULT_INVALID);
    levels_reset(levels);
    levels[5].pixels = 0;
    VCHECK(v9x_r3d_validate_levels(levels, 7ul, 512ul) ==
           V9X_R3D_RESULT_INVALID);
    /* A pitch * rows product that would wrap. */
    levels_reset(levels);
    levels[0].pitch = 0x20000000ul;   /* x 15 rows is past 2^32 */
    levels[0].bytes = 0xfffffffful;
    VCHECK(v9x_r3d_validate_levels(levels, 1ul, 512ul) ==
           V9X_R3D_RESULT_INVALID);
}

static void texture_reset(V9X_R3D_ABI_TEXTURE *texture,
                          const V9X_R3D_ABI_LEVEL *levels)
{
    texture->storage = V9X_R3D_ABI_TEXTURE_CPU;
    texture->format = V9X_R3D_ABI_FORMAT_ARGB4444;
    texture->surface.surface = 0;
    texture->levels = levels;
    texture->level_count = 7ul;
    texture->min_filter = V9X_R3D_ABI_FILTER_LINEAR;
    texture->mag_filter = V9X_R3D_ABI_FILTER_LINEAR;
    texture->mip = V9X_R3D_ABI_MIP_POINT;
    texture->address = V9X_R3D_ABI_ADDRESS_WRAP;
    texture->color_op = V9X_R3D_ABI_COLOROP_MODULATE;
    texture->alpha_op = V9X_R3D_ABI_ALPHAOP_MODULATE;
    texture->env_color = 0ul;
}

static void test_texture_description(void)
{
    V9X_R3D_ABI_LEVEL levels[7];
    V9X_R3D_ABI_TEXTURE t;
    int hw_surface;

    levels_reset(levels);
    texture_reset(&t, levels);
    VCHECK(v9x_r3d_validate_texture(&t, 512ul) == V9X_R3D_RESULT_OK);
    VCHECK(v9x_r3d_validate_texture(0, 512ul) == V9X_R3D_RESULT_INVALID);

    t.storage = V9X_R3D_ABI_TEXTURE_NONE;
    t.levels = 0;
    VCHECK(v9x_r3d_validate_texture(&t, 512ul) == V9X_R3D_RESULT_OK);

    texture_reset(&t, levels);
    t.storage = 3ul;
    VCHECK(v9x_r3d_validate_texture(&t, 512ul) == V9X_R3D_RESULT_INVALID);
    texture_reset(&t, levels);
    t.format = V9X_R3D_ABI_FORMAT_XRGB1555;     /* a target layout */
    VCHECK(v9x_r3d_validate_texture(&t, 512ul) == V9X_R3D_RESULT_INVALID);
    texture_reset(&t, levels);
    t.min_filter = 3ul;
    VCHECK(v9x_r3d_validate_texture(&t, 512ul) == V9X_R3D_RESULT_INVALID);
    texture_reset(&t, levels);
    t.mip = 0ul;
    VCHECK(v9x_r3d_validate_texture(&t, 512ul) == V9X_R3D_RESULT_INVALID);
    texture_reset(&t, levels);
    t.address = 2ul;                            /* MIRROR: not in v1 */
    VCHECK(v9x_r3d_validate_texture(&t, 512ul) == V9X_R3D_RESULT_INVALID);
    texture_reset(&t, levels);
    t.color_op = 5ul;
    VCHECK(v9x_r3d_validate_texture(&t, 512ul) == V9X_R3D_RESULT_INVALID);
    texture_reset(&t, levels);
    t.alpha_op = 3ul;
    VCHECK(v9x_r3d_validate_texture(&t, 512ul) == V9X_R3D_RESULT_INVALID);
    texture_reset(&t, levels);
    t.env_color = 0x01000000ul;
    VCHECK(v9x_r3d_validate_texture(&t, 512ul) == V9X_R3D_RESULT_INVALID);
    /* A mip filter with a one-level chain is an incomplete texture. */
    texture_reset(&t, levels);
    t.level_count = 1ul;
    VCHECK(v9x_r3d_validate_texture(&t, 512ul) == V9X_R3D_RESULT_INVALID);
    t.mip = V9X_R3D_ABI_MIP_NONE;
    VCHECK(v9x_r3d_validate_texture(&t, 512ul) == V9X_R3D_RESULT_OK);
    /* The chain itself goes through validate_levels. */
    texture_reset(&t, levels);
    levels[1].bytes = 0ul;
    VCHECK(v9x_r3d_validate_texture(&t, 512ul) == V9X_R3D_RESULT_INVALID);

    /* HW storage needs a surface and no CPU chain. */
    levels_reset(levels);
    texture_reset(&t, levels);
    t.storage = V9X_R3D_ABI_TEXTURE_HW;
    t.levels = 0;
    t.level_count = 0ul;
    VCHECK(v9x_r3d_validate_texture(&t, 512ul) == V9X_R3D_RESULT_INVALID);
    t.surface.surface = &hw_surface;
    VCHECK(v9x_r3d_validate_texture(&t, 512ul) == V9X_R3D_RESULT_OK);
}

static void state_reset(V9X_R3D_ABI_STATE *s)
{
    s->depth_enable = 1ul;
    s->depth_write = 1ul;
    s->depth_func = V9X_R3D_CMP_LESSEQUAL;
    s->blend_enable = 1ul;
    s->src_blend = V9X_R3D_BLEND_SRCALPHA;
    s->dst_blend = V9X_R3D_BLEND_INVSRCALPHA;
    s->alpha_test_enable = 1ul;
    s->alpha_func = V9X_R3D_CMP_GREATER;
    s->alpha_ref = 170ul;
    s->fog_enable = 0ul;
    s->fog_color = 0ul;
    s->write_mask = V9X_R3D_ABI_WRITE_RGB;
    s->scissor_left = 0ul;
    s->scissor_top = 0ul;
    s->scissor_right = 640ul;
    s->scissor_bottom = 480ul;
    s->stencil_enable = 1ul;
    s->stencil_func = V9X_R3D_CMP_EQUAL;
    s->stencil_ref = 1ul;
    s->stencil_fail = V9X_R3D_ABI_STENCILOP_KEEP;
    s->stencil_zfail = V9X_R3D_ABI_STENCILOP_INCR;
    s->stencil_pass = V9X_R3D_ABI_STENCILOP_REPLACE;
    s->stencil_mask = 0xfful;
    s->stencil_write_mask = 0xfful;
}

/*
 * ABI 9's stencil (docs\plans\stencil-buffers.md, step 8): the function
 * and the three ops read only under the enable, as the other tests'
 * selectors are; the reference and both masks are bytes always, the
 * buffer being 8 bits.
 */
static void test_state_stencil(void)
{
    V9X_R3D_ABI_STATE s;

    state_reset(&s);
    VCHECK(v9x_r3d_validate_state(&s, 640ul, 480ul) == V9X_R3D_RESULT_OK);
    s.stencil_func = 9ul;
    VCHECK(v9x_r3d_validate_state(&s, 640ul, 480ul) == V9X_R3D_RESULT_INVALID);
    state_reset(&s);
    s.stencil_fail = 0ul;
    VCHECK(v9x_r3d_validate_state(&s, 640ul, 480ul) == V9X_R3D_RESULT_INVALID);
    state_reset(&s);
    s.stencil_zfail = 9ul;
    VCHECK(v9x_r3d_validate_state(&s, 640ul, 480ul) == V9X_R3D_RESULT_INVALID);
    state_reset(&s);
    s.stencil_pass = 9ul;
    VCHECK(v9x_r3d_validate_state(&s, 640ul, 480ul) == V9X_R3D_RESULT_INVALID);
    state_reset(&s);
    s.stencil_ref = 256ul;
    VCHECK(v9x_r3d_validate_state(&s, 640ul, 480ul) == V9X_R3D_RESULT_INVALID);
    state_reset(&s);
    s.stencil_mask = 0x100ul;
    VCHECK(v9x_r3d_validate_state(&s, 640ul, 480ul) == V9X_R3D_RESULT_INVALID);
    state_reset(&s);
    s.stencil_write_mask = 0x100ul;
    VCHECK(v9x_r3d_validate_state(&s, 640ul, 480ul) == V9X_R3D_RESULT_INVALID);

    /* Disabled: the selectors are not read, the bytes still are. */
    state_reset(&s);
    s.stencil_enable = 0ul;
    s.stencil_func = 0ul;
    s.stencil_fail = 0ul;
    s.stencil_zfail = 0ul;
    s.stencil_pass = 0ul;
    VCHECK(v9x_r3d_validate_state(&s, 640ul, 480ul) == V9X_R3D_RESULT_OK);
    s.stencil_ref = 256ul;
    VCHECK(v9x_r3d_validate_state(&s, 640ul, 480ul) == V9X_R3D_RESULT_INVALID);
}

static void test_state_ranges(void)
{
    V9X_R3D_ABI_STATE s;

    state_reset(&s);
    VCHECK(v9x_r3d_validate_state(&s, 640ul, 480ul) == V9X_R3D_RESULT_OK);
    VCHECK(v9x_r3d_validate_state(0, 640ul, 480ul) == V9X_R3D_RESULT_INVALID);
    s.depth_func = 9ul;
    VCHECK(v9x_r3d_validate_state(&s, 640ul, 480ul) == V9X_R3D_RESULT_INVALID);
    state_reset(&s);
    s.src_blend = 12ul;         /* D3D's BOTHSRCALPHA shorthand */
    VCHECK(v9x_r3d_validate_state(&s, 640ul, 480ul) == V9X_R3D_RESULT_INVALID);
    state_reset(&s);
    s.dst_blend = 0ul;
    VCHECK(v9x_r3d_validate_state(&s, 640ul, 480ul) == V9X_R3D_RESULT_INVALID);
    state_reset(&s);
    s.alpha_func = 0ul;
    VCHECK(v9x_r3d_validate_state(&s, 640ul, 480ul) == V9X_R3D_RESULT_INVALID);
    state_reset(&s);
    s.alpha_ref = 256ul;
    VCHECK(v9x_r3d_validate_state(&s, 640ul, 480ul) == V9X_R3D_RESULT_INVALID);
    state_reset(&s);
    s.fog_color = 0x01000000ul;
    VCHECK(v9x_r3d_validate_state(&s, 640ul, 480ul) == V9X_R3D_RESULT_INVALID);
    state_reset(&s);
    s.write_mask = 16ul;
    VCHECK(v9x_r3d_validate_state(&s, 640ul, 480ul) == V9X_R3D_RESULT_INVALID);
    state_reset(&s);
    /* ABI 10: alpha is the fourth channel, alone or with the others. */
    s.write_mask = V9X_R3D_ABI_WRITE_ALPHA;
    VCHECK(v9x_r3d_validate_state(&s, 640ul, 480ul) == V9X_R3D_RESULT_OK);
    s.write_mask = V9X_R3D_ABI_WRITE_RGB | V9X_R3D_ABI_WRITE_ALPHA;
    VCHECK(v9x_r3d_validate_state(&s, 640ul, 480ul) == V9X_R3D_RESULT_OK);
    state_reset(&s);
    s.write_mask = 0ul;         /* every channel masked is legal */
    VCHECK(v9x_r3d_validate_state(&s, 640ul, 480ul) == V9X_R3D_RESULT_OK);

    /* Functions and factors are read only when their enable is set, as a
     * GL front end leaves the defaults in place under a disabled test. */
    state_reset(&s);
    s.blend_enable = 0ul;
    s.src_blend = 0ul;
    s.alpha_test_enable = 0ul;
    s.alpha_func = 0ul;
    s.depth_enable = 0ul;
    s.depth_func = 0ul;
    VCHECK(v9x_r3d_validate_state(&s, 640ul, 480ul) == V9X_R3D_RESULT_OK);

    /* The scissor: empty is fine, inverted or outside is not. */
    state_reset(&s);
    s.scissor_left = 100ul;
    s.scissor_right = 100ul;
    VCHECK(v9x_r3d_validate_state(&s, 640ul, 480ul) == V9X_R3D_RESULT_OK);
    s.scissor_right = 99ul;
    VCHECK(v9x_r3d_validate_state(&s, 640ul, 480ul) == V9X_R3D_RESULT_INVALID);
    state_reset(&s);
    s.scissor_bottom = 481ul;
    VCHECK(v9x_r3d_validate_state(&s, 640ul, 480ul) == V9X_R3D_RESULT_INVALID);
}

static V9X_R3D_ABI_VERTEX draw_vertices[3u * 65u];

static void draw_reset(V9X_R3D_ABI_DRAW *d, int *target_surface)
{
    V9X_R3D_ABI_STATE state;

    d->struct_bytes = sizeof(*d);
    d->generation = 7ul;
    d->target.surface = target_surface;
    d->depth.surface = 0;
    d->texture.storage = V9X_R3D_ABI_TEXTURE_NONE;
    d->texture.format = 0ul;
    d->texture.surface.surface = 0;
    d->texture.levels = 0;
    d->texture.level_count = 0ul;
    d->texture.min_filter = V9X_R3D_ABI_FILTER_NEAREST;
    d->texture.mag_filter = V9X_R3D_ABI_FILTER_NEAREST;
    d->texture.mip = V9X_R3D_ABI_MIP_NONE;
    d->texture.address = V9X_R3D_ABI_ADDRESS_WRAP;
    d->texture.color_op = V9X_R3D_ABI_COLOROP_MODULATE;
    d->texture.alpha_op = V9X_R3D_ABI_ALPHAOP_FRAGMENT;
    d->texture.env_color = 0ul;
    state_reset(&state);
    d->state = state;
    d->vertices = draw_vertices;
    d->triangle_count = 1ul;
    d->texture1 = d->texture;
    d->texcoords1 = 0;
    d->raw_target.address = 0;
    d->raw_target.pitch = 0ul;
    d->raw_target.width = 0ul;
    d->raw_target.height = 0ul;
    d->raw_target.format = 0ul;
    d->raw_depth = d->raw_target;
}

/* ABI 5: a target and depth buffer named by address, as ATI3DCIF.DLL
 * names the application's surfaces. The census's numbers: the frame
 * buffer mapped at D4000000-ish, 640x480 surfaces 0x96000 apart. */
#define RAW_BASE 0xd4000000ul

static void raw_reset(V9X_R3D_ABI_RAW *raw, v9x_u32 format)
{
    raw->address = (void *)0;
    raw->pitch = 1280ul;
    raw->width = 640ul;
    raw->height = 480ul;
    raw->format = format;
}

static void test_raw_surfaces(void)
{
    V9X_R3D_ABI_RAW raw;
    V9X_R3D_SURFACE target;
    V9X_R3D_SURFACE depth;

    /* Inside the mapping: the offset from its base, the rest copied. */
    raw_reset(&raw, V9X_R3D_ABI_FORMAT_RGB565);
    VCHECK(v9x_r3d_validate_raw(&raw, RAW_BASE + 0x40e000ul, RAW_BASE, VRAM,
                                &target) == V9X_R3D_RESULT_OK);
    VCHECK(target.offset == 0x40e000ul);
    VCHECK(target.pitch == 1280ul && target.width == 640ul &&
           target.height == 480ul);
    VCHECK(target.format == V9X_R3D_FORMAT_RGB565);
    VCHECK(target.object == 0);
    VCHECK(v9x_r3d_validate_surface(&target, VRAM, DIM_MAX) ==
           V9X_R3D_RESULT_OK);

    /* The depth buffer 0x96000 above it, as Pixie's was. */
    raw_reset(&raw, 0ul);
    VCHECK(v9x_r3d_validate_raw(&raw, RAW_BASE + 0x4a4000ul, RAW_BASE, VRAM,
                                &depth) == V9X_R3D_RESULT_OK);
    VCHECK(depth.offset == 0x4a4000ul);
    VCHECK(v9x_r3d_validate_depth(&depth, &target, VRAM, DIM_MAX) ==
           V9X_R3D_RESULT_OK);

    /* Outside the mapping, either side, and a null address. */
    VCHECK(v9x_r3d_validate_raw(&raw, RAW_BASE - 2ul, RAW_BASE, VRAM,
                                &depth) == V9X_R3D_RESULT_INVALID);
    VCHECK(v9x_r3d_validate_raw(&raw, RAW_BASE + VRAM, RAW_BASE, VRAM,
                                &depth) == V9X_R3D_RESULT_INVALID);
    VCHECK(v9x_r3d_validate_raw(&raw, 0ul, RAW_BASE, VRAM, &depth) ==
           V9X_R3D_RESULT_INVALID);
    VCHECK(v9x_r3d_validate_raw(0, RAW_BASE, RAW_BASE, VRAM, &depth) ==
           V9X_R3D_RESULT_INVALID);

    /* Inside at its start but running past the end: the layout check
     * refuses it, as it would a surface. */
    raw_reset(&raw, V9X_R3D_ABI_FORMAT_RGB565);
    VCHECK(v9x_r3d_validate_raw(&raw, RAW_BASE + VRAM - 0x1000ul, RAW_BASE,
                                VRAM, &target) == V9X_R3D_RESULT_OK);
    VCHECK(v9x_r3d_validate_surface(&target, VRAM, DIM_MAX) ==
           V9X_R3D_RESULT_INVALID);

    /* A format the interface does not draw to. */
    raw_reset(&raw, V9X_R3D_ABI_FORMAT_ARGB4444);
    VCHECK(v9x_r3d_validate_raw(&raw, RAW_BASE, RAW_BASE, VRAM, &target) ==
           V9X_R3D_RESULT_OK);
    VCHECK(v9x_r3d_validate_surface(&target, VRAM, DIM_MAX) ==
           V9X_R3D_RESULT_INVALID);
}

static void test_draw_raw_target(void)
{
    V9X_R3D_ABI_DRAW d;
    int surface;
    int surface_depth;
    int memory;

    /* A raw target alone. */
    draw_reset(&d, 0);
    d.raw_target.address = &memory;
    VCHECK(v9x_r3d_validate_draw(&d, 7ul, 512ul) == V9X_R3D_RESULT_OK);

    /* With a raw depth buffer. */
    d.raw_depth.address = &memory;
    VCHECK(v9x_r3d_validate_draw(&d, 7ul, 512ul) == V9X_R3D_RESULT_OK);

    /* A raw target with a surface depth buffer, and the reverse. */
    d.raw_depth.address = 0;
    d.depth.surface = &surface_depth;
    VCHECK(v9x_r3d_validate_draw(&d, 7ul, 512ul) == V9X_R3D_RESULT_INVALID);
    draw_reset(&d, &surface);
    d.raw_depth.address = &memory;
    VCHECK(v9x_r3d_validate_draw(&d, 7ul, 512ul) == V9X_R3D_RESULT_INVALID);

    /* Named both ways, and neither. */
    draw_reset(&d, &surface);
    d.raw_target.address = &memory;
    VCHECK(v9x_r3d_validate_draw(&d, 7ul, 512ul) == V9X_R3D_RESULT_INVALID);
    draw_reset(&d, 0);
    VCHECK(v9x_r3d_validate_draw(&d, 7ul, 512ul) == V9X_R3D_RESULT_INVALID);

    /* A surface draw that leaves the raw fields zero, as ABI 4's callers
     * built them, is unchanged. */
    draw_reset(&d, &surface);
    d.depth.surface = &surface_depth;
    VCHECK(v9x_r3d_validate_draw(&d, 7ul, 512ul) == V9X_R3D_RESULT_OK);
}

static float draw_texcoords1[2u * 3u * 65u];

static void test_draw_second_unit(void)
{
    V9X_R3D_ABI_DRAW d;
    V9X_R3D_ABI_LEVEL levels[V9X_R3D_ABI_LEVELS_MAX];
    int target;
    int surface;

    levels_reset(levels);

    /* Both units on CPU levels, the second blending toward its colour. */
    draw_reset(&d, &target);
    d.texture.storage = V9X_R3D_ABI_TEXTURE_CPU;
    d.texture.format = V9X_R3D_ABI_FORMAT_RGB565;
    d.texture.levels = levels;
    d.texture.level_count = 1ul;
    d.texture1 = d.texture;
    d.texture1.color_op = V9X_R3D_ABI_COLOROP_BLEND;
    d.texture1.alpha_op = V9X_R3D_ABI_ALPHAOP_MODULATE;
    d.texture1.env_color = 0x00102030ul;
    d.texcoords1 = draw_texcoords1;
    VCHECK(v9x_r3d_validate_draw(&d, 7ul, 512ul) == V9X_R3D_RESULT_OK);

    /* And on a surface: the HW rule is unit 1's as much as unit 0's. */
    d.texture1.storage = V9X_R3D_ABI_TEXTURE_HW;
    d.texture1.surface.surface = &surface;
    d.texture1.levels = 0;
    d.texture1.level_count = 0ul;
    VCHECK(v9x_r3d_validate_draw(&d, 7ul, 512ul) == V9X_R3D_RESULT_OK);
    d.texture1.levels = levels;
    VCHECK(v9x_r3d_validate_draw(&d, 7ul, 512ul) == V9X_R3D_RESULT_INVALID);

    /* Unit 1 is validated as unit 0 is: a field out of range refuses. */
    draw_reset(&d, &target);
    d.texture.storage = V9X_R3D_ABI_TEXTURE_CPU;
    d.texture.format = V9X_R3D_ABI_FORMAT_RGB565;
    d.texture.levels = levels;
    d.texture.level_count = 1ul;
    d.texture1 = d.texture;
    d.texcoords1 = draw_texcoords1;
    d.texture1.env_color = 0x01000000ul;
    VCHECK(v9x_r3d_validate_draw(&d, 7ul, 512ul) == V9X_R3D_RESULT_INVALID);
    d.texture1.env_color = 0ul;
    d.texture1.storage = 9ul;
    VCHECK(v9x_r3d_validate_draw(&d, 7ul, 512ul) == V9X_R3D_RESULT_INVALID);
    d.texture1.storage = V9X_R3D_ABI_TEXTURE_CPU;
    d.texture1.level_count = 0ul;
    VCHECK(v9x_r3d_validate_draw(&d, 7ul, 512ul) == V9X_R3D_RESULT_INVALID);
    d.texture1.level_count = 1ul;

    /* Coordinates exactly when there is a second unit. */
    d.texcoords1 = 0;
    VCHECK(v9x_r3d_validate_draw(&d, 7ul, 512ul) == V9X_R3D_RESULT_INVALID);
    d.texture1.storage = V9X_R3D_ABI_TEXTURE_NONE;
    VCHECK(v9x_r3d_validate_draw(&d, 7ul, 512ul) == V9X_R3D_RESULT_OK);
    d.texcoords1 = draw_texcoords1;
    VCHECK(v9x_r3d_validate_draw(&d, 7ul, 512ul) == V9X_R3D_RESULT_INVALID);

    /* Unit 1 only with unit 0: a front end with unit 0 off sends its one
     * texture as unit 0. */
    draw_reset(&d, &target);
    d.texture1.storage = V9X_R3D_ABI_TEXTURE_CPU;
    d.texture1.format = V9X_R3D_ABI_FORMAT_RGB565;
    d.texture1.levels = levels;
    d.texture1.level_count = 1ul;
    d.texcoords1 = draw_texcoords1;
    VCHECK(v9x_r3d_validate_draw(&d, 7ul, 512ul) == V9X_R3D_RESULT_INVALID);
}

static void test_draw_header(void)
{
    V9X_R3D_ABI_DRAW d;
    int target;

    draw_reset(&d, &target);
    VCHECK(v9x_r3d_validate_draw(&d, 7ul, 512ul) == V9X_R3D_RESULT_OK);
    VCHECK(v9x_r3d_validate_draw(0, 7ul, 512ul) == V9X_R3D_RESULT_INVALID);

    /* The size first: a caller built against another layout is ABI, even
     * when everything after it would also be wrong. */
    d.struct_bytes = sizeof(d) - 4ul;
    d.generation = 6ul;
    VCHECK(v9x_r3d_validate_draw(&d, 7ul, 512ul) == V9X_R3D_RESULT_ABI);
    d.struct_bytes = sizeof(d) + 4ul;
    VCHECK(v9x_r3d_validate_draw(&d, 7ul, 512ul) == V9X_R3D_RESULT_ABI);

    /* Then the generation, before the payload. */
    draw_reset(&d, &target);
    d.generation = 6ul;
    d.target.surface = 0;
    VCHECK(v9x_r3d_validate_draw(&d, 7ul, 512ul) == V9X_R3D_RESULT_STALE);

    draw_reset(&d, &target);
    d.target.surface = 0;
    VCHECK(v9x_r3d_validate_draw(&d, 7ul, 512ul) == V9X_R3D_RESULT_INVALID);
    draw_reset(&d, &target);
    d.vertices = 0;
    VCHECK(v9x_r3d_validate_draw(&d, 7ul, 512ul) == V9X_R3D_RESULT_INVALID);

    /* The batch bounds, both sides: an oversized batch is refused, never
     * truncated. */
    draw_reset(&d, &target);
    d.triangle_count = 0ul;
    VCHECK(v9x_r3d_validate_draw(&d, 7ul, 512ul) == V9X_R3D_RESULT_INVALID);
    d.triangle_count = V9X_R3D_ABI_BATCH_MAX;
    VCHECK(v9x_r3d_validate_draw(&d, 7ul, 512ul) == V9X_R3D_RESULT_OK);
    d.triangle_count = V9X_R3D_ABI_BATCH_MAX + 1ul;
    VCHECK(v9x_r3d_validate_draw(&d, 7ul, 512ul) == V9X_R3D_RESULT_INVALID);

    draw_reset(&d, &target);
    d.texture.storage = 9ul;
    VCHECK(v9x_r3d_validate_draw(&d, 7ul, 512ul) == V9X_R3D_RESULT_INVALID);
}

static void test_clear_header_and_rects(void)
{
    V9X_R3D_ABI_CLEAR c;
    V9X_R3D_ABI_RECT rects[2];
    int target;

    c.struct_bytes = sizeof(c);
    c.generation = 3ul;
    c.target.surface = &target;
    c.depth.surface = 0;
    c.clear_color = 1ul;
    c.clear_depth = 0ul;
    c.color_value = 0x00102030ul;
    c.depth_value = 0ul;
    c.write_mask = V9X_R3D_ABI_WRITE_RGB;
    c.write_depth = 0ul;
    c.rects = rects;
    c.rect_count = 2ul;
    c.clear_stencil = 0ul;
    c.stencil_value = 0ul;
    c.stencil_write_mask = 0xfful;
    VCHECK(v9x_r3d_validate_clear(&c, 3ul) == V9X_R3D_RESULT_OK);
    VCHECK(v9x_r3d_validate_clear(0, 3ul) == V9X_R3D_RESULT_INVALID);
    c.struct_bytes = 4ul;
    VCHECK(v9x_r3d_validate_clear(&c, 3ul) == V9X_R3D_RESULT_ABI);
    c.struct_bytes = sizeof(c);
    VCHECK(v9x_r3d_validate_clear(&c, 4ul) == V9X_R3D_RESULT_STALE);
    c.clear_depth = 1ul;        /* depth asked for, no depth surface */
    VCHECK(v9x_r3d_validate_clear(&c, 3ul) == V9X_R3D_RESULT_INVALID);
    c.clear_depth = 0ul;
    c.rects = 0;
    VCHECK(v9x_r3d_validate_clear(&c, 3ul) == V9X_R3D_RESULT_INVALID);
    c.rect_count = 0ul;         /* an empty list needs no array */
    VCHECK(v9x_r3d_validate_clear(&c, 3ul) == V9X_R3D_RESULT_OK);
    c.rect_count = 2ul;
    c.rects = rects;
    /* ABI 10: the top byte is the clear's alpha, kept by a target that has
     * one; and the mask's alpha bit, but no wider. */
    c.color_value = 0x80102030ul;
    c.write_mask = V9X_R3D_ABI_WRITE_RGB | V9X_R3D_ABI_WRITE_ALPHA;
    VCHECK(v9x_r3d_validate_clear(&c, 3ul) == V9X_R3D_RESULT_OK);
    c.write_mask = 16ul;
    VCHECK(v9x_r3d_validate_clear(&c, 3ul) == V9X_R3D_RESULT_INVALID);
    c.write_mask = V9X_R3D_ABI_WRITE_RGB;
    /* Depth on the 24-bit full scale (ABI 6): FFFFFFh is the far plane,
     * anything wider is malformed. */
    c.color_value = 0x00102030ul;
    c.depth_value = 0x00fffffful;
    VCHECK(v9x_r3d_validate_clear(&c, 3ul) == V9X_R3D_RESULT_OK);
    c.depth_value = 0x01000000ul;
    VCHECK(v9x_r3d_validate_clear(&c, 3ul) == V9X_R3D_RESULT_INVALID);
    c.depth_value = 0ul;
    /* ABI 9's stencil clear: a depth surface to hold it, byte values. */
    c.clear_stencil = 1ul;      /* stencil asked for, no depth surface */
    VCHECK(v9x_r3d_validate_clear(&c, 3ul) == V9X_R3D_RESULT_INVALID);
    c.depth.surface = &target;
    VCHECK(v9x_r3d_validate_clear(&c, 3ul) == V9X_R3D_RESULT_OK);
    c.stencil_value = 0x100ul;
    VCHECK(v9x_r3d_validate_clear(&c, 3ul) == V9X_R3D_RESULT_INVALID);
    c.stencil_value = 0xfful;
    c.stencil_write_mask = 0x100ul;
    VCHECK(v9x_r3d_validate_clear(&c, 3ul) == V9X_R3D_RESULT_INVALID);
    c.stencil_write_mask = 0xfful;
    VCHECK(v9x_r3d_validate_clear(&c, 3ul) == V9X_R3D_RESULT_OK);
    c.clear_stencil = 0ul;
    c.stencil_value = 0ul;
    c.depth.surface = 0;

    rects[0].left = 0ul;
    rects[0].top = 0ul;
    rects[0].right = 640ul;
    rects[0].bottom = 480ul;
    rects[1].left = 10ul;
    rects[1].top = 10ul;
    rects[1].right = 10ul;
    rects[1].bottom = 20ul;
    VCHECK(v9x_r3d_validate_rects(rects, 2ul, 640ul, 480ul) ==
           V9X_R3D_RESULT_OK);
    rects[1].right = 9ul;
    VCHECK(v9x_r3d_validate_rects(rects, 2ul, 640ul, 480ul) ==
           V9X_R3D_RESULT_INVALID);
    rects[1].right = 10ul;
    rects[0].bottom = 481ul;
    VCHECK(v9x_r3d_validate_rects(rects, 2ul, 640ul, 480ul) ==
           V9X_R3D_RESULT_INVALID);
    VCHECK(v9x_r3d_validate_rects(0, 1ul, 640ul, 480ul) ==
           V9X_R3D_RESULT_INVALID);
    VCHECK(v9x_r3d_validate_rects(0, 0ul, 640ul, 480ul) ==
           V9X_R3D_RESULT_OK);
}

static void tnl_reset(V9X_R3D_ABI_TNL_DRAW *tnl, const V9X_R3D_ABI_DRAW *draw,
                      V9X_R3D_TNL_KEY *key,
                      const V9X_R3D_TNL_CONSTANTS *constants)
{
    unsigned int index;
    unsigned char *bytes = (unsigned char *)key;

    for (index = 0u; index < sizeof(*key); ++index) {
        bytes[index] = 0u;
    }
    key->model = V9X_R3D_TNL_MODEL_GL11;
    tnl->struct_bytes = (v9x_u32)sizeof(*tnl);
    tnl->draw = draw;
    tnl->key = key;
    tnl->constants = constants;
    tnl->viewport_x = 0.0f;
    tnl->viewport_y = 0.0f;
    tnl->viewport_width = 640.0f;
    tnl->viewport_height = 480.0f;
    tnl->depth_near = 0.0f;
    tnl->depth_far = 1.0f;
    tnl->cull = V9X_R3D_ABI_CULL_NONE;
    tnl->provoking = 2ul;
    tnl->indices = 0;
    tnl->index_count = 0ul;
    tnl->vertex_count = 0ul;
    tnl->segments = 0;
    tnl->segment_count = 0ul;
    tnl->normals = 0;
}

/* ABI 7's T&L request, field by field, each refusal beside an acceptance. */
static void test_tnl_header(void)
{
    V9X_R3D_ABI_TNL_DRAW tnl;
    V9X_R3D_ABI_DRAW draw;
    V9X_R3D_TNL_KEY key;
    V9X_R3D_TNL_CONSTANTS constants;
    float zero = 0.0f;

    tnl_reset(&tnl, &draw, &key, &constants);
    VCHECK(v9x_r3d_validate_tnl(&tnl) == V9X_R3D_RESULT_OK);
    VCHECK(v9x_r3d_validate_tnl(0) == V9X_R3D_RESULT_INVALID);
    tnl.struct_bytes = 44ul;
    VCHECK(v9x_r3d_validate_tnl(&tnl) == V9X_R3D_RESULT_ABI);

    tnl_reset(&tnl, &draw, &key, &constants);
    tnl.draw = 0;
    VCHECK(v9x_r3d_validate_tnl(&tnl) == V9X_R3D_RESULT_INVALID);
    tnl_reset(&tnl, &draw, &key, &constants);
    tnl.key = 0;
    VCHECK(v9x_r3d_validate_tnl(&tnl) == V9X_R3D_RESULT_INVALID);
    tnl_reset(&tnl, &draw, &key, &constants);
    tnl.constants = 0;
    VCHECK(v9x_r3d_validate_tnl(&tnl) == V9X_R3D_RESULT_INVALID);

    /* A key with a stray bit. */
    tnl_reset(&tnl, &draw, &key, &constants);
    key.reserved[0] = 1ul;
    VCHECK(v9x_r3d_validate_tnl(&tnl) == V9X_R3D_RESULT_INVALID);

    /* ABI 8: normals exactly when the key reads them. */
    tnl_reset(&tnl, &draw, &key, &constants);
    tnl.normals = &zero;
    VCHECK(v9x_r3d_validate_tnl(&tnl) == V9X_R3D_RESULT_INVALID);
    key.inputs = V9X_R3D_TNL_IN_NORMAL;
    VCHECK(v9x_r3d_validate_tnl(&tnl) == V9X_R3D_RESULT_OK);
    tnl.normals = 0;
    VCHECK(v9x_r3d_validate_tnl(&tnl) == V9X_R3D_RESULT_INVALID);

    /* The viewport: a negative origin and one past the target are allowed
     * (OpenGL permits both); no extent, a corner past the limit or a NaN is
     * not. */
    tnl_reset(&tnl, &draw, &key, &constants);
    tnl.viewport_x = -100.0f;
    tnl.viewport_y = -50.0f;
    tnl.viewport_width = 2000.0f;
    VCHECK(v9x_r3d_validate_tnl(&tnl) == V9X_R3D_RESULT_OK);
    tnl.viewport_width = 0.0f;
    VCHECK(v9x_r3d_validate_tnl(&tnl) == V9X_R3D_RESULT_INVALID);
    tnl_reset(&tnl, &draw, &key, &constants);
    tnl.viewport_height = -1.0f;
    VCHECK(v9x_r3d_validate_tnl(&tnl) == V9X_R3D_RESULT_INVALID);
    tnl_reset(&tnl, &draw, &key, &constants);
    tnl.viewport_x = 16000.0f;
    VCHECK(v9x_r3d_validate_tnl(&tnl) == V9X_R3D_RESULT_INVALID);
    tnl_reset(&tnl, &draw, &key, &constants);
    tnl.viewport_y = zero / zero;
    VCHECK(v9x_r3d_validate_tnl(&tnl) == V9X_R3D_RESULT_INVALID);

    /* Depth range inside [0, 1], either order (glDepthRange(1, 0)). */
    tnl_reset(&tnl, &draw, &key, &constants);
    tnl.depth_near = 1.0f;
    tnl.depth_far = 0.0f;
    VCHECK(v9x_r3d_validate_tnl(&tnl) == V9X_R3D_RESULT_OK);
    tnl.depth_far = 1.5f;
    VCHECK(v9x_r3d_validate_tnl(&tnl) == V9X_R3D_RESULT_INVALID);
    tnl_reset(&tnl, &draw, &key, &constants);
    tnl.depth_near = -0.25f;
    VCHECK(v9x_r3d_validate_tnl(&tnl) == V9X_R3D_RESULT_INVALID);

    tnl_reset(&tnl, &draw, &key, &constants);
    tnl.cull = 3ul;
    VCHECK(v9x_r3d_validate_tnl(&tnl) == V9X_R3D_RESULT_INVALID);
    tnl_reset(&tnl, &draw, &key, &constants);
    tnl.provoking = 0ul;
    VCHECK(v9x_r3d_validate_tnl(&tnl) == V9X_R3D_RESULT_OK);
    tnl.provoking = 1ul;
    VCHECK(v9x_r3d_validate_tnl(&tnl) == V9X_R3D_RESULT_INVALID);

    /* Indexed: whole triangles, both counts inside their limits, and no
     * counts without indices. Whether every index is below vertex_count is
     * the engine's to check as it copies them. */
    {
        static const v9x_u16 indices[6] = { 0u, 1u, 2u, 2u, 1u, 3u };

        tnl_reset(&tnl, &draw, &key, &constants);
        tnl.indices = indices;
        tnl.index_count = 6ul;
        tnl.vertex_count = 4ul;
        VCHECK(v9x_r3d_validate_tnl(&tnl) == V9X_R3D_RESULT_OK);
        tnl.index_count = 5ul;
        VCHECK(v9x_r3d_validate_tnl(&tnl) == V9X_R3D_RESULT_INVALID);
        tnl.index_count = 0ul;
        VCHECK(v9x_r3d_validate_tnl(&tnl) == V9X_R3D_RESULT_INVALID);
        tnl.index_count = V9X_R3D_ABI_TNL_INDICES_MAX + 3ul;
        VCHECK(v9x_r3d_validate_tnl(&tnl) == V9X_R3D_RESULT_INVALID);
        tnl.index_count = 6ul;
        tnl.vertex_count = 0ul;
        VCHECK(v9x_r3d_validate_tnl(&tnl) == V9X_R3D_RESULT_INVALID);
        tnl.vertex_count = V9X_R3D_ABI_TNL_VERTICES_MAX + 1ul;
        VCHECK(v9x_r3d_validate_tnl(&tnl) == V9X_R3D_RESULT_INVALID);
        tnl.indices = 0;
        tnl.vertex_count = 4ul;
        VCHECK(v9x_r3d_validate_tnl(&tnl) == V9X_R3D_RESULT_INVALID);

        /* Segments partition the indices in order from 0, whole
         * triangles each, each with a draw and constants. */
        {
            V9X_R3D_ABI_TNL_SEGMENT seg[2];

            tnl_reset(&tnl, &draw, &key, &constants);
            tnl.indices = indices;
            tnl.index_count = 6ul;
            tnl.vertex_count = 4ul;
            seg[0].draw = &draw;
            seg[0].constants = &constants;
            seg[0].first_index = 0ul;
            seg[0].index_count = 3ul;
            seg[1] = seg[0];
            seg[1].first_index = 3ul;
            tnl.segments = seg;
            tnl.segment_count = 2ul;
            VCHECK(v9x_r3d_validate_tnl(&tnl) == V9X_R3D_RESULT_OK);
            seg[1].first_index = 2ul;
            VCHECK(v9x_r3d_validate_tnl(&tnl) == V9X_R3D_RESULT_INVALID);
            seg[1].first_index = 3ul;
            seg[1].index_count = 6ul;
            VCHECK(v9x_r3d_validate_tnl(&tnl) == V9X_R3D_RESULT_INVALID);
            seg[1].index_count = 3ul;
            seg[1].constants = 0;
            VCHECK(v9x_r3d_validate_tnl(&tnl) == V9X_R3D_RESULT_INVALID);
            seg[1].constants = &constants;
            seg[0].draw = 0;
            VCHECK(v9x_r3d_validate_tnl(&tnl) == V9X_R3D_RESULT_INVALID);
            seg[0].draw = &draw;
            tnl.segment_count = V9X_R3D_ABI_TNL_SEGMENTS_MAX + 1ul;
            VCHECK(v9x_r3d_validate_tnl(&tnl) == V9X_R3D_RESULT_INVALID);
            tnl.segment_count = 0ul;
            VCHECK(v9x_r3d_validate_tnl(&tnl) == V9X_R3D_RESULT_INVALID);
            /* Segments need indices. */
            tnl.segment_count = 2ul;
            tnl.indices = 0;
            tnl.index_count = 0ul;
            tnl.vertex_count = 0ul;
            VCHECK(v9x_r3d_validate_tnl(&tnl) == V9X_R3D_RESULT_INVALID);
        }
    }
}

/*
 * ABI 11's shader draw: its header and generation, a target by surface,
 * vertices and a count as a draw's, one to three stages, and each stage's
 * texture NONE or a valid HW surface. A CPU texture is well formed but not
 * taken: UNSUPPORTED, so the caller draws otherwise. Stages past the count
 * are not read.
 */
static void shader_reset(V9X_R3D_ABI_SHADER_DRAW *d, int *target_surface,
                         int *texture_surface)
{
    V9X_R3D_ABI_DRAW draw;
    unsigned int i;

    draw_reset(&draw, target_surface);
    d->struct_bytes = sizeof(*d);
    d->generation = 7ul;
    d->target.surface = target_surface;
    d->depth.surface = 0;
    d->state = draw.state;
    d->stage_count = 2ul;
    for (i = 0u; i < V9X_R3D_ABI_SHADER_STAGES; ++i) {
        d->stages[i].texture = draw.texture;
        d->stages[i].color_op = 4ul;            /* MODULATE */
        d->stages[i].color_arg1 = 2ul;          /* TEXTURE */
        d->stages[i].color_arg2 = 1ul;          /* CURRENT */
        d->stages[i].alpha_op = 4ul;
        d->stages[i].alpha_arg1 = 2ul;
        d->stages[i].alpha_arg2 = 1ul;
    }
    d->stages[1].texture.storage = V9X_R3D_ABI_TEXTURE_HW;
    d->stages[1].texture.format = V9X_R3D_ABI_FORMAT_RGB565;
    d->stages[1].texture.surface.surface = texture_surface;
    d->texture_factor = 0ul;
    d->specular = 0ul;
    d->vertices = (const float *)draw_vertices;
    d->triangle_count = 1ul;
}

static void test_shader_draw(void)
{
    V9X_R3D_ABI_SHADER_DRAW d;
    int target = 0;
    int texture = 0;

    VCHECK(v9x_r3d_validate_shader_draw(0, 7ul, 512ul) ==
           V9X_R3D_RESULT_INVALID);
    shader_reset(&d, &target, &texture);
    VCHECK(v9x_r3d_validate_shader_draw(&d, 7ul, 512ul) == V9X_R3D_RESULT_OK);
    d.struct_bytes = sizeof(d) - 4u;
    VCHECK(v9x_r3d_validate_shader_draw(&d, 7ul, 512ul) == V9X_R3D_RESULT_ABI);
    shader_reset(&d, &target, &texture);
    VCHECK(v9x_r3d_validate_shader_draw(&d, 8ul, 512ul) ==
           V9X_R3D_RESULT_STALE);
    d.target.surface = 0;
    VCHECK(v9x_r3d_validate_shader_draw(&d, 7ul, 512ul) ==
           V9X_R3D_RESULT_INVALID);
    shader_reset(&d, &target, &texture);
    d.vertices = 0;
    VCHECK(v9x_r3d_validate_shader_draw(&d, 7ul, 512ul) ==
           V9X_R3D_RESULT_INVALID);
    shader_reset(&d, &target, &texture);
    d.triangle_count = 0ul;
    VCHECK(v9x_r3d_validate_shader_draw(&d, 7ul, 512ul) ==
           V9X_R3D_RESULT_INVALID);
    d.triangle_count = V9X_R3D_ABI_BATCH_MAX + 1ul;
    VCHECK(v9x_r3d_validate_shader_draw(&d, 7ul, 512ul) ==
           V9X_R3D_RESULT_INVALID);
    shader_reset(&d, &target, &texture);
    d.stage_count = 0ul;
    VCHECK(v9x_r3d_validate_shader_draw(&d, 7ul, 512ul) ==
           V9X_R3D_RESULT_INVALID);
    d.stage_count = V9X_R3D_ABI_SHADER_STAGES + 1ul;
    VCHECK(v9x_r3d_validate_shader_draw(&d, 7ul, 512ul) ==
           V9X_R3D_RESULT_INVALID);

    /* A HW texture with no surface, or of a target-only layout. */
    shader_reset(&d, &target, &texture);
    d.stages[1].texture.surface.surface = 0;
    VCHECK(v9x_r3d_validate_shader_draw(&d, 7ul, 512ul) ==
           V9X_R3D_RESULT_INVALID);
    shader_reset(&d, &target, &texture);
    d.stages[1].texture.format = V9X_R3D_ABI_FORMAT_XRGB1555;
    VCHECK(v9x_r3d_validate_shader_draw(&d, 7ul, 512ul) ==
           V9X_R3D_RESULT_INVALID);
    /* CPU levels: not taken. */
    shader_reset(&d, &target, &texture);
    d.stages[0].texture.storage = V9X_R3D_ABI_TEXTURE_CPU;
    VCHECK(v9x_r3d_validate_shader_draw(&d, 7ul, 512ul) ==
           V9X_R3D_RESULT_UNSUPPORTED);
    /* A stage past the count is not read, however it is filled. */
    shader_reset(&d, &target, &texture);
    d.stages[2].texture.storage = 99ul;
    VCHECK(v9x_r3d_validate_shader_draw(&d, 7ul, 512ul) == V9X_R3D_RESULT_OK);
}

unsigned int v9x_run_r3d_validate_tests(void)
{
    validate_failures = 0u;
    test_shader_draw();
    test_tnl_header();
    test_surface_layout_and_extent();
    test_depth_against_target();
    test_cpu_levels();
    test_texture_description();
    test_state_ranges();
    test_state_stencil();
    test_draw_header();
    test_draw_second_unit();
    test_raw_surfaces();
    test_draw_raw_target();
    test_clear_header_and_rects();
    if (validate_failures == 0u) {
        printf("PASS: render interface validators\n");
    }
    return validate_failures;
}
