/*
 * Tests for the software renderer's queue (src\display32\d3d\d3d_soft_queue.c):
 * whatever the number of processors and however far each has come, the bytes
 * left are those of drawing every triangle whole, in order, on one.
 *
 * Processors are played one step at a time in a random order. That covers the
 * order of the work, not what real processors do to memory between them.
 */
#include <stdio.h>
#include <string.h>

#include "../../src/display32/d3d/d3d_soft_queue.h"

static unsigned int queue_failures = 0u;

#define QCHECK(expression) do { \
    if (!(expression)) { \
        printf("FAIL %s:%u: %s\n", __FILE__, (unsigned int)__LINE__, #expression); \
        ++queue_failures; \
    } \
} while (0)

/* Surfaces side by side in one block, as in video memory. Each is 64 by 128
 * at 16 bits with no padding, so a target can also be sampled. */
#define QUEUE_WIDTH    64u
#define QUEUE_HEIGHT   128u
#define QUEUE_PITCH    (QUEUE_WIDTH * 2u)
#define QUEUE_CELLS    (QUEUE_WIDTH * QUEUE_HEIGHT)
#define QUEUE_SURFACES 6u
#define QUEUE_MEMORY   (QUEUE_CELLS * QUEUE_SURFACES)

static v9x_u16 queue_shared[QUEUE_MEMORY];
static v9x_u16 queue_serial[QUEUE_MEMORY];
static V9X_SOFT_QUEUE queue_under_test;

static v9x_u32 queue_random(v9x_u32 *seed, v9x_u32 below)
{
    *seed = *seed * 1664525ul + 1013904223ul;
    *seed &= 0xfffffffful;
    return (*seed >> 8) % below;
}

static void queue_fill(void)
{
    unsigned int cell;

    for (cell = 0u; cell < QUEUE_MEMORY; ++cell) {
        queue_shared[cell] = (v9x_u16)(cell * 4139u);
        queue_serial[cell] = queue_shared[cell];
    }
}

/* A draw and what it points to, on either copy of the memory. */
typedef struct queue_scene {
    V9X_SOFT_QUEUE_DRAW draw;
    V9X_D3D_RASTER_TARGET target;
    V9X_D3D_RASTER_DEPTH depth;
    V9X_D3D_RASTER_TEXTURE texture;
    V9X_D3D_RASTER_ALPHA alpha;
} QUEUE_SCENE;

#define QUEUE_NONE 99u

static void queue_scene_set(QUEUE_SCENE *scene, v9x_u16 *memory,
                            unsigned int target, unsigned int depth,
                            unsigned int texture, int blend)
{
    memset(scene, 0, sizeof(*scene));
    scene->target.pixels = &memory[target * QUEUE_CELLS];
    scene->target.pitch = QUEUE_PITCH;
    scene->target.width = QUEUE_WIDTH;
    scene->target.height = QUEUE_HEIGHT;
    scene->target.format = V9X_D3D_RASTER_PIXFMT_RGB565;
    scene->target.clip_right = QUEUE_WIDTH;
    scene->target.clip_bottom = QUEUE_HEIGHT;
    scene->target.write_red = 1ul;
    scene->target.write_green = 1ul;
    scene->target.write_blue = 1ul;
    scene->draw.target = &scene->target;
    if (depth != QUEUE_NONE) {
        scene->depth.pixels = &memory[depth * QUEUE_CELLS];
        scene->depth.pitch = QUEUE_PITCH;
        scene->depth.compare = V9X_D3D_RASTER_CMP_LESSEQUAL;
        scene->depth.write = 1ul;
        scene->draw.depth = &scene->depth;
    }
    if (texture != QUEUE_NONE) {
        scene->texture.pixels = &memory[texture * QUEUE_CELLS];
        scene->texture.pitch = QUEUE_PITCH;
        scene->texture.width = QUEUE_WIDTH;
        scene->texture.height = QUEUE_HEIGHT;
        scene->texture.format = V9X_D3D_RASTER_TEXFMT_RGB565;
        scene->texture.filter = V9X_D3D_RASTER_FILTER_LINEAR;
        scene->texture.blend = V9X_D3D_RASTER_BLEND_MODULATE;
        scene->texture.address = V9X_D3D_RASTER_ADDRESS_WRAP;
        scene->texture.alpha = V9X_D3D_RASTER_TEXALPHA_IGNORE;
        scene->texture.mip = V9X_D3D_RASTER_MIP_NONE;
        scene->draw.texture = &scene->texture;
    }
    if (blend) {
        scene->alpha.src = V9X_D3D_RASTER_BLEND_SRC_SRCALPHA;
        scene->alpha.dst = V9X_D3D_RASTER_BLEND_DST_INVSRCALPHA;
        scene->draw.alpha = &scene->alpha;
    }
}

