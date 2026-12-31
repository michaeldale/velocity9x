/*
 * GF108 method words for the 2D class, 902Dh; see
 * include\velocity9x\gf108_gr.h. Pure policy, no I/O.
 *
 * The methods are the GeForce 210's 502Dh (gt218\nv50_2d.c), without its
 * context objects, under Fermi's method header; the names are cl902d.h's.
 */
#include "velocity9x/gf108_gr.h"

#define V9X_GF108_2D_HEAD(method, count) \
    (0x20000000ul | ((v9x_u32)(count) << 16) | (V9X_GF108_SUBC_2D << 13) | \
     ((v9x_u32)(method) >> 2))

#define V9X_GF108_2D_SET_OBJECT      0x0000ul
#define V9X_GF108_2D_DST_FORMAT      0x0200ul
#define V9X_GF108_2D_SRC_FORMAT      0x0230ul
#define V9X_GF108_2D_TEXTURE_FLUSH   0x0240ul
#define V9X_GF108_2D_SRC_PITCH       0x0244ul
#define V9X_GF108_2D_CLUSTERS        0x0260ul
#define V9X_GF108_2D_RENDER_ENABLE   0x026cul
#define V9X_GF108_2D_CLIP_ENABLE     0x0290ul
#define V9X_GF108_2D_KEY_ENABLE      0x029cul
#define V9X_GF108_2D_OPERATION       0x02acul
#define V9X_GF108_2D_WAIT_FOR_IDLE   0x0110ul
#define V9X_GF108_2D_PRIM_MODE       0x0580ul
#define V9X_GF108_2D_PRIM_POINT      0x0600ul
#define V9X_GF108_2D_SAFE_OVERLAP    0x0888ul
#define V9X_GF108_2D_SAMPLE_MODE     0x088cul
#define V9X_GF108_2D_COPY_DST_X0     0x08b0ul

#define V9X_GF108_2D_SRCCOPY         3ul
#define V9X_GF108_2D_PITCH_LAYOUT    1ul
#define V9X_GF108_2D_RECTANGLES      4ul
/* Where v9x_gf108_push_2d_copy puts the source's pitch. */
#define V9X_GF108_2D_COPY_PITCH_AT   8u

/* Host semaphore (cl906f.h): one 32-bit word released. Bit 20, clear here,
 * would skip the wait for idle. */
#define V9X_GF108_HOST_SEMAPHORE     0x0010ul
#define V9X_GF108_HOST_IDLE_RELEASE  0x01000002ul

/* Y8, R5G6B5, A8R8G8B8. Not X8R8G8B8, E6h: on M-WR8B90 that writes the top
 * byte as 0, where DirectDraw expects all 32 bits. */
static v9x_u32 v9x_gf108_2d_format(v9x_u32 bytes_per_pixel)
{
    if (bytes_per_pixel == 1ul) {
        return 0xf3ul;
    }
    if (bytes_per_pixel == 2ul) {
        return 0xe8ul;
    }
    if (bytes_per_pixel == 4ul) {
        return 0xcful;
    }
    return 0ul;
}

static v9x_u16 v9x_gf108_2d_inside(const struct v9x_gf108_surface *surface,
                                   v9x_u32 address_align,
                                   v9x_u32 pitch_align,
                                   v9x_u32 x, v9x_u32 y, v9x_u32 width,
                                   v9x_u32 height)
{
    if (v9x_gf108_2d_format(surface->bytes_per_pixel) == 0ul ||
        (surface->address & (address_align - 1ul)) != 0ul ||
        (surface->pitch & (pitch_align - 1ul)) != 0ul ||
        surface->width > surface->pitch / surface->bytes_per_pixel) {
        return V9X_FALSE;
    }
    if (width == 0ul || height == 0ul || x >= surface->width ||
        y >= surface->height || width > surface->width - x ||
        height > surface->height - y) {
        return V9X_FALSE;
    }
    return V9X_TRUE;
}

