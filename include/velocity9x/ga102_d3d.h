/*
 * GA102 (GeForce RTX 3080) Direct3D 7: the shaders, tables and method
 * words of a fixed-function draw. Pure policy, no I/O; ga102_3d.h has the
 * channel and what every 3D draw shares. Step 5 of
 * docs\plans\nvidia-ga102-3d.md.
 *
 * The encodings are NVIDIA's class headers (clc797.h, clc797tex.h,
 * cl902d.h), used as Mesa's nvk and nil use them. Unmeasured on the card
 * unless a record says so.
 */
#ifndef VELOCITY9X_GA102_D3D_H
#define VELOCITY9X_GA102_D3D_H

#include "velocity9x/types.h"
#include "velocity9x/status.h"
#include "velocity9x/ga102_3d.h"

/* ---- Tiled surfaces. ---- */

/* A tile is 64 bytes by 8 lines; a block is 2^block tiles tall. */
#define V9X_GA102_D3D_BLOCK_MAX      4ul
#define V9X_GA102_D3D_LEVELS_MAX     13ul

struct v9x_ga102_d3d_surface {
    v9x_u32 address;
    v9x_u32 pitch;           /* bytes */
    v9x_u32 width;           /* pixels of the format it is used in */
    v9x_u32 height;
    v9x_u32 tiled;
    v9x_u32 block;
};

/* The memory a tiled surface takes: its pitch in bytes, its block (as in
 * the struct above) and its whole size. The block is the smallest that holds
 * the lines, 2^4 tiles at most: one of the units shrinks it to that for a
 * short surface whatever it is told, and the others must agree. */
void v9x_ga102_d3d_tiled(v9x_u32 width, v9x_u32 height, v9x_u32 bytes,
                         v9x_u32 *pitch, v9x_u32 *block, v9x_u32 *total);

/*
 * A tiled mipmap chain, as nil's image layout has it. width and height are
 * texels; edge is a cell's side in texels, 1 or DXT's 4, and bytes a
 * cell's. Each level's offset and block go to offsets and blocks; *total
 * is the chain. 0 for a chain the sampler cannot have.
 */
int v9x_ga102_d3d_chain(v9x_u32 width, v9x_u32 height, v9x_u32 levels,
                        v9x_u32 bytes, v9x_u32 edge, v9x_u32 *offsets,
                        v9x_u32 *blocks, v9x_u32 *total);

/*
 * One face of a tiled cube of side texels, as above; the six lie *step bytes
 * apart, +X -X +Y -Y +Z -Z. The step is not given to the sampler, which
 * works it out: the chain rounded up to level 0's block (nil's array
 * stride), where a texture alone is rounded to a page as well.
 */
#define V9X_GA102_D3D_CUBE_FACES     6ul

int v9x_ga102_d3d_cube(v9x_u32 side, v9x_u32 levels, v9x_u32 bytes,
                       v9x_u32 edge, v9x_u32 *offsets, v9x_u32 *blocks,
                       v9x_u32 *step);

/*
 * A tiled volume's chain, depth slices of width by height texels. A block is
 * one tile whichever way, so a level's slices are tiled surfaces of their own
 * (block 0), slices[level] bytes apart: how nvk lays out a volume it also
 * draws into slice by slice (nil_tiling.rs, 2D_VIEW). 0 for one the sampler
 * cannot have.
 */
int v9x_ga102_d3d_volume(v9x_u32 width, v9x_u32 height, v9x_u32 depth,
                         v9x_u32 levels, v9x_u32 bytes, v9x_u32 *offsets,
                         v9x_u32 *slices, v9x_u32 *total);

/* ---- The texture and sampler tables, V9X_GA102_TABLE_WORDS each. ---- */

#define V9X_GA102_D3D_TEX_NONE       0ul
#define V9X_GA102_D3D_TEX_A8R8G8B8   1ul
#define V9X_GA102_D3D_TEX_X8R8G8B8   2ul
#define V9X_GA102_D3D_TEX_R5G6B5     3ul
#define V9X_GA102_D3D_TEX_A1R5G5B5   4ul
#define V9X_GA102_D3D_TEX_A4R4G4B4   5ul
#define V9X_GA102_D3D_TEX_DXT1       6ul
#define V9X_GA102_D3D_TEX_DXT3       7ul
#define V9X_GA102_D3D_TEX_DXT5       8ul
/* Signed, U in the low byte: for pixel shaders alone. */
#define V9X_GA102_D3D_TEX_Q8W8V8U8   9ul
#define V9X_GA102_D3D_TEX_V8U8       10ul
#define V9X_GA102_D3D_TEX_L16        11ul
/* Direct3D 9's floats in D3DFORMAT's order: R16F, G16R16F,
 * A16B16G16R16F, R32F, G32R32F, A32B32G32R32F. A channel a format has
 * not reads one. */
