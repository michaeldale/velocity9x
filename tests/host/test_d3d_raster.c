/*
 * Tests for the CPU rasterizer's arithmetic.
 *
 * Mode 2's work order splits deliberately: steps 3 to 5 proved the plumbing on
 * a guest with a stub that drew rectangles, and step 6 is the arithmetic,
 * which needs no guest at all. This file is the second half of that bargain.
 * If a triangle comes out wrong on a Trio64 after this passes, the fault is
 * upstream of the maths.
 *
 * What is checked here is mostly not "does it look right" - a rasterizer looks
 * right long before it is right. It is the properties that fail silently:
 *
 *   - that two triangles sharing an edge cover the pixels along it exactly
 *     once, neither twice nor not at all, which is the whole content of the
 *     coverage rule and is invisible until something blends or a crack appears
 *     in a mesh;
 *   - that nothing is written outside the target, on a card where the target
 *     is also the desktop;
 *   - that a flat-coloured triangle is exactly one colour, because the
 *     interpolator running when it has nothing to interpolate is how a solid
 *     surface acquires a gradient;
 *   - that the same triangle handed over in a different vertex order draws the
 *     same pixels.
 *
 * docs\plans\s3-trio64-voodoo2-hybrid-3d.md, mode 2, work-order step 6.
 */
#include <stdio.h>

/* Reached by relative path, as test_d3d_zfixed.c reaches its header: this one
 * is engine-side and deliberately not published under include\. */
#include "../../src/display32/d3d/d3d_raster.h"

static unsigned int raster_failures = 0u;

#define RCHECK(expression) do { \
    if (!(expression)) { \
        printf("FAIL %s:%u: %s\n", __FILE__, (unsigned int)__LINE__, #expression); \
        ++raster_failures; \
    } \
} while (0)

/*
 * A target with room either side of it.
 *
 * The pitch is wider than the width and the buffer is wider than the pitch, so
 * a span that runs one pixel long lands in a cell this file can name rather
 * than in whatever the allocator put next.
 */
#define RASTER_WIDTH   32u
#define RASTER_HEIGHT  24u
#define RASTER_STRIDE  40u   /* pixels per row, i.e. an 80-byte pitch */
#define RASTER_GUARD   16u   /* pixels of margin before and after */
#define RASTER_CELLS   (RASTER_GUARD * 2u + RASTER_STRIDE * RASTER_HEIGHT)

#define RASTER_BACKGROUND ((v9x_u16)0x1234u)

static v9x_u16 raster_cells[RASTER_CELLS];

/* Whole pixels as a 28.4 coordinate. */
#define PX(value) (((v9x_s32)(value)) << V9X_D3D_RASTER_SUBPIXEL_BITS)

static v9x_u16 raster_depth_cells[RASTER_CELLS];

static void raster_reset(V9X_D3D_RASTER_TARGET *target)
{
    unsigned int index;

    for (index = 0u; index < RASTER_CELLS; ++index) {
        raster_cells[index] = RASTER_BACKGROUND;
    }
    target->pixels = &raster_cells[RASTER_GUARD];
    target->pitch = RASTER_STRIDE * 2ul;
    target->width = RASTER_WIDTH;
    target->height = RASTER_HEIGHT;
    /* RGB565 unless a test says otherwise, which is what every draw here
     * meant before the target carried a format at all. */
    target->format = V9X_D3D_RASTER_PIXFMT_RGB565;
    /* The whole target and every channel, likewise. */
    target->clip_left = 0ul;
    target->clip_top = 0ul;
    target->clip_right = target->width;
    target->clip_bottom = target->height;
    target->write_red = 1ul;
    target->write_green = 1ul;
    target->write_blue = 1ul;
}

/*
 * A depth buffer laid out like the colour one, cleared to a chosen value.
 *
 * Its own guard margins matter as much as the colour buffer's: a depth write
 * that runs off the end of a row corrupts the next scanline's depths, which
 * shows up later as geometry disappearing rather than as a depth bug.
 */
static void raster_depth_reset(V9X_D3D_RASTER_DEPTH *depth,
                               v9x_u32 compare, v9x_u32 write, v9x_u16 clear)
{
    unsigned int index;

    for (index = 0u; index < RASTER_CELLS; ++index) {
        raster_depth_cells[index] = clear;
    }
    depth->pixels = &raster_depth_cells[RASTER_GUARD];
    depth->pitch = RASTER_STRIDE * 2ul;
    depth->compare = compare;
    depth->write = write;
}

static v9x_u16 raster_depth_at(unsigned int x, unsigned int y)
{
    return raster_depth_cells[RASTER_GUARD + y * RASTER_STRIDE + x];
}

static v9x_u16 raster_pixel(unsigned int x, unsigned int y)
{
    return raster_cells[RASTER_GUARD + y * RASTER_STRIDE + x];
}

/*
 * Nothing outside the declared extent was written: not the guard margins, not
 * the padding between the width and the pitch.
 */
/* The same check against a chosen background, for the tests that fill the
 * whole buffer rather than reset it. */
static void raster_check_untouched_margins_value(v9x_u16 background)
{
    unsigned int index;
    unsigned int row;
    unsigned int column;

    for (index = 0u; index < RASTER_GUARD; ++index) {
        RCHECK(raster_cells[index] == background);
        RCHECK(raster_cells[RASTER_CELLS - 1u - index] == background);
    }
    for (row = 0u; row < RASTER_HEIGHT; ++row) {
        for (column = RASTER_WIDTH; column < RASTER_STRIDE; ++column) {
            RCHECK(raster_pixel(column, row) == background);
        }
    }
}

static void raster_check_untouched_margins(void)
{
    unsigned int index;
    unsigned int row;
    unsigned int column;

    for (index = 0u; index < RASTER_GUARD; ++index) {
        RCHECK(raster_cells[index] == RASTER_BACKGROUND);
        RCHECK(raster_cells[RASTER_CELLS - 1u - index] == RASTER_BACKGROUND);
    }
    for (row = 0u; row < RASTER_HEIGHT; ++row) {
        for (column = RASTER_WIDTH; column < RASTER_STRIDE; ++column) {
            RCHECK(raster_pixel(column, row) == RASTER_BACKGROUND);
        }
    }
}

static void raster_vertex(V9X_D3D_RASTER_VERTEX *vertex,
                          v9x_s32 x, v9x_s32 y,
                          v9x_s32 red, v9x_s32 green, v9x_s32 blue)
{
    vertex->x = x;
    vertex->y = y;
    vertex->z = 0l;
    vertex->u = 0l;
    vertex->v = 0l;
    vertex->red = red;
    vertex->green = green;
    vertex->blue = blue;
    /* Opaque unless a test says otherwise, so every draw that predates
     * blending keeps meaning what it meant. */
    vertex->alpha = 255l;
    /* And affine, likewise. */
    vertex->q = V9X_D3D_RASTER_Q_ONE;
    /* And unfogged: read only when a draw carries a fog colour. */
    vertex->fog = 255l;
}

/* The depth tests want the same vertex with a depth on it. Kept separate so
 * the twenty-odd draws that predate depth stay readable. */
static void raster_vertex_z(V9X_D3D_RASTER_VERTEX *vertex,
                            v9x_s32 x, v9x_s32 y, v9x_s32 z,
                            v9x_s32 red, v9x_s32 green, v9x_s32 blue)
{
    raster_vertex(vertex, x, y, red, green, blue);
    vertex->z = z;
}

static void test_rgb565_packing(void)
{
    RCHECK(v9x_d3d_raster_rgb565(0l, 0l, 0l) == 0x0000u);
    RCHECK(v9x_d3d_raster_rgb565(255l, 255l, 255l) == 0xffffu);
    RCHECK(v9x_d3d_raster_rgb565(255l, 0l, 0l) == 0xf800u);
    RCHECK(v9x_d3d_raster_rgb565(0l, 255l, 0l) == 0x07e0u);
    RCHECK(v9x_d3d_raster_rgb565(0l, 0l, 255l) == 0x001fu);

    /* Saturating at both ends. The low end is the one that matters: the span
     * interpolator's last pixel can land a fraction of a level below the
     * endpoint colour, and a wrapped channel is a bright speck at the end of
     * every span rather than a dark one. */
    RCHECK(v9x_d3d_raster_rgb565(300l, 300l, 300l) == 0xffffu);
    RCHECK(v9x_d3d_raster_rgb565(-1l, -1l, -1l) == 0x0000u);
    RCHECK(v9x_d3d_raster_rgb565(-40000l, 0l, 0l) == 0x0000u);
}

static void test_target_validation(void)
{
    V9X_D3D_RASTER_TARGET target;

    raster_reset(&target);
    RCHECK(v9x_d3d_raster_target_valid(&target) != 0);
    RCHECK(v9x_d3d_raster_target_valid(0) == 0);

    target.pixels = 0;
    RCHECK(v9x_d3d_raster_target_valid(&target) == 0);

    raster_reset(&target);
    target.width = 0ul;
    RCHECK(v9x_d3d_raster_target_valid(&target) == 0);

    raster_reset(&target);
    target.height = 0ul;
    RCHECK(v9x_d3d_raster_target_valid(&target) == 0);

    /* The overflow bound. A wider target makes the interpolator's products
     * exceed a signed 32-bit integer, so it is refused rather than drawn
     * wrongly on large modes only. */
    raster_reset(&target);
    target.width = V9X_D3D_RASTER_DIMENSION_MAX;
    target.pitch = V9X_D3D_RASTER_DIMENSION_MAX * 2ul;
    RCHECK(v9x_d3d_raster_target_valid(&target) != 0);
    target.width = V9X_D3D_RASTER_DIMENSION_MAX + 1ul;
    RCHECK(v9x_d3d_raster_target_valid(&target) == 0);
    raster_reset(&target);
    target.height = V9X_D3D_RASTER_DIMENSION_MAX + 1ul;
    RCHECK(v9x_d3d_raster_target_valid(&target) == 0);

    /* A pitch narrower than the row is the one target defect that corrupts the
     * next scanline instead of faulting. */
    raster_reset(&target);
    target.pitch = RASTER_WIDTH * 2ul;
    RCHECK(v9x_d3d_raster_target_valid(&target) != 0);
    target.pitch = RASTER_WIDTH * 2ul - 1ul;
    RCHECK(v9x_d3d_raster_target_valid(&target) == 0);
}

static void test_refuses_coordinates_it_cannot_carry(void)
{
    V9X_D3D_RASTER_TARGET target;
    V9X_D3D_RASTER_VERTEX triangle[3];
    unsigned int index;

    raster_reset(&target);
    raster_vertex(&triangle[0], PX(2), PX(2), 255l, 255l, 255l);
    raster_vertex(&triangle[1], PX(20), PX(4), 255l, 255l, 255l);
    raster_vertex(&triangle[2], PX(4), PX(18), 255l, 255l, 255l);
    RCHECK(v9x_d3d_raster_triangle(&target, 0, 0, 0, 0, 0, triangle) != 0);
    RCHECK(v9x_d3d_raster_triangle(&target, 0, 0, 0, 0, 0, 0) == 0);

    /* The caller clips and clamps. A refusal here means it did not, and
     * drawing anyway would write outside a surface that is also the desktop. */
    for (index = 0u; index < 3u; ++index) {
        v9x_s32 saved;
        unsigned int cell;

        raster_reset(&target);
        saved = triangle[index].x;
        triangle[index].x = -1l;
        RCHECK(v9x_d3d_raster_triangle(&target, 0, 0, 0, 0, 0, triangle) == 0);
        triangle[index].x = V9X_D3D_RASTER_COORD_MAX + 1l;
        RCHECK(v9x_d3d_raster_triangle(&target, 0, 0, 0, 0, 0, triangle) == 0);
        triangle[index].x = saved;

        saved = triangle[index].y;
        triangle[index].y = -1l;
        RCHECK(v9x_d3d_raster_triangle(&target, 0, 0, 0, 0, 0, triangle) == 0);
        triangle[index].y = V9X_D3D_RASTER_COORD_MAX + 1l;
        RCHECK(v9x_d3d_raster_triangle(&target, 0, 0, 0, 0, 0, triangle) == 0);
        triangle[index].y = saved;

        /* A refusal draws nothing at all, rather than the part it liked. */
        raster_check_untouched_margins();
        for (cell = 0u; cell < RASTER_STRIDE * RASTER_HEIGHT; ++cell) {
            if (raster_cells[RASTER_GUARD + cell] != RASTER_BACKGROUND) {
                printf("FAIL %s:%u: refused triangle wrote cell %u\n",
                       __FILE__, (unsigned int)__LINE__, cell);
                ++raster_failures;
                break;
            }
        }
    }
}

/*
 * A flat-coloured triangle is exactly one colour, and it covers the pixels
 * whose centres are inside it.
 *
 * The right-angled triangle below has its legs on pixel boundaries, so the
 * expected set can be written down: rows 2 to 7 and, on each, the columns from
 * 2 up to the diagonal.
 */
static void test_flat_triangle_is_one_colour(void)
{
    V9X_D3D_RASTER_TARGET target;
    V9X_D3D_RASTER_VERTEX triangle[3];
    unsigned int row;
    unsigned int column;
    unsigned int painted = 0u;

    raster_reset(&target);
    raster_vertex(&triangle[0], PX(2), PX(2), 255l, 0l, 0l);
    raster_vertex(&triangle[1], PX(10), PX(2), 255l, 0l, 0l);
    raster_vertex(&triangle[2], PX(2), PX(8), 255l, 0l, 0l);
    RCHECK(v9x_d3d_raster_triangle(&target, 0, 0, 0, 0, 0, triangle) != 0);

    for (row = 0u; row < RASTER_HEIGHT; ++row) {
        for (column = 0u; column < RASTER_WIDTH; ++column) {
            v9x_u16 value = raster_pixel(column, row);

            if (value == RASTER_BACKGROUND) {
                continue;
            }
            ++painted;
            /* Not "close to" red. One colour in, one colour out: an
             * interpolator that runs with nothing to interpolate is how a flat
             * surface acquires a gradient, and in RGB565 a drift of one level
             * is a visible band. */
            RCHECK(value == 0xf800u);
            RCHECK(row >= 2u && row < 8u);
            RCHECK(column >= 2u);
        }
    }
    /* Half the 8 x 6 box, give or take the diagonal's own pixels. */
    RCHECK(painted > 16u && painted < 40u);
    raster_check_untouched_margins();
}

/*
 * Two triangles sharing an edge cover every pixel along it exactly once.
 *
 * This is the property the coverage rule exists for and the one nothing else
 * would catch. Drawn into separate targets and compared as sets, because
 * drawing both into one cannot tell "covered twice" from "covered once".
 */
static void test_shared_edge_is_covered_exactly_once(void)
{
    static v9x_u16 first[RASTER_HEIGHT][RASTER_WIDTH];
    V9X_D3D_RASTER_TARGET target;
    V9X_D3D_RASTER_VERTEX triangle[3];
    unsigned int row;
    unsigned int column;

    raster_reset(&target);
    raster_vertex(&triangle[0], PX(2), PX(2), 255l, 255l, 255l);
    raster_vertex(&triangle[1], PX(10), PX(2), 255l, 255l, 255l);
    raster_vertex(&triangle[2], PX(2), PX(8), 255l, 255l, 255l);
    RCHECK(v9x_d3d_raster_triangle(&target, 0, 0, 0, 0, 0, triangle) != 0);
    for (row = 0u; row < RASTER_HEIGHT; ++row) {
        for (column = 0u; column < RASTER_WIDTH; ++column) {
            first[row][column] = raster_pixel(column, row);
        }
    }

    raster_reset(&target);
    raster_vertex(&triangle[0], PX(10), PX(2), 255l, 255l, 255l);
    raster_vertex(&triangle[1], PX(10), PX(8), 255l, 255l, 255l);
    raster_vertex(&triangle[2], PX(2), PX(8), 255l, 255l, 255l);
    RCHECK(v9x_d3d_raster_triangle(&target, 0, 0, 0, 0, 0, triangle) != 0);

    for (row = 0u; row < RASTER_HEIGHT; ++row) {
        for (column = 0u; column < RASTER_WIDTH; ++column) {
            int in_first = first[row][column] != RASTER_BACKGROUND;
            int in_second = raster_pixel(column, row) != RASTER_BACKGROUND;
            int expected = (row >= 2u && row < 8u &&
                            column >= 2u && column < 10u);

            if ((in_first && in_second) || ((in_first || in_second) != expected)) {
                printf("FAIL %s:%u: pixel (%u,%u) first=%d second=%d "
                       "expected=%d\n",
                       __FILE__, (unsigned int)__LINE__, column, row,
                       in_first, in_second, expected);
                ++raster_failures;
            }
        }
    }
    raster_check_untouched_margins();
}

/*
 * A triangle larger than the target writes inside it and nowhere else.
 *
 * The coordinates stay inside the declared range - the caller's job - but the
 * geometry covers every pixel and overhangs each edge, so a scanline range or
 * span range that rounds outwards lands in the guard cells.
 */
static void test_full_target_triangle_stays_inside(void)
{
    V9X_D3D_RASTER_TARGET target;
    V9X_D3D_RASTER_VERTEX triangle[3];
    unsigned int row;
    unsigned int column;

    raster_reset(&target);
    raster_vertex(&triangle[0], PX(0), PX(0), 0l, 255l, 0l);
    raster_vertex(&triangle[1], PX(RASTER_WIDTH * 3u), PX(0), 0l, 255l, 0l);
    raster_vertex(&triangle[2], PX(0), PX(RASTER_HEIGHT * 3u), 0l, 255l, 0l);
    RCHECK(v9x_d3d_raster_triangle(&target, 0, 0, 0, 0, 0, triangle) != 0);

    for (row = 0u; row < RASTER_HEIGHT; ++row) {
        for (column = 0u; column < RASTER_WIDTH; ++column) {
            RCHECK(raster_pixel(column, row) == 0x07e0u);
        }
    }
    raster_check_untouched_margins();
}

/* A triangle with no area covers no pixel centre, and says so by succeeding
 * rather than by failing: nothing was refused, there was nothing to draw. */
static void test_degenerate_triangles_draw_nothing(void)
{
    V9X_D3D_RASTER_TARGET target;
    V9X_D3D_RASTER_VERTEX triangle[3];
    unsigned int row;
    unsigned int column;
    unsigned int shape;

    for (shape = 0u; shape < 3u; ++shape) {
        raster_reset(&target);
        if (shape == 0u) {
            /* One point. */
            raster_vertex(&triangle[0], PX(5), PX(5), 255l, 255l, 255l);
            raster_vertex(&triangle[1], PX(5), PX(5), 255l, 255l, 255l);
            raster_vertex(&triangle[2], PX(5), PX(5), 255l, 255l, 255l);
        } else if (shape == 1u) {
            /* Zero height: every pixel centre is above or below it. */
            raster_vertex(&triangle[0], PX(2), PX(5), 255l, 255l, 255l);
            raster_vertex(&triangle[1], PX(20), PX(5), 255l, 255l, 255l);
            raster_vertex(&triangle[2], PX(11), PX(5), 255l, 255l, 255l);
        } else {
            /* Zero width. */
            raster_vertex(&triangle[0], PX(7), PX(2), 255l, 255l, 255l);
            raster_vertex(&triangle[1], PX(7), PX(18), 255l, 255l, 255l);
            raster_vertex(&triangle[2], PX(7), PX(9), 255l, 255l, 255l);
        }
        RCHECK(v9x_d3d_raster_triangle(&target, 0, 0, 0, 0, 0, triangle) != 0);

        for (row = 0u; row < RASTER_HEIGHT; ++row) {
            for (column = 0u; column < RASTER_WIDTH; ++column) {
                RCHECK(raster_pixel(column, row) == RASTER_BACKGROUND);
            }
        }
    }
    raster_check_untouched_margins();
}

/*
 * The same triangle in every vertex order draws the same pixels.
 *
 * The y sort is what makes that true, and it is the part of the routine most
 * likely to be quietly asymmetric. The three y values are distinct on purpose:
 * with a tie the sort's result depends on input order by definition, and which
 * of two coincident vertices is called the middle one is not a property this
 * test should pin down.
 */
static void test_vertex_order_does_not_matter(void)
{
    static const unsigned int orders[6][3] = {
        { 0u, 1u, 2u }, { 0u, 2u, 1u }, { 1u, 0u, 2u },
        { 1u, 2u, 0u }, { 2u, 0u, 1u }, { 2u, 1u, 0u }
    };
    static v9x_u16 reference[RASTER_HEIGHT][RASTER_WIDTH];
    V9X_D3D_RASTER_TARGET target;
    V9X_D3D_RASTER_VERTEX source[3];
    V9X_D3D_RASTER_VERTEX permuted[3];
    unsigned int order;
    unsigned int row;
    unsigned int column;

    raster_vertex(&source[0], PX(3) + 5l, PX(2), 255l, 0l, 0l);
    raster_vertex(&source[1], PX(27), PX(9) + 11l, 0l, 255l, 0l);
    raster_vertex(&source[2], PX(6), PX(20), 0l, 0l, 255l);

    for (order = 0u; order < 6u; ++order) {
        permuted[0] = source[orders[order][0]];
        permuted[1] = source[orders[order][1]];
        permuted[2] = source[orders[order][2]];

        raster_reset(&target);
        RCHECK(v9x_d3d_raster_triangle(&target, 0, 0, 0, 0, 0, permuted) != 0);

        for (row = 0u; row < RASTER_HEIGHT; ++row) {
            for (column = 0u; column < RASTER_WIDTH; ++column) {
                v9x_u16 value = raster_pixel(column, row);

                if (order == 0u) {
                    reference[row][column] = value;
                } else if (value != reference[row][column]) {
                    printf("FAIL %s:%u: order %u pixel (%u,%u) is %04x, "
                           "not %04x\n",
                           __FILE__, (unsigned int)__LINE__, order, column,
                           row, (unsigned int)value,
                           (unsigned int)reference[row][column]);
                    ++raster_failures;
                }
            }
        }
    }
    raster_check_untouched_margins();
}

/*
 * Gouraud interpolation runs across the span and reaches both endpoints.
 *
 * The triangle is a rectangle's lower half with black down its left edge and
 * full red down its right, so every filled scanline is a horizontal ramp. The
 * assertion is monotonicity plus the two ends, not a per-pixel table: RGB565
 * keeps five bits of red and the exact quantisation of the middle of the ramp
 * is not a property worth freezing.
 */
static void test_gouraud_ramps_across_a_span(void)
{
    V9X_D3D_RASTER_TARGET target;
    V9X_D3D_RASTER_VERTEX triangle[3];
    unsigned int row = 10u;
    unsigned int column;
    unsigned int filled = 0u;
    int previous = -1;
    int highest = -1;
    int lowest = 32;

    raster_reset(&target);
    raster_vertex(&triangle[0], PX(1), PX(4), 0l, 0l, 0l);
    raster_vertex(&triangle[1], PX(31), PX(4), 255l, 0l, 0l);
    raster_vertex(&triangle[2], PX(1), PX(20), 0l, 0l, 0l);
    RCHECK(v9x_d3d_raster_triangle(&target, 0, 0, 0, 0, 0, triangle) != 0);

    for (column = 0u; column < RASTER_WIDTH; ++column) {
        v9x_u16 value = raster_pixel(column, row);
        int red;

        if (value == RASTER_BACKGROUND) {
            continue;
        }
        ++filled;
        /* Only the red channel carries anything; the other two must stay at
         * zero rather than picking up the ramp's rounding. */
        RCHECK((value & 0x07ffu) == 0u);
        red = (int)(value >> 11);
        RCHECK(red >= previous);
        previous = red;
        if (red > highest) {
            highest = red;
        }
        if (red < lowest) {
            lowest = red;
        }
    }

    RCHECK(filled > 8u);
    RCHECK(lowest == 0);
    /* The right edge of this scanline is short of the red vertex, so the ramp
     * does not reach the top of the range - but it must get most of the way,
     * which a step computed from the wrong denominator would not. */
    RCHECK(highest >= 12);
    raster_check_untouched_margins();
}

/*
 * A quad covering the sample point, at a chosen depth and colour.
 *
 * Two triangles rather than one, so the shared diagonal runs through the
 * region every depth test reads and every one of them would notice a seam
 * appearing under depth testing that is not there without it.
 */
static int raster_depth_quad(V9X_D3D_RASTER_TARGET *target,
                             const V9X_D3D_RASTER_DEPTH *depth,
                             v9x_s32 z, v9x_s32 red, v9x_s32 green,
                             v9x_s32 blue)
{
    V9X_D3D_RASTER_VERTEX triangle[3];
    int ok;

    raster_vertex_z(&triangle[0], PX(4), PX(4), z, red, green, blue);
    raster_vertex_z(&triangle[1], PX(28), PX(4), z, red, green, blue);
    raster_vertex_z(&triangle[2], PX(4), PX(20), z, red, green, blue);
    ok = v9x_d3d_raster_triangle(target, depth, 0, 0, 0, 0, triangle) != 0;

    raster_vertex_z(&triangle[0], PX(28), PX(4), z, red, green, blue);
    raster_vertex_z(&triangle[1], PX(28), PX(20), z, red, green, blue);
    raster_vertex_z(&triangle[2], PX(4), PX(20), z, red, green, blue);
    return ok && v9x_d3d_raster_triangle(target, depth, 0, 0, 0, 0, triangle) != 0;
}

/*
 * All eight comparison functions, against a buffer cleared to a known depth.
 *
 * The table is the point. Six of the eight names would still "work" under a
 * transposed encoding - LESS and GREATER are symmetric, and a scene rendered
 * with the two swapped is inside out rather than blank - so each is asserted
 * from both sides: a fragment nearer than the stored depth, and one further.
 * The ViRGE engine needs a translation table for exactly this reason and got
 * its order from the DDK rather than from arithmetic.
 */
