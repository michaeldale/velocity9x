/*
 * The GCN fetch vertex shader (vi_vsfetch.h): step 3 of
 * docs\plans\ati-gcn-hardware-vertex-processing.md. Pure: words only,
 * run in the host's GCN model against the CPU's wide vertex
 * (tests\host\test_vi_vsfetch.c).
 *
 * The program, for each quad q fetched: s_load_dwordx4 its V# from the
 * table into s[4 + 4q], then after one wait a buffer_load_format_xyzw
 * into v[1 + 4q] indexed by v0. Quads not fetched are given the CPU's
 * defaults with v_mov. The fog quad is then made (fog, 0, 0, 0) as the
 * CPU makes it, and the wide9 VS's own export order follows
 * (si_shader.c's si_shader_wide): quads 1-11 to PARAM0-10, quad 0 to POS0
 * with done.
 *
 * buffer_load_format_xyzw is MUBUF op 3 on GCN 1, 3 and 5 alike (LLVM
 * BUFInstructions.td: BUFFER_LOAD_FORMAT_XYZW 0x03 in every real), and
 * the fields here sit where si_shader.c's buffer_load_dwordx4 has them,
 * which GFX8 encodes as GFX9 does (si_shader.c's header; vi_cp.c uploads
 * the _gfx9 MUBUF programs to the Carrizo unchanged). Not yet run on a
 * card.
 */
#include "velocity9x/vi_vsfetch.h"
#include "velocity9x/vi_shader.h"

#define VSF_MUBUF_PREFIX       0xe0000000ul
#define VSF_MUBUF_OP_SHIFT     18u
#define VSF_LOAD_FORMAT_XYZW   0x03ul
#define VSF_MUBUF_IDXEN        0x00002000ul
#define VSF_MUBUF_OFFSET_MAX   0x00000ffful
#define VSF_SOFFSET_ZERO       0x80000000ul
#define VSF_VDATA_SHIFT        8u
#define VSF_SRSRC_SHIFT        16u

/* The inline constant 0 (and 0.0f: the same bits). */
#define VSF_ZERO               0x80ul
/* The inline constant 1.0f. */
#define VSF_ONE                0xf2ul

/* Table base in s0:s1; V#s from s4; quad q in v[1 + 4q]; v0 the index. */
#define VSF_TABLE_SGPR         0ul
#define VSF_FIRST_RESOURCE     4ul
#define VSF_FIRST_VGPR         1ul
#define VSF_INDEX_VGPR         0ul
#define VSF_ENTRY_BYTES        16ul

static v9x_u32 vsf_quad_vgpr(v9x_u32 quad)
{
    return VSF_FIRST_VGPR + 4ul * quad;
}

static v9x_u32 vsf_load(v9x_u32 quad, v9x_u32 offset, v9x_u32 *out)
{
    out[0] = VSF_MUBUF_PREFIX | (VSF_LOAD_FORMAT_XYZW << VSF_MUBUF_OP_SHIFT) |
             VSF_MUBUF_IDXEN | (offset & VSF_MUBUF_OFFSET_MAX);
    out[1] = VSF_SOFFSET_ZERO |
             (((VSF_FIRST_RESOURCE + 4ul * quad) / 4ul) << VSF_SRSRC_SHIFT) |
             (vsf_quad_vgpr(quad) << VSF_VDATA_SHIFT) | VSF_INDEX_VGPR;
    return 2ul;
}

/* Four v_movs of a quad's default: (one, one, one, one) or (0, 0, 0, 1). */
static v9x_u32 vsf_default(v9x_u32 quad, int white, v9x_u32 *out)
{
    v9x_u32 v = vsf_quad_vgpr(quad);
    v9x_u32 xyz = white ? V9X_VI_FLOAT_1 : VSF_ZERO;

    out[0] = v9x_vi_vop1(V9X_VI_VOP1_MOV_B32, v, xyz);
    out[1] = v9x_vi_vop1(V9X_VI_VOP1_MOV_B32, v + 1ul, xyz);
    out[2] = v9x_vi_vop1(V9X_VI_VOP1_MOV_B32, v + 2ul, xyz);
    out[3] = v9x_vi_vop1(V9X_VI_VOP1_MOV_B32, v + 3ul, V9X_VI_FLOAT_1);
    return 4ul;
}