#define V9X_GA102_D3D_TEX_R16F       12ul
#define V9X_GA102_D3D_TEX_A16B16G16R16F 14ul
#define V9X_GA102_D3D_TEX_A32B32G32R32F 17ul
/* Luminance, alpha, and both, the luminance in the low byte. */
#define V9X_GA102_D3D_TEX_L8         18ul
#define V9X_GA102_D3D_TEX_A8         19ul
#define V9X_GA102_D3D_TEX_A8L8       20ul
#define V9X_GA102_D3D_TEX_IS_FLOAT(format) \
    ((format) >= V9X_GA102_D3D_TEX_R16F && \
     (format) <= V9X_GA102_D3D_TEX_A32B32G32R32F)
#define V9X_GA102_D3D_TEX_IS_DXT(format) \
    ((format) >= V9X_GA102_D3D_TEX_DXT1 && (format) <= V9X_GA102_D3D_TEX_DXT5)

/* A texel's bytes; 0 for DXT, which has none, and for no format. */
v9x_u32 v9x_ga102_d3d_texel_bytes(v9x_u32 format);

struct v9x_ga102_d3d_texture {
    v9x_u32 format;
    v9x_u32 address;         /* a multiple of 32, tiled of 512 */
    v9x_u32 pitch;           /* linear only: a multiple of 32 */
    v9x_u32 width;
    v9x_u32 height;
    v9x_u32 tiled;
    v9x_u32 block;           /* level 0's */
    v9x_u32 levels;          /* tiled only */
    v9x_u32 cube;            /* six faces, v9x_ga102_d3d_cube's; tiled only */
    v9x_u32 depth;           /* a volume's slices, v9x_ga102_d3d_volume's, or
                              * 0; tiled only, block 0 */
    v9x_u32 srgb;            /* red, green and blue are sRGB, read as linear */
};

#define V9X_GA102_D3D_WRAP           0ul
#define V9X_GA102_D3D_MIRROR         1ul
#define V9X_GA102_D3D_CLAMP          2ul   /* to the edge texel */
#define V9X_GA102_D3D_BORDER         3ul
#define V9X_GA102_D3D_MIRROR_ONCE    5ul   /* then to the edge texel */

#define V9X_GA102_D3D_MIP_NONE       0ul
#define V9X_GA102_D3D_MIP_NEAREST    1ul
#define V9X_GA102_D3D_MIP_LINEAR     2ul

struct v9x_ga102_d3d_sampler {
    v9x_u32 wrap_u;
    v9x_u32 wrap_v;
    v9x_u32 mag_linear;
    v9x_u32 min_linear;
    v9x_u32 mip;
    v9x_u32 levels;
    v9x_u32 anisotropy;      /* the ratio; 0 or 1 for none */
    v9x_u32 lod_bias;        /* a float's bits */
    v9x_u32 border[4];       /* red, green, blue, alpha, floats' bits */
};

int v9x_ga102_d3d_header(v9x_u32 *header,
                         const struct v9x_ga102_d3d_texture *texture);
void v9x_ga102_d3d_sampler_words(v9x_u32 *words,
                                 const struct v9x_ga102_d3d_sampler *sampler);

/* ---- The programs. ---- */

#define V9X_GA102_D3D_COLOR_REPLACE  0ul   /* Ct */
#define V9X_GA102_D3D_COLOR_MODULATE 1ul   /* C Ct */
#define V9X_GA102_D3D_COLOR_DECAL    2ul   /* Ct At + C (1 - At) */
#define V9X_GA102_D3D_COLOR_ADD      3ul   /* C + Ct, at most 1 */
#define V9X_GA102_D3D_COLOR_MODULATE2X 4ul /* 2 C Ct, at most 1 */
#define V9X_GA102_D3D_COLOR_INPUT    5ul   /* C */
#define V9X_GA102_D3D_ALPHA_FRAGMENT 0ul   /* A */
#define V9X_GA102_D3D_ALPHA_REPLACE  1ul   /* At */
#define V9X_GA102_D3D_ALPHA_MODULATE 2ul   /* A At */

