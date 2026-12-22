/*
 * The depth cut for draws read in place (src\display32\d3d\d3d_cut.c), held
 * to the path it replaces: every triangle as the core's walker makes it,
 * its corners converted by v9x_d3d_ps9_wide_vertex, dropped, kept or cut by
 * v9x_r3d_clip_depth_wide and fanned (d3d_core.c, v9x_d3d_ps9_add). The
 * list and vertices the cut makes, converted by the same function, must be
 * the same triangles in the same order.
 */
#include <stdio.h>
#include <string.h>

#include "../../src/display32/d3d/d3d_cut.h"
#include "../../src/display32/d3d/d3d_ps9.h"
#include "../../src/display32/r3d/r3d.h"

static unsigned int failures;
#define CHECK(e) do { if (!(e)) { ++failures; \
    printf("FAIL %s:%u: %s\n", __FILE__, (unsigned int)__LINE__, #e); \
} } while (0)

#define VERTICES 40u
#define INDICES  60u
#define DWORDS   15u    /* position, diffuse, specular, a spare, two sets */
#define STRIDE   (4u * DWORDS)
#define WIDE     V9X_D3D_PS9_WIDE_FLOATS
#define ROOM     (VERTICES + INDICES * V9X_D3D_CUT_VERTICES)

static float vertices[ROOM * DWORDS];
static v9x_u16 list[INDICES * V9X_D3D_CUT_INDICES + 1u];
static v9x_u32 seed;

static v9x_u32 random_bits(void)
{
    seed = seed * 1103515245ul + 12345ul;
    return (seed >> 16) & 0x7ffful;
}

static float random_float(float low, float high)
{
    return low + (high - low) * (float)random_bits() / 32767.0f;
}

static int near_to(float a, float b, float slack)
{
    float apart = a > b ? a - b : b - a;

    return apart <= slack;
}

/* One wide triangle against the next three entries of the list. */
static void expect(const float *a, const float *b, const float *c,
                   const V9X_DP2_FVF *layout, const v9x_u32 *sets,
                   v9x_u32 listed, v9x_u32 *at, int exact)
{
    const float *want[3];
    float got[WIDE];
    v9x_u32 k;
    v9x_u32 i;

    want[0] = a;
    want[1] = b;
    want[2] = c;
    CHECK(*at + 3ul <= listed);
    if (*at + 3ul > listed) {
        return;
    }
    for (k = 0ul; k < 3ul; ++k) {
        v9x_d3d_ps9_wide_vertex(layout, sets,
                                (const v9x_u8 *)vertices +
                                    (v9x_u32)list[*at + k] * STRIDE, got);
        for (i = 0ul; i < WIDE; ++i) {
            /* A cut colour is a byte again; z is never rounded. */
            float slack = exact || i == 2ul ? 0.0f :
                          (i >= 4ul && i < 12ul) || i == 44ul
                              ? 0.51f / 255.0f : 0.001f;

            CHECK(near_to(got[i], want[k][i], slack));
        }
    }
    *at += 3ul;
}

