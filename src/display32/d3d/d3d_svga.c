/*
 * VMware SVGA3D's Direct3D engine (docs\plans\vm-family.md, Phase 5).
 *
 * The host draws into surfaces of its own, each backed by guest RAM and
 * never by video memory, which it refuses
 * (docs\decisions\2026-12-15-vm-3d-surfaces-live-in-ram.md). So DirectDraw's
 * surfaces stay where DirectDraw put them, and each one Direct3D uses has a
 * host surface beside it, kept in step here:
 *
 *   valid    the host's copy has the pixels; otherwise the next use copies
 *            them up from video memory
 *   dirty    the host has drawn since, and video memory is behind
 *   written  DirectDraw is about to write video memory under a dirty copy:
 *            once the drawing has gone back, the copy is stale
 *
 * Drawing goes back when the CPU is about to touch that very surface - a
 * Lock of it, a Blt from or to it, a flip to it - through cpu_access, and
 * not on a drain that names none. Until 2026-12-16 every drain wrote every
 * target back, so a texture locked in the middle of a frame put half a
 * frame on the screen, the back buffer being the visible page every other
 * flip (3DMark 2001 SE, boot 40). A Z buffer is written back for a Lock
 * alone; depth_tiled in the limits keeps the CPU from filling one behind
 * the host's back.
 *
 * The state map is d3d_svga_map.c, the commands svga3d_cmd.c, both
 * host-tested. HAL statics are shared by every process, as video memory and
 * the host's surfaces are; a surface is known by its offset in video
 * memory.
 */
#include "ddhal_internal.h"
#include "d3d_internal.h"
#include "d3d_svga.h"
#include "d3d_svga_map.h"
#include "velocity9x/blt_mask.h"
#include "velocity9x/svga3d_pool.h"

#define V9X_D3D_SVGA_PAGE        4096ul
#define V9X_D3D_SVGA_SURFACES    (V9X_SVGA_SID_LIMIT - V9X_SVGA_SID_FIRST)
#define V9X_D3D_SVGA_NONE        0xfffffffful
#define V9X_D3D_SVGA_HASH        256ul
#define V9X_D3D_SVGA_SIDE_MAX    2048ul

#define V9X_D3D_SVGA_LEVELS      12ul    /* 2048 down to 1 */

/* A vertex is D3DTLVERTEX as it stands, eight doublewords, and on a
 * two-unit draw the second unit's pair after it. */
#define V9X_D3D_SVGA_STRIDE      32ul
#define V9X_D3D_SVGA_STRIDE_TWO  40ul
/* Its arrays: position, two colours, and one or two coordinate pairs. */
#define V9X_D3D_SVGA_DECLS       5ul
#define V9X_D3D_SVGA_CHUNK       1024ul  /* triangles in one draw command */

/* Words to ask the stream for: a draw's whole state, and a draw command
 * with its vertices' update. */
#define V9X_D3D_SVGA_STATE_WORDS 512ul
#define V9X_D3D_SVGA_DRAW_WORDS  96ul

/* Coordinates drawn as given, on the floats' bits, which a NaN also fails:
 * 16384.0, the guard band the Direct3D engines here claim. */
#define V9X_D3D_SVGA_GUARD_BITS  0x46800000ul
#define V9X_D3D_SVGA_INF_BITS    0x7f800000ul
#define V9X_D3D_SVGA_ONE_BITS    0x3f800000ul

typedef struct v9x_d3d_svga_surface {
    DWORD used;
    DWORD offset;       /* in video memory */
    DWORD pitch;        /* there */
    DWORD width;
    DWORD height;
    DWORD cell;         /* bytes a pixel in video memory */
    DWORD format;       /* SVGA3D's */
    DWORD host_cell;    /* bytes a pixel in the copy, packed */
    DWORD depth;
    DWORD keyed;        /* an A8R8G8B8 copy with `key`'s texels clear */
    DWORD key;
    /* A texture's mip chain, each level a DirectDraw surface where
     * DirectDraw put it; one level, offset and pitch again, for the rest.
     * The copy holds them one after another, packed. */
    DWORD levels;
    DWORD level_offset[V9X_D3D_SVGA_LEVELS];
    DWORD level_pitch[V9X_D3D_SVGA_LEVELS];
    DWORD page;         /* the copy's, in the block */
    DWORD pages;
    DWORD valid;
    DWORD dirty;
    DWORD written;
    DWORD stamp;        /* the last draw to use it */
    DWORD fence;        /* passed when no command reads the copy */
    DWORD next;         /* in its hash chain */
} V9X_D3D_SVGA_SURFACE;

static V9X_D3D_SVGA_SURFACE v9x_d3d_svga_surfaces[V9X_D3D_SVGA_SURFACES];
static DWORD v9x_d3d_svga_hash[V9X_D3D_SVGA_HASH];
static DWORD v9x_d3d_svga_high;         /* one past the last ever used */
static DWORD v9x_d3d_svga_clock;
static DWORD v9x_d3d_svga_freed_fence;  /* passed when freed pages are free */
static struct v9x_svga3d_pool v9x_d3d_svga_pool;

/* What the host's context holds, so a draw says only what changed. A name
 * never said is not known. */
static DWORD v9x_d3d_svga_render_value[V9X_SVGA3D_RS_COUNT];
static BYTE v9x_d3d_svga_render_known[V9X_SVGA3D_RS_COUNT];
static DWORD v9x_d3d_svga_stage_value[V9X_D3D_SVGA_UNITS]
                                     [V9X_SVGA3D_TS_COUNT];
static BYTE v9x_d3d_svga_stage_known[V9X_D3D_SVGA_UNITS]
                                    [V9X_SVGA3D_TS_COUNT];
static DWORD v9x_d3d_svga_colour_sid;
static DWORD v9x_d3d_svga_depth_sid;
static DWORD v9x_d3d_svga_view_width;
static DWORD v9x_d3d_svga_view_height;

/* 16 and 32 bpp targets, Z16 and D24S8. Drawn inside the guard band as
 * given: the host clips. Direct3D 9 centres pixels on whole coordinates
 * and the render interface's callers on halves, so the engine moves every
 * vertex by centre_offset less a half. */
static const V9X_D3D_ENGINE_LIMITS v9x_d3d_svga_limits = {
    16ul,           /* target_bits_per_pixel */
    8192ul,         /* target_pitch_max */
    8ul,            /* target_pitch_align: nothing needs more, the copy's
                       rows being packed */
    2048ul,         /* target_dimension_max */
    1ul,            /* texture_size_min */
    V9X_D3D_SVGA_SIDE_MAX, /* texture_size_max */
    8192.0f,        /* coordinate_limit */
    16ul,           /* depth_bits_per_pixel */
    8ul,            /* texture_align */
    0ul,            /* clip_in_core */
    1ul,            /* depth_pitch_own */
    0ul,            /* depth_fill_shift */
    2ul,            /* texture_units */
    1ul,            /* pixel_centre_half */
    1ul,            /* depth_tiled: not tiled, but the host's (above) */
    16384ul,        /* target_pitch_max_xrgb8888 */
    24ul,           /* depth32_bits */
    1ul,            /* centre_in_engine */
    2ul,            /* texture_stages */
    0ul,            /* guard_band_ddi6: not measured */
    0ul,            /* dxt_textures */
    0ul,            /* modulate2x */
    0ul,            /* bump_luminance */
    0ul,            /* batch_triangles */
    0ul,            /* indexed_pool_vertices */
    0ul,            /* indexed_two_units */
    8ul             /* stencil_bits: D24S8's top byte */
};

/* The texture formats, in the order they are published. */
typedef struct v9x_d3d_svga_format {
    V9X_D3D_SVGA_LAYOUT layout;
    DWORD format;
} V9X_D3D_SVGA_FORMAT;

#define V9X_D3D_SVGA_FORMATS 5ul

static const V9X_D3D_SVGA_FORMAT v9x_d3d_svga_formats[V9X_D3D_SVGA_FORMATS] = {
    { { 2ul, 0xf800ul, 0x07e0ul, 0x001ful, 0ul }, V9X_SVGA3D_R5G6B5 },
    { { 2ul, 0x7c00ul, 0x03e0ul, 0x001ful, 0x8000ul }, V9X_SVGA3D_A1R5G5B5 },
    { { 2ul, 0x0f00ul, 0x00f0ul, 0x000ful, 0xf000ul }, V9X_SVGA3D_A4R4G4B4 },
    { { 4ul, 0x00ff0000ul, 0x0000ff00ul, 0x000000fful, 0xff000000ul },
      V9X_SVGA3D_A8R8G8B8 },
    /* A8R8G8B8 on the host too: X8R8G8B8 comes back with FFh in the unused
     * byte, which the application may have written and reads again (V9XD32's
     * T1, boot 33). One format for the two also lets a texture that is
     * drawn to keep its one copy. */
    { { 4ul, 0x00ff0000ul, 0x0000ff00ul, 0x000000fful, 0ul },
      V9X_SVGA3D_A8R8G8B8 }
};