static void test_depth_comparisons(void)
{
    static const struct {
        v9x_u32 compare;
        int nearer_passes;
        int equal_passes;
        int further_passes;
        const char *name;
    } cases[] = {
        { V9X_D3D_RASTER_CMP_NEVER,        0, 0, 0, "NEVER" },
        { V9X_D3D_RASTER_CMP_LESS,         1, 0, 0, "LESS" },
        { V9X_D3D_RASTER_CMP_EQUAL,        0, 1, 0, "EQUAL" },
        { V9X_D3D_RASTER_CMP_LESSEQUAL,    1, 1, 0, "LESSEQUAL" },
        { V9X_D3D_RASTER_CMP_GREATER,      0, 0, 1, "GREATER" },
        { V9X_D3D_RASTER_CMP_NOTEQUAL,     1, 0, 1, "NOTEQUAL" },
        { V9X_D3D_RASTER_CMP_GREATEREQUAL, 0, 1, 1, "GREATEREQUAL" },
        { V9X_D3D_RASTER_CMP_ALWAYS,       1, 1, 1, "ALWAYS" }
    };
    static const v9x_s32 depths[3] = { 8000l, 16384l, 30000l };
    V9X_D3D_RASTER_TARGET target;
    V9X_D3D_RASTER_DEPTH depth;
    unsigned int index;
    unsigned int rung;

    for (index = 0u; index < sizeof(cases) / sizeof(cases[0]); ++index) {
        for (rung = 0u; rung < 3u; ++rung) {
            int expected = rung == 0u ? cases[index].nearer_passes
                         : (rung == 1u ? cases[index].equal_passes
                                       : cases[index].further_passes);
            v9x_u16 value;

            raster_reset(&target);
            raster_depth_reset(&depth, cases[index].compare, 0ul, 16384u);
            RCHECK(raster_depth_quad(&target, &depth, depths[rung],
                                     255l, 255l, 255l) != 0);

            value = raster_pixel(16u, 12u);
            if ((value != RASTER_BACKGROUND) != expected) {
                printf("FAIL %s:%u: %s at depth %ld %s, expected %s\n",
                       __FILE__, (unsigned int)__LINE__, cases[index].name,
                       depths[rung],
                       value != RASTER_BACKGROUND ? "drew" : "did not draw",
                       expected ? "to draw" : "not to draw");
                ++raster_failures;
            }
            /* write is zero throughout, so a passing fragment must not have
             * touched the buffer. A rasterizer that always writes still
             * passes every comparison test above. */
            RCHECK(raster_depth_at(16u, 12u) == 16384u);
        }
    }
    raster_check_untouched_margins();
}

/*
 * The write mask, which is a separate render state from the comparison and is
 * separately capable of doing nothing.
 *
 * Two draws: a near one that passes and either records itself or does not,
 * then a middle one whose fate says which happened. With writes on, the near
 * depth is stored and the middle draw is rejected; with writes off, the buffer
 * still holds the far clear value and the middle draw lands.
 */
static void test_depth_write_mask(void)
{
    V9X_D3D_RASTER_TARGET target;
    V9X_D3D_RASTER_DEPTH depth;

    raster_reset(&target);
    raster_depth_reset(&depth, V9X_D3D_RASTER_CMP_LESS, 1ul, 65535u);
    RCHECK(raster_depth_quad(&target, &depth, 4000l, 255l, 0l, 0l) != 0);
    RCHECK(raster_depth_at(16u, 12u) == 4000u);
    RCHECK(raster_pixel(16u, 12u) == 0xf800u);
    RCHECK(raster_depth_quad(&target, &depth, 20000l, 0l, 255l, 0l) != 0);
    RCHECK(raster_depth_at(16u, 12u) == 4000u);
    RCHECK(raster_pixel(16u, 12u) == 0xf800u);

    raster_reset(&target);
    raster_depth_reset(&depth, V9X_D3D_RASTER_CMP_LESS, 0ul, 65535u);
    RCHECK(raster_depth_quad(&target, &depth, 4000l, 255l, 0l, 0l) != 0);
    RCHECK(raster_depth_at(16u, 12u) == 65535u);
    RCHECK(raster_depth_quad(&target, &depth, 20000l, 0l, 255l, 0l) != 0);
    /* Nothing was recorded, so the further quad is still nearer than the
     * clear value and overwrites the colour. */
    RCHECK(raster_depth_at(16u, 12u) == 65535u);
    RCHECK(raster_pixel(16u, 12u) == 0x07e0u);
    raster_check_untouched_margins();
}

/*
 * Order independence: the nearer surface wins whichever way round it is drawn.
 *
 * This is the property a depth buffer exists for, and the one the driver
 * previously advertised for weeks without having. It is deliberately not the
 * same assertion as the comparison table above - that table checks the eight
 * functions, this checks that the result does not depend on submission order,
 * which is what an engine that accepts depth and ignores it would fail.
 */
static void test_depth_orders_two_surfaces(void)
{
    V9X_D3D_RASTER_TARGET target;
    V9X_D3D_RASTER_DEPTH depth;

    raster_reset(&target);
    raster_depth_reset(&depth, V9X_D3D_RASTER_CMP_LESS, 1ul, 65535u);
    RCHECK(raster_depth_quad(&target, &depth, 10000l, 255l, 0l, 0l) != 0);
    RCHECK(raster_depth_quad(&target, &depth, 40000l, 0l, 255l, 0l) != 0);
    RCHECK(raster_pixel(16u, 12u) == 0xf800u);

    raster_reset(&target);
    raster_depth_reset(&depth, V9X_D3D_RASTER_CMP_LESS, 1ul, 65535u);
    RCHECK(raster_depth_quad(&target, &depth, 40000l, 0l, 255l, 0l) != 0);
    RCHECK(raster_depth_quad(&target, &depth, 10000l, 255l, 0l, 0l) != 0);
    RCHECK(raster_pixel(16u, 12u) == 0xf800u);
    raster_check_untouched_margins();
}

/*
 * Depth interpolates across the triangle, and a sloped surface intersects a
 * flat one.
 *
 * A single flat quad cannot tell an interpolated depth from a constant one -
 * the whole surface would pass or fail together. This draws a quad whose depth
 * ramps left to right and then a flat one halfway through that range, and
 * checks the flat quad wins on exactly the side where it is nearer.
 */
static void test_depth_interpolates_across_a_triangle(void)
{
    V9X_D3D_RASTER_TARGET target;
    V9X_D3D_RASTER_DEPTH depth;
    V9X_D3D_RASTER_VERTEX triangle[3];
    unsigned int column;
    unsigned int crossings = 0u;
    int previous = -1;

    raster_reset(&target);
    raster_depth_reset(&depth, V9X_D3D_RASTER_CMP_LESS, 1ul, 65535u);

    /* A ramp from near on the left to far on the right, over the same region
     * raster_depth_quad covers. */
    raster_vertex_z(&triangle[0], PX(4), PX(4), 1000l, 255l, 0l, 0l);
    raster_vertex_z(&triangle[1], PX(28), PX(4), 60000l, 255l, 0l, 0l);
    raster_vertex_z(&triangle[2], PX(4), PX(20), 1000l, 255l, 0l, 0l);
    RCHECK(v9x_d3d_raster_triangle(&target, &depth, 0, 0, 0, 0, triangle) != 0);
    raster_vertex_z(&triangle[0], PX(28), PX(4), 60000l, 255l, 0l, 0l);
    raster_vertex_z(&triangle[1], PX(28), PX(20), 60000l, 255l, 0l, 0l);
    raster_vertex_z(&triangle[2], PX(4), PX(20), 1000l, 255l, 0l, 0l);
    RCHECK(v9x_d3d_raster_triangle(&target, &depth, 0, 0, 0, 0, triangle) != 0);

    /* Row 5 sits inside the first triangle, above the diagonal, so its stored
     * depths come from the ramp and must increase left to right. */
    for (column = 5u; column < 27u; ++column) {
        int stored = (int)raster_depth_at(column, 5u);

        RCHECK(stored > previous);
        previous = stored;
    }
    RCHECK(previous > 40000);

    /* Now a flat surface at the middle of that range. It must win on the far
     * side of the ramp and lose on the near side, so the row changes colour
     * exactly once. */
    RCHECK(raster_depth_quad(&target, &depth, 30000l, 0l, 255l, 0l) != 0);
    previous = -1;
    for (column = 5u; column < 27u; ++column) {
        int green = raster_pixel(column, 5u) == 0x07e0u;

        if (previous >= 0 && green != previous) {
            ++crossings;
        }
        previous = green;
    }
    RCHECK(crossings == 1u);
    raster_check_untouched_margins();
}

/*
 * The depth buffer's own refusals, and that a refusal draws nothing.
 *
 * A null depth pointer means "no depth" and must keep working; a non-null one
 * that is unusable must be refused rather than quietly ignored. Those two
 * cannot be allowed to look alike: silently dropping the test renders the
 * scene in submission order, which is the exact defect this driver shipped
 * once with the capability advertised.
 */
static void test_depth_refusals(void)
{
    V9X_D3D_RASTER_TARGET target;
    V9X_D3D_RASTER_DEPTH depth;
    V9X_D3D_RASTER_VERTEX triangle[3];

    raster_reset(&target);
    raster_depth_reset(&depth, V9X_D3D_RASTER_CMP_ALWAYS, 1ul, 65535u);
    RCHECK(v9x_d3d_raster_depth_valid(&depth, &target) != 0);
    RCHECK(v9x_d3d_raster_depth_valid(0, &target) == 0);

    depth.pixels = 0;
    RCHECK(v9x_d3d_raster_depth_valid(&depth, &target) == 0);

    raster_depth_reset(&depth, V9X_D3D_RASTER_CMP_ALWAYS, 1ul, 65535u);
    depth.pitch = RASTER_WIDTH * 2ul;
    RCHECK(v9x_d3d_raster_depth_valid(&depth, &target) != 0);
    depth.pitch = RASTER_WIDTH * 2ul - 1ul;
    RCHECK(v9x_d3d_raster_depth_valid(&depth, &target) == 0);

    /* A refused depth buffer refuses the draw, and the draw writes nothing. */
    raster_vertex_z(&triangle[0], PX(4), PX(4), 100l, 255l, 255l, 255l);
    raster_vertex_z(&triangle[1], PX(28), PX(4), 100l, 255l, 255l, 255l);
    raster_vertex_z(&triangle[2], PX(4), PX(20), 100l, 255l, 255l, 255l);
    RCHECK(v9x_d3d_raster_triangle(&target, &depth, 0, 0, 0, 0, triangle) == 0);
    RCHECK(raster_pixel(10u, 8u) == RASTER_BACKGROUND);

    /* An out-of-range depth is refused the same way a coordinate is. */
    raster_depth_reset(&depth, V9X_D3D_RASTER_CMP_ALWAYS, 1ul, 65535u);
    triangle[1].z = V9X_D3D_RASTER_DEPTH_MAX + 1l;
    RCHECK(v9x_d3d_raster_triangle(&target, &depth, 0, 0, 0, 0, triangle) == 0);
    triangle[1].z = -1l;
    RCHECK(v9x_d3d_raster_triangle(&target, &depth, 0, 0, 0, 0, triangle) == 0);
    RCHECK(raster_pixel(10u, 8u) == RASTER_BACKGROUND);

    /* And the same triangle with no depth buffer at all still draws. This one
     * is a single triangle rather than the quad the tests above use, so the
     * sample sits at (10,8) - well inside it - and not at the quad's centre,
     * which is on the far side of this triangle's hypotenuse. */
    triangle[1].z = 100l;
    RCHECK(v9x_d3d_raster_triangle(&target, 0, 0, 0, 0, 0, triangle) != 0);
    RCHECK(raster_pixel(10u, 8u) == 0xffffu);
    raster_check_untouched_margins();
}

/*
 * The worst case for the edge interpolator's headroom, drawn rather than
 * argued about.
 *
 * The lerp forms max(from, to) * denominator, and depth is the widest thing it
 * carries: 65535 against a y-span of 32752 subpixels is 2,146,631,520, which
 * is 852,127 short of overflowing a signed 32-bit integer. That margin is why
 * V9X_D3D_RASTER_DIMENSION_MAX is 2048. A tall, narrow target reaches it
 * without a four-megabyte buffer: the denominator is the triangle's height in
 * subpixels and does not care how wide it is.
 *
 * An overflow here does not produce a slightly wrong depth. It produces a
 * negative one, which clamps to the near plane, so the far end of the ramp
 * would come out nearer than the near end - hence checking monotonicity over
 * the whole height rather than the endpoints alone.
 */
#define RASTER_TALL_WIDTH  4u
#define RASTER_TALL_HEIGHT 2048u

static v9x_u16 raster_tall_colour[RASTER_TALL_WIDTH * RASTER_TALL_HEIGHT];
static v9x_u16 raster_tall_depth[RASTER_TALL_WIDTH * RASTER_TALL_HEIGHT];

static void test_depth_full_height_interpolation(void)
{
    V9X_D3D_RASTER_TARGET target;
    V9X_D3D_RASTER_DEPTH depth;
    V9X_D3D_RASTER_VERTEX triangle[3];
    unsigned int index;
    unsigned int row;
    unsigned int covered = 0u;
    unsigned int uncovered = 0u;
    int previous = -1;
    int lowest = 65536;
    int highest = -1;

    for (index = 0u; index < RASTER_TALL_WIDTH * RASTER_TALL_HEIGHT; ++index) {
        raster_tall_colour[index] = 0u;
        raster_tall_depth[index] = 65535u;
    }
    target.pixels = raster_tall_colour;
    target.pitch = RASTER_TALL_WIDTH * 2ul;
    target.width = RASTER_TALL_WIDTH;
    target.height = RASTER_TALL_HEIGHT;
    target.format = V9X_D3D_RASTER_PIXFMT_RGB565;
    target.clip_left = 0ul;
    target.clip_top = 0ul;
    target.clip_right = target.width;
    target.clip_bottom = target.height;
    target.write_red = 1ul;
    target.write_green = 1ul;
    target.write_blue = 1ul;
    depth.pixels = raster_tall_depth;
    depth.pitch = RASTER_TALL_WIDTH * 2ul;
    depth.compare = V9X_D3D_RASTER_CMP_LESS;
    depth.write = 1ul;

    /*
     * The full declared range in both y and z, as a quad rather than one
     * triangle. A single triangle spanning corner to corner narrows to a point
     * and stops covering column 0 about seven eighths of the way down, so the
     * rows past that keep the clear value - and a test that reads them is
     * measuring the memset. That is not hypothetical; the first version of
     * this test passed its far-end assertion on exactly that.
     */
    raster_vertex_z(&triangle[0], PX(0), PX(0), 0l, 255l, 255l, 255l);
    raster_vertex_z(&triangle[1], PX(RASTER_TALL_WIDTH), PX(0), 0l,
                    255l, 255l, 255l);
    raster_vertex_z(&triangle[2], PX(0), PX(RASTER_TALL_HEIGHT - 1u),
                    V9X_D3D_RASTER_DEPTH_MAX, 255l, 255l, 255l);
    RCHECK(v9x_d3d_raster_triangle(&target, &depth, 0, 0, 0, 0, triangle) != 0);
    raster_vertex_z(&triangle[0], PX(RASTER_TALL_WIDTH), PX(0), 0l,
                    255l, 255l, 255l);
    raster_vertex_z(&triangle[1], PX(RASTER_TALL_WIDTH),
                    PX(RASTER_TALL_HEIGHT - 1u), V9X_D3D_RASTER_DEPTH_MAX,
                    255l, 255l, 255l);
    raster_vertex_z(&triangle[2], PX(0), PX(RASTER_TALL_HEIGHT - 1u),
                    V9X_D3D_RASTER_DEPTH_MAX, 255l, 255l, 255l);
    RCHECK(v9x_d3d_raster_triangle(&target, &depth, 0, 0, 0, 0, triangle) != 0);

    for (row = 0u; row < RASTER_TALL_HEIGHT; ++row) {
        int stored = (int)raster_tall_depth[row * RASTER_TALL_WIDTH];

        if (raster_tall_colour[row * RASTER_TALL_WIDTH] == 0u) {
            /* Not covered. Counted rather than skipped quietly: every row of
             * this quad should be, and a test that tolerates gaps would also
             * tolerate the rasterizer dropping the bottom of the triangle. */
            ++uncovered;
            continue;
        }
        ++covered;
        if (stored < previous) {
            printf("FAIL %s:%u: depth at row %u is %d, below row %u's %d\n",
                   __FILE__, (unsigned int)__LINE__, row, stored, row - 1u,
                   previous);
            ++raster_failures;
            break;
        }
        previous = stored;
        if (stored < lowest) {
            lowest = stored;
        }
        if (stored > highest) {
            highest = stored;
        }
    }

    /*
     * Every row but the last, and the last one is arithmetic rather than a
     * gap. The largest coordinate this rasterizer accepts is
     * (dimension - 1) << 4 - the bottom row's top edge, not its bottom - so
     * that row's centre lies half a pixel past the furthest geometry anything
     * can express. Only a target at the rasterizer's 2048-line limit meets
     * it: the core's clipper cuts to the target's far edge itself (r3d_clip.c)
     * and the software engine clamps there (d3d_soft.c), so a smaller
     * full-screen triangle's last row and column are covered. Pinned here as
     * a number so that changing it is a deliberate act with a failing test
     * attached.
     */
    RCHECK(uncovered == 1u);
    RCHECK(covered == RASTER_TALL_HEIGHT - 1u);
    /* The first scanline's centre is half a pixel into a 2047-pixel ramp, so
     * the near end is a few levels above zero rather than at it. What matters
     * is that it is near: an interpolator that overflowed would land at the
     * clamp, and the clamp is zero. */
    RCHECK(lowest > 0 && lowest < 64);
    RCHECK(highest > 65400);
}

/*
 * A 4x4 texture, its own guard margins either side.
 *
 * Four by four so that one texel covers a whole block of the 32x24 target -
 * eight columns and six rows - which makes "which texel did it sample" a
 * question about a block of pixels rather than about one, and makes an
 * off-by-one in the texel index show up as a shifted boundary rather than as
 * a single wrong pixel that could be rounding.
 */
#define RASTER_TEX_SIZE  4u
#define RASTER_TEX_GUARD 16u
#define RASTER_TEX_CELLS (RASTER_TEX_GUARD * 2u + RASTER_TEX_SIZE * RASTER_TEX_SIZE)

static v9x_u16 raster_texture_cells[RASTER_TEX_CELLS];

static void raster_texture_reset(V9X_D3D_RASTER_TEXTURE *texture,
                                 v9x_u32 format, v9x_u32 filter,
                                 v9x_u32 blend)
{
    unsigned int index;

    for (index = 0u; index < RASTER_TEX_CELLS; ++index) {
        raster_texture_cells[index] = 0u;
    }
    texture->pixels = &raster_texture_cells[RASTER_TEX_GUARD];
    texture->pitch = RASTER_TEX_SIZE * 2ul;
    texture->width = RASTER_TEX_SIZE;
    texture->height = RASTER_TEX_SIZE;
    texture->format = format;
    texture->filter = filter;
    texture->blend = blend;
    /* CLAMP unless a test says otherwise, so every draw that predates the
     * address mode keeps meaning what it meant: those tests all use
     * coordinates inside the first repeat, where the two modes agree, but
     * saying so is cheaper than checking. */
    texture->address = V9X_D3D_RASTER_ADDRESS_CLAMP;
    /* IGNORE unless a test says otherwise: the vertex alpha, as before. */
    texture->alpha = V9X_D3D_RASTER_TEXALPHA_IGNORE;
    /* And one level, likewise. */
    texture->mip = V9X_D3D_RASTER_MIP_NONE;
    texture->mip_count = 0ul;
    texture->mips = 0;
    texture->env_red = 0l;
    texture->env_green = 0l;
    texture->env_blue = 0l;
}

static void raster_texel_set(unsigned int x, unsigned int y, v9x_u16 value)
{
    raster_texture_cells[RASTER_TEX_GUARD + y * RASTER_TEX_SIZE + x] = value;
}

static void raster_texture_check_margins(void)
{
    unsigned int index;

    for (index = 0u; index < RASTER_TEX_GUARD; ++index) {
        RCHECK(raster_texture_cells[index] == 0u);
        RCHECK(raster_texture_cells[RASTER_TEX_CELLS - 1u - index] == 0u);
    }
}

/*
 * A quad over the whole target with texture coordinates spanning it exactly.
 *
 * Two triangles, so the shared diagonal runs through the middle of the sampled
 * region: a texture coordinate interpolated inconsistently between the two
 * halves shows up as a visible break along it rather than as a small error
 * everywhere.
 */
static int raster_textured_quad(V9X_D3D_RASTER_TARGET *target,
                                const V9X_D3D_RASTER_TEXTURE *texture,
                                v9x_s32 red, v9x_s32 green, v9x_s32 blue)
{
    V9X_D3D_RASTER_VERTEX triangle[3];
    /* One whole repeat, which is what these tests mean by "the texture".
     * TEXCOORD_MAX is thirty-three of them and would tile the quad. */
    v9x_s32 edge = V9X_D3D_RASTER_TEXCOORD_ONE - 1l;
    int ok;

    raster_vertex(&triangle[0], PX(0), PX(0), red, green, blue);
    raster_vertex(&triangle[1], PX(RASTER_WIDTH), PX(0), red, green, blue);
    triangle[1].u = edge;
    raster_vertex(&triangle[2], PX(0), PX(RASTER_HEIGHT), red, green, blue);
    triangle[2].v = edge;
    ok = v9x_d3d_raster_triangle(target, 0, texture, 0, 0, 0, triangle) != 0;

    raster_vertex(&triangle[0], PX(RASTER_WIDTH), PX(0), red, green, blue);
    triangle[0].u = edge;
    raster_vertex(&triangle[1], PX(RASTER_WIDTH), PX(RASTER_HEIGHT),
                  red, green, blue);
    triangle[1].u = edge;
    triangle[1].v = edge;
    raster_vertex(&triangle[2], PX(0), PX(RASTER_HEIGHT), red, green, blue);
    triangle[2].v = edge;
    return ok && v9x_d3d_raster_triangle(target, 0, texture, 0, 0, 0, triangle) != 0;
}

static void test_texture_validation(void)
{
    V9X_D3D_RASTER_TEXTURE texture;

    raster_texture_reset(&texture, V9X_D3D_RASTER_TEXFMT_ARGB1555,
                         V9X_D3D_RASTER_FILTER_POINT,
                         V9X_D3D_RASTER_BLEND_DECAL);
    RCHECK(v9x_d3d_raster_texture_valid(&texture) != 0);
    RCHECK(v9x_d3d_raster_texture_valid(0) == 0);

    texture.pixels = 0;
    RCHECK(v9x_d3d_raster_texture_valid(&texture) == 0);

    raster_texture_reset(&texture, 0ul, V9X_D3D_RASTER_FILTER_POINT,
                         V9X_D3D_RASTER_BLEND_DECAL);
    RCHECK(v9x_d3d_raster_texture_valid(&texture) == 0);
    raster_texture_reset(&texture, V9X_D3D_RASTER_TEXFMT_ARGB4444,
                         V9X_D3D_RASTER_FILTER_POINT,
                         V9X_D3D_RASTER_BLEND_DECAL);
    RCHECK(v9x_d3d_raster_texture_valid(&texture) != 0);

    raster_texture_reset(&texture, V9X_D3D_RASTER_TEXFMT_ARGB1555, 99ul,
                         V9X_D3D_RASTER_BLEND_DECAL);
    RCHECK(v9x_d3d_raster_texture_valid(&texture) == 0);
    raster_texture_reset(&texture, V9X_D3D_RASTER_TEXFMT_ARGB1555,
                         V9X_D3D_RASTER_FILTER_LINEAR, 99ul);
    RCHECK(v9x_d3d_raster_texture_valid(&texture) == 0);

    /*
     * Power of two, and this is the refusal that matters most: the sampler
     * wraps its texel index with size - 1 as a mask, so a size of 6 would mask
     * to 0..5 with 5 unreachable and 6, 7 indexing rows that are not there.
     * A wrong-looking texture would be the good outcome.
     */
    raster_texture_reset(&texture, V9X_D3D_RASTER_TEXFMT_ARGB1555,
                         V9X_D3D_RASTER_FILTER_POINT,
                         V9X_D3D_RASTER_BLEND_DECAL);
    texture.width = 6ul;
    texture.height = 6ul;
    RCHECK(v9x_d3d_raster_texture_valid(&texture) == 0);
    texture.width = 8ul;
    texture.height = 8ul;
    texture.pitch = 16ul;
    RCHECK(v9x_d3d_raster_texture_valid(&texture) != 0);

    raster_texture_reset(&texture, V9X_D3D_RASTER_TEXFMT_ARGB1555,
                         V9X_D3D_RASTER_FILTER_POINT,
                         V9X_D3D_RASTER_BLEND_DECAL);
    texture.width = V9X_D3D_RASTER_TEXTURE_SIZE_MIN / 2ul;
    texture.height = V9X_D3D_RASTER_TEXTURE_SIZE_MIN / 2ul;
    RCHECK(v9x_d3d_raster_texture_valid(&texture) == 0);
    texture.width = V9X_D3D_RASTER_TEXTURE_SIZE_MAX * 2ul;
    texture.height = V9X_D3D_RASTER_TEXTURE_SIZE_MAX * 2ul;
    RCHECK(v9x_d3d_raster_texture_valid(&texture) == 0);

    raster_texture_reset(&texture, V9X_D3D_RASTER_TEXFMT_ARGB1555,
                         V9X_D3D_RASTER_FILTER_POINT,
                         V9X_D3D_RASTER_BLEND_DECAL);
    texture.pitch = RASTER_TEX_SIZE * 2ul - 1ul;
    RCHECK(v9x_d3d_raster_texture_valid(&texture) == 0);
}

/*
 * Point sampling puts the right texel under the right block of pixels.
 *
 * Four corner texels, four distinct colours, everything else black. One texel
 * is eight columns by six rows of the target, so each assertion below is about
 * a pixel well inside its block rather than at a boundary where rounding could
 * legitimately go either way.
 */