/* A draw both ways; its counts back for the caller to look at. */
static void compare(v9x_u32 primitive, const v9x_u16 *indices,
                    v9x_u32 corners, float centre, v9x_u32 *inside,
                    v9x_u32 *crossing)
{
    static float source[VERTICES * DWORDS];
    static float tri[3u * WIDE];
    static float scratch[2u * V9X_R3D_CLIP_MAX_VERTICES * WIDE];
    static float result[V9X_R3D_CLIP_MAX_VERTICES * WIDE];
    v9x_u32 sets[V9X_VP_WIDE9_SETS];
    V9X_VP_WIDE9_PLAN plan;
    V9X_DP2_FVF layout;
    V9X_D3D_CUT cut;
    v9x_u32 triangles;
    v9x_u32 added;
    v9x_u32 listed;
    v9x_u32 at = 0ul;
    v9x_u32 n;
    v9x_u32 k;

    memset(&layout, 0, sizeof(layout));
    layout.stride = STRIDE;
    layout.diffuse = 16ul;
    layout.specular = 20ul;
    layout.fog = V9X_DP2_FVF_ABSENT;
    layout.tex_sets = 2ul;
    layout.tex[0] = 28ul;
    layout.tex_floats[0] = 4ul;
    layout.tex[1] = 44ul;
    layout.tex_floats[1] = 3ul;
    for (n = 0ul; n < V9X_VP_WIDE9_SETS; ++n) {
        sets[n] = n;
    }
    /* A set read by two stages is packed twice, alike. */
    sets[2] = 0ul;
    CHECK(v9x_vp_wide9_plan(&layout, sets, &plan) == V9X_VP_OK);

    memcpy(source, vertices, sizeof(source));
    for (n = 0ul; n < VERTICES; ++n) {
        vertices[n * DWORDS] += centre;
        vertices[n * DWORDS + 1ul] += centre;
    }
    cut.vertices = (const v9x_u8 *)source;
    cut.vertex_count = indices != 0 ? VERTICES : corners;
    cut.indices = indices;
    cut.index_count = indices != 0 ? corners : 0ul;
    cut.primitive = primitive;
    cut.plan = &plan;
    cut.centre = centre;
    cut.z_clip = 1;
    cut.band = 8192.0f;
    cut.edge = 4096.0f;
    CHECK(v9x_d3d_cut_measure(&cut, inside, crossing) == V9X_TRUE);
    memset(list, 0x5a, sizeof(list));
    CHECK(v9x_d3d_cut_build(&cut,
                            (v9x_u8 *)vertices + cut.vertex_count * STRIDE,
                            list, &added, &listed) == V9X_TRUE);
    CHECK(added <= *crossing * V9X_D3D_CUT_VERTICES);
    CHECK(listed <= 3ul * *inside + *crossing * V9X_D3D_CUT_INDICES);
    CHECK(list[listed] == 0x5a5au);

    triangles = primitive == V9X_D3DPT_TRIANGLELIST ? corners / 3ul
                                                    : corners - 2ul;
    for (n = 0ul; n < triangles; ++n) {
        v9x_u32 corner[3];
        int count;

        if (primitive == V9X_D3DPT_TRIANGLELIST) {
            corner[0] = 3ul * n;
            corner[1] = 3ul * n + 1ul;
            corner[2] = 3ul * n + 2ul;
        } else if (primitive == V9X_D3DPT_TRIANGLESTRIP) {
            corner[0] = n;
            corner[1] = (n & 1ul) != 0ul ? n + 2ul : n + 1ul;
            corner[2] = (n & 1ul) != 0ul ? n + 1ul : n + 2ul;
        } else {
            corner[0] = n + 1ul;
            corner[1] = n + 2ul;
            corner[2] = 0ul;
        }
        for (k = 0ul; k < 3ul; ++k) {
            v9x_u32 v = indices != 0 ? indices[corner[k]] : corner[k];

            v9x_d3d_ps9_wide_vertex(&layout, sets,
                                    (const v9x_u8 *)source + v * STRIDE,
                                    tri + k * WIDE);
        }
        if (v9x_r3d_depth_inside_wide(tri, 3ul, WIDE)) {
            for (k = 0ul; k < 3ul; ++k) {
                tri[k * WIDE] += centre;
                tri[k * WIDE + 1ul] += centre;
            }
            expect(tri, tri + WIDE, tri + 2u * WIDE, &layout, sets, listed,
                   &at, 1);
            continue;
        }
        count = v9x_r3d_clip_depth_wide(tri, WIDE, scratch, result);
        CHECK(count >= 0);
        for (k = 0ul; (int)k < count; ++k) {
            result[k * WIDE] += centre;
            result[k * WIDE + 1ul] += centre;
        }
        for (k = 1ul; (int)k + 1 < count; ++k) {
            expect(result, result + k * WIDE, result + (k + 1ul) * WIDE,
                   &layout, sets, listed, &at, 0);
        }
    }
    CHECK(at == listed);
}