struct v9x_ga102_d3d_combine {
    v9x_u32 units;           /* 0, 1 or 2 */
    v9x_u32 color[2];
    v9x_u32 alpha[2];
    /* Unit 0's texel is discarded where it is the key's colour. */
    v9x_u32 key;
    v9x_u32 specular;
    v9x_u32 fog;
    /* Both colours a triangle's first corner's; not the fog factor. */
    v9x_u32 flat;
};

/* One number for each different program: equal combines, equal numbers. */
v9x_u32 v9x_ga102_d3d_combine_key(const struct v9x_ga102_d3d_combine *c);

#define V9X_GA102_D3D_PROGRAM_BYTES  2048ul
#define V9X_GA102_D3D_PROGRAM_WORDS  (V9X_GA102_D3D_PROGRAM_BYTES / 4ul)

/*
 * The vertex program: a screen position with 1/w (r3d.h's vertex) to clip
 * space by the four floats of its constant buffer 0, the two colours, and
 * one or two coordinate pairs.
 */
v9x_status v9x_ga102_d3d_vertex_program(v9x_u32 *words, v9x_u32 max,
                                        v9x_u32 two_units,
                                        struct v9x_ga102_program *program);
/* The same for a pixel shader's draw: a vertex of vectors vectors, the
 * position and then those passed on as varyings from 0, the colours floats
 * too. V9X_GA102_D3D_WIDE_VECTORS for ga102_ps11.h's, WIDE9 for
 * ga102_ps20.h's. */
v9x_status v9x_ga102_d3d_vertex_program_wide(
    v9x_u32 *words, v9x_u32 max, v9x_u32 vectors,
    struct v9x_ga102_program *program);
v9x_status v9x_ga102_d3d_pixel_program(v9x_u32 *words, v9x_u32 max,
                                       const struct v9x_ga102_d3d_combine *c,
                                       struct v9x_ga102_program *program);

/*
 * Where programs are kept: one after another in limit bytes, never moved,
 * until one finds no room and the owner, once the chip is done with them,
 * starts over. take: 0 when there is no room.
 */
struct v9x_ga102_d3d_store {
    v9x_u32 limit;
    v9x_u32 at;
};

void v9x_ga102_d3d_store_reset(struct v9x_ga102_d3d_store *store,
                               v9x_u32 limit);
int v9x_ga102_d3d_store_take(struct v9x_ga102_d3d_store *store,
                             v9x_u32 words, v9x_u32 *offset);

/* The constants, in words. Vertex: x, y scale then x, y offset. */
#define V9X_GA102_D3D_VC_SCALE       0ul
#define V9X_GA102_D3D_VC_OFFSET      2ul
#define V9X_GA102_D3D_VC_WORDS       4ul
/* Pixel: the two texture handles, then fog red, green and blue, then the
 * key's red, green, blue and tolerance. */
#define V9X_GA102_D3D_PC_HANDLE      0ul
#define V9X_GA102_D3D_PC_FOG         4ul
#define V9X_GA102_D3D_PC_KEY         8ul
#define V9X_GA102_D3D_PC_WORDS       12ul

/* The vertex constants for a width by height target, offset added to every
 * x and y first. */
void v9x_ga102_d3d_vertex_constants(v9x_u32 *words, v9x_u32 width,
                                    v9x_u32 height, float offset);

/* ---- The draw. ---- */

/* Blend factors by OpenGL's numbers, which the class takes. */
#define V9X_GA102_D3D_BLEND_ZERO           0x4000ul
#define V9X_GA102_D3D_BLEND_ONE            0x4001ul
#define V9X_GA102_D3D_BLEND_SRC_COLOR      0x4300ul
#define V9X_GA102_D3D_BLEND_INV_SRC_COLOR  0x4301ul
#define V9X_GA102_D3D_BLEND_SRC_ALPHA      0x4302ul
#define V9X_GA102_D3D_BLEND_INV_SRC_ALPHA  0x4303ul
#define V9X_GA102_D3D_BLEND_DST_ALPHA      0x4304ul
#define V9X_GA102_D3D_BLEND_INV_DST_ALPHA  0x4305ul
#define V9X_GA102_D3D_BLEND_DST_COLOR      0x4306ul
#define V9X_GA102_D3D_BLEND_INV_DST_COLOR  0x4307ul
#define V9X_GA102_D3D_BLEND_SRC_ALPHA_SAT  0x4308ul
#define V9X_GA102_D3D_BLEND_CONSTANT       0xc001ul
#define V9X_GA102_D3D_BLEND_INV_CONSTANT   0xc002ul