v9x_u32 v9x_gf108_push_2d_setup(v9x_u32 *push)
{
    /* Mesa's nvc0_screen_create, less what only its uploads use. */
    static const v9x_u32 state[][2] = {
        { V9X_GF108_2D_SET_OBJECT, V9X_GF108_2D_OBJECT },
        { V9X_GF108_2D_CLUSTERS, 0ul },
        { V9X_GF108_2D_OPERATION, V9X_GF108_2D_SRCCOPY },
        { V9X_GF108_2D_CLIP_ENABLE, 0ul },
        { V9X_GF108_2D_KEY_ENABLE, 0ul },
        { V9X_GF108_2D_SAFE_OVERLAP, 1ul },
        { V9X_GF108_2D_RENDER_ENABLE, 1ul }
    };
    v9x_u32 at = 0ul;
    v9x_u16 index;

    for (index = 0u; index < sizeof(state) / sizeof(state[0]); ++index) {
        push[at++] = V9X_GF108_2D_HEAD(state[index][0], 1u);
        push[at++] = state[index][1];
    }
    return at;
}

/* Format, layout, block size, depth, layer, pitch, width, height, address. */
static v9x_u32 v9x_gf108_push_2d_dest(v9x_u32 *push,
                                      const struct v9x_gf108_surface *dest)
{
    push[0] = V9X_GF108_2D_HEAD(V9X_GF108_2D_DST_FORMAT, 10u);
    push[1] = v9x_gf108_2d_format(dest->bytes_per_pixel);
    push[2] = V9X_GF108_2D_PITCH_LAYOUT;
    push[3] = 0ul;
    push[4] = 1ul;
    push[5] = 0ul;
    push[6] = dest->pitch;
    push[7] = dest->width;
    push[8] = dest->height;
    push[9] = 0ul;
    push[10] = dest->address;
    return 11ul;
}

v9x_u32 v9x_gf108_push_2d_fill(v9x_u32 *push,
                               const struct v9x_gf108_surface *dest,
                               const struct v9x_gf108_area *area,
                               v9x_u32 colour)
{
    v9x_u32 at;

    if (v9x_gf108_2d_inside(dest, V9X_GF108_2D_DEST_ALIGN,
                            V9X_GF108_2D_DEST_ALIGN, area->x, area->y,
                            area->width, area->height) == V9X_FALSE) {
        return 0ul;
    }
    at = v9x_gf108_push_2d_dest(push, dest);
    push[at++] = V9X_GF108_2D_HEAD(V9X_GF108_2D_PRIM_MODE, 3u);
    push[at++] = V9X_GF108_2D_RECTANGLES;
    push[at++] = v9x_gf108_2d_format(dest->bytes_per_pixel);
    push[at++] = colour;
    /* Two corners, the second just outside; the last word draws. */
    push[at++] = V9X_GF108_2D_HEAD(V9X_GF108_2D_PRIM_POINT, 4u);
    push[at++] = area->x;
    push[at++] = area->y;
    push[at++] = area->x + area->width;
    push[at++] = area->y + area->height;
    return at;
}