static void fill(float z_low, float z_high)
{
    v9x_u32 n;
    v9x_u32 k;

    for (n = 0ul; n < VERTICES; ++n) {
        float *v = vertices + n * DWORDS;
        v9x_u32 *bits = (v9x_u32 *)v;

        v[0] = random_float(0.0f, 640.0f);
        v[1] = random_float(0.0f, 480.0f);
        v[2] = random_float(z_low, z_high);
        v[3] = random_float(0.05f, 4.0f);
        bits[4] = random_bits() | (random_bits() << 17);
        bits[5] = random_bits() | (random_bits() << 17);
        for (k = 6ul; k < DWORDS; ++k) {
            v[k] = random_float(-2.0f, 2.0f);
        }
    }
}

static void test_against_the_wide_path(void)
{
    static const v9x_u32 primitives[3] = {
        V9X_D3DPT_TRIANGLELIST, V9X_D3DPT_TRIANGLESTRIP,
        V9X_D3DPT_TRIANGLEFAN
    };
    v9x_u16 indices[INDICES];
    v9x_u32 inside;
    v9x_u32 crossing;
    v9x_u32 all_inside = 0ul;
    v9x_u32 all_crossing = 0ul;
    v9x_u32 round;
    v9x_u32 n;

    seed = 20261222ul;
    for (round = 0ul; round < 60ul; ++round) {
        fill(-0.6f, 1.6f);
        for (n = 0ul; n < INDICES; ++n) {
            indices[n] = (v9x_u16)(random_bits() % VERTICES);
        }
        compare(primitives[round % 3ul], (round & 1ul) != 0ul ? indices : 0,
                (round & 1ul) != 0ul ? INDICES : VERTICES - 1u,
                (round & 2ul) != 0ul ? 0.5f : 0.0f, &inside, &crossing);
        all_inside += inside;
        all_crossing += crossing;
    }
    CHECK(all_inside > 50ul && all_crossing > 500ul);

    /* Wholly outside, on either side: nothing. Two sides at once crosses. */
    fill(1.1f, 2.0f);
    compare(V9X_D3DPT_TRIANGLELIST, 0, 39ul, 0.0f, &inside, &crossing);
    CHECK(inside == 0ul && crossing == 0ul);
    fill(-2.0f, -0.1f);
    compare(V9X_D3DPT_TRIANGLESTRIP, 0, 39ul, 0.0f, &inside, &crossing);
    CHECK(inside == 0ul && crossing == 0ul);
    vertices[2] = 3.0f;
    compare(V9X_D3DPT_TRIANGLELIST, 0, 3ul, 0.0f, &inside, &crossing);
    CHECK(inside == 0ul && crossing == 1ul);

    /* The ends of the range, and -0, are inside. */
    fill(0.0f, 1.0f);
    vertices[2] = 1.0f;
    vertices[DWORDS + 2u] = 0.0f;
    ((v9x_u32 *)vertices)[2u * DWORDS + 2u] = 0x80000000ul;
    compare(V9X_D3DPT_TRIANGLELIST, 0, 39ul, 0.5f, &inside, &crossing);
    CHECK(inside == 13ul && crossing == 0ul);
}

/* A cut made of corners alone: a list under the plan's position only. */
static void plain(V9X_D3D_CUT *cut, V9X_VP_WIDE9_PLAN *plan,
                  v9x_u32 count, int z_clip)
{
    memset(plan, 0, sizeof(*plan));
    plan->stride = STRIDE;
    plan->loaded = 3ul;
    plan->type[0] = V9X_VP_TYPE_FLOAT4;
    plan->offset[1] = 28ul;
    plan->type[1] = V9X_VP_TYPE_FLOAT4;
    memset(cut, 0, sizeof(*cut));
    cut->vertices = (const v9x_u8 *)vertices;
    cut->vertex_count = count;
    cut->primitive = V9X_D3DPT_TRIANGLELIST;
    cut->plan = plan;
    cut->z_clip = z_clip;
    cut->band = 8192.0f;
    cut->edge = 4096.0f;
}

