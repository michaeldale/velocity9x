/*
 * Tests for the neutral core's clipper and list builder.
 *
 * Written as characterisation of what d3d_core.c did before Phase 1a of the
 * OpenGL plan moved the code: each case states the behaviour the D3D
 * regression set on the guests depends on - the clipper refusing a NaN
 * with a count, the right and bottom edges at width and height rather than
 * the last pixel, perspective-correct texture coordinates at a cut only when
 * rhw differs, runs of on-target triangles going through as windows on the
 * caller's array, a culled triangle ending a run and not being sent, a
 * refused triangle failing the call without stopping the rest of the list.
 *
 * The vertex layout is held against V9X_D3DTLVERTEX field by field in
 * d3d_core.c, at compile time, where both types are visible; the ABI header
 * that declares the D3D one is Windows-facing and stays out of the host
 * build. Here only the size is checked.
 */
#include <stdio.h>
#include <stddef.h>

#include "../../src/display32/r3d/r3d.h"

static unsigned int clip_failures = 0u;

#define CLCHECK(expression) do { \
    if (!(expression)) { \
        printf("FAIL %s:%u: %s\n", __FILE__, (unsigned int)__LINE__, #expression); \
        ++clip_failures; \
    } \
} while (0)

#define CLIP_WIDTH  640.0f
#define CLIP_HEIGHT 480.0f

static V9X_R3D_VERTEX clip_vertex(float x, float y, float rhw,
                                  unsigned long color, float u, float v)
{
    V9X_R3D_VERTEX vertex;

    vertex.sx = x;
    vertex.sy = y;
    vertex.sz = 0.5f;
    vertex.rhw = rhw;
    vertex.color = color;
    vertex.specular = 0xff000000ul;
    vertex.tu = u;
    vertex.tv = v;
    return vertex;
}

static float clip_nan(void)
{
    union {
        unsigned long bits;
        float value;
    } quiet;

    quiet.bits = 0x7fc00000ul;
    return quiet.value;
}

/* D3DTLVERTEX's layout, as d3dtypes.h fixes it: eight 4-byte fields in
 * this order. Through a table so the comparison is made at run time. */
static void test_vertex_matches_tlvertex(void)
{
    static const size_t offsets[8] = {
        offsetof(V9X_R3D_VERTEX, sx), offsetof(V9X_R3D_VERTEX, sy),
        offsetof(V9X_R3D_VERTEX, sz), offsetof(V9X_R3D_VERTEX, rhw),
        offsetof(V9X_R3D_VERTEX, color), offsetof(V9X_R3D_VERTEX, specular),
        offsetof(V9X_R3D_VERTEX, tu), offsetof(V9X_R3D_VERTEX, tv)
    };
    unsigned int index;

    for (index = 0u; index < 8u; ++index) {
        CLCHECK(offsets[index] == (size_t)index * 4u);
    }
    /* Through the loop variable so the compiler cannot fold the size test
     * to a constant and refuse the branch as unreachable. */
    CLCHECK(offsets[index - 1u] + 4u == sizeof(V9X_R3D_VERTEX));
}

static void test_on_target_edges_included(void)
{
    V9X_R3D_VERTEX tri[3];

    tri[0] = clip_vertex(0.0f, 0.0f, 1.0f, 0xffffffff, 0.0f, 0.0f);
    tri[1] = clip_vertex(CLIP_WIDTH, 0.0f, 1.0f, 0xffffffff, 1.0f, 0.0f);
    tri[2] = clip_vertex(0.0f, CLIP_HEIGHT, 1.0f, 0xffffffff, 0.0f, 1.0f);
    CLCHECK(v9x_r3d_triangle_on_target(tri, CLIP_WIDTH, CLIP_HEIGHT) == 1);

    tri[1].sx = CLIP_WIDTH + 0.5f;
    CLCHECK(v9x_r3d_triangle_on_target(tri, CLIP_WIDTH, CLIP_HEIGHT) == 0);

    tri[1].sx = clip_nan();
    CLCHECK(v9x_r3d_triangle_on_target(tri, CLIP_WIDTH, CLIP_HEIGHT) == 0);
}

static void test_reach_and_nan_refuse(void)
{
    V9X_R3D_VERTEX tri[3];
    V9X_R3D_VERTEX out[V9X_R3D_CLIP_MAX_VERTICES];

    tri[0] = clip_vertex(10.0f, 10.0f, 1.0f, 0xffffffff, 0.0f, 0.0f);
    tri[1] = clip_vertex(V9X_R3D_CLIP_REACH, 10.0f, 1.0f, 0xffffffff, 1.0f, 0.0f);
    tri[2] = clip_vertex(10.0f, 50.0f, 1.0f, 0xffffffff, 0.0f, 1.0f);
    /* The reach is half-open: exactly +limit is outside, -limit is inside. */
    CLCHECK(v9x_r3d_clip_triangle(tri, CLIP_WIDTH, CLIP_HEIGHT, out) == -1);
    tri[1].sx = -V9X_R3D_CLIP_REACH;
    CLCHECK(v9x_r3d_clip_triangle(tri, CLIP_WIDTH, CLIP_HEIGHT, out) >= 0);

    tri[1].sx = clip_nan();
    CLCHECK(v9x_r3d_clip_triangle(tri, CLIP_WIDTH, CLIP_HEIGHT, out) == -1);
    tri[1].sx = 100.0f;
    tri[1].sy = clip_nan();
    CLCHECK(v9x_r3d_clip_triangle(tri, CLIP_WIDTH, CLIP_HEIGHT, out) == -1);
}

static void test_inside_triangle_is_unchanged(void)
{
    V9X_R3D_VERTEX tri[3];
    V9X_R3D_VERTEX out[V9X_R3D_CLIP_MAX_VERTICES];
    int count;

    tri[0] = clip_vertex(10.0f, 10.0f, 1.0f, 0xff112233, 0.0f, 0.0f);
    tri[1] = clip_vertex(100.0f, 20.0f, 0.5f, 0xff445566, 1.0f, 0.0f);
    tri[2] = clip_vertex(30.0f, 90.0f, 2.0f, 0xff778899, 0.0f, 1.0f);
    count = v9x_r3d_clip_triangle(tri, CLIP_WIDTH, CLIP_HEIGHT, out);
    CLCHECK(count == 3);
    CLCHECK(out[0].sx == 10.0f && out[1].sx == 100.0f && out[2].sy == 90.0f);
    CLCHECK(out[1].color == 0xff445566ul && out[2].rhw == 2.0f);
}

/* A triangle sticking past the right edge is cut exactly at width. */
static void test_cut_at_width_not_last_pixel(void)
{
    V9X_R3D_VERTEX tri[3];
    V9X_R3D_VERTEX out[V9X_R3D_CLIP_MAX_VERTICES];
    int count;
    int index;
    int at_edge = 0;

    tri[0] = clip_vertex(600.0f, 100.0f, 1.0f, 0xff000000, 0.0f, 0.0f);
    tri[1] = clip_vertex(680.0f, 100.0f, 1.0f, 0xff000000, 1.0f, 0.0f);
    tri[2] = clip_vertex(600.0f, 180.0f, 1.0f, 0xff000000, 0.0f, 1.0f);
    count = v9x_r3d_clip_triangle(tri, CLIP_WIDTH, CLIP_HEIGHT, out);
    CLCHECK(count == 4);
    for (index = 0; index < count; ++index) {
        CLCHECK(out[index].sx <= CLIP_WIDTH);
        if (out[index].sx == CLIP_WIDTH) {
            ++at_edge;
        }
    }
    CLCHECK(at_edge == 2);
}

/* Off every edge at once: the corner of a big triangle leaves a fan of the
 * target's shape. */
static void test_covering_triangle_becomes_target(void)
{
    V9X_R3D_VERTEX tri[3];
    V9X_R3D_VERTEX out[V9X_R3D_CLIP_MAX_VERTICES];
    int count;
    int index;

    /* The hypotenuse is x + y = 1200, past the far corner's 1120, so the
     * whole target is inside and only the four edges cut. */
    tri[0] = clip_vertex(-100.0f, -100.0f, 1.0f, 0xffffffff, 0.0f, 0.0f);
    tri[1] = clip_vertex(1300.0f, -100.0f, 1.0f, 0xffffffff, 1.0f, 0.0f);
    tri[2] = clip_vertex(-100.0f, 1300.0f, 1.0f, 0xffffffff, 0.0f, 1.0f);
    count = v9x_r3d_clip_triangle(tri, CLIP_WIDTH, CLIP_HEIGHT, out);
    CLCHECK(count == 4);
    for (index = 0; index < count; ++index) {
        CLCHECK(out[index].sx >= 0.0f && out[index].sx <= CLIP_WIDTH);
        CLCHECK(out[index].sy >= 0.0f && out[index].sy <= CLIP_HEIGHT);
    }
}

