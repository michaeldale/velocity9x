/*
 * Transform and lighting on the CPU (d3d_tnl_cpu.h). Pure: no C runtime,
 * the reference evaluator for the lighting and fog, plain float maths for
 * the rest.
 */
#include "d3d_tnl_cpu.h"
#include "../r3d/r3d_tnl_ref.h"

/* Float to long, rounding to nearest, by the FPU's own store: a cast
 * would pull in Watcom's __CHP, and the HAL links no runtime (d3d_fog.c's
 * helper). */
#ifdef __WATCOMC__
static double v9x_d3d_tnl_cpu_sqrt(double value);
#pragma aux v9x_d3d_tnl_cpu_sqrt = "fsqrt" parm [8087] value [8087];
static long v9x_d3d_tnl_cpu_round(float value);
#pragma aux v9x_d3d_tnl_cpu_round = \
    "sub esp,4" \
    "fistp dword ptr [esp]" \
    "pop eax" \
    parm [8087] value [eax] modify exact [eax];
#else
#include <math.h>
#define v9x_d3d_tnl_cpu_sqrt sqrt
static long v9x_d3d_tnl_cpu_round(float value)
{
    return (long)(value + 0.5f);
}
#endif

/* The payload is not aligned: little-endian bytes, as d3d_tnl.c reads. */
static v9x_u32 v9x_d3d_tnl_cpu_dword(const v9x_u8 *p)
{
    return (v9x_u32)p[0] | ((v9x_u32)p[1] << 8) | ((v9x_u32)p[2] << 16) |
           ((v9x_u32)p[3] << 24);
}

static float v9x_d3d_tnl_cpu_float(const v9x_u8 *p)
{
    union {
        v9x_u32 bits;
        float value;
    } u;

    u.bits = v9x_d3d_tnl_cpu_dword(p);
    return u.value;
}

static void v9x_d3d_tnl_cpu_put(v9x_u8 *p, v9x_u32 value)
{
    p[0] = (v9x_u8)value;
    p[1] = (v9x_u8)(value >> 8);
    p[2] = (v9x_u8)(value >> 16);
    p[3] = (v9x_u8)(value >> 24);
}

static void v9x_d3d_tnl_cpu_put_float(v9x_u8 *p, float value)
{
    union {
        v9x_u32 bits;
        float value;
    } u;

    u.value = value;
    v9x_d3d_tnl_cpu_put(p, u.bits);
}

/* A D3DCOLOR (B, G, R, A in memory) as r g b a in [0, 1]. */
static void v9x_d3d_tnl_cpu_color(const v9x_u8 *p, float *out)
{
    out[0] = (float)p[2] / 255.0f;
    out[1] = (float)p[1] / 255.0f;
    out[2] = (float)p[0] / 255.0f;
    out[3] = (float)p[3] / 255.0f;
}

/* A [0, 1] value as a byte, rounded; clamped first. */
static v9x_u32 v9x_d3d_tnl_cpu_byte(float value)
{
    if (!(value > 0.0f)) {
        return 0ul;
    }
    if (value >= 1.0f) {
        return 255ul;
    }
    return (v9x_u32)v9x_d3d_tnl_cpu_round(value * 255.0f);
}

static v9x_u32 v9x_d3d_tnl_cpu_pack(const float *c)
{
    return (v9x_d3d_tnl_cpu_byte(c[3]) << 24) |
           (v9x_d3d_tnl_cpu_byte(c[0]) << 16) |
           (v9x_d3d_tnl_cpu_byte(c[1]) << 8) | v9x_d3d_tnl_cpu_byte(c[2]);
}

static float v9x_d3d_tnl_cpu_dot3(const float *a, const float *b)
{
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}

static void v9x_d3d_tnl_cpu_unit(float *v)
{
    double length = v9x_d3d_tnl_cpu_sqrt((double)v9x_d3d_tnl_cpu_dot3(v, v));

    if (length > 0.0) {
        v[0] = (float)(v[0] / length);
        v[1] = (float)(v[1] / length);
        v[2] = (float)(v[2] / length);
    }
}

/* out = a b, Direct3D's row-major 4x4 product. */
static void v9x_d3d_tnl_cpu_multiply(float out[4][4], const float a[4][4],
                                     const float b[4][4])
{
    v9x_u32 r;
    v9x_u32 c;

    for (r = 0ul; r < 4ul; ++r) {
        for (c = 0ul; c < 4ul; ++c) {
            out[r][c] = a[r][0] * b[0][c] + a[r][1] * b[1][c] +
                        a[r][2] * b[2][c] + a[r][3] * b[3][c];
        }
    }
}