static void test_texture_point_sampling(void)
{
    V9X_D3D_RASTER_TARGET target;
    V9X_D3D_RASTER_TEXTURE texture;

    raster_reset(&target);
    raster_texture_reset(&texture, V9X_D3D_RASTER_TEXFMT_ARGB1555,
                         V9X_D3D_RASTER_FILTER_POINT,
                         V9X_D3D_RASTER_BLEND_DECAL);
    raster_texel_set(0u, 0u, 0x7c00u);   /* red */
    raster_texel_set(3u, 0u, 0x03e0u);   /* green */
    raster_texel_set(0u, 3u, 0x001fu);   /* blue */
    raster_texel_set(3u, 3u, 0x7fffu);   /* white */

    RCHECK(raster_textured_quad(&target, &texture, 255l, 255l, 255l) != 0);

    /* Five bits of 31 expand to a full 255, so a saturated 1555 channel comes
     * out saturated in 565 rather than one level short. */
    RCHECK(raster_pixel(2u, 2u) == 0xf800u);
    RCHECK(raster_pixel(29u, 2u) == 0x07e0u);
    RCHECK(raster_pixel(2u, 21u) == 0x001fu);
    RCHECK(raster_pixel(29u, 21u) == 0xffffu);
    /* An interior texel is black, which is also what an unsampled pixel would
     * be - so the four above are what carry this test. */
    RCHECK(raster_pixel(12u, 8u) == 0x0000u);
    raster_check_untouched_margins();
    raster_texture_check_margins();
}


/*
 * A texture wider than it is tall samples each axis by its own extent.
 *
 * Eight texels across and four down over the 32x24 target: a texel is four
 * columns by six rows. Four corner texels carry four colours. Before the
 * sampler learned two extents it folded the width into both axes, so the
 * bottom corners read from rows that do not exist; this is the test that
 * failed first (Phase 2 of the OpenGL plan, 2026-09-26).
 */
#define RASTER_WIDE_W 8u
#define RASTER_WIDE_H 4u
static v9x_u16 raster_wide_cells[RASTER_TEX_GUARD * 2u + RASTER_WIDE_W * RASTER_WIDE_H];

static void test_texture_non_square_point_sampling(void)
{
    V9X_D3D_RASTER_TARGET target;
    V9X_D3D_RASTER_TEXTURE texture;
    unsigned int index;

    raster_reset(&target);
    for (index = 0u; index < sizeof(raster_wide_cells) / sizeof(raster_wide_cells[0]); ++index) {
        raster_wide_cells[index] = 0u;
    }
    texture.pixels = &raster_wide_cells[RASTER_TEX_GUARD];
    texture.pitch = RASTER_WIDE_W * 2ul;
    texture.width = RASTER_WIDE_W;
    texture.height = RASTER_WIDE_H;
    texture.format = V9X_D3D_RASTER_TEXFMT_ARGB1555;
    texture.filter = V9X_D3D_RASTER_FILTER_POINT;
    texture.blend = V9X_D3D_RASTER_BLEND_DECAL;
    texture.address = V9X_D3D_RASTER_ADDRESS_CLAMP;
    texture.alpha = V9X_D3D_RASTER_TEXALPHA_IGNORE;
    texture.mip = V9X_D3D_RASTER_MIP_NONE;
    texture.mip_count = 0ul;
    texture.mips = 0;
    RCHECK(v9x_d3d_raster_texture_valid(&texture) != 0);
    raster_wide_cells[RASTER_TEX_GUARD + 0u * RASTER_WIDE_W + 0u] = 0x7c00u; /* red */
    raster_wide_cells[RASTER_TEX_GUARD + 0u * RASTER_WIDE_W + 7u] = 0x03e0u; /* green */
    raster_wide_cells[RASTER_TEX_GUARD + 3u * RASTER_WIDE_W + 0u] = 0x001fu; /* blue */
    raster_wide_cells[RASTER_TEX_GUARD + 3u * RASTER_WIDE_W + 7u] = 0x7fffu; /* white */

    RCHECK(raster_textured_quad(&target, &texture, 255l, 255l, 255l) != 0);
    RCHECK(raster_pixel(1u, 2u) == 0xf800u);
    RCHECK(raster_pixel(30u, 2u) == 0x07e0u);
    RCHECK(raster_pixel(1u, 21u) == 0x001fu);
    RCHECK(raster_pixel(30u, 21u) == 0xffffu);
    RCHECK(raster_pixel(14u, 8u) == 0x0000u);
    raster_check_untouched_margins();
    for (index = 0u; index < RASTER_TEX_GUARD; ++index) {
        RCHECK(raster_wide_cells[index] == 0u);
        RCHECK(raster_wide_cells[sizeof(raster_wide_cells) / sizeof(raster_wide_cells[0]) - 1u - index] == 0u);
    }

    /* A tall one the other way round, and the validator's view of shapes:
     * 8x6 is not a power of two on one axis, and a pitch narrower than the
     * width's row is refused whatever the height. */
    texture.width = 8ul;
    texture.height = 6ul;
    RCHECK(v9x_d3d_raster_texture_valid(&texture) == 0);
    texture.height = 4ul;
    texture.pitch = 14ul;
    RCHECK(v9x_d3d_raster_texture_valid(&texture) == 0);
}

/*
 * WRAP tiles the texture; CLAMP stretches its edge.
 *
 * The texture is a single bright texel at the origin on black, so the drawn
 * quad shows exactly where the coordinate landed: under WRAP with a four-
 * repeat span the bright column appears four times across the row, under CLAMP
 * once. Counting the bright runs rather than checking named pixels, because
 * the exact columns depend on the quad's geometry and the count does not.
 */
static void test_texture_wrap_tiles(void)
{
    V9X_D3D_RASTER_TARGET target;
    V9X_D3D_RASTER_TEXTURE texture;
    V9X_D3D_RASTER_VERTEX triangle[3];
    unsigned int column;
    unsigned int runs;
    unsigned int previous;
    unsigned int y;
    unsigned int x;
    v9x_s32 span = V9X_D3D_RASTER_TEXCOORD_ONE * 4l;

    raster_reset(&target);
    raster_texture_reset(&texture, V9X_D3D_RASTER_TEXFMT_ARGB1555,
                         V9X_D3D_RASTER_FILTER_POINT,
                         V9X_D3D_RASTER_BLEND_DECAL);
    for (y = 0u; y < RASTER_TEX_SIZE; ++y) {
        for (x = 0u; x < RASTER_TEX_SIZE; ++x) {
            raster_texel_set(x, y, x == 0u ? 0x7fffu : 0x0000u);
        }
    }
    texture.address = V9X_D3D_RASTER_ADDRESS_WRAP;

    /* A band four pixels tall so the sampled row is well inside it. */
    raster_vertex(&triangle[0], PX(0), PX(4), 255l, 255l, 255l);
    raster_vertex(&triangle[1], PX(32), PX(4), 255l, 255l, 255l);
    raster_vertex(&triangle[2], PX(0), PX(12), 255l, 255l, 255l);
    triangle[1].u = span;
    RCHECK(v9x_d3d_raster_triangle(&target, 0, &texture, 0, 0, 0, triangle) != 0);
    raster_vertex(&triangle[0], PX(32), PX(4), 255l, 255l, 255l);
    raster_vertex(&triangle[1], PX(32), PX(12), 255l, 255l, 255l);
    raster_vertex(&triangle[2], PX(0), PX(12), 255l, 255l, 255l);
    triangle[0].u = span;
    triangle[1].u = span;
    RCHECK(v9x_d3d_raster_triangle(&target, 0, &texture, 0, 0, 0, triangle) != 0);

    runs = 0u;
    previous = 0u;
    for (column = 0u; column < RASTER_WIDTH; ++column) {
        unsigned int bright = raster_pixel(column, 6u) != 0x0000u ? 1u : 0u;

        if (bright != 0u && previous == 0u) {
            ++runs;
        }
        previous = bright;
    }
    RCHECK(runs == 4u);

    /* The same draw under CLAMP reaches the bright column once, at the left,
     * and then holds the last texel for the rest of the row. */
    raster_reset(&target);
    texture.address = V9X_D3D_RASTER_ADDRESS_CLAMP;
    raster_vertex(&triangle[0], PX(0), PX(4), 255l, 255l, 255l);
    raster_vertex(&triangle[1], PX(32), PX(4), 255l, 255l, 255l);
    raster_vertex(&triangle[2], PX(0), PX(12), 255l, 255l, 255l);
    triangle[1].u = span;
    RCHECK(v9x_d3d_raster_triangle(&target, 0, &texture, 0, 0, 0, triangle) != 0);
    raster_vertex(&triangle[0], PX(32), PX(4), 255l, 255l, 255l);
    raster_vertex(&triangle[1], PX(32), PX(12), 255l, 255l, 255l);
    raster_vertex(&triangle[2], PX(0), PX(12), 255l, 255l, 255l);
    triangle[0].u = span;
    triangle[1].u = span;
    RCHECK(v9x_d3d_raster_triangle(&target, 0, &texture, 0, 0, 0, triangle) != 0);

    runs = 0u;
    previous = 0u;
    for (column = 0u; column < RASTER_WIDTH; ++column) {
        unsigned int bright = raster_pixel(column, 6u) != 0x0000u ? 1u : 0u;

        if (bright != 0u && previous == 0u) {
            ++runs;
        }
        previous = bright;
    }
    RCHECK(runs == 1u);

    /*
     * And it is at the left, with the rest of the row holding the texture's
     * last texel, which here is black.
     *
     * Counting runs alone does not say that. A clamp that clamped to
     * TEXCOORD_MAX instead of to the texture's edge leaves the coordinate
     * thirty-three repeats out, where the sampler's mask brings it back to
     * texel zero - one bright run again, covering the whole row. That
     * mutation passed the count and fails these, which is why they are here.
     */
    RCHECK(raster_pixel(0u, 6u) != 0x0000u);
    RCHECK(raster_pixel(16u, 6u) == 0x0000u);
    RCHECK(raster_pixel(RASTER_WIDTH - 1u, 6u) == 0x0000u);
    raster_check_untouched_margins();
    raster_texture_check_margins();
}

/*
 * The interpolator rounds down on a falling gradient as well as a rising one.
 *
 * v9x_d3d_raster_lerp divides before it multiplies so that a texture
 * coordinate can leave the first repeat, and the form it uses would truncate
 * toward zero - which is the same as rounding down while the delta is
 * positive and one level different once it is negative. C89 leaves the
 * direction implementation defined for both / and %, so the function corrects
 * the quotient explicitly, and this pins the corrected value.
 *
 * Depth carries it rather than colour, because depth is read back at its full
 * sixteen bits where a colour channel is quantised to five on the way out and
 * a one-level difference disappears. The quad's z depends only on y, so the
 * span interpolator's step is zero and what lands in the buffer is the edge
 * interpolator's answer unmodified.
 *
 * At row 5 the edge runs from z = 1001 at y = 2 to z = 0 at y = 22, so the
 * sample is 56 subpixels into 320: rounding down gives 825 and truncating
 * toward zero gives 826.
 */
static void test_lerp_rounds_down_descending(void)
{
    V9X_D3D_RASTER_TARGET target;
    V9X_D3D_RASTER_DEPTH depth;
    V9X_D3D_RASTER_VERTEX triangle[3];

    raster_reset(&target);
    raster_depth_reset(&depth, V9X_D3D_RASTER_CMP_ALWAYS, 1ul, 0xffffu);

    raster_vertex_z(&triangle[0], PX(2), PX(2), 1001l, 255l, 255l, 255l);
    raster_vertex_z(&triangle[1], PX(30), PX(2), 1001l, 255l, 255l, 255l);
    raster_vertex_z(&triangle[2], PX(2), PX(22), 0l, 255l, 255l, 255l);
    RCHECK(v9x_d3d_raster_triangle(&target, &depth, 0, 0, 0, 0, triangle) != 0);

    RCHECK(raster_depth_at(10u, 5u) == 825u);
}

/*
 * A coordinate at the top of the range is still sampled safely.
 *
 * V9X_D3D_RASTER_TEXCOORD_MAX times the largest texture edge is the widest
 * product the sampler forms, and the bilinear arm adds a whole texture of bias
 * on top of it. This draws at that corner with the linear filter, which is the
 * arm with the larger intermediate, and requires that the triangle is accepted
 * and that what comes back is a texel from the texture rather than whatever
 * a wrapped index found outside it - the texture is uniform, so any texel but
 * the right one is a different colour.
 */
static void test_texture_wrap_extreme_coordinate(void)
{
    V9X_D3D_RASTER_TARGET target;
    V9X_D3D_RASTER_TEXTURE texture;
    V9X_D3D_RASTER_VERTEX triangle[3];
    unsigned int y;
    unsigned int x;

    raster_reset(&target);
    raster_texture_reset(&texture, V9X_D3D_RASTER_TEXFMT_ARGB1555,
                         V9X_D3D_RASTER_FILTER_LINEAR,
                         V9X_D3D_RASTER_BLEND_DECAL);
    for (y = 0u; y < RASTER_TEX_SIZE; ++y) {
        for (x = 0u; x < RASTER_TEX_SIZE; ++x) {
            raster_texel_set(x, y, 0x03e0u);    /* uniform green */
        }
    }
    texture.address = V9X_D3D_RASTER_ADDRESS_WRAP;

    raster_vertex(&triangle[0], PX(2), PX(2), 255l, 255l, 255l);
    raster_vertex(&triangle[1], PX(28), PX(2), 255l, 255l, 255l);
    raster_vertex(&triangle[2], PX(2), PX(20), 255l, 255l, 255l);
    triangle[0].u = V9X_D3D_RASTER_TEXCOORD_MAX;
    triangle[0].v = V9X_D3D_RASTER_TEXCOORD_MAX;
    triangle[1].u = V9X_D3D_RASTER_TEXCOORD_MAX;
    triangle[1].v = V9X_D3D_RASTER_TEXCOORD_MAX;
    triangle[2].u = V9X_D3D_RASTER_TEXCOORD_MAX;
    triangle[2].v = V9X_D3D_RASTER_TEXCOORD_MAX;
    RCHECK(v9x_d3d_raster_triangle(&target, 0, &texture, 0, 0, 0, triangle) != 0);
    RCHECK(raster_pixel(6u, 6u) == v9x_d3d_raster_rgb565(0l, 255l, 0l));

    /* One beyond it is refused, on either axis. */
    triangle[0].u = V9X_D3D_RASTER_TEXCOORD_MAX + 1l;
    RCHECK(v9x_d3d_raster_triangle(&target, 0, &texture, 0, 0, 0, triangle) == 0);
    triangle[0].u = V9X_D3D_RASTER_TEXCOORD_MAX;
    triangle[2].v = V9X_D3D_RASTER_TEXCOORD_MAX + 1l;
    RCHECK(v9x_d3d_raster_triangle(&target, 0, &texture, 0, 0, 0, triangle) == 0);
    raster_texture_check_margins();
}

/* An address mode the sampler does not implement is refused. MIRROR is a legal
 * D3DTADDRESS_* value and is not one of the two, so it stands for the class. */
static void test_texture_address_refusals(void)
{
    V9X_D3D_RASTER_TEXTURE texture;

    raster_texture_reset(&texture, V9X_D3D_RASTER_TEXFMT_ARGB1555,
                         V9X_D3D_RASTER_FILTER_POINT,
                         V9X_D3D_RASTER_BLEND_DECAL);
    texture.address = V9X_D3D_RASTER_ADDRESS_WRAP;
    RCHECK(v9x_d3d_raster_texture_valid(&texture) != 0);
    texture.address = 2ul;      /* D3DTADDRESS_MIRROR */
    RCHECK(v9x_d3d_raster_texture_valid(&texture) == 0);
    texture.address = 0ul;
    RCHECK(v9x_d3d_raster_texture_valid(&texture) == 0);
}

/*
 * Fill the whole target - guard margins included - with one colour, so a
 * blend has a known destination to read.
 *
 * The margins get it too, deliberately: they are checked afterwards against
 * the same value, so a blend that read or wrote outside the extent is still
 * caught.
 */
static void raster_fill(v9x_u16 colour)
{
    unsigned int index;

    for (index = 0u; index < RASTER_CELLS; ++index) {
        raster_cells[index] = colour;
    }
}

/*
 * One flat quad, with a colour and an alpha, so the blend tests read an
 * interior pixel rather than an edge.
 */
static int raster_blended_quad(const V9X_D3D_RASTER_TARGET *target,
                               const V9X_D3D_RASTER_ALPHA *alpha,
                               v9x_s32 red, v9x_s32 green, v9x_s32 blue,
                               v9x_s32 alpha_value)
{
    V9X_D3D_RASTER_VERTEX triangle[3];
    int ok;

    raster_vertex(&triangle[0], PX(4), PX(4), red, green, blue);
    raster_vertex(&triangle[1], PX(24), PX(4), red, green, blue);
    raster_vertex(&triangle[2], PX(4), PX(20), red, green, blue);
    triangle[0].alpha = alpha_value;
    triangle[1].alpha = alpha_value;
    triangle[2].alpha = alpha_value;
    ok = v9x_d3d_raster_triangle(target, 0, 0, alpha, 0, 0, triangle) != 0;

    raster_vertex(&triangle[0], PX(24), PX(4), red, green, blue);
    raster_vertex(&triangle[1], PX(24), PX(20), red, green, blue);
    raster_vertex(&triangle[2], PX(4), PX(20), red, green, blue);
    triangle[0].alpha = alpha_value;
    triangle[1].alpha = alpha_value;
    triangle[2].alpha = alpha_value;
    return ok &&
           v9x_d3d_raster_triangle(target, 0, 0, alpha, 0, 0, triangle) != 0;
}

/*
 * Opaque means opaque: ONE with ZERO writes the source and reads nothing.
 *
 * Drawn over a saturated destination rather than over black, because a blend
 * that ignored its factors and averaged would land halfway and a blend that
 * dropped the destination term entirely would not - only a full-strength
 * destination separates the two.
 */
static void test_alpha_one_zero_replaces(void)
{
    V9X_D3D_RASTER_TARGET target;
    V9X_D3D_RASTER_ALPHA alpha;

    raster_reset(&target);
    raster_fill(0xffffu);       /* white */
    alpha.src = V9X_D3D_RASTER_BLEND_SRC_ONE;
    alpha.dst = V9X_D3D_RASTER_BLEND_DST_ZERO;
    RCHECK(raster_blended_quad(&target, &alpha, 255l, 0l, 0l, 0l) != 0);

    /* Alpha zero and still fully red, because neither factor consults it. */
    RCHECK(raster_pixel(12u, 10u) == 0xf800u);
}

/*
 * A fully opaque SRCALPHA blend is exactly the source, not one level short.
 *
 * This is the test for the 255-to-256 weight correction, and the colour it
 * uses is chosen to make that correction observable. A saturated channel
 * cannot show it: 255 * 255 + 255 * 1 is 65280, which is 255 after the shift
 * either way, so red-over-white passes with the correction removed. A middling
 * channel over black does show it - 200 * 256 is 200 and 200 * 255 is 199 -
 * and 200 and 199 differ in the fifth bit of the red field, so the packed
 * pixel differs too.
 *
 * The error the correction prevents is one level per channel on everything
 * blended, which reads as a grey haze rather than as a bug.
 */
static void test_alpha_full_is_exact(void)
{
    V9X_D3D_RASTER_TARGET target;
    V9X_D3D_RASTER_ALPHA alpha;

    raster_reset(&target);
    raster_fill(0x0000u);       /* black, so the destination term is zero */
    alpha.src = V9X_D3D_RASTER_BLEND_SRC_SRCALPHA;
    alpha.dst = V9X_D3D_RASTER_BLEND_DST_INVSRCALPHA;
    RCHECK(raster_blended_quad(&target, &alpha, 200l, 200l, 200l, 255l) != 0);
    RCHECK(raster_pixel(12u, 10u) ==
           v9x_d3d_raster_rgb565(200l, 200l, 200l));

    /* And with a saturated source over white, where the two arithmetics agree
     * - stated so that a later reader does not "simplify" the case above. */
    raster_reset(&target);
    raster_fill(0xffffu);
    RCHECK(raster_blended_quad(&target, &alpha, 255l, 0l, 0l, 255l) != 0);
    RCHECK(raster_pixel(12u, 10u) == 0xf800u);
}

/*
 * A fully transparent one leaves the destination untouched.
 *
 * The other end of the same range, and the one that catches a weight computed
 * with the wrong sign: the pixel has to come back bit for bit, not merely
 * close.
 */
static void test_alpha_zero_keeps_destination(void)
{
    V9X_D3D_RASTER_TARGET target;
    V9X_D3D_RASTER_ALPHA alpha;

    raster_reset(&target);
    raster_fill(0x001fu);       /* blue */
    alpha.src = V9X_D3D_RASTER_BLEND_SRC_SRCALPHA;
    alpha.dst = V9X_D3D_RASTER_BLEND_DST_INVSRCALPHA;
    RCHECK(raster_blended_quad(&target, &alpha, 255l, 255l, 255l, 0l) != 0);
    RCHECK(raster_pixel(12u, 10u) == 0x001fu);
}

/*
 * Half alpha lands near the middle in both channels.
 *
 * The same case the guest probe draws - 0x80ff0000, half-alpha red, over a
 * blue destination - so a disagreement between this test and the probe is a
 * disagreement about the driver rather than about the arithmetic. Checked as
 * a window rather than an exact value because the destination's blue arrives
 * through a five-bit field and leaves through one.
 */
static void test_alpha_half_blends(void)
{
    V9X_D3D_RASTER_TARGET target;
    V9X_D3D_RASTER_ALPHA alpha;
    v9x_u16 value;

    raster_reset(&target);
    raster_fill(0x001fu);
    alpha.src = V9X_D3D_RASTER_BLEND_SRC_SRCALPHA;
    alpha.dst = V9X_D3D_RASTER_BLEND_DST_INVSRCALPHA;
    RCHECK(raster_blended_quad(&target, &alpha, 255l, 0l, 0l, 128l) != 0);

    value = raster_pixel(12u, 10u);
    RCHECK((value >> 11) >= 13u && (value >> 11) <= 18u);       /* red */
    RCHECK(((value >> 5) & 0x3fu) <= 2u);                       /* green */
    RCHECK((value & 0x1fu) >= 13u && (value & 0x1fu) <= 18u);   /* blue */
    raster_check_untouched_margins_value(0x001fu);
}

/*
 * Alpha is interpolated across the triangle, not taken from one vertex.
 *
 * Opaque at the left edge and transparent at the right, over a blue
 * destination: the row has to run from red to blue rather than being one
 * colour throughout. A flat-alpha engine passes every test above and fails
 * this one, which is why it exists - ALPHAGOURAUDBLEND is a separate claim
 * from ALPHAFLATBLEND and describe_caps publishes both.
 */
static void test_alpha_gouraud_varies(void)
{
    V9X_D3D_RASTER_TARGET target;
    V9X_D3D_RASTER_ALPHA alpha;
    V9X_D3D_RASTER_VERTEX triangle[3];
    unsigned int left_red;
    unsigned int right_red;
    unsigned int middle_red;

    raster_reset(&target);
    raster_fill(0x001fu);
    alpha.src = V9X_D3D_RASTER_BLEND_SRC_SRCALPHA;
    alpha.dst = V9X_D3D_RASTER_BLEND_DST_INVSRCALPHA;

    raster_vertex(&triangle[0], PX(4), PX(4), 255l, 0l, 0l);
    raster_vertex(&triangle[1], PX(28), PX(4), 255l, 0l, 0l);
    raster_vertex(&triangle[2], PX(4), PX(20), 255l, 0l, 0l);
    triangle[0].alpha = 255l;
    triangle[1].alpha = 0l;
    triangle[2].alpha = 255l;
    RCHECK(v9x_d3d_raster_triangle(&target, 0, 0, &alpha, 0, 0, triangle) != 0);

    left_red = (unsigned int)(raster_pixel(6u, 6u) >> 11);
    middle_red = (unsigned int)(raster_pixel(12u, 6u) >> 11);
    right_red = (unsigned int)(raster_pixel(20u, 6u) >> 11);
    RCHECK(left_red > middle_red);
    RCHECK(middle_red > right_red);
    RCHECK(left_red >= 24u);
}

/*
 * DESTCOLOR with ZERO multiplies the destination by the source, per channel.
 *
 * This is the lightmap pass, and the three ways an engine can get it wrong
 * are all distinguishable here rather than only two of them: over a magenta
 * destination, a driver that skipped the draw leaves magenta, one that drew
 * it opaque leaves the source colour, and only a real multiply lands on the
 * product. The probe's own BlendModulate cell cannot separate the first from
 * the third - it draws white, and white times anything is that thing - which
 * is why the arithmetic is pinned here.
 *
 * Green is zero in the destination, so the source's full-scale green has to
 * vanish: a per-channel factor is what this checks, not a scalar one taken
 * from any single channel.
 */
static void test_alpha_destcolor_multiplies(void)
{
    V9X_D3D_RASTER_TARGET target;
    V9X_D3D_RASTER_ALPHA alpha;

    raster_reset(&target);
    raster_fill(0xf81fu);       /* magenta: 255, 0, 255 after expansion */
    alpha.src = V9X_D3D_RASTER_BLEND_SRC_DESTCOLOR;
    alpha.dst = V9X_D3D_RASTER_BLEND_DST_ZERO;
    RCHECK(v9x_d3d_raster_alpha_valid(&alpha) != 0);
    RCHECK(raster_blended_quad(&target, &alpha, 128l, 255l, 64l, 0l) != 0);

    /* 128*255/255, 255*0/255, 64*255/255 - and the alpha above is zero to
     * say that neither factor consults it. */
    RCHECK(raster_pixel(12u, 10u) == v9x_d3d_raster_rgb565(128l, 0l, 64l));
    raster_check_untouched_margins_value(0xf81fu);
}

/*
 * A white multiply leaves the frame exactly as it was.
 *
 * The identity case, and the one the pass is for: a lightmap that lights
 * nothing must return the destination bit for bit, not one level darker. The
 * exact divide is what makes that true - 255 * c + 127 over 255 is c for
 * every c in range - and a shift-by-eight approximation fails this on almost
 * every channel value, which is the haze the ONE/SRCALPHA weight correction
 * already exists to avoid.
 */