/* Entirely off the target: nothing is left and nothing is refused. */
static void test_offscreen_triangle_is_empty(void)
{
    V9X_R3D_VERTEX tri[3];
    V9X_R3D_VERTEX out[V9X_R3D_CLIP_MAX_VERTICES];

    tri[0] = clip_vertex(700.0f, 10.0f, 1.0f, 0xffffffff, 0.0f, 0.0f);
    tri[1] = clip_vertex(800.0f, 10.0f, 1.0f, 0xffffffff, 1.0f, 0.0f);
    tri[2] = clip_vertex(700.0f, 90.0f, 1.0f, 0xffffffff, 0.0f, 1.0f);
    CLCHECK(v9x_r3d_clip_triangle(tri, CLIP_WIDTH, CLIP_HEIGHT, out) == 0);
}

/*
 * The cut vertex: colour and rhw blend linearly; tu blends linearly when
 * rhw is equal at both ends and as (tu*rhw)/rhw when it is not.
 */
static void test_cut_interpolation(void)
{
    V9X_R3D_VERTEX tri[3];
    V9X_R3D_VERTEX out[V9X_R3D_CLIP_MAX_VERTICES];
    int count;
    int index;
    int found = 0;

    /* A horizontal edge from x=560 to x=720 at y=100, cut at 640: halfway.
     * Colour 0x00..0x80 halfway is 0x40, no rounding tie. */
    tri[0] = clip_vertex(560.0f, 100.0f, 1.0f, 0xff000000, 0.0f, 0.0f);
    tri[1] = clip_vertex(720.0f, 100.0f, 1.0f, 0xff808080, 1.0f, 0.0f);
    tri[2] = clip_vertex(560.0f, 200.0f, 1.0f, 0xff000000, 0.0f, 1.0f);
    count = v9x_r3d_clip_triangle(tri, CLIP_WIDTH, CLIP_HEIGHT, out);
    for (index = 0; index < count; ++index) {
        if (out[index].sx == CLIP_WIDTH && out[index].sy == 100.0f) {
            CLCHECK(out[index].color == 0xff404040ul);
            CLCHECK(out[index].tu == 0.5f);
            found = 1;
        }
    }
    CLCHECK(found);

    /* The same edge with rhw 1 at one end and 3 at the other: the cut's rhw
     * is 2, and tu = ((0*1) + (1*3 - 0) * 0.5) / 2 = 0.75, not 0.5. */
    found = 0;
    tri[1].rhw = 3.0f;
    count = v9x_r3d_clip_triangle(tri, CLIP_WIDTH, CLIP_HEIGHT, out);
    for (index = 0; index < count; ++index) {
        if (out[index].sx == CLIP_WIDTH && out[index].sy == 100.0f) {
            CLCHECK(out[index].rhw == 2.0f);
            CLCHECK(out[index].tu == 0.75f);
            found = 1;
        }
    }
    CLCHECK(found);
}

/*
 * A two-unit triangle cut (v9x_r3d_clip_triangle_uv1): the same polygon as
 * the one-unit clip, vertex for vertex, and the second unit's coordinates
 * perspective-correct at each cut as the first's are. The edge of
 * test_cut_interpolation with rhw 1 and 3: tu1 at the cut is
 * (2*1 + (4*3 - 2*1) * 0.5) / 2 = 3.5, tv1 (4*1 + (4*3 - 4*1) * 0.5) / 2
 * = 4. A big lightmapped floor near the camera is this case (UT2004 on
 * the 4570, boot 241).
 */
static void test_cut_second_unit(void)
{
    V9X_R3D_VERTEX tri[3];
    V9X_R3D_VERTEX one[V9X_R3D_CLIP_MAX_VERTICES];
    V9X_R3D_VERTEX two[V9X_R3D_CLIP_MAX_VERTICES];
    V9X_R3D_VERTEX scratch[V9X_R3D_CLIP_MAX_VERTICES + 3u];
    float uv1[6];
    float out_uv1[2u * V9X_R3D_CLIP_MAX_VERTICES];
    int count;
    int index;
    int cut = 0;
    int kept = 0;

    tri[0] = clip_vertex(560.0f, 100.0f, 1.0f, 0xff000000, 0.0f, 0.0f);
    tri[1] = clip_vertex(720.0f, 100.0f, 3.0f, 0xff808080, 1.0f, 0.0f);
    tri[2] = clip_vertex(560.0f, 200.0f, 1.0f, 0xff000000, 0.0f, 1.0f);
    uv1[0] = 2.0f; uv1[1] = 4.0f;
    uv1[2] = 4.0f; uv1[3] = 4.0f;
    uv1[4] = 2.0f; uv1[5] = 8.0f;

    count = v9x_r3d_clip_triangle(tri, CLIP_WIDTH, CLIP_HEIGHT,
                                  one);
    CLCHECK(v9x_r3d_clip_triangle_uv1(tri, uv1, CLIP_WIDTH,
                                      CLIP_HEIGHT, scratch, two, out_uv1) ==
            count);
    for (index = 0; index < count; ++index) {
        CLCHECK(two[index].sx == one[index].sx &&
                two[index].sy == one[index].sy &&
                two[index].rhw == one[index].rhw &&
                two[index].color == one[index].color &&
                two[index].tu == one[index].tu &&
                two[index].tv == one[index].tv);
        if (two[index].sx == CLIP_WIDTH && two[index].sy == 100.0f) {
            CLCHECK(out_uv1[2 * index] == 3.5f &&
                    out_uv1[2 * index + 1] == 4.0f);
            cut = 1;
        }
        if (two[index].sx == 560.0f && two[index].sy == 100.0f) {
            CLCHECK(out_uv1[2 * index] == 2.0f &&
                    out_uv1[2 * index + 1] == 4.0f);
            kept = 1;
        }
    }
    CLCHECK(cut && kept);

    /* Refused as the one-unit clip refuses: a vertex past the reach. */
    tri[1].sx = V9X_R3D_CLIP_REACH;
    CLCHECK(v9x_r3d_clip_triangle_uv1(tri, uv1, CLIP_WIDTH,
                                      CLIP_HEIGHT, scratch, two, out_uv1) ==
            -1);
}

/* The list builder's sink: records every batch it is handed. */
typedef struct clip_batch_record {
    const V9X_R3D_VERTEX *vertices;
    v9x_u32 triangles;
} CLIP_BATCH_RECORD;

typedef struct clip_sink {
    CLIP_BATCH_RECORD batches[16];
    unsigned int count;
    unsigned int refuse_index;   /* batch number to decline, or 999 */
    unsigned long cull_mask;     /* bit n: triangle n is "culled" */
    const V9X_R3D_VERTEX *base;
    V9X_R3D_VERTEX captured[48];
    unsigned long captured_triangles;
} CLIP_SINK;

static int clip_batch(void *user, const V9X_R3D_VERTEX *vertices,
                      v9x_u32 triangle_count)
{
    CLIP_SINK *sink = (CLIP_SINK *)user;
    v9x_u32 vertex;

    if (sink->count < 16u) {
        sink->batches[sink->count].vertices = vertices;
        sink->batches[sink->count].triangles = triangle_count;
    }
    for (vertex = 0ul; vertex < triangle_count * 3ul &&
                           sink->captured_triangles * 3ul + vertex < 48ul;
         ++vertex) {
        sink->captured[sink->captured_triangles * 3ul + vertex] =
            vertices[vertex];
    }
    sink->captured_triangles += triangle_count;
    ++sink->count;
    return sink->count - 1u != sink->refuse_index;
}

static int clip_culled(void *user, const V9X_R3D_VERTEX *triangle)
{
    CLIP_SINK *sink = (CLIP_SINK *)user;
    unsigned long n = (unsigned long)(triangle - sink->base) / 3ul;

    return (sink->cull_mask & (1ul << n)) != 0ul;
}