/* The inverse of m by Gauss-Jordan with partial pivoting; 0 when m is
 * singular. */
static int v9x_d3d_tnl_cpu_invert(const float m[4][4], float inv[4][4])
{
    float a[4][8];
    v9x_u32 r;
    v9x_u32 c;
    v9x_u32 k;

    for (r = 0ul; r < 4ul; ++r) {
        for (c = 0ul; c < 4ul; ++c) {
            a[r][c] = m[r][c];
            a[r][c + 4ul] = r == c ? 1.0f : 0.0f;
        }
    }
    for (c = 0ul; c < 4ul; ++c) {
        v9x_u32 pivot = c;
        float scale;

        for (r = c + 1ul; r < 4ul; ++r) {
            float x = a[r][c] < 0.0f ? -a[r][c] : a[r][c];
            float y = a[pivot][c] < 0.0f ? -a[pivot][c] : a[pivot][c];

            if (x > y) {
                pivot = r;
            }
        }
        if (a[pivot][c] == 0.0f) {
            return 0;
        }
        if (pivot != c) {
            for (k = 0ul; k < 8ul; ++k) {
                float t = a[c][k];

                a[c][k] = a[pivot][k];
                a[pivot][k] = t;
            }
        }
        scale = 1.0f / a[c][c];
        for (k = 0ul; k < 8ul; ++k) {
            a[c][k] *= scale;
        }
        for (r = 0ul; r < 4ul; ++r) {
            float f = a[r][c];

            if (r == c || f == 0.0f) {
                continue;
            }
            for (k = 0ul; k < 8ul; ++k) {
                a[r][k] -= f * a[c][k];
            }
        }
    }
    for (r = 0ul; r < 4ul; ++r) {
        for (c = 0ul; c < 4ul; ++c) {
            inv[r][c] = a[r][c + 4ul];
        }
    }
    return 1;
}

void v9x_d3d_tnl_cpu_setup(V9X_D3D_TNL_CPU *cpu, V9X_D3D_TNL_STATE *state,
                           const V9X_D3D_TNL_LAYOUT *layout, float x,
                           float y, float width, float height)
{
    v9x_u32 s;
    v9x_u32 r;
    v9x_u32 c;

    cpu->vs = 0;
    cpu->sets = V9X_D3D_TNL_CPU_SETS;
    v9x_d3d_tnl_key(state, layout, &cpu->key, &cpu->constants);
    /* The coordinates are this file's; the evaluator does the rest. */
    cpu->key.texture_count = 0ul;
    cpu->key.texture_matrix = 0ul;
    cpu->key.texture_gen = 0ul;
    cpu->key.texture_divide = 0ul;
    cpu->vertex_fog = state->fog_enable != 0ul &&
                      state->fog_table_mode == 0ul &&
                      cpu->key.fog_mode != V9X_R3D_TNL_FOG_NONE;
    if (!cpu->vertex_fog) {
        cpu->key.fog_mode = V9X_R3D_TNL_FOG_NONE;
        cpu->key.fog_distance = V9X_R3D_TNL_FOG_DEPTH;
    }
    cpu->layout = *layout;
    cpu->weights = v9x_d3d_tnl_weights(state, layout);
    cpu->indexed = v9x_d3d_tnl_indexed(state, layout);
    cpu->indices = v9x_d3d_tnl_indices(state, layout);
    cpu->blending = cpu->weights != 0ul || cpu->indexed;
    cpu->state = state;
    if (cpu->blending) {
        if (!cpu->indexed) {
            for (s = 0ul; s <= cpu->weights; ++s) {
                v9x_d3d_tnl_world_view(state, s, cpu->blend_rows[s],
                                       cpu->blend_normal[s]);
            }
        }
        /* Eye space in: model-view and normal the identity, the clip
         * position the projection's. */
        for (r = 0ul; r < 4ul; ++r) {
            for (c = 0ul; c < 4ul; ++c) {
                cpu->constants.model_view[r][c] = r == c ? 1.0f : 0.0f;
                cpu->constants.model_view_projection[r][c] =
                    state->projection[c][r];
                if (r < 3ul) {
                    cpu->constants.normal[r][c] =
                        r == c ? 1.0f : 0.0f;
                }
            }
        }
    }
    cpu->local_viewer = state->local_viewer != 0ul;
    cpu->normalize = state->normalize != 0ul;
    for (s = 0ul; s < V9X_D3D_TNL_CPU_SETS9; ++s) {
        cpu->gen[s] = state->texcoord_index[s] >> 16;
        cpu->set[s] = state->texcoord_index[s] & 0xfffful;
        cpu->count[s] = state->transform_flags[s] &
                        V9X_D3D_TNL_TTFF_COUNT_MASK;
        for (r = 0ul; r < 4ul; ++r) {
            for (c = 0ul; c < 4ul; ++c) {
                cpu->matrix[s][r][c] = state->texture[s][r][c];
            }
        }
    }
    cpu->view_x = x;
    cpu->view_y = y;
    cpu->half_width = width * 0.5f;
    cpu->half_height = height * 0.5f;
    cpu->z_min = state->min_z;
    cpu->z_range = state->max_z - state->min_z;
    cpu->view_height = height;
    cpu->point_size = state->point_size;
    cpu->point_min = state->point_min;
    cpu->point_max = state->point_max;
    cpu->point_a = state->point_a;
    cpu->point_b = state->point_b;
    cpu->point_c = state->point_c;
    cpu->point_scale = state->point_scale != 0ul;
    cpu->planes = v9x_d3d_tnl_clip_planes(state, 0, cpu->plane);
}