/* A triangle within `size` pixels of a random corner. */
static void queue_triangle(V9X_D3D_RASTER_VERTEX *triangle, v9x_u32 *seed,
                           v9x_u32 size)
{
    v9x_u32 left = queue_random(seed, QUEUE_WIDTH * 16ul);
    v9x_u32 top = queue_random(seed, QUEUE_HEIGHT * 16ul);
    unsigned int corner;

    memset(triangle, 0, sizeof(*triangle) * 3u);
    for (corner = 0u; corner < 3u; ++corner) {
        v9x_u32 x = left + queue_random(seed, size * 16ul);
        v9x_u32 y = top + queue_random(seed, size * 16ul);

        if (x > QUEUE_WIDTH * 16ul) {
            x = QUEUE_WIDTH * 16ul;
        }
        if (y > QUEUE_HEIGHT * 16ul) {
            y = QUEUE_HEIGHT * 16ul;
        }
        triangle[corner].x = (v9x_s32)x;
        triangle[corner].y = (v9x_s32)y;
        triangle[corner].z = (v9x_s32)queue_random(seed, 65536ul);
        triangle[corner].u = (v9x_s32)queue_random(seed, 131072ul);
        triangle[corner].v = (v9x_s32)queue_random(seed, 131072ul);
        triangle[corner].red = (v9x_s32)queue_random(seed, 256ul);
        triangle[corner].green = (v9x_s32)queue_random(seed, 256ul);
        triangle[corner].blue = (v9x_s32)queue_random(seed, 256ul);
        triangle[corner].alpha = (v9x_s32)queue_random(seed, 256ul);
        /* Perspective as well: it takes the rasterizer's other path. */
        triangle[corner].q =
            (v9x_s32)(1ul + queue_random(seed, V9X_D3D_RASTER_Q_ONE));
        triangle[corner].fog = 255l;
    }
}

static int queue_draw_whole(const V9X_SOFT_QUEUE_DRAW *draw,
                            const V9X_D3D_RASTER_VERTEX *triangle)
{
    return v9x_d3d_raster_triangle2(draw->target, draw->depth, draw->texture,
                                    draw->texture1, draw->alpha,
                                    draw->alpha_test, draw->fog, triangle);
}

/* The bands of all processors make the triangle; each writes only its own;
 * one the mask leaves out writes nothing. */