static void v9x_d3d_svga_copy_words(void *to, const void *from, DWORD words);
#pragma aux v9x_d3d_svga_copy_words = \
    "cld" \
    "rep movsd" \
    parm [edi] [esi] [ecx] modify exact [edi esi ecx];

/* Rows of whole pixels, 2 or 4 bytes each, between two pitches. */
static void v9x_d3d_svga_copy_rows(BYTE *to, DWORD to_pitch,
                                   const BYTE *from, DWORD from_pitch,
                                   DWORD bytes, DWORD rows)
{
    while (rows-- != 0ul) {
        v9x_d3d_svga_copy_words(to, from, bytes / 4ul);
        if ((bytes & 2ul) != 0ul) {
            *(WORD *)(to + (bytes & ~3ul)) =
                *(const WORD *)(from + (bytes & ~3ul));
        }
        to += to_pitch;
        from += from_pitch;
    }
}

static DWORD v9x_d3d_svga_sid(const V9X_D3D_SVGA_SURFACE *entry)
{
    return (DWORD)(entry - v9x_d3d_svga_surfaces) + V9X_SVGA_SID_FIRST;
}

static BYTE *v9x_d3d_svga_copy_of(const V9X_D3D_SVGA_SURFACE *entry)
{
    return (BYTE *)v9x_hal->engine.ring_linear_base +
           entry->page * V9X_D3D_SVGA_PAGE;
}

static BYTE *v9x_d3d_svga_video_of(const V9X_D3D_SVGA_SURFACE *entry)
{
    return (BYTE *)v9x_hal->fb.linear_base + entry->offset;
}

static DWORD v9x_d3d_svga_bucket(DWORD offset)
{
    return ((offset >> 5) ^ (offset >> 13)) % V9X_D3D_SVGA_HASH;
}

static V9X_D3D_SVGA_SURFACE *v9x_d3d_svga_find(DWORD offset)
{
    DWORD index = v9x_d3d_svga_hash[v9x_d3d_svga_bucket(offset)];

    while (index != V9X_D3D_SVGA_NONE) {
        if (v9x_d3d_svga_surfaces[index].offset == offset) {
            return &v9x_d3d_svga_surfaces[index];
        }
        index = v9x_d3d_svga_surfaces[index].next;
    }
    return 0;
}

/* ------------------------------------------------------------------ */
/* The context.                                                         */

static void v9x_d3d_svga_set_render(struct v9x_svga3d_stream *stream,
                                    DWORD name, DWORD value)
{
    v9x_u32 pair[2];

    if (v9x_d3d_svga_render_known[name] != 0u &&
        v9x_d3d_svga_render_value[name] == value) {
        return;
    }
    pair[0] = name;
    pair[1] = value;
    v9x_svga3d_set_render_states(stream, V9X_SVGA_CID, pair, 1ul);
    v9x_d3d_svga_render_known[name] = 1u;
    v9x_d3d_svga_render_value[name] = value;
}

static void v9x_d3d_svga_set_stage(struct v9x_svga3d_stream *stream,
                                   DWORD unit, DWORD name, DWORD value)
{
    v9x_u32 triple[3];

    if (v9x_d3d_svga_stage_known[unit][name] != 0u &&
        v9x_d3d_svga_stage_value[unit][name] == value) {
        return;
    }
    triple[0] = unit;
    triple[1] = name;
    triple[2] = value;
    v9x_svga3d_set_texture_states(stream, V9X_SVGA_CID, triple, 1ul);
    v9x_d3d_svga_stage_known[unit][name] = 1u;
    v9x_d3d_svga_stage_value[unit][name] = value;
}

static void v9x_d3d_svga_set_colour(struct v9x_svga3d_stream *stream,
                                    DWORD sid)
{
    if (v9x_d3d_svga_colour_sid != sid) {
        v9x_svga3d_set_render_target(stream, V9X_SVGA_CID,
                                     V9X_SVGA3D_RT_COLOR0, sid);
        v9x_d3d_svga_colour_sid = sid;
        /* Direct3D 9 resets the viewport with the target. */
        v9x_d3d_svga_view_width = 0ul;
    }
}

static void v9x_d3d_svga_set_depth(struct v9x_svga3d_stream *stream,
                                   const V9X_D3D_SVGA_SURFACE *entry)
{
    DWORD sid = entry != 0 ? v9x_d3d_svga_sid(entry) : V9X_SVGA3D_INVALID_ID;

    if (v9x_d3d_svga_depth_sid != sid) {
        v9x_svga3d_set_render_target(stream, V9X_SVGA_CID,
                                     V9X_SVGA3D_RT_DEPTH, sid);
        v9x_svga3d_set_render_target(
            stream, V9X_SVGA_CID, V9X_SVGA3D_RT_STENCIL,
            entry != 0 && entry->format == V9X_SVGA3D_Z_D24S8
                ? sid : V9X_SVGA3D_INVALID_ID);
        v9x_d3d_svga_depth_sid = sid;
    }
}

static void v9x_d3d_svga_set_view(struct v9x_svga3d_stream *stream,
                                  DWORD width, DWORD height)
{
    if (v9x_d3d_svga_view_width != width ||
        v9x_d3d_svga_view_height != height) {
        v9x_svga3d_set_viewport(stream, V9X_SVGA_CID, width, height);
        v9x_d3d_svga_view_width = width;
        v9x_d3d_svga_view_height = height;
    }
}

void v9x_d3d_svga_reset(DWORD pages, DWORD reserved)
{
    /* What no draw changes. */
    static const v9x_u32 fixed[] = {
        V9X_SVGA3D_RS_DITHERENABLE, 0ul,
        V9X_SVGA3D_RS_LIGHTINGENABLE, 0ul,
        V9X_SVGA3D_RS_CLIPPLANEENABLE, 0ul,
        V9X_SVGA3D_RS_FILLMODE, V9X_SVGA3D_FILL_SOLID_BOTH,
        /* The core culls before the engine sees a triangle. */
        V9X_SVGA3D_RS_CULLMODE, V9X_SVGA3D_CULL_NONE,
        V9X_SVGA3D_RS_FRONTWINDING, V9X_SVGA3D_WINDING_CW,
        V9X_SVGA3D_RS_COORDINATETYPE, V9X_SVGA3D_LEFTHANDED,
        V9X_SVGA3D_RS_VERTEXMATERIALENABLE, 0ul,
        V9X_SVGA3D_RS_STENCILENABLE2SIDED, 0ul,
        /* The alpha of a texture that has none (d3d_svga_map.c). */
        V9X_SVGA3D_RS_TEXTUREFACTOR, 0xfffffffful
    };
    static const v9x_u32 stages[] = {
        0ul, V9X_SVGA3D_TS_COLORARG1, V9X_SVGA3D_TA_TEXTURE,
        0ul, V9X_SVGA3D_TS_COLORARG2, V9X_SVGA3D_TA_DIFFUSE,
        0ul, V9X_SVGA3D_TS_ALPHAARG2, V9X_SVGA3D_TA_DIFFUSE,
        1ul, V9X_SVGA3D_TS_COLORARG1, V9X_SVGA3D_TA_TEXTURE,
        1ul, V9X_SVGA3D_TS_COLORARG2, V9X_SVGA3D_TA_PREVIOUS,
        1ul, V9X_SVGA3D_TS_ALPHAARG2, V9X_SVGA3D_TA_PREVIOUS,
        2ul, V9X_SVGA3D_TS_COLOROP, V9X_SVGA3D_TC_DISABLE,
        2ul, V9X_SVGA3D_TS_ALPHAOP, V9X_SVGA3D_TC_DISABLE
    };
    struct v9x_svga3d_stream *stream =
        v9x_svga_stream(V9X_D3D_SVGA_STATE_WORDS);
    DWORD index;

    v9x_svga3d_pool_init(&v9x_d3d_svga_pool, pages, reserved);
    for (index = 0ul; index < V9X_D3D_SVGA_SURFACES; ++index) {
        v9x_d3d_svga_surfaces[index].used = 0ul;
    }
    for (index = 0ul; index < V9X_D3D_SVGA_HASH; ++index) {
        v9x_d3d_svga_hash[index] = V9X_D3D_SVGA_NONE;
    }
    for (index = 0ul; index < V9X_SVGA3D_RS_COUNT; ++index) {
        v9x_d3d_svga_render_known[index] = 0u;
    }
    for (index = 0ul; index < V9X_SVGA3D_TS_COUNT; ++index) {
        v9x_d3d_svga_stage_known[0][index] = 0u;
        v9x_d3d_svga_stage_known[1][index] = 0u;
    }
    v9x_d3d_svga_high = 0ul;
    v9x_d3d_svga_clock = 0ul;
    v9x_d3d_svga_freed_fence = v9x_svga_fence() - 1ul;
    v9x_d3d_svga_colour_sid = V9X_SVGA3D_INVALID_ID;
    v9x_d3d_svga_depth_sid = V9X_SVGA3D_INVALID_ID;
    v9x_d3d_svga_view_width = 0ul;

    v9x_svga3d_set_render_states(stream, V9X_SVGA_CID, fixed,
                                 sizeof(fixed) / 8ul);
    v9x_svga3d_set_texture_states(stream, V9X_SVGA_CID, stages,
                                  sizeof(stages) / 12ul);
    v9x_svga3d_set_zrange(stream, V9X_SVGA_CID, 0ul, V9X_D3D_SVGA_ONE_BITS);
}