v9x_u32 v9x_d3d_tnl_clip_planes(const V9X_D3D_TNL_STATE *state,
                                int programmed,
                                float plane[V9X_D3D_TNL_CLIP_PLANES][4])
{
    float vp[4][4];
    float inv[4][4];
    v9x_u32 planes = 0ul;
    v9x_u32 i;
    v9x_u32 r;

    if (!v9x_d3d_tnl_clips(state)) {
        return 0ul;
    }
    if (!programmed) {
        v9x_d3d_tnl_cpu_multiply(vp, state->view, state->projection);
        if (!v9x_d3d_tnl_cpu_invert(vp, inv)) {
            return 0ul;
        }
    }
    for (i = 0ul; i < V9X_D3D_TNL_CLIP_PLANES; ++i) {
        if ((state->clip_enable & (1ul << i)) == 0ul) {
            continue;
        }
        for (r = 0ul; r < 4ul; ++r) {
            plane[planes][r] = programmed ? state->clip_plane[i][r] :
                inv[r][0] * state->clip_plane[i][0] +
                inv[r][1] * state->clip_plane[i][1] +
                inv[r][2] * state->clip_plane[i][2] +
                inv[r][3] * state->clip_plane[i][3];
        }
        ++planes;
    }
    return planes;
}

void v9x_d3d_tnl_cpu_setup_vs(V9X_D3D_TNL_CPU *cpu,
                              const V9X_D3D_TNL_STATE *state,
                              const V9X_VS11_PROGRAM *program,
                              const float (*constants)[4],
                              const v9x_u8 *const *bases,
                              const v9x_u32 *strides, float x, float y,
                              float width, float height)
{
    v9x_u32 s;

    cpu->vs = program;
    cpu->sets = V9X_D3D_TNL_CPU_SETS;
    cpu->vs_constants = constants;
    for (s = 0ul; s < V9X_VS11_STREAMS; ++s) {
        cpu->vs_base[s] = bases[s];
        cpu->vs_stride[s] = strides[s];
    }
    cpu->layout.stride = strides[0];
    cpu->weights = 0ul;
    cpu->blending = 0;
    cpu->indexed = 0;
    cpu->vertex_fog = state->fog_enable != 0ul &&
                      state->fog_table_mode == 0ul;
    for (s = 0ul; s < V9X_D3D_TNL_CPU_SETS9; ++s) {
        cpu->gen[s] = 0ul;
        cpu->set[s] = state->texcoord_index[s] & 7ul;
        cpu->count[s] = 0ul;
    }
    cpu->view_x = x;
    cpu->view_y = y;
    cpu->half_width = width * 0.5f;
    cpu->half_height = height * 0.5f;
    cpu->z_min = state->min_z;
    cpu->z_range = state->max_z - state->min_z;
    cpu->view_height = height;
    cpu->point_size = state->point_size;
    cpu->point_min = state->point_min;
    cpu->point_max = state->point_max;
    cpu->point_scale = 0;
    cpu->planes = v9x_d3d_tnl_clip_planes(state, 1, cpu->plane);
}

static float v9x_d3d_tnl_cpu_sat(float x)
{
    if (!(x > 0.0f)) {
        return 0.0f;
    }
    return x > 1.0f ? 1.0f : x;
}