static void test_bands_make_the_triangle(void)
{
    v9x_u32 seed = 0x2468ul;
    unsigned int cores;
    unsigned int skipped = 0u;

    for (cores = 1u; cores <= (unsigned int)V9X_SOFT_QUEUE_CORES; ++cores) {
        unsigned int count;

        queue_fill();
        for (count = 0u; count < 300u; ++count) {
            QUEUE_SCENE shared;
            QUEUE_SCENE serial;
            V9X_D3D_RASTER_VERTEX triangle[3];
            v9x_u32 touched;
            v9x_u32 top = queue_random(&seed, 40ul);
            unsigned int texture = count % 3u != 0u ? 2u : QUEUE_NONE;
            unsigned int step;

            queue_scene_set(&shared, queue_shared, 0u, 1u, texture,
                            (int)(count & 1u));
            queue_scene_set(&serial, queue_serial, 0u, 1u, texture,
                            (int)(count & 1u));
            /* A scissor that starts and ends inside bands. */
            shared.target.clip_top = top;
            serial.target.clip_top = top;
            shared.target.clip_bottom = QUEUE_HEIGHT - top / 2ul;
            serial.target.clip_bottom = shared.target.clip_bottom;
            queue_triangle(triangle, &seed, count % 5u == 0u ? 128ul : 12ul);
            QCHECK(queue_draw_whole(&serial.draw, triangle) != 0);
            touched = v9x_soft_queue_touched(&shared.target, triangle, cores);
            /* The last processor first: no order between them is needed. */
            for (step = cores; step-- != 0u;) {
                static v9x_u16 before[QUEUE_CELLS * 2u];
                unsigned int cell;

                memcpy(before, queue_shared, sizeof(before));
                v9x_soft_queue_draw_bands(&shared.draw, triangle, step,
                                          cores);
                if ((touched & (1ul << step)) == 0ul) {
                    ++skipped;
                    QCHECK(memcmp(before, queue_shared, sizeof(before)) == 0);
                }
                for (cell = 0u; cell < QUEUE_CELLS * 2u; ++cell) {
                    unsigned int row = cell % QUEUE_CELLS / QUEUE_WIDTH;

                    if (before[cell] != queue_shared[cell] &&
                        (row >> V9X_SOFT_QUEUE_BAND_SHIFT) % cores != step) {
                        QCHECK(!"a row of another processor was written");
                        return;
                    }
                }
            }
            if (memcmp(queue_shared, queue_serial, sizeof(queue_shared)) !=
                0) {
                QCHECK(!"bands differ from the whole triangle");
                return;
            }
        }
    }
    QCHECK(skipped > 1000u);
}

static void queue_step(v9x_u32 core)
{
    if (v9x_soft_queue_draw_next(&queue_under_test, core)) {
        ++queue_under_test.part[core].drawn;
    }
}

static void queue_finish(v9x_u32 *seed)
{
    while (!v9x_soft_queue_empty(&queue_under_test)) {
        queue_step(queue_random(seed, queue_under_test.cores));
    }
}

/* Random draws, targets that later become textures among them, against the
 * same drawn in order. The counters start short of wrapping. */