static void clip_list_setup(V9X_R3D_LIST *list, CLIP_SINK *sink,
                            const V9X_R3D_VERTEX *base, v9x_u32 clip_in_core)
{
    unsigned int i;

    for (i = 0u; i < 16u; ++i) {
        sink->batches[i].vertices = 0;
        sink->batches[i].triangles = 0ul;
    }
    sink->count = 0u;
    sink->refuse_index = 999u;
    sink->cull_mask = 0ul;
    sink->base = base;
    sink->captured_triangles = 0ul;
    list->width = CLIP_WIDTH;
    list->height = CLIP_HEIGHT;
    list->clip_in_core = clip_in_core;
    list->batch = clip_batch;
    list->culled = clip_culled;
    list->user = sink;
    list->staging = 0;
    list->staging_triangles = 0ul;
    list->stats = 0;
    list->pixel_offset = 0.0f;
    list->clip_rect = 0;
    list->flat = 0ul;
}

static void clip_fill_inside(V9X_R3D_VERTEX *v, unsigned int triangles)
{
    unsigned int triangle;

    for (triangle = 0u; triangle < triangles; ++triangle) {
        float x = 10.0f + (float)triangle * 20.0f;
        unsigned long color = 0xff000000ul | (unsigned long)triangle;

        v[triangle * 3u] = clip_vertex(x, 10.0f, 1.0f, color, 0.0f, 0.0f);
        v[triangle * 3u + 1u] =
            clip_vertex(x + 10.0f, 10.0f, 1.0f, color, 1.0f, 0.0f);
        v[triangle * 3u + 2u] =
            clip_vertex(x, 20.0f, 1.0f, color, 0.0f, 1.0f);
    }
}

/* Four triangles: inside, crossing the right edge, inside, inside. */
static void clip_fill_list(V9X_R3D_VERTEX *v)
{
    v[0] = clip_vertex(10.0f, 10.0f, 1.0f, 0xffffffff, 0.0f, 0.0f);
    v[1] = clip_vertex(50.0f, 10.0f, 1.0f, 0xffffffff, 1.0f, 0.0f);
    v[2] = clip_vertex(10.0f, 50.0f, 1.0f, 0xffffffff, 0.0f, 1.0f);
    v[3] = clip_vertex(600.0f, 100.0f, 1.0f, 0xffffffff, 0.0f, 0.0f);
    v[4] = clip_vertex(680.0f, 100.0f, 1.0f, 0xffffffff, 1.0f, 0.0f);
    v[5] = clip_vertex(600.0f, 180.0f, 1.0f, 0xffffffff, 0.0f, 1.0f);
    v[6] = clip_vertex(100.0f, 100.0f, 1.0f, 0xffffffff, 0.0f, 0.0f);
    v[7] = clip_vertex(150.0f, 100.0f, 1.0f, 0xffffffff, 1.0f, 0.0f);
    v[8] = clip_vertex(100.0f, 150.0f, 1.0f, 0xffffffff, 0.0f, 1.0f);
    v[9] = clip_vertex(200.0f, 200.0f, 1.0f, 0xffffffff, 0.0f, 0.0f);
    v[10] = clip_vertex(250.0f, 200.0f, 1.0f, 0xffffffff, 1.0f, 0.0f);
    v[11] = clip_vertex(200.0f, 250.0f, 1.0f, 0xffffffff, 0.0f, 1.0f);
}

static void test_list_runs_and_fans(void)
{
    V9X_R3D_VERTEX v[12];
    V9X_R3D_LIST list;
    CLIP_SINK sink;

    clip_fill_list(v);
    clip_list_setup(&list, &sink, v, 1ul);
    CLCHECK(v9x_r3d_draw_list(&list, v, 4ul) == 1);
    /* Run of 1 (a window on the caller's array), the fan of the cut
     * triangle (4 vertices, 2 triangles, a copy), then the run of 2. */
    CLCHECK(sink.count == 3u);
    CLCHECK(sink.batches[0].vertices == v && sink.batches[0].triangles == 1ul);
    CLCHECK(sink.batches[1].triangles == 2ul && sink.batches[1].vertices != v);
    CLCHECK(sink.batches[2].vertices == v + 6 && sink.batches[2].triangles == 2ul);

    /* An engine that clips for itself gets the whole list as one run. */
    clip_list_setup(&list, &sink, v, 0ul);
    CLCHECK(v9x_r3d_draw_list(&list, v, 4ul) == 1);
    CLCHECK(sink.count == 1u);
    CLCHECK(sink.batches[0].vertices == v && sink.batches[0].triangles == 4ul);
}

static void test_list_culled_ends_run_and_is_not_sent(void)
{
    V9X_R3D_VERTEX v[12];
    V9X_R3D_LIST list;
    CLIP_SINK sink;

    clip_fill_list(v);
    /* Cull triangle 2 (the first inside one after the cut). */
    clip_list_setup(&list, &sink, v, 0ul);
    sink.cull_mask = 1ul << 2;
    CLCHECK(v9x_r3d_draw_list(&list, v, 4ul) == 1);
    CLCHECK(sink.count == 2u);
    CLCHECK(sink.batches[0].vertices == v && sink.batches[0].triangles == 2ul);
    CLCHECK(sink.batches[1].vertices == v + 9 && sink.batches[1].triangles == 1ul);

    /* Every triangle culled: nothing is sent and the call still succeeds. */
    clip_list_setup(&list, &sink, v, 1ul);
    sink.cull_mask = 0xful;
    CLCHECK(v9x_r3d_draw_list(&list, v, 4ul) == 1);
    CLCHECK(sink.count == 0u);
}

static void test_list_refusals(void)
{
    V9X_R3D_VERTEX v[12];
    V9X_R3D_LIST list;
    CLIP_SINK sink;

    /* A NaN triangle fails the call; the triangles after it still draw. */
    clip_fill_list(v);
    v[4].sx = clip_nan();
    clip_list_setup(&list, &sink, v, 1ul);
    CLCHECK(v9x_r3d_draw_list(&list, v, 4ul) == 0);
    CLCHECK(sink.count == 2u);
    CLCHECK(sink.batches[0].triangles == 1ul);
    CLCHECK(sink.batches[1].vertices == v + 6 && sink.batches[1].triangles == 2ul);

    /* A sink that declines a batch fails the call; the rest still go. */
    clip_fill_list(v);
    clip_list_setup(&list, &sink, v, 1ul);
    sink.refuse_index = 0u;
    CLCHECK(v9x_r3d_draw_list(&list, v, 4ul) == 0);
    CLCHECK(sink.count == 3u);

    /* An empty list sends nothing and succeeds. */
    clip_list_setup(&list, &sink, v, 1ul);
    CLCHECK(v9x_r3d_draw_list(&list, v, 0ul) == 1);
    CLCHECK(sink.count == 0u);
}

/*
 * A triangle the clipper refuses - a vertex past its reach - is
 * counted, and the last one refused is kept, so a snapshot can say how far
 * out a game's vertices went (System Shock 2's top of screen on the X1300,
 * 2026-12-05). The refused triangle still counts among those sent to the
 * clipper; a triangle the clipper cut is not counted as refused.
 */
static void test_list_counts_refusal(void)
{
    V9X_R3D_VERTEX v[12];
    V9X_R3D_LIST list;
    V9X_R3D_LIST_STATS stats;
    CLIP_SINK sink;

    clip_fill_list(v);
    v[7].sy = -2.0e6f;
    clip_list_setup(&list, &sink, v, 1ul);
    list.stats = &stats;
    CLCHECK(v9x_r3d_draw_list(&list, v, 4ul) == 0);
    CLCHECK(stats.triangles_refused == 1ul);
    CLCHECK(stats.triangles_clipped == 2ul);
    CLCHECK(stats.refused[1].sy == -2.0e6f && stats.refused[0].sx == 100.0f);

    clip_fill_list(v);
    clip_list_setup(&list, &sink, v, 1ul);
    list.stats = &stats;
    CLCHECK(v9x_r3d_draw_list(&list, v, 4ul) == 1);
    CLCHECK(stats.triangles_refused == 0ul && stats.triangles_clipped == 1ul);
}

/*
 * A pixel offset moves every triangle before it is tested and clipped, in
 * copies through the staging: Direct3D's pixel centres onto the core's
 * (d3d_core.c). The caller's array is untouched, the cut triangle's far
 * vertex still lands on the target's edge, and culling still sees the
 * caller's triangle.
 */