/* ------------------------------------------------------------------ */
/* The surfaces.                                                        */

/* Queue the host's write-back of a dirty surface into its copy. */
static void v9x_d3d_svga_read_back(V9X_D3D_SVGA_SURFACE *entry)
{
    v9x_svga3d_readback_gb_surface(v9x_svga_stream(16ul),
                                   v9x_d3d_svga_sid(entry));
    entry->fence = v9x_svga_fence();
}

/* And, once that is done, the copy into video memory. */
static int v9x_d3d_svga_put_back(V9X_D3D_SVGA_SURFACE *entry)
{
    DWORD bytes = entry->width * entry->cell;

    if (!v9x_svga_wait(entry->fence)) {
        return 0;
    }
    v9x_d3d_svga_copy_rows(v9x_d3d_svga_video_of(entry), entry->pitch,
                           v9x_d3d_svga_copy_of(entry), bytes, bytes,
                           entry->height);
    entry->dirty = 0ul;
    if (entry->written != 0ul) {
        entry->written = 0ul;
        entry->valid = 0ul;
    }
    return 1;
}

static int v9x_d3d_svga_flush(V9X_D3D_SVGA_SURFACE *entry)
{
    if (entry->dirty == 0ul) {
        return 1;
    }
    v9x_d3d_svga_read_back(entry);
    return v9x_d3d_svga_put_back(entry);
}

/* The host's surface and its pages given up, whatever it held. */
static void v9x_d3d_svga_drop(V9X_D3D_SVGA_SURFACE *entry)
{
    struct v9x_svga3d_stream *stream = v9x_svga_stream(64ul);
    DWORD sid = v9x_d3d_svga_sid(entry);
    DWORD index = (DWORD)(entry - v9x_d3d_svga_surfaces);
    DWORD unit;
    DWORD *link = &v9x_d3d_svga_hash[v9x_d3d_svga_bucket(entry->offset)];

    while (*link != V9X_D3D_SVGA_NONE && *link != index) {
        link = &v9x_d3d_svga_surfaces[*link].next;
    }
    if (*link == index) {
        *link = entry->next;
    }
    if (v9x_d3d_svga_colour_sid == sid) {
        v9x_d3d_svga_set_colour(stream, V9X_SVGA3D_INVALID_ID);
    }
    if (v9x_d3d_svga_depth_sid == sid) {
        v9x_d3d_svga_set_depth(stream, 0);
    }
    for (unit = 0ul; unit < V9X_D3D_SVGA_UNITS; ++unit) {
        if (v9x_d3d_svga_stage_known[unit][V9X_SVGA3D_TS_BIND_TEXTURE] !=
                0u &&
            v9x_d3d_svga_stage_value[unit][V9X_SVGA3D_TS_BIND_TEXTURE] ==
                sid) {
            v9x_d3d_svga_set_stage(stream, unit, V9X_SVGA3D_TS_BIND_TEXTURE,
                                   V9X_SVGA3D_INVALID_ID);
        }
    }
    v9x_svga3d_bind_gb_surface(stream, sid, V9X_SVGA3D_INVALID_ID);
    v9x_svga3d_destroy_gb_surface(stream, sid);
    v9x_svga3d_destroy_mob(stream, sid);
    v9x_svga3d_pool_give(&v9x_d3d_svga_pool, entry->page, entry->pages);
    v9x_d3d_svga_freed_fence = v9x_svga_fence();
    entry->used = 0ul;
}

/* The surface longest unused, other than by this draw, makes room. */
static int v9x_d3d_svga_evict(void)
{
    V9X_D3D_SVGA_SURFACE *oldest = 0;
    DWORD index;

    for (index = 0ul; index < v9x_d3d_svga_high; ++index) {
        V9X_D3D_SVGA_SURFACE *entry = &v9x_d3d_svga_surfaces[index];

        if (entry->used != 0ul && entry->stamp != v9x_d3d_svga_clock &&
            (oldest == 0 || entry->stamp < oldest->stamp)) {
            oldest = entry;
        }
    }
    if (oldest == 0 || !v9x_d3d_svga_flush(oldest)) {
        return 0;
    }
    v9x_d3d_svga_drop(oldest);
    return 1;
}

/* Level `level`'s edge for a base edge of `edge`. */
static DWORD v9x_d3d_svga_edge(DWORD edge, DWORD level)
{
    edge >>= level;
    return edge != 0ul ? edge : 1ul;
}

/* Whether the entry stands for the wanted surface, its levels included. */
static int v9x_d3d_svga_same(const V9X_D3D_SVGA_SURFACE *entry,
                             const V9X_D3D_SVGA_SURFACE *wanted)
{
    DWORD level;

    if (entry->width != wanted->width || entry->height != wanted->height ||
        entry->format != wanted->format || entry->keyed != wanted->keyed ||
        entry->key != wanted->key || entry->levels != wanted->levels) {
        return 0;
    }
    for (level = 0ul; level < entry->levels; ++level) {
        if (entry->level_offset[level] != wanted->level_offset[level] ||
            entry->level_pitch[level] != wanted->level_pitch[level]) {
            return 0;
        }
    }
    return 1;
}

/* Whether `bytes` from `offset` lie in video memory, or in the texture heap
 * in guest RAM (engine.pool_offset, which may wrap). */
static int v9x_d3d_svga_inside(DWORD offset, DWORD bytes)
{
    DWORD vram = v9x_hal->fb.vram_bytes;
    DWORD heap = v9x_hal->engine.pool_bytes;

    if (offset < vram) {
        return bytes <= vram - offset;
    }
    offset -= v9x_hal->engine.pool_offset;
    return offset < heap && bytes <= heap - offset;
}

/* The bytes of the wanted surface's copy, or 0 when a level is not whole
 * inside one of them. */
static DWORD v9x_d3d_svga_bytes(const V9X_D3D_SVGA_SURFACE *wanted)
{
    DWORD bytes = 0ul;
    DWORD level;

    if (wanted->width == 0ul || wanted->height == 0ul ||
        wanted->width > V9X_D3D_SVGA_SIDE_MAX ||
        wanted->height > V9X_D3D_SVGA_SIDE_MAX) {
        return 0ul;
    }
    for (level = 0ul; level < wanted->levels; ++level) {
        DWORD width = v9x_d3d_svga_edge(wanted->width, level);
        DWORD height = v9x_d3d_svga_edge(wanted->height, level);

        if (wanted->level_pitch[level] < width * wanted->cell ||
            !v9x_d3d_svga_inside(wanted->level_offset[level],
                                 wanted->level_pitch[level] * height)) {
            return 0ul;
        }
        bytes += width * wanted->host_cell * height;
    }
    return bytes;
}

/* A surface wanted by a draw or a fill, as the caller knows it: the fields
 * of V9X_D3D_SVGA_SURFACE from offset to level_pitch. */
static V9X_D3D_SVGA_SURFACE *v9x_d3d_svga_obtain(
    const V9X_D3D_SVGA_SURFACE *wanted)
{
    V9X_D3D_SVGA_SURFACE *entry = v9x_d3d_svga_find(wanted->offset);
    struct v9x_svga3d_stream *stream;
    DWORD bytes;
    DWORD page;
    DWORD index;
    DWORD sid;

    if (entry != 0) {
        if (v9x_d3d_svga_same(entry, wanted)) {
            entry->stamp = v9x_d3d_svga_clock;
            return entry;
        }
        if (!v9x_d3d_svga_flush(entry)) {
            return 0;
        }
        v9x_d3d_svga_drop(entry);
    }
    bytes = v9x_d3d_svga_bytes(wanted);
    if (bytes == 0ul) {
        return 0;
    }

    for (;;) {
        for (index = 0ul; index < V9X_D3D_SVGA_SURFACES; ++index) {
            if (v9x_d3d_svga_surfaces[index].used == 0ul) {
                break;
            }
        }
        page = V9X_SVGA3D_POOL_NONE;
        if (index < V9X_D3D_SVGA_SURFACES) {
            page = v9x_svga3d_pool_take(
                &v9x_d3d_svga_pool,
                (bytes + V9X_D3D_SVGA_PAGE - 1ul) / V9X_D3D_SVGA_PAGE);
        }
        if (page != V9X_SVGA3D_POOL_NONE) {
            break;
        }
        if (!v9x_d3d_svga_evict()) {
            return 0;
        }
    }

    entry = &v9x_d3d_svga_surfaces[index];
    *entry = *wanted;
    entry->used = 1ul;
    entry->page = page;
    entry->pages = (bytes + V9X_D3D_SVGA_PAGE - 1ul) / V9X_D3D_SVGA_PAGE;
    entry->valid = 0ul;
    entry->dirty = 0ul;
    entry->written = 0ul;
    entry->stamp = v9x_d3d_svga_clock;
    entry->fence = v9x_d3d_svga_freed_fence;
    entry->next = v9x_d3d_svga_hash[v9x_d3d_svga_bucket(entry->offset)];
    v9x_d3d_svga_hash[v9x_d3d_svga_bucket(entry->offset)] = index;
    if (index >= v9x_d3d_svga_high) {
        v9x_d3d_svga_high = index + 1ul;
    }

    sid = v9x_d3d_svga_sid(entry);
    stream = v9x_svga_stream(64ul);
    v9x_svga3d_define_mob(
        stream, sid,
        entry->pages == 1ul ? V9X_SVGA3D_MOBFMT_PT_0
                            : V9X_SVGA3D_MOBFMT_RANGE,
        v9x_hal->engine.reserve_offset / V9X_D3D_SVGA_PAGE + page, bytes);
    /* A colour surface may be drawn to and sampled in turn. */
    v9x_svga3d_define_gb_mipmap(
        stream, sid,
        entry->depth != 0ul ? V9X_SVGA3D_SURFACE_HINT_DEPTHSTENCIL
                            : V9X_SVGA3D_SURFACE_HINT_RENDERTARGET |
                                  V9X_SVGA3D_SURFACE_HINT_TEXTURE,
        entry->format, entry->width, entry->height, entry->levels);
    v9x_svga3d_bind_gb_surface(stream, sid, sid);
    return entry;
}