static void test_alpha_destcolor_white_is_identity(void)
{
    V9X_D3D_RASTER_TARGET target;
    V9X_D3D_RASTER_ALPHA alpha;

    raster_reset(&target);
    raster_fill(0x18e3u);       /* the probe's own fill colour */
    alpha.src = V9X_D3D_RASTER_BLEND_SRC_DESTCOLOR;
    alpha.dst = V9X_D3D_RASTER_BLEND_DST_ZERO;
    RCHECK(raster_blended_quad(&target, &alpha, 255l, 255l, 255l, 255l) != 0);
    RCHECK(raster_pixel(12u, 10u) == 0x18e3u);

    /* And the probe's own pair, white over green, which has to stay green. */
    raster_reset(&target);
    raster_fill(0x07e0u);
    RCHECK(raster_blended_quad(&target, &alpha, 255l, 255l, 255l, 255l) != 0);
    RCHECK(raster_pixel(12u, 10u) == 0x07e0u);
}

/*
 * Factors outside the set are refused, not approximated.
 *
 * A driver that substituted the nearest factor it had would draw a plausible
 * wrong picture with nothing anywhere to say so. Until Phase 2 of the OpenGL
 * plan this test refused SRCCOLOR and a destination DESTCOLOR; both are in
 * the set now (`test_factor_*` below), and what is left outside it is zero,
 * D3D's two BOTH* shorthands and anything past them. d3d_soft.c keeps its
 * own check on the five pairs its caps advertise, so Direct3D still skips
 * and counts what it did before.
 */
static void test_alpha_refusals(void)
{
    V9X_D3D_RASTER_TARGET target;
    V9X_D3D_RASTER_ALPHA alpha;
    V9X_D3D_RASTER_VERTEX triangle[3];

    raster_reset(&target);
    raster_vertex(&triangle[0], PX(2), PX(2), 255l, 0l, 0l);
    raster_vertex(&triangle[1], PX(20), PX(2), 255l, 0l, 0l);
    raster_vertex(&triangle[2], PX(2), PX(18), 255l, 0l, 0l);

    alpha.src = V9X_D3D_RASTER_BLEND_SRC_ONE;
    alpha.dst = V9X_D3D_RASTER_BLEND_DST_ZERO;
    RCHECK(v9x_d3d_raster_alpha_valid(&alpha) != 0);
    RCHECK(v9x_d3d_raster_alpha_valid(0) == 0);

    /* Zero on either side. */
    alpha.src = 0ul;
    RCHECK(v9x_d3d_raster_alpha_valid(&alpha) == 0);
    RCHECK(v9x_d3d_raster_triangle(&target, 0, 0, &alpha, 0, 0, triangle) == 0);
    alpha.src = V9X_D3D_RASTER_BLEND_SRC_ONE;
    alpha.dst = 0ul;
    RCHECK(v9x_d3d_raster_alpha_valid(&alpha) == 0);
    RCHECK(v9x_d3d_raster_triangle(&target, 0, 0, &alpha, 0, 0, triangle) == 0);

    /* D3DBLEND_BOTHSRCALPHA and BOTHINVSRCALPHA, and the first past them. */
    alpha.dst = V9X_D3D_RASTER_BLEND_DST_ZERO;
    alpha.src = 12ul;
    RCHECK(v9x_d3d_raster_alpha_valid(&alpha) == 0);
    RCHECK(v9x_d3d_raster_triangle(&target, 0, 0, &alpha, 0, 0, triangle) == 0);
    alpha.src = 13ul;
    RCHECK(v9x_d3d_raster_alpha_valid(&alpha) == 0);
    alpha.src = 14ul;
    RCHECK(v9x_d3d_raster_alpha_valid(&alpha) == 0);
    alpha.src = V9X_D3D_RASTER_BLEND_SRC_ONE;
    alpha.dst = 12ul;
    RCHECK(v9x_d3d_raster_alpha_valid(&alpha) == 0);
    RCHECK(v9x_d3d_raster_triangle(&target, 0, 0, &alpha, 0, 0, triangle) == 0);

    /* The two the old test refused are accepted now. */
    alpha.src = V9X_D3D_RASTER_FACTOR_SRCCOLOR;
    alpha.dst = V9X_D3D_RASTER_BLEND_DST_ZERO;
    RCHECK(v9x_d3d_raster_alpha_valid(&alpha) != 0);
    alpha.src = V9X_D3D_RASTER_BLEND_SRC_SRCALPHA;
    alpha.dst = V9X_D3D_RASTER_FACTOR_DESTCOLOR;
    RCHECK(v9x_d3d_raster_alpha_valid(&alpha) != 0);

    /* Nothing was drawn by any refusal. */
    RCHECK(raster_pixel(4u, 4u) == RASTER_BACKGROUND);
}

/*
 * Quake's lightmap pair as OpenGL spells it, ZERO over SRC_COLOR: the
 * destination multiplied by the source, per channel, which is DESTCOLOR over
 * ZERO with the sides swapped. Same fill and source as the DESTCOLOR test,
 * so the two paths must agree to the pixel; the alpha is zero to say
 * neither factor consults it. Then INVSRCCOLOR: the destination by one
 * minus the source. Both failed before the general path existed (Phase 2 of
 * the OpenGL plan, 2026-09-26).
 */
static void test_factor_zero_srccolor_multiplies(void)
{
    V9X_D3D_RASTER_TARGET target;
    V9X_D3D_RASTER_ALPHA alpha;

    raster_reset(&target);
    raster_fill(0xf81fu);       /* magenta: 255, 0, 255 after expansion */
    alpha.src = V9X_D3D_RASTER_FACTOR_ZERO;
    alpha.dst = V9X_D3D_RASTER_FACTOR_SRCCOLOR;
    RCHECK(v9x_d3d_raster_alpha_valid(&alpha) != 0);
    RCHECK(raster_blended_quad(&target, &alpha, 128l, 255l, 64l, 0l) != 0);
    RCHECK(raster_pixel(12u, 10u) == v9x_d3d_raster_rgb565(128l, 0l, 64l));
    raster_check_untouched_margins_value(0xf81fu);

    /* White multiplies to the identity on this path too. */
    raster_reset(&target);
    raster_fill(0x18e3u);
    RCHECK(raster_blended_quad(&target, &alpha, 255l, 255l, 255l, 255l) != 0);
    RCHECK(raster_pixel(12u, 10u) == 0x18e3u);

    /* ZERO over INVSRCCOLOR: 255 * (255 - 128) / 255 on the blue channel,
     * nothing on the others. */
    raster_reset(&target);
    raster_fill(0xf81fu);
    alpha.dst = V9X_D3D_RASTER_FACTOR_INVSRCCOLOR;
    RCHECK(raster_blended_quad(&target, &alpha, 255l, 0l, 128l, 0l) != 0);
    RCHECK(raster_pixel(12u, 10u) == v9x_d3d_raster_rgb565(0l, 0l, 127l));
}

/*
 * ONE over ONE adds and saturates - Quake's additive pass - and SRCALPHA
 * over ONE adds a fraction of the source. The fill channels are ones that
 * survive the 565 round trip (99 and 101), so the sums are exact.
 */
static void test_factor_additive_pairs(void)
{
    V9X_D3D_RASTER_TARGET target;
    V9X_D3D_RASTER_ALPHA alpha;
    v9x_u16 fill = v9x_d3d_raster_rgb565(99l, 101l, 99l);

    raster_reset(&target);
    raster_fill(fill);
    alpha.src = V9X_D3D_RASTER_FACTOR_ONE;
    alpha.dst = V9X_D3D_RASTER_FACTOR_ONE;
    RCHECK(raster_blended_quad(&target, &alpha, 99l, 101l, 99l, 0l) != 0);
    RCHECK(raster_pixel(12u, 10u) == v9x_d3d_raster_rgb565(198l, 202l, 198l));
    raster_check_untouched_margins_value(fill);

    raster_reset(&target);
    raster_fill(fill);
    RCHECK(raster_blended_quad(&target, &alpha, 200l, 200l, 200l, 0l) != 0);
    RCHECK(raster_pixel(12u, 10u) == 0xffffu);      /* 299 saturates */

    /* SRCALPHA over ONE: white at alpha 128 adds 128 to each channel. */
    raster_reset(&target);
    raster_fill(0x0000u);
    alpha.src = V9X_D3D_RASTER_FACTOR_SRCALPHA;
    RCHECK(raster_blended_quad(&target, &alpha, 255l, 255l, 255l, 128l) != 0);
    RCHECK(raster_pixel(12u, 10u) == v9x_d3d_raster_rgb565(128l, 128l, 128l));
    raster_reset(&target);
    raster_fill(fill);
    RCHECK(raster_blended_quad(&target, &alpha, 255l, 255l, 255l, 128l) != 0);
    RCHECK(raster_pixel(12u, 10u) == v9x_d3d_raster_rgb565(227l, 229l, 227l));

    /* INVSRCALPHA over SRCALPHA, D3D's BOTHINVSRCALPHA spelled out: white at
     * alpha 64 over black is 191. */
    raster_reset(&target);
    raster_fill(0x0000u);
    alpha.src = V9X_D3D_RASTER_FACTOR_INVSRCALPHA;
    alpha.dst = V9X_D3D_RASTER_FACTOR_SRCALPHA;
    RCHECK(raster_blended_quad(&target, &alpha, 255l, 255l, 255l, 64l) != 0);
    RCHECK(raster_pixel(12u, 10u) == v9x_d3d_raster_rgb565(191l, 191l, 191l));
}

/*
 * INVDESTCOLOR on the source: white by one minus the destination inverts
 * it. And the three destination-alpha factors read as the header says on a
 * target without an alpha plane: DESTALPHA is ONE, INVDESTALPHA is ZERO,
 * SRCALPHASAT is ZERO.
 */
static void test_factor_destination_terms(void)
{
    V9X_D3D_RASTER_TARGET target;
    V9X_D3D_RASTER_ALPHA alpha;
    v9x_u16 fill = v9x_d3d_raster_rgb565(0l, 255l, 99l);

    raster_reset(&target);
    raster_fill(fill);
    alpha.src = V9X_D3D_RASTER_FACTOR_INVDESTCOLOR;
    alpha.dst = V9X_D3D_RASTER_FACTOR_ZERO;
    RCHECK(raster_blended_quad(&target, &alpha, 255l, 255l, 255l, 0l) != 0);
    RCHECK(raster_pixel(12u, 10u) == v9x_d3d_raster_rgb565(255l, 0l, 156l));

    /* DESTALPHA over ZERO replaces; ONE over INVDESTALPHA replaces. */
    raster_reset(&target);
    raster_fill(0xffffu);
    alpha.src = V9X_D3D_RASTER_FACTOR_DESTALPHA;
    RCHECK(raster_blended_quad(&target, &alpha, 99l, 101l, 99l, 0l) != 0);
    RCHECK(raster_pixel(12u, 10u) == v9x_d3d_raster_rgb565(99l, 101l, 99l));
    raster_reset(&target);
    raster_fill(0xffffu);
    alpha.src = V9X_D3D_RASTER_FACTOR_ONE;
    alpha.dst = V9X_D3D_RASTER_FACTOR_INVDESTALPHA;
    RCHECK(raster_blended_quad(&target, &alpha, 99l, 101l, 99l, 0l) != 0);
    RCHECK(raster_pixel(12u, 10u) == v9x_d3d_raster_rgb565(99l, 101l, 99l));

    /* SRCALPHASAT over ONE keeps the destination; so does ZERO over
     * DESTALPHA. */
    raster_reset(&target);
    raster_fill(fill);
    alpha.src = V9X_D3D_RASTER_FACTOR_SRCALPHASAT;
    alpha.dst = V9X_D3D_RASTER_FACTOR_ONE;
    RCHECK(raster_blended_quad(&target, &alpha, 255l, 255l, 255l, 255l) != 0);
    RCHECK(raster_pixel(12u, 10u) == fill);
    alpha.src = V9X_D3D_RASTER_FACTOR_ZERO;
    alpha.dst = V9X_D3D_RASTER_FACTOR_DESTALPHA;
    RCHECK(raster_blended_quad(&target, &alpha, 255l, 255l, 255l, 255l) != 0);
    RCHECK(raster_pixel(12u, 10u) == fill);
}

/*
 * XRGB1555 packing, against the same table the 565 packer is held to.
 *
 * The saturation cases matter more here than they look: a channel that wrapped
 * instead of saturating would put a bright speck at the end of every span, and
 * the two packers have to agree about that or a 5:5:5 desktop would show
 * artefacts a 5:6:5 one does not.
 */
static void test_xrgb1555_packing(void)
{
    RCHECK(v9x_d3d_raster_xrgb1555(0l, 0l, 0l) == 0x0000u);
    RCHECK(v9x_d3d_raster_xrgb1555(255l, 255l, 255l) == 0x7fffu);
    RCHECK(v9x_d3d_raster_xrgb1555(255l, 0l, 0l) == 0x7c00u);
    RCHECK(v9x_d3d_raster_xrgb1555(0l, 255l, 0l) == 0x03e0u);
    RCHECK(v9x_d3d_raster_xrgb1555(0l, 0l, 255l) == 0x001fu);
    RCHECK(v9x_d3d_raster_xrgb1555(300l, 300l, 300l) == 0x7fffu);
    RCHECK(v9x_d3d_raster_xrgb1555(-1l, -1l, -1l) == 0x0000u);

    /* The top bit is never set. A render target's fifteenth bit is not alpha
     * here and writing it would put a value on screen that a 5:5:5 scanout
     * ignores and a later read of the surface does not. */
    RCHECK((v9x_d3d_raster_xrgb1555(255l, 255l, 255l) & 0x8000u) == 0u);
}

/*
 * A draw into a 5:5:5 target lands in 5:5:5, and the same draw into a 5:6:5
 * target lands in 5:6:5.
 *
 * Green is what separates them: saturated green is 0x03E0 in 1555 and 0x07E0
 * in 565, and either value read as the other format is a different colour. So
 * a rasterizer that packed one layout unconditionally - which this one did
 * until the target carried a format - fails this whichever layout it chose.
 */
static void test_target_format_is_read(void)
{
    V9X_D3D_RASTER_TARGET target;
    V9X_D3D_RASTER_VERTEX triangle[3];

    raster_reset(&target);
    target.format = V9X_D3D_RASTER_PIXFMT_XRGB1555;
    raster_vertex(&triangle[0], PX(2), PX(2), 0l, 255l, 0l);
    raster_vertex(&triangle[1], PX(20), PX(2), 0l, 255l, 0l);
    raster_vertex(&triangle[2], PX(2), PX(18), 0l, 255l, 0l);
    RCHECK(v9x_d3d_raster_triangle(&target, 0, 0, 0, 0, 0, triangle) != 0);
    RCHECK(raster_pixel(5u, 5u) == 0x03e0u);

    raster_reset(&target);
    RCHECK(v9x_d3d_raster_triangle(&target, 0, 0, 0, 0, 0, triangle) != 0);
    RCHECK(raster_pixel(5u, 5u) == 0x07e0u);
    raster_check_untouched_margins();
}

/*
 * A blend reads the destination in the target's format too.
 *
 * Half-alpha red over a saturated green destination. Under 1555 the stored
 * green is 0x03E0; read as 565 that is a dim green of 15 levels out of 63
 * rather than a full one, so a blend that unpacked the wrong layout comes out
 * with about a quarter of the green it should have. The window is wide enough
 * to allow the rounding and far narrower than that difference.
 */
static void test_blend_reads_target_format(void)
{
    V9X_D3D_RASTER_TARGET target;
    V9X_D3D_RASTER_ALPHA alpha;
    v9x_u16 value;

    raster_reset(&target);
    target.format = V9X_D3D_RASTER_PIXFMT_XRGB1555;
    raster_fill(0x03e0u);       /* saturated green, in 1555 */
    alpha.src = V9X_D3D_RASTER_BLEND_SRC_SRCALPHA;
    alpha.dst = V9X_D3D_RASTER_BLEND_DST_INVSRCALPHA;
    RCHECK(raster_blended_quad(&target, &alpha, 255l, 0l, 0l, 128l) != 0);

    value = raster_pixel(12u, 10u);
    RCHECK((value >> 10) >= 13u && (value >> 10) <= 18u);        /* red */
    RCHECK(((value >> 5) & 0x1fu) >= 13u &&
           ((value >> 5) & 0x1fu) <= 18u);                       /* green */
    RCHECK((value & 0x1fu) <= 1u);                               /* blue */
}

/* An unknown target format is refused rather than guessed at. */
static void test_target_format_refusals(void)
{
    V9X_D3D_RASTER_TARGET target;

    raster_reset(&target);
    RCHECK(v9x_d3d_raster_target_valid(&target) != 0);
    target.format = V9X_D3D_RASTER_PIXFMT_XRGB1555;
    RCHECK(v9x_d3d_raster_target_valid(&target) != 0);
    target.format = 0ul;
    RCHECK(v9x_d3d_raster_target_valid(&target) == 0);
    target.format = 4ul;
    RCHECK(v9x_d3d_raster_target_valid(&target) == 0);
}

/*
 * XRGB8888: a 32 bpp desktop's render target
 * (docs\plans\32bpp-acceleration-and-3d.md, Phase 2).
 *
 * Its own buffer, laid out like the 16-bit one with the same guards, so a
 * span that wrote two-byte pixels into it - or four-byte pixels past the end
 * of a row - lands in a cell this file can name.
 */
#define RASTER32_BACKGROUND 0x89abcdeful

static v9x_u32 raster32_cells[RASTER_CELLS];

static void raster32_reset(V9X_D3D_RASTER_TARGET *target)
{
    unsigned int index;

    raster_reset(target);
    for (index = 0u; index < RASTER_CELLS; ++index) {
        raster32_cells[index] = RASTER32_BACKGROUND;
    }
    target->pixels = &raster32_cells[RASTER_GUARD];
    target->pitch = RASTER_STRIDE * 4ul;
    target->format = V9X_D3D_RASTER_PIXFMT_XRGB8888;
}

static v9x_u32 raster32_pixel(unsigned int x, unsigned int y)
{
    return raster32_cells[RASTER_GUARD + y * RASTER_STRIDE + x];
}

static void raster32_check_untouched_margins(void)
{
    unsigned int index;
    unsigned int y;
    unsigned int x;

    for (index = 0u; index < RASTER_GUARD; ++index) {
        RCHECK(raster32_cells[index] == RASTER32_BACKGROUND);
        RCHECK(raster32_cells[RASTER_CELLS - 1u - index] ==
               RASTER32_BACKGROUND);
    }
    for (y = 0u; y < RASTER_HEIGHT; ++y) {
        for (x = RASTER_WIDTH; x < RASTER_STRIDE; ++x) {
            RCHECK(raster32_pixel(x, y) == RASTER32_BACKGROUND);
        }
    }
}

static void test_xrgb8888_packing(void)
{
    RCHECK(v9x_d3d_raster_xrgb8888(0l, 0l, 0l) == 0x00000000ul);
    RCHECK(v9x_d3d_raster_xrgb8888(255l, 255l, 255l) == 0x00fffffful);
    RCHECK(v9x_d3d_raster_xrgb8888(0x12l, 0x34l, 0x56l) == 0x00123456ul);
    RCHECK(v9x_d3d_raster_xrgb8888(300l, -1l, 256l) == 0x00ff00fful);
}

/*
 * Every channel lands with all eight bits. A flat colour none of whose
 * channels is a multiple of eight or four would lose its low bits in either
 * 16-bit layout, so an 8888 target that was packed through one of them fails
 * here. The top byte is written as zero: X, not alpha.
 */
static void test_xrgb8888_flat_is_exact(void)
{
    V9X_D3D_RASTER_TARGET target;
    V9X_D3D_RASTER_VERTEX triangle[3];

    raster32_reset(&target);
    RCHECK(v9x_d3d_raster_target_valid(&target) != 0);
    raster_vertex(&triangle[0], PX(2), PX(2), 0x13l, 0x57l, 0x9bl);
    raster_vertex(&triangle[1], PX(20), PX(2), 0x13l, 0x57l, 0x9bl);
    raster_vertex(&triangle[2], PX(2), PX(18), 0x13l, 0x57l, 0x9bl);
    RCHECK(v9x_d3d_raster_triangle(&target, 0, 0, 0, 0, 0, triangle) != 0);
    RCHECK(raster32_pixel(5u, 5u) == 0x0013579bul);
    RCHECK(raster32_pixel(2u, 2u) == 0x0013579bul);
    /* Outside the triangle, untouched. */
    RCHECK(raster32_pixel(19u, 17u) == RASTER32_BACKGROUND);
    raster32_check_untouched_margins();
}

/* A 4-byte row has to fit in the pitch: the 16-bit pitch is not enough. */
static void test_xrgb8888_pitch(void)
{
    V9X_D3D_RASTER_TARGET target;

    raster32_reset(&target);
    target.pitch = RASTER_WIDTH * 4ul;
    RCHECK(v9x_d3d_raster_target_valid(&target) != 0);
    target.pitch = RASTER_WIDTH * 4ul - 1ul;
    RCHECK(v9x_d3d_raster_target_valid(&target) == 0);
    target.pitch = RASTER_WIDTH * 2ul;
    RCHECK(v9x_d3d_raster_target_valid(&target) == 0);
}

/*
 * A blend reads the destination as 8888. Half-alpha red over 0x0000FF00: a
 * blend that unpacked the low sixteen bits as 565 would read green as 7 of
 * 63 and blue as full, so blue is the tell.
 */
static void test_xrgb8888_blend_reads_destination(void)
{
    V9X_D3D_RASTER_TARGET target;
    V9X_D3D_RASTER_ALPHA alpha;
    unsigned int index;
    v9x_u32 value;

    raster32_reset(&target);
    for (index = 0u; index < RASTER_CELLS; ++index) {
        raster32_cells[index] = 0x0000ff00ul;
    }
    alpha.src = V9X_D3D_RASTER_BLEND_SRC_SRCALPHA;
    alpha.dst = V9X_D3D_RASTER_BLEND_DST_INVSRCALPHA;
    RCHECK(raster_blended_quad(&target, &alpha, 255l, 0l, 0l, 128l) != 0);

    value = raster32_pixel(12u, 10u);
    RCHECK(((value >> 16) & 0xfful) >= 126ul &&
           ((value >> 16) & 0xfful) <= 130ul);
    RCHECK(((value >> 8) & 0xfful) >= 125ul &&
           ((value >> 8) & 0xfful) <= 129ul);
    RCHECK((value & 0xfful) == 0ul);
}

/*
 * The colour mask keeps the unwritten channels' bytes, and the X byte with
 * them: a masked store changes only what it was asked to.
 */
static void test_xrgb8888_write_mask(void)
{
    V9X_D3D_RASTER_TARGET target;
    V9X_D3D_RASTER_VERTEX triangle[3];

    raster32_reset(&target);
    target.write_green = 0ul;
    raster_vertex(&triangle[0], PX(2), PX(2), 0x11l, 0x22l, 0x33l);
    raster_vertex(&triangle[1], PX(20), PX(2), 0x11l, 0x22l, 0x33l);
    raster_vertex(&triangle[2], PX(2), PX(18), 0x11l, 0x22l, 0x33l);
    RCHECK(v9x_d3d_raster_triangle(&target, 0, 0, 0, 0, 0, triangle) != 0);
    RCHECK(raster32_pixel(5u, 5u) == 0x8911cd33ul);
}

/*
 * ARGB4444 is decoded as 4444 and not as 1555.
 *
 * 0xF0F0 is opaque pure green in 4444. The same sixteen bits read as ARGB1555
 * are red 28 of 31, green 7 and blue 16 - strong red and blue with little
 * green - so the channel balance distinguishes a correct decode from a
 * misread format without predicting how either expands its bits. The probe
 * makes exactly this argument on the guest; this is the host half of it.
 */
static void test_texture_format_decode(void)
{
    V9X_D3D_RASTER_TARGET target;
    V9X_D3D_RASTER_TEXTURE texture;
    v9x_u16 value;
    unsigned int x;
    unsigned int y;

    raster_reset(&target);
    raster_texture_reset(&texture, V9X_D3D_RASTER_TEXFMT_ARGB4444,
                         V9X_D3D_RASTER_FILTER_POINT,
                         V9X_D3D_RASTER_BLEND_DECAL);
    for (y = 0u; y < RASTER_TEX_SIZE; ++y) {
        for (x = 0u; x < RASTER_TEX_SIZE; ++x) {
            raster_texel_set(x, y, 0xf0f0u);
        }
    }
    RCHECK(raster_textured_quad(&target, &texture, 255l, 255l, 255l) != 0);

    value = raster_pixel(16u, 12u);
    RCHECK((value >> 11) <= 1u);            /* red, 5 bits */
    RCHECK(((value >> 5) & 0x3fu) >= 60u);  /* green, 6 bits */
    RCHECK((value & 0x1fu) <= 1u);          /* blue, 5 bits */

    /* The same bits declared as 1555 must not produce that. */
    raster_reset(&target);
    texture.format = V9X_D3D_RASTER_TEXFMT_ARGB1555;
    RCHECK(raster_textured_quad(&target, &texture, 255l, 255l, 255l) != 0);
    value = raster_pixel(16u, 12u);
    RCHECK((value >> 11) >= 20u);
    RCHECK((value & 0x1fu) >= 10u);
    raster_texture_check_margins();
}

/*
 * RGB565 is decoded as 565, and not as either of the other two.
 *
 * 0x8400 is chosen because the three layouts disagree about it completely:
 * in 565 the top bit is red's high bit and bit 10 is green's, giving red 16 of
 * 31 and green 32 of 63 - a middling olive. In 1555 the top bit is alpha and
 * bit 10 is red's low bit, so the same word is red 1 of 31 and nothing else,
 * near black. In 4444 it is dark red with no green at all. Green is therefore
 * the channel that decides: only a 565 decode puts any there.
 *
 * The format matters beyond bit-shuffling. It is the display's own layout on
 * every target this driver serves, so it is what an application converting a
 * bitmap for a 16-bit screen hands over, and the S3D texture unit cannot
 * sample it - the software engine accepts a format the hardware path refuses.
 */