static void v9x_d3d_tnl_cpu_vs_vertex(const V9X_D3D_TNL_CPU *cpu,
                                      const v9x_u8 *source,
                                      V9X_D3D_TNL_CPU_VERTEX *out)
{
    const V9X_VS11_PROGRAM *p = cpu->vs;
    float v[V9X_VS11_INPUTS][4];
    V9X_VS11_OUTPUT o;
    v9x_u32 index = 0ul;
    v9x_u32 i;
    v9x_u32 k;

    if (cpu->vs_stride[0] != 0ul && cpu->vs_base[0] != 0 &&
        source >= cpu->vs_base[0]) {
        index = (v9x_u32)(source - cpu->vs_base[0]) / cpu->vs_stride[0];
    }
    for (i = 0ul; i < V9X_VS11_INPUTS; ++i) {
        v[i][0] = 0.0f;
        v[i][1] = 0.0f;
        v[i][2] = 0.0f;
        v[i][3] = 1.0f;
    }
    for (i = 0ul; i < p->elements; ++i) {
        const V9X_VS11_ELEMENT *e = &p->element[i];
        const v9x_u8 *at = e->stream == 0ul
            ? source
            : cpu->vs_base[e->stream] != 0
                  ? cpu->vs_base[e->stream] + index * cpu->vs_stride[e->stream]
                  : 0;

        if (at != 0) {
            v9x_vs11_fetch(e->type, at + e->offset, v[e->reg]);
        }
    }
    v9x_vs11_run(p, cpu->vs_constants, (const float (*)[4])v, &o);
    for (k = 0ul; k < 4ul; ++k) {
        out->clip[k] = o.position[k];
        out->color[0][k] = v9x_d3d_tnl_cpu_sat(o.color[0][k]);
        out->color[1][k] = v9x_d3d_tnl_cpu_sat(o.color[1][k]);
    }
    if (cpu->vertex_fog) {
        out->color[1][3] = v9x_d3d_tnl_cpu_sat(o.fog);
    }
    for (i = 0ul; i < cpu->sets; ++i) {
        for (k = 0ul; k < 4ul; ++k) {
            out->set[i][k] = o.texture[cpu->set[i] & 7ul][k];
        }
    }
    out->psize = (p->outputs & V9X_VS11_WRITES_PTS) != 0ul ? o.point_size
                                                           : cpu->point_size;
    if (out->psize < cpu->point_min) {
        out->psize = cpu->point_min;
    }
    if (out->psize > cpu->point_max) {
        out->psize = cpu->point_max;
    }
}

/* Set `set` of the source, extended: 1 after the last float, 0 past it;
 * (0, 0, 0, 1) when the vertex has no such set. */
static void v9x_d3d_tnl_cpu_source_set(const V9X_D3D_TNL_LAYOUT *layout,
                                       v9x_u32 set, const v9x_u8 *source,
                                       float *out)
{
    v9x_u32 floats;
    v9x_u32 k;

    out[0] = 0.0f;
    out[1] = 0.0f;
    out[2] = 0.0f;
    out[3] = 1.0f;
    if (layout->sets == 0ul) {
        return;
    }
    if (set >= layout->sets) {
        set = 0ul;
    }
    floats = layout->tex_floats[set];
    for (k = 0ul; k < 4ul; ++k) {
        out[k] = k < floats ? v9x_d3d_tnl_cpu_float(source +
                                                     layout->tex[set] +
                                                     k * 4ul)
               : k == floats ? 1.0f : 0.0f;
    }
}