/* And its equations; MIN and MAX leave the factors out. */
#define V9X_GA102_D3D_BLEND_OP_ADD         0x8006ul
#define V9X_GA102_D3D_BLEND_OP_MIN         0x8007ul
#define V9X_GA102_D3D_BLEND_OP_MAX         0x8008ul
#define V9X_GA102_D3D_BLEND_OP_SUBTRACT    0x800aul
#define V9X_GA102_D3D_BLEND_OP_REVSUBTRACT 0x800bul

/* The colour mask's channels, a nibble each. */
#define V9X_GA102_D3D_MASK_RED       0x0001ul
#define V9X_GA102_D3D_MASK_GREEN     0x0010ul
#define V9X_GA102_D3D_MASK_BLUE      0x0100ul
#define V9X_GA102_D3D_MASK_ALPHA     0x1000ul
#define V9X_GA102_D3D_MASK_RGB       0x0111ul

/* What one side's triangles do with the stencil: compares and operations
 * are Direct3D's numbers, which the class takes as they are. */
struct v9x_ga102_d3d_stencil_side {
    v9x_u32 fail;
    v9x_u32 zfail;
    v9x_u32 pass;
    v9x_u32 func;
};

/* The front is every triangle, or with two_sided the clockwise ones; the
 * back then is the counter-clockwise ones. The bytes serve both. */
struct v9x_ga102_d3d_stencil {
    v9x_u32 enable;
    v9x_u32 two_sided;
    struct v9x_ga102_d3d_stencil_side front;
    struct v9x_ga102_d3d_stencil_side back;
    v9x_u32 ref;
    v9x_u32 mask;
    v9x_u32 write_mask;
};

/* Compares are Direct3D's numbers, NEVER 1 to ALWAYS 8, as the class takes
 * them. */
struct v9x_ga102_d3d_state {
    struct v9x_ga102_d3d_surface target;
    /* V9X_GA102_D3D_TEX_R5G6B5, _A8R8G8B8 or a float one. */
    v9x_u32 target_format;
    v9x_u32 target_srgb;     /* linear colours stored as sRGB; A8R8G8B8's */
    v9x_u32 has_zeta;
    struct v9x_ga102_d3d_surface zeta;
    v9x_u32 zeta_bytes;      /* 2 for Z16, 4 for S8Z24 */
    v9x_u32 depth_func;      /* V9X_GA102_DEPTH_OFF for no depth test */
    v9x_u32 depth_write;
    /* Added to a triangle's depth when depth_offset: its largest slope times
     * the second, and the first in steps of the buffer's. Floats' bits. */
    v9x_u32 depth_offset;
    v9x_u32 depth_units;
    v9x_u32 depth_slope;
    struct v9x_ga102_d3d_stencil stencil;   /* S8Z24's only */
    v9x_u32 blend;
    v9x_u32 blend_op;        /* V9X_GA102_D3D_BLEND_OP_* */
    v9x_u32 blend_src;
    v9x_u32 blend_dst;
    v9x_u32 blend_color[4];  /* BLEND_CONSTANT: r, g, b, a, floats' bits */
    v9x_u32 alpha_test;
    v9x_u32 alpha_func;
    v9x_u32 alpha_ref;       /* a float's bits */
    v9x_u32 color_mask;
    struct v9x_ga102_rect scissor;
    struct v9x_ga102_d3d_combine combine;
    v9x_u32 fog[3];          /* red, green, blue, floats' bits */
    v9x_u32 key[4];          /* red, green, blue, tolerance */
};

/* Where a draw's parts lie, as the channel sees them: the constants on 256
 * bytes, the tables on 32, one entry a unit. */
struct v9x_ga102_d3d_parts {
    v9x_u32 vertex_program;
    v9x_u32 pixel_program;
    v9x_u32 vertex_constants;
    v9x_u32 pixel_constants;
    v9x_u32 headers;
    v9x_u32 samplers;
    v9x_u32 vertices;        /* V9X_GA102_VERTEX_BYTES each */
    v9x_u32 coordinates;     /* unit 1's, 8 bytes each */
    v9x_u32 count;           /* a multiple of 3 */
    /* A pixel shader's draw: the vertices are wide vectors of four floats
     * each (0 for a fixed-function draw), with tables entries (0 for none)
     * and constant_bytes of pixel constants in place of what the combine
     * says. */
    v9x_u32 wide;
    v9x_u32 tables;
    v9x_u32 constant_bytes;
};