static void test_list_pixel_offset(void)
{
    V9X_R3D_VERTEX v[12];
    V9X_R3D_VERTEX staging[24];
    V9X_R3D_LIST list;
    CLIP_SINK sink;
    unsigned long vertex;
    int inside = 1;

    clip_fill_list(v);
    clip_list_setup(&list, &sink, v, 1ul);
    list.staging = staging;
    list.staging_triangles = 8ul;
    list.pixel_offset = 0.5f;
    CLCHECK(v9x_r3d_draw_list(&list, v, 4ul) == 1);
    /* One batch of copies: 1 + the cut triangle's fan of 2 + 2. */
    CLCHECK(sink.count == 1u);
    CLCHECK(sink.batches[0].vertices == staging);
    CLCHECK(sink.captured_triangles == 5ul);
    CLCHECK(sink.captured[0].sx == 10.5f && sink.captured[0].sy == 10.5f);
    CLCHECK(sink.captured[1].sx == 50.5f && sink.captured[2].sy == 50.5f);
    CLCHECK(v[0].sx == 10.0f && v[0].sy == 10.0f);
    for (vertex = 0ul; vertex < sink.captured_triangles * 3ul; ++vertex) {
        if (sink.captured[vertex].sx > CLIP_WIDTH ||
            sink.captured[vertex].sy > CLIP_HEIGHT) {
            inside = 0;
        }
    }
    CLCHECK(inside);

    /* A full-target triangle with a vertex on the far edge: moved to 640.5,
     * then cut back to 640. */
    v[0] = clip_vertex(0.0f, 0.0f, 1.0f, 0xffffffff, 0.0f, 0.0f);
    v[1] = clip_vertex(CLIP_WIDTH, 0.0f, 1.0f, 0xffffffff, 1.0f, 0.0f);
    v[2] = clip_vertex(0.0f, CLIP_HEIGHT, 1.0f, 0xffffffff, 0.0f, 1.0f);
    clip_list_setup(&list, &sink, v, 1ul);
    list.staging = staging;
    list.staging_triangles = 8ul;
    list.pixel_offset = 0.5f;
    CLCHECK(v9x_r3d_draw_list(&list, v, 1ul) == 1);
    inside = 1;
    for (vertex = 0ul; vertex < sink.captured_triangles * 3ul; ++vertex) {
        if (sink.captured[vertex].sx > CLIP_WIDTH ||
            sink.captured[vertex].sy > CLIP_HEIGHT) {
            inside = 0;
        }
    }
    CLCHECK(sink.captured_triangles >= 1ul && inside);
    CLCHECK(v[1].sx == CLIP_WIDTH);

    /* Culling sees the caller's triangle: triangle 2 culled by position. */
    clip_fill_list(v);
    clip_list_setup(&list, &sink, v, 1ul);
    list.staging = staging;
    list.staging_triangles = 8ul;
    list.pixel_offset = 0.5f;
    sink.cull_mask = 1ul << 2;
    CLCHECK(v9x_r3d_draw_list(&list, v, 4ul) == 1);
    CLCHECK(sink.captured_triangles == 4ul);
}

/*
 * Flat shading: every triangle, whole or cut, one diffuse and one specular
 * colour, its first vertex's; the specular alpha (the fog factor) each
 * vertex's own; the caller's vertices not written.
 */
static void test_list_flat(void)
{
    V9X_R3D_VERTEX v[6];
    V9X_R3D_VERTEX staging[24];
    V9X_R3D_LIST list;
    CLIP_SINK sink;
    float wide[3u * V9X_R3D_SHADER_FLOATS];
    v9x_u32 i;
    int one = 1;

    v[0] = clip_vertex(10.0f, 10.0f, 1.0f, 0xffdc2828, 0.0f, 0.0f);
    v[1] = clip_vertex(50.0f, 10.0f, 1.0f, 0x8028c828, 1.0f, 0.0f);
    v[2] = clip_vertex(10.0f, 50.0f, 1.0f, 0xff2828dc, 0.0f, 1.0f);
    /* The first vertex off the target: the cut's corners are all new. */
    v[3] = clip_vertex(680.0f, 100.0f, 1.0f, 0xff102030, 0.0f, 0.0f);
    v[4] = clip_vertex(600.0f, 180.0f, 1.0f, 0xffffffff, 1.0f, 0.0f);
    v[5] = clip_vertex(600.0f, 100.0f, 1.0f, 0xff000000, 0.0f, 1.0f);
    for (i = 0ul; i < 6ul; ++i) {
        v[i].specular = 0x10ul * (i + 1ul) << 24 | (0x010101ul * i);
    }
    clip_list_setup(&list, &sink, v, 1ul);
    list.staging = staging;
    list.staging_triangles = 8ul;
    list.flat = 1ul;
    CLCHECK(v9x_r3d_draw_list(&list, v, 2ul) == 1);
    CLCHECK(sink.captured_triangles >= 3ul);
    for (i = 0ul; i < 3ul; ++i) {
        CLCHECK(sink.captured[i].color == 0xffdc2828ul);
        CLCHECK(sink.captured[i].specular == 0x10ul * (i + 1ul) << 24);
    }
    for (i = 3ul; i < sink.captured_triangles * 3ul; ++i) {
        if (sink.captured[i].color != 0xff102030ul ||
            (sink.captured[i].specular & 0xfffffful) != 0x030303ul) {
            one = 0;
        }
    }
    CLCHECK(one);
    CLCHECK(v[1].color == 0x8028c828ul && v[4].specular == 0x50040404ul);

    /* The wide form: floats 4 to 10, and nothing else. */
    for (i = 0ul; i < 3ul * V9X_R3D_SHADER_FLOATS; ++i) {
        wide[i] = (float)i;
    }
    v9x_r3d_flat_wide(wide, V9X_R3D_SHADER_FLOATS);
    for (i = 0ul; i < V9X_R3D_SHADER_FLOATS; ++i) {
        int copied = i >= 4ul && i <= 10ul;

        CLCHECK(wide[i] == (float)i);
        CLCHECK(wide[V9X_R3D_SHADER_FLOATS + i] ==
                (float)(copied ? i : V9X_R3D_SHADER_FLOATS + i));
        CLCHECK(wide[2ul * V9X_R3D_SHADER_FLOATS + i] ==
                (float)(copied ? i : 2ul * V9X_R3D_SHADER_FLOATS + i));
    }
}

static void test_list_merge_alternating_culls(void)
{
    V9X_R3D_VERTEX v[18];
    V9X_R3D_VERTEX staging[18];
    V9X_R3D_LIST list;
    V9X_R3D_LIST_STATS stats;
    CLIP_SINK sink;

    clip_fill_inside(v, 6u);
    clip_list_setup(&list, &sink, v, 0ul);
    list.staging = staging;
    list.staging_triangles = 6ul;
    list.stats = &stats;
    sink.cull_mask = (1ul << 0) | (1ul << 2) | (1ul << 4);
    CLCHECK(v9x_r3d_draw_list(&list, v, 6ul) == 1);
    CLCHECK(sink.count == 1u && sink.batches[0].triangles == 3ul);
    CLCHECK(sink.captured[0].color == 0xff000001ul);
    CLCHECK(sink.captured[3].color == 0xff000003ul);
    CLCHECK(sink.captured[6].color == 0xff000005ul);
    CLCHECK(stats.triangles_in == 6ul &&
            stats.triangles_culled == 3ul &&
            stats.triangles_clipped == 0ul && stats.sink_batches == 1ul);
}

static void test_list_merge_clipped_middle_order(void)
{
    V9X_R3D_VERTEX v[9];
    V9X_R3D_VERTEX staging[12];
    V9X_R3D_LIST list;
    V9X_R3D_LIST_STATS stats;
    CLIP_SINK sink;

    clip_fill_inside(v, 3u);
    v[3] = clip_vertex(600.0f, 100.0f, 1.0f, 0xff000011ul, 0.0f, 0.0f);
    v[4] = clip_vertex(680.0f, 100.0f, 1.0f, 0xff000011ul, 1.0f, 0.0f);
    v[5] = clip_vertex(600.0f, 180.0f, 1.0f, 0xff000011ul, 0.0f, 1.0f);
    clip_list_setup(&list, &sink, v, 1ul);
    list.staging = staging;
    list.staging_triangles = 4ul;
    list.stats = &stats;
    CLCHECK(v9x_r3d_draw_list(&list, v, 3ul) == 1);
    CLCHECK(sink.count == 1u && sink.batches[0].triangles == 4ul);
    CLCHECK(sink.captured[0].color == 0xff000000ul);
    CLCHECK(sink.captured[3].color == 0xff000011ul);
    CLCHECK(sink.captured[6].color == 0xff000011ul);
    CLCHECK(sink.captured[9].color == 0xff000002ul);
    CLCHECK(stats.triangles_clipped == 1ul && stats.sink_batches == 1ul);
}