static void queue_play(v9x_u32 cores, v9x_u32 seed, unsigned int *full_seen)
{
    unsigned int batch;
    unsigned int joined = 0u;
    unsigned int conflicts = 0u;
    unsigned int full = 0u;
    unsigned int alone = 0u;
    int drawn_to = 0;
    v9x_u32 core;

    queue_fill();
    QCHECK(v9x_soft_queue_init(&queue_under_test, cores) != 0);
    queue_under_test.ready = 0xffffff00ul;
    for (core = 0ul; core < cores; ++core) {
        queue_under_test.part[core].drawn = 0xffffff00ul;
    }
    for (batch = 0u; batch < 1200u; ++batch) {
        QUEUE_SCENE shared;
        QUEUE_SCENE serial;
        /* Mostly the frame, now and then a surface drawn to be sampled. */
        unsigned int target =
            queue_random(&seed, 40ul) == 0ul ? 2u : 0u;
        unsigned int texture = 2u + (unsigned int)queue_random(&seed, 4ul);
        unsigned int depth = queue_random(&seed, 3ul) != 0ul ? 1u : QUEUE_NONE;
        int blend = (int)queue_random(&seed, 2ul);
        v9x_u32 triangles = queue_random(&seed, 6ul);
        v9x_u32 index;
        v9x_u32 answer;

        /* Sampled straight after it was drawn, while others still draw it. */
        if (drawn_to) {
            texture = 2u;
        }
        drawn_to = target == 2u;
        if (batch % 100u == 99u) {
            triangles = V9X_SOFT_QUEUE_TRIANGLES + 40ul;
        }
        queue_scene_set(&shared, queue_shared, target, depth, texture, blend);
        queue_scene_set(&serial, queue_serial, target, depth, texture, blend);
        for (;;) {
            int was_empty = v9x_soft_queue_empty(&queue_under_test);

            answer = v9x_soft_queue_admit(&queue_under_test, &shared.draw);
            if (answer == V9X_SOFT_QUEUE_ADMITTED) {
                joined += was_empty ? 0u : 1u;
                break;
            }
            if (answer == V9X_SOFT_QUEUE_FULL) {
                ++full;
                queue_step(queue_random(&seed, cores));
                continue;
            }
            if (answer == V9X_SOFT_QUEUE_CONFLICT && !was_empty) {
                ++conflicts;
                queue_finish(&seed);
                continue;
            }
            QCHECK(answer == V9X_SOFT_QUEUE_ALONE);
            ++alone;
            queue_finish(&seed);
            break;
        }
        /* The caller's state is gone once its call returns. */
        for (index = 0ul; index < triangles; ++index) {
            V9X_D3D_RASTER_VERTEX triangle[3];
            V9X_D3D_RASTER_VERTEX *slot;
            v9x_u32 steps;

            queue_triangle(triangle, &seed,
                           drawn_to || queue_random(&seed, 8ul) == 0ul ? 100ul
                                                                       : 10ul);
            QCHECK(queue_draw_whole(&serial.draw, triangle) != 0);
            if (answer == V9X_SOFT_QUEUE_ALONE) {
                QCHECK(queue_draw_whole(&shared.draw, triangle) != 0);
                continue;
            }
            while ((slot = v9x_soft_queue_next(&queue_under_test)) == 0) {
                queue_step(queue_random(&seed, cores));
            }
            memcpy(slot, triangle, sizeof(triangle));
            ++queue_under_test.ready;
            /* Fewer steps than work, so that the processors fall behind. */
            steps = queue_random(&seed, cores + 1ul);
            while (steps-- != 0ul) {
                queue_step(queue_random(&seed, cores));
            }
        }
        if (answer != V9X_SOFT_QUEUE_ALONE) {
            memset(&shared, 0xa5, sizeof(shared));
        }
    }
    queue_finish(&seed);
    QCHECK(memcmp(queue_shared, queue_serial, sizeof(queue_shared)) == 0);
    /* Or the run proved nothing. */
    QCHECK(joined > 300u);
    QCHECK(conflicts > 10u);
    QCHECK(alone > 0u);
    *full_seen += full;
    QCHECK(queue_under_test.ready < 0xffffff00ul);
}

static void test_queue_is_the_serial_picture(void)
{
    v9x_u32 seed;
    unsigned int full = 0u;

    for (seed = 1ul; seed <= 6ul; ++seed) {
        queue_play(2ul, seed * 7919ul, &full);
        queue_play(3ul, seed * 104729ul, &full);
        queue_play(4ul, seed * 1299709ul, &full);
        queue_play(V9X_SOFT_QUEUE_CORES, seed * 15485863ul, &full);
    }
    QCHECK(full > 20u);
}

/* Hands over one small triangle and leaves it undrawn. */
static void queue_hold(const V9X_SOFT_QUEUE_DRAW *draw)
{
    V9X_D3D_RASTER_VERTEX *slot;
    v9x_u32 seed = 5ul;

    QCHECK(v9x_soft_queue_init(&queue_under_test, 4ul) != 0);
    QCHECK(v9x_soft_queue_next(&queue_under_test) == 0);
    QCHECK(v9x_soft_queue_admit(&queue_under_test, draw) ==
           V9X_SOFT_QUEUE_ADMITTED);
    slot = v9x_soft_queue_next(&queue_under_test);
    QCHECK(slot != 0);
    if (slot != 0) {
        queue_triangle(slot, &seed, 8ul);
        ++queue_under_test.ready;
    }
}