void v9x_d3d_tnl_cpu_vertex(const V9X_D3D_TNL_CPU *cpu,
                            const v9x_u8 *source,
                            V9X_D3D_TNL_CPU_VERTEX *out)
{
    const V9X_D3D_TNL_LAYOUT *layout = &cpu->layout;
    const V9X_R3D_TNL_CONSTANTS *k = &cpu->constants;
    V9X_R3D_TNL_INPUT in;
    V9X_R3D_TNL_OUTPUT result;
    float eye[3];
    float normal[3];
    v9x_u32 i;
    v9x_u32 s;
    v9x_u32 r;
    int need_eye = 0;
    int need_normal = 0;

    if (cpu->vs != 0) {
        v9x_d3d_tnl_cpu_vs_vertex(cpu, source, out);
        return;
    }
    for (i = 0ul; i < 3ul; ++i) {
        eye[i] = 0.0f;
        normal[i] = 0.0f;
    }
    for (i = 0ul; i < 4ul; ++i) {
        in.position[i] = i < 3ul ? v9x_d3d_tnl_cpu_float(source + i * 4ul)
                                 : 1.0f;
        in.normal[i] = 0.0f;
        in.color[0][i] = 1.0f;
        in.color[1][i] = 0.0f;
        in.texture[0][i] = 0.0f;
        in.texture[1][i] = 0.0f;
    }
    if (layout->normal != V9X_D3D_TNL_ABSENT) {
        for (i = 0ul; i < 3ul; ++i) {
            in.normal[i] = v9x_d3d_tnl_cpu_float(source + layout->normal +
                                                 i * 4ul);
        }
    }
    /* Blended: position and normal into eye space here, each world
     * matrix's by its weight, the last's by one less the rest. */
    if (cpu->blending) {
        float position[4];
        float normal_in[3];
        float rest = 1.0f;
        v9x_u32 indices = 0ul;

        if (cpu->indexed) {
            indices = (v9x_u32)source[cpu->indices] |
                      ((v9x_u32)source[cpu->indices + 1ul] << 8) |
                      ((v9x_u32)source[cpu->indices + 2ul] << 16) |
                      ((v9x_u32)source[cpu->indices + 3ul] << 24);
        }

        for (i = 0ul; i < 4ul; ++i) {
            position[i] = in.position[i];
            in.position[i] = i == 3ul ? 1.0f : 0.0f;
        }
        for (i = 0ul; i < 3ul; ++i) {
            normal_in[i] = in.normal[i];
            in.normal[i] = 0.0f;
        }
        for (s = 0ul; s <= cpu->weights; ++s) {
            const float(*rows)[4] = cpu->blend_rows[s];
            const float(*normal)[4] = cpu->blend_normal[s];
            float w;

            if (s < cpu->weights) {
                w = v9x_d3d_tnl_cpu_float(source + 12ul + s * 4ul);
                rest -= w;
            } else {
                w = rest;
            }
            if (cpu->indexed) {
                v9x_u32 m = (indices >> (s * 8ul)) & 0xfful;

                v9x_d3d_tnl_blend_ready(cpu->state, m);
                rows = cpu->state->blend_rows[m];
                normal = cpu->state->blend_normal[m];
            }
            for (r = 0ul; r < 3ul; ++r) {
                in.position[r] += w * (rows[r][0] * position[0] +
                                       rows[r][1] * position[1] +
                                       rows[r][2] * position[2] +
                                       rows[r][3]);
                in.normal[r] += w * v9x_d3d_tnl_cpu_dot3(normal[r],
                                                         normal_in);
            }
        }
    }
    if (layout->diffuse != V9X_D3D_TNL_ABSENT) {
        v9x_d3d_tnl_cpu_color(source + layout->diffuse, in.color[0]);
    }
    if (layout->specular != V9X_D3D_TNL_ABSENT) {
        v9x_d3d_tnl_cpu_color(source + layout->specular, in.color[1]);
    }
    if ((cpu->key.flags & V9X_R3D_TNL_LIGHTING) == 0ul && !cpu->vertex_fog) {
        /* Unlit, no vertex fog: the evaluator's answer without it - the
         * clip position, and the colours as they came (absent ones are
         * already its defaults, white and transparent black). */
        for (r = 0ul; r < 4ul; ++r) {
            out->clip[r] = k->model_view_projection[r][0] * in.position[0] +
                           k->model_view_projection[r][1] * in.position[1] +
                           k->model_view_projection[r][2] * in.position[2] +
                           k->model_view_projection[r][3];
            out->color[0][r] = in.color[0][r];
            out->color[1][r] = in.color[1][r];
        }
    } else if (v9x_r3d_tnl_ref_vertex(&cpu->key, k, &in, &result) !=
               V9X_STATUS_OK) {
        /* A key the setup made always passes; be safe all the same. */
        for (i = 0ul; i < 4ul; ++i) {
            result.clip[i] = 0.0f;
            result.color[0][i] = 0.0f;
            result.color[1][i] = 0.0f;
        }
        result.fog = 1.0f;
        for (i = 0ul; i < 4ul; ++i) {
            out->clip[i] = result.clip[i];
            out->color[0][i] = result.color[0][i];
            out->color[1][i] = result.color[1][i];
        }
    } else {
        for (i = 0ul; i < 4ul; ++i) {
            out->clip[i] = result.clip[i];
            out->color[0][i] = result.color[0][i];
            out->color[1][i] = result.color[1][i];
        }
        if (cpu->vertex_fog) {
            out->color[1][3] = result.fog;
        }
    }

    /* The point size: the vertex's or POINTSIZE, scaled by the eye
     * distance De as Direct3D does under POINTSCALEENABLE, the viewport's
     * height times sqrt(1 / (A + B De + C De^2)); clamped to the bounds. */
    out->psize = layout->psize != V9X_D3D_TNL_ABSENT
                     ? v9x_d3d_tnl_cpu_float(source + layout->psize)
                     : cpu->point_size;
    if (cpu->point_scale) {
        float e[3];
        float de;
        float q;

        for (r = 0ul; r < 3ul; ++r) {
            e[r] = k->model_view[r][0] * in.position[0] +
                   k->model_view[r][1] * in.position[1] +
                   k->model_view[r][2] * in.position[2] +
                   k->model_view[r][3];
        }
        de = (float)v9x_d3d_tnl_cpu_sqrt((double)v9x_d3d_tnl_cpu_dot3(e, e));
        q = cpu->point_a + cpu->point_b * de + cpu->point_c * de * de;
        out->psize = q > 0.0f
            ? cpu->view_height * out->psize *
                  (float)v9x_d3d_tnl_cpu_sqrt(1.0 / (double)q)
            : cpu->point_max;
    }
    if (out->psize < cpu->point_min) {
        out->psize = cpu->point_min;
    }
    if (out->psize > cpu->point_max) {
        out->psize = cpu->point_max;
    }

    for (s = 0ul; s < cpu->sets; ++s) {
        if (cpu->gen[s] == V9X_R3D_TNL_GEN_POSITION ||
            (cpu->gen[s] == V9X_R3D_TNL_GEN_REFLECTION &&
             cpu->local_viewer)) {
            need_eye = 1;
        }
        if (cpu->gen[s] == V9X_R3D_TNL_GEN_NORMAL ||
            cpu->gen[s] == V9X_R3D_TNL_GEN_REFLECTION) {
            need_normal = 1;
        }
    }
    if (need_eye) {
        for (r = 0ul; r < 3ul; ++r) {
            eye[r] = k->model_view[r][0] * in.position[0] +
                     k->model_view[r][1] * in.position[1] +
                     k->model_view[r][2] * in.position[2] +
                     k->model_view[r][3];
        }
    }
    if (need_normal) {
        for (r = 0ul; r < 3ul; ++r) {
            normal[r] = v9x_d3d_tnl_cpu_dot3(k->normal[r], in.normal);
        }
        if (cpu->normalize) {
            v9x_d3d_tnl_cpu_unit(normal);
        }
    }

    for (s = 0ul; s < cpu->sets; ++s) {
        float v[4];
        v9x_u32 gen = cpu->gen[s];

        if (gen == V9X_R3D_TNL_GEN_NORMAL) {
            v[0] = normal[0];
            v[1] = normal[1];
            v[2] = normal[2];
            v[3] = 1.0f;
        } else if (gen == V9X_R3D_TNL_GEN_POSITION) {
            v[0] = eye[0];
            v[1] = eye[1];
            v[2] = eye[2];
            v[3] = 1.0f;
        } else if (gen == V9X_R3D_TNL_GEN_REFLECTION) {
            float e[3];
            float twice;

            /* E toward the eye: from the vertex, or the infinite viewer's
             * (0, 0, -1) (d3d_tnl.c's viewer). */
            if (cpu->local_viewer) {
                e[0] = -eye[0];
                e[1] = -eye[1];
                e[2] = -eye[2];
                v9x_d3d_tnl_cpu_unit(e);
            } else {
                e[0] = 0.0f;
                e[1] = 0.0f;
                e[2] = -1.0f;
            }
            twice = 2.0f * v9x_d3d_tnl_cpu_dot3(e, normal);
            v[0] = twice * normal[0] - e[0];
            v[1] = twice * normal[1] - e[1];
            v[2] = twice * normal[2] - e[2];
            v[3] = 1.0f;
        } else {
            v9x_d3d_tnl_cpu_source_set(layout, cpu->set[s], source, v);
        }
        if (cpu->count[s] != 0ul) {
            /* A row vector through the matrix, as Direct3D multiplies. */
            for (r = 0ul; r < 4ul; ++r) {
                out->set[s][r] = v[0] * cpu->matrix[s][0][r] +
                                 v[1] * cpu->matrix[s][1][r] +
                                 v[2] * cpu->matrix[s][2][r] +
                                 v[3] * cpu->matrix[s][3][r];
            }
        } else {
            for (r = 0ul; r < 4ul; ++r) {
                out->set[s][r] = v[r];
            }
        }
    }
}