static void test_list_merge_capacity_and_refusal(void)
{
    V9X_R3D_VERTEX v[18];
    V9X_R3D_VERTEX staging[6];
    V9X_R3D_LIST list;
    CLIP_SINK sink;

    clip_fill_inside(v, 6u);
    clip_list_setup(&list, &sink, v, 0ul);
    list.staging = staging;
    list.staging_triangles = 2ul;
    sink.cull_mask = 1ul;
    CLCHECK(v9x_r3d_draw_list(&list, v, 6ul) == 1);
    CLCHECK(sink.count == 3u);
    CLCHECK(sink.batches[0].triangles == 2ul &&
            sink.batches[1].triangles == 2ul &&
            sink.batches[2].triangles == 1ul);
    CLCHECK(sink.captured[0].color == 0xff000001ul &&
            sink.captured[12].color == 0xff000005ul);

    clip_list_setup(&list, &sink, v, 0ul);
    list.staging = staging;
    list.staging_triangles = 2ul;
    sink.cull_mask = 1ul;
    sink.refuse_index = 1u;
    CLCHECK(v9x_r3d_draw_list(&list, v, 6ul) == 0);
    CLCHECK(sink.count == 3u && sink.captured_triangles == 5ul);
}

static void test_list_merge_unbroken_is_window(void)
{
    V9X_R3D_VERTEX v[9];
    V9X_R3D_VERTEX staging[9];
    V9X_R3D_LIST list;
    CLIP_SINK sink;

    clip_fill_inside(v, 3u);
    clip_list_setup(&list, &sink, v, 0ul);
    list.staging = staging;
    list.staging_triangles = 3ul;
    CLCHECK(v9x_r3d_draw_list(&list, v, 3ul) == 1);
    CLCHECK(sink.count == 1u && sink.batches[0].vertices == v &&
            sink.batches[0].triangles == 3ul);
}

/* A wide vertex (V9X_R3D_SHADER_FLOATS): position, rhw, then every
 * attribute set to `attribute` plus its index, so each one is told apart. */
static void clip_wide(float *vertex, float x, float y, float rhw,
                      float attribute)
{
    unsigned int k;

    vertex[0] = x;
    vertex[1] = y;
    vertex[2] = 0.25f;
    vertex[3] = rhw;
    for (k = 4u; k < V9X_R3D_SHADER_FLOATS; ++k) {
        vertex[k] = attribute + (float)k;
    }
}

static int clip_near(float a, float b)
{
    float d = a - b;

    return d < 1.0e-3f && d > -1.0e-3f;
}

/*
 * DispBench's GuardBand check: a corner 4,320 pixels out, past what Gen3
 * (4,096) and the 2,048 engines take, its long edge through the target.
 * What is left lies on the target, so no engine's range is a reason to
 * refuse it (docs\issues\2026-12-23-gen3-dx8-drops-triangles-past-the-
 * limit.md). Every corner made is on the target, and one is where the long
 * edge crosses x = 640.
 */
static void test_far_vertex_is_cut(void)
{
    static float wide[3u * V9X_R3D_SHADER_FLOATS];
    static float wide_out[V9X_R3D_CLIP_MAX_VERTICES * V9X_R3D_SHADER_FLOATS];
    static float scratch[2u * V9X_R3D_CLIP_MAX_VERTICES *
                         V9X_R3D_SHADER_FLOATS];
    V9X_R3D_VERTEX tri[3];
    V9X_R3D_VERTEX out[V9X_R3D_CLIP_MAX_VERTICES];
    int count;
    int wide_count;
    int index;
    int crossing = 0;

    /* The long edge runs from (-3680, 240) to (4320, 240). */
    tri[0] = clip_vertex(-3680.0f, 240.0f, 1.0f, 0xffffffff, 0.0f, 0.0f);
    tri[1] = clip_vertex(4320.0f, 240.0f, 1.0f, 0xffffffff, 1.0f, 0.0f);
    tri[2] = clip_vertex(320.0f, 4240.0f, 1.0f, 0xffffffff, 0.0f, 1.0f);
    count = v9x_r3d_clip_triangle(tri, CLIP_WIDTH, CLIP_HEIGHT,
                                  out);
    CLCHECK(count == 4);
    for (index = 0; index < count; ++index) {
        CLCHECK(out[index].sx >= 0.0f && out[index].sx <= CLIP_WIDTH &&
                out[index].sy >= 0.0f && out[index].sy <= CLIP_HEIGHT);
        if (out[index].sx == CLIP_WIDTH &&
            clip_near(out[index].sy, 240.0f) &&
            clip_near(out[index].tu, 0.54f)) {
            crossing = 1;
        }
    }
    CLCHECK(crossing);

    /* The pixel shaders' wide vertex, cut the same. */
    clip_wide(&wide[0], -3680.0f, 240.0f, 1.0f, 0.0f);
    clip_wide(&wide[V9X_R3D_SHADER_FLOATS], 4320.0f, 240.0f, 1.0f, 1.0f);
    clip_wide(&wide[2u * V9X_R3D_SHADER_FLOATS], 320.0f, 4240.0f, 1.0f,
              0.0f);
    wide_count = v9x_r3d_clip_wide(wide, CLIP_WIDTH, CLIP_HEIGHT,
                                   scratch, wide_out);
    CLCHECK(wide_count == 4);
    for (index = 0; index < wide_count && index < count; ++index) {
        CLCHECK(wide_out[(unsigned int)index * V9X_R3D_SHADER_FLOATS] ==
                    out[index].sx &&
                wide_out[(unsigned int)index * V9X_R3D_SHADER_FLOATS + 1u] ==
                    out[index].sy);
    }
}

/*
 * The pixel shader draw's clipper: the same edges and reach as the
 * 32-byte one, and every attribute after rhw perspective-correct at a cut,
 * colours included - the PS 1.1 kernels interpolate them all with
 * perspective (intel_hsw_ps11.h) - and a plain blend when rhw is equal.
 */