v9x_u32 v9x_vi_shader_vsfetch(const struct v9x_vi_vsfetch *fetch,
                              v9x_u32 *out)
{
    v9x_u32 at = 0ul;
    v9x_u32 quad;
    v9x_u32 fog;
    v9x_u32 from;
    v9x_u32 v;

    if (fetch == 0 || out == 0 || (fetch->loaded & 1ul) == 0ul) {
        return 0ul;
    }
    for (quad = 0ul; quad < V9X_VI_VSFETCH_QUADS; ++quad) {
        if ((fetch->loaded & (1ul << quad)) != 0ul &&
            fetch->offset[quad] > VSF_MUBUF_OFFSET_MAX) {
            return 0ul;
        }
    }

    /* The V#s, then one wait for all of them. */
    for (quad = 0ul; quad < V9X_VI_VSFETCH_QUADS; ++quad) {
        if ((fetch->loaded & (1ul << quad)) == 0ul) {
            continue;
        }
        if (v9x_vi_s_load(4ul, VSF_FIRST_RESOURCE + 4ul * quad,
                          VSF_TABLE_SGPR, VSF_ENTRY_BYTES * quad,
                          out + at) == 0ul) {
            return 0ul;
        }
        at += 2ul;
    }
    out[at++] = v9x_vi_s_waitcnt(V9X_VI_WAITCNT_ALL);

    /* The loads, and the defaults while they run. */
    for (quad = 0ul; quad < V9X_VI_VSFETCH_QUADS; ++quad) {
        if ((fetch->loaded & (1ul << quad)) != 0ul) {
            at += vsf_load(quad, fetch->offset[quad], out + at);
        }
    }
    for (quad = 1ul; quad < V9X_VI_VSFETCH_QUADS; ++quad) {
        if ((fetch->loaded & (1ul << quad)) == 0ul &&
            quad != V9X_VI_VSFETCH_FOG) {
            at += vsf_default(quad, quad == V9X_VI_VSFETCH_DIFFUSE,
                              out + at);
        }
    }
    out[at++] = v9x_vi_s_waitcnt(V9X_VI_WAITCNT_ALL);

    /* Fog: (fog, 0, 0, 0). A FOG element's FLOAT1 loads as (f, 0, 0, 1);
     * without one the CPU takes the specular's alpha, its default 1.
     * Held to 0..1 as the CPU's conversion holds it: the runtime's
     * software vertex processing passes on what the program wrote
     * (d3d_ps9.c), and the pixel shader's blend does not clamp it. */
    fog = vsf_quad_vgpr(V9X_VI_VSFETCH_FOG);
    from = (fetch->loaded & (1ul << V9X_VI_VSFETCH_FOG)) != 0ul
               ? fog : vsf_quad_vgpr(V9X_VI_VSFETCH_SPECULAR) + 3ul;
    at += v9x_vi_vop3(V9X_VI_VOP3_FROM_VOP2(V9X_VI_VOP2_MUL_F32), fog,
                      V9X_VI_VGPR(from), VSF_ONE, VSF_ZERO, V9X_VI_CLAMP,
                      out + at);
    out[at++] = v9x_vi_vop1(V9X_VI_VOP1_MOV_B32, fog + 1ul, VSF_ZERO);
    out[at++] = v9x_vi_vop1(V9X_VI_VOP1_MOV_B32, fog + 2ul, VSF_ZERO);
    out[at++] = v9x_vi_vop1(V9X_VI_VOP1_MOV_B32, fog + 3ul, VSF_ZERO);

    /* The position in clip space: W = 1 / rhw, then x, y and z times W.
     * The PA clips z against [0, W] (Direct3D's) when the draw asks, and
     * divides by W again (vi_3d.h's clip_space), so the CPU no longer
     * checks every vertex's depth, nor draws those that leave [0, 1]
     * itself (docs\decisions\2026-12-21-gcn-3dmark03-where-the-frame-
     * goes.md). */
    v = vsf_quad_vgpr(0ul);
    out[at++] = v9x_vi_vop1(V9X_VI_VOP1_RCP_F32, v + 3ul,
                            V9X_VI_VGPR(v + 3ul));
    out[at++] = v9x_vi_vop2(V9X_VI_VOP2_MUL_F32, v, V9X_VI_VGPR(v + 3ul), v);
    out[at++] = v9x_vi_vop2(V9X_VI_VOP2_MUL_F32, v + 1ul,
                            V9X_VI_VGPR(v + 3ul), v + 1ul);
    out[at++] = v9x_vi_vop2(V9X_VI_VOP2_MUL_F32, v + 2ul,
                            V9X_VI_VGPR(v + 3ul), v + 2ul);

    /* The wide9 VS's exports. */
    for (quad = 1ul; quad < V9X_VI_VSFETCH_QUADS; ++quad) {
        v = vsf_quad_vgpr(quad);
        at += v9x_vi_exp(V9X_VI_EXP_PARAM0 + quad - 1ul, 0, 0, v, v + 1ul,
                         v + 2ul, v + 3ul, out + at);
    }
    v = vsf_quad_vgpr(0ul);
    at += v9x_vi_exp(V9X_VI_EXP_POS0, 1, 0, v, v + 1ul, v + 2ul, v + 3ul,
                     out + at);
    out[at++] = V9X_VI_S_ENDPGM;
    return at;
}