/* The floats of a vertex before its sets, for interpolation. */
#define V9X_D3D_TNL_CPU_FLOATS \
    (sizeof(V9X_D3D_TNL_CPU_VERTEX) / sizeof(float) - \
     V9X_D3D_TNL_CPU_SETS9 * 4u)

/* out = a + t (b - a), every float the setup writes. */
static void v9x_d3d_tnl_cpu_lerp(const V9X_D3D_TNL_CPU *cpu,
                                 const V9X_D3D_TNL_CPU_VERTEX *a,
                                 const V9X_D3D_TNL_CPU_VERTEX *b, float t,
                                 V9X_D3D_TNL_CPU_VERTEX *out)
{
    const float *x = (const float *)a;
    const float *y = (const float *)b;
    float *o = (float *)out;
    v9x_u32 i;

    for (i = 0ul; i < (v9x_u32)V9X_D3D_TNL_CPU_FLOATS + cpu->sets * 4ul;
         ++i) {
        o[i] = x[i] + t * (y[i] - x[i]);
    }
}

/* A plane's signed distance: z, w - z, or w less a hair (so no w of 0
 * reaches the divide). */
static float v9x_d3d_tnl_cpu_distance(const V9X_D3D_TNL_CPU *cpu,
                                      const V9X_D3D_TNL_CPU_VERTEX *v,
                                      v9x_u32 plane)
{
    if (plane == 0ul) {
        return v->clip[2];
    }
    if (plane == 1ul) {
        return v->clip[3] - v->clip[2];
    }
    if (plane == 2ul) {
        return v->clip[3] - 1.0e-6f;
    }
    plane -= 3ul;
    return v->clip[0] * cpu->plane[plane][0] + v->clip[1] * cpu->plane[plane][1] +
           v->clip[2] * cpu->plane[plane][2] + v->clip[3] * cpu->plane[plane][3];
}