static void test_admission(void)
{
    QUEUE_SCENE first;
    QUEUE_SCENE next;
    v9x_u32 seed = 9ul;

    queue_fill();
    QCHECK(v9x_soft_queue_init(&queue_under_test, 0ul) == 0);
    QCHECK(v9x_soft_queue_init(&queue_under_test,
                               V9X_SOFT_QUEUE_CORES + 1ul) == 0);

    /* Another texture on the same target and depth: the ordinary case. */
    queue_scene_set(&first, queue_shared, 0u, 1u, 2u, 0);
    queue_hold(&first.draw);
    queue_scene_set(&next, queue_shared, 0u, 1u, 3u, 1);
    QCHECK(v9x_soft_queue_admit(&queue_under_test, &next.draw) ==
           V9X_SOFT_QUEUE_ADMITTED);

    /* Drawing into a texture still being sampled. */
    queue_hold(&first.draw);
    queue_scene_set(&next, queue_shared, 2u, QUEUE_NONE, QUEUE_NONE, 0);
    QCHECK(v9x_soft_queue_admit(&queue_under_test, &next.draw) ==
           V9X_SOFT_QUEUE_CONFLICT);
    queue_finish(&seed);
    QCHECK(v9x_soft_queue_admit(&queue_under_test, &next.draw) ==
           V9X_SOFT_QUEUE_ADMITTED);

    /* Sampling a target, then a depth buffer, still being drawn. */
    queue_hold(&first.draw);
    queue_scene_set(&next, queue_shared, 4u, QUEUE_NONE, 0u, 0);
    QCHECK(v9x_soft_queue_admit(&queue_under_test, &next.draw) ==
           V9X_SOFT_QUEUE_CONFLICT);
    queue_scene_set(&next, queue_shared, 4u, QUEUE_NONE, 1u, 0);
    QCHECK(v9x_soft_queue_admit(&queue_under_test, &next.draw) ==
           V9X_SOFT_QUEUE_CONFLICT);

    /* The same memory at other rows: a cell changes processors. */
    queue_hold(&first.draw);
    queue_scene_set(&next, queue_shared, 0u, QUEUE_NONE, QUEUE_NONE, 0);
    next.target.pixels = &queue_shared[QUEUE_WIDTH];
    next.target.height = QUEUE_HEIGHT - 1u;
    next.target.clip_bottom = QUEUE_HEIGHT - 1u;
    QCHECK(v9x_soft_queue_admit(&queue_under_test, &next.draw) ==
           V9X_SOFT_QUEUE_CONFLICT);

    /* The next surface in memory only touches the first. */
    queue_scene_set(&next, queue_shared, 4u, 3u, QUEUE_NONE, 0);
    QCHECK(v9x_soft_queue_admit(&queue_under_test, &next.draw) ==
           V9X_SOFT_QUEUE_ADMITTED);

    /* Sampling itself is one processor's work even on an empty queue. */
    QCHECK(v9x_soft_queue_init(&queue_under_test, 4ul) != 0);
    queue_scene_set(&next, queue_shared, 0u, 1u, 0u, 0);
    QCHECK(v9x_soft_queue_admit(&queue_under_test, &next.draw) ==
           V9X_SOFT_QUEUE_ALONE);

    /* What the rasterizer refuses never gets in. */
    queue_scene_set(&next, queue_shared, 0u, 1u, 2u, 1);
    next.alpha.src = 77ul;
    QCHECK(v9x_soft_queue_admit(&queue_under_test, &next.draw) ==
           V9X_SOFT_QUEUE_REFUSED);
    queue_scene_set(&next, queue_shared, 0u, 1u, 2u, 0);
    next.texture.width = 6ul;
    QCHECK(v9x_soft_queue_admit(&queue_under_test, &next.draw) ==
           V9X_SOFT_QUEUE_REFUSED);
    QCHECK(v9x_soft_queue_next(&queue_under_test) == 0);
}