static void test_texture_format_decode_565(void)
{
    V9X_D3D_RASTER_TARGET target;
    V9X_D3D_RASTER_TEXTURE texture;
    v9x_u16 value;
    unsigned int x;
    unsigned int y;

    raster_reset(&target);
    raster_texture_reset(&texture, V9X_D3D_RASTER_TEXFMT_RGB565,
                         V9X_D3D_RASTER_FILTER_POINT,
                         V9X_D3D_RASTER_BLEND_DECAL);
    for (y = 0u; y < RASTER_TEX_SIZE; ++y) {
        for (x = 0u; x < RASTER_TEX_SIZE; ++x) {
            raster_texel_set(x, y, 0x8400u);
        }
    }
    RCHECK(raster_textured_quad(&target, &texture, 255l, 255l, 255l) != 0);

    /* Red 16/31 and green 32/63 as written, allowing a level either way for
     * the expansion to eight bits and back. */
    value = raster_pixel(16u, 12u);
    RCHECK((value >> 11) >= 15u && (value >> 11) <= 17u);
    RCHECK(((value >> 5) & 0x3fu) >= 31u && ((value >> 5) & 0x3fu) <= 33u);
    RCHECK((value & 0x1fu) == 0u);

    /* The same bits declared as 1555 are near black in every channel. */
    raster_reset(&target);
    texture.format = V9X_D3D_RASTER_TEXFMT_ARGB1555;
    RCHECK(raster_textured_quad(&target, &texture, 255l, 255l, 255l) != 0);
    value = raster_pixel(16u, 12u);
    RCHECK((value >> 11) <= 2u);
    RCHECK(((value >> 5) & 0x3fu) <= 2u);

    /* And declared as 4444, red without green. */
    raster_reset(&target);
    texture.format = V9X_D3D_RASTER_TEXFMT_ARGB4444;
    RCHECK(raster_textured_quad(&target, &texture, 255l, 255l, 255l) != 0);
    value = raster_pixel(16u, 12u);
    RCHECK(((value >> 5) & 0x3fu) == 0u);
    raster_texture_check_margins();
}

/*
 * ARGB8888 and XRGB8888: four bytes a texel, eight bits a channel.
 *
 * Until 2026-11-12 the sampler read every texel as a 16-bit word and the
 * software engine refused both formats, so V9XD32 T22's 32-bit textures drew
 * as untextured vertex colour - white - on the vbe package. 0x80FF4020 is
 * alpha 128, red 255, green 64, blue 32: on the 5:6:5 target red 31, green
 * 16, blue 4. Read as two 16-bit texels, as the old fetch would, it is
 * nothing like that.
 */
static v9x_u32 raster_texture_wide[RASTER_TEX_SIZE * RASTER_TEX_SIZE];

static void raster_texture_wide_reset(V9X_D3D_RASTER_TEXTURE *texture,
                                      v9x_u32 format, v9x_u32 word,
                                      v9x_u32 blend)
{
    unsigned int index;

    raster_texture_reset(texture, format, V9X_D3D_RASTER_FILTER_POINT,
                         blend);
    for (index = 0u; index < RASTER_TEX_SIZE * RASTER_TEX_SIZE; ++index) {
        raster_texture_wide[index] = word;
    }
    texture->pixels = raster_texture_wide;
    texture->pitch = RASTER_TEX_SIZE * 4ul;
}

static void test_texture_format_decode_8888(void)
{
    V9X_D3D_RASTER_TARGET target;
    V9X_D3D_RASTER_TEXTURE texture;
    v9x_u16 value;

    raster_reset(&target);
    raster_texture_wide_reset(&texture, V9X_D3D_RASTER_TEXFMT_ARGB8888,
                              0x80ff4020ul, V9X_D3D_RASTER_BLEND_DECAL);
    RCHECK(raster_textured_quad(&target, &texture, 255l, 255l, 255l) != 0);
    value = raster_pixel(16u, 12u);
    RCHECK((value >> 11) == 31u);
    RCHECK(((value >> 5) & 0x3fu) >= 15u && ((value >> 5) & 0x3fu) <= 17u);
    RCHECK((value & 0x1fu) >= 3u && (value & 0x1fu) <= 5u);

    /* XRGB8888 reads the same colour; the top byte is not alpha. */
    raster_reset(&target);
    raster_texture_wide_reset(&texture, V9X_D3D_RASTER_TEXFMT_XRGB8888,
                              0x80ff4020ul, V9X_D3D_RASTER_BLEND_DECAL);
    RCHECK(raster_textured_quad(&target, &texture, 255l, 255l, 255l) != 0);
    value = raster_pixel(16u, 12u);
    RCHECK((value >> 11) == 31u);
    RCHECK(((value >> 5) & 0x3fu) >= 15u && ((value >> 5) & 0x3fu) <= 17u);
}

/*
 * ARGB8888's alpha is eight bits; XRGB8888's is opaque. DECALALPHA over a
 * black vertex shows it: alpha 128 puts about half the red on the target,
 * XRGB8888 all of it.
 */
static void test_texture_alpha_8888(void)
{
    V9X_D3D_RASTER_TARGET target;
    V9X_D3D_RASTER_TEXTURE texture;
    v9x_u16 value;

    raster_reset(&target);
    raster_texture_wide_reset(&texture, V9X_D3D_RASTER_TEXFMT_ARGB8888,
                              0x80ff0000ul,
                              V9X_D3D_RASTER_BLEND_DECALALPHA);
    RCHECK(raster_textured_quad(&target, &texture, 0l, 0l, 0l) != 0);
    value = raster_pixel(16u, 12u);
    RCHECK((value >> 11) >= 15u && (value >> 11) <= 16u);

    raster_reset(&target);
    raster_texture_wide_reset(&texture, V9X_D3D_RASTER_TEXFMT_XRGB8888,
                              0x80ff0000ul,
                              V9X_D3D_RASTER_BLEND_DECALALPHA);
    RCHECK(raster_textured_quad(&target, &texture, 0l, 0l, 0l) != 0);
    value = raster_pixel(16u, 12u);
    RCHECK((value >> 11) == 31u);
}

/* A 32-bit texture's row is four bytes a texel: a pitch of two is refused. */
static void test_texture_pitch_8888(void)
{
    V9X_D3D_RASTER_TEXTURE texture;

    raster_texture_wide_reset(&texture, V9X_D3D_RASTER_TEXFMT_ARGB8888,
                              0ul, V9X_D3D_RASTER_BLEND_DECAL);
    RCHECK(v9x_d3d_raster_texture_valid(&texture) != 0);
    texture.pitch = RASTER_TEX_SIZE * 2ul;
    RCHECK(v9x_d3d_raster_texture_valid(&texture) == 0);
    texture.format = V9X_D3D_RASTER_TEXFMT_XRGB8888;
    RCHECK(v9x_d3d_raster_texture_valid(&texture) == 0);
    texture.pitch = RASTER_TEX_SIZE * 4ul;
    RCHECK(v9x_d3d_raster_texture_valid(&texture) != 0);
}

/*
 * Bilinear filtering produces texels that are not in the texture.
 *
 * A two-colour texture point-sampled can only ever put white or black on the
 * screen. If a middling grey appears anywhere along a row, something
 * interpolated - which is the whole claim, and it cannot be produced by
 * accident.
 */
static void test_texture_bilinear_blends(void)
{
    V9X_D3D_RASTER_TARGET target;
    V9X_D3D_RASTER_TEXTURE texture;
    unsigned int x;
    unsigned int y;
    unsigned int column;
    unsigned int between = 0u;

    raster_reset(&target);
    raster_texture_reset(&texture, V9X_D3D_RASTER_TEXFMT_ARGB1555,
                         V9X_D3D_RASTER_FILTER_POINT,
                         V9X_D3D_RASTER_BLEND_DECAL);
    for (y = 0u; y < RASTER_TEX_SIZE; ++y) {
        for (x = 0u; x < RASTER_TEX_SIZE; ++x) {
            raster_texel_set(x, y, (x & 1u) != 0u ? 0x0000u : 0x7fffu);
        }
    }

    RCHECK(raster_textured_quad(&target, &texture, 255l, 255l, 255l) != 0);
    for (column = 0u; column < RASTER_WIDTH; ++column) {
        unsigned int red = (unsigned int)(raster_pixel(column, 12u) >> 11);

        if (red > 2u && red < 29u) {
            ++between;
        }
    }
    RCHECK(between == 0u);

    raster_reset(&target);
    texture.filter = V9X_D3D_RASTER_FILTER_LINEAR;
    RCHECK(raster_textured_quad(&target, &texture, 255l, 255l, 255l) != 0);
    between = 0u;
    for (column = 0u; column < RASTER_WIDTH; ++column) {
        unsigned int red = (unsigned int)(raster_pixel(column, 12u) >> 11);

        if (red > 2u && red < 29u) {
            ++between;
        }
    }
    RCHECK(between >= 8u);
    raster_check_untouched_margins();
    raster_texture_check_margins();
}

/*
 * A uniform texture filtered bilinearly is exactly that texel, in every
 * format.
 *
 * Four identical texels with weights that sum to 65536 must come back as the
 * texel itself, with nothing left over from the rounding - so this asserts an
 * exact pixel rather than a range, and the expected channels are written out
 * by the replication rule rather than read back from the sampler: a 4-bit
 * field reaches eight bits as v * 17, so 0xa is 170, 0x5 is 85 and 0xc is 204.
 *
 * What the assertion can see is five or six bits, because that is what the
 * target stores. So it catches a channel taken from the wrong field, a wrong
 * shift, and a replication dropped entirely - 0xa reaching 160 instead of 170
 * lands a level low - but not the bottom bits of an eight-bit decode. Checked
 * by making each of those errors on purpose.
 *
 * ARGB4444 under the linear filter is the combination nothing else covers.
 * The corpus draws RGB565 textures, the two-colour bilinear test above uses
 * ARGB1555, and the format-decode tests point-sample. That gap opened when
 * the sampler stopped testing the format per texel and started carrying a
 * per-channel field descriptor instead: the decode is now the same code for
 * all three formats, so a format that no linear draw exercises is a format
 * whose descriptor nothing checks.
 */
static void test_texture_bilinear_uniform_formats(void)
{
    V9X_D3D_RASTER_TARGET target;
    V9X_D3D_RASTER_TEXTURE texture;
    unsigned int x;
    unsigned int y;

    raster_reset(&target);
    raster_texture_reset(&texture, V9X_D3D_RASTER_TEXFMT_ARGB4444,
                         V9X_D3D_RASTER_FILTER_LINEAR,
                         V9X_D3D_RASTER_BLEND_DECAL);
    for (y = 0u; y < RASTER_TEX_SIZE; ++y) {
        for (x = 0u; x < RASTER_TEX_SIZE; ++x) {
            raster_texel_set(x, y, 0x0a5cu);
        }
    }
    RCHECK(raster_textured_quad(&target, &texture, 255l, 255l, 255l) != 0);
    RCHECK(raster_pixel(16u, 12u) ==
           v9x_d3d_raster_rgb565(170l, 85l, 204l));

    /* RGB565's 6-bit green takes the other replication shift: 32 of 63
     * reaches 130, and red's 16 of 31 reaches 132. */
    raster_reset(&target);
    texture.format = V9X_D3D_RASTER_TEXFMT_RGB565;
    for (y = 0u; y < RASTER_TEX_SIZE; ++y) {
        for (x = 0u; x < RASTER_TEX_SIZE; ++x) {
            raster_texel_set(x, y, 0x8400u);
        }
    }
    RCHECK(raster_textured_quad(&target, &texture, 255l, 255l, 255l) != 0);
    RCHECK(raster_pixel(16u, 12u) == v9x_d3d_raster_rgb565(132l, 130l, 0l));

    /* And 1555, whose green is 5 bits where 565's is 6: 0x03e0 is green at
     * full scale, which must reach 255 and not 248. */
    raster_reset(&target);
    texture.format = V9X_D3D_RASTER_TEXFMT_ARGB1555;
    for (y = 0u; y < RASTER_TEX_SIZE; ++y) {
        for (x = 0u; x < RASTER_TEX_SIZE; ++x) {
            raster_texel_set(x, y, 0x03e0u);
        }
    }
    RCHECK(raster_textured_quad(&target, &texture, 255l, 255l, 255l) != 0);
    RCHECK(raster_pixel(16u, 12u) == v9x_d3d_raster_rgb565(0l, 255l, 0l));
    raster_check_untouched_margins();
    raster_texture_check_margins();
}

/*
 * Modulate scales the texel by the vertex colour; decal ignores it.
 *
 * The same white texture and the same half-bright red vertex, twice. Under
 * decal the result is the texel, unchanged - which is the case that catches a
 * modulate that was applied when it should not have been. Under modulate the
 * result is half-bright red, which catches the reverse.
 */
static void test_texture_blend_modes(void)
{
    V9X_D3D_RASTER_TARGET target;
    V9X_D3D_RASTER_TEXTURE texture;
    v9x_u16 value;
    unsigned int x;
    unsigned int y;

    raster_reset(&target);
    raster_texture_reset(&texture, V9X_D3D_RASTER_TEXFMT_ARGB1555,
                         V9X_D3D_RASTER_FILTER_POINT,
                         V9X_D3D_RASTER_BLEND_DECAL);
    for (y = 0u; y < RASTER_TEX_SIZE; ++y) {
        for (x = 0u; x < RASTER_TEX_SIZE; ++x) {
            raster_texel_set(x, y, 0x7fffu);
        }
    }

    RCHECK(raster_textured_quad(&target, &texture, 128l, 0l, 0l) != 0);
    RCHECK(raster_pixel(16u, 12u) == 0xffffu);

    raster_reset(&target);
    texture.blend = V9X_D3D_RASTER_BLEND_MODULATE;
    RCHECK(raster_textured_quad(&target, &texture, 128l, 0l, 0l) != 0);
    value = raster_pixel(16u, 12u);
    /* 128 of 255 in five bits is 16; one either side for the rounding in the
     * modulate and the pack. */
    RCHECK((value >> 11) >= 15u && (value >> 11) <= 17u);
    RCHECK(((value >> 5) & 0x3fu) == 0u);
    RCHECK((value & 0x1fu) == 0u);
    raster_check_untouched_margins();
    raster_texture_check_margins();
}

/*
 * The second texture unit (docs/specifications/cpu-rasterizer-contract.md,
 * "A second texture unit"). Unit 1 has its own 4x4 cells, so either unit's
 * texels can be set without touching the other's.
 */
static v9x_u16 raster_unit1_cells[RASTER_TEX_CELLS];
static v9x_u16 raster_saved_cells[RASTER_CELLS];

static void raster_unit1_reset(V9X_D3D_RASTER_TEXTURE *texture,
                               v9x_u32 format, v9x_u32 blend, v9x_u16 texel)
{
    unsigned int index;

    for (index = 0u; index < RASTER_TEX_CELLS; ++index) {
        raster_unit1_cells[index] = 0u;
    }
    for (index = 0u; index < RASTER_TEX_SIZE * RASTER_TEX_SIZE; ++index) {
        raster_unit1_cells[RASTER_TEX_GUARD + index] = texel;
    }
    texture->pixels = &raster_unit1_cells[RASTER_TEX_GUARD];
    texture->pitch = RASTER_TEX_SIZE * 2ul;
    texture->width = RASTER_TEX_SIZE;
    texture->height = RASTER_TEX_SIZE;
    texture->format = format;
    texture->filter = V9X_D3D_RASTER_FILTER_POINT;
    texture->blend = blend;
    texture->address = V9X_D3D_RASTER_ADDRESS_CLAMP;
    texture->alpha = V9X_D3D_RASTER_TEXALPHA_IGNORE;
    texture->mip = V9X_D3D_RASTER_MIP_NONE;
    texture->mip_count = 0ul;
    texture->mips = 0;
    texture->env_red = 0l;
    texture->env_green = 0l;
    texture->env_blue = 0l;
}

static void raster_texture_fill(v9x_u16 texel)
{
    unsigned int x;
    unsigned int y;

    for (y = 0u; y < RASTER_TEX_SIZE; ++y) {
        for (x = 0u; x < RASTER_TEX_SIZE; ++x) {
            raster_texel_set(x, y, texel);
        }
    }
}

/* The textured quad with both units, unit 1's coordinates (u1, v1) at
 * every vertex - constant across the quad - and the alpha test if any. */
static int raster_quad2(V9X_D3D_RASTER_TARGET *target,
                        const V9X_D3D_RASTER_TEXTURE *texture,
                        const V9X_D3D_RASTER_TEXTURE *texture1,
                        const V9X_D3D_RASTER_ALPHA_TEST *alpha_test,
                        v9x_s32 u1, v9x_s32 v1,
                        v9x_s32 red, v9x_s32 green, v9x_s32 blue)
{
    V9X_D3D_RASTER_VERTEX triangle[3];
    v9x_s32 edge = V9X_D3D_RASTER_TEXCOORD_ONE - 1l;
    unsigned int corner;
    int ok;

    raster_vertex(&triangle[0], PX(0), PX(0), red, green, blue);
    raster_vertex(&triangle[1], PX(RASTER_WIDTH), PX(0), red, green, blue);
    triangle[1].u = edge;
    raster_vertex(&triangle[2], PX(0), PX(RASTER_HEIGHT), red, green, blue);
    triangle[2].v = edge;
    for (corner = 0u; corner < 3u; ++corner) {
        triangle[corner].u1 = u1;
        triangle[corner].v1 = v1;
    }
    ok = v9x_d3d_raster_triangle2(target, 0, texture, texture1, 0,
                                  alpha_test, 0, triangle) != 0;

    raster_vertex(&triangle[0], PX(RASTER_WIDTH), PX(0), red, green, blue);
    triangle[0].u = edge;
    raster_vertex(&triangle[1], PX(RASTER_WIDTH), PX(RASTER_HEIGHT),
                  red, green, blue);
    triangle[1].u = edge;
    triangle[1].v = edge;
    raster_vertex(&triangle[2], PX(0), PX(RASTER_HEIGHT), red, green, blue);
    triangle[2].v = edge;
    for (corner = 0u; corner < 3u; ++corner) {
        triangle[corner].u1 = u1;
        triangle[corner].v1 = v1;
    }
    return ok && v9x_d3d_raster_triangle2(target, 0, texture, texture1, 0,
                                          alpha_test, 0, triangle) != 0;
}

/* Without a second texture the second unit's coordinates are not read,
 * whatever they hold, and every pixel is the one-unit path's. */
static void test_second_unit_absent_is_one_unit(void)
{
    V9X_D3D_RASTER_TARGET target;
    V9X_D3D_RASTER_TEXTURE texture;
    unsigned int index;
    int same = 1;

    raster_texture_reset(&texture, V9X_D3D_RASTER_TEXFMT_ARGB4444,
                         V9X_D3D_RASTER_FILTER_LINEAR,
                         V9X_D3D_RASTER_BLEND_MODULATE);
    raster_texel_set(0u, 0u, 0xf00fu);
    raster_texel_set(3u, 1u, 0x0f0fu);
    raster_texel_set(2u, 3u, 0x00ffu);
    texture.alpha = V9X_D3D_RASTER_TEXALPHA_MODULATE;

    raster_reset(&target);
    RCHECK(raster_textured_quad(&target, &texture, 200l, 150l, 90l) != 0);
    for (index = 0u; index < RASTER_CELLS; ++index) {
        raster_saved_cells[index] = raster_cells[index];
    }
    raster_reset(&target);
    RCHECK(raster_quad2(&target, &texture, 0, 0, -77l, 0x7fffffffl,
                        200l, 150l, 90l) != 0);
    for (index = 0u; index < RASTER_CELLS; ++index) {
        if (raster_cells[index] != raster_saved_cells[index]) {
            same = 0;
        }
    }
    RCHECK(same);
}

/*
 * Unit 1 combines with what unit 0 produced exactly as one unit combines
 * with a fragment of that colour: unit 0 REPLACEs a uniform texel, whose
 * 565 decode (16, 32, 16 -> 132, 130, 132) is then the colour unit 1
 * sees, so each of unit 1's ops must match the one-unit draw of the same
 * texture on a vertex of that colour, pixel for pixel.
 */
static void raster_check_against_one_unit(v9x_u32 format, v9x_u32 blend,
                                          v9x_u16 texel1,
                                          unsigned int line)
{
    V9X_D3D_RASTER_TARGET target;
    V9X_D3D_RASTER_TEXTURE texture;
    V9X_D3D_RASTER_TEXTURE texture1;
    unsigned int index;
    int same = 1;

    raster_unit1_reset(&texture1, format, blend, texel1);
    texture1.env_red = 40l;
    texture1.env_green = 220l;
    texture1.env_blue = 100l;
    raster_reset(&target);
    RCHECK(raster_quad2(&target, &texture1, 0, 0, 0l, 0l,
                        132l, 130l, 132l) != 0);
    for (index = 0u; index < RASTER_CELLS; ++index) {
        raster_saved_cells[index] = raster_cells[index];
    }

    raster_texture_reset(&texture, V9X_D3D_RASTER_TEXFMT_RGB565,
                         V9X_D3D_RASTER_FILTER_POINT,
                         V9X_D3D_RASTER_BLEND_DECAL);
    raster_texture_fill(0x8410u);
    raster_reset(&target);
    RCHECK(raster_quad2(&target, &texture, &texture1, 0, 0l, 0l,
                        7l, 250l, 31l) != 0);
    for (index = 0u; index < RASTER_CELLS; ++index) {
        if (raster_cells[index] != raster_saved_cells[index]) {
            same = 0;
        }
    }
    if (!same) {
        printf("FAIL %s:%u: unit 1 op %lu on format %lu differs from one "
               "unit\n", __FILE__, line, blend, format);
        ++raster_failures;
    }
}

static void test_second_unit_combines_after_the_first(void)
{
    raster_check_against_one_unit(V9X_D3D_RASTER_TEXFMT_RGB565,
                                  V9X_D3D_RASTER_BLEND_MODULATE, 0x8410u,
                                  __LINE__);
    raster_check_against_one_unit(V9X_D3D_RASTER_TEXFMT_RGB565,
                                  V9X_D3D_RASTER_BLEND_MODULATE, 0xffffu,
                                  __LINE__);
    raster_check_against_one_unit(V9X_D3D_RASTER_TEXFMT_RGB565,
                                  V9X_D3D_RASTER_BLEND_ENV, 0x4208u,
                                  __LINE__);
    raster_check_against_one_unit(V9X_D3D_RASTER_TEXFMT_RGB565,
                                  V9X_D3D_RASTER_BLEND_DECAL, 0xf81fu,
                                  __LINE__);
    raster_check_against_one_unit(V9X_D3D_RASTER_TEXFMT_ARGB4444,
                                  V9X_D3D_RASTER_BLEND_DECALALPHA, 0x8f40u,
                                  __LINE__);
}

/*
 * Alpha: unit 0's op, then unit 1's. Unit 0 REPLACEs a 4444 alpha of 8
 * (136); unit 1 MODULATEs another 136, giving (136 * 136 + 127) / 255 =
 * 73. A GREATER test at 72 keeps the quad and at 73 discards it. With unit
 * 1's alpha op IGNORE the 136 stands and 73 passes.
 */
static void test_second_unit_alpha_chains(void)
{
    V9X_D3D_RASTER_TARGET target;
    V9X_D3D_RASTER_TEXTURE texture;
    V9X_D3D_RASTER_TEXTURE texture1;
    V9X_D3D_RASTER_ALPHA_TEST test;

    raster_texture_reset(&texture, V9X_D3D_RASTER_TEXFMT_ARGB4444,
                         V9X_D3D_RASTER_FILTER_POINT,
                         V9X_D3D_RASTER_BLEND_DECAL);
    raster_texture_fill(0x8fffu);
    texture.alpha = V9X_D3D_RASTER_TEXALPHA_REPLACE;
    raster_unit1_reset(&texture1, V9X_D3D_RASTER_TEXFMT_ARGB4444,
                       V9X_D3D_RASTER_BLEND_MODULATE, 0x8fffu);
    texture1.alpha = V9X_D3D_RASTER_TEXALPHA_MODULATE;
    test.compare = V9X_D3D_RASTER_CMP_GREATER;

    test.reference = 72l;
    raster_reset(&target);
    RCHECK(raster_quad2(&target, &texture, &texture1, &test, 0l, 0l,
                        255l, 255l, 255l) != 0);
    RCHECK(raster_pixel(16u, 12u) != RASTER_BACKGROUND);

    test.reference = 73l;
    raster_reset(&target);
    RCHECK(raster_quad2(&target, &texture, &texture1, &test, 0l, 0l,
                        255l, 255l, 255l) != 0);
    RCHECK(raster_pixel(16u, 12u) == RASTER_BACKGROUND);

    texture1.alpha = V9X_D3D_RASTER_TEXALPHA_IGNORE;
    raster_reset(&target);
    RCHECK(raster_quad2(&target, &texture, &texture1, &test, 0l, 0l,
                        255l, 255l, 255l) != 0);
    RCHECK(raster_pixel(16u, 12u) != RASTER_BACKGROUND);
}

/*
 * Unit 1 samples at its own coordinates: unit 0 spans its texture across
 * the quad while unit 1's coordinate is held at a quarter or three
 * quarters of a texture whose left half is red and right half blue, and
 * REPLACE puts that one texel everywhere.
 */