/* Keyed texels, a pixel at a time, into an A8R8G8B8 copy. */
static void v9x_d3d_svga_key_rows(DWORD *to, const BYTE *from, DWORD pitch,
                                  DWORD width, DWORD height, DWORD key,
                                  const V9X_D3D_SVGA_LAYOUT *layout)
{
    DWORD x;
    DWORD y;

    for (y = 0ul; y < height; ++y) {
        for (x = 0ul; x < width; ++x) {
            DWORD texel = layout->bytes == 2ul
                              ? (DWORD)((const WORD *)from)[x]
                              : ((const DWORD *)from)[x];

            *to++ = v9x_d3d_svga_key_texel(layout, key, texel);
        }
        from += pitch;
    }
}

/* The host's copy brought up from video memory if it is behind. `layout`
 * is a keyed copy's source format, else null. */
static int v9x_d3d_svga_refresh(V9X_D3D_SVGA_SURFACE *entry,
                                const V9X_D3D_SVGA_LAYOUT *layout)
{
    BYTE *to = v9x_d3d_svga_copy_of(entry);
    DWORD level;

    /* A write that was announced and then never came to a drain went
     * nowhere: the host's drawing is still the surface. */
    entry->written = 0ul;
    if (entry->valid != 0ul) {
        return 1;
    }
    if (!v9x_svga_wait(entry->fence)) {
        return 0;
    }
    for (level = 0ul; level < entry->levels; ++level) {
        const BYTE *from = (const BYTE *)v9x_hal->fb.linear_base +
                           entry->level_offset[level];
        DWORD width = v9x_d3d_svga_edge(entry->width, level);
        DWORD height = v9x_d3d_svga_edge(entry->height, level);

        if (entry->keyed != 0ul) {
            v9x_d3d_svga_key_rows((DWORD *)to, from,
                                  entry->level_pitch[level], width, height,
                                  entry->key, layout);
        } else {
            v9x_d3d_svga_copy_rows(to, width * entry->cell, from,
                                   entry->level_pitch[level],
                                   width * entry->cell, height);
        }
        to += width * entry->host_cell * height;
    }
    v9x_svga3d_update_gb_surface(v9x_svga_stream(16ul),
                                 v9x_d3d_svga_sid(entry));
    entry->fence = v9x_svga_fence();
    entry->valid = 1ul;
    return 1;
}

/*
 * A flip. The host shows the page at offset 0 and no other, and DirectDraw
 * exchanges the two buffers' addresses after a flip, so every other frame
 * is drawn in that page. Such a frame was drawn on the host and reached the
 * page whole when the flip named it (cpu_access); the others are copied
 * there. What a
 * program draws in that page with the CPU is seen as it is drawn.
 */
int v9x_d3d_svga_show(DWORD offset)
{
    V9X_D3D_SVGA_SURFACE *entry;
    DWORD bytes = v9x_hal->fb.visible_bytes;

    if (offset == 0ul) {
        return 1;
    }
    if (bytes == 0ul || offset < bytes || offset > v9x_hal->fb.vram_bytes ||
        bytes > v9x_hal->fb.vram_bytes - offset) {
        return 0;
    }
    v9x_d3d_svga_copy_words((void *)v9x_hal->fb.linear_base,
                            (const void *)(v9x_hal->fb.linear_base + offset),
                            bytes / 4ul);
    entry = v9x_d3d_svga_find(0ul);
    if (entry != 0) {
        entry->valid = 0ul;
    }
    return 1;
}

/* Whether what is drawn in this surface should be seen at once: the primary
 * itself, not a back buffer that a flip put at the visible page. */
static int v9x_d3d_svga_on_screen(const V9X_DD_SURFACE_LCL *surface,
                                  DWORD offset)
{
    return offset < v9x_hal->fb.visible_bytes &&
           (surface == 0 ||
            (surface->ddsCaps & V9X_DDSCAPS_PRIMARYSURFACE) != 0ul ||
            v9x_present_gdi_may_draw());
}

/* ------------------------------------------------------------------ */
/* What the surfaces are.                                               */

static const V9X_D3D_SVGA_FORMAT *v9x_d3d_svga_format_of(
    const V9X_DD_SURFACE_LCL *surface)
{
    const V9X_DDPIXELFORMAT *format;
    DWORD alpha;
    DWORD index;

    if (surface == 0 || surface->lpGbl == 0) {
        return 0;
    }
    format = (surface->dwFlags & V9X_DDRAWISURF_HASPIXELFORMAT) != 0ul
                 ? &surface->lpGbl->ddpfSurface
                 : &v9x_hal->info.vmiData.ddpfDisplay;
    if ((format->dwFlags & V9X_DDPF_RGB) == 0ul) {
        return 0;
    }
    alpha = (format->dwFlags & V9X_DDPF_ALPHAPIXELS) != 0ul
                ? format->dwRGBAlphaBitMask : 0ul;
    for (index = 0ul; index < V9X_D3D_SVGA_FORMATS; ++index) {
        const V9X_D3D_SVGA_LAYOUT *layout =
            &v9x_d3d_svga_formats[index].layout;

        if (format->dwRGBBitCount == layout->bytes * 8ul &&
            format->dwRBitMask == layout->red_mask &&
            format->dwGBitMask == layout->green_mask &&
            format->dwBBitMask == layout->blue_mask &&
            alpha == layout->alpha_mask) {
            return &v9x_d3d_svga_formats[index];
        }
    }
    return 0;
}

static int v9x_d3d_svga_texture_format(const V9X_DD_SURFACE_LCL *surface,
                                       DWORD *format_out)
{
    const V9X_D3D_SVGA_FORMAT *entry;

    if (format_out == 0) {
        return 0;
    }
    entry = v9x_d3d_svga_format_of(surface);
    *format_out = entry != 0 ? entry->format : 0ul;
    return entry != 0;
}

static void v9x_d3d_svga_want(V9X_D3D_SVGA_SURFACE *wanted, DWORD offset,
                              DWORD pitch, DWORD width, DWORD height,
                              DWORD cell, DWORD format)
{
    wanted->offset = offset;
    wanted->pitch = pitch;
    wanted->width = width;
    wanted->height = height;
    wanted->cell = cell;
    wanted->host_cell = cell;
    wanted->format = format;
    wanted->depth = 0ul;
    wanted->keyed = 0ul;
    wanted->key = 0ul;
    wanted->levels = 1ul;
    wanted->level_offset[0] = offset;
    wanted->level_pitch[0] = pitch;
}

/*
 * The levels below a texture's top: each is a surface attached to the one
 * above. The chain ends at the first that is missing, not half the size of
 * the last, or not in video memory.
 */
static void v9x_d3d_svga_want_levels(V9X_D3D_SVGA_SURFACE *wanted,
                                     const V9X_DD_SURFACE_LCL *surface)
{
    while (wanted->levels < V9X_D3D_SVGA_LEVELS &&
           (wanted->width >> (wanted->levels - 1ul) > 1ul ||
            wanted->height >> (wanted->levels - 1ul) > 1ul)) {
        const V9X_DD_ATTACH_NODE *node =
            (const V9X_DD_ATTACH_NODE *)surface->lpAttachList;
        const V9X_DD_SURFACE_LCL *next = 0;
        DWORD offset;

        while (node != 0) {
            if (node->object != 0 && node->object != surface &&
                (node->object->ddsCaps & V9X_DDSCAPS_MIPMAP) != 0ul) {
                next = node->object;
                break;
            }
            node = node->next;
        }
        if (next == 0 || next->lpGbl == 0 || next->lpGbl->lPitch <= 0l ||
            (next->ddsCaps & V9X_DDSCAPS_SYSTEMMEMORY) != 0ul ||
            (DWORD)next->lpGbl->wWidth !=
                v9x_d3d_svga_edge(wanted->width, wanted->levels) ||
            (DWORD)next->lpGbl->wHeight !=
                v9x_d3d_svga_edge(wanted->height, wanted->levels)) {
            return;
        }
        offset = v9x_surface_sample_offset(next);
        if (offset == 0xfffffffful) {
            return;
        }
        wanted->level_offset[wanted->levels] = offset;
        wanted->level_pitch[wanted->levels] = (DWORD)next->lpGbl->lPitch;
        ++wanted->levels;
        surface = next;
    }
}