v9x_u32 v9x_d3d_tnl_cpu_clip(const V9X_D3D_TNL_CPU *cpu,
                             const V9X_D3D_TNL_CPU_VERTEX *a,
                             const V9X_D3D_TNL_CPU_VERTEX *b,
                             const V9X_D3D_TNL_CPU_VERTEX *c,
                             V9X_D3D_TNL_CPU_VERTEX *out)
{
    /* Static, as the HAL's staging is: no callback re-enters. */
    static V9X_D3D_TNL_CPU_VERTEX work[2][V9X_D3D_TNL_CPU_CLIP_MAX];
    v9x_u32 count = 3ul;
    v9x_u32 plane;
    v9x_u32 from = 0ul;
    v9x_u32 i;

    /* Nearly always inside every plane: copied as it is. */
    if (cpu->planes == 0ul &&
        v9x_d3d_tnl_cpu_distance(cpu, a, 0ul) >= 0.0f &&
        v9x_d3d_tnl_cpu_distance(cpu, b, 0ul) >= 0.0f &&
        v9x_d3d_tnl_cpu_distance(cpu, c, 0ul) >= 0.0f &&
        v9x_d3d_tnl_cpu_distance(cpu, a, 1ul) >= 0.0f &&
        v9x_d3d_tnl_cpu_distance(cpu, b, 1ul) >= 0.0f &&
        v9x_d3d_tnl_cpu_distance(cpu, c, 1ul) >= 0.0f &&
        v9x_d3d_tnl_cpu_distance(cpu, a, 2ul) > 0.0f &&
        v9x_d3d_tnl_cpu_distance(cpu, b, 2ul) > 0.0f &&
        v9x_d3d_tnl_cpu_distance(cpu, c, 2ul) > 0.0f) {
        out[0] = *a;
        out[1] = *b;
        out[2] = *c;
        return 3ul;
    }
    work[0][0] = *a;
    work[0][1] = *b;
    work[0][2] = *c;
    for (plane = 0ul; plane < 3ul + cpu->planes && count != 0ul;
         ++plane) {
        const V9X_D3D_TNL_CPU_VERTEX *in = work[from];
        V9X_D3D_TNL_CPU_VERTEX *next = work[from ^ 1ul];
        v9x_u32 kept = 0ul;

        for (i = 0ul; i < count; ++i) {
            const V9X_D3D_TNL_CPU_VERTEX *p = &in[i];
            const V9X_D3D_TNL_CPU_VERTEX *q = &in[(i + 1ul) % count];
            float dp = v9x_d3d_tnl_cpu_distance(cpu, p, plane);
            float dq = v9x_d3d_tnl_cpu_distance(cpu, q, plane);

            if (dp >= 0.0f && kept < V9X_D3D_TNL_CPU_CLIP_MAX) {
                next[kept++] = *p;
            }
            if (((dp >= 0.0f) != (dq >= 0.0f)) &&
                kept < V9X_D3D_TNL_CPU_CLIP_MAX) {
                v9x_d3d_tnl_cpu_lerp(cpu, p, q, dp / (dp - dq), &next[kept++]);
            }
        }
        count = kept < 3ul ? 0ul : kept;
        from ^= 1ul;
    }
    for (i = 0ul; i < count; ++i) {
        out[i] = work[from][i];
    }
    return count;
}