/* A state's slot is used again only when the slowest processor is past its
 * last triangle. */
static void test_state_slots(void)
{
    QUEUE_SCENE scene;
    v9x_u32 seed = 3ul;
    v9x_u32 index;
    v9x_u32 core;

    queue_fill();
    queue_scene_set(&scene, queue_shared, 0u, 1u, 2u, 0);
    QCHECK(v9x_soft_queue_init(&queue_under_test, 3ul) != 0);
    for (index = 0ul; index < V9X_SOFT_QUEUE_STATES; ++index) {
        v9x_u32 count;

        QCHECK(v9x_soft_queue_admit(&queue_under_test, &scene.draw) ==
               V9X_SOFT_QUEUE_ADMITTED);
        for (count = 0ul; count < 2ul; ++count) {
            V9X_D3D_RASTER_VERTEX *slot =
                v9x_soft_queue_next(&queue_under_test);

            QCHECK(slot != 0);
            if (slot != 0) {
                queue_triangle(slot, &seed, 8ul);
                ++queue_under_test.ready;
            }
        }
    }
    QCHECK(v9x_soft_queue_admit(&queue_under_test, &scene.draw) ==
           V9X_SOFT_QUEUE_FULL);
    for (core = 0ul; core < 3ul; ++core) {
        queue_step(core);
    }
    /* One triangle of the first state is left to everybody. */
    QCHECK(v9x_soft_queue_admit(&queue_under_test, &scene.draw) ==
           V9X_SOFT_QUEUE_FULL);
    queue_step(0ul);
    queue_step(1ul);
    QCHECK(v9x_soft_queue_admit(&queue_under_test, &scene.draw) ==
           V9X_SOFT_QUEUE_FULL);
    queue_step(2ul);
    QCHECK(v9x_soft_queue_admit(&queue_under_test, &scene.draw) ==
           V9X_SOFT_QUEUE_ADMITTED);
    QCHECK(v9x_soft_queue_admit(&queue_under_test, &scene.draw) ==
           V9X_SOFT_QUEUE_FULL);
}

/* A mip level is its own memory, and is kept when the caller's list goes. */
static void test_mip_levels(void)
{
    QUEUE_SCENE scene;
    QUEUE_SCENE next;
    V9X_D3D_RASTER_LEVEL level;

    queue_fill();
    queue_scene_set(&scene, queue_shared, 0u, QUEUE_NONE, 2u, 0);
    level.pixels = &queue_shared[3u * QUEUE_CELLS];
    level.pitch = QUEUE_PITCH / 2u;
    level.width = QUEUE_WIDTH / 2u;
    level.height = QUEUE_HEIGHT / 2u;
    scene.texture.mip = V9X_D3D_RASTER_MIP_LINEAR;
    scene.texture.mip_count = 1ul;
    scene.texture.mips = &level;
    queue_hold(&scene.draw);
    QCHECK(queue_under_test.state[0].use.texture->mips != &level);
    QCHECK(queue_under_test.state[0].use.texture->mips[0].pixels ==
           level.pixels);
    queue_scene_set(&next, queue_shared, 3u, QUEUE_NONE, QUEUE_NONE, 0);
    QCHECK(v9x_soft_queue_admit(&queue_under_test, &next.draw) ==
           V9X_SOFT_QUEUE_CONFLICT);
}

unsigned int v9x_run_d3d_soft_queue_tests(void)
{
    test_bands_make_the_triangle();
    test_queue_is_the_serial_picture();
    test_admission();
    test_state_slots();
    test_mip_levels();
    return queue_failures;
}