static int build(const V9X_D3D_CUT *cut, v9x_u32 *made, v9x_u32 *listed)
{
    return v9x_d3d_cut_build(cut, (v9x_u8 *)vertices +
                                      cut->vertex_count * STRIDE,
                             list, made, listed) == V9X_TRUE;
}

/* The band: against v9x_r3d_clip_wide_floats, which cuts to a rectangle.
 * No depth cut, so z is left alone wherever it is. Haswell's band and edge,
 * and Gen3's, whose edge is its band. */
static void test_band(float band, float edge)
{
    static float tri[3u * WIDE];
    static float scratch[2u * V9X_R3D_CLIP_MAX_VERTICES * WIDE];
    static float result[V9X_R3D_CLIP_MAX_VERTICES * WIDE];
    V9X_VP_WIDE9_PLAN plan;
    V9X_D3D_CUT cut;
    V9X_R3D_RECT rect;
    v9x_u32 inside;
    v9x_u32 crossing;
    v9x_u32 made;
    v9x_u32 listed;
    v9x_u32 all = 0ul;
    v9x_u32 round;
    v9x_u32 k;
    v9x_u32 i;
    int count;

    rect.left = rect.top = -edge;
    rect.right = rect.bottom = edge;
    for (round = 0ul; round < 400ul; ++round) {
        fill(-0.5f, 1.5f);
        memset(tri, 0, sizeof(tri));
        for (k = 0ul; k < 3ul; ++k) {
            float *v = vertices + k * DWORDS;

            v[0] = random_float(-5.0f * edge, 5.0f * edge);
            v[1] = random_float(-5.0f * edge, 5.0f * edge);
            for (i = 0ul; i < 4ul; ++i) {
                tri[k * WIDE + i] = v[i];
                tri[k * WIDE + 4ul + i] = v[7ul + i];
            }
        }
        plain(&cut, &plan, 3ul, 0);
        cut.band = band;
        cut.edge = edge;
        CHECK(v9x_d3d_cut_measure(&cut, &inside, &crossing) == V9X_TRUE);
        CHECK(build(&cut, &made, &listed));
        count = v9x_r3d_clip_wide_floats(tri, WIDE, 1.0e9f, &rect, scratch,
                                         result);
        if (inside != 0ul) {
            CHECK(made == 0ul && listed == 3ul);
            continue;
        }
        if (count < 3) {
            CHECK(made == 0ul && listed == 0ul);
            continue;
        }
        ++all;
        CHECK(crossing == 1ul && (int)made == count &&
              listed == 3ul * (made - 2ul));
        for (k = 0ul; k < made; ++k) {
            const float *got = vertices + (3ul + k) * DWORDS;

            CHECK(got[0] >= -edge && got[0] <= edge);
            CHECK(got[1] >= -edge && got[1] <= edge);
            for (i = 0ul; i < 4ul; ++i) {
                CHECK(near_to(got[i], result[k * WIDE + i],
                              i < 2ul ? 0.01f : 0.0001f));
                CHECK(near_to(got[7ul + i], result[k * WIDE + 4ul + i],
                              0.001f));
            }
        }
    }
    CHECK(all > 100ul);

    /* What the engine draws as it is: inside the band and under it across;
     * one of a mesh being past it does not touch the others. */
    fill(0.2f, 0.8f);
    vertices[0] = -4000.0f;
    vertices[DWORDS] = 4100.0f;
    vertices[3u * DWORDS] = 9000.0f;
    plain(&cut, &plan, 6ul, 1);
    CHECK(v9x_d3d_cut_measure(&cut, &inside, &crossing) == V9X_TRUE);
    CHECK(inside == 1ul && crossing == 1ul);
    vertices[0] = -4093.0f;
    CHECK(v9x_d3d_cut_measure(&cut, &inside, &crossing) == V9X_TRUE);
    CHECK(inside == 0ul && crossing == 2ul);
    /* Off one side altogether. */
    vertices[3u * DWORDS] = 9000.0f;
    vertices[4u * DWORDS] = 9500.0f;
    vertices[5u * DWORDS] = 5000.0f;
    CHECK(v9x_d3d_cut_measure(&cut, &inside, &crossing) == V9X_TRUE);
    CHECK(crossing == 1ul);
}