int v9x_d3d_tnl_cpu_clip_line(const V9X_D3D_TNL_CPU *cpu,
                              const V9X_D3D_TNL_CPU_VERTEX *a,
                              const V9X_D3D_TNL_CPU_VERTEX *b,
                              V9X_D3D_TNL_CPU_VERTEX *out)
{
    v9x_u32 plane;

    out[0] = *a;
    out[1] = *b;
    for (plane = 0ul; plane < 3ul + cpu->planes; ++plane) {
        float da = v9x_d3d_tnl_cpu_distance(cpu, &out[0], plane);
        float db = v9x_d3d_tnl_cpu_distance(cpu, &out[1], plane);
        V9X_D3D_TNL_CPU_VERTEX cut;

        if (da < 0.0f && db < 0.0f) {
            return 0;
        }
        if (da < 0.0f) {
            v9x_d3d_tnl_cpu_lerp(cpu, &out[0], &out[1], da / (da - db),
                                 &cut);
            out[0] = cut;
        } else if (db < 0.0f) {
            v9x_d3d_tnl_cpu_lerp(cpu, &out[0], &out[1], da / (da - db),
                                 &cut);
            out[1] = cut;
        }
    }
    return 1;
}

int v9x_d3d_tnl_cpu_point_in(const V9X_D3D_TNL_CPU *cpu,
                             const V9X_D3D_TNL_CPU_VERTEX *v)
{
    v9x_u32 i;

    for (i = 0ul; i < cpu->planes; ++i) {
        if (v9x_d3d_tnl_cpu_distance(cpu, v, 3ul + i) < 0.0f) {
            return 0;
        }
    }
    return v9x_d3d_tnl_cpu_distance(cpu, v, 0ul) >= 0.0f &&
           v9x_d3d_tnl_cpu_distance(cpu, v, 1ul) >= 0.0f &&
           v9x_d3d_tnl_cpu_distance(cpu, v, 2ul) > 0.0f;
}

void v9x_d3d_tnl_cpu_emit(const V9X_D3D_TNL_CPU *cpu,
                          const V9X_D3D_TNL_CPU_VERTEX *vertex,
                          v9x_u8 *out)
{
    float rhw = 1.0f / vertex->clip[3];
    v9x_u32 s;
    v9x_u32 k;

    /* Aligned, as the HAL's staging is: whole words. */
    if (((v9x_u32)out & 3ul) == 0ul) {
        float *f = (float *)out;
        v9x_u32 *w = (v9x_u32 *)out;
        const float *set = &vertex->set[0][0];

        f[0] = cpu->view_x + cpu->half_width * (1.0f + vertex->clip[0] * rhw);
        f[1] = cpu->view_y + cpu->half_height *
                                 (1.0f - vertex->clip[1] * rhw);
        f[2] = cpu->z_min + cpu->z_range * vertex->clip[2] * rhw;
        f[3] = rhw;
        f[4] = vertex->psize;
        w[5] = v9x_d3d_tnl_cpu_pack(vertex->color[0]);
        w[6] = v9x_d3d_tnl_cpu_pack(vertex->color[1]);
        for (k = 0ul; k < cpu->sets * 4ul; ++k) {
            f[7ul + k] = set[k];
        }
        return;
    }

    v9x_d3d_tnl_cpu_put_float(out, cpu->view_x + cpu->half_width *
                                   (1.0f + vertex->clip[0] * rhw));
    v9x_d3d_tnl_cpu_put_float(out + 4, cpu->view_y + cpu->half_height *
                                       (1.0f - vertex->clip[1] * rhw));
    v9x_d3d_tnl_cpu_put_float(out + 8, cpu->z_min + cpu->z_range *
                                       vertex->clip[2] * rhw);
    v9x_d3d_tnl_cpu_put_float(out + 12, rhw);
    v9x_d3d_tnl_cpu_put_float(out + 16, vertex->psize);
    v9x_d3d_tnl_cpu_put(out + 20, v9x_d3d_tnl_cpu_pack(vertex->color[0]));
    v9x_d3d_tnl_cpu_put(out + 24, v9x_d3d_tnl_cpu_pack(vertex->color[1]));
    for (s = 0ul; s < cpu->sets; ++s) {
        for (k = 0ul; k < 4ul; ++k) {
            v9x_d3d_tnl_cpu_put_float(out + 28ul + s * 16ul + k * 4ul,
                                      vertex->set[s][k]);
        }
    }
}