/* r3d.h's wide vertex: seven vectors of four floats. */
#define V9X_GA102_D3D_WIDE_VECTORS   7ul
#define V9X_GA102_D3D_WIDE_BYTES     (V9X_GA102_D3D_WIDE_VECTORS * 16ul)
/* And DirectX 9's twelve, the most there are. */
#define V9X_GA102_D3D_WIDE9_VECTORS  12ul
#define V9X_GA102_D3D_WIDE9_BYTES    (V9X_GA102_D3D_WIDE9_VECTORS * 16ul)

/* The most words the three below write. */
#define V9X_GA102_D3D_DRAW_WORDS     256ul

/*
 * A draw whose vertices the chip fetches as the application left them and
 * transforms under a vertex shader (ga102_vs.h): slice 8 of docs\plans\
 * nvidia-ga102-dx8-dx9.md. Attribute n is the program's v_n.
 */
#define V9X_GA102_D3D_FETCHES        16ul

/* An attribute's word: a D3DDECLTYPE, 0 to 16, at offset in stream's vertex.
 * 0 for one the chip cannot fetch. */
int v9x_ga102_d3d_attribute(v9x_u32 type, v9x_u32 stream, v9x_u32 offset,
                            v9x_u32 *word);
/* No element: (0, 0, 0, 1). */
#define V9X_GA102_D3D_ATTRIBUTE_NONE 0x38200040ul
/* UDEC3 and DEC3N: the top two bits are no w, which is 1. */
#define V9X_GA102_D3D_TYPE_HAS_ONE(type) \
    ((type) == 13ul || (type) == 14ul)

/* The class's topologies. */
#define V9X_GA102_D3D_TOPOLOGY_LINES      1ul
#define V9X_GA102_D3D_TOPOLOGY_LINE_STRIP 3ul
#define V9X_GA102_D3D_TOPOLOGY_LIST       4ul
#define V9X_GA102_D3D_TOPOLOGY_STRIP      5ul
#define V9X_GA102_D3D_TOPOLOGY_FAN        6ul

/* Direct3D's numbers; any other culls nothing. */
#define V9X_GA102_D3D_CULL_CW        2ul
#define V9X_GA102_D3D_CULL_CCW       3ul

struct v9x_ga102_d3d_fetch {
    v9x_u32 attribute[V9X_GA102_D3D_FETCHES];
    v9x_u32 streams;         /* bit s: stream s is fetched from */
    struct {
        v9x_u32 address;     /* of its first vertex, a multiple of 4 */
        v9x_u32 stride;      /* 4095 at most; 0 is one vertex for all */
        v9x_u32 bytes;
    } stream[V9X_GA102_D3D_FETCHES];
    v9x_u32 constant_bytes;  /* the vertex program's */
    v9x_u32 topology;
    v9x_u32 index_address;   /* 16-bit ones, 0 for none */
    v9x_u32 count;           /* of indices, or of vertices without */
    v9x_u32 viewport[6];     /* scales x, y, z, then offsets, floats' bits */
    struct v9x_ga102_rect rect;     /* the viewport's, in the target */
    v9x_u32 z_min;           /* its depths, floats' bits, the less first */
    v9x_u32 z_max;
    v9x_u32 z_clip;          /* what lies past them is cut, not held */
    v9x_u32 cull;            /* V9X_GA102_D3D_CULL_* */
    /* How many clip distances the vertex program gives, each cutting. */
    v9x_u32 planes;
};

/* The most words it writes. */
#define V9X_GA102_D3D_VERTEX_DRAW_WORDS 512ul

/* parts' vertices, coordinates, count and wide are not read. A triangle's
 * flat varyings are its first corner's. */
v9x_status v9x_ga102_d3d_push_draw_fetched(
    struct v9x_ga102_push *push, const struct v9x_ga102_d3d_state *state,
    const struct v9x_ga102_d3d_parts *parts,
    const struct v9x_ga102_d3d_fetch *fetch,
    const struct v9x_ga102_program *vertex,
    const struct v9x_ga102_program *pixel);

/* Everything a draw needs beyond v9x_ga102_push_3d_setup. */
v9x_status v9x_ga102_d3d_push_draw(struct v9x_ga102_push *push,
                                   const struct v9x_ga102_d3d_state *state,
                                   const struct v9x_ga102_d3d_parts *parts,
                                   const struct v9x_ga102_program *vertex,
                                   const struct v9x_ga102_program *pixel);