/* A triangle as it is in clip space, x and y scaled to the screen: whether
 * it covers a pixel in front of the eye, and its z and attribute there. */
static int covers(const double p[3][5], double x, double y, double *z,
                  double *attribute, double *margin)
{
    double b[3];
    double all = 0.0;
    double det = 0.0;
    double m[3][3];
    int k;

    for (k = 0; k < 3; ++k) {
        int n = (k + 1) % 3;
        int o = (k + 2) % 3;

        m[k][0] = p[n][1] * p[o][3] - p[o][1] * p[n][3];
        m[k][1] = p[o][0] * p[n][3] - p[n][0] * p[o][3];
        m[k][2] = p[n][0] * p[o][1] - p[o][0] * p[n][1];
        b[k] = m[k][0] * x + m[k][1] * y + m[k][2];
    }
    for (k = 0; k < 3; ++k) {
        det += p[0][k == 2 ? 3 : k] * m[0][k];
    }
    *margin = 0.0;
    if (det > -1.0e-6 && det < 1.0e-6) {
        return 0;
    }
    *z = 0.0;
    *attribute = 0.0;
    *margin = 1.0e30;
    for (k = 0; k < 3; ++k) {
        b[k] /= det;
        all += b[k];
    }
    for (k = 0; k < 3; ++k) {
        double share = all != 0.0 ? b[k] / all : 0.0;
        double off = share < 0.0 ? -share : share;

        *z += b[k] * p[k][2];
        *attribute += share * p[k][4];
        if (off < *margin) {
            *margin = off;
        }
    }
    return all > 0.0 && b[0] >= 0.0 && b[1] >= 0.0 && b[2] >= 0.0;
}

/*
 * Corners behind the eye, where the wide clip has no right answer to give:
 * random triangles in clip space under a real projection, projected as the
 * runtime projects them, cut, and every pixel of a grid asked of both.
 */