static void test_wide_clip(void)
{
    static float tri[3u * V9X_R3D_SHADER_FLOATS];
    static float out[V9X_R3D_CLIP_MAX_VERTICES * V9X_R3D_SHADER_FLOATS];
    static float scratch[2u * V9X_R3D_CLIP_MAX_VERTICES *
                         V9X_R3D_SHADER_FLOATS];
    int count;
    int i;
    int at = -1;
    unsigned int k;

    /* Past the reach, or not finite: refused. */
    clip_wide(&tri[0], 10.0f, 10.0f, 1.0f, 0.0f);
    clip_wide(&tri[V9X_R3D_SHADER_FLOATS], V9X_R3D_CLIP_REACH, 10.0f, 1.0f, 0.0f);
    clip_wide(&tri[2u * V9X_R3D_SHADER_FLOATS], 10.0f, 300.0f, 1.0f, 0.0f);
    CLCHECK(v9x_r3d_clip_wide(tri, CLIP_WIDTH, CLIP_HEIGHT,
                              scratch, out) == -1);
    tri[V9X_R3D_SHADER_FLOATS] = clip_nan();
    CLCHECK(v9x_r3d_clip_wide(tri, CLIP_WIDTH, CLIP_HEIGHT,
                              scratch, out) == -1);

    /* Inside: three vertices, unchanged. */
    clip_wide(&tri[V9X_R3D_SHADER_FLOATS], 600.0f, 10.0f, 0.5f, 100.0f);
    count = v9x_r3d_clip_wide(tri, CLIP_WIDTH, CLIP_HEIGHT,
                              scratch, out);
    CLCHECK(count == 3);
    for (k = 0u; k < 3u * V9X_R3D_SHADER_FLOATS; ++k) {
        CLCHECK(out[k] == tri[k]);
    }

    /* Across the right edge at x = 640, halfway along an edge from x 0
     * (rhw 1) to x 1280 (rhw 0.25): rhw is linear (0.625); an attribute
     * is a / w linear, so (a0 * 1 + a1 * 0.25) / 2 / 0.625. */
    clip_wide(&tri[0], 0.0f, 100.0f, 1.0f, 0.0f);
    clip_wide(&tri[V9X_R3D_SHADER_FLOATS], 1280.0f, 100.0f, 0.25f, 100.0f);
    clip_wide(&tri[2u * V9X_R3D_SHADER_FLOATS], 0.0f, 200.0f, 1.0f, 0.0f);
    count = v9x_r3d_clip_wide(tri, CLIP_WIDTH, CLIP_HEIGHT,
                              scratch, out);
    CLCHECK(count == 4);
    for (i = 0; i < count; ++i) {
        const float *v = &out[(unsigned int)i * V9X_R3D_SHADER_FLOATS];

        CLCHECK(v[0] >= 0.0f && v[0] <= CLIP_WIDTH);
        if (v[0] == CLIP_WIDTH && clip_near(v[1], 100.0f)) {
            at = i;
        }
    }
    CLCHECK(at >= 0);
    if (at >= 0) {
        const float *v = &out[(unsigned int)at * V9X_R3D_SHADER_FLOATS];

        CLCHECK(clip_near(v[3], 0.625f));
        CLCHECK(clip_near(v[2], 0.25f));
        for (k = 4u; k < V9X_R3D_SHADER_FLOATS; ++k) {
            float a0 = (float)k;
            float a1 = 100.0f + (float)k;

            CLCHECK(clip_near(v[k], (a0 * 1.0f + a1 * 0.25f) * 0.5f / 0.625f));
        }
    }

    /* Equal rhw: the plain blend, halfway. */
    tri[V9X_R3D_SHADER_FLOATS + 3u] = 1.0f;
    count = v9x_r3d_clip_wide(tri, CLIP_WIDTH, CLIP_HEIGHT,
                              scratch, out);
    CLCHECK(count == 4);
    for (i = 0; i < count; ++i) {
        const float *v = &out[(unsigned int)i * V9X_R3D_SHADER_FLOATS];

        if (v[0] == CLIP_WIDTH && clip_near(v[1], 100.0f)) {
            CLCHECK(clip_near(v[3], 1.0f));
            CLCHECK(clip_near(v[10], 60.0f));
        }
    }
}

/*
 * A viewport smaller than the target (3DMark 2001 SE's Advanced Pixel
 * Shader draws two side by side in one 1024x512 target): the rectangle
 * clipper cuts at its left and top as well as its right and bottom.
 */
static void test_rect_clip(void)
{
    static const V9X_R3D_RECT right_half = { 512.0f, 0.0f, 1024.0f, 512.0f };
    V9X_R3D_VERTEX tri[3];
    V9X_R3D_VERTEX out[V9X_R3D_CLIP_MAX_VERTICES];
    static float wide[3u * V9X_R3D_SHADER_FLOATS];
    static float wide_out[V9X_R3D_CLIP_MAX_VERTICES * V9X_R3D_SHADER_FLOATS];
    static float scratch[2u * V9X_R3D_CLIP_MAX_VERTICES *
                         V9X_R3D_SHADER_FLOATS];
    int count;
    int i;
    int on_left = 0;

    tri[0] = clip_vertex(400.0f, 100.0f, 1.0f, 0xffffffff, 0.0f, 0.0f);
    tri[1] = clip_vertex(600.0f, 100.0f, 1.0f, 0xffffffff, 1.0f, 0.0f);
    tri[2] = clip_vertex(400.0f, 300.0f, 1.0f, 0xffffffff, 0.0f, 1.0f);
    CLCHECK(v9x_r3d_triangle_on_rect(tri, &right_half) == 0);
    count = v9x_r3d_clip_triangle_rect(tri, &right_half, out);
    CLCHECK(count == 3);
    for (i = 0; i < count; ++i) {
        CLCHECK(out[i].sx >= 512.0f && out[i].sx <= 1024.0f);
        CLCHECK(out[i].sy >= 0.0f && out[i].sy <= 512.0f);
        if (out[i].sx == 512.0f) {
            ++on_left;
        }
    }
    CLCHECK(on_left == 2);

    /* Wholly in the left half: nothing left. */
    tri[1].sx = 500.0f;
    CLCHECK(v9x_r3d_clip_triangle_rect(tri, &right_half, out) == 0);

    /* Inside: on the rectangle, unchanged by the clip. */
    tri[0].sx = 600.0f;
    tri[1].sx = 700.0f;
    tri[2].sx = 600.0f;
    CLCHECK(v9x_r3d_triangle_on_rect(tri, &right_half) == 1);

    /* The wide form cuts at the same left edge. */
    clip_wide(&wide[0], 400.0f, 100.0f, 1.0f, 0.0f);
    clip_wide(&wide[V9X_R3D_SHADER_FLOATS], 600.0f, 100.0f, 1.0f, 0.0f);
    clip_wide(&wide[2u * V9X_R3D_SHADER_FLOATS], 400.0f, 300.0f, 1.0f, 0.0f);
    count = v9x_r3d_clip_wide_rect(wide, &right_half, scratch,
                                   wide_out);
    CLCHECK(count == 3);
    for (i = 0; i < count; ++i) {
        CLCHECK(wide_out[(unsigned int)i * V9X_R3D_SHADER_FLOATS] >= 512.0f);
    }
}

/* A list with a clip rectangle is cut to it even for an engine with a
 * hardware guard band (clip_in_core zero): no guard band honours a
 * Direct3D viewport. */
static void test_list_clip_rect(void)
{
    static const V9X_R3D_RECT right_half = { 512.0f, 0.0f, 1024.0f, 512.0f };
    CLIP_SINK sink;
    V9X_R3D_LIST list;
    V9X_R3D_VERTEX v[3];
    unsigned long t;

    v[0] = clip_vertex(400.0f, 100.0f, 1.0f, 0xffffffff, 0.0f, 0.0f);
    v[1] = clip_vertex(600.0f, 100.0f, 1.0f, 0xffffffff, 1.0f, 0.0f);
    v[2] = clip_vertex(400.0f, 300.0f, 1.0f, 0xffffffff, 0.0f, 1.0f);
    clip_list_setup(&list, &sink, v, 0ul);
    list.width = 1024.0f;
    list.height = 512.0f;
    list.clip_rect = &right_half;
    CLCHECK(v9x_r3d_draw_list(&list, v, 1ul) == 1);
    CLCHECK(sink.captured_triangles >= 1ul);
    for (t = 0ul; t < sink.captured_triangles * 3ul && t < 48ul; ++t) {
        CLCHECK(sink.captured[t].sx >= 512.0f);
    }

    /* Without one, the guard-band engine is sent the triangle as given. */
    clip_list_setup(&list, &sink, v, 0ul);
    list.width = 1024.0f;
    list.height = 512.0f;
    CLCHECK(v9x_r3d_draw_list(&list, v, 1ul) == 1);
    CLCHECK(sink.count == 1u && sink.batches[0].vertices == v);
}

/*
 * The same clipper over a wider vertex (DirectX 9 step 4a: PS 2.0's
 * v0, v1, t0-t7 and fog are 45 floats): the cut that test_wide_clip
 * checks, every one of the 41 attributes perspective-correct, and the
 * first 28 floats of each vertex equal to the 28-float clip's.
 */