static void test_second_unit_own_coordinates(void)
{
    V9X_D3D_RASTER_TARGET target;
    V9X_D3D_RASTER_TEXTURE texture;
    V9X_D3D_RASTER_TEXTURE texture1;
    unsigned int y;

    raster_texture_reset(&texture, V9X_D3D_RASTER_TEXFMT_RGB565,
                         V9X_D3D_RASTER_FILTER_POINT,
                         V9X_D3D_RASTER_BLEND_DECAL);
    raster_texture_fill(0x07e0u);
    raster_unit1_reset(&texture1, V9X_D3D_RASTER_TEXFMT_RGB565,
                       V9X_D3D_RASTER_BLEND_DECAL, 0xf800u);
    for (y = 0u; y < RASTER_TEX_SIZE; ++y) {
        raster_unit1_cells[RASTER_TEX_GUARD + y * RASTER_TEX_SIZE + 2u] =
            0x001fu;
        raster_unit1_cells[RASTER_TEX_GUARD + y * RASTER_TEX_SIZE + 3u] =
            0x001fu;
    }

    raster_reset(&target);
    RCHECK(raster_quad2(&target, &texture, &texture1, 0,
                        V9X_D3D_RASTER_TEXCOORD_ONE / 4l,
                        V9X_D3D_RASTER_TEXCOORD_ONE / 2l, 0l, 0l, 0l) != 0);
    RCHECK(raster_pixel(1u, 1u) == 0xf800u &&
           raster_pixel(30u, 22u) == 0xf800u);

    raster_reset(&target);
    RCHECK(raster_quad2(&target, &texture, &texture1, 0,
                        (V9X_D3D_RASTER_TEXCOORD_ONE / 4l) * 3l,
                        V9X_D3D_RASTER_TEXCOORD_ONE / 2l, 0l, 0l, 0l) != 0);
    RCHECK(raster_pixel(1u, 1u) == 0x001fu &&
           raster_pixel(30u, 22u) == 0x001fu);
    raster_check_untouched_margins();
}

/* With a second texture its coordinates are held to u's range, and a
 * second texture that fails validation refuses the triangle. */
static void test_second_unit_refusals(void)
{
    V9X_D3D_RASTER_TARGET target;
    V9X_D3D_RASTER_TEXTURE texture;
    V9X_D3D_RASTER_TEXTURE texture1;

    raster_texture_reset(&texture, V9X_D3D_RASTER_TEXFMT_RGB565,
                         V9X_D3D_RASTER_FILTER_POINT,
                         V9X_D3D_RASTER_BLEND_DECAL);
    raster_unit1_reset(&texture1, V9X_D3D_RASTER_TEXFMT_RGB565,
                       V9X_D3D_RASTER_BLEND_MODULATE, 0xffffu);

    raster_reset(&target);
    RCHECK(raster_quad2(&target, &texture, &texture1, 0, -1l, 0l,
                        255l, 255l, 255l) == 0);
    RCHECK(raster_quad2(&target, &texture, &texture1, 0, 0l,
                        V9X_D3D_RASTER_TEXCOORD_MAX + 1l,
                        255l, 255l, 255l) == 0);
    RCHECK(raster_pixel(16u, 12u) == RASTER_BACKGROUND);
    RCHECK(raster_quad2(&target, &texture, &texture1, 0,
                        V9X_D3D_RASTER_TEXCOORD_MAX, 0l,
                        255l, 255l, 255l) != 0);

    texture1.format = 9ul;
    raster_reset(&target);
    RCHECK(raster_quad2(&target, &texture, &texture1, 0, 0l, 0l,
                        255l, 255l, 255l) == 0);
    RCHECK(raster_pixel(16u, 12u) == RASTER_BACKGROUND);
    raster_check_untouched_margins();
}

/*
 * An unusable texture, or a coordinate outside the range, is refused - and
 * refusing draws nothing.
 *
 * Same discipline as the depth buffer's refusals: a null pointer means
 * untextured and must keep working, while a non-null one that cannot be
 * sampled must be refused rather than silently dropped.
 */
static void test_texture_refusals(void)
{
    V9X_D3D_RASTER_TARGET target;
    V9X_D3D_RASTER_TEXTURE texture;
    V9X_D3D_RASTER_VERTEX triangle[3];

    raster_reset(&target);
    raster_texture_reset(&texture, V9X_D3D_RASTER_TEXFMT_ARGB1555,
                         V9X_D3D_RASTER_FILTER_POINT,
                         V9X_D3D_RASTER_BLEND_DECAL);
    raster_texel_set(0u, 0u, 0x7fffu);

    raster_vertex(&triangle[0], PX(2), PX(2), 255l, 255l, 255l);
    raster_vertex(&triangle[1], PX(28), PX(2), 255l, 255l, 255l);
    raster_vertex(&triangle[2], PX(2), PX(20), 255l, 255l, 255l);

    texture.width = 6ul;

    texture.height = 6ul;
    RCHECK(v9x_d3d_raster_triangle(&target, 0, &texture, 0, 0, 0, triangle) == 0);
    RCHECK(raster_pixel(10u, 8u) == RASTER_BACKGROUND);

    raster_texture_reset(&texture, V9X_D3D_RASTER_TEXFMT_ARGB1555,
                         V9X_D3D_RASTER_FILTER_POINT,
                         V9X_D3D_RASTER_BLEND_DECAL);
    raster_texel_set(0u, 0u, 0x7fffu);
    triangle[1].u = V9X_D3D_RASTER_TEXCOORD_MAX + 1l;
    RCHECK(v9x_d3d_raster_triangle(&target, 0, &texture, 0, 0, 0, triangle) == 0);
    triangle[1].u = -1l;
    RCHECK(v9x_d3d_raster_triangle(&target, 0, &texture, 0, 0, 0, triangle) == 0);
    triangle[1].u = 0l;
    triangle[1].v = V9X_D3D_RASTER_TEXCOORD_MAX + 1l;
    RCHECK(v9x_d3d_raster_triangle(&target, 0, &texture, 0, 0, 0, triangle) == 0);
    triangle[1].v = 0l;
    RCHECK(raster_pixel(10u, 8u) == RASTER_BACKGROUND);

    /* Texel (0,0) covers the sampled point at these coordinates, and it is
     * white; the whole triangle takes it because every coordinate is zero. */
    RCHECK(v9x_d3d_raster_triangle(&target, 0, &texture, 0, 0, 0, triangle) != 0);
    RCHECK(raster_pixel(10u, 8u) == 0xffffu);
    raster_texture_check_margins();
}

static v9x_u32 raster_corpus_random(v9x_u32 *state)
{
    *state = *state * 1664525ul + 1013904223ul;
    return *state;
}

/* Frozen output from the pre-stepping rasterizer (f21d703). Each group has
 * 256 independently cleared triangles, including subpixel middle crossings,
 * flat edges, clipping, descending attributes and wide wrapped coordinates.
 * Hash all colour/depth cells, including row padding and outer guards. */
static void raster_check_rows_kept(unsigned int stride, unsigned int phase)
{
    unsigned int row;
    unsigned int x;

    for (row = 0u; row < RASTER_HEIGHT; ++row) {
        if (row % stride <= phase) {
            continue;
        }
        for (x = 0u; x < RASTER_WIDTH; ++x) {
            if (raster_pixel(x, row) != RASTER_BACKGROUND ||
                raster_depth_at(x, row) != 32768u) {
                RCHECK(!"a row of a later phase was written");
                return;
            }
        }
    }
}

/* Every stride draws the corpus in its phases, one after the other, and
 * must leave the same bytes as the whole triangle drawn once. */
static void raster_corpus_at_stride(unsigned int stride)
{
    static const v9x_u32 expected[8] = {
        198227654ul, 707242822ul, 2141481193ul, 3499734057ul,
        398047134ul, 1277391294ul, 306584495ul, 1414672431ul
    };
    unsigned int group;
    unsigned int phase;
    for (group = 0u; group < 8u; ++group) {
        v9x_u32 seed = 0x12345678ul;
        v9x_u32 hash = 2166136261ul;
        unsigned int draw;
        for (draw = 0u; draw < 256u; ++draw) {
            V9X_D3D_RASTER_TARGET target;
            V9X_D3D_RASTER_DEPTH depth;
            V9X_D3D_RASTER_TEXTURE texture;
            V9X_D3D_RASTER_ALPHA alpha;
            V9X_D3D_RASTER_VERTEX triangle[3];
            unsigned int i;
            raster_reset(&target);
            target.format = (group & 1u) ? V9X_D3D_RASTER_PIXFMT_XRGB1555 :
                                           V9X_D3D_RASTER_PIXFMT_RGB565;
            raster_depth_reset(&depth, (draw % 8u) + 1ul, (draw >> 3) & 1u, 32768u);
            raster_texture_reset(&texture, V9X_D3D_RASTER_TEXFMT_RGB565,
                (group & 2u) ? V9X_D3D_RASTER_FILTER_LINEAR : V9X_D3D_RASTER_FILTER_POINT,
                V9X_D3D_RASTER_BLEND_MODULATE);
            for (i = 0u; i < RASTER_TEX_SIZE * RASTER_TEX_SIZE; ++i) {
                raster_texture_cells[RASTER_TEX_GUARD + i] = (v9x_u16)(i * 4139u);
            }
            alpha.src = V9X_D3D_RASTER_BLEND_SRC_SRCALPHA;
            alpha.dst = V9X_D3D_RASTER_BLEND_DST_INVSRCALPHA;
            for (i = 0u; i < 3u; ++i) {
                triangle[i].x = (v9x_s32)(raster_corpus_random(&seed) % 768ul);
                triangle[i].y = (v9x_s32)(raster_corpus_random(&seed) % 576ul);
                triangle[i].z = (v9x_s32)(raster_corpus_random(&seed) & 65535ul);
                triangle[i].u = (v9x_s32)(raster_corpus_random(&seed) % (V9X_D3D_RASTER_TEXCOORD_MAX + 1ul));
                triangle[i].v = (v9x_s32)(raster_corpus_random(&seed) % (V9X_D3D_RASTER_TEXCOORD_MAX + 1ul));
                triangle[i].red = (v9x_s32)((raster_corpus_random(&seed) >> 16) & 255ul);
                triangle[i].green = (v9x_s32)((raster_corpus_random(&seed) >> 16) & 255ul);
                triangle[i].blue = (v9x_s32)((raster_corpus_random(&seed) >> 16) & 255ul);
                triangle[i].alpha = (v9x_s32)((raster_corpus_random(&seed) >> 16) & 255ul);
                /* Affine: the corpus is the record of the path every draw
                 * took before q existed, and this consumes no random. */
                triangle[i].q = V9X_D3D_RASTER_Q_ONE;
                triangle[i].fog = 255l;
            }
            if (draw % 4u == 0u) {
                triangle[1].y = triangle[0].y;
            }
            if (draw % 4u == 1u) {
                triangle[2].y = triangle[1].y;
            }
            for (phase = 0u; phase < stride; ++phase) {
                RCHECK(v9x_d3d_raster_triangle_rows(&target,
                    (group & 4u) ? &depth : 0, group >= 2u ? &texture : 0, 0,
                    group >= 6u ? &alpha : 0, 0, 0, 0ul, triangle, stride,
                    phase) != 0);
                raster_check_rows_kept(stride, phase);
            }
            for (i = 0u; i < RASTER_CELLS; ++i) {
                hash = (hash ^ (v9x_u32)raster_cells[i]) * 16777619ul;
                hash = (hash ^ (v9x_u32)raster_depth_cells[i]) * 16777619ul;
            }
            raster_check_untouched_margins();
            raster_texture_check_margins();
        }
        RCHECK(hash == expected[group]);
    }
}

static void test_edge_stepping_corpus(void)
{
    raster_corpus_at_stride(1u);
    raster_corpus_at_stride(2u);
    raster_corpus_at_stride(3u);
    raster_corpus_at_stride(4u);
}

/*
 * A texel's alpha replaces or modulates the vertex's, and the blend reads
 * the result.
 *
 * Over a blue target with SRCALPHA/INVSRCALPHA: a 1555 texel with its alpha
 * bit clear leaves the target blue under REPLACE, one with it set paints its
 * colour, and under IGNORE the same texture paints everything, since the
 * vertex alpha is 255. A 4444 texel with alpha 8 (136 of 255) under MODULATE
 * with vertex alpha 255 lands about half way. These failed before the
 * sampler decoded alpha (Phase 2 of the OpenGL plan, 2026-09-26).
 */
static void test_texture_alpha_replace_and_modulate(void)
{
    V9X_D3D_RASTER_TARGET target;
    V9X_D3D_RASTER_TEXTURE texture;
    V9X_D3D_RASTER_ALPHA alpha;
    V9X_D3D_RASTER_VERTEX triangle[3];
    v9x_u16 value;
    v9x_s32 edge = V9X_D3D_RASTER_TEXCOORD_ONE - 1l;

    alpha.src = V9X_D3D_RASTER_BLEND_SRC_SRCALPHA;
    alpha.dst = V9X_D3D_RASTER_BLEND_DST_INVSRCALPHA;

    /* REPLACE on 1555: (0,0) red with alpha clear, (3,3) red with alpha set. */
    raster_reset(&target);
    raster_fill(0x001fu);
    raster_texture_reset(&texture, V9X_D3D_RASTER_TEXFMT_ARGB1555,
                         V9X_D3D_RASTER_FILTER_POINT,
                         V9X_D3D_RASTER_BLEND_DECAL);
    texture.alpha = V9X_D3D_RASTER_TEXALPHA_REPLACE;
    raster_texel_set(0u, 0u, 0x7c00u);
    raster_texel_set(3u, 3u, 0xfc00u);
    raster_vertex(&triangle[0], PX(0), PX(0), 255l, 255l, 255l);
    raster_vertex(&triangle[1], PX(RASTER_WIDTH), PX(0), 255l, 255l, 255l);
    triangle[1].u = edge;
    raster_vertex(&triangle[2], PX(0), PX(RASTER_HEIGHT), 255l, 255l, 255l);
    triangle[2].v = edge;
    RCHECK(v9x_d3d_raster_triangle(&target, 0, &texture, &alpha, 0, 0, triangle) != 0);
    raster_vertex(&triangle[0], PX(RASTER_WIDTH), PX(0), 255l, 255l, 255l);
    triangle[0].u = edge;
    raster_vertex(&triangle[1], PX(RASTER_WIDTH), PX(RASTER_HEIGHT), 255l, 255l, 255l);
    triangle[1].u = edge;
    triangle[1].v = edge;
    raster_vertex(&triangle[2], PX(0), PX(RASTER_HEIGHT), 255l, 255l, 255l);
    triangle[2].v = edge;
    RCHECK(v9x_d3d_raster_triangle(&target, 0, &texture, &alpha, 0, 0, triangle) != 0);
    RCHECK(raster_pixel(2u, 2u) == 0x001fu);     /* alpha 0: still blue */
    RCHECK(raster_pixel(29u, 21u) == 0xf800u);   /* alpha 1: the texel */
    raster_check_untouched_margins_value(0x001fu);

    /* The same texture under IGNORE paints both corners: vertex alpha 255. */
    raster_reset(&target);
    raster_fill(0x001fu);
    texture.alpha = V9X_D3D_RASTER_TEXALPHA_IGNORE;
    RCHECK(raster_textured_quad(&target, &texture, 255l, 255l, 255l) != 0);
    RCHECK(raster_pixel(2u, 2u) == 0xf800u);

    /* MODULATE on 4444: alpha 8 of 15 is 136; vertex alpha 255; red 255. */
    raster_reset(&target);
    raster_fill(0x001fu);
    raster_texture_reset(&texture, V9X_D3D_RASTER_TEXFMT_ARGB4444,
                         V9X_D3D_RASTER_FILTER_POINT,
                         V9X_D3D_RASTER_BLEND_DECAL);
    texture.alpha = V9X_D3D_RASTER_TEXALPHA_MODULATE;
    raster_texel_set(0u, 0u, 0x8f00u);
    raster_vertex(&triangle[0], PX(0), PX(0), 255l, 255l, 255l);
    raster_vertex(&triangle[1], PX(RASTER_WIDTH), PX(0), 255l, 255l, 255l);
    triangle[1].u = edge;
    raster_vertex(&triangle[2], PX(0), PX(RASTER_HEIGHT), 255l, 255l, 255l);
    triangle[2].v = edge;
    RCHECK(v9x_d3d_raster_triangle(&target, 0, &texture, &alpha, 0, 0, triangle) != 0);
    value = raster_pixel(2u, 2u);
    RCHECK((value >> 11) >= 14u && (value >> 11) <= 19u);       /* red ~136 */
    RCHECK((value & 0x1fu) >= 12u && (value & 0x1fu) <= 17u);   /* blue ~119 */
}

/*
 * The four colour equations needed by the GL 1.1 texture environment.
 * REPLACE and MODULATE are the two legacy D3D paths. DECAL with texture
 * alpha lerps fragment blue toward texel red, while BLEND uses each texel
 * colour channel as the factor toward the environment colour. Alpha is an
 * independent operation and is covered immediately above.
 */
static void test_texture_colour_combine_ops(void)
{
    V9X_D3D_RASTER_TARGET target;
    V9X_D3D_RASTER_TEXTURE texture;
    v9x_u16 value;

    raster_reset(&target);
    raster_texture_reset(&texture, V9X_D3D_RASTER_TEXFMT_RGB565,
                         V9X_D3D_RASTER_FILTER_POINT,
                         V9X_D3D_RASTER_BLEND_DECAL);
    raster_texel_set(0u, 0u, 0xf800u);
    RCHECK(raster_textured_quad(&target, &texture, 0l, 0l, 255l) != 0);
    RCHECK(raster_pixel(2u, 2u) == 0xf800u);

    raster_reset(&target);
    texture.blend = V9X_D3D_RASTER_BLEND_MODULATE;
    RCHECK(raster_textured_quad(&target, &texture, 128l, 255l, 255l) != 0);
    RCHECK(raster_pixel(2u, 2u) == v9x_d3d_raster_rgb565(128l, 0l, 0l));

    raster_reset(&target);
    raster_texture_reset(&texture, V9X_D3D_RASTER_TEXFMT_ARGB4444,
                         V9X_D3D_RASTER_FILTER_POINT,
                         V9X_D3D_RASTER_BLEND_DECALALPHA);
    raster_texel_set(0u, 0u, 0x8f00u); /* alpha 136, red */
    RCHECK(raster_textured_quad(&target, &texture, 0l, 0l, 255l) != 0);
    value = raster_pixel(2u, 2u);
    RCHECK((value >> 11) >= 15u && (value >> 11) <= 18u);
    RCHECK((value & 0x1fu) >= 13u && (value & 0x1fu) <= 16u);

    raster_reset(&target);
    raster_texture_reset(&texture, V9X_D3D_RASTER_TEXFMT_RGB565,
                         V9X_D3D_RASTER_FILTER_POINT,
                         V9X_D3D_RASTER_BLEND_ENV);
    texture.env_red = 200l;
    texture.env_green = 210l;
    texture.env_blue = 220l;
    raster_texel_set(0u, 0u, 0xf800u); /* R factor 1, G/B factor 0 */
    RCHECK(raster_textured_quad(&target, &texture, 10l, 20l, 30l) != 0);
    RCHECK(raster_pixel(2u, 2u) == v9x_d3d_raster_rgb565(200l, 20l, 30l));

    texture.env_green = 256l;
    RCHECK(v9x_d3d_raster_texture_valid(&texture) == 0);
    texture.env_green = -1l;
    RCHECK(v9x_d3d_raster_texture_valid(&texture) == 0);
    texture.env_green = 210l;
    RCHECK(v9x_d3d_raster_texture_valid(&texture) != 0);
    texture.blend = 5ul;
    RCHECK(v9x_d3d_raster_texture_valid(&texture) == 0);
}

/* Two triangles over the middle of the target, white, at one alpha, with no
 * blend, an optional depth buffer and an optional alpha test. */
static int raster_alpha_tested_quad(const V9X_D3D_RASTER_TARGET *target,
                                    const V9X_D3D_RASTER_DEPTH *depth,
                                    const V9X_D3D_RASTER_ALPHA_TEST *test,
                                    v9x_s32 alpha_value)
{
    V9X_D3D_RASTER_VERTEX triangle[3];
    unsigned int corner;
    int ok;

    raster_vertex(&triangle[0], PX(4), PX(4), 255l, 255l, 255l);
    raster_vertex(&triangle[1], PX(24), PX(4), 255l, 255l, 255l);
    raster_vertex(&triangle[2], PX(4), PX(20), 255l, 255l, 255l);
    for (corner = 0u; corner < 3u; ++corner) {
        triangle[corner].alpha = alpha_value;
        triangle[corner].z = 30000l;
    }
    ok = v9x_d3d_raster_triangle(target, depth, 0, 0, test, 0, triangle) != 0;
    raster_vertex(&triangle[0], PX(24), PX(4), 255l, 255l, 255l);
    raster_vertex(&triangle[1], PX(24), PX(20), 255l, 255l, 255l);
    raster_vertex(&triangle[2], PX(4), PX(20), 255l, 255l, 255l);
    for (corner = 0u; corner < 3u; ++corner) {
        triangle[corner].alpha = alpha_value;
        triangle[corner].z = 30000l;
    }
    return ok && v9x_d3d_raster_triangle(target, depth, 0, 0, test, 0, triangle) != 0;
}

/*
 * The alpha test discards a fragment before it writes anything.
 *
 * GLQuake's setting, GREATER with a reference of 170 (0.666): alpha 100 is
 * discarded and the target keeps its background, alpha 200 passes and paints
 * white. With a depth buffer bound and writes on, the discarded fragment
 * must leave the depth cell alone as well - that is the order the pipeline
 * fixes, and a rasterizer that wrote depth first would punch a hole in
 * whatever was drawn behind a fence.
 */
static void test_alpha_test_gates_colour_and_depth(void)
{
    V9X_D3D_RASTER_TARGET target;
    V9X_D3D_RASTER_DEPTH depth;
    V9X_D3D_RASTER_ALPHA_TEST test;
    unsigned int index;

    test.compare = V9X_D3D_RASTER_CMP_GREATER;
    test.reference = 170l;

    raster_reset(&target);
    RCHECK(raster_alpha_tested_quad(&target, 0, &test, 100l) != 0);
    RCHECK(raster_pixel(12u, 10u) == RASTER_BACKGROUND);
    RCHECK(raster_alpha_tested_quad(&target, 0, &test, 200l) != 0);
    RCHECK(raster_pixel(12u, 10u) == 0xffffu);

    /* EQUAL at the reference itself, and ALWAYS/NEVER as the extremes. */
    raster_reset(&target);
    test.compare = V9X_D3D_RASTER_CMP_EQUAL;
    RCHECK(raster_alpha_tested_quad(&target, 0, &test, 170l) != 0);
    RCHECK(raster_pixel(12u, 10u) == 0xffffu);
    raster_reset(&target);
    test.compare = V9X_D3D_RASTER_CMP_NEVER;
    RCHECK(raster_alpha_tested_quad(&target, 0, &test, 255l) != 0);
    RCHECK(raster_pixel(12u, 10u) == RASTER_BACKGROUND);
    test.compare = V9X_D3D_RASTER_CMP_ALWAYS;
    RCHECK(raster_alpha_tested_quad(&target, 0, &test, 0l) != 0);
    RCHECK(raster_pixel(12u, 10u) == 0xffffu);

    /* Depth: a far buffer, LESSEQUAL with writes on, a fragment at 30000. */
    raster_reset(&target);
    for (index = 0u; index < RASTER_CELLS; ++index) {
        raster_depth_cells[index] = 0xffffu;
    }
    depth.pixels = &raster_depth_cells[RASTER_GUARD];
    depth.pitch = RASTER_STRIDE * 2ul;
    depth.compare = V9X_D3D_RASTER_CMP_LESSEQUAL;
    depth.write = 1ul;
    test.compare = V9X_D3D_RASTER_CMP_GREATER;
    test.reference = 170l;
    RCHECK(raster_alpha_tested_quad(&target, &depth, &test, 100l) != 0);
    RCHECK(raster_pixel(12u, 10u) == RASTER_BACKGROUND);
    RCHECK(raster_depth_cells[RASTER_GUARD + 10u * RASTER_STRIDE + 12u] == 0xffffu);
    RCHECK(raster_alpha_tested_quad(&target, &depth, &test, 200l) != 0);
    RCHECK(raster_pixel(12u, 10u) == 0xffffu);
    RCHECK(raster_depth_cells[RASTER_GUARD + 10u * RASTER_STRIDE + 12u] == 30000u);
}

static void test_alpha_test_refusals(void)
{
    V9X_D3D_RASTER_TARGET target;
    V9X_D3D_RASTER_ALPHA_TEST test;

    raster_reset(&target);
    test.compare = 0ul;
    test.reference = 10l;
    RCHECK(v9x_d3d_raster_alpha_test_valid(&test) == 0);
    RCHECK(raster_alpha_tested_quad(&target, 0, &test, 255l) == 0);
    test.compare = 9ul;
    RCHECK(v9x_d3d_raster_alpha_test_valid(&test) == 0);
    test.compare = V9X_D3D_RASTER_CMP_GREATER;
    test.reference = 256l;
    RCHECK(v9x_d3d_raster_alpha_test_valid(&test) == 0);
    test.reference = -1l;
    RCHECK(v9x_d3d_raster_alpha_test_valid(&test) == 0);
    RCHECK(v9x_d3d_raster_alpha_test_valid(0) == 0);
    test.reference = 0l;
    RCHECK(v9x_d3d_raster_alpha_test_valid(&test) != 0);
    RCHECK(raster_pixel(12u, 10u) == RASTER_BACKGROUND);
}

/*
 * The scissor: nothing outside the rectangle is touched, colour or depth,
 * and the rectangle's edges are half-open. Quake 2's glScissor. The white
 * quad covers 4..24 x 4..20; the scissor 8..20 x 6..14 sits inside it, so
 * every pixel the quad would have painted outside the scissor must still
 * be background, and the ones on the far edges must not. An empty
 * rectangle draws nothing. These failed before the entry and the span read
 * the rectangle (Phase 2 of the OpenGL plan, 2026-09-26).
 */