/* Sets parts of a rectangle of a tiled Z buffer, of bytes 2 (Z16) or 4
 * (S8Z24) a pixel: the depth to z, a float's bits, and the stencil, which
 * only the second has. The part not named is kept. */
#define V9X_GA102_D3D_CLEAR_DEPTH    1ul
#define V9X_GA102_D3D_CLEAR_STENCIL  2ul
v9x_status v9x_ga102_d3d_push_clear_zeta(
    struct v9x_ga102_push *push, const struct v9x_ga102_d3d_surface *zeta,
    v9x_u32 bytes, const struct v9x_ga102_rect *rect, v9x_u32 parts,
    v9x_u32 z, v9x_u32 stencil);
/* Sets every channel of a rectangle of a tiled target, of a state's
 * target_format, to rgba, floats' bits. */
v9x_status v9x_ga102_d3d_push_clear_colour(
    struct v9x_ga102_push *push, const struct v9x_ga102_d3d_surface *target,
    v9x_u32 format, const struct v9x_ga102_rect *rect, const v9x_u32 *rgba);
/* Copies the top left width by height, once everything before is drawn.
 * Pixels of bytes 2 or 4 become ones of dest_bytes, the same or wider: 2 to
 * 4 is 5:6:5 to 8:8:8:8. Pixels of 8 or 16 are copied as they are. Either
 * side may be tiled. */
v9x_status v9x_ga102_d3d_push_copy(struct v9x_ga102_push *push,
                                   const struct v9x_ga102_d3d_surface *source,
                                   const struct v9x_ga102_d3d_surface *dest,
                                   v9x_u32 bytes, v9x_u32 dest_bytes,
                                   v9x_u32 width, v9x_u32 height);
/*
 * Which of count slots a target that takes need of them in a row should
 * have: the first of the row whose latest use is longest ago, free ones
 * before all. spans[i] is how many slots the owner of slot i covers from
 * there, 0 for a free one or one covered by another; stamps[i] when it was
 * last used. Every owner the row touches has to go. count when none fits.
 */
v9x_u32 v9x_ga102_d3d_slots_pick(const v9x_u32 *stamps,
                                 const v9x_u32 *spans, v9x_u32 count,
                                 v9x_u32 need);
/* Holds the 3D class until everything before is done. */
void v9x_ga102_d3d_push_wait(struct v9x_ga102_push *push);

/* ---- The memory a draw's words, tables and vertices are written to. ---- */

/*
 * A ring of segments, filled in order. A submission takes one piece and is
 * then noted; a segment is written again only when the last submission that
 * used it is done. Submissions are numbered from first + 1 and the card
 * writes each one's number when it is done, so completed is the last number
 * it wrote. The caller submits no more than the channel's ring holds.
 */
#define V9X_GA102_STREAM_SEGMENTS    8ul
#define V9X_GA102_STREAM_SEGMENT     0x00040000ul
#define V9X_GA102_STREAM_BYTES       (V9X_GA102_STREAM_SEGMENTS * \
                                      V9X_GA102_STREAM_SEGMENT)
/* Constants want this much (V9X_GA102_CONSTANT_ALIGN). */
#define V9X_GA102_STREAM_ALIGN       256ul
/* Entries in flight, less than V9X_GA102_GPFIFO_ENTRIES. */
#define V9X_GA102_STREAM_QUEUE       500ul

struct v9x_ga102_stream {
    v9x_u32 submitted;       /* the last number given out */
    v9x_u32 segment;
    v9x_u32 at;              /* what is taken of it */
    v9x_u32 fence[V9X_GA102_STREAM_SEGMENTS];
};

/* Nothing is in flight, and first was the last number. */
void v9x_ga102_stream_reset(struct v9x_ga102_stream *stream, v9x_u32 first);

#define V9X_GA102_STREAM_OK          0ul
#define V9X_GA102_STREAM_WAIT        1ul   /* for *number, then again */
#define V9X_GA102_STREAM_TOO_BIG     2ul
v9x_u32 v9x_ga102_stream_take(struct v9x_ga102_stream *stream, v9x_u32 bytes,
                              v9x_u32 completed, v9x_u32 *offset,
                              v9x_u32 *number);
/* The piece just taken is being submitted: its number. */
v9x_u32 v9x_ga102_stream_note(struct v9x_ga102_stream *stream);
/* Whether submission number is done; the numbers may wrap. */
int v9x_ga102_stream_done(v9x_u32 number, v9x_u32 completed);

#endif