static void test_behind_the_eye(void)
{
    static const double near_plane = 0.5;
    static const double far_plane = 50.0;
    V9X_VP_WIDE9_PLAN plan;
    V9X_D3D_CUT cut;
    double p[3][5];
    double q[3][5];
    double scale = far_plane / (far_plane - near_plane);
    v9x_u32 made;
    v9x_u32 listed;
    v9x_u32 behind;
    v9x_u32 compared = 0ul;
    v9x_u32 round;
    v9x_u32 k;
    v9x_u32 n;
    int gx;
    int gy;

    for (round = 0ul; round < 600ul; ++round) {
        fill(0.0f, 1.0f);
        behind = 0ul;
        for (k = 0ul; k < 3ul; ++k) {
            float *v = vertices + k * DWORDS;
            double w = random_float(-20.0f, 60.0f);

            if (w > -0.05 && w < 0.05) {
                w = 0.05;
            }
            behind += w < 0.0 ? 1ul : 0ul;
            p[k][0] = 320.0 * w + random_float(-9000.0f, 9000.0f);
            p[k][1] = 240.0 * w + random_float(-9000.0f, 9000.0f);
            p[k][2] = scale * (w - near_plane);
            p[k][3] = w;
            p[k][4] = random_float(-4.0f, 4.0f);
            v[0] = (float)(p[k][0] / w);
            v[1] = (float)(p[k][1] / w);
            v[2] = (float)(p[k][2] / w);
            v[3] = (float)(1.0 / w);
            v[7] = (float)p[k][4];
        }
        plain(&cut, &plan, 3ul, 1);
        CHECK(build(&cut, &made, &listed));
        if (behind == 3ul) {
            CHECK(listed == 0ul);
        }
        for (k = 3ul; k < 3ul + made; ++k) {
            CHECK(vertices[k * DWORDS + 3u] > 0.0f);
            CHECK(vertices[k * DWORDS + 2u] >= 0.0f &&
                  vertices[k * DWORDS + 2u] <= 1.0001f);
        }
        for (gy = 0; gy < 12; ++gy) {
            for (gx = 0; gx < 16; ++gx) {
                double x = 20.0 + 40.0 * gx;
                double y = 20.0 + 40.0 * gy;
                double z;
                double a;
                double margin;
                double got_z;
                double got_a;
                double least = 1.0;
                v9x_u32 hits = 0ul;
                int want = covers((const double (*)[5])p, x, y, &z, &a,
                                  &margin);

                /* Not on an edge, where either answer will do. */
                if (margin < 0.002 || (want && (z < 0.002 && z > -0.002)) ||
                    (want && z > 0.998 && z < 1.002)) {
                    continue;
                }
                want = want && z > 0.0 && z < 1.0;
                for (n = 0ul; n < listed; n += 3ul) {
                    for (k = 0ul; k < 3ul; ++k) {
                        const float *v =
                            vertices + (v9x_u32)list[n + k] * DWORDS;

                        q[k][3] = 1.0 / v[3];
                        q[k][0] = v[0] * q[k][3];
                        q[k][1] = v[1] * q[k][3];
                        q[k][2] = v[2] * q[k][3];
                        q[k][4] = v[7];
                    }
                    if (covers((const double (*)[5])q, x, y, &got_z, &got_a,
                               &margin)) {
                        ++hits;
                        if (margin >= 0.0005) {
                            CHECK(got_z - z < 0.003 && z - got_z < 0.003);
                            CHECK(got_a - a < 0.05 && a - got_a < 0.05);
                        }
                    }
                    if (margin < least) {
                        least = margin;
                    }
                }
                /* The fan's own inner edges may take a pixel twice here. */
                if (least < 0.0005) {
                    continue;
                }
                CHECK(hits == (want ? 1ul : 0ul));
                if (want && behind != 0ul) {
                    ++compared;
                }
            }
        }
    }
    CHECK(compared > 1000ul);
}

/* What goes back to the CPU path. */
static void test_refusals(void)
{
    static const v9x_u32 bad[3] = { 0x7fc00000ul, 0x7f800000ul,
                                    0xff800000ul };
    V9X_VP_WIDE9_PLAN plan;
    V9X_D3D_CUT cut;
    v9x_u32 a;
    v9x_u32 b;
    v9x_u32 n;
    v9x_u32 k;

    plain(&cut, &plan, 3ul, 1);
    for (n = 0ul; n < 3ul; ++n) {
        for (k = 0ul; k < 4ul; ++k) {
            fill(0.2f, 0.8f);
            ((v9x_u32 *)vertices)[DWORDS + k] = bad[n];
            CHECK(v9x_d3d_cut_measure(&cut, &a, &b) == V9X_FALSE);
            CHECK(!build(&cut, &a, &b));
        }
    }
}

unsigned int v9x_run_d3d_cut_tests(void)
{
    failures = 0u;
    test_against_the_wide_path();
    test_band(8192.0f, 4096.0f);
    test_band(1024.0f, 1024.0f);
    test_behind_the_eye();
    test_refusals();
    if (failures == 0u) {
        puts("PASS: the depth and band cut for draws read in place");
    }
    return failures;
}
