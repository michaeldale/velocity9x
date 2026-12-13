#include <stdio.h>
#include "velocity9x/startup_logo.h"

static V9X_STARTUP_LOGO scene;

static v9x_u32 submitted, batches, refuse;

static v9x_u32 V9X_R3D_CALL capture(const V9X_R3D_ABI_DRAW *draw,
                                    V9X_R3D_ABI_OUTCOME *outcome)
{
    ++batches;
    if (draw->struct_bytes != sizeof(*draw) || draw->generation != 17ul ||
        draw->triangle_count == 0ul || draw->triangle_count > V9X_R3D_ABI_BATCH_MAX ||
        draw->vertices != scene.vertices + submitted * 3ul ||
        draw->state.depth_enable != 0ul || draw->depth.surface != 0 ||
        draw->texture.storage != V9X_R3D_ABI_TEXTURE_NONE ||
        draw->state.write_mask != V9X_R3D_ABI_WRITE_RGB ||
        draw->state.scissor_right != 800ul || draw->state.scissor_bottom != 600ul ||
        (draw->target.surface == &scene) == (draw->raw_target.address == &scene)) {
        return V9X_R3D_RESULT_INVALID;
    }
    if (batches == refuse) {
        return V9X_R3D_RESULT_UNSUPPORTED;
    }
    outcome->submitted = draw->triangle_count;
    submitted += draw->triangle_count;
    return V9X_R3D_RESULT_OK;
}

static int check_batches(int raw, v9x_u32 fail_at)
{
    V9X_R3D_ABI_DRAW draw = {0};
    int ok;

    draw.generation = 17ul;
    if (raw) {
        draw.raw_target.address = &scene;
    } else {
        draw.target.surface = &scene;
    }
    submitted = batches = 0ul;
    refuse = fail_at;
    v9x_startup_logo_frame(&scene, 800ul, 600ul, 1500ul);
    ok = v9x_startup_logo_draw(&scene, &draw, capture, 800ul, 600ul);
    if (fail_at != 0ul) {
        return !ok && batches == fail_at &&
               submitted == (fail_at - 1ul) * V9X_R3D_ABI_BATCH_MAX;
    }
    return ok && batches == 2ul && submitted == scene.triangles;
}

static int check_mode(v9x_u32 width, v9x_u32 height)
{
    v9x_u32 ms;
    unsigned int i;
    float narrow = 0.0f;

    for (ms = 0ul; ms <= V9X_STARTUP_LOGO_MS; ++ms) {
        float left = (float)width, right = 0.0f;
        float near_z = 1.0f, far_z = 0.0f;
        int orange = 0, teal = 0, purple = 0;

        v9x_startup_logo_frame(&scene, width, height, ms);
        if (scene.triangles < 2u || scene.triangles >= V9X_STARTUP_LOGO_MAX ||
            scene.vertices[0].sx != 0.0f || scene.vertices[0].sy != 0.0f ||
            scene.vertices[2].sx != (float)width ||
            scene.vertices[2].sy != (float)height) {
            return 0;
        }
        if ((ms == 0ul || ms == V9X_STARTUP_LOGO_MS) && scene.triangles != 2u) {
            return 0;
        }
        for (i = 0u; i < 3u * scene.triangles; ++i) {
            const V9X_R3D_ABI_VERTEX *v = &scene.vertices[i];
            v9x_u32 color = v->color;

            if (!(v->sx >= 0.0f && v->sx <= (float)width &&
                  v->sy >= 0.0f && v->sy <= (float)height &&
                  v->sz >= 0.0f && v->sz <= 1.0f && v->rhw == 1.0f &&
                  (color >> 24) == 255ul)) {
                printf("Startup logo vertex %u outside mode at %lu ms\n", i, ms);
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

unsigned int v9x_run_startup_logo_tests(void)
{
    if (!check_batches(0, 0ul) || !check_batches(1, 0ul) ||
        !check_batches(0, 1ul) || !check_batches(1, 2ul) ||
        !check_mode(320ul, 200ul) || !check_mode(640ul, 480ul) ||
        !check_mode(1280ul, 1024ul) || !check_mode(1920ul, 1080ul)) {
        printf("FAIL 3D startup scene\n");
        return 1u;
    }
    return 0u;
}