static void test_wide_clip_floats(void)
{
    static float tri[3u * V9X_R3D_WIDE_MAX_FLOATS];
    static float narrow[3u * V9X_R3D_SHADER_FLOATS];
    static float out[V9X_R3D_CLIP_MAX_VERTICES * V9X_R3D_WIDE_MAX_FLOATS];
    static float out28[V9X_R3D_CLIP_MAX_VERTICES * V9X_R3D_SHADER_FLOATS];
    static float scratch[2u * V9X_R3D_CLIP_MAX_VERTICES *
                         V9X_R3D_WIDE_MAX_FLOATS];
    static const float x[3] = { 0.0f, 1280.0f, 0.0f };
    static const float y[3] = { 100.0f, 100.0f, 200.0f };
    static const float rhw[3] = { 1.0f, 0.25f, 1.0f };
    static const float base[3] = { 0.0f, 100.0f, 0.0f };
    const unsigned int floats = 45u;
    V9X_R3D_RECT rect;
    int count;
    int count28;
    int i;
    int at = -1;
    unsigned int v;
    unsigned int k;

    for (v = 0u; v < 3u; ++v) {
        float *w = &tri[v * floats];

        w[0] = x[v];
        w[1] = y[v];
        w[2] = 0.25f;
        w[3] = rhw[v];
        for (k = 4u; k < floats; ++k) {
            w[k] = base[v] + (float)k;
        }
        for (k = 0u; k < V9X_R3D_SHADER_FLOATS; ++k) {
            narrow[v * V9X_R3D_SHADER_FLOATS + k] = w[k];
        }
    }
    rect.left = 0.0f;
    rect.top = 0.0f;
    rect.right = CLIP_WIDTH;
    rect.bottom = CLIP_HEIGHT;

    /* Too wide a vertex is refused. */
    CLCHECK(v9x_r3d_clip_wide_floats(tri, V9X_R3D_WIDE_MAX_FLOATS + 1ul,
                                     &rect, scratch, out) == -1);

    count = v9x_r3d_clip_wide_floats(tri, floats, &rect, scratch,
                                     out);
    count28 = v9x_r3d_clip_wide_rect(narrow, &rect, scratch,
                                     out28);
    CLCHECK(count == 4 && count28 == 4);
    for (i = 0; i < count && i < count28; ++i) {
        for (k = 0u; k < V9X_R3D_SHADER_FLOATS; ++k) {
            CLCHECK(out[(unsigned int)i * floats + k] ==
                    out28[(unsigned int)i * V9X_R3D_SHADER_FLOATS + k]);
        }
        if (out[(unsigned int)i * floats] == CLIP_WIDTH &&
            clip_near(out[(unsigned int)i * floats + 1u], 100.0f)) {
            at = i;
        }
    }
    CLCHECK(at >= 0);
    if (at >= 0) {
        const float *w = &out[(unsigned int)at * floats];

        CLCHECK(clip_near(w[3], 0.625f));
        for (k = 4u; k < floats; ++k) {
            float a0 = (float)k;
            float a1 = 100.0f + (float)k;

            CLCHECK(clip_near(w[k], (a0 * 1.0f + a1 * 0.25f) * 0.5f / 0.625f));
        }
    }
}

/*
 * Slice 5f6 (D3DPMISCCAPS_CLIPTLVERTS): a pre-transformed triangle cut to
 * 0 <= sz <= 1. Screen position, sz and rhw are linear in screen space,
 * so the cut is where sz crosses the plane along the edge; the
 * coordinates are perspective-correct there, as at a screen edge.
 */
static void test_depth_clip(void)
{
    V9X_R3D_VERTEX triangle[3];
    V9X_R3D_VERTEX result[V9X_R3D_CLIP_MAX_VERTICES];
    int count;
    int k;

    triangle[0] = clip_vertex(0.0f, 0.0f, 1.0f, 0xff000000ul, 0.0f, 0.0f);
    triangle[1] = clip_vertex(64.0f, 0.0f, 1.0f, 0xff000000ul, 1.0f, 0.0f);
    triangle[2] = clip_vertex(0.0f, 64.0f, 1.0f, 0xff000000ul, 0.0f, 1.0f);

    /* Inside, edges included: untouched, and said so. */
    triangle[0].sz = 0.0f;
    triangle[1].sz = 1.0f;
    triangle[2].sz = 0.5f;
    CLCHECK(v9x_r3d_depth_inside(triangle, 3ul));
    count = v9x_r3d_clip_depth(triangle, result);
    CLCHECK(count == 3);
    CLCHECK(count == 3 && result[1].sx == 64.0f && result[1].sz == 1.0f);

    /* -0 is inside; a NaN or 1.5 is not. */
    triangle[0].sz = -0.0f;
    CLCHECK(v9x_r3d_depth_inside(triangle, 3ul));
    triangle[0].sz = clip_nan();
    CLCHECK(!v9x_r3d_depth_inside(triangle, 3ul));
    CLCHECK(v9x_r3d_clip_depth(triangle, result) < 0);

    /* z -0.5 at the left, 1.5 at the right: the cut keeps x 16 to 48 of
     * the top edge, four corners, each sz on its plane. */
    triangle[0].sz = -0.5f;
    triangle[1].sz = 1.5f;
    triangle[2].sz = -0.5f;
    CLCHECK(!v9x_r3d_depth_inside(triangle, 3ul));
    count = v9x_r3d_clip_depth(triangle, result);
    CLCHECK(count == 4);
    for (k = 0; k < count; ++k) {
        CLCHECK(result[k].sz >= 0.0f && result[k].sz <= 1.0f);
        CLCHECK(result[k].sx >= 16.0f - 0.001f &&
                result[k].sx <= 48.0f + 0.001f);
    }

    /* A vertex behind the eye (rhw below zero): not inside, and dropped
     * whole, its z in range or not; a zero rhw is left alone. */
    triangle[0].sz = 0.5f;
    triangle[1].sz = 0.5f;
    triangle[2].sz = 0.5f;
    triangle[1].rhw = -1.0f;
    CLCHECK(!v9x_r3d_depth_inside(triangle, 3ul));
    CLCHECK(v9x_r3d_clip_depth(triangle, result) < 0);
    triangle[1].rhw = 0.0f;
    CLCHECK(v9x_r3d_depth_inside(triangle, 3ul));
    triangle[1].rhw = 1.0f;

    /* Wholly behind the near plane, or past the far one: nothing. */
    triangle[0].sz = -0.1f;
    triangle[1].sz = -0.2f;
    triangle[2].sz = -0.3f;
    CLCHECK(v9x_r3d_clip_depth(triangle, result) == 0);
    triangle[0].sz = 1.1f;
    triangle[1].sz = 1.2f;
    triangle[2].sz = 1.3f;
    CLCHECK(v9x_r3d_clip_depth(triangle, result) == 0);

    /* The coordinate at a cut is perspective-correct: rhw 1 at the left
     * and 0.25 at the right, u 0 to 1, the near plane half way along
     * (sz -1 to 1): rhw there is 0.625 and u (0 + 0.25 * 0.5) / 0.625. */
    triangle[0] = clip_vertex(0.0f, 0.0f, 1.0f, 0xff000000ul, 0.0f, 0.0f);
    triangle[1] = clip_vertex(64.0f, 0.0f, 0.25f, 0xff000000ul, 1.0f, 0.0f);
    triangle[2] = clip_vertex(0.0f, 64.0f, 1.0f, 0xff000000ul, 0.0f, 1.0f);
    triangle[0].sz = -1.0f;
    triangle[1].sz = 1.0f;
    triangle[2].sz = 1.0f;
    count = v9x_r3d_clip_depth(triangle, result);
    CLCHECK(count == 4);
    for (k = 0; k < count; ++k) {
        if (result[k].sy == 0.0f && result[k].sz == 0.0f) {
            CLCHECK(clip_near(result[k].sx, 32.0f));
            CLCHECK(clip_near(result[k].rhw, 0.625f));
            CLCHECK(clip_near(result[k].tu, 0.125f / 0.625f));
        }
    }
}

/*
 * A corner put on the near or far plane comes in a rounding step past it:
 * 3DMark03's fill-rate tests draw full-screen rectangles at the far plane
 * whose corners are up to one float step above 1, and the cut took slivers
 * of them away, to exact thirds of their edges, since the steps above 1 are
 * twice those below. Such a corner is on the plane; one truly past it is
 * cut still.
 */
