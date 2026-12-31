/* Cost of choosing a level per pixel: one receding, tiled, bilinear floor. */
#include <stdio.h>
#include <string.h>
#include <windows.h>
#include "d3d_raster.h"
#define W 640
#define H 480
static v9x_u16 colour[W * H], depths[W * H], tex[256 * 256 * 2];
static v9x_u32 crc(void) { v9x_u32 h = 2166136261ul; long i; for (i = 0; i < W * H; ++i) h = (h ^ colour[i]) * 16777619ul; return h; }
int main(void)
{
    V9X_D3D_RASTER_TARGET t; V9X_D3D_RASTER_DEPTH d; V9X_D3D_RASTER_TEXTURE x; V9X_D3D_RASTER_LEVEL m[9];
    V9X_D3D_RASTER_VERTEX v[4], tri[3]; LARGE_INTEGER f, a, b; int mode, persp, i, n; long off = 0, s;
    memset(&t, 0, sizeof t); memset(&d, 0, sizeof d); memset(&x, 0, sizeof x); memset(v, 0, sizeof v);
    for (i = 0; i < 256 * 256 * 2; ++i) tex[i] = (v9x_u16)(i * 40503u);
    t.pixels = colour; t.pitch = W * 2; t.width = W; t.height = H; t.format = V9X_D3D_RASTER_PIXFMT_RGB565;
    t.clip_right = W; t.clip_bottom = H; t.write_red = t.write_green = t.write_blue = 1;
    d.pixels = depths; d.pitch = W * 2; d.compare = V9X_D3D_RASTER_CMP_ALWAYS; d.write = 1;
    x.pixels = tex; x.pitch = 512; x.width = x.height = 256; x.format = V9X_D3D_RASTER_TEXFMT_RGB565;
    x.filter = V9X_D3D_RASTER_FILTER_LINEAR; x.blend = V9X_D3D_RASTER_BLEND_MODULATE; x.alpha = V9X_D3D_RASTER_TEXALPHA_IGNORE;
    x.address = V9X_D3D_RASTER_ADDRESS_WRAP; x.mips = m;
    off = 256 * 256; for (s = 128, i = 0; s >= 1; s >>= 1, ++i) { m[i].pixels = tex + off; m[i].pitch = s * 2; m[i].width = m[i].height = s; off += s * s; }
    for (i = 0; i < 4; ++i) { v[i].x = (i == 1 || i == 2) ? W * 16 : 0; v[i].y = i >= 2 ? H * 16 : 0; v[i].z = 30000;
        v[i].u = (i == 1 || i == 2) ? 8 * 65536l : 0; v[i].v = i >= 2 ? 0 : 20 * 65536l; v[i].red = v[i].green = v[i].blue = 200; v[i].alpha = v[i].fog = 255; }
    QueryPerformanceFrequency(&f);
    for (persp = 0; persp < 2; ++persp) for (mode = 1; mode <= 3; ++mode) { double best = 1e9;
        for (i = 0; i < 4; ++i) v[i].q = (persp && i < 2) ? 65536l / 16 : 65536l;
        x.mip = mode; x.mip_count = mode == 1 ? 0 : 8;
        for (n = 0; n < 25; ++n) { double ns; QueryPerformanceCounter(&a);
            tri[0] = v[0]; tri[1] = v[1]; tri[2] = v[2]; if (!v9x_d3d_raster_triangle_rows(&t, &d, &x, 0, 0, 0, 0, 0, tri, 1, 0)) puts("refused");
            tri[1] = v[2]; tri[2] = v[3]; v9x_d3d_raster_triangle_rows(&t, &d, &x, 0, 0, 0, 0, 0, tri, 1, 0);
            QueryPerformanceCounter(&b); ns = 1e9 * (b.QuadPart - a.QuadPart) / f.QuadPart / (W * H); if (ns < best) best = ns; }
        printf("%s mip=%d  %6.1f ns a pixel  %08lX\n", persp ? "perspective" : "affine     ", mode, best, (unsigned long)crc()); }
    return 0;
}