v9x_u32 v9x_gf108_push_2d_copy(v9x_u32 *push,
                               const struct v9x_gf108_surface *source,
                               v9x_u32 source_x, v9x_u32 source_y,
                               const struct v9x_gf108_surface *dest,
                               const struct v9x_gf108_area *area)
{
    v9x_u32 at = 0ul;

    if (source->bytes_per_pixel != dest->bytes_per_pixel ||
        v9x_gf108_2d_inside(source, V9X_GF108_2D_SOURCE_ALIGN,
                            V9X_GF108_2D_SOURCE_PITCH, source_x,
                            source_y, area->width, area->height) ==
            V9X_FALSE ||
        v9x_gf108_2d_inside(dest, V9X_GF108_2D_DEST_ALIGN,
                            V9X_GF108_2D_DEST_ALIGN, area->x, area->y,
                            area->width, area->height) == V9X_FALSE) {
        return 0ul;
    }
    /* The source is read as a texture: earlier drawing has to be in memory,
     * and nothing older in that cache. */
    push[at++] = V9X_GF108_2D_HEAD(V9X_GF108_2D_WAIT_FOR_IDLE, 1u);
    push[at++] = 0ul;
    push[at++] = V9X_GF108_2D_HEAD(V9X_GF108_2D_TEXTURE_FLUSH, 1u);
    push[at++] = 0ul;
    push[at++] = V9X_GF108_2D_HEAD(V9X_GF108_2D_SRC_FORMAT, 2u);
    push[at++] = v9x_gf108_2d_format(source->bytes_per_pixel);
    push[at++] = V9X_GF108_2D_PITCH_LAYOUT;
    push[at++] = V9X_GF108_2D_HEAD(V9X_GF108_2D_SRC_PITCH, 5u);
    push[at++] = source->pitch;
    push[at++] = source->width;
    push[at++] = source->height;
    push[at++] = 0ul;
    push[at++] = source->address;
    at += v9x_gf108_push_2d_dest(push + at, dest);
    /* From pixel centres, unfiltered. */
    push[at++] = V9X_GF108_2D_HEAD(V9X_GF108_2D_SAMPLE_MODE, 1u);
    push[at++] = 0ul;
    /* The destination; one source pixel a step each way, fraction and
     * whole; the source, likewise. The last word draws. */
    push[at++] = V9X_GF108_2D_HEAD(V9X_GF108_2D_COPY_DST_X0, 12u);
    push[at++] = area->x;
    push[at++] = area->y;
    push[at++] = area->width;
    push[at++] = area->height;
    push[at++] = 0ul;
    push[at++] = 1ul;
    push[at++] = 0ul;
    push[at++] = 1ul;
    push[at++] = 0ul;
    push[at++] = source_x;
    push[at++] = 0ul;
    push[at++] = source_y;
    return at;
}

void v9x_gf108_2d_widen(struct v9x_gf108_blt *blt, v9x_u16 copy)
{
    v9x_u32 bits = blt->dest | blt->dest_pitch |
                   (blt->width * blt->bytes_per_pixel);

    if (copy != V9X_FALSE) {
        bits |= blt->source | blt->source_pitch;
    }
    if (blt->bytes_per_pixel == 1ul && (bits & 1ul) == 0ul) {
        blt->colour = (blt->colour & 0xfful) | ((blt->colour & 0xfful) << 8);
        blt->bytes_per_pixel = 2ul;
        blt->width >>= 1;
    }
    if (blt->bytes_per_pixel == 2ul && (bits & 3ul) == 0ul) {
        blt->colour = (blt->colour & 0xfffful) | (blt->colour << 16);
        blt->bytes_per_pixel = 4ul;
        blt->width >>= 1;
    }
}

v9x_u32 v9x_gf108_2d_passes(const struct v9x_gf108_blt *blt, v9x_u16 copy)
{
    v9x_u32 size = blt->bytes_per_pixel;
    v9x_u32 mask = V9X_GF108_2D_DEST_ALIGN - 1ul;
    v9x_u32 passes;
    v9x_u32 before;
    v9x_u32 line;

    if (v9x_gf108_2d_format(size) == 0ul || blt->width == 0ul ||
        blt->height == 0ul || blt->width > blt->dest_pitch / size ||
        ((blt->dest | blt->dest_pitch) & (size - 1ul)) != 0ul) {
        return 0ul;
    }
    if (copy != V9X_FALSE &&
        (blt->width > blt->source_pitch / size ||
         ((blt->source | blt->source_pitch) & (size - 1ul)) != 0ul)) {
        return 0ul;
    }
    line = blt->width * size;
    for (passes = 1ul; passes <= V9X_GF108_2D_PASSES_MAX; passes <<= 1) {
        if (((blt->dest_pitch * passes) & mask) != 0ul ||
            (copy != V9X_FALSE &&
             ((blt->source_pitch * passes) &
              (V9X_GF108_2D_SOURCE_PITCH - 1ul)) != 0ul)) {
            continue;
        }
        /* From the boundary before it to its end, a line written has to fit
         * the pitch. With one pass every line starts as far past a boundary
         * as the first; with more it may be anything up to 127 bytes. */
        before = passes == 1ul ? blt->dest & mask : mask;
        if (before + line <= blt->dest_pitch * passes) {
            return passes < blt->height ? passes : blt->height;
        }
    }
    return 0ul;
}