static void test_scissor_clips_colour_and_depth(void)
{
    V9X_D3D_RASTER_TARGET target;
    V9X_D3D_RASTER_DEPTH depth;
    unsigned int index;

    raster_reset(&target);
    for (index = 0u; index < RASTER_CELLS; ++index) {
        raster_depth_cells[index] = 0xffffu;
    }
    depth.pixels = &raster_depth_cells[RASTER_GUARD];
    depth.pitch = RASTER_STRIDE * 2ul;
    depth.compare = V9X_D3D_RASTER_CMP_LESSEQUAL;
    depth.write = 1ul;
    target.clip_left = 8ul;
    target.clip_top = 6ul;
    target.clip_right = 20ul;
    target.clip_bottom = 14ul;
    RCHECK(v9x_d3d_raster_target_valid(&target) != 0);
    RCHECK(raster_alpha_tested_quad(&target, &depth, 0, 255l) != 0);

    /* Inside. */
    RCHECK(raster_pixel(12u, 10u) == 0xffffu);
    RCHECK(raster_pixel(8u, 6u) == 0xffffu);
    RCHECK(raster_pixel(19u, 13u) == 0xffffu);
    RCHECK(raster_depth_cells[RASTER_GUARD + 10u * RASTER_STRIDE + 12u] == 30000u);
    /* Outside, though inside the quad. */
    RCHECK(raster_pixel(7u, 6u) == RASTER_BACKGROUND);
    RCHECK(raster_pixel(8u, 5u) == RASTER_BACKGROUND);
    RCHECK(raster_pixel(20u, 13u) == RASTER_BACKGROUND);
    RCHECK(raster_pixel(19u, 14u) == RASTER_BACKGROUND);
    RCHECK(raster_pixel(5u, 5u) == RASTER_BACKGROUND);
    RCHECK(raster_pixel(22u, 18u) == RASTER_BACKGROUND);
    RCHECK(raster_depth_cells[RASTER_GUARD + 5u * RASTER_STRIDE + 5u] == 0xffffu);
    RCHECK(raster_depth_cells[RASTER_GUARD + 13u * RASTER_STRIDE + 20u] == 0xffffu);

    /* Empty. */
    raster_reset(&target);
    target.clip_left = 10ul;
    target.clip_top = 10ul;
    target.clip_right = 10ul;
    target.clip_bottom = 12ul;
    RCHECK(v9x_d3d_raster_target_valid(&target) != 0);
    RCHECK(raster_alpha_tested_quad(&target, 0, 0, 255l) != 0);
    RCHECK(raster_pixel(12u, 10u) == RASTER_BACKGROUND);
    RCHECK(raster_pixel(10u, 10u) == RASTER_BACKGROUND);

    /* Inverted or outside the target: refused. */
    raster_reset(&target);
    target.clip_left = 12ul;
    target.clip_right = 8ul;
    RCHECK(v9x_d3d_raster_target_valid(&target) == 0);
    RCHECK(raster_alpha_tested_quad(&target, 0, 0, 255l) == 0);
    raster_reset(&target);
    target.clip_bottom = RASTER_HEIGHT + 1ul;
    RCHECK(v9x_d3d_raster_target_valid(&target) == 0);
    raster_reset(&target);
    target.clip_right = RASTER_WIDTH + 1ul;
    RCHECK(v9x_d3d_raster_target_valid(&target) == 0);
    RCHECK(raster_pixel(12u, 10u) == RASTER_BACKGROUND);
}

/*
 * The colour mask keeps the channels the target does not write, on both
 * pixel layouts and on every store path - plain, the legacy blend and the
 * general blend - and a draw with every channel masked still writes depth.
 */
static void test_colour_mask_keeps_channels(void)
{
    V9X_D3D_RASTER_TARGET target;
    V9X_D3D_RASTER_DEPTH depth;
    V9X_D3D_RASTER_ALPHA alpha;
    unsigned int index;
    v9x_u16 fill = v9x_d3d_raster_rgb565(99l, 101l, 99l);

    /* White with green masked over black: magenta. */
    raster_reset(&target);
    raster_fill(0x0000u);
    target.write_green = 0ul;
    RCHECK(raster_alpha_tested_quad(&target, 0, 0, 255l) != 0);
    RCHECK(raster_pixel(12u, 10u) == 0xf81fu);
    raster_check_untouched_margins_value(0x0000u);

    /* The same on XRGB1555 with red masked, over a fill with the unused top
     * bit set, which the masked store must keep. */
    raster_reset(&target);
    raster_fill(0x8000u);
    target.format = V9X_D3D_RASTER_PIXFMT_XRGB1555;
    target.write_red = 0ul;
    RCHECK(raster_alpha_tested_quad(&target, 0, 0, 255l) != 0);
    RCHECK(raster_pixel(12u, 10u) == 0x83ffu);

    /* Every channel masked: colour untouched, depth written. */
    raster_reset(&target);
    for (index = 0u; index < RASTER_CELLS; ++index) {
        raster_depth_cells[index] = 0xffffu;
    }
    depth.pixels = &raster_depth_cells[RASTER_GUARD];
    depth.pitch = RASTER_STRIDE * 2ul;
    depth.compare = V9X_D3D_RASTER_CMP_LESSEQUAL;
    depth.write = 1ul;
    target.write_red = 0ul;
    target.write_green = 0ul;
    target.write_blue = 0ul;
    RCHECK(raster_alpha_tested_quad(&target, &depth, 0, 255l) != 0);
    RCHECK(raster_pixel(12u, 10u) == RASTER_BACKGROUND);
    RCHECK(raster_depth_cells[RASTER_GUARD + 10u * RASTER_STRIDE + 12u] == 30000u);

    /* The legacy blend path: opaque white, SRCALPHA over INVSRCALPHA, blue
     * masked, over black. */
    raster_reset(&target);
    raster_fill(0x0000u);
    target.write_blue = 0ul;
    alpha.src = V9X_D3D_RASTER_BLEND_SRC_SRCALPHA;
    alpha.dst = V9X_D3D_RASTER_BLEND_DST_INVSRCALPHA;
    RCHECK(raster_blended_quad(&target, &alpha, 255l, 255l, 255l, 255l) != 0);
    RCHECK(raster_pixel(12u, 10u) == 0xffe0u);

    /* The general blend path: ONE over ONE with red masked. */
    raster_reset(&target);
    raster_fill(fill);
    target.write_red = 0ul;
    alpha.src = V9X_D3D_RASTER_FACTOR_ONE;
    alpha.dst = V9X_D3D_RASTER_FACTOR_ONE;
    RCHECK(raster_blended_quad(&target, &alpha, 99l, 101l, 99l, 0l) != 0);
    RCHECK(raster_pixel(12u, 10u) == v9x_d3d_raster_rgb565(99l, 202l, 198l));
}

/*
 * A quad over the whole target with u running 0..1 left to right, v zero,
 * and q running from `near_q` on the left edge to `far_q` on the right -
 * the top scanline of a floor seen at an angle.
 */
static int raster_perspective_quad(const V9X_D3D_RASTER_TARGET *target,
                                   const V9X_D3D_RASTER_TEXTURE *texture,
                                   v9x_s32 near_q, v9x_s32 far_q)
{
    V9X_D3D_RASTER_VERTEX triangle[3];
    v9x_s32 edge = V9X_D3D_RASTER_TEXCOORD_ONE - 1l;
    int ok;

    raster_vertex(&triangle[0], PX(0), PX(0), 255l, 255l, 255l);
    triangle[0].q = near_q;
    raster_vertex(&triangle[1], PX(RASTER_WIDTH), PX(0), 255l, 255l, 255l);
    triangle[1].u = edge;
    triangle[1].q = far_q;
    raster_vertex(&triangle[2], PX(0), PX(RASTER_HEIGHT), 255l, 255l, 255l);
    triangle[2].q = near_q;
    ok = v9x_d3d_raster_triangle(target, 0, texture, 0, 0, 0, triangle) != 0;

    raster_vertex(&triangle[0], PX(RASTER_WIDTH), PX(0), 255l, 255l, 255l);
    triangle[0].u = edge;
    triangle[0].q = far_q;
    raster_vertex(&triangle[1], PX(RASTER_WIDTH), PX(RASTER_HEIGHT),
                  255l, 255l, 255l);
    triangle[1].u = edge;
    triangle[1].q = far_q;
    raster_vertex(&triangle[2], PX(0), PX(RASTER_HEIGHT), 255l, 255l, 255l);
    triangle[2].q = near_q;
    return ok &&
           v9x_d3d_raster_triangle(target, 0, texture, 0, 0, 0, triangle) != 0;
}

/* A 4x4 point-sampled CLAMP texture whose columns are red, green, blue and
 * white, every row the same. */
static void raster_column_texture(V9X_D3D_RASTER_TEXTURE *texture)
{
    unsigned int row;

    raster_texture_reset(texture, V9X_D3D_RASTER_TEXFMT_RGB565,
                         V9X_D3D_RASTER_FILTER_POINT,
                         V9X_D3D_RASTER_BLEND_DECAL);
    for (row = 0u; row < 4u; ++row) {
        raster_texel_set(0u, row, 0xf800u);
        raster_texel_set(1u, row, 0x07e0u);
        raster_texel_set(2u, row, 0x001fu);
        raster_texel_set(3u, row, 0xffffu);
    }
}

/*
 * Texture coordinates are perspective-correct when q varies.
 *
 * With q falling from 1 on the left edge to 1/4 on the right, the correct
 * coordinate at fraction t across the target is t / (4 - 3t): 0.21 at the
 * middle pixel (column 16, t = 0.516) and 0.45 at column 24 (t = 0.766).
 * Point-sampled from four columns those are texel 0 and texel 1 - red and
 * green - where an affine interpolator lands on texel 2 and 3, blue and
 * white. Both ends agree either way. This failed before the entry, the
 * edges and the spans carried q (Phase 2 of the OpenGL plan, 2026-09-26).
 */
static void test_perspective_divides_texture_coordinates(void)
{
    V9X_D3D_RASTER_TARGET target;
    V9X_D3D_RASTER_TEXTURE texture;

    raster_reset(&target);
    raster_column_texture(&texture);
    RCHECK(raster_perspective_quad(&target, &texture, V9X_D3D_RASTER_Q_ONE,
                                   V9X_D3D_RASTER_Q_ONE / 4l) != 0);
    RCHECK(raster_pixel(1u, 10u) == 0xf800u);
    RCHECK(raster_pixel(16u, 10u) == 0xf800u);   /* affine: 0x001f */
    RCHECK(raster_pixel(24u, 10u) == 0x07e0u);   /* affine: 0xffff */
    RCHECK(raster_pixel(30u, 10u) == 0xffffu);
    /* The two triangles agree across their shared diagonal: the same
     * column on the top and bottom rows. */
    RCHECK(raster_pixel(16u, 1u) == raster_pixel(16u, 22u));
    RCHECK(raster_pixel(24u, 1u) == raster_pixel(24u, 22u));
    raster_check_untouched_margins();

    /* q rising left to right instead, 1/4 to 1: the coordinate is
     * 4t / (1 + 3t), 0.33 at column 3 (t = 0.109), 0.63 at column 9
     * (t = 0.297) and 0.81 at column 16 - texels 1, 2 and 3, where affine
     * lands on 0, 1 and 2. The texture is stretched at the far end and
     * compressed at the near one, the opposite of the draw above. Columns
     * 3 and 9 sit a third of a texel clear of a boundary, so they measure
     * the correction; column 2 (t = 0.078) is 0.2532, which is 1.013
     * texels - 200 units of 16.16 above the boundary against an arithmetic
     * error the divide's comment bounds under eight - so it measures the
     * divide itself. It caught a wrong cross-term shift on the first run. */
    raster_reset(&target);
    RCHECK(raster_perspective_quad(&target, &texture,
                                   V9X_D3D_RASTER_Q_ONE / 4l,
                                   V9X_D3D_RASTER_Q_ONE) != 0);
    RCHECK(raster_pixel(2u, 10u) == 0x07e0u);    /* affine: 0xf800 */
    RCHECK(raster_pixel(3u, 10u) == 0x07e0u);    /* affine: 0xf800 */
    RCHECK(raster_pixel(9u, 10u) == 0x001fu);    /* affine: 0x07e0 */
    RCHECK(raster_pixel(16u, 10u) == 0xffffu);   /* affine: 0x001f */
    RCHECK(raster_pixel(30u, 10u) == 0xffffu);
}

/*
 * Three equal q, whatever the value, are the affine draw, bit for bit -
 * the path every earlier test took - so the whole target is compared, and
 * the middle pixel is blue as an affine interpolator makes it.
 */
static void test_perspective_equal_q_is_affine(void)
{
    static v9x_u16 affine[RASTER_CELLS];
    V9X_D3D_RASTER_TARGET target;
    V9X_D3D_RASTER_TEXTURE texture;
    unsigned int index;
    int same = 1;

    raster_reset(&target);
    raster_column_texture(&texture);
    RCHECK(raster_perspective_quad(&target, &texture, V9X_D3D_RASTER_Q_ONE,
                                   V9X_D3D_RASTER_Q_ONE) != 0);
    RCHECK(raster_pixel(16u, 10u) == 0x001fu);
    for (index = 0u; index < RASTER_CELLS; ++index) {
        affine[index] = raster_cells[index];
    }

    raster_reset(&target);
    RCHECK(raster_perspective_quad(&target, &texture,
                                   V9X_D3D_RASTER_Q_ONE / 4l,
                                   V9X_D3D_RASTER_Q_ONE / 4l) != 0);
    for (index = 0u; index < RASTER_CELLS; ++index) {
        if (raster_cells[index] != affine[index]) {
            same = 0;
        }
    }
    RCHECK(same != 0);

    raster_reset(&target);
    RCHECK(raster_perspective_quad(&target, &texture, 1l, 1l) != 0);
    same = 1;
    for (index = 0u; index < RASTER_CELLS; ++index) {
        if (raster_cells[index] != affine[index]) {
            same = 0;
        }
    }
    RCHECK(same != 0);
}

static void test_perspective_refusals(void)
{
    V9X_D3D_RASTER_TARGET target;
    V9X_D3D_RASTER_TEXTURE texture;

    raster_reset(&target);
    raster_column_texture(&texture);
    RCHECK(raster_perspective_quad(&target, &texture, 0l,
                                   V9X_D3D_RASTER_Q_ONE) == 0);
    RCHECK(raster_perspective_quad(&target, &texture, V9X_D3D_RASTER_Q_ONE,
                                   V9X_D3D_RASTER_Q_ONE + 1l) == 0);
    RCHECK(raster_perspective_quad(&target, &texture, -1l,
                                   V9X_D3D_RASTER_Q_ONE) == 0);
    RCHECK(raster_pixel(16u, 10u) == RASTER_BACKGROUND);
}

/*
 * Two triangles that share an edge cover each pixel along it exactly once.
 *
 * The contract's coverage rule (docs/specifications/cpu-rasterizer-contract.md):
 * a centre exactly on a left edge is inside, exactly on a right edge it is
 * not. A square from 4 to 20 split on its anti-diagonal, x + y = 24, puts
 * the centre of pixel (11, 12) - (11.5, 12.5) - exactly on that edge, so it
 * is the right edge of the upper-left triangle and the left edge of the
 * lower-right one. Blended white at alpha 128 over black - weight 129 of
 * 256 on the legacy path - one pass gives 128 per channel and two would
 * give 191; the pixel must read 128, the same as a pixel well inside
 * either triangle. This is the test the contract listed as owed.
 */
static void test_shared_edge_pixels_drawn_once(void)
{
    V9X_D3D_RASTER_TARGET target;
    V9X_D3D_RASTER_ALPHA alpha;
    V9X_D3D_RASTER_VERTEX triangle[3];
    unsigned int corner;
    v9x_u16 once = v9x_d3d_raster_rgb565(128l, 128l, 128l);

    raster_reset(&target);
    raster_fill(0x0000u);
    alpha.src = V9X_D3D_RASTER_BLEND_SRC_SRCALPHA;
    alpha.dst = V9X_D3D_RASTER_BLEND_DST_INVSRCALPHA;

    raster_vertex(&triangle[0], PX(4), PX(4), 255l, 255l, 255l);
    raster_vertex(&triangle[1], PX(20), PX(4), 255l, 255l, 255l);
    raster_vertex(&triangle[2], PX(4), PX(20), 255l, 255l, 255l);
    for (corner = 0u; corner < 3u; ++corner) {
        triangle[corner].alpha = 128l;
    }
    RCHECK(v9x_d3d_raster_triangle(&target, 0, 0, &alpha, 0, 0, triangle) != 0);
    raster_vertex(&triangle[0], PX(20), PX(4), 255l, 255l, 255l);
    raster_vertex(&triangle[1], PX(20), PX(20), 255l, 255l, 255l);
    raster_vertex(&triangle[2], PX(4), PX(20), 255l, 255l, 255l);
    for (corner = 0u; corner < 3u; ++corner) {
        triangle[corner].alpha = 128l;
    }
    RCHECK(v9x_d3d_raster_triangle(&target, 0, 0, &alpha, 0, 0, triangle) != 0);

    /* Inside each triangle, and on the shared edge. */
    RCHECK(raster_pixel(6u, 6u) == once);
    RCHECK(raster_pixel(17u, 17u) == once);
    RCHECK(raster_pixel(11u, 12u) == once);
    RCHECK(raster_pixel(12u, 11u) == once);
    RCHECK(raster_pixel(8u, 15u) == once);
    /* And no gap: every pixel of the square is painted. */
    for (corner = 4u; corner < 20u; ++corner) {
        RCHECK(raster_pixel(corner, 23u - corner) == once);
    }
    raster_check_untouched_margins_value(0x0000u);
}

/*
 * Mip chains for the tests: one block of cells holding every level of a
 * chain in turn, each level filled with its own flat colour so that which
 * level was sampled reads straight off the pixel. Level 0 goes in the
 * texture itself and the rest in raster_mip_levels.
 */
#define RASTER_MIP_CELLS 1024u
static v9x_u16 raster_mip_cells[RASTER_MIP_CELLS];
static V9X_D3D_RASTER_LEVEL raster_mip_levels[V9X_D3D_RASTER_MIPS_MAX];
static const v9x_u16 raster_level_colours[10] = {
    0xf800u, 0x07e0u, 0x001fu, 0xffffu, 0xf81fu,
    0xffe0u, 0x07ffu, 0x8410u, 0x4208u, 0x2104u
};

static void raster_mip_chain(V9X_D3D_RASTER_TEXTURE *texture,
                             unsigned int width, unsigned int height,
                             v9x_u32 mip)
{
    unsigned int offset = 0u;
    unsigned int level = 0u;
    unsigned int w = width;
    unsigned int h = height;

    raster_texture_reset(texture, V9X_D3D_RASTER_TEXFMT_RGB565,
                         V9X_D3D_RASTER_FILTER_POINT,
                         V9X_D3D_RASTER_BLEND_DECAL);
    texture->address = V9X_D3D_RASTER_ADDRESS_WRAP;
    for (;;) {
        unsigned int i;

        for (i = 0u; i < w * h; ++i) {
            raster_mip_cells[offset + i] = raster_level_colours[level];
        }
        if (level == 0u) {
            texture->pixels = &raster_mip_cells[offset];
            texture->pitch = w * 2ul;
            texture->width = w;
            texture->height = h;
        } else {
            raster_mip_levels[level - 1u].pixels = &raster_mip_cells[offset];
            raster_mip_levels[level - 1u].pitch = w * 2ul;
            raster_mip_levels[level - 1u].width = w;
            raster_mip_levels[level - 1u].height = h;
        }
        offset += w * h;
        if (w == 1u && h == 1u) {
            break;
        }
        w = w > 1u ? w / 2u : 1u;
        h = h > 1u ? h / 2u : 1u;
        ++level;
    }
    texture->mip = mip;
    texture->mip_count = level;
    texture->mips = raster_mip_levels;
}

/* Two triangles over the whole target with u running 0..u_repeats left to
 * right and v 0..v_repeats top to bottom, affine. */
static int raster_scaled_quad(const V9X_D3D_RASTER_TARGET *target,
                              const V9X_D3D_RASTER_TEXTURE *texture,
                              v9x_s32 u_repeats, v9x_s32 v_repeats)
{
    V9X_D3D_RASTER_VERTEX triangle[3];
    v9x_s32 u1 = u_repeats * V9X_D3D_RASTER_TEXCOORD_ONE;
    v9x_s32 v1 = v_repeats * V9X_D3D_RASTER_TEXCOORD_ONE;
    int ok;

    raster_vertex(&triangle[0], PX(0), PX(0), 255l, 255l, 255l);
    raster_vertex(&triangle[1], PX(RASTER_WIDTH), PX(0), 255l, 255l, 255l);
    triangle[1].u = u1;
    raster_vertex(&triangle[2], PX(0), PX(RASTER_HEIGHT), 255l, 255l, 255l);
    triangle[2].v = v1;
    ok = v9x_d3d_raster_triangle(target, 0, texture, 0, 0, 0, triangle) != 0;
    raster_vertex(&triangle[0], PX(RASTER_WIDTH), PX(0), 255l, 255l, 255l);
    triangle[0].u = u1;
    raster_vertex(&triangle[1], PX(RASTER_WIDTH), PX(RASTER_HEIGHT),
                  255l, 255l, 255l);
    triangle[1].u = u1;
    triangle[1].v = v1;
    raster_vertex(&triangle[2], PX(0), PX(RASTER_HEIGHT), 255l, 255l, 255l);
    triangle[2].v = v1;
    return ok &&
           v9x_d3d_raster_triangle(target, 0, texture, 0, 0, 0, triangle) != 0;
}

/*
 * POINT picks the level by how many texels cross a pixel.
 *
 * An 8x8 chain over a 32x24 target: u running R repeats across 32 pixels is
 * 8R/32 texels per pixel, so R = 1 and 4 are level 0, R = 8 is level 1,
 * 16 level 2 and 32 the 1x1 level 3. The same along v over 24 rows: R = 6
 * is two texels per row, level 1, and R = 12 level 2. NONE with the same
 * chain stays on level 0. These failed before the sampler carried a chain
 * (Phase 2 of the OpenGL plan, 2026-09-26).
 */
static void test_mip_point_selects_by_scale(void)
{
    V9X_D3D_RASTER_TARGET target;
    V9X_D3D_RASTER_TEXTURE texture;

    raster_mip_chain(&texture, 8u, 8u, V9X_D3D_RASTER_MIP_POINT);
    RCHECK(texture.mip_count == 3ul);
    RCHECK(v9x_d3d_raster_texture_valid(&texture) != 0);

    raster_reset(&target);
    RCHECK(raster_scaled_quad(&target, &texture, 1l, 0l) != 0);
    RCHECK(raster_pixel(16u, 10u) == 0xf800u);
    raster_reset(&target);
    RCHECK(raster_scaled_quad(&target, &texture, 4l, 0l) != 0);
    RCHECK(raster_pixel(16u, 10u) == 0xf800u);
    raster_reset(&target);
    RCHECK(raster_scaled_quad(&target, &texture, 8l, 0l) != 0);
    RCHECK(raster_pixel(16u, 10u) == 0x07e0u);
    RCHECK(raster_pixel(2u, 2u) == 0x07e0u);
    RCHECK(raster_pixel(29u, 21u) == 0x07e0u);
    raster_reset(&target);
    RCHECK(raster_scaled_quad(&target, &texture, 16l, 0l) != 0);
    RCHECK(raster_pixel(16u, 10u) == 0x001fu);
    raster_reset(&target);
    RCHECK(raster_scaled_quad(&target, &texture, 32l, 0l) != 0);
    RCHECK(raster_pixel(16u, 10u) == 0xffffu);

    raster_reset(&target);
    RCHECK(raster_scaled_quad(&target, &texture, 0l, 6l) != 0);
    RCHECK(raster_pixel(16u, 10u) == 0x07e0u);
    raster_reset(&target);
    RCHECK(raster_scaled_quad(&target, &texture, 0l, 12l) != 0);
    RCHECK(raster_pixel(16u, 10u) == 0x001fu);

    texture.mip = V9X_D3D_RASTER_MIP_NONE;
    raster_reset(&target);
    RCHECK(raster_scaled_quad(&target, &texture, 16l, 0l) != 0);
    RCHECK(raster_pixel(16u, 10u) == 0xf800u);
    raster_check_untouched_margins();
}

/*
 * LINEAR blends the two levels either side of the level of detail.
 *
 * R = 11 across 32 pixels is 2.75 texels per pixel, lambda 1.46: level 1
 * (green) by 0.54 and level 2 (blue) by 0.46, about (0, 138, 117), which
 * on 565 is green 34 and blue 14, checked to a couple of levels. Below one
 * texel per pixel it is level 0 alone, and at the chain's end the last
 * level alone.
 */
static void test_mip_linear_blends_levels(void)
{
    V9X_D3D_RASTER_TARGET target;
    V9X_D3D_RASTER_TEXTURE texture;
    v9x_u16 value;

    raster_mip_chain(&texture, 8u, 8u, V9X_D3D_RASTER_MIP_LINEAR);
    raster_reset(&target);
    RCHECK(raster_scaled_quad(&target, &texture, 11l, 0l) != 0);
    value = raster_pixel(16u, 10u);
    RCHECK((value >> 11) == 0u);
    RCHECK(((value >> 5) & 0x3fu) >= 31u && ((value >> 5) & 0x3fu) <= 37u);
    RCHECK((value & 0x1fu) >= 12u && (value & 0x1fu) <= 16u);

    raster_reset(&target);
    RCHECK(raster_scaled_quad(&target, &texture, 2l, 0l) != 0);
    RCHECK(raster_pixel(16u, 10u) == 0xf800u);
    raster_reset(&target);
    RCHECK(raster_scaled_quad(&target, &texture, 32l, 0l) != 0);
    RCHECK(raster_pixel(16u, 10u) == 0xffffu);
}

/*
 * A chain is refused unless every level is present and each extent is
 * max(1, half the one before); POINT or LINEAR without a chain is refused;
 * NONE with a chain is fine. A non-square chain ends in a 1xN tail: 8x2 is
 * 4x1, 2x1, 1x1, and R = 16 across it (four texels per pixel) is level 2.
 */
