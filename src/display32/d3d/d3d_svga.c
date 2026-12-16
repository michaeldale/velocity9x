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
#include "d3d_svga_ps.h"
#include "d3d_caps8.h"
#include "d3d_caps9.h"
#include "velocity9x/blt_mask.h"
#include "velocity9x/svga3d_pool.h"

#define V9X_D3D_SVGA_PAGE        4096ul
#define V9X_D3D_SVGA_SURFACES    (V9X_SVGA_SID_LIMIT - V9X_SVGA_SID_FIRST)
#define V9X_D3D_SVGA_NONE        0xfffffffful
#define V9X_D3D_SVGA_HASH        256ul
#define V9X_D3D_SVGA_SIDE_MAX    4096ul

#define V9X_D3D_SVGA_LEVELS      13ul    /* 4096 down to 1 */
#define V9X_D3D_SVGA_VOLUME_MAX  256ul   /* MaxVolumeExtent */

/* A vertex is D3DTLVERTEX as it stands, eight doublewords, and on a
 * two-unit draw the second unit's pair after it. */
#define V9X_D3D_SVGA_STRIDE      32ul
#define V9X_D3D_SVGA_STRIDE_TWO  40ul
/* Its arrays: position, two colours, and one or two coordinate pairs. */
#define V9X_D3D_SVGA_DECLS       5ul
#define V9X_D3D_SVGA_CHUNK       1024ul  /* triangles in one draw command */

/* Words to ask the stream for: a draw's whole state, and a draw command
 * with its vertices' update. */
#define V9X_D3D_SVGA_STATE_WORDS 1600ul
#define V9X_D3D_SVGA_DRAW_WORDS  160ul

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
    DWORD edge;         /* a cell's: 1 for a pixel, 4 for a DXT block */
    DWORD cell;         /* bytes a cell in video memory */
    DWORD format;       /* SVGA3D's */
    DWORD host_cell;    /* bytes a cell in the copy, packed */
    /* 6 for a cube, whose faces hold their levels `face_stride` apart, at
     * +X's level_offset; 1 for the rest. */
    DWORD faces;
    DWORD face_stride;
    DWORD slices;       /* a volume's, of its top level; else 0 */
    DWORD sampled_only; /* DXT or signed */
    DWORD depth;
    DWORD keyed;        /* an A8R8G8B8 copy with `key`'s texels clear */
    DWORD key;
    /* A texture's mip chain, each level a DirectDraw surface where
     * DirectDraw put it; one level, offset and pitch again, for the rest.
     * The copy holds them one after another, packed, a face at a time. */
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
static DWORD v9x_d3d_svga_stage_value[V9X_D3D_SVGA_STAGES]
                                     [V9X_SVGA3D_TS_COUNT];
static BYTE v9x_d3d_svga_stage_known[V9X_D3D_SVGA_STAGES]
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
    4096ul,         /* target_dimension_max */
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
    1ul,            /* dxt_textures */
    0ul,            /* modulate2x */
    V9X_D3D_BUMP_LUM_X8L8V8U8,  /* bump_luminance */
    0ul,            /* batch_triangles */
    0ul,            /* indexed_pool_vertices */
    0ul,            /* indexed_two_units */
    8ul,            /* stencil_bits: D24S8's top byte */
    V9X_D3D_DX9_PS30_LIST, /* dx9_features */
    1ul,            /* alpha_targets */
    1ul,            /* luminance16: 3DMark03's volumes */
    0ul,            /* depth32_shift */
    1ul,            /* color_input */
    1ul             /* specular_fog_program */
};