/* The surface a pass sees: every passes-th line from the pass's first. A
 * height below the full number of passes leaves one line a pass, whose pitch
 * only has to be one the class takes. */
static void v9x_gf108_2d_pass_surface(v9x_u32 address, v9x_u32 pitch,
                                      v9x_u32 align, v9x_u32 pass,
                                      v9x_u32 lines, v9x_u32 passes,
                                      const struct v9x_gf108_blt *blt,
                                      struct v9x_gf108_surface *surface,
                                      v9x_u32 *x)
{
    address += pass * pitch;
    *x = (address & (align - 1ul)) / blt->bytes_per_pixel;
    surface->address = address & ~(align - 1ul);
    surface->pitch = lines == 1ul ?
        ((*x + blt->width) * blt->bytes_per_pixel +
         V9X_GF108_2D_DEST_ALIGN - 1ul) & ~(V9X_GF108_2D_DEST_ALIGN - 1ul) :
        pitch * passes;
    surface->width = *x + blt->width;
    surface->height = lines;
    surface->bytes_per_pixel = blt->bytes_per_pixel;
}

v9x_u32 v9x_gf108_push_2d_pass(v9x_u32 *push, const struct v9x_gf108_blt *blt,
                               v9x_u16 copy, v9x_u32 passes, v9x_u32 pass)
{
    struct v9x_gf108_surface source;
    struct v9x_gf108_surface dest;
    struct v9x_gf108_area area;
    v9x_u32 lines;
    v9x_u32 x;

    if (passes == 0ul || pass >= passes || pass >= blt->height) {
        return 0ul;
    }
    lines = (blt->height - pass + passes - 1ul) / passes;
    v9x_gf108_2d_pass_surface(blt->dest, blt->dest_pitch,
                              V9X_GF108_2D_DEST_ALIGN, pass, lines, passes,
                              blt, &dest, &area.x);
    area.y = 0ul;
    area.width = blt->width;
    area.height = lines;
    if (copy == V9X_FALSE) {
        return v9x_gf108_push_2d_fill(push, &dest, &area, blt->colour);
    }
    v9x_gf108_2d_pass_surface(blt->source, blt->source_pitch,
                              V9X_GF108_2D_SOURCE_ALIGN, pass, lines, passes,
                              blt, &source, &x);
    /* Read, a line may run past its pitch, which the plain builder
     * refuses: it is told of room it does not use. */
    lines = source.pitch;
    if (source.width * source.bytes_per_pixel > lines) {
        source.pitch = (source.width * source.bytes_per_pixel +
                        V9X_GF108_2D_DEST_ALIGN - 1ul) &
                       ~(V9X_GF108_2D_DEST_ALIGN - 1ul);
    }
    x = v9x_gf108_push_2d_copy(push, &source, x, 0ul, &dest, &area);
    if (x != 0ul) {
        push[V9X_GF108_2D_COPY_PITCH_AT] = lines;
    }
    return x;
}

v9x_u32 v9x_gf108_push_idle_release(v9x_u32 *push, v9x_u32 address,
                                    v9x_u32 payload)
{
    push[0] = 0x20000000ul | (4ul << 16) | (V9X_GF108_HOST_SEMAPHORE >> 2);
    push[1] = 0ul;
    push[2] = address;
    push[3] = payload;
    push[4] = V9X_GF108_HOST_IDLE_RELEASE;
    return 5ul;
}
