/* Does the CPU rasterizer give one flat surface the same depth however it is
 * cut into triangles? Pass 1 writes depth, pass 2 tests LESSEQUAL. */
#include <stdio.h>
#include <string.h>
#include "d3d_raster.h"

#define W 400
#define H 300
static v9x_u16 colour[W * H], depths[W * H];
static V9X_D3D_RASTER_TARGET target;
static V9X_D3D_RASTER_DEPTH depth;

static void corner(V9X_D3D_RASTER_VERTEX *v, long x, long y, double a, double b,
                   double c, long shade)
{
    memset(v, 0, sizeof(*v));
    v->x = x;
    v->y = y;
    v->z = (v9x_s32)(a * x / 16.0 + b * y / 16.0 + c);
    v->red = v->green = v->blue = shade;
    v->alpha = 255;
    v->fog = 255;
    v->q = V9X_D3D_RASTER_Q_ONE;
}

static void draw(const V9X_D3D_RASTER_VERTEX *q, int i, int j, int k)
{
    V9X_D3D_RASTER_VERTEX t[3];
    t[0] = q[i];
    t[1] = q[j];
    t[2] = q[k];
    if (!v9x_d3d_raster_triangle_rows(&target, &depth, 0, 0, 0, 0, 0, 0ul, t,
                                      1ul, 0ul)) {
        printf("refused\n");
    }
}

static long covered, missed;
static void run(const char *name, double a, double b, int second)
{
    static const long px[4] = { 40, 6200, 5900, 200 };
    static const long py[4] = { 60, 340, 4700, 4300 };
    V9X_D3D_RASTER_VERTEX q[4], r[4];
    int i;

    memset(colour, 0, sizeof(colour));
    memset(depths, 0xff, sizeof(depths));
    for (i = 0; i < 4; ++i) {
        corner(&q[i], px[i], py[i], a, b, 30000.0, 128);
        corner(&r[i], px[i], py[i], a, b, 30000.0, 255);
    }
    depth.write = 1ul;
    draw(q, 0, 1, 2);
    draw(q, 0, 2, 3);
    depth.write = 0ul;
    if (second == 0) { draw(r, 0, 1, 2); draw(r, 0, 2, 3); }
    if (second == 1) { draw(r, 1, 2, 0); draw(r, 2, 3, 0); }
    if (second == 2) { draw(r, 1, 2, 3); draw(r, 1, 3, 0); }
    covered = missed = 0;
    for (i = 0; i < W * H; ++i) {
        if (colour[i] != 0) {
            ++covered;
            if (colour[i] != 0xffff) { ++missed; }
        }
    }
    printf("%-28s slope %6.2f,%6.2f  pixels %ld  second pass missed %ld (%.2f%%)\n",
           name, a, b, covered, missed, 100.0 * missed / covered);
}

int main(void)
{
    static const double s[4][2] = { { 0.3, 0.0 }, { 0.0, 2.5 }, { 1.7, 0.4 }, { 12.0, 20.0 } };
    int i;
    target.pixels = colour; target.pitch = W * 2; target.width = W; target.height = H;
    target.format = V9X_D3D_RASTER_PIXFMT_RGB565;
    target.clip_right = W; target.clip_bottom = H;
    target.write_red = target.write_green = target.write_blue = 1ul;
    depth.pixels = depths; depth.pitch = W * 2; depth.compare = V9X_D3D_RASTER_CMP_LESSEQUAL;
    for (i = 0; i < 4; ++i) {
        run("same triangles", s[i][0], s[i][1], 0);
        run("same, corners rotated", s[i][0], s[i][1], 1);
        run("other diagonal", s[i][0], s[i][1], 2);
    }
    return 0;
}