static void v9x_d3d_svga_want_target(V9X_D3D_SVGA_SURFACE *wanted,
                                     const V9X_R3D_SURFACE *target)
{
    v9x_d3d_svga_want(wanted, target->offset, target->pitch, target->width,
                      target->height,
                      target->format == V9X_R3D_FORMAT_XRGB8888 ? 4ul : 2ul,
                      target->format == V9X_R3D_FORMAT_XRGB8888
                          ? V9X_SVGA3D_A8R8G8B8
                          : target->format == V9X_R3D_FORMAT_XRGB1555
                                ? V9X_SVGA3D_X1R5G5B5 : V9X_SVGA3D_R5G6B5);
}

static void v9x_d3d_svga_want_depth(V9X_D3D_SVGA_SURFACE *wanted,
                                    DWORD offset, DWORD pitch, DWORD width,
                                    DWORD height, DWORD cell)
{
    v9x_d3d_svga_want(wanted, offset, pitch, width, height, cell,
                      cell == 4ul ? V9X_SVGA3D_Z_D24S8 : V9X_SVGA3D_Z_D16);
    wanted->depth = 1ul;
}

/* The bound texture and its chain. 0 for one this engine does not sample. */
static int v9x_d3d_svga_want_texture(V9X_D3D_SVGA_SURFACE *wanted,
                                     const V9X_R3D_TEXTURE *sampler,
                                     V9X_D3D_SVGA_TEXTURE *resolved,
                                     const V9X_D3D_SVGA_LAYOUT **layout)
{
    const V9X_DD_SURFACE_LCL *surface =
        (const V9X_DD_SURFACE_LCL *)sampler->object;
    const V9X_D3D_SVGA_FORMAT *format;
    DWORD offset;

    resolved->known = 0;
    resolved->has_alpha = 0;
    resolved->has_key = 0;
    resolved->levels = 1ul;
    if (surface == 0 || surface->lpGbl == 0 ||
        (surface->ddsCaps & V9X_DDSCAPS_SYSTEMMEMORY) != 0ul ||
        surface->lpGbl->lPitch <= 0l) {
        return 0;
    }
    offset = v9x_surface_sample_offset(surface);
    format = v9x_d3d_svga_format_of(surface);
    if (offset == 0xfffffffful || format == 0) {
        return 0;
    }
    v9x_d3d_svga_want(wanted, offset, (DWORD)surface->lpGbl->lPitch,
                      (DWORD)surface->lpGbl->wWidth,
                      (DWORD)surface->lpGbl->wHeight, format->layout.bytes,
                      format->format);
    if ((surface->ddsCaps & V9X_DDSCAPS_MIPMAP) != 0ul) {
        v9x_d3d_svga_want_levels(wanted, surface);
        resolved->levels = wanted->levels;
    }
    *layout = &format->layout;
    resolved->known = 1;
    resolved->has_alpha = format->layout.alpha_mask != 0ul;
    resolved->has_key =
        (surface->dwFlags & V9X_DDRAWISURF_HASCKEYSRCBLT) != 0ul;
    if (resolved->has_key) {
        wanted->key = surface->ddckCKSrcBltLow;
    }
    return 1;
}

/* Both units' textures, whichever the draw has. */
static void v9x_d3d_svga_want_textures(const V9X_R3D_DRAW *draw,
                                       V9X_D3D_SVGA_SURFACE *wanted,
                                       V9X_D3D_SVGA_TEXTURE *resolved,
                                       const V9X_D3D_SVGA_LAYOUT **layouts)
{
    layouts[0] = 0;
    layouts[1] = 0;
    (void)v9x_d3d_svga_want_texture(&wanted[0], &draw->texture, &resolved[0],
                                    &layouts[0]);
    resolved[1].known = 0;
    if (draw->texcoords1 != 0) {
        (void)v9x_d3d_svga_want_texture(&wanted[1], &draw->texture1,
                                        &resolved[1], &layouts[1]);
    }
}

/* ------------------------------------------------------------------ */
/* Drawing.                                                             */

static int v9x_d3d_svga_ready(void)
{
    return v9x_hal != 0 &&
        (v9x_hal->engine.engine_caps & V9X_DD_ENGINE_CAP_D3D) != 0ul &&
        v9x_engine32_svga.ready();
}

static void v9x_d3d_svga_count_refusal(const V9X_R3D_DRAW *draw,
                                       DWORD reason)
{
    V9X_D3D_DIAGNOSTICS *diagnostics = &v9x_hal->d3d_diagnostics;

    ++diagnostics->m64_refused;
    diagnostics->m64_policy_last = reason;
    if (reason < 20ul) {
        ++diagnostics->m64_policy_counts[reason];
    }
    if (reason == V9X_D3D_SVGA_REFUSE_OP && draw->texture.op < 32ul) {
        diagnostics->m64_texop_refused_mask |= 1ul << draw->texture.op;
    }
    if (reason == V9X_D3D_SVGA_REFUSE_BLEND) {
        diagnostics->blend_last_pair =
            (draw->src_blend << 16) | (draw->dst_blend & 0xfffful);
    }
}

/*
 * Triangles into the vertex buffer, each vertex moved onto Direct3D's
 * pixel centres. One with a coordinate past the guard band or not finite
 * is dropped, as the core's clipper would refuse it, and so is a textured
 * one with no positive 1/w. Untextured, a 1/w of no use is 1: nothing
 * reads it but the host's transform. uv1 is the second unit's pairs, or
 * null. Returns the triangles written.
 */
static DWORD v9x_d3d_svga_write_triangles(DWORD *to,
                                          const V9X_R3D_VERTEX *vertices,
                                          const float *uv1,
                                          DWORD triangles, float shift,
                                          int textured)
{
    DWORD stride = (uv1 != 0 ? V9X_D3D_SVGA_STRIDE_TWO
                             : V9X_D3D_SVGA_STRIDE) / 4ul;
    DWORD written = 0ul;
    DWORD corner;

    for (; triangles != 0ul; --triangles, vertices += 3) {
        DWORD *at = to + written * 3ul * stride;
        const DWORD *pairs = (const DWORD *)uv1;
        int good = 1;

        for (corner = 0ul; corner < 3ul; ++corner) {
            const DWORD *from = (const DWORD *)&vertices[corner];
            DWORD rhw = from[3];

            if ((from[0] & 0x7ffffffful) >= V9X_D3D_SVGA_GUARD_BITS ||
                (from[1] & 0x7ffffffful) >= V9X_D3D_SVGA_GUARD_BITS ||
                (from[2] & 0x7ffffffful) >= V9X_D3D_SVGA_INF_BITS) {
                good = 0;
                break;
            }
            /* Positive and finite: above 0 and below infinity as bits. */
            if (rhw - 1ul >= V9X_D3D_SVGA_INF_BITS - 1ul) {
                if (textured) {
                    good = 0;
                    break;
                }
                rhw = V9X_D3D_SVGA_ONE_BITS;
            }
            *(float *)&at[0] = vertices[corner].sx + shift;
            *(float *)&at[1] = vertices[corner].sy + shift;
            at[2] = from[2];
            at[3] = rhw;
            at[4] = from[4];
            at[5] = from[5];
            at[6] = from[6];
            at[7] = from[7];
            if (pairs != 0) {
                at[8] = pairs[corner * 2ul];
                at[9] = pairs[corner * 2ul + 1ul];
            }
            at += stride;
        }
        if (uv1 != 0) {
            uv1 += 6;
        }
        if (good) {
            ++written;
        } else {
            ++v9x_hal->d3d_diagnostics.m64_degenerate;
        }
    }
    return written;
}