static void test_mip_chain_refusals_and_tails(void)
{
    V9X_D3D_RASTER_TARGET target;
    V9X_D3D_RASTER_TEXTURE texture;

    raster_mip_chain(&texture, 8u, 8u, V9X_D3D_RASTER_MIP_POINT);
    RCHECK(v9x_d3d_raster_texture_valid(&texture) != 0);
    raster_mip_levels[1].width = 4ul;
    RCHECK(v9x_d3d_raster_texture_valid(&texture) == 0);
    raster_mip_levels[1].width = 2ul;
    RCHECK(v9x_d3d_raster_texture_valid(&texture) != 0);
    raster_mip_levels[0].pixels = 0;
    RCHECK(v9x_d3d_raster_texture_valid(&texture) == 0);
    raster_mip_chain(&texture, 8u, 8u, V9X_D3D_RASTER_MIP_POINT);
    raster_mip_levels[2].pitch = 1ul;
    RCHECK(v9x_d3d_raster_texture_valid(&texture) == 0);
    raster_mip_chain(&texture, 8u, 8u, V9X_D3D_RASTER_MIP_POINT);
    texture.mip_count = V9X_D3D_RASTER_MIPS_MAX + 1ul;
    RCHECK(v9x_d3d_raster_texture_valid(&texture) == 0);
    texture.mip_count = 3ul;
    texture.mip = 0ul;
    RCHECK(v9x_d3d_raster_texture_valid(&texture) == 0);
    texture.mip = 4ul;
    RCHECK(v9x_d3d_raster_texture_valid(&texture) == 0);
    texture.mip = V9X_D3D_RASTER_MIP_NONE;
    RCHECK(v9x_d3d_raster_texture_valid(&texture) != 0);
    texture.mips = 0;
    RCHECK(v9x_d3d_raster_texture_valid(&texture) == 0);

    raster_texture_reset(&texture, V9X_D3D_RASTER_TEXFMT_RGB565,
                         V9X_D3D_RASTER_FILTER_POINT,
                         V9X_D3D_RASTER_BLEND_DECAL);
    texture.mip = V9X_D3D_RASTER_MIP_POINT;
    RCHECK(v9x_d3d_raster_texture_valid(&texture) == 0);
    texture.mip = V9X_D3D_RASTER_MIP_LINEAR;
    RCHECK(v9x_d3d_raster_texture_valid(&texture) == 0);

    /* Sizes down to one are textures now. */
    texture.mip = V9X_D3D_RASTER_MIP_NONE;
    texture.width = 1ul;
    texture.height = 2ul;
    texture.pitch = 2ul;
    RCHECK(v9x_d3d_raster_texture_valid(&texture) != 0);

    raster_mip_chain(&texture, 8u, 2u, V9X_D3D_RASTER_MIP_POINT);
    RCHECK(texture.mip_count == 3ul);
    RCHECK(raster_mip_levels[0].width == 4ul && raster_mip_levels[0].height == 1ul);
    RCHECK(raster_mip_levels[2].width == 1ul && raster_mip_levels[2].height == 1ul);
    RCHECK(v9x_d3d_raster_texture_valid(&texture) != 0);
    raster_reset(&target);
    RCHECK(raster_scaled_quad(&target, &texture, 16l, 0l) != 0);
    RCHECK(raster_pixel(16u, 10u) == 0x001fu);
}

/*
 * On the perspective path the level follows the derivatives along the span,
 * not a span's ends, taken at the first pixel drawn in each eight columns.
 *
 * A 64x4 chain under the perspective quad (q from 1 to 1/4 across the
 * target): the texels per pixel are 64 * (1/32) * 4 / (4 - 3t)^2, which is
 * 0.5 at the left edge, 1.3 at column 16, 2.8 at column 24 and 6.2 at
 * column 30 - levels 0, 0, 1 and 3 under POINT. A level chosen once per
 * span from its ends and interpolated linearly would put column 24, which
 * sits mid-span in the lower-right triangle, on level 2; its own derivatives
 * put it on level 1, and that is what this checks. Column 30 keeps column 24's
 * level, two short of its own: the block's price on a surface this steep.
 * Until 2026-12-30 it was taken at every pixel.
 */
static void test_mip_perspective_selects_along_span(void)
{
    V9X_D3D_RASTER_TARGET target;
    V9X_D3D_RASTER_TEXTURE texture;

    raster_mip_chain(&texture, 64u, 4u, V9X_D3D_RASTER_MIP_POINT);
    RCHECK(texture.mip_count == 6ul);
    raster_reset(&target);
    RCHECK(raster_perspective_quad(&target, &texture, V9X_D3D_RASTER_Q_ONE,
                                   V9X_D3D_RASTER_Q_ONE / 4l) != 0);
    RCHECK(raster_pixel(1u, 10u) == 0xf800u);
    RCHECK(raster_pixel(16u, 10u) == 0xf800u);
    RCHECK(raster_pixel(24u, 10u) == 0x07e0u);
    RCHECK(raster_pixel(30u, 10u) == 0x07e0u);
    RCHECK(raster_pixel(24u, 2u) == raster_pixel(24u, 21u));
}

/* Two white triangles over the middle of the target (4..24 x 4..20) at
 * one vertex alpha, the fog factor running fog_left at x = 4 to fog_right
 * at x = 24, with whatever texture, blend, alpha test and fog colour the
 * test hands over. */
static int raster_fogged_quad(const V9X_D3D_RASTER_TARGET *target,
                              const V9X_D3D_RASTER_TEXTURE *texture,
                              const V9X_D3D_RASTER_ALPHA *alpha,
                              const V9X_D3D_RASTER_ALPHA_TEST *test,
                              const V9X_D3D_RASTER_FOG *fog,
                              v9x_s32 alpha_value,
                              v9x_s32 fog_left, v9x_s32 fog_right)
{
    V9X_D3D_RASTER_VERTEX triangle[3];
    unsigned int corner;
    int ok;

    raster_vertex(&triangle[0], PX(4), PX(4), 255l, 255l, 255l);
    raster_vertex(&triangle[1], PX(24), PX(4), 255l, 255l, 255l);
    raster_vertex(&triangle[2], PX(4), PX(20), 255l, 255l, 255l);
    for (corner = 0u; corner < 3u; ++corner) {
        triangle[corner].alpha = alpha_value;
    }
    triangle[0].fog = fog_left;
    triangle[1].fog = fog_right;
    triangle[2].fog = fog_left;
    ok = v9x_d3d_raster_triangle(target, 0, texture, alpha, test, fog,
                                 triangle) != 0;
    raster_vertex(&triangle[0], PX(24), PX(4), 255l, 255l, 255l);
    raster_vertex(&triangle[1], PX(24), PX(20), 255l, 255l, 255l);
    raster_vertex(&triangle[2], PX(4), PX(20), 255l, 255l, 255l);
    for (corner = 0u; corner < 3u; ++corner) {
        triangle[corner].alpha = alpha_value;
    }
    triangle[0].fog = fog_right;
    triangle[1].fog = fog_right;
    triangle[2].fog = fog_left;
    return ok && v9x_d3d_raster_triangle(target, 0, texture, alpha, test,
                                         fog, triangle) != 0;
}

/*
 * Fog mixes the colour toward the fog colour by the vertex factor: 0 is the
 * fog colour, 255 the colour untouched, 128 half way, and a factor running
 * across the quad fogs its left edge and not its right. These failed before
 * the span carried the factor (Phase 2 of the OpenGL plan, 2026-09-26).
 */
static void test_fog_mixes_toward_fog_colour(void)
{
    V9X_D3D_RASTER_TARGET target;
    V9X_D3D_RASTER_FOG fog;
    v9x_u16 value;

    fog.red = 0l;
    fog.green = 0l;
    fog.blue = 255l;

    raster_reset(&target);
    RCHECK(raster_fogged_quad(&target, 0, 0, 0, &fog, 255l, 0l, 0l) != 0);
    RCHECK(raster_pixel(12u, 10u) == 0x001fu);
    raster_check_untouched_margins();
    raster_reset(&target);
    RCHECK(raster_fogged_quad(&target, 0, 0, 0, &fog, 255l, 255l, 255l) != 0);
    RCHECK(raster_pixel(12u, 10u) == 0xffffu);
    raster_reset(&target);
    RCHECK(raster_fogged_quad(&target, 0, 0, 0, &fog, 255l, 128l, 128l) != 0);
    RCHECK(raster_pixel(12u, 10u) == v9x_d3d_raster_rgb565(128l, 128l, 255l));

    /* 0 at x = 4 to 255 at x = 24: column 5 is about 19 and column 22
     * about 236 in red, blue stays full. */
    raster_reset(&target);
    RCHECK(raster_fogged_quad(&target, 0, 0, 0, &fog, 255l, 0l, 255l) != 0);
    value = raster_pixel(5u, 10u);
    RCHECK((value >> 11) <= 3u && (value & 0x1fu) == 31u);
    value = raster_pixel(22u, 10u);
    RCHECK((value >> 11) >= 28u && (value & 0x1fu) == 31u);
    RCHECK((raster_pixel(12u, 10u) >> 11) > (raster_pixel(8u, 10u) >> 11));

    /* Without a fog colour the factor is not read at all. */
    raster_reset(&target);
    RCHECK(raster_fogged_quad(&target, 0, 0, 0, 0, 255l, 0l, 0l) != 0);
    RCHECK(raster_pixel(12u, 10u) == 0xffffu);
}

/*
 * Fog sits after the texture stage and before the blend, and leaves alpha
 * alone: a red texel fully fogged to blue is blue; that blue at alpha 128
 * over black blends to half blue; and the alpha test still sees the vertex
 * alpha, so alpha 200 passes GREATER 170 fully fogged and alpha 100 does
 * not. Vertex factors outside 0..255 are clamped, not refused; a fog
 * colour outside it is refused.
 */
static void test_fog_order_and_refusals(void)
{
    V9X_D3D_RASTER_TARGET target;
    V9X_D3D_RASTER_TEXTURE texture;
    V9X_D3D_RASTER_ALPHA alpha;
    V9X_D3D_RASTER_ALPHA_TEST test;
    V9X_D3D_RASTER_FOG fog;

    fog.red = 0l;
    fog.green = 0l;
    fog.blue = 255l;

    raster_reset(&target);
    raster_texture_reset(&texture, V9X_D3D_RASTER_TEXFMT_RGB565,
                         V9X_D3D_RASTER_FILTER_POINT,
                         V9X_D3D_RASTER_BLEND_DECAL);
    raster_texel_set(0u, 0u, 0xf800u);
    RCHECK(raster_fogged_quad(&target, &texture, 0, 0, &fog, 255l, 0l, 0l) != 0);
    RCHECK(raster_pixel(12u, 10u) == 0x001fu);

    raster_reset(&target);
    raster_fill(0x0000u);
    alpha.src = V9X_D3D_RASTER_BLEND_SRC_SRCALPHA;
    alpha.dst = V9X_D3D_RASTER_BLEND_DST_INVSRCALPHA;
    RCHECK(raster_fogged_quad(&target, 0, &alpha, 0, &fog, 128l, 0l, 0l) != 0);
    RCHECK(raster_pixel(12u, 10u) == v9x_d3d_raster_rgb565(0l, 0l, 128l));

    raster_reset(&target);
    test.compare = V9X_D3D_RASTER_CMP_GREATER;
    test.reference = 170l;
    RCHECK(raster_fogged_quad(&target, 0, 0, &test, &fog, 200l, 0l, 0l) != 0);
    RCHECK(raster_pixel(12u, 10u) == 0x001fu);
    raster_reset(&target);
    RCHECK(raster_fogged_quad(&target, 0, 0, &test, &fog, 100l, 0l, 0l) != 0);
    RCHECK(raster_pixel(12u, 10u) == RASTER_BACKGROUND);

    raster_reset(&target);
    RCHECK(raster_fogged_quad(&target, 0, 0, 0, &fog, 255l, 300l, 300l) != 0);
    RCHECK(raster_pixel(12u, 10u) == 0xffffu);
    raster_reset(&target);
    RCHECK(raster_fogged_quad(&target, 0, 0, 0, &fog, 255l, -5l, -5l) != 0);
    RCHECK(raster_pixel(12u, 10u) == 0x001fu);

    raster_reset(&target);
    fog.green = 256l;
    RCHECK(v9x_d3d_raster_fog_valid(&fog) == 0);
    RCHECK(raster_fogged_quad(&target, 0, 0, 0, &fog, 255l, 0l, 0l) == 0);
    fog.green = -1l;
    RCHECK(v9x_d3d_raster_fog_valid(&fog) == 0);
    RCHECK(v9x_d3d_raster_fog_valid(0) == 0);
    fog.green = 0l;
    RCHECK(v9x_d3d_raster_fog_valid(&fog) != 0);
    RCHECK(raster_pixel(12u, 10u) == RASTER_BACKGROUND);
}

/* One grey-lit triangle over most of the target, its specular red left at
 * x = 0 and right at x = 32, its green 0 and blue 10, every row by phases. */
static int raster_lit_triangle(const V9X_D3D_RASTER_TARGET *target,
                               const V9X_D3D_RASTER_TEXTURE *texture,
                               const V9X_D3D_RASTER_ALPHA *alpha,
                               const V9X_D3D_RASTER_ALPHA_TEST *test,
                               const V9X_D3D_RASTER_FOG *fog,
                               v9x_u32 specular, v9x_s32 grey,
                               v9x_s32 left, v9x_s32 right, v9x_u32 stride)
{
    V9X_D3D_RASTER_VERTEX triangle[3];
    v9x_u32 phase;
    unsigned int corner;
    int ok = 1;

    raster_vertex(&triangle[0], PX(0), PX(0), grey, grey, grey);
    raster_vertex(&triangle[1], PX(32), PX(0), grey, grey, grey);
    raster_vertex(&triangle[2], PX(0), PX(24), grey, grey, grey);
    for (corner = 0u; corner < 3u; ++corner) {
        triangle[corner].alpha = 100l;
        triangle[corner].fog = 0l;
        triangle[corner].specular_red = left;
        triangle[corner].specular_green = 0l;
        triangle[corner].specular_blue = 10l;
    }
    triangle[1].specular_red = right;
    for (phase = 0ul; phase < stride; ++phase) {
        ok = v9x_d3d_raster_triangle_rows(target, 0, texture, 0, alpha, test,
                                          fog, specular, triangle, stride,
                                          phase) != 0 && ok;
    }
    return ok;
}

/*
 * The specular colour is added after the texture, so a highlight shows on a
 * dark texel, and before the fog, so full fog hides it. It is interpolated,
 * held to 255, and changes no alpha.
 */
static void test_specular_adds_after_texture(void)
{
    V9X_D3D_RASTER_TARGET target;
    V9X_D3D_RASTER_TEXTURE texture;
    V9X_D3D_RASTER_ALPHA_TEST test;
    V9X_D3D_RASTER_FOG fog;

    raster_reset(&target);
    RCHECK(raster_lit_triangle(&target, 0, 0, 0, 0, 1ul, 100l, 80l, 80l,
                               1ul) != 0);
    RCHECK(raster_pixel(4u, 4u) == v9x_d3d_raster_rgb565(180l, 100l, 110l));
    raster_check_untouched_margins();

    /* Held to 255, and vertex values outside 0..255 with it. */
    raster_reset(&target);
    RCHECK(raster_lit_triangle(&target, 0, 0, 0, 0, 1ul, 200l, 200l, 200l,
                               1ul) != 0);
    RCHECK(raster_pixel(4u, 4u) == v9x_d3d_raster_rgb565(255l, 200l, 210l));
    raster_reset(&target);
    RCHECK(raster_lit_triangle(&target, 0, 0, 0, 0, 1ul, 100l, -40l, -40l,
                               1ul) != 0);
    RCHECK(raster_pixel(4u, 4u) == v9x_d3d_raster_rgb565(100l, 100l, 110l));

    /* Interpolated, and the same drawn in three phases. */
    raster_reset(&target);
    RCHECK(raster_lit_triangle(&target, 0, 0, 0, 0, 1ul, 0l, 0l, 255l,
                               3ul) != 0);
    RCHECK((raster_pixel(1u, 1u) >> 11) <= 2u);
    RCHECK((raster_pixel(16u, 1u) >> 11) >= 15u &&
           (raster_pixel(16u, 1u) >> 11) <= 17u);
    RCHECK((raster_pixel(28u, 1u) >> 11) >= 27u);

    /* A black texel under MODULATE keeps the highlight. */
    raster_reset(&target);
    raster_texture_reset(&texture, V9X_D3D_RASTER_TEXFMT_RGB565,
                         V9X_D3D_RASTER_FILTER_POINT,
                         V9X_D3D_RASTER_BLEND_MODULATE);
    raster_texel_set(0u, 0u, 0x0000u);
    RCHECK(raster_lit_triangle(&target, &texture, 0, 0, 0, 1ul, 255l, 80l,
                               80l, 1ul) != 0);
    RCHECK(raster_pixel(4u, 4u) == v9x_d3d_raster_rgb565(80l, 0l, 10l));

    /* Full fog hides it. */
    fog.red = 0l;
    fog.green = 255l;
    fog.blue = 0l;
    raster_reset(&target);
    RCHECK(raster_lit_triangle(&target, 0, 0, 0, &fog, 1ul, 100l, 80l, 80l,
                               1ul) != 0);
    RCHECK(raster_pixel(4u, 4u) == 0x07e0u);

    /* The alpha test sees the vertex's 100 still. */
    test.compare = V9X_D3D_RASTER_CMP_GREATER;
    test.reference = 100l;
    raster_reset(&target);
    RCHECK(raster_lit_triangle(&target, 0, 0, &test, 0, 1ul, 100l, 200l, 200l,
                               1ul) != 0);
    RCHECK(raster_pixel(4u, 4u) == RASTER_BACKGROUND);

    /* Without the flag the vertices' values are not read. */
    raster_reset(&target);
    RCHECK(raster_lit_triangle(&target, 0, 0, 0, 0, 0ul, 100l, 80l, 80l,
                               1ul) != 0);
    RCHECK(raster_pixel(4u, 4u) == v9x_d3d_raster_rgb565(100l, 100l, 100l));
}

/*
 * Unit 1 addresses, filters and selects levels as unit 0 does: given unit
 * 0's texture and coordinates under REPLACE, on top of a unit 0 it replaces
 * entirely, it draws what unit 0 alone draws, pixel for pixel - affine and
 * perspective, point and bilinear, with and without a mip chain.
 */
static int raster_quad_units(const V9X_D3D_RASTER_TARGET *target,
                             const V9X_D3D_RASTER_TEXTURE *texture,
                             const V9X_D3D_RASTER_TEXTURE *texture1,
                             v9x_s32 repeats, v9x_s32 near_q, v9x_s32 far_q)
{
    V9X_D3D_RASTER_VERTEX triangle[3];
    v9x_s32 edge = repeats * V9X_D3D_RASTER_TEXCOORD_ONE - 1l;
    unsigned int corner;
    int ok;

    raster_vertex(&triangle[0], PX(0), PX(0), 255l, 255l, 255l);
    triangle[0].q = near_q;
    raster_vertex(&triangle[1], PX(RASTER_WIDTH), PX(0), 255l, 255l, 255l);
    triangle[1].u = edge;
    triangle[1].q = far_q;
    raster_vertex(&triangle[2], PX(0), PX(RASTER_HEIGHT), 255l, 255l, 255l);
    triangle[2].v = edge / 2l;
    triangle[2].q = near_q;
    for (corner = 0u; corner < 3u; ++corner) {
        triangle[corner].u1 = triangle[corner].u;
        triangle[corner].v1 = triangle[corner].v;
    }
    ok = v9x_d3d_raster_triangle2(target, 0, texture, texture1, 0, 0, 0,
                                  triangle) != 0;

    raster_vertex(&triangle[0], PX(RASTER_WIDTH), PX(0), 255l, 255l, 255l);
    triangle[0].u = edge;
    triangle[0].q = far_q;
    raster_vertex(&triangle[1], PX(RASTER_WIDTH), PX(RASTER_HEIGHT),
                  255l, 255l, 255l);
    triangle[1].u = edge;
    triangle[1].v = edge / 2l;
    triangle[1].q = far_q;
    raster_vertex(&triangle[2], PX(0), PX(RASTER_HEIGHT), 255l, 255l, 255l);
    triangle[2].v = edge / 2l;
    triangle[2].q = near_q;
    for (corner = 0u; corner < 3u; ++corner) {
        triangle[corner].u1 = triangle[corner].u;
        triangle[corner].v1 = triangle[corner].v;
    }
    return ok && v9x_d3d_raster_triangle2(target, 0, texture, texture1, 0, 0,
                                          0, triangle) != 0;
}

static void raster_check_unit1_as_unit0(V9X_D3D_RASTER_TEXTURE *sampled,
                                        v9x_s32 repeats, v9x_s32 near_q,
                                        v9x_s32 far_q, unsigned int line)
{
    V9X_D3D_RASTER_TARGET target;
    V9X_D3D_RASTER_TEXTURE white;
    unsigned int index;
    int same = 1;

    raster_reset(&target);
    RCHECK(raster_quad_units(&target, sampled, 0, repeats, near_q,
                             far_q) != 0);
    for (index = 0u; index < RASTER_CELLS; ++index) {
        raster_saved_cells[index] = raster_cells[index];
    }
    raster_unit1_reset(&white, V9X_D3D_RASTER_TEXFMT_RGB565,
                       V9X_D3D_RASTER_BLEND_DECAL, 0xffffu);
    raster_reset(&target);
    RCHECK(raster_quad_units(&target, &white, sampled, repeats, near_q,
                             far_q) != 0);
    for (index = 0u; index < RASTER_CELLS; ++index) {
        if (raster_cells[index] != raster_saved_cells[index]) {
            same = 0;
        }
    }
    if (!same) {
        printf("FAIL %s:%u: unit 1 sampled otherwise than unit 0\n",
               __FILE__, line);
        ++raster_failures;
    }
}

static void test_second_unit_samples_as_unit_zero(void)
{
    V9X_D3D_RASTER_TEXTURE texture;

    raster_column_texture(&texture);
    raster_check_unit1_as_unit0(&texture, 1l, V9X_D3D_RASTER_Q_ONE,
                                V9X_D3D_RASTER_Q_ONE, __LINE__);
    raster_check_unit1_as_unit0(&texture, 1l, V9X_D3D_RASTER_Q_ONE,
                                V9X_D3D_RASTER_Q_ONE / 4l, __LINE__);
    texture.filter = V9X_D3D_RASTER_FILTER_LINEAR;
    raster_check_unit1_as_unit0(&texture, 1l, V9X_D3D_RASTER_Q_ONE / 4l,
                                V9X_D3D_RASTER_Q_ONE, __LINE__);

    raster_mip_chain(&texture, 8u, 8u, V9X_D3D_RASTER_MIP_POINT);
    raster_check_unit1_as_unit0(&texture, 8l, V9X_D3D_RASTER_Q_ONE,
                                V9X_D3D_RASTER_Q_ONE, __LINE__);
    raster_check_unit1_as_unit0(&texture, 8l, V9X_D3D_RASTER_Q_ONE,
                                V9X_D3D_RASTER_Q_ONE / 4l, __LINE__);
    raster_mip_chain(&texture, 8u, 8u, V9X_D3D_RASTER_MIP_LINEAR);
    texture.filter = V9X_D3D_RASTER_FILTER_LINEAR;
    raster_check_unit1_as_unit0(&texture, 16l, V9X_D3D_RASTER_Q_ONE,
                                V9X_D3D_RASTER_Q_ONE, __LINE__);
    raster_check_unit1_as_unit0(&texture, 16l, V9X_D3D_RASTER_Q_ONE / 4l,
                                V9X_D3D_RASTER_Q_ONE, __LINE__);
}

unsigned int v9x_run_d3d_raster_tests(void)
{
    test_rgb565_packing();
    test_target_validation();
    test_refuses_coordinates_it_cannot_carry();
    test_flat_triangle_is_one_colour();
    test_shared_edge_is_covered_exactly_once();
    test_full_target_triangle_stays_inside();
    test_degenerate_triangles_draw_nothing();
    test_vertex_order_does_not_matter();
    test_gouraud_ramps_across_a_span();
    test_depth_comparisons();
    test_depth_write_mask();
    test_depth_orders_two_surfaces();
    test_depth_interpolates_across_a_triangle();
    test_depth_refusals();
    test_depth_full_height_interpolation();
    test_texture_validation();
    test_texture_point_sampling();
    test_texture_non_square_point_sampling();
    test_texture_format_decode();
    test_texture_format_decode_565();
    test_texture_format_decode_8888();
    test_texture_alpha_8888();
    test_texture_pitch_8888();
    test_alpha_one_zero_replaces();
    test_alpha_full_is_exact();
    test_alpha_zero_keeps_destination();
    test_alpha_half_blends();
    test_alpha_gouraud_varies();
    test_alpha_destcolor_multiplies();
    test_alpha_destcolor_white_is_identity();
    test_alpha_refusals();
    test_factor_zero_srccolor_multiplies();
    test_factor_additive_pairs();
    test_factor_destination_terms();
    test_texture_alpha_replace_and_modulate();
    test_texture_colour_combine_ops();
    test_alpha_test_gates_colour_and_depth();
    test_alpha_test_refusals();
    test_scissor_clips_colour_and_depth();
    test_colour_mask_keeps_channels();
    test_perspective_divides_texture_coordinates();
    test_perspective_equal_q_is_affine();
    test_perspective_refusals();
    test_shared_edge_pixels_drawn_once();
    test_mip_point_selects_by_scale();
    test_mip_linear_blends_levels();
    test_mip_chain_refusals_and_tails();
    test_mip_perspective_selects_along_span();
    test_fog_mixes_toward_fog_colour();
    test_fog_order_and_refusals();
    test_specular_adds_after_texture();
    test_texture_wrap_tiles();
    test_texture_wrap_extreme_coordinate();
    test_texture_address_refusals();
    test_lerp_rounds_down_descending();
    test_xrgb1555_packing();
    test_target_format_is_read();
    test_blend_reads_target_format();
    test_target_format_refusals();
    test_xrgb8888_packing();
    test_xrgb8888_flat_is_exact();
    test_xrgb8888_pitch();
    test_xrgb8888_blend_reads_destination();
    test_xrgb8888_write_mask();
    test_texture_bilinear_blends();
    test_texture_bilinear_uniform_formats();
    test_texture_blend_modes();
    test_texture_refusals();
    test_second_unit_absent_is_one_unit();
    test_second_unit_combines_after_the_first();
    test_second_unit_alpha_chains();
    test_second_unit_own_coordinates();
    test_second_unit_refusals();
    test_second_unit_samples_as_unit_zero();
    test_edge_stepping_corpus();
    return raster_failures;
}