/* The texture formats, in the order they are published. */
typedef struct v9x_d3d_svga_format {
    V9X_D3D_SVGA_LAYOUT layout;
    DWORD format;
    DWORD d3d;          /* the D3DFORMAT, of those below alone */
    DWORD edge;         /* a cell's, 0 for 1 */
    DWORD bump;         /* signed: a pixel shader's alone to sample */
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

/*
 * The formats DirectX 8's own list adds (v9x_d3d_formats8), known by their
 * D3DFORMAT. Their layouts have no masks but a token alpha, which says the
 * host's alpha is the texel's: DXT's is, and for a bump format without one
 * the host reads one. DXT's bytes are a block's. L6V5U5 is not among them:
 * VMware has no such format, nor SVGA3D's own X8L8V8U8, only the BUMP one
 * (V9XD32 T19, boot 45, drew neither; Mesa's svga_format.c says the same).
 */
#define V9X_D3D_SVGA_FORMATS8 7ul

static const V9X_D3D_SVGA_FORMAT v9x_d3d_svga_formats8[V9X_D3D_SVGA_FORMATS8] =
{
    { { 4ul, 0ul, 0ul, 0ul, 1ul }, V9X_SVGA3D_Q8W8V8U8, V9X_D3DFMT_Q8W8V8U8,
      1ul, 1ul },
    { { 2ul, 0ul, 0ul, 0ul, 1ul }, V9X_SVGA3D_V8U8, V9X_D3DFMT_V8U8, 1ul,
      1ul },
    { { 4ul, 0ul, 0ul, 0ul, 1ul }, V9X_SVGA3D_BUMPX8L8V8U8,
      V9X_D3DFMT_X8L8V8U8, 1ul, 1ul },
    { { 8ul, 0ul, 0ul, 0ul, 1ul }, V9X_SVGA3D_DXT1, V9X_D3DFMT_DXT1, 4ul,
      0ul },
    { { 16ul, 0ul, 0ul, 0ul, 1ul }, V9X_SVGA3D_DXT3, V9X_D3DFMT_DXT3, 4ul,
      0ul },
    { { 16ul, 0ul, 0ul, 0ul, 1ul }, V9X_SVGA3D_DXT5, V9X_D3DFMT_DXT5, 4ul,
      0ul },
    /* L, L, L, 1: no alpha of its own. */
    { { 2ul, 0ul, 0ul, 0ul, 0ul }, V9X_SVGA3D_LUMINANCE16, V9X_D3DFMT_L16,
      1ul, 0ul }
};

/* DirectX 7's V8U8, and the masks it states U and V with. */
#define V9X_D3D_SVGA_DDPF_BUMPDUDV 0x00080000ul
#define V9X_D3D_SVGA_DDPF_LUMINANCE 0x00020000ul

/*
 * The textures this engine placed whole, in one block each: cubes, volumes
 * and DirectX 9's lightweight mip chains. Each reaches a draw as its first
 * surface alone - a cube's +X face, a volume's or a chain's top - which
 * does not say what it is (the core's copy has no DDSCAPS2, and a
 * lightweight chain has no other surface), so where that surface lies
 * does. Found by a hash of that offset.
 */
#define V9X_D3D_SVGA_BLOCKS 512ul
#define V9X_D3D_SVGA_CUBE_FACES 6ul

typedef struct v9x_d3d_svga_block {
    DWORD used;
    DWORD base;         /* in video memory or the texture heap */
    DWORD bytes;
    DWORD width;
    DWORD height;
    DWORD slices;       /* a volume's, of its top level; else 0 */
    DWORD faces;        /* 6 or 1 */
    DWORD levels;
    DWORD face_stride;
    DWORD level_offset[V9X_D3D_SVGA_LEVELS];    /* in a face */
    DWORD level_pitch[V9X_D3D_SVGA_LEVELS];
    DWORD next;         /* in its hash chain, plus one */
} V9X_D3D_SVGA_BLOCK;

static V9X_D3D_SVGA_BLOCK v9x_d3d_svga_blocks[V9X_D3D_SVGA_BLOCKS];
static DWORD v9x_d3d_svga_block_hash[V9X_D3D_SVGA_HASH]; /* plus one */

/*
 * The pixel shaders the host holds, in the pages of the programs' MOB, a
 * shader's id being its slot. One shader of the application's is several
 * here where its stages change kind. A serial is one of either of the
 * core's tables, which number from one count.
 */
typedef struct v9x_d3d_svga_program {
    DWORD used;
    DWORD serial;
    V9X_D3D_SVGA_PS_DESC desc;
    V9X_D3D_SVGA_PS_INFO info;
    DWORD sm3;
    DWORD page;         /* of the programs' */
    DWORD pages;
    DWORD stamp;
    DWORD fence;        /* passed when no draw queued uses it */
} V9X_D3D_SVGA_PROGRAM;

static V9X_D3D_SVGA_PROGRAM v9x_d3d_svga_programs[V9X_SVGA_PROGRAMS];
static struct v9x_svga3d_pool v9x_d3d_svga_program_pool;
static DWORD v9x_d3d_svga_program_clock;
static DWORD v9x_d3d_svga_program_page; /* the first, in the block */
/* The context's shader and constants, as its states above: the registers
 * from c0 that have been said, and whether i0 to i15 and b0 to b15 have. */
static DWORD v9x_d3d_svga_shid;
static DWORD v9x_d3d_svga_constants_known;
static DWORD v9x_d3d_svga_flow_known;
static v9x_u32 v9x_d3d_svga_constants[V9X_D3D_SVGA_PS_CONSTANTS * 4u];
static v9x_u32 v9x_d3d_svga_ints[64];
static v9x_u32 v9x_d3d_svga_bools[16];

/* A vertex under a pixel shader: position, two colours and eight sets. */
#define V9X_D3D_SVGA_DECLS_WIDE  11ul

/* Surfaces placed here start on 16 bytes, a DXT block's size. */
#define V9X_D3D_SVGA_PLACE_ALIGN 16ul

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
    DWORD unit;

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
        for (unit = 0ul; unit < V9X_D3D_SVGA_STAGES; ++unit) {
            v9x_d3d_svga_stage_known[unit][index] = 0u;
        }
    }
    v9x_d3d_svga_high = 0ul;
    v9x_d3d_svga_clock = 0ul;
    v9x_d3d_svga_freed_fence = v9x_svga_fence() - 1ul;
    v9x_d3d_svga_colour_sid = V9X_SVGA3D_INVALID_ID;
    v9x_d3d_svga_depth_sid = V9X_SVGA3D_INVALID_ID;
    for (index = 0ul; index < V9X_SVGA_PROGRAMS; ++index) {
        v9x_d3d_svga_programs[index].used = 0ul;
    }
    v9x_d3d_svga_program_page = reserved - V9X_SVGA_PROGRAM_PAGES;
    v9x_svga3d_pool_init(&v9x_d3d_svga_program_pool, V9X_SVGA_PROGRAM_PAGES,
                         0ul);
    v9x_d3d_svga_program_clock = 0ul;
    v9x_d3d_svga_shid = V9X_SVGA3D_INVALID_ID;
    v9x_d3d_svga_constants_known = 0ul;
    v9x_d3d_svga_flow_known = 0ul;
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
    struct v9x_svga3d_stream *stream = v9x_svga_stream(160ul);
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
    for (unit = 0ul; unit < V9X_D3D_SVGA_STAGES; ++unit) {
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

/* The same in cells: pixels, or DXT's blocks, a part of one being whole. */
static DWORD v9x_d3d_svga_cells(const V9X_D3D_SVGA_SURFACE *surface,
                                DWORD edge, DWORD level)
{
    return (v9x_d3d_svga_edge(edge, level) + surface->edge - 1ul) /
           surface->edge;
}

/* How many slices level `level` has, 1 for what is no volume. */
static DWORD v9x_d3d_svga_slices(const V9X_D3D_SVGA_SURFACE *surface,
                                 DWORD level)
{
    return v9x_d3d_svga_edge(surface->slices, level);
}

/* Whether the entry stands for the wanted surface, its levels included. */
static int v9x_d3d_svga_same(const V9X_D3D_SVGA_SURFACE *entry,
                             const V9X_D3D_SVGA_SURFACE *wanted)
{
    DWORD level;

    if (entry->width != wanted->width || entry->height != wanted->height ||
        entry->format != wanted->format || entry->keyed != wanted->keyed ||
        entry->key != wanted->key || entry->levels != wanted->levels ||
        entry->faces != wanted->faces || entry->slices != wanted->slices ||
        entry->face_stride != wanted->face_stride) {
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
        DWORD width = v9x_d3d_svga_cells(wanted, wanted->width, level);
        DWORD height = v9x_d3d_svga_cells(wanted, wanted->height, level) *
                       v9x_d3d_svga_slices(wanted, level);

        if (wanted->level_pitch[level] < width * wanted->cell ||
            !v9x_d3d_svga_inside(wanted->level_offset[level],
                                 (wanted->faces - 1ul) *
                                         wanted->face_stride +
                                     wanted->level_pitch[level] * height)) {
            return 0ul;
        }
        bytes += width * wanted->host_cell * height;
    }
    return bytes * wanted->faces;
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
    DWORD flags;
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
    /* A colour surface may be drawn to and sampled in turn; a cube or a
     * format only sampled is never drawn to. */
    flags = V9X_SVGA3D_SURFACE_HINT_TEXTURE;
    if (entry->depth != 0ul) {
        flags = V9X_SVGA3D_SURFACE_HINT_DEPTHSTENCIL;
    } else if (entry->faces != 1ul) {
        flags |= V9X_SVGA3D_SURFACE_CUBEMAP;
    } else if (entry->slices != 0ul) {
        flags |= V9X_SVGA3D_SURFACE_VOLUME;
    } else if (entry->sampled_only == 0ul) {
        flags |= V9X_SVGA3D_SURFACE_HINT_RENDERTARGET;
    }
    v9x_svga3d_define_gb_volume(stream, sid, flags, entry->format,
                                entry->width, entry->height,
                                v9x_d3d_svga_slices(entry, 0ul),
                                entry->levels);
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
    DWORD at;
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
    for (at = 0ul; at < entry->faces * entry->levels; ++at) {
        const BYTE *from;
        DWORD width;
        DWORD height;

        level = at % entry->levels;
        from = (const BYTE *)v9x_hal->fb.linear_base +
               entry->level_offset[level] +
               at / entry->levels * entry->face_stride;
        width = v9x_d3d_svga_cells(entry, entry->width, level);
        /* A volume's slices are one after another at the same pitch. */
        height = v9x_d3d_svga_cells(entry, entry->height, level) *
                 v9x_d3d_svga_slices(entry, level);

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
        DWORD d3d = 0ul;

        if ((format->dwFlags & (V9X_DDPF_D3DFORMAT | V9X_DDPF_FOURCC)) !=
            0ul) {
            d3d = format->dwFourCC;
        } else if ((format->dwFlags & V9X_D3D_SVGA_DDPF_BUMPDUDV) != 0ul &&
                   format->dwRGBBitCount == 16ul &&
                   format->dwRBitMask == 0x00fful &&
                   format->dwGBitMask == 0xff00ul &&
                   format->dwBBitMask == 0ul) {
            d3d = V9X_D3DFMT_V8U8;
        } else if ((format->dwFlags & V9X_D3D_SVGA_DDPF_BUMPDUDV) != 0ul &&
                   format->dwRGBBitCount == 32ul &&
                   format->dwRBitMask == 0x00fful &&
                   format->dwGBitMask == 0xff00ul &&
                   format->dwBBitMask == 0x00ff0000ul) {
            /* With a luminance: masks and no code, as the DirectX 8
             * runtime hands one over (the 4570, boot 260). */
            d3d = V9X_D3DFMT_X8L8V8U8;
        } else if ((format->dwFlags & V9X_D3D_SVGA_DDPF_LUMINANCE) != 0ul &&
                   (format->dwFlags & V9X_DDPF_ALPHAPIXELS) == 0ul &&
                   format->dwRGBBitCount == 16ul &&
                   format->dwRBitMask == 0xfffful) {
            d3d = V9X_D3DFMT_L16;
        }
        for (index = 0ul; index < V9X_D3D_SVGA_FORMATS8; ++index) {
            if (v9x_d3d_svga_formats8[index].d3d == d3d) {
                return &v9x_d3d_svga_formats8[index];
            }
        }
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
    wanted->edge = 1ul;
    wanted->faces = 1ul;
    wanted->face_stride = 0ul;
    wanted->slices = 0ul;
    wanted->sampled_only = 0ul;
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

/* The block whose first surface is at `offset`, or null. */
static V9X_D3D_SVGA_BLOCK *v9x_d3d_svga_block_at(DWORD offset)
{
    DWORD index = v9x_d3d_svga_block_hash[v9x_d3d_svga_bucket(offset)];

    while (index != 0ul) {
        V9X_D3D_SVGA_BLOCK *block = &v9x_d3d_svga_blocks[index - 1ul];

        if (block->base == offset) {
            return block;
        }
        index = block->next;
    }
    return 0;
}

/* The block with any of its surfaces at `offset`, or null. */
static V9X_D3D_SVGA_BLOCK *v9x_d3d_svga_block_holding(DWORD offset)
{
    DWORD index;

    for (index = 0ul; index < V9X_D3D_SVGA_BLOCKS; ++index) {
        V9X_D3D_SVGA_BLOCK *block = &v9x_d3d_svga_blocks[index];

        if (block->used != 0ul && offset - block->base < block->bytes) {
            return block;
        }
    }
    return 0;
}

/* A block whole. */
static void v9x_d3d_svga_want_block(V9X_D3D_SVGA_SURFACE *wanted,
                                    const V9X_D3D_SVGA_BLOCK *block)
{
    DWORD level;

    wanted->pitch = block->level_pitch[0];
    wanted->faces = block->faces;
    wanted->face_stride = block->face_stride;
    wanted->slices = block->slices;
    wanted->levels = block->levels;
    for (level = 0ul; level < block->levels; ++level) {
        wanted->level_offset[level] = block->base +
                                      block->level_offset[level];
        wanted->level_pitch[level] = block->level_pitch[level];
    }
}

/* The bound texture and its chain, or its cube. 0 for one this engine does
 * not sample; `shader` is a pixel shader's stage, which takes more. */
static int v9x_d3d_svga_want_texture(V9X_D3D_SVGA_SURFACE *wanted,
                                     const V9X_R3D_TEXTURE *sampler,
                                     V9X_D3D_SVGA_TEXTURE *resolved,
                                     const V9X_D3D_SVGA_LAYOUT **layout,
                                     int shader)
{
    const V9X_DD_SURFACE_LCL *surface =
        (const V9X_DD_SURFACE_LCL *)sampler->object;
    const V9X_D3D_SVGA_FORMAT *format;
    const V9X_D3D_SVGA_BLOCK *block;
    DWORD offset;

    resolved->known = 0;
    resolved->cube = 0;
    resolved->volume = 0;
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
    if (format->edge != 0ul) {
        wanted->edge = format->edge;
        wanted->sampled_only = 1ul;
    }
    block = v9x_d3d_svga_block_at(offset);
    if (block != 0) {
        v9x_d3d_svga_want_block(wanted, block);
        resolved->cube = block->faces != 1ul;
        resolved->volume = block->slices != 0ul;
    } else if ((surface->ddsCaps & V9X_DDSCAPS_MIPMAP) != 0ul) {
        v9x_d3d_svga_want_levels(wanted, surface);
    }
    resolved->levels = wanted->levels;
    *layout = &format->layout;
    /* Neither the combiners nor their coordinates are for a cube, a volume
     * or a signed texel. */
    resolved->known = shader || (!resolved->cube && !resolved->volume &&
                                 format->bump == 0ul);
    resolved->has_alpha = format->layout.alpha_mask != 0ul;
    /* A key is a pixel's value, which a block does not have. */
    resolved->has_key = wanted->sampled_only == 0ul && !shader &&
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
                                    &layouts[0], 0);
    resolved[1].known = 0;
    if (draw->texcoords1 != 0) {
        (void)v9x_d3d_svga_want_texture(&wanted[1], &draw->texture1,
                                        &resolved[1], &layouts[1], 0);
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

/* A draw's target and depth, and whether it is drawn on the screen. */
typedef struct v9x_d3d_svga_targets {
    V9X_D3D_SVGA_SURFACE *target;
    V9X_D3D_SVGA_SURFACE *depth;
    int on_screen;
} V9X_D3D_SVGA_TARGETS;

/* Both found or made, for a new draw. 0 when there is no room. */
static int v9x_d3d_svga_obtain_targets(const V9X_R3D_DRAW *draw,
                                       const V9X_D3D_SVGA_STATE *state,
                                       V9X_D3D_SVGA_TARGETS *targets)
{
    static V9X_D3D_SVGA_SURFACE wanted;

    ++v9x_d3d_svga_clock;
    targets->depth = 0;
    v9x_d3d_svga_want_target(&wanted, &draw->target);
    targets->target = v9x_d3d_svga_obtain(&wanted);
    if (targets->target == 0) {
        return 0;
    }
    if (state->uses_depth != 0ul) {
        v9x_d3d_svga_want_depth(
            &wanted, draw->depth.offset, draw->depth.pitch,
            draw->depth.width, draw->depth.height,
            v9x_d3d_depth_bytes_per_pixel(
                (const V9X_DD_SURFACE_LCL *)draw->depth.object));
        targets->depth = v9x_d3d_svga_obtain(&wanted);
        return targets->depth != 0;
    }
    return 1;
}

/* Both brought up from video memory where they are behind. */
static int v9x_d3d_svga_refresh_targets(const V9X_R3D_DRAW *draw,
                                        V9X_D3D_SVGA_TARGETS *targets)
{
    /* GDI draws on the visible screen with no word to this DLL. */
    targets->on_screen = v9x_d3d_svga_on_screen(
        (const V9X_DD_SURFACE_LCL *)draw->target.object,
        targets->target->offset);
    if (targets->on_screen && targets->target->dirty == 0ul &&
        v9x_present_gdi_may_draw()) {
        targets->target->valid = 0ul;
    }
    return v9x_d3d_svga_refresh(targets->target, 0) &&
           (targets->depth == 0 || v9x_d3d_svga_refresh(targets->depth, 0));
}

static void v9x_d3d_svga_count_draw(const V9X_D3D_SVGA_TARGETS *targets,
                                    DWORD triangles, int textured)
{
    ++v9x_hal->d3d_diagnostics.m64_draws;
    v9x_hal->d3d_diagnostics.m64_triangles += triangles;
    if (textured) {
        ++v9x_hal->d3d_diagnostics.m64_texture_draws;
    }
    if (targets->depth != 0) {
        ++v9x_hal->d3d_diagnostics.m64_depth_draws;
    }
}

/* Drawn in, and shown now where that was straight onto the screen, as a
 * card would. */
static int v9x_d3d_svga_drawn(const V9X_D3D_SVGA_TARGETS *targets)
{
    targets->target->dirty = 1ul;
    if (targets->depth != 0) {
        targets->depth->dirty = 1ul;
    }
    return !targets->on_screen || v9x_d3d_svga_flush(targets->target);
}

static void v9x_d3d_svga_set_shader(struct v9x_svga3d_stream *stream,
                                    DWORD shid)
{
    if (v9x_d3d_svga_shid != shid) {
        v9x_svga3d_set_pixel_shader(stream, V9X_SVGA_CID, shid);
        v9x_d3d_svga_shid = shid;
    }
}

/* The draw's states, said where they changed; shid is its pixel shader, or
 * INVALID for the texture stages' combiners. */
static void v9x_d3d_svga_say(const V9X_D3D_SVGA_STATE *state,
                             const V9X_D3D_SVGA_SURFACE *target,
                             const V9X_D3D_SVGA_SURFACE *depth,
                             V9X_D3D_SVGA_SURFACE *const *textures,
                             DWORD shid)
{
    struct v9x_svga3d_stream *stream =
        v9x_svga_stream(V9X_D3D_SVGA_STATE_WORDS);
    DWORD index;
    DWORD unit;

    /* A target still bound as a texture is unbound before it is drawn to,
     * and the new textures bound once the target has changed. */
    for (unit = 0ul; unit < V9X_D3D_SVGA_STAGES; ++unit) {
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
    for (unit = 0ul; unit < V9X_D3D_SVGA_STAGES; ++unit) {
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
    v9x_d3d_svga_set_shader(stream, shid);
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
    V9X_D3D_SVGA_TEXTURE resolved[V9X_D3D_SVGA_UNITS];
    V9X_D3D_SVGA_TARGETS targets;
    V9X_D3D_SVGA_SURFACE *textures[V9X_D3D_SVGA_STAGES];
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
    ok = v9x_d3d_svga_obtain_targets(draw, &state, &targets);
    for (unit = 0ul; unit < V9X_D3D_SVGA_STAGES; ++unit) {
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
    if (!v9x_d3d_svga_refresh_targets(draw, &targets) ||
        (textures[0] != 0 &&
         !v9x_d3d_svga_refresh(textures[0], layouts[0])) ||
        (textures[1] != 0 &&
         !v9x_d3d_svga_refresh(textures[1], layouts[1]))) {
        return 0;
    }

    v9x_d3d_svga_count_draw(&targets, triangle_count, textures[0] != 0);
    if (state.keyed != 0ul) {
        ++v9x_hal->d3d_diagnostics.color_key_draws;
    }
    v9x_d3d_svga_say(&state, targets.target, targets.depth, textures,
                     V9X_SVGA3D_INVALID_ID);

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
    return v9x_d3d_svga_drawn(&targets);
}

/* ------------------------------------------------------------------ */
/* Drawing under a pixel shader.                                        */

/*
 * A draw's shader, as DDI 8's and DDI 9's entries give it: one of the two
 * programs, what its samplers are bound to, and where a vertex of the
 * core's keeps the fog factor when it has one of its own.
 */
typedef struct v9x_d3d_svga_shade {
    DWORD serial;
    const V9X_PS11_PROGRAM *ps11;       /* DDI 8's */
    const V9X_SM_PROGRAM *program;      /* DDI 9's, when that is null */
    const V9X_R3D_TEXTURE *textures;
    DWORD samplers;     /* the stages the program looks up */
    DWORD cubes;        /* 2.0 and up: what it declares them */
    DWORD volumes;
    DWORD typed;        /* it declares them: the textures must agree */
    DWORD projected;
    DWORD floats;       /* in a vertex of the core's */
} V9X_D3D_SVGA_SHADE;

/* Where the core's wide vertices keep their colours, coordinate sets and,
 * in the longer one alone, the fog factor (d3d_ps.h, d3d_ps9.h). */
#define V9X_D3D_SVGA_WIDE_COLOR 4ul
#define V9X_D3D_SVGA_WIDE_SETS  12ul
#define V9X_D3D_SVGA_WIDE_FOG   44ul

/* The longest stream of tokens: 512 instruction slots of ps_3_0 with their
 * declarations and definitions, six words each at the most but texldd's. */
#define V9X_D3D_SVGA_TOKENS     6144ul

/* The room a program leaves: it goes from the host, and its pages are free
 * once no draw queued reads them. */
static int v9x_d3d_svga_drop_program(V9X_D3D_SVGA_PROGRAM *entry)
{
    struct v9x_svga3d_stream *stream = v9x_svga_stream(16ul);
    DWORD shid = (DWORD)(entry - v9x_d3d_svga_programs);

    if (v9x_d3d_svga_shid == shid) {
        v9x_d3d_svga_set_shader(stream, V9X_SVGA3D_INVALID_ID);
    }
    v9x_svga3d_destroy_gb_shader(stream, shid);
    entry->used = 0ul;
    v9x_svga3d_pool_give(&v9x_d3d_svga_program_pool, entry->page,
                         entry->pages);
    return v9x_svga_wait(entry->fence);
}

/*
 * The host's shader for the program with these stages, built if it is not
 * there; null when it cannot be. Those longest unused make room.
 */
static V9X_D3D_SVGA_PROGRAM *v9x_d3d_svga_program_for(
    const V9X_D3D_SVGA_SHADE *shade, const V9X_D3D_SVGA_PS_DESC *desc)
{
    static v9x_u32 tokens[V9X_D3D_SVGA_TOKENS];
    static V9X_SM_INST room[V9X_D3D_SVGA_PS11_ROOM];
    V9X_SM_PROGRAM converted;
    const V9X_SM_PROGRAM *program = shade->program;
    V9X_D3D_SVGA_PS_INFO info;
    V9X_D3D_SVGA_PROGRAM *slot = 0;
    BYTE *to;
    DWORD page;
    DWORD pages;
    DWORD index;

    ++v9x_d3d_svga_program_clock;
    for (index = 0ul; index < V9X_SVGA_PROGRAMS; ++index) {
        V9X_D3D_SVGA_PROGRAM *entry = &v9x_d3d_svga_programs[index];

        if (entry->used != 0ul && entry->serial == shade->serial &&
            entry->desc.cube == desc->cube &&
            entry->desc.projected == desc->projected &&
            entry->desc.unbound == desc->unbound &&
            entry->desc.opaque == desc->opaque &&
            entry->desc.fog == desc->fog) {
            entry->stamp = v9x_d3d_svga_program_clock;
            return entry;
        }
    }

    if (shade->ps11 != 0) {
        v9x_d3d_svga_ps11_program(shade->ps11, room, &converted);
        program = &converted;
    }
    if (v9x_d3d_svga_ps_build(tokens, V9X_D3D_SVGA_TOKENS, program, desc,
                              &info) == 0ul) {
        return 0;
    }
    pages = (info.words * 4ul + V9X_D3D_SVGA_PAGE - 1ul) / V9X_D3D_SVGA_PAGE;
    for (;;) {
        V9X_D3D_SVGA_PROGRAM *oldest = 0;

        slot = 0;
        for (index = 0ul; index < V9X_SVGA_PROGRAMS; ++index) {
            V9X_D3D_SVGA_PROGRAM *entry = &v9x_d3d_svga_programs[index];

            if (entry->used == 0ul) {
                slot = entry;
            } else if (oldest == 0 || entry->stamp < oldest->stamp) {
                oldest = entry;
            }
        }
        page = slot != 0 ? v9x_svga3d_pool_take(&v9x_d3d_svga_program_pool,
                                                pages)
                         : V9X_SVGA3D_POOL_NONE;
        if (page != V9X_SVGA3D_POOL_NONE) {
            break;
        }
        if (oldest == 0 || !v9x_d3d_svga_drop_program(oldest)) {
            return 0;
        }
    }

    to = (BYTE *)v9x_hal->engine.ring_linear_base +
         (v9x_d3d_svga_program_page + page) * V9X_D3D_SVGA_PAGE;
    v9x_d3d_svga_copy_words(to, tokens, info.words);
    v9x_svga3d_define_gb_pixel_shader(
        v9x_svga_stream(16ul), (DWORD)(slot - v9x_d3d_svga_programs),
        info.words * 4ul, V9X_SVGA_MOB_PROGRAMS, page * V9X_D3D_SVGA_PAGE);
    slot->used = 1ul;
    slot->serial = shade->serial;
    slot->desc = *desc;
    slot->info = info;
    slot->sm3 = program->major == 3ul ? 1ul : 0ul;
    slot->page = page;
    slot->pages = pages;
    slot->stamp = v9x_d3d_svga_program_clock;
    slot->fence = v9x_svga_fence();
    return slot;
}

/* Float constants from c0, said where they changed: the run from the first
 * register that did to the last. */
static void v9x_d3d_svga_say_constants(const v9x_u32 *values, DWORD count)
{
    DWORD first = V9X_D3D_SVGA_NONE;
    DWORD last = 0ul;
    DWORD reg;
    DWORD c;

    for (reg = 0ul; reg < count; ++reg) {
        const v9x_u32 *to = &values[reg * 4ul];
        v9x_u32 *held = &v9x_d3d_svga_constants[reg * 4ul];

        if (reg < v9x_d3d_svga_constants_known && held[0] == to[0] &&
            held[1] == to[1] && held[2] == to[2] && held[3] == to[3]) {
            continue;
        }
        for (c = 0ul; c < 4ul; ++c) {
            held[c] = to[c];
        }
        if (first == V9X_D3D_SVGA_NONE) {
            first = reg;
        }
        last = reg;
    }
    if (first == V9X_D3D_SVGA_NONE) {
        return;
    }
    if (count > v9x_d3d_svga_constants_known) {
        v9x_d3d_svga_constants_known = count;
    }
    v9x_svga3d_set_pixel_constants(
        v9x_svga_stream((last - first + 1ul) * 4ul + 16ul), V9X_SVGA_CID,
        V9X_SVGA3D_CONST_FLOAT, first, &values[first * 4ul],
        last - first + 1ul);
}

/* The integer and boolean constants, for a program that reads any. */
static void v9x_d3d_svga_say_flow(const V9X_R3D_SHADER9 *shader,
                                  const V9X_D3D_SVGA_PS_INFO *info)
{
    struct v9x_svga3d_stream *stream;
    DWORD changed = v9x_d3d_svga_flow_known == 0ul ? 1ul : 0ul;
    DWORD at;

    if ((info->ints | info->bools) == 0ul) {
        return;
    }
    for (at = 0ul; at < 64ul; ++at) {
        v9x_u32 value = (v9x_u32)shader->ints[at / 4ul][at % 4ul];

        if (v9x_d3d_svga_ints[at] != value) {
            v9x_d3d_svga_ints[at] = value;
            changed = 1ul;
        }
    }
    for (at = 0ul; at < 16ul; ++at) {
        v9x_u32 value = shader->bools[at] != 0ul ? 1ul : 0ul;

        if (v9x_d3d_svga_bools[at] != value) {
            v9x_d3d_svga_bools[at] = value;
            changed = 1ul;
        }
    }
    if (changed == 0ul) {
        return;
    }
    stream = v9x_svga_stream(128ul);
    v9x_svga3d_set_pixel_constants(stream, V9X_SVGA_CID,
                                   V9X_SVGA3D_CONST_INT, 0ul,
                                   v9x_d3d_svga_ints, 16ul);
    v9x_svga3d_set_pixel_constants(stream, V9X_SVGA_CID,
                                   V9X_SVGA3D_CONST_BOOL, 0ul,
                                   v9x_d3d_svga_bools, 16ul);
    v9x_d3d_svga_flow_known = 1ul;
}

/* Four channels, r g b a, as a D3DCOLOR. On the bits where a channel is
 * outside [0, 1] or no number; inside, the sum's low mantissa bits are the
 * value rounded, with no conversion by the run-time library. */
static DWORD v9x_d3d_svga_pack_colour(const float *rgba)
{
    static const BYTE shifts[4] = { 16u, 8u, 0u, 24u };
    DWORD colour = 0ul;
    DWORD c;

    for (c = 0ul; c < 4ul; ++c) {
        DWORD bits = *(const DWORD *)&rgba[c];
        DWORD value;

        if ((bits & 0x80000000ul) != 0ul) {
            value = 0ul;
        } else if (bits >= V9X_D3D_SVGA_ONE_BITS) {
            value = 0xfful;
        } else {
            float sum = rgba[c] * 255.0f + 12582912.0f;  /* 1.5 * 2^23 */

            value = *(DWORD *)&sum & 0xfful;
        }
        colour |= value << shifts[c];
    }
    return colour;
}

/*
 * What a program's vertices hold: the position, then the colours and
 * coordinate sets it reads and nothing else. 3.0 takes its colours as they
 * are; before it they are packed, as the fixed function's, 2.0 holding
 * them to [0, 1] itself.
 */
typedef struct v9x_d3d_svga_vertex {
    struct v9x_svga3d_decl decls[V9X_D3D_SVGA_DECLS_WIDE];
    DWORD decl_count;
    DWORD words;
    DWORD colors;
    DWORD sets;
    DWORD packed;
    DWORD fog_input;
} V9X_D3D_SVGA_VERTEX;

static void v9x_d3d_svga_declare(V9X_D3D_SVGA_VERTEX *layout, DWORD type,
                                 DWORD usage, DWORD index, DWORD words)
{
    struct v9x_svga3d_decl *decl = &layout->decls[layout->decl_count];

    decl->type = type;
    decl->usage = usage;
    decl->usage_index = index;
    decl->offset = layout->words * 4ul;
    ++layout->decl_count;
    layout->words += words;
}

static void v9x_d3d_svga_lay_vertex(const V9X_D3D_SVGA_PROGRAM *entry,
                                    V9X_D3D_SVGA_VERTEX *layout)
{
    const V9X_D3D_SVGA_PS_INFO *info = &entry->info;
    DWORD at;

    layout->decl_count = 0ul;
    layout->words = 0ul;
    layout->fog_input = info->fog_input;
    layout->packed = entry->sm3 == 0ul ? 1ul : 0ul;
    layout->colors = info->colors | (info->fog_input == 1ul ? 2ul : 0ul);
    layout->sets = info->coords | (info->fog_input >= 2ul
                                       ? 1ul << (info->fog_input - 2ul)
                                       : 0ul);
    v9x_d3d_svga_declare(layout, V9X_SVGA3D_DECLTYPE_FLOAT4,
                         V9X_SVGA3D_DECLUSAGE_POSITIONT, 0ul, 4ul);
    for (at = 0ul; at < 2ul; ++at) {
        if ((layout->colors & (1ul << at)) != 0ul) {
            v9x_d3d_svga_declare(layout,
                                 layout->packed != 0ul
                                     ? V9X_SVGA3D_DECLTYPE_D3DCOLOR
                                     : V9X_SVGA3D_DECLTYPE_FLOAT4,
                                 V9X_SVGA3D_DECLUSAGE_COLOR, at,
                                 layout->packed != 0ul ? 1ul : 4ul);
        }
    }
    for (at = 0ul; at < V9X_D3D_SVGA_PS_TEXCOORDS; ++at) {
        if ((layout->sets & (1ul << at)) != 0ul) {
            v9x_d3d_svga_declare(layout, V9X_SVGA3D_DECLTYPE_FLOAT4,
                                 V9X_SVGA3D_DECLUSAGE_TEXCOORD, at, 4ul);
        }
    }
}

/* One vertex's colours and sets, past its position. */
static void v9x_d3d_svga_write_inputs(const V9X_D3D_SVGA_VERTEX *layout,
                                      DWORD *to, const float *vertex)
{
    float colour[4];
    DWORD at;
    DWORD c;

    for (at = 0ul; at < 2ul; ++at) {
        if ((layout->colors & (1ul << at)) == 0ul) {
            continue;
        }
        for (c = 0ul; c < 4ul; ++c) {
            colour[c] = vertex[V9X_D3D_SVGA_WIDE_COLOR + at * 4ul + c];
        }
        if (at == 1ul && layout->fog_input == 1ul) {
            colour[3] = vertex[V9X_D3D_SVGA_WIDE_FOG];
        }
        if (layout->packed != 0ul) {
            *to++ = v9x_d3d_svga_pack_colour(colour);
        } else {
            v9x_d3d_svga_copy_words(to, colour, 4ul);
            to += 4;
        }
    }
    for (at = 0ul; at < V9X_D3D_SVGA_PS_TEXCOORDS; ++at) {
        if ((layout->sets & (1ul << at)) == 0ul) {
            continue;
        }
        v9x_d3d_svga_copy_words(
            to, vertex + V9X_D3D_SVGA_WIDE_SETS + at * 4ul, 4ul);
        if (layout->fog_input == at + 2ul) {
            *(float *)to = vertex[V9X_D3D_SVGA_WIDE_FOG];
        }
        to += 4;
    }
}

/*
 * The core's wide triangles into the vertex buffer, as
 * v9x_d3d_svga_write_triangles writes the fixed function's and with its
 * rules for what is dropped. A vertex with no use for its 1/w is given 1.
 */
static DWORD v9x_d3d_svga_write_wide(const V9X_D3D_SVGA_VERTEX *layout,
                                     DWORD *to, const float *vertices,
                                     DWORD floats, DWORD triangles,
                                     float shift)
{
    int perspective = layout->words > 4ul;
    DWORD written = 0ul;
    DWORD corner;

    for (; triangles != 0ul; --triangles, vertices += 3ul * floats) {
        DWORD *at = to + written * 3ul * layout->words;
        const float *vertex = vertices;

        for (corner = 0ul; corner < 3ul; ++corner) {
            const DWORD *from = (const DWORD *)vertex;
            DWORD rhw = from[3];

            if ((from[0] & 0x7ffffffful) >= V9X_D3D_SVGA_GUARD_BITS ||
                (from[1] & 0x7ffffffful) >= V9X_D3D_SVGA_GUARD_BITS ||
                (from[2] & 0x7ffffffful) >= V9X_D3D_SVGA_INF_BITS) {
                break;
            }
            if (rhw - 1ul >= V9X_D3D_SVGA_INF_BITS - 1ul) {
                if (perspective) {
                    break;
                }
                rhw = V9X_D3D_SVGA_ONE_BITS;
            }
            *(float *)&at[0] = vertex[0] + shift;
            *(float *)&at[1] = vertex[1] + shift;
            at[2] = from[2];
            at[3] = rhw;
            v9x_d3d_svga_write_inputs(layout, at + 4, vertex);
            at += layout->words;
            vertex += floats;
        }
        if (corner == 3ul) {
            ++written;
        } else {
            ++v9x_hal->d3d_diagnostics.m64_degenerate;
        }
    }
    return written;
}

/* Whether a shader's texture is of the kind the program looks up, and what
 * its stage then adds to desc. */
static int v9x_d3d_svga_shade_stage(const V9X_D3D_SVGA_SHADE *shade,
                                    const V9X_D3D_SVGA_TEXTURE *resolved,
                                    DWORD bit, V9X_D3D_SVGA_PS_DESC *desc)
{
    if (shade->typed != 0ul) {
        if ((resolved->cube != 0) != ((shade->cubes & bit) != 0ul) ||
            (resolved->volume != 0) != ((shade->volumes & bit) != 0ul)) {
            return 0;
        }
    } else if (resolved->volume) {
        return 0;
    } else if (resolved->cube) {
        desc->cube |= bit;
    }
    if (!resolved->has_alpha) {
        desc->opaque |= bit;
    }
    return 1;
}

/*
 * A draw under a pixel shader (docs\decisions\2026-12-16-vm-pixel-shaders.md
 * and 2026-12-16-vm-directx9-shaders.md). The target, depth, blend and
 * alpha test are the fixed function's, stated for a draw with no texture;
 * the texture stages, specular and fog are the program's (d3d_svga_ps.h).
 * shader9 is DDI 9's record, null for DDI 8's.
 */
static int v9x_d3d_svga_draw_shade(const V9X_R3D_DRAW *draw,
                                   const V9X_D3D_SVGA_SHADE *shade,
                                   const V9X_PS11_ENV *env,
                                   const V9X_R3D_SHADER9 *shader9,
                                   const float *vertices,
                                   DWORD triangle_count)
{
    /* Static, as HAL callbacks run on small stacks, one at a time. */
    static V9X_D3D_SVGA_STATE state;
    static V9X_D3D_SVGA_SURFACE wanted[V9X_D3D_SVGA_STAGES];
    static V9X_R3D_DRAW plain;
    static v9x_u32 values[V9X_D3D_SVGA_PS_CONSTANTS * 4u];
    static V9X_D3D_SVGA_VERTEX layout;
    V9X_D3D_SVGA_TEXTURE resolved[V9X_D3D_SVGA_STAGES];
    V9X_D3D_SVGA_SURFACE *textures[V9X_D3D_SVGA_STAGES];
    const V9X_D3D_SVGA_LAYOUT *unused;
    struct v9x_svga3d_decl decls[V9X_D3D_SVGA_DECLS_WIDE];
    V9X_D3D_SVGA_TARGETS targets;
    V9X_D3D_SVGA_PS_DESC desc;
    V9X_D3D_SVGA_PROGRAM *entry;
    DWORD bound = 0ul;
    DWORD most;
    DWORD unit;
    DWORD reason;
    DWORD index;
    int ok;

    if (!v9x_d3d_svga_ready() || !v9x_svga_validate()) {
        if (v9x_hal != 0) {
            ++v9x_hal->d3d_diagnostics.m64_unrenderable;
        }
        return 0;
    }

    desc.cube = 0ul;
    desc.opaque = 0ul;
    desc.projected = shade->projected;
    desc.fog = draw->fog_enable == 0ul
                   ? V9X_D3D_SVGA_PS_FOG_NONE
                   : shader9 != 0 ? V9X_D3D_SVGA_PS_FOG_OWN
                                  : V9X_D3D_SVGA_PS_FOG_COLOR1;
    for (unit = 0ul; unit < V9X_D3D_SVGA_STAGES; ++unit) {
        DWORD bit = 1ul << unit;

        if ((shade->samplers & bit) == 0ul ||
            shade->textures[unit].object == 0) {
            continue;
        }
        bound |= bit;
        if (v9x_d3d_svga_want_texture(&wanted[unit], &shade->textures[unit],
                                      &resolved[unit], &unused, 1) &&
            !v9x_d3d_svga_shade_stage(shade, &resolved[unit], bit, &desc)) {
            resolved[unit].known = 0;       /* the map refuses it */
        }
    }
    desc.unbound = shade->samplers & ~bound;

    plain = *draw;
    plain.texture.object = 0;
    plain.texture.levels = 0;
    plain.texture.level_count = 0ul;
    plain.texture1.object = 0;
    plain.texture1.levels = 0;
    plain.texcoords1 = 0;
    plain.specular_enable = 0ul;
    plain.fog_enable = 0ul;
    plain.color_key_enable = 0ul;
    reason = v9x_d3d_svga_map_shader(&plain, shade->textures, resolved,
                                     bound, &state);
    if (reason != V9X_D3D_SVGA_REFUSE_NONE) {
        v9x_d3d_svga_count_refusal(draw, reason);
        return 0;
    }
    entry = v9x_d3d_svga_program_for(shade, &desc);
    if (entry == 0) {
        v9x_d3d_svga_count_refusal(draw, V9X_D3D_SVGA_REFUSE_PROGRAM);
        return 0;
    }

    /* Every surface first: finding room may write others back. */
    ok = v9x_d3d_svga_obtain_targets(draw, &state, &targets);
    for (unit = 0ul; unit < V9X_D3D_SVGA_STAGES; ++unit) {
        textures[unit] = 0;
        if (ok && (bound & (1ul << unit)) != 0ul) {
            textures[unit] = v9x_d3d_svga_obtain(&wanted[unit]);
            ok = textures[unit] != 0;
        }
    }
    if (!ok) {
        v9x_d3d_svga_count_refusal(draw, V9X_D3D_SVGA_REFUSE_MEMORY);
        return 0;
    }
    if (!v9x_d3d_svga_refresh_targets(draw, &targets)) {
        return 0;
    }
    for (unit = 0ul; unit < V9X_D3D_SVGA_STAGES; ++unit) {
        if (textures[unit] != 0 && !v9x_d3d_svga_refresh(textures[unit], 0)) {
            return 0;
        }
    }

    v9x_d3d_svga_count_draw(&targets, triangle_count, bound != 0ul);
    v9x_d3d_svga_say(&state, targets.target, targets.depth, textures,
                     (DWORD)(entry - v9x_d3d_svga_programs));
    if (shader9 == 0) {
        v9x_d3d_svga_ps11_constants(shade->ps11, env, draw->fog_color,
                                    values);
    } else if (shade->typed == 0ul) {
        v9x_d3d_svga_ps1x_constants(
            shade->program, shader9->constants,
            (const float (*)[4])shader9->bump,
            (const float (*)[2])shader9->luminance, V9X_D3D_CAPS9_PS1X_MAX,
            draw->fog_color, values);
    } else {
        v9x_d3d_svga_ps9_constants(&entry->info, shader9->constants,
                                   shader9->ints,
                                   draw->fog_color, values);
        v9x_d3d_svga_say_flow(shader9, &entry->info);
    }
    v9x_d3d_svga_say_constants(values, entry->info.constants);

    v9x_d3d_svga_lay_vertex(entry, &layout);
    most = V9X_SVGA_SEGMENT_BYTES / (layout.words * 12ul);
    while (triangle_count != 0ul) {
        DWORD chunk = triangle_count < most ? triangle_count : most;
        struct v9x_svga3d_stream *stream;
        DWORD offset;
        DWORD good;
        BYTE *to = v9x_svga_vertices(chunk * layout.words * 12ul, &offset);

        if (to == 0) {
            return 0;
        }
        good = v9x_d3d_svga_write_wide(&layout, (DWORD *)to, vertices,
                                       shade->floats, chunk,
                                       draw->centre_offset - 0.5f);
        if (good != 0ul) {
            for (index = 0ul; index < layout.decl_count; ++index) {
                decls[index] = layout.decls[index];
                decls[index].offset += offset;
            }
            stream = v9x_svga_stream(V9X_D3D_SVGA_DRAW_WORDS);
            v9x_svga3d_update_gb_bytes(stream, V9X_SVGA_SID_VERTICES, offset,
                                       good * layout.words * 12ul);
            v9x_svga3d_draw_triangles(stream, V9X_SVGA_CID,
                                      V9X_SVGA_SID_VERTICES,
                                      layout.words * 4ul, decls,
                                      layout.decl_count, good);
        }
        vertices += chunk * 3ul * shade->floats;
        triangle_count -= chunk;
    }
    entry->fence = v9x_svga_fence();
    return v9x_d3d_svga_drawn(&targets);
}

/* DDI 8's draw_shader: PS 1.0 and 1.1. */
static int v9x_d3d_svga_draw_shader(const V9X_R3D_DRAW *draw,
                                    const V9X_R3D_SHADER *shader,
                                    const float *vertices,
                                    DWORD triangle_count)
{
    V9X_D3D_SVGA_SHADE shade;

    if (draw == 0 || shader == 0 || shader->program == 0 || vertices == 0 ||
        triangle_count == 0ul) {
        return 0;
    }
    shade.serial = shader->serial;
    shade.ps11 = shader->program;
    shade.program = 0;
    shade.textures = shader->texture;
    shade.samplers = shader->program->samples;
    shade.cubes = 0ul;
    shade.volumes = 0ul;
    shade.typed = 0ul;
    shade.projected = shader->env.projected;
    shade.floats = V9X_R3D_SHADER_FLOATS;
    return v9x_d3d_svga_draw_shade(draw, &shade, &shader->env, 0, vertices,
                                   triangle_count);
}

/* DDI 9's draw_shader9: PS 1.2 to 3.0. */
static int v9x_d3d_svga_draw_shader9(const V9X_R3D_DRAW *draw,
                                     const V9X_R3D_SHADER9 *shader,
                                     const float *vertices,
                                     DWORD triangle_count)
{
    /* The last shader's samplers: a program is read once for them, not at
     * every draw. */
    static DWORD serial;
    static DWORD samplers;
    static DWORD cubes;
    static DWORD volumes;
    V9X_D3D_SVGA_SHADE shade;

    if (draw == 0 || shader == 0 || shader->program == 0 ||
        shader->constants == 0 || shader->ints == 0 || shader->bools == 0 ||
        vertices == 0 || triangle_count == 0ul) {
        return 0;
    }
    if (serial != shader->serial) {
        v9x_d3d_svga_ps_samplers(shader->program, &samplers, &cubes,
                                 &volumes);
        serial = shader->serial;
    }
    shade.serial = shader->serial;
    shade.ps11 = 0;
    shade.program = shader->program;
    shade.textures = shader->texture;
    shade.samplers = samplers;
    shade.cubes = cubes;
    shade.volumes = volumes;
    shade.typed = shader->program->major != 1ul ? 1ul : 0ul;
    shade.projected = shade.typed != 0ul ? 0ul : shader->projected;
    shade.floats = V9X_R3D_SHADER9_FLOATS;
    return v9x_d3d_svga_draw_shade(draw, &shade, 0, shader, vertices,
                                   triangle_count);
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
    DWORD unit;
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

        /* Direct3D 9 wants the target no larger, and holds the clear to a
         * smaller one: the Z buffer cleared after a 256x256 texture had
         * been drawn kept its old depth outside that corner, and 3DMark
         * 2001 SE's Lobby was drawn there alone (boot 47). */
        if (bound != 0 &&
            (bound->width != width || bound->height != height)) {
            v9x_d3d_svga_set_colour(stream, V9X_SVGA3D_INVALID_ID);
        }
        v9x_d3d_svga_set_depth(stream, entry);
    } else {
        for (unit = 0ul; unit < V9X_D3D_SVGA_STAGES; ++unit) {
            v9x_d3d_svga_set_stage(stream, unit, V9X_SVGA3D_TS_BIND_TEXTURE,
                                   V9X_SVGA3D_INVALID_ID);
        }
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
    const V9X_D3D_SVGA_BLOCK *block;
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
    if (entry != 0) {
        return entry;
    }
    /* A cube's other faces, a volume's levels. */
    block = v9x_d3d_svga_block_holding(offset);
    if (block != 0) {
        return v9x_d3d_svga_find(block->base);
    }
    if ((surface->ddsCaps & V9X_DDSCAPS_MIPMAP) == 0ul) {
        return 0;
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

/* A level's pitch: rows of DXT's blocks packed, as the runtime writes them
 * whatever the pitch says (d3d_nv50.c's DXT locks); others on 8 bytes. */
static DWORD v9x_d3d_svga_level_pitch(const V9X_D3D_SVGA_SURFACE *shape,
                                      DWORD level)
{
    DWORD bytes = v9x_d3d_svga_cells(shape, shape->width, level) *
                  shape->cell;

    return shape->edge != 1ul ? bytes : (bytes + 7ul) & ~7ul;
}

/* A doubleword of a surface's DDRAWI_DDRAWSURFACE_MORE, or 0. */
static DWORD v9x_d3d_svga_more(const V9X_DD_SURFACE_LCL *surface, DWORD at)
{
    const BYTE *more = (const BYTE *)surface->lpSurfMore;

    if (more == 0 || IsBadReadPtr(more, at + 4ul)) {
        return 0ul;
    }
    return *(const DWORD *)(more + at);
}

/*
 * The levels of a DirectX 9 lightweight chain, whose top arrives alone:
 * every level its edges allow, or a smaller count where a runtime sends
 * one; 0 for any other surface (d3d_vi.c's v9x_d3d_vi_lightweight_levels,
 * docs\decisions\2026-12-07-ddi9-lightweight-mipmaps.md).
 */
static DWORD v9x_d3d_svga_lightweight(const V9X_DD_SURFACE_LCL *surface)
{
    DWORD longest = surface->lpGbl->wWidth > surface->lpGbl->wHeight
                        ? (DWORD)surface->lpGbl->wWidth
                        : (DWORD)surface->lpGbl->wHeight;
    DWORD possible = 1ul;
    DWORD count;

    if ((v9x_d3d_svga_more(surface, V9X_DD_SURFACE_MORE_CAPS3) &
         V9X_DDSCAPS3_LIGHTWEIGHTMIPMAP) == 0ul) {
        return 0ul;
    }
    while (longest > 1ul && possible < V9X_D3D_SVGA_LEVELS) {
        longest >>= 1;
        ++possible;
    }
    count = v9x_d3d_svga_more(surface, V9X_DD_SURFACE_MORE_MIPMAPCOUNT);
    return count != 0ul && count < possible ? count : possible;
}

/*
 * A free block laid out for shape's faces, slices and levels: a face after
 * another, each its levels, each level its slices. The caller places the
 * surfaces and then keeps it (v9x_d3d_svga_keep_block); until then it is
 * still free. Null when all are taken or the shape is past the engine.
 */
static V9X_D3D_SVGA_BLOCK *v9x_d3d_svga_lay_block(
    const V9X_D3D_SVGA_SURFACE *shape)
{
    V9X_D3D_SVGA_BLOCK *block = 0;
    DWORD bytes = 0ul;
    DWORD index;
    DWORD level;

    for (index = 0ul; index < V9X_D3D_SVGA_BLOCKS && block == 0; ++index) {
        if (v9x_d3d_svga_blocks[index].used == 0ul) {
            block = &v9x_d3d_svga_blocks[index];
        }
    }
    if (block == 0 || shape->levels == 0ul ||
        shape->levels > V9X_D3D_SVGA_LEVELS || shape->width == 0ul ||
        shape->height == 0ul || shape->width > V9X_D3D_SVGA_SIDE_MAX ||
        shape->height > V9X_D3D_SVGA_SIDE_MAX) {
        return 0;
    }
    for (level = 0ul; level < shape->levels; ++level) {
        block->level_offset[level] = bytes;
        block->level_pitch[level] = v9x_d3d_svga_level_pitch(shape, level);
        bytes += (block->level_pitch[level] *
                      v9x_d3d_svga_cells(shape, shape->height, level) *
                      v9x_d3d_svga_slices(shape, level) +
                  V9X_D3D_SVGA_PLACE_ALIGN - 1ul) &
                 ~(V9X_D3D_SVGA_PLACE_ALIGN - 1ul);
    }
    block->width = shape->width;
    block->height = shape->height;
    block->slices = shape->slices;
    block->faces = shape->faces;
    block->levels = shape->levels;
    block->face_stride = bytes;
    block->bytes = bytes * shape->faces;
    return block;
}

static void v9x_d3d_svga_keep_block(V9X_D3D_SVGA_BLOCK *block, DWORD base)
{
    DWORD *head = &v9x_d3d_svga_block_hash[v9x_d3d_svga_bucket(base)];

    block->used = 1ul;
    block->base = base;
    block->next = *head;
    *head = (DWORD)(block - v9x_d3d_svga_blocks) + 1ul;
}

static void v9x_d3d_svga_forget_block(V9X_D3D_SVGA_BLOCK *block)
{
    DWORD *link = &v9x_d3d_svga_block_hash[v9x_d3d_svga_bucket(block->base)];
    DWORD index = (DWORD)(block - v9x_d3d_svga_blocks) + 1ul;

    while (*link != 0ul && *link != index) {
        link = &v9x_d3d_svga_blocks[*link - 1ul].next;
    }
    if (*link == index) {
        *link = block->next;
    }
    block->used = 0ul;
}

/*
 * Which face and level of a cube each surface of the list is: six faces,
 * each its top and then its levels, every one naming its face in DDSCAPS2
 * (the HD 4600's boot 131 record), its level told by its edge, each pair
 * once. +X's top leads the list: it holds the block. 0 for any other list.
 */
static int v9x_d3d_svga_cube_offsets(const V9X_DDHAL_CREATESURFACEDATA *data,
                                     const V9X_D3D_SVGA_BLOCK *block,
                                     v9x_u32 *offsets, v9x_u32 *pitches)
{
    V9X_DD_SURFACE_LCL **list = (V9X_DD_SURFACE_LCL **)data->lplpSList;
    DWORD seen[V9X_D3D_SVGA_CUBE_FACES];
    DWORD index;
    DWORD face;
    DWORD level;

    if (block->width != block->height) {
        return 0;
    }
    for (face = 0ul; face < V9X_D3D_SVGA_CUBE_FACES; ++face) {
        seen[face] = 0ul;
    }
    for (index = 0ul; index < data->dwSCnt; ++index) {
        const V9X_DD_SURFACE_LCL *surface = list[index];
        DWORD bits;

        if (surface == 0 || surface->lpGbl == 0) {
            return 0;
        }
        bits = v9x_d3d_svga_more(surface, V9X_DD_SURFACE_MORE_CAPS2) &
               V9X_DDSCAPS2_CUBEMAP_ALLFACES;
        for (face = 0ul; face < V9X_D3D_SVGA_CUBE_FACES; ++face) {
            if (bits == (0x400ul << face)) {
                break;
            }
        }
        for (level = 0ul; level < block->levels; ++level) {
            if ((DWORD)surface->lpGbl->wWidth ==
                v9x_d3d_svga_edge(block->width, level)) {
                break;
            }
        }
        if (face == V9X_D3D_SVGA_CUBE_FACES || level == block->levels ||
            surface->lpGbl->wHeight != surface->lpGbl->wWidth ||
            (seen[face] & (1ul << level)) != 0ul ||
            (index == 0ul && (face != 0ul || level != 0ul))) {
            return 0;
        }
        seen[face] |= 1ul << level;
        offsets[index] = face * block->face_stride +
                         block->level_offset[level];
        pitches[index] = block->level_pitch[level];
    }
    return 1;
}

/* Whether the list is a chain of shape's levels, the top first, a volume's
 * with their slices (DDSCAPS4). */
static int v9x_d3d_svga_is_chain(const V9X_DDHAL_CREATESURFACEDATA *data,
                                 const V9X_D3D_SVGA_SURFACE *shape)
{
    V9X_DD_SURFACE_LCL **list = (V9X_DD_SURFACE_LCL **)data->lplpSList;
    DWORD level;

    for (level = 0ul; level < data->dwSCnt; ++level) {
        const V9X_DD_SURFACE_LCL *member = list[level];

        if (member == 0 || member->lpGbl == 0 ||
            (DWORD)member->lpGbl->wWidth !=
                v9x_d3d_svga_edge(shape->width, level) ||
            (DWORD)member->lpGbl->wHeight !=
                v9x_d3d_svga_edge(shape->height, level) ||
            (shape->slices != 0ul &&
             v9x_d3d_svga_more(member, V9X_DD_SURFACE_MORE_CAPS4) !=
                 v9x_d3d_svga_slices(shape, level))) {
            return 0;
        }
    }
    return 1;
}

/* The list placed as one remembered block: a cube, a volume, or the top of
 * a lightweight chain. Non-zero when it was. */
static int v9x_d3d_svga_place_block(V9X_DDHAL_CREATESURFACEDATA *data,
                                    const V9X_D3D_SVGA_SURFACE *shape)
{
    static v9x_u32 offsets[V9X_D3D_SVGA_CUBE_FACES * V9X_D3D_SVGA_LEVELS];
    static v9x_u32 pitches[V9X_D3D_SVGA_CUBE_FACES * V9X_D3D_SVGA_LEVELS];
    V9X_DD_SURFACE_LCL **list = (V9X_DD_SURFACE_LCL **)data->lplpSList;
    V9X_D3D_SVGA_BLOCK *block = v9x_d3d_svga_lay_block(shape);
    DWORD base;
    DWORD level;

    if (block == 0) {
        return 0;
    }
    if (shape->faces != 1ul) {
        if (!v9x_d3d_svga_cube_offsets(data, block, offsets, pitches)) {
            return 0;
        }
    } else {
        if (!v9x_d3d_svga_is_chain(data, shape)) {
            return 0;
        }
        for (level = 0ul; level < shape->levels; ++level) {
            offsets[level] = block->level_offset[level];
            pitches[level] = block->level_pitch[level];
        }
    }
    if (v9x_d3d_place_chain(data, V9X_D3D_SVGA_PLACE_ALIGN, block->bytes,
                            offsets, pitches, &base) != 0ul) {
        return 0;
    }
    /* lSlicePitch, which the core's VOLUMEBLT and a lock of a box read. */
    for (level = 0ul; shape->slices != 0ul && level < data->dwSCnt;
         ++level) {
        list[level]->lpGbl->dwBlockSizeY =
            pitches[level] * v9x_d3d_svga_cells(shape, shape->height, level);
    }
    v9x_d3d_svga_keep_block(block, base);
    return 1;
}

/*
 * Placement is DirectDraw's but for what it cannot place usably: a cube,
 * whose faces must be found from one of them; a volume; a lightweight
 * chain, which it would give room for its top alone; and the formats of
 * DirectX 8's list, some of which the runtime describes with no bit count.
 * With no room for one of those the surface is out of video memory, and
 * not DirectDraw's to try.
 */
static DWORD v9x_d3d_svga_create_surface(V9X_DDHAL_CREATESURFACEDATA *data)
{
    static V9X_D3D_SVGA_SURFACE shape;
    v9x_u32 pitches[V9X_D3D_SVGA_LEVELS];
    v9x_u32 rows[V9X_D3D_SVGA_LEVELS];
    V9X_DD_SURFACE_LCL **list;
    const V9X_D3D_SVGA_FORMAT *format;
    DWORD caps2;
    DWORD level;
    int placed;

    if (v9x_hal == 0 || data == 0 || data->dwSCnt == 0ul ||
        data->lplpSList == 0) {
        return V9X_DDHAL_DRIVER_NOTHANDLED;
    }
    list = (V9X_DD_SURFACE_LCL **)data->lplpSList;
    if (list[0] == 0 || list[0]->lpGbl == 0 ||
        (list[0]->ddsCaps & V9X_DDSCAPS_TEXTURE) == 0ul ||
        (list[0]->ddsCaps & (V9X_DDSCAPS_SYSTEMMEMORY |
                             V9X_DDSCAPS_ZBUFFER)) != 0ul) {
        return V9X_DDHAL_DRIVER_NOTHANDLED;
    }
    format = v9x_d3d_svga_format_of(list[0]);
    if (format == 0) {
        return V9X_DDHAL_DRIVER_NOTHANDLED;
    }
    v9x_d3d_svga_want(&shape, 0ul, 0ul, (DWORD)list[0]->lpGbl->wWidth,
                      (DWORD)list[0]->lpGbl->wHeight, format->layout.bytes,
                      format->format);
    if (format->edge != 0ul) {
        shape.edge = format->edge;
    }
    shape.levels = data->dwSCnt;

    caps2 = v9x_d3d_svga_more(list[0], V9X_DD_SURFACE_MORE_CAPS2);
    if ((caps2 & V9X_DDSCAPS2_CUBEMAP) != 0ul) {
        shape.faces = V9X_D3D_SVGA_CUBE_FACES;
        shape.levels = data->dwSCnt / V9X_D3D_SVGA_CUBE_FACES;
        placed = data->dwSCnt % V9X_D3D_SVGA_CUBE_FACES == 0ul &&
                 v9x_d3d_svga_place_block(data, &shape);
    } else if ((caps2 & V9X_DDSCAPS2_VOLUME) != 0ul) {
        shape.slices = v9x_d3d_svga_more(list[0], V9X_DD_SURFACE_MORE_CAPS4);
        placed = shape.edge == 1ul && shape.slices != 0ul &&
                 shape.slices <= V9X_D3D_SVGA_VOLUME_MAX &&
                 shape.width <= V9X_D3D_SVGA_VOLUME_MAX &&
                 shape.height <= V9X_D3D_SVGA_VOLUME_MAX &&
                 v9x_d3d_svga_place_block(data, &shape);
    } else if (data->dwSCnt == 1ul &&
               v9x_d3d_svga_lightweight(list[0]) > 1ul) {
        shape.levels = v9x_d3d_svga_lightweight(list[0]);
        placed = v9x_d3d_svga_place_block(data, &shape);
    } else if (format->edge == 0ul) {
        return V9X_DDHAL_DRIVER_NOTHANDLED;
    } else {
        placed = data->dwSCnt <= V9X_D3D_SVGA_LEVELS &&
                 v9x_d3d_svga_is_chain(data, &shape);
        for (level = 0ul; placed && level < data->dwSCnt; ++level) {
            pitches[level] = v9x_d3d_svga_level_pitch(&shape, level);
            rows[level] = v9x_d3d_svga_cells(&shape, shape.height, level);
        }
        placed = placed &&
                 v9x_d3d_place_each(data, V9X_D3D_SVGA_PLACE_ALIGN, pitches,
                                    rows) == 0ul;
    }
    if (placed) {
        ++v9x_hal->d3d_diagnostics.texture_placed;
    }
    data->ddRVal = placed ? V9X_DD_OK : V9X_DDERR_OUTOFVIDEOMEMORY;
    return V9X_DDHAL_DRIVER_HANDLED;
}

/* The host's surface goes, and the block of one placed here; DirectDraw
 * frees the rest. */
static void v9x_d3d_svga_destroy_surface(V9X_DDHAL_DESTROYSURFACEDATA *data)
{
    const V9X_DD_SURFACE_LCL *surface;
    V9X_D3D_SVGA_SURFACE *entry;
    V9X_D3D_SVGA_BLOCK *block = 0;
    DWORD offset;

    if (data == 0) {
        return;
    }
    surface = (const V9X_DD_SURFACE_LCL *)data->lpDDSurface;
    entry = v9x_d3d_svga_surface_of(surface);
    if (entry != 0) {
        v9x_d3d_svga_drop(entry);
    }
    if (surface != 0 && surface->lpGbl != 0) {
        offset = v9x_surface_sample_offset(surface);
        if (offset != 0xfffffffful) {
            block = v9x_d3d_svga_block_at(offset);
        }
    }
    if (v9x_d3d_place_release(data, V9X_D3D_SVGA_PLACE_ALIGN) &&
        block != 0) {
        v9x_d3d_svga_forget_block(block);
    }
}

/* Level `level` of a lightweight chain, for the core's TEXBLT
 * (d3d_internal.h, texture_level). */
static int v9x_d3d_svga_texture_level(const V9X_DD_SURFACE_LCL *surface,
                                      DWORD level, DWORD *memory,
                                      LONG *pitch, DWORD *width,
                                      DWORD *height)
{
    const V9X_D3D_SVGA_BLOCK *block;

    if (surface == 0 || surface->lpGbl == 0 || level == 0ul ||
        surface->lpGbl->fpVidMem == 0ul) {
        return 0;
    }
    block = v9x_d3d_svga_block_at(v9x_surface_sample_offset(surface));
    if (block == 0 || block->faces != 1ul || block->slices != 0ul ||
        level >= block->levels) {
        return 0;
    }
    *memory = surface->lpGbl->fpVidMem + block->level_offset[level];
    *pitch = (LONG)block->level_pitch[level];
    *width = v9x_d3d_svga_edge(block->width, level);
    *height = v9x_d3d_svga_edge(block->height, level);
    return 1;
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
    v9x_d3d_svga_create_surface,
    v9x_d3d_svga_destroy_surface,
    v9x_d3d_svga_draw,
    v9x_d3d_svga_accepts,
    0,                                  /* draw_indexed */
    0,                                  /* draw_tnl */
    0,                                  /* tnl_available */
    0,                                  /* lock_surface */
    0,                                  /* unlock_surface */
    v9x_d3d_svga_draw_shader,
    v9x_d3d_svga_surface_written,
    1ul,                                /* ddi9 */
    v9x_d3d_svga_draw_shader9,
    v9x_d3d_svga_texture_level,
    0,                                  /* texture_write_cells */
    0,                                  /* volume_slice */
    v9x_d3d_svga_cpu_access
};