/* The draw's states, said where they changed. */
static void v9x_d3d_svga_say(const V9X_D3D_SVGA_STATE *state,
                             const V9X_D3D_SVGA_SURFACE *target,
                             const V9X_D3D_SVGA_SURFACE *depth,
                             V9X_D3D_SVGA_SURFACE *const *textures)
{
    struct v9x_svga3d_stream *stream =
        v9x_svga_stream(V9X_D3D_SVGA_STATE_WORDS);
    DWORD index;
    DWORD unit;

    /* A target still bound as a texture is unbound before it is drawn to,
     * and the new textures bound once the target has changed. */
    for (unit = 0ul; unit < V9X_D3D_SVGA_UNITS; ++unit) {
        if (textures[unit] == 0) {
            v9x_d3d_svga_set_stage(stream, unit, V9X_SVGA3D_TS_BIND_TEXTURE,
                                   V9X_SVGA3D_INVALID_ID);
        }
    }
    v9x_d3d_svga_set_colour(stream, v9x_d3d_svga_sid(target));
    v9x_d3d_svga_set_depth(stream, depth);
    v9x_d3d_svga_set_view(stream, target->width, target->height);
    for (index = 0ul; index < state->render_count; ++index) {
        v9x_d3d_svga_set_render(stream, state->render[index * 2ul],
                                state->render[index * 2ul + 1ul]);
    }
    for (unit = 0ul; unit < V9X_D3D_SVGA_UNITS; ++unit) {
        if (textures[unit] != 0) {
            v9x_d3d_svga_set_stage(stream, unit, V9X_SVGA3D_TS_BIND_TEXTURE,
                                   v9x_d3d_svga_sid(textures[unit]));
        }
        for (index = 0ul; index < state->texture_count[unit]; ++index) {
            v9x_d3d_svga_set_stage(stream, unit,
                                   state->texture[unit][index * 2ul],
                                   state->texture[unit][index * 2ul + 1ul]);
        }
    }
    if (state->scissor_enable != 0ul) {
        v9x_svga3d_set_scissor(stream, V9X_SVGA_CID, &state->scissor);
    }
}

static int v9x_d3d_svga_draw(const V9X_R3D_DRAW *draw,
                             const V9X_R3D_VERTEX *vertices,
                             DWORD triangle_count)
{
    static const struct v9x_svga3d_decl layout_of[V9X_D3D_SVGA_DECLS] = {
        { V9X_SVGA3D_DECLTYPE_FLOAT4, V9X_SVGA3D_DECLUSAGE_POSITIONT, 0ul,
          0ul },
        { V9X_SVGA3D_DECLTYPE_D3DCOLOR, V9X_SVGA3D_DECLUSAGE_COLOR, 0ul,
          16ul },
        { V9X_SVGA3D_DECLTYPE_D3DCOLOR, V9X_SVGA3D_DECLUSAGE_COLOR, 1ul,
          20ul },
        { V9X_SVGA3D_DECLTYPE_FLOAT2, V9X_SVGA3D_DECLUSAGE_TEXCOORD, 0ul,
          24ul },
        { V9X_SVGA3D_DECLTYPE_FLOAT2, V9X_SVGA3D_DECLUSAGE_TEXCOORD, 1ul,
          32ul }
    };
    /* Static, as HAL callbacks run on small stacks, one at a time. */
    static V9X_D3D_SVGA_STATE state;
    static V9X_D3D_SVGA_SURFACE wanted_texture[V9X_D3D_SVGA_UNITS];
    static V9X_D3D_SVGA_SURFACE wanted;
    V9X_D3D_SVGA_TEXTURE resolved[V9X_D3D_SVGA_UNITS];
    V9X_D3D_SVGA_SURFACE *target;
    V9X_D3D_SVGA_SURFACE *depth = 0;
    V9X_D3D_SVGA_SURFACE *textures[V9X_D3D_SVGA_UNITS];
    const V9X_D3D_SVGA_LAYOUT *layouts[V9X_D3D_SVGA_UNITS];
    struct v9x_svga3d_decl decls[V9X_D3D_SVGA_DECLS];
    const float *uv1;
    DWORD decl_count;
    DWORD stride;
    DWORD unit;
    DWORD reason;
    DWORD index;
    int ok;
    float shift;
    int on_screen;

    if (draw == 0 || vertices == 0 || triangle_count == 0ul) {
        return 0;
    }
    if (!v9x_d3d_svga_ready() || !v9x_svga_validate()) {
        if (v9x_hal != 0) {
            ++v9x_hal->d3d_diagnostics.m64_unrenderable;
        }
        return 0;
    }
    uv1 = draw->texcoords1;
    v9x_d3d_svga_want_textures(draw, wanted_texture, resolved, layouts);
    reason = v9x_d3d_svga_map_draw(draw, resolved, &state);
    if (reason != V9X_D3D_SVGA_REFUSE_NONE) {
        v9x_d3d_svga_count_refusal(draw, reason);
        return 0;
    }

    /* Every surface first: finding room may write others back. */
    ++v9x_d3d_svga_clock;
    v9x_d3d_svga_want_target(&wanted, &draw->target);
    target = v9x_d3d_svga_obtain(&wanted);
    ok = target != 0;
    if (ok && state.uses_depth != 0ul) {
        v9x_d3d_svga_want_depth(
            &wanted, draw->depth.offset, draw->depth.pitch,
            draw->depth.width, draw->depth.height,
            v9x_d3d_depth_bytes_per_pixel(
                (const V9X_DD_SURFACE_LCL *)draw->depth.object));
        depth = v9x_d3d_svga_obtain(&wanted);
        ok = depth != 0;
    }
    for (unit = 0ul; unit < V9X_D3D_SVGA_UNITS; ++unit) {
        textures[unit] = 0;
        if (!ok || unit >= state.textured) {
            continue;
        }
        if (state.keyed != 0ul) {
            wanted_texture[unit].keyed = 1ul;
            wanted_texture[unit].host_cell = 4ul;
            wanted_texture[unit].format = V9X_SVGA3D_A8R8G8B8;
        } else {
            wanted_texture[unit].key = 0ul;
        }
        textures[unit] = v9x_d3d_svga_obtain(&wanted_texture[unit]);
        ok = textures[unit] != 0;
    }
    if (!ok) {
        v9x_d3d_svga_count_refusal(draw, V9X_D3D_SVGA_REFUSE_MEMORY);
        return 0;
    }
    /* GDI draws on the visible screen with no word to this DLL. */
    on_screen = v9x_d3d_svga_on_screen(
        (const V9X_DD_SURFACE_LCL *)draw->target.object, target->offset);
    if (on_screen && target->dirty == 0ul && v9x_present_gdi_may_draw()) {
        target->valid = 0ul;
    }
    if (!v9x_d3d_svga_refresh(target, 0) ||
        (depth != 0 && !v9x_d3d_svga_refresh(depth, 0)) ||
        (textures[0] != 0 &&
         !v9x_d3d_svga_refresh(textures[0], layouts[0])) ||
        (textures[1] != 0 &&
         !v9x_d3d_svga_refresh(textures[1], layouts[1]))) {
        return 0;
    }

    ++v9x_hal->d3d_diagnostics.m64_draws;
    v9x_hal->d3d_diagnostics.m64_triangles += triangle_count;
    if (textures[0] != 0) {
        ++v9x_hal->d3d_diagnostics.m64_texture_draws;
    }
    if (depth != 0) {
        ++v9x_hal->d3d_diagnostics.m64_depth_draws;
    }
    if (state.keyed != 0ul) {
        ++v9x_hal->d3d_diagnostics.color_key_draws;
    }
    v9x_d3d_svga_say(&state, target, depth, textures);

    stride = uv1 != 0 ? V9X_D3D_SVGA_STRIDE_TWO : V9X_D3D_SVGA_STRIDE;
    decl_count = uv1 != 0 ? V9X_D3D_SVGA_DECLS : V9X_D3D_SVGA_DECLS - 1ul;
    shift = draw->centre_offset - 0.5f;
    while (triangle_count != 0ul) {
        DWORD chunk = triangle_count < V9X_D3D_SVGA_CHUNK
                          ? triangle_count : V9X_D3D_SVGA_CHUNK;
        struct v9x_svga3d_stream *stream;
        DWORD offset;
        DWORD good;
        BYTE *to = v9x_svga_vertices(chunk * 3ul * stride, &offset);

        if (to == 0) {
            return 0;
        }
        good = v9x_d3d_svga_write_triangles((DWORD *)to, vertices, uv1,
                                            chunk, shift, textures[0] != 0);
        if (good != 0ul) {
            for (index = 0ul; index < decl_count; ++index) {
                decls[index] = layout_of[index];
                decls[index].offset += offset;
            }
            stream = v9x_svga_stream(V9X_D3D_SVGA_DRAW_WORDS);
            v9x_svga3d_update_gb_bytes(stream, V9X_SVGA_SID_VERTICES, offset,
                                       good * 3ul * stride);
            v9x_svga3d_draw_triangles(stream, V9X_SVGA_CID,
                                      V9X_SVGA_SID_VERTICES, stride, decls,
                                      decl_count, good);
        }
        vertices += chunk * 3ul;
        if (uv1 != 0) {
            uv1 += chunk * 6ul;
        }
        triangle_count -= chunk;
    }
    target->dirty = 1ul;
    if (depth != 0) {
        depth->dirty = 1ul;
    }
    /* Drawn straight onto the screen: shown now, as a card would. */
    if (on_screen) {
        return v9x_d3d_svga_flush(target);
    }
    return 1;
}

static int v9x_d3d_svga_accepts(const V9X_R3D_DRAW *draw)
{
    static V9X_D3D_SVGA_STATE state;
    static V9X_D3D_SVGA_SURFACE wanted[V9X_D3D_SVGA_UNITS];
    V9X_D3D_SVGA_TEXTURE resolved[V9X_D3D_SVGA_UNITS];
    const V9X_D3D_SVGA_LAYOUT *layouts[V9X_D3D_SVGA_UNITS];

    if (draw == 0 || v9x_hal == 0) {
        return 0;
    }
    v9x_d3d_svga_want_textures(draw, wanted, resolved, layouts);
    return v9x_d3d_svga_map_draw(draw, resolved, &state) ==
           V9X_D3D_SVGA_REFUSE_NONE;
}