static void test_depth_rounding(void)
{
    static const float offs[4] = { 1.0f / 8388608.0f, 8.0f / 8388608.0f,
                                   16.0f / 8388608.0f, 0.01f };
    V9X_R3D_VERTEX triangle[3];
    V9X_R3D_VERTEX result[V9X_R3D_CLIP_MAX_VERTICES];
    float wide[3 * 6];
    float scratch[2 * V9X_R3D_CLIP_MAX_VERTICES * 6];
    float wide_result[V9X_R3D_CLIP_MAX_VERTICES * 6];
    float inside;
    float past;
    int far_plane;
    int count;
    int kept;
    int n;
    int k;

    for (n = 0; n < 8; ++n) {
        far_plane = n & 1;
        kept = (n >> 1) < 2;
        past = far_plane ? 1.0f + offs[n >> 1] : -offs[n >> 1];
        /* The largest float below 1, or as far above 0. */
        inside = far_plane ? 1.0f - 0.5f / 8388608.0f : 0.5f / 8388608.0f;
        triangle[0] = clip_vertex(0.0f, 768.0f, 1.5f, 0xff000000ul, 0.0f,
                                  0.0f);
        triangle[1] = clip_vertex(1024.0f, 768.0f, 2.7f, 0xff000000ul, 1.0f,
                                  0.0f);
        triangle[2] = clip_vertex(1024.0f, 0.0f, 2.6f, 0xff000000ul, 1.0f,
                                  1.0f);
        triangle[0].sz = inside;
        triangle[1].sz = past;
        triangle[2].sz = inside;
        for (k = 0; k < 3; ++k) {
            wide[k * 6] = triangle[k].sx;
            wide[k * 6 + 1] = triangle[k].sy;
            wide[k * 6 + 2] = triangle[k].sz;
            wide[k * 6 + 3] = triangle[k].rhw;
            wide[k * 6 + 4] = triangle[k].tu;
            wide[k * 6 + 5] = triangle[k].tv;
        }
        count = v9x_r3d_clip_depth(triangle, result);
        CLCHECK(count == (kept ? 3 : 4));
        CLCHECK(v9x_r3d_clip_depth_wide(wide, 6ul, scratch, wide_result) ==
                count);
        for (k = 0; k < count; ++k) {
            CLCHECK(result[k].sz >= 0.0f && result[k].sz <= 1.0f);
            CLCHECK(wide_result[k * 6] == result[k].sx &&
                    wide_result[k * 6 + 2] == result[k].sz);
        }
        if (kept && count == 3) {
            CLCHECK(result[1].sx == 1024.0f && result[1].sy == 768.0f);
            CLCHECK(result[1].sz == (far_plane ? 1.0f : 0.0f));
            CLCHECK(result[0].sz == inside);
        }
    }
}

/* The same cut on wide vertices (sx sy sz rhw, then attributes), every
 * attribute perspective-correct. */
static void test_depth_clip_wide(void)
{
    float triangle[3 * 6];
    float scratch[2 * V9X_R3D_CLIP_MAX_VERTICES * 6];
    float result[V9X_R3D_CLIP_MAX_VERTICES * 6];
    int count;
    int k;
    int seen = 0;

    for (k = 0; k < 3 * 6; ++k) {
        triangle[k] = 0.0f;
    }
    /* (0,0) z -1 rhw 1 a 0; (64,0) z 1 rhw 0.25 a 1; (0,64) z 1 rhw 1. */
    triangle[2] = -1.0f;
    triangle[3] = 1.0f;
    triangle[6] = 64.0f;
    triangle[8] = 1.0f;
    triangle[9] = 0.25f;
    triangle[10] = 1.0f;
    triangle[13] = 64.0f;
    triangle[14] = 1.0f;
    triangle[15] = 1.0f;
    CLCHECK(!v9x_r3d_depth_inside_wide(triangle, 3ul, 6ul));
    count = v9x_r3d_clip_depth_wide(triangle, 6ul, scratch, result);
    CLCHECK(count == 4);
    for (k = 0; k < count; ++k) {
        const float *w = result + k * 6;

        CLCHECK(w[2] >= 0.0f && w[2] <= 1.0f);
        if (w[1] == 0.0f && w[2] == 0.0f) {
            ++seen;
            CLCHECK(clip_near(w[0], 32.0f));
            CLCHECK(clip_near(w[3], 0.625f));
            CLCHECK(clip_near(w[4], 0.125f / 0.625f));
        }
    }
    CLCHECK(seen == 1);
    triangle[2] = 0.0f;
    CLCHECK(v9x_r3d_depth_inside_wide(triangle, 3ul, 6ul));
    /* Too few or too many floats are refused. */
    CLCHECK(v9x_r3d_clip_depth_wide(triangle, 4ul, scratch, result) < 0);
    CLCHECK(v9x_r3d_clip_depth_wide(triangle, V9X_R3D_WIDE_MAX_FLOATS + 1u,
                                    scratch, result) < 0);
}

/*
 * Two passes of one surface, the first a plain vertex's and the second a
 * pixel shader's, are cut by different functions and must land on the same
 * bits: a step apart in depth, a LESSEQUAL second pass is lost in a speckle
 * (Max Payne on the RTX 3080, docs\issues\2026-12-29-two-passes-cut-
 * apart.md).
 */
static float clip_pick(unsigned long *seed, float low, float high)
{
    *seed = *seed * 1103515245ul + 12345ul;
    return low + (high - low) *
        (float)(long)((*seed >> 8) & 0xfffffful) / 16777216.0f;
}

static void test_both_cut_alike(void)
{
    static V9X_R3D_VERTEX plain[3];
    static V9X_R3D_VERTEX plain_cut[V9X_R3D_CLIP_MAX_VERTICES];
    static float wide[3u * V9X_R3D_SHADER_FLOATS];
    static float wide_cut[V9X_R3D_CLIP_MAX_VERTICES * V9X_R3D_SHADER_FLOATS];
    static float scratch[2u * V9X_R3D_CLIP_MAX_VERTICES *
                         V9X_R3D_SHADER_FLOATS];
    static const V9X_R3D_RECT rect = { 996.0f, 142.0f, 1041.0f, 462.0f };
    unsigned long seed = 12345ul;
    unsigned long apart = 0ul;
    unsigned int n;
    int depth;
    int count;
    int i;
    int k;

    for (n = 0u; n < 20000u; ++n) {
        /* Every other one across the near plane instead of the edges. */
        depth = (n & 1u) != 0u;
        for (i = 0; i < 3; ++i) {
            plain[i].sx = clip_pick(&seed, -200.0f, 1800.0f);
            plain[i].sy = clip_pick(&seed, -200.0f, 1200.0f);
            plain[i].sz = depth ? clip_pick(&seed, -0.5f, 1.0f)
                                : clip_pick(&seed, 0.99f, 0.9999f);
            plain[i].rhw = clip_pick(&seed, 0.001f, 0.05f);
            wide[i * (int)V9X_R3D_SHADER_FLOATS] = plain[i].sx;
            wide[i * (int)V9X_R3D_SHADER_FLOATS + 1] = plain[i].sy;
            wide[i * (int)V9X_R3D_SHADER_FLOATS + 2] = plain[i].sz;
            wide[i * (int)V9X_R3D_SHADER_FLOATS + 3] = plain[i].rhw;
        }
        count = depth ? v9x_r3d_clip_depth(plain, plain_cut)
                      : v9x_r3d_clip_triangle_rect(plain, &rect, plain_cut);
        CLCHECK((depth ? v9x_r3d_clip_depth_wide(
                                wide, V9X_R3D_SHADER_FLOATS, scratch,
                                wide_cut)
                          : v9x_r3d_clip_wide_rect(wide, &rect, scratch,
                                                   wide_cut)) == count);
        for (i = 0; i < count; ++i) {
            const float *from = &plain_cut[i].sx;

            for (k = 0; k < 4; ++k) {
                if (*(const v9x_u32 *)&from[k] !=
                    *(const v9x_u32 *)&wide_cut[
                        i * (int)V9X_R3D_SHADER_FLOATS + k]) {
                    ++apart;
                }
            }
        }
    }
    CLCHECK(apart == 0ul);
}

unsigned int v9x_run_r3d_clip_tests(void)
{
    test_rect_clip();
    test_list_clip_rect();
    clip_failures = 0u;
    test_vertex_matches_tlvertex();
    test_on_target_edges_included();
    test_reach_and_nan_refuse();
    test_far_vertex_is_cut();
    test_inside_triangle_is_unchanged();
    test_cut_at_width_not_last_pixel();
    test_covering_triangle_becomes_target();
    test_offscreen_triangle_is_empty();
    test_cut_interpolation();
    test_cut_second_unit();
    test_list_runs_and_fans();
    test_list_culled_ends_run_and_is_not_sent();
    test_list_refusals();
    test_list_counts_refusal();
    test_list_flat();
    test_list_merge_alternating_culls();
    test_list_pixel_offset();
    test_list_merge_clipped_middle_order();
    test_list_merge_capacity_and_refusal();
    test_list_merge_unbroken_is_window();
    test_wide_clip();
    test_wide_clip_floats();
    test_depth_clip();
    test_depth_rounding();
    test_depth_clip_wide();
    test_both_cut_alike();
    if (clip_failures == 0u) {
        puts("PASS: neutral core clipper and list builder");
    }
    return clip_failures;
}
