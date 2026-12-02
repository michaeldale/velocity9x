#include <stdio.h>

#include "velocity9x/texfmt.h"

/*
 * src\common\texfmt.c against the published lists of the engines V9XD32's
 * T22 measured: the Rage 128 publishes ARGB8888 and drew XRGB8888 black;
 * the SiS, Voodoo4, Mach64 and RIVA 128 publish three 16-bit layouts and
 * drew both 32-bit ones black; Evergreen and the rest publish both and
 * draw both.
 */

static unsigned int failures = 0u;
#define CHECK(e) do { if (!(e)) { \
    printf("FAIL %s:%u: %s\n", __FILE__, (unsigned int)__LINE__, #e); \
    ++failures; } } while (0)

#define RGB    0x40ul
#define ALPHA  0x01ul

static const struct v9x_texfmt rgb565 = { RGB, 16ul, 0xf800ul, 0x07e0ul,
                                          0x001ful, 0ul };
static const struct v9x_texfmt argb1555 = { RGB | ALPHA, 16ul, 0x7c00ul,
                                            0x03e0ul, 0x001ful, 0x8000ul };
static const struct v9x_texfmt argb4444 = { RGB | ALPHA, 16ul, 0x0f00ul,
                                            0x00f0ul, 0x000ful, 0xf000ul };
static const struct v9x_texfmt argb8888 = { RGB | ALPHA, 32ul, 0x00ff0000ul,
                                            0x0000ff00ul, 0x000000fful,
                                            0xff000000ul };
static const struct v9x_texfmt xrgb8888 = { RGB, 32ul, 0x00ff0000ul,
                                            0x0000ff00ul, 0x000000fful, 0ul };

static void test_sixteen_bit_engine(void)
{
    struct v9x_texfmt list[3];
    struct v9x_texfmt rgb555 = { RGB, 16ul, 0x7c00ul, 0x03e0ul, 0x001ful,
                                 0ul };

    list[0] = rgb565;
    list[1] = argb1555;
    list[2] = argb4444;
    CHECK(v9x_texfmt_unpublished_32(&argb8888, list, 3ul) != 0ul);
    CHECK(v9x_texfmt_unpublished_32(&xrgb8888, list, 3ul) != 0ul);
    CHECK(v9x_texfmt_unpublished_32(&rgb565, list, 3ul) == 0ul);
    /* A 16-bit layout is not judged, published or not. */
    CHECK(v9x_texfmt_unpublished_32(&rgb555, list, 3ul) == 0ul);
}

static void test_rage128(void)
{
    struct v9x_texfmt list[4];

    list[0] = rgb565;
    list[1] = argb1555;
    list[2] = argb4444;
    list[3] = argb8888;
    CHECK(v9x_texfmt_unpublished_32(&argb8888, list, 4ul) == 0ul);
    CHECK(v9x_texfmt_unpublished_32(&xrgb8888, list, 4ul) != 0ul);
}

static void test_both_published(void)
{
    struct v9x_texfmt list[5];
    struct v9x_texfmt xrgb_stray_alpha = xrgb8888;

    list[0] = rgb565;
    list[1] = argb1555;
    list[2] = argb4444;
    list[3] = argb8888;
    list[4] = xrgb8888;
    CHECK(v9x_texfmt_unpublished_32(&argb8888, list, 5ul) == 0ul);
    CHECK(v9x_texfmt_unpublished_32(&xrgb8888, list, 5ul) == 0ul);
    /* Without ALPHAPIXELS an alpha mask means nothing. */
    xrgb_stray_alpha.alpha = 0xff000000ul;
    CHECK(v9x_texfmt_unpublished_32(&xrgb_stray_alpha, list, 5ul) == 0ul);
}