int v9x_d3d_svga_fill(V9X_DD_SURFACE_LCL *surface, const LONG *rect,
                      DWORD value, DWORD mask)
{
    V9X_D3D_SVGA_SURFACE wanted;
    V9X_D3D_SVGA_SURFACE *entry;
    const V9X_D3D_SVGA_FORMAT *format;
    struct v9x_svga3d_stream *stream;
    struct v9x_svga3d_rect area;
    DWORD offset;
    DWORD width;
    DWORD height;
    DWORD flags;
    DWORD colour = 0ul;
    DWORD stencil = 0ul;
    float depth = 0.0f;

    if (surface == 0 || surface->lpGbl == 0 || rect == 0 ||
        surface->lpGbl->lPitch <= 0l || rect[0] < 0l || rect[1] < 0l ||
        rect[2] <= rect[0] || rect[3] <= rect[1]) {
        return V9X_BLT_DECLINED;
    }
    offset = v9x_surface_offset(surface);
    width = (DWORD)surface->lpGbl->wWidth;
    height = (DWORD)surface->lpGbl->wHeight;
    if (offset == 0xfffffffful || (DWORD)rect[2] > width ||
        (DWORD)rect[3] > height) {
        return V9X_BLT_DECLINED;
    }

    if ((surface->ddsCaps & V9X_DDSCAPS_ZBUFFER) != 0ul) {
        DWORD cell = v9x_d3d_depth_bytes_per_pixel(surface);

        if (cell == 2ul) {
            flags = V9X_SVGA3D_CLEAR_DEPTH;
            depth = (float)(LONG)(value & 0xfffful) / 65535.0f;
        } else if (cell == 4ul) {
            flags = mask == 0ul
                        ? V9X_SVGA3D_CLEAR_DEPTH | V9X_SVGA3D_CLEAR_STENCIL
                        : mask == V9X_BLT_MASK_DEPTH24
                              ? V9X_SVGA3D_CLEAR_DEPTH
                              : V9X_SVGA3D_CLEAR_STENCIL;
            depth = (float)(LONG)(value & 0x00fffffful) / 16777215.0f;
            stencil = value >> 24;
        } else {
            return V9X_BLT_DECLINED;
        }
        v9x_d3d_svga_want_depth(&wanted, offset,
                                (DWORD)surface->lpGbl->lPitch, width, height,
                                cell);
    } else {
        /* A render target alone: any other surface is the CPU's, and a
         * copy of it on the host would be made for nothing. The visible
         * screen too, which a fill must reach at once. */
        format = v9x_d3d_svga_format_of(surface);
        if (mask != 0ul || format == 0 ||
            (surface->ddsCaps & V9X_DDSCAPS_3DDEVICE) == 0ul ||
            v9x_d3d_svga_on_screen(surface, offset)) {
            return V9X_BLT_DECLINED;
        }
        flags = V9X_SVGA3D_CLEAR_COLOR;
        if (format->format == V9X_SVGA3D_R5G6B5) {
            colour = v9x_d3d_svga_fill_colour(V9X_R3D_FORMAT_RGB565, value);
        } else if (format->format == V9X_SVGA3D_A8R8G8B8) {
            colour = value;
        } else {
            return V9X_BLT_DECLINED;
        }
        v9x_d3d_svga_want(&wanted, offset, (DWORD)surface->lpGbl->lPitch,
                          width, height, format->layout.bytes,
                          format->format);
    }

    ++v9x_d3d_svga_clock;
    entry = v9x_d3d_svga_obtain(&wanted);
    if (entry == 0) {
        return V9X_BLT_DECLINED;
    }
    area.x = (DWORD)rect[0];
    area.y = (DWORD)rect[1];
    area.width = (DWORD)(rect[2] - rect[0]);
    area.height = (DWORD)(rect[3] - rect[1]);
    if (area.width != width || area.height != height || mask != 0ul) {
        /* What the fill leaves alone must be there. */
        if (!v9x_d3d_svga_refresh(entry, 0)) {
            return V9X_BLT_DECLINED;
        }
    }

    stream = v9x_svga_stream(V9X_D3D_SVGA_STATE_WORDS);
    if (entry->depth != 0ul) {
        const V9X_D3D_SVGA_SURFACE *bound =
            v9x_d3d_svga_colour_sid != V9X_SVGA3D_INVALID_ID
                ? &v9x_d3d_svga_surfaces[v9x_d3d_svga_colour_sid -
                                         V9X_SVGA_SID_FIRST]
                : 0;

        /* Direct3D 9 wants the two the same size or the target smaller. */
        if (bound != 0 && (bound->width > width || bound->height > height)) {
            v9x_d3d_svga_set_colour(stream, V9X_SVGA3D_INVALID_ID);
        }
        v9x_d3d_svga_set_depth(stream, entry);
    } else {
        v9x_d3d_svga_set_stage(stream, 0ul, V9X_SVGA3D_TS_BIND_TEXTURE,
                               V9X_SVGA3D_INVALID_ID);
        v9x_d3d_svga_set_stage(stream, 1ul, V9X_SVGA3D_TS_BIND_TEXTURE,
                               V9X_SVGA3D_INVALID_ID);
        v9x_d3d_svga_set_depth(stream, 0);
        v9x_d3d_svga_set_colour(stream, v9x_d3d_svga_sid(entry));
    }
    v9x_d3d_svga_set_view(stream, width, height);
    v9x_d3d_svga_set_render(stream, V9X_SVGA3D_RS_SCISSORTESTENABLE, 0ul);
    v9x_svga3d_clear_rect(stream, V9X_SVGA_CID, flags, colour,
                          *(DWORD *)&depth, stencil, &area);
    entry->valid = 1ul;
    entry->dirty = 1ul;
    entry->written = 0ul;
    return V9X_BLT_DONE;
}

/* ------------------------------------------------------------------ */
/* What the core asks.                                                  */

/*
 * What d3d_svga_map.c maps. The core adds the second stage from the limits
 * (v9x_d3d_extended_caps7).
 */
