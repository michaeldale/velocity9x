#include <stdio.h>
#include "../../src/glide/glide_splash.h"

static V9X_GLIDE_SPLASH scene;

static int check_mode(v9x_u32 width, v9x_u32 height)
{
    v9x_u32 ms;
    unsigned int i;
    float narrow = 0.0f;

    for (ms = 0ul; ms <= V9X_GLIDE_SPLASH_MS; ++ms) {
        float left = (float)width, right = 0.0f;
        float near_z = 1.0f, far_z = 0.0f;
        int orange = 0, teal = 0, purple = 0;

        v9x_glide_splash_frame(&scene, width, height, ms);
        if (scene.triangles < 2u || scene.triangles >= V9X_GLIDE_SPLASH_MAX ||
            scene.vertices[0].sx != 0.0f || scene.vertices[0].sy != 0.0f ||
            scene.vertices[2].sx != (float)width ||
            scene.vertices[2].sy != (float)height) {
            return 0;
        }
        if ((ms == 0ul || ms == V9X_GLIDE_SPLASH_MS) && scene.triangles != 2u) {
            return 0;
        }
        for (i = 0u; i < 3u * scene.triangles; ++i) {
            const V9X_R3D_ABI_VERTEX *v = &scene.vertices[i];
            v9x_u32 color = v->color;

            if (!(v->sx >= 0.0f && v->sx <= (float)width &&
                  v->sy >= 0.0f && v->sy <= (float)height &&
                  v->sz >= 0.0f && v->sz <= 1.0f && v->rhw == 1.0f &&
                  (color >> 24) == 255ul)) {
                printf("Glide logo vertex %u outside mode at %lu ms\n", i, ms);
                return 0;
            }
            if (i < 6u) {
                if (color != 0xFF000000ul) {
                    return 0;
                }
                continue;
            }
            if (v->sx < left) { left = v->sx; }
            if (v->sx > right) { right = v->sx; }
            if (v->sz < near_z) { near_z = v->sz; }
            if (v->sz > far_z) { far_z = v->sz; }
            if ((color & 0xFFFF00FFul) == 0xFFFF0006ul) { orange = 1; }
            if (color == 0xFF00C6D3ul) { teal = 1; }
            if (color == 0xFF762DEAul) { purple = 1; }
        }
        if (ms == 130ul) {
            narrow = right - left;
            if (far_z - near_z < 0.4f) {
                return 0;
            }
        }
        if (ms == 500ul && right - left < 2.0f * narrow) {
            return 0;
        }
        if (ms == 1550ul && (!orange || !teal || !purple ||
            scene.triangles <= V9X_R3D_ABI_BATCH_MAX)) {
            return 0;
        }
    }
    return 1;
}

unsigned int v9x_run_glide_splash_tests(void)
{
    if (!check_mode(320ul, 200ul) || !check_mode(640ul, 480ul) ||
        !check_mode(1280ul, 1024ul) || !check_mode(1920ul, 1080ul)) {
        printf("FAIL Glide startup scene\n");
        return 1u;
    }
    return 0u;
}