static void test_not_judged(void)
{
    struct v9x_texfmt list[1];
    struct v9x_texfmt fourcc = { 0x04ul, 32ul, 0ul, 0ul, 0ul, 0ul };
    struct v9x_texfmt bgr = { RGB, 32ul, 0x000000fful, 0x0000ff00ul,
                              0x00ff0000ul, 0ul };

    list[0] = rgb565;
    /* No list: nothing to judge against. */
    CHECK(v9x_texfmt_unpublished_32(&xrgb8888, list, 0ul) == 0ul);
    CHECK(v9x_texfmt_unpublished_32(0, list, 1ul) == 0ul);
    CHECK(v9x_texfmt_unpublished_32(&fourcc, list, 1ul) == 0ul);
    /* Any unpublished 32-bit RGB order is refused. */
    CHECK(v9x_texfmt_unpublished_32(&bgr, list, 1ul) != 0ul);
}

/*
 * Depth cells, v9x_texfmt_depth_cell. The engines: Gen3, 16-bit depth,
 * 24 bits of a 32-bit cell and an 8-bit stencil (D24S8); Ivy Bridge, the
 * same without stencil; the ViRGE, 16-bit depth alone. V9XD32 T24 under
 * /ddi6 on the HD 4000 (M-P2BQPT, 2026-11-30) made a D24S8 surface the
 * Ivy Bridge engine then refused at context creation.
 */
#define ZBUFFER 0x00000400ul
#define STENCIL 0x00004000ul

static void test_depth_cells(void)
{
    struct v9x_texfmt z16 = { ZBUFFER, 16ul, 0ul, 0xfffful, 0ul, 0ul };
    struct v9x_texfmt z32 = { ZBUFFER, 32ul, 0ul, 0x00fffffful, 0ul, 0ul };
    struct v9x_texfmt d24s8 = { ZBUFFER | STENCIL, 32ul, 8ul, 0x00fffffful,
                                0xff000000ul, 0ul };
    struct v9x_texfmt d15s1 = { ZBUFFER | STENCIL, 16ul, 1ul, 0x7ffful,
                                0x8000ul, 0ul };
    struct v9x_texfmt d24s4 = { ZBUFFER | STENCIL, 32ul, 4ul, 0x00fffffful,
                                0x0f000000ul, 0ul };
    struct v9x_texfmt z24 = { ZBUFFER, 24ul, 0ul, 0x00fffffful, 0ul, 0ul };
    struct v9x_texfmt no_z = { 0ul, 0ul, 0ul, 0ul, 0ul, 0ul };

    /* Gen3. */
    CHECK(v9x_texfmt_depth_cell(&z16, 16ul, 24ul, 8ul) == 2ul);
    CHECK(v9x_texfmt_depth_cell(&z32, 16ul, 24ul, 8ul) == 4ul);
    CHECK(v9x_texfmt_depth_cell(&d24s8, 16ul, 24ul, 8ul) == 4ul);
    CHECK(v9x_texfmt_depth_cell(&d24s4, 16ul, 24ul, 8ul) == 0ul);
    CHECK(v9x_texfmt_depth_cell(&d15s1, 16ul, 24ul, 8ul) == 0ul);
    /* Ivy Bridge: the 32-bit cell, and no stencil in it. */
    CHECK(v9x_texfmt_depth_cell(&z16, 16ul, 24ul, 0ul) == 2ul);
    CHECK(v9x_texfmt_depth_cell(&z32, 16ul, 24ul, 0ul) == 4ul);
    CHECK(v9x_texfmt_depth_cell(&d24s8, 16ul, 24ul, 0ul) == 0ul);
    /* The ViRGE: 16 bits only. */
    CHECK(v9x_texfmt_depth_cell(&z32, 16ul, 0ul, 0ul) == 0ul);
    CHECK(v9x_texfmt_depth_cell(&d24s8, 16ul, 0ul, 0ul) == 0ul);
    /* A width no engine takes, and a format that is not a depth one. */
    CHECK(v9x_texfmt_depth_cell(&z24, 16ul, 24ul, 8ul) == 0ul);
    CHECK(v9x_texfmt_depth_cell(&no_z, 16ul, 24ul, 8ul) == 2ul);
    CHECK(v9x_texfmt_depth_cell(0, 16ul, 24ul, 8ul) == 2ul);
}

unsigned int v9x_run_texfmt_tests(void)
{
    failures = 0u;
    test_sixteen_bit_engine();
    test_rage128();
    test_both_published();
    test_not_judged();
    test_depth_cells();
    return failures;
}