static void v9x_d3d_svga_describe_caps(V9X_DD_SHARED *shared)
{
    V9X_D3DPRIMCAPS *tri;
    DWORD index;

    if (shared == 0) {
        return;
    }
    shared->d3d_global.dwSize = sizeof(V9X_D3DHAL_GLOBALDRIVERDATA);
    shared->d3d_global.hwCaps.dwSize = sizeof(V9X_D3DDEVICEDESC_V1);
    shared->d3d_global.hwCaps.dwFlags =
        V9X_D3DDD_COLORMODEL | V9X_D3DDD_DEVCAPS |
        V9X_D3DDD_TRICAPS | V9X_D3DDD_DEVICERENDERBITDEPTH |
        V9X_D3DDD_DEVICEZBUFFERBITDEPTH;
    shared->d3d_global.hwCaps.dcmColorModel = V9X_D3DCOLOR_RGB;
    shared->d3d_global.hwCaps.dwDevCaps =
        V9X_D3DDEVCAPS_FLOATTLVERTEX |
        V9X_D3DDEVCAPS_EXECUTESYSTEMMEMORY |
        V9X_D3DDEVCAPS_TLVERTEXSYSTEMMEMORY |
        V9X_D3DDEVCAPS_TEXTUREVIDEOMEMORY |
        V9X_D3DDEVCAPS_DRAWPRIMTLVERTEX;
    shared->d3d_global.hwCaps.dtcTransformCaps.dwSize =
        sizeof(V9X_D3DTRANSFORMCAPS);
    shared->d3d_global.hwCaps.dlcLightingCaps.dwSize =
        sizeof(V9X_D3DLIGHTINGCAPS);
    shared->d3d_global.hwCaps.dpcLineCaps.dwSize = sizeof(V9X_D3DPRIMCAPS);

    tri = &shared->d3d_global.hwCaps.dpcTriCaps;
    tri->dwSize = sizeof(V9X_D3DPRIMCAPS);
    tri->dwMiscCaps = V9X_D3DPMISCCAPS_CULLNONE | V9X_D3DPMISCCAPS_CULLCW |
                      V9X_D3DPMISCCAPS_CULLCCW | V9X_D3DPMISCCAPS_MASKZ;
    tri->dwRasterCaps = V9X_D3DPRASTERCAPS_ZTEST |
                        V9X_D3DPRASTERCAPS_SUBPIXEL |
                        V9X_D3DPRASTERCAPS_FOGVERTEX |
                        V9X_D3DPRASTERCAPS_FOGTABLE;
    tri->dwZCmpCaps =
        V9X_D3DPCMPCAPS_NEVER | V9X_D3DPCMPCAPS_LESS |
        V9X_D3DPCMPCAPS_EQUAL | V9X_D3DPCMPCAPS_LESSEQUAL |
        V9X_D3DPCMPCAPS_GREATER | V9X_D3DPCMPCAPS_NOTEQUAL |
        V9X_D3DPCMPCAPS_GREATEREQUAL | V9X_D3DPCMPCAPS_ALWAYS;
    tri->dwAlphaCmpCaps = tri->dwZCmpCaps;
    tri->dwSrcBlendCaps =
        V9X_D3DPBLENDCAPS_ZERO | V9X_D3DPBLENDCAPS_ONE |
        V9X_D3DPBLENDCAPS_SRCCOLOR | V9X_D3DPBLENDCAPS_INVSRCCOLOR |
        V9X_D3DPBLENDCAPS_SRCALPHA | V9X_D3DPBLENDCAPS_INVSRCALPHA |
        V9X_D3DPBLENDCAPS_DESTCOLOR | V9X_D3DPBLENDCAPS_INVDESTCOLOR;
    tri->dwDestBlendCaps = tri->dwSrcBlendCaps;
    tri->dwShadeCaps =
        V9X_D3DPSHADECAPS_COLORFLATRGB | V9X_D3DPSHADECAPS_COLORGOURAUDRGB |
        V9X_D3DPSHADECAPS_SPECULARFLATRGB |
        V9X_D3DPSHADECAPS_SPECULARGOURAUDRGB |
        V9X_D3DPSHADECAPS_ALPHAFLATBLEND |
        V9X_D3DPSHADECAPS_ALPHAGOURAUDBLEND |
        V9X_D3DPSHADECAPS_FOGFLAT | V9X_D3DPSHADECAPS_FOGGOURAUD;
    tri->dwTextureCaps = V9X_D3DPTEXTURECAPS_PERSPECTIVE |
                         V9X_D3DPTEXTURECAPS_ALPHA;
    tri->dwTextureFilterCaps = V9X_D3DPTFILTERCAPS_NEAREST |
                               V9X_D3DPTFILTERCAPS_LINEAR |
                               V9X_D3DPTFILTERCAPS_MIPNEAREST |
                               V9X_D3DPTFILTERCAPS_MIPLINEAR |
                               V9X_D3DPTFILTERCAPS_LINEARMIPNEAREST |
                               V9X_D3DPTFILTERCAPS_LINEARMIPLINEAR;
    tri->dwTextureBlendCaps = V9X_D3DPTBLENDCAPS_DECAL |
                              V9X_D3DPTBLENDCAPS_MODULATE |
                              V9X_D3DPTBLENDCAPS_MODULATEALPHA |
                              V9X_D3DPTBLENDCAPS_COPY;
    tri->dwTextureAddressCaps = V9X_D3DPTADDRESSCAPS_WRAP |
                                V9X_D3DPTADDRESSCAPS_MIRROR |
                                V9X_D3DPTADDRESSCAPS_CLAMP;

    shared->d3d_extended_caps.dwSize = sizeof(V9X_D3DHAL_D3DEXTENDEDCAPS);
    shared->d3d_extended_caps.dwMinTextureWidth = 1ul;
    shared->d3d_extended_caps.dwMaxTextureWidth = V9X_D3D_SVGA_SIDE_MAX;
    shared->d3d_extended_caps.dwMinTextureHeight = 1ul;
    shared->d3d_extended_caps.dwMaxTextureHeight = V9X_D3D_SVGA_SIDE_MAX;
    shared->d3d_extended_caps.dwMinStippleWidth = 0ul;
    shared->d3d_extended_caps.dwMaxStippleWidth = 0ul;
    shared->d3d_extended_caps.dwMinStippleHeight = 0ul;
    shared->d3d_extended_caps.dwMaxStippleHeight = 0ul;
    shared->d3d_global.hwCaps.dwDeviceRenderBitDepth =
        V9X_DDBD_16 | V9X_DDBD_32;
    shared->d3d_global.hwCaps.dwDeviceZBufferBitDepth =
        V9X_DDBD_16 | V9X_DDBD_32;

    for (index = 0ul; index < V9X_D3D_SVGA_FORMATS; ++index) {
        const V9X_D3D_SVGA_LAYOUT *layout =
            &v9x_d3d_svga_formats[index].layout;
        V9X_DDPIXELFORMAT *pf = &shared->texture_formats[index].ddpfPixelFormat;

        shared->texture_formats[index].dwSize = sizeof(V9X_DDSURFACEDESC);
        shared->texture_formats[index].dwFlags =
            V9X_DDSD_CAPS | V9X_DDSD_PIXELFORMAT;
        shared->texture_formats[index].ddsCaps.dwCaps = V9X_DDSCAPS_TEXTURE;
        pf->dwSize = sizeof(V9X_DDPIXELFORMAT);
        pf->dwFlags = V9X_DDPF_RGB |
                      (layout->alpha_mask != 0ul ? V9X_DDPF_ALPHAPIXELS
                                                 : 0ul);
        pf->dwRGBBitCount = layout->bytes * 8ul;
        pf->dwRBitMask = layout->red_mask;
        pf->dwGBitMask = layout->green_mask;
        pf->dwBBitMask = layout->blue_mask;
        pf->dwRGBAlphaBitMask = layout->alpha_mask;
    }
    shared->d3d_global.lpTextureFormats = &shared->texture_formats[0];
    shared->d3d_global.dwNumTextureFormats = V9X_D3D_SVGA_FORMATS;
    shared->d3d_global.dwNumVertices = 0ul;
    shared->d3d_global.dwNumClipVertices = 0ul;
}

static V9X_D3D_SVGA_SURFACE *v9x_d3d_svga_surface_of(
    const V9X_DD_SURFACE_LCL *surface)
{
    V9X_D3D_SVGA_SURFACE *entry;
    DWORD offset;
    DWORD index;
    DWORD level;

    if (surface == 0 || surface->lpGbl == 0 || !v9x_d3d_svga_ready() ||
        !v9x_svga_validate()) {
        return 0;
    }
    offset = v9x_surface_sample_offset(surface);
    if (offset == 0xfffffffful) {
        return 0;
    }
    entry = v9x_d3d_svga_find(offset);
    if (entry != 0 || (surface->ddsCaps & V9X_DDSCAPS_MIPMAP) == 0ul) {
        return entry;
    }
    /* A level below the top, which only its chain's entry knows. */
    for (index = 0ul; index < v9x_d3d_svga_high; ++index) {
        entry = &v9x_d3d_svga_surfaces[index];
        if (entry->used == 0ul) {
            continue;
        }
        for (level = 1ul; level < entry->levels; ++level) {
            if (entry->level_offset[level] == offset) {
                return entry;
            }
        }
    }
    return 0;
}

/* DirectDraw placed the surface and frees it; only the host's goes here. */
static void v9x_d3d_svga_destroy_surface(V9X_DDHAL_DESTROYSURFACEDATA *data)
{
    V9X_D3D_SVGA_SURFACE *entry =
        data != 0 ? v9x_d3d_svga_surface_of(
                        (const V9X_DD_SURFACE_LCL *)data->lpDDSurface) : 0;

    if (entry != 0) {
        v9x_d3d_svga_drop(entry);
    }
}

/* The CPU is about to read or write this surface: what the host has drawn
 * in it goes back to video memory. */
static void v9x_d3d_svga_cpu_access(const V9X_DD_SURFACE_LCL *surface)
{
    V9X_D3D_SVGA_SURFACE *entry = v9x_d3d_svga_surface_of(surface);

    if (entry != 0) {
        (void)v9x_d3d_svga_flush(entry);
    }
}

/* An Unlock, after its Lock wrote the drawing back: video memory is newer.
 * Or a Blt about to start, before cpu_access: see `written` at the top. A
 * clear is such a Blt and needs neither. */
static void v9x_d3d_svga_surface_written(const V9X_DD_SURFACE_LCL *surface)
{
    V9X_D3D_SVGA_SURFACE *entry = v9x_d3d_svga_surface_of(surface);

    if (entry == 0) {
        return;
    }
    if (entry->dirty != 0ul) {
        entry->written = 1ul;
    } else {
        entry->valid = 0ul;
    }
}

/* Positional: V9X_D3D_ENGINE_OPS is append-only (d3d_internal.h). */
const V9X_D3D_ENGINE_OPS v9x_d3d_engine_svga = {
    &v9x_d3d_svga_limits,
    v9x_d3d_svga_texture_format,
    v9x_d3d_svga_describe_caps,
    0,                                  /* draw_triangles: draw serves */
    v9x_d3d_svga_ready,
    0,                                  /* create_surface: DirectDraw's */
    v9x_d3d_svga_destroy_surface,
    v9x_d3d_svga_draw,
    v9x_d3d_svga_accepts,
    0,                                  /* draw_indexed */
    0,                                  /* draw_tnl */
    0,                                  /* tnl_available */
    0,                                  /* lock_surface */
    0,                                  /* unlock_surface */
    0,                                  /* draw_shader */
    v9x_d3d_svga_surface_written,
    0ul,                                /* ddi9 */
    0,                                  /* draw_shader9 */
    0,                                  /* texture_level */
    0,                                  /* texture_write_cells */
    0,                                  /* volume_slice */
    v9x_d3d_svga_cpu_access
};
