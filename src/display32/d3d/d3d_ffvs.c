/*
 * Fixed function as a vs_1_1 program: see d3d_ffvs.h. Each piece is the
 * T&L reference's equation (r3d_tnl_ref.c) in vertex shader instructions:
 *   clip      m4x4 of the position by the block's MVP rows.
 *   colours   the vertex's, or the block's default, clamped (_sat).
 *   textures  passed, or made from the eye position, normal or reflection
 *             (D3DTSS_TCI_*), then m4x4 by the set's matrix where the key
 *             says.
 *   fog       over the eye position (m4x4 by the model-view rows): |z|
 *             as max(z, -z) (vs_1_1 has no |x|), or the range as
 *             1 / rsq(x . x), which is 0 for a zero vector where x times
 *             rsq would be 0 x infinity; linear (end - d) / (end - start),
 *             exp and exp2 as 2^(-(density d)^n log2 e); clamped.
 */
#include "d3d_ffvs.h"

/* The inputs' registers and their dcl usages (D3DDECLUSAGE). */
#define FFVS_V_POSITION   0u
#define FFVS_V_NORMAL     1u
#define FFVS_V_COLOR0     2u
#define FFVS_V_TEXTURE0   4u
#define FFVS_USAGE_POSITION 0u
#define FFVS_USAGE_NORMAL   3u
#define FFVS_USAGE_PSIZE    4u
#define FFVS_USAGE_TEXCOORD 5u
#define FFVS_USAGE_COLOR    10u

/* The RASTOUT registers. */
#define FFVS_POS 0u
#define FFVS_FOG 1u
#define FFVS_PTS 2u

/* Temporaries: r0 the eye position, r1 fog's work. */
#define FFVS_R_EYE 0u
#define FFVS_R_FOG 1u

/* The program's own constants: c90 (log2 e, FLT_MAX, 0, 1) and c91
 * (1e-20, 0, 0, 0), the floor a light's attenuation denominator is
 * raised to before its reciprocal (a denominator at or below zero gives
 * no light, by its mask, rather than an infinity). */
#define FFVS_C_LOG2E      V9X_D3D_FFVS_DEF_FIRST
#define FFVS_C_SMALL      (V9X_D3D_FFVS_DEF_FIRST + 1u)
#define FFVS_LOG2E_BITS   0x3fb8aa3bul     /* 1.442695f */
#define FFVS_FLT_MAX_BITS 0x7f7ffffful
#define FFVS_ONE_BITS     0x3f800000ul
#define FFVS_SMALL_BITS   0x1e3ce508ul     /* 1e-20f */

/* More temporaries, for lighting: the normal, the diffuse sum, the
 * specular sum, L, two work registers (the second's x the light's
 * factor), the view vector, H, lit's register and a colour product. */
#define FFVS_R_NORMAL   2u
#define FFVS_R_SUM      3u
#define FFVS_R_SPEC     4u
#define FFVS_R_L        5u
#define FFVS_R_WORK     6u
#define FFVS_R_FACTOR   7u
#define FFVS_R_VIEW     8u
#define FFVS_R_HALF     9u
#define FFVS_R_LIT      10u
#define FFVS_R_PRODUCT  11u
#define FFVS_C          V9X_SM_FILE_CONST
#define FFVS_R          V9X_SM_FILE_TEMP
#define FFVS_XYZ        0x7u
/* Swizzles for c90's channels: FLT_MAX y, zero z, one w. */
#define FFVS_MAX_SWZ    FFVS_YYYY
#define FFVS_ZERO_SWZ   FFVS_ZZZZ
#define FFVS_ONE_SWZ    FFVS_WWWW

#define FFVS_XYZW 0xe4u
#define FFVS_XXXX 0x00u
#define FFVS_YYYY 0x55u
#define FFVS_ZZZZ 0xaau
#define FFVS_WWWW 0xffu

typedef struct ffvs_gen {
    V9X_SM_PROGRAM *program;
    v9x_u32 full;
} FFVS_GEN;

static V9X_SM_INST *ffvs_inst(FFVS_GEN *g, v9x_u32 op, v9x_u32 sources)
{
    V9X_SM_INST *inst;
    v9x_u32 i;

    if (g->program->count >= g->program->room) {
        g->full = 1u;
        return 0;
    }
    inst = &g->program->inst[g->program->count++];
    for (i = 0u; i < sizeof(*inst); ++i) {
        ((v9x_u8 *)inst)[i] = 0u;
    }
    inst->op = (v9x_u16)op;
    inst->sources = (v9x_u8)sources;
    inst->flags = V9X_SM_INST_HAS_DST;
    return inst;
}

static void ffvs_dst(V9X_SM_INST *inst, v9x_u32 file, v9x_u32 index,
                     v9x_u32 mask, int sat)
{
    inst->dst.file = (v9x_u8)file;
    inst->dst.index = (v9x_u16)index;
    inst->dst.mask = (v9x_u8)mask;
    inst->dst.mod = sat ? V9X_SM_DST_SAT : 0u;
}

static void ffvs_src(V9X_SM_INST *inst, v9x_u32 s, v9x_u32 file,
                     v9x_u32 index, v9x_u32 swizzle, int negate)
{
    inst->src[s].file = (v9x_u8)file;
    inst->src[s].index = (v9x_u16)index;
    inst->src[s].swizzle = (v9x_u8)swizzle;
    inst->src[s].mod = negate ? V9X_SM_SRC_NEG : V9X_SM_SRC_NONE;
}

static void ffvs_dcl(FFVS_GEN *g, v9x_u32 reg, v9x_u32 usage, v9x_u32 index)
{
    V9X_SM_INST *inst = ffvs_inst(g, V9X_SM_OP_DCL, 0u);

    if (inst == 0) {
        return;
    }
    ffvs_dst(inst, V9X_SM_FILE_INPUT, reg, 0xfu, 0);
    inst->imm[0] = usage;
    inst->imm[1] = index;
}

/* op dst, a [, b]: one or two sources. */
static void ffvs_op(FFVS_GEN *g, v9x_u32 op, v9x_u32 dfile, v9x_u32 dindex,
                    v9x_u32 mask, int sat, v9x_u32 afile, v9x_u32 aindex,
                    v9x_u32 aswz, int aneg, v9x_u32 bfile, v9x_u32 bindex,
                    v9x_u32 bswz, int bneg, v9x_u32 sources)
{
    V9X_SM_INST *inst = ffvs_inst(g, op, sources);

    if (inst == 0) {
        return;
    }
    ffvs_dst(inst, dfile, dindex, mask, sat);
    ffvs_src(inst, 0u, afile, aindex, aswz, aneg);
    if (sources > 1u) {
        ffvs_src(inst, 1u, bfile, bindex, bswz, bneg);
    }
}

/* mad dst, a, b, c. */
static void ffvs_mad(FFVS_GEN *g, v9x_u32 dfile, v9x_u32 dindex,
                     v9x_u32 mask, v9x_u32 afile, v9x_u32 aindex,
                     v9x_u32 aswz, v9x_u32 bfile, v9x_u32 bindex,
                     v9x_u32 bswz, v9x_u32 cfile, v9x_u32 cindex,
                     v9x_u32 cswz)
{
    V9X_SM_INST *inst = ffvs_inst(g, V9X_SM_OP_MAD, 3u);

    if (inst == 0) {
        return;
    }
    ffvs_dst(inst, dfile, dindex, mask, 0);
    ffvs_src(inst, 0u, afile, aindex, aswz, 0);
    ffvs_src(inst, 1u, bfile, bindex, bswz, 0);
    ffvs_src(inst, 2u, cfile, cindex, cswz, 0);
}

/* Shorthands over temporaries and constants. */
static void ffvs_rr(FFVS_GEN *g, v9x_u32 op, v9x_u32 d, v9x_u32 mask,
                    v9x_u32 af, v9x_u32 a, v9x_u32 as, int an, v9x_u32 bf,
                    v9x_u32 b, v9x_u32 bs, int bn)
{
    ffvs_op(g, op, FFVS_R, d, mask, 0, af, a, as, an, bf, b, bs, bn, 2u);
}

static void ffvs_r1(FFVS_GEN *g, v9x_u32 op, v9x_u32 d, v9x_u32 mask,
                    v9x_u32 af, v9x_u32 a, v9x_u32 as, int an)
{
    ffvs_op(g, op, FFVS_R, d, mask, 0, af, a, as, an, 0u, 0u, 0u, 0, 1u);
}

/* v (xyz) to unit length, a zero vector staying zero: times
 * min(rsq(v . v), FLT_MAX), so 0 meets FLT_MAX, not infinity. */
static void ffvs_normalize(FFVS_GEN *g, v9x_u32 v, v9x_u32 work_ch_mask,
                           v9x_u32 work_swz)
{
    ffvs_rr(g, V9X_SM_OP_DP3, FFVS_R_WORK, work_ch_mask, FFVS_R, v,
            FFVS_XYZW, 0, FFVS_R, v, FFVS_XYZW, 0);
    ffvs_r1(g, V9X_SM_OP_RSQ, FFVS_R_WORK, work_ch_mask, FFVS_R,
            FFVS_R_WORK, work_swz, 0);
    ffvs_rr(g, V9X_SM_OP_MIN, FFVS_R_WORK, work_ch_mask, FFVS_R,
            FFVS_R_WORK, work_swz, 0, FFVS_C, FFVS_C_LOG2E, FFVS_MAX_SWZ, 0);
    ffvs_rr(g, V9X_SM_OP_MUL, v, FFVS_XYZ, FFVS_R, v, FFVS_XYZW, 0, FFVS_R,
            FFVS_R_WORK, work_swz, 0);
}

/* Where a material term reads (v9x_tnl_term): the front material's
 * vec4, a vertex colour, or that colour's default when absent. */
static void ffvs_term(const V9X_R3D_TNL_KEY *key, v9x_u32 term,
                      v9x_u32 *file, v9x_u32 *index)
{
    static const v9x_u32 field[4] = {
        V9X_R3D_TNL_MF_DIFFUSE, V9X_R3D_TNL_MF_SPECULAR,
        V9X_R3D_TNL_MF_AMBIENT, V9X_R3D_TNL_MF_EMISSIVE
    };
    v9x_u32 source = V9X_R3D_TNL_SOURCE(key->material_sources, term);

    if (source == V9X_R3D_TNL_SOURCE_COLOR0 ||
        source == V9X_R3D_TNL_SOURCE_COLOR1) {
        v9x_u32 c = source == V9X_R3D_TNL_SOURCE_COLOR0 ? 0u : 1u;

        if ((key->inputs & (V9X_R3D_TNL_IN_COLOR0 << c)) != 0ul) {
            *file = V9X_SM_FILE_INPUT;
            *index = FFVS_V_COLOR0 + c;
        } else {
            *file = FFVS_C;
            *index = V9X_R3D_TNL_VEC4_DEFAULT(c);
        }
        return;
    }
    *file = FFVS_C;
    *index = V9X_R3D_TNL_VEC4_MATERIAL(0u) + field[term];
}

/* The eye normal into its register: the normal rows against v1, or zero. */
static void ffvs_normal(FFVS_GEN *g, const V9X_R3D_TNL_KEY *key)
{
    if ((key->inputs & V9X_R3D_TNL_IN_NORMAL) != 0ul) {
        ffvs_op(g, V9X_SM_OP_M3X3, FFVS_R, FFVS_R_NORMAL, FFVS_XYZ, 0,
                V9X_SM_FILE_INPUT, FFVS_V_NORMAL, FFVS_XYZW, 0, FFVS_C,
                V9X_R3D_TNL_VEC4_NORMAL, FFVS_XYZW, 0, 2u);
        if ((key->flags & V9X_R3D_TNL_NORMALIZE) != 0ul) {
            ffvs_normalize(g, FFVS_R_NORMAL, 0x1u, FFVS_XXXX);
        }
    } else {
        ffvs_r1(g, V9X_SM_OP_MOV, FFVS_R_NORMAL, FFVS_XYZ, FFVS_C,
                FFVS_C_LOG2E, FFVS_ZERO_SWZ, 0);
    }
}

/* The view vector: toward the eye from the vertex, or the constant. */
static void ffvs_view(FFVS_GEN *g, const V9X_R3D_TNL_KEY *key)
{
    if ((key->flags & V9X_R3D_TNL_LOCAL_VIEWER) != 0ul) {
        ffvs_r1(g, V9X_SM_OP_MOV, FFVS_R_VIEW, FFVS_XYZ, FFVS_R, FFVS_R_EYE,
                FFVS_XYZW, 1);
        ffvs_normalize(g, FFVS_R_VIEW, 0x1u, FFVS_XXXX);
    } else {
        ffvs_r1(g, V9X_SM_OP_MOV, FFVS_R_VIEW, FFVS_XYZ, FFVS_C,
                V9X_R3D_TNL_VEC4_VIEWER, FFVS_XYZW, 0);
    }
}

/* The units with a set: a wide key's four, whatever its count. */
static v9x_u32 ffvs_units(const V9X_R3D_TNL_KEY *key)
{
    return (key->flags & V9X_R3D_TNL_WIDE) != 0ul ? V9X_D3D_FFVS_SETS_MOST
                                                  : key->texture_count;
}

/* Nonzero when a set is generated in the given way (V9X_R3D_TNL_GEN_*). */
static int ffvs_generates(const V9X_R3D_TNL_KEY *key, v9x_u32 way)
{
    v9x_u32 unit;

    for (unit = 0u; unit < ffvs_units(key); ++unit) {
        if (V9X_R3D_TNL_GEN(key->texture_gen, unit) == way) {
            return 1;
        }
    }
    return 0;
}

/* A generated set into FFVS_R_PRODUCT, w 1. The eye position, normal and
 * view vector are in their registers, lighting leaving them there. */
static void ffvs_generate(FFVS_GEN *g, v9x_u32 way)
{
    if (way == V9X_R3D_TNL_GEN_REFLECTION) {
        /* 2 (e . n) n - e */
        ffvs_rr(g, V9X_SM_OP_DP3, FFVS_R_WORK, 0x1u, FFVS_R, FFVS_R_VIEW,
                FFVS_XYZW, 0, FFVS_R, FFVS_R_NORMAL, FFVS_XYZW, 0);
        ffvs_rr(g, V9X_SM_OP_ADD, FFVS_R_WORK, 0x1u, FFVS_R, FFVS_R_WORK,
                FFVS_XXXX, 0, FFVS_R, FFVS_R_WORK, FFVS_XXXX, 0);
        ffvs_rr(g, V9X_SM_OP_MUL, FFVS_R_PRODUCT, FFVS_XYZ, FFVS_R,
                FFVS_R_NORMAL, FFVS_XYZW, 0, FFVS_R, FFVS_R_WORK, FFVS_XXXX,
                0);
        ffvs_rr(g, V9X_SM_OP_ADD, FFVS_R_PRODUCT, FFVS_XYZ, FFVS_R,
                FFVS_R_PRODUCT, FFVS_XYZW, 0, FFVS_R, FFVS_R_VIEW, FFVS_XYZW,
                1);
    } else {
        ffvs_r1(g, V9X_SM_OP_MOV, FFVS_R_PRODUCT, FFVS_XYZ, FFVS_R,
                way == V9X_R3D_TNL_GEN_NORMAL ? FFVS_R_NORMAL : FFVS_R_EYE,
                FFVS_XYZW, 0);
    }
    ffvs_r1(g, V9X_SM_OP_MOV, FFVS_R_PRODUCT, 0x8u, FFVS_C, FFVS_C_LOG2E,
            FFVS_ONE_SWZ, 0);
}

/* Unit's own set, of one or two components, into FFVS_R_PRODUCT with a 1
 * after its last and zeros after that. The fetch puts the 1 in w. */
static void ffvs_extend(FFVS_GEN *g, v9x_u32 unit, v9x_u32 floats)
{
    ffvs_r1(g, V9X_SM_OP_MOV, FFVS_R_PRODUCT, (1u << floats) - 1u,
            V9X_SM_FILE_INPUT, FFVS_V_TEXTURE0 + unit, FFVS_XYZW, 0);
    ffvs_r1(g, V9X_SM_OP_MOV, FFVS_R_PRODUCT, 1u << floats, FFVS_C,
            FFVS_C_LOG2E, FFVS_ONE_SWZ, 0);
    ffvs_r1(g, V9X_SM_OP_MOV, FFVS_R_PRODUCT,
            0xfu & ~((2u << floats) - 1u), FFVS_C, FFVS_C_LOG2E,
            FFVS_ZERO_SWZ, 0);
}

/*
 * Direct3D's lighting (v9x_tnl_light_face, MODEL_D3D7), branch-free: a
 * light out of range, with a denominator at or below zero, outside its
 * cone, facing away or with N.H at or below zero contributes zero through
 * a 0/1 mask (sge, slt) or lit's zero, as the reference's continue does.
 * r0 holds the eye position, and the normal's and view vector's registers
 * theirs. oD0 the clamped sum with the diffuse source's alpha, oD1 the
 * clamped specular with alpha 0.
 */
static void ffvs_light(FFVS_GEN *g, const V9X_R3D_TNL_KEY *key)
{
    v9x_u32 dfile;
    v9x_u32 dindex;
    v9x_u32 sfile;
    v9x_u32 sindex;
    v9x_u32 afile;
    v9x_u32 aindex;
    v9x_u32 efile;
    v9x_u32 eindex;
    v9x_u32 i;

    ffvs_term(key, V9X_R3D_TNL_TERM_DIFFUSE, &dfile, &dindex);
    ffvs_term(key, V9X_R3D_TNL_TERM_SPECULAR, &sfile, &sindex);
    ffvs_term(key, V9X_R3D_TNL_TERM_AMBIENT, &afile, &aindex);
    ffvs_term(key, V9X_R3D_TNL_TERM_EMISSIVE, &efile, &eindex);

    /* sum = emissive + ambient x scene ambient; specular 0. */
    ffvs_mad(g, FFVS_R, FFVS_R_SUM, FFVS_XYZ, afile, aindex, FFVS_XYZW,
             FFVS_C, V9X_R3D_TNL_VEC4_SCENE_AMBIENT, FFVS_XYZW, efile,
             eindex, FFVS_XYZW);
    ffvs_r1(g, V9X_SM_OP_MOV, FFVS_R_SPEC, FFVS_XYZ, FFVS_C, FFVS_C_LOG2E,
            FFVS_ZERO_SWZ, 0);

    for (i = 0u; i < key->light_count; ++i) {
        v9x_u32 base = V9X_R3D_TNL_VEC4_LIGHT(i);
        v9x_u32 type = V9X_R3D_TNL_LIGHT_TYPE(key->light_types, i);
        v9x_u32 att = base + V9X_R3D_TNL_LF_ATTENUATION;
        v9x_u32 spot = base + V9X_R3D_TNL_LF_SPOT;

        if (type == V9X_R3D_TNL_LIGHT_DIRECTIONAL) {
            ffvs_r1(g, V9X_SM_OP_MOV, FFVS_R_L, FFVS_XYZ, FFVS_C,
                    base + V9X_R3D_TNL_LF_POSITION, FFVS_XYZW, 0);
            ffvs_r1(g, V9X_SM_OP_MOV, FFVS_R_FACTOR, 0x1u, FFVS_C,
                    FFVS_C_LOG2E, FFVS_ONE_SWZ, 0);
        } else {
            /* L = position - eye; d = 1 / rsq; L to unit length. */
            ffvs_rr(g, V9X_SM_OP_ADD, FFVS_R_L, FFVS_XYZ, FFVS_C,
                    base + V9X_R3D_TNL_LF_POSITION, FFVS_XYZW, 0, FFVS_R,
                    FFVS_R_EYE, FFVS_XYZW, 1);
            ffvs_rr(g, V9X_SM_OP_DP3, FFVS_R_WORK, 0x1u, FFVS_R, FFVS_R_L,
                    FFVS_XYZW, 0, FFVS_R, FFVS_R_L, FFVS_XYZW, 0);
            ffvs_r1(g, V9X_SM_OP_RSQ, FFVS_R_WORK, 0x2u, FFVS_R,
                    FFVS_R_WORK, FFVS_XXXX, 0);
            ffvs_rr(g, V9X_SM_OP_MIN, FFVS_R_WORK, 0x2u, FFVS_R,
                    FFVS_R_WORK, FFVS_YYYY, 0, FFVS_C, FFVS_C_LOG2E,
                    FFVS_MAX_SWZ, 0);
            ffvs_rr(g, V9X_SM_OP_MUL, FFVS_R_L, FFVS_XYZ, FFVS_R, FFVS_R_L,
                    FFVS_XYZW, 0, FFVS_R, FFVS_R_WORK, FFVS_YYYY, 0);
            ffvs_r1(g, V9X_SM_OP_RCP, FFVS_R_WORK, 0x4u, FFVS_R,
                    FFVS_R_WORK, FFVS_YYYY, 0);
            /* In range: range >= d. */
            ffvs_rr(g, V9X_SM_OP_SGE, FFVS_R_WORK, 0x8u, FFVS_C, att,
                    FFVS_WWWW, 0, FFVS_R, FFVS_R_WORK, FFVS_ZZZZ, 0);
            /* denom = (a2 d + a1) d + a0; valid = 0 < denom. */
            ffvs_mad(g, FFVS_R, FFVS_R_FACTOR, 0x1u, FFVS_C, att, FFVS_ZZZZ,
                     FFVS_R, FFVS_R_WORK, FFVS_ZZZZ, FFVS_C, att, FFVS_YYYY);
            ffvs_mad(g, FFVS_R, FFVS_R_FACTOR, 0x1u, FFVS_R, FFVS_R_FACTOR,
                     FFVS_XXXX, FFVS_R, FFVS_R_WORK, FFVS_ZZZZ, FFVS_C, att,
                     FFVS_XXXX);
            ffvs_rr(g, V9X_SM_OP_SLT, FFVS_R_FACTOR, 0x2u, FFVS_C,
                    FFVS_C_LOG2E, FFVS_ZERO_SWZ, 0, FFVS_R, FFVS_R_FACTOR,
                    FFVS_XXXX, 0);
            ffvs_rr(g, V9X_SM_OP_MAX, FFVS_R_FACTOR, 0x1u, FFVS_R,
                    FFVS_R_FACTOR, FFVS_XXXX, 0, FFVS_C, FFVS_C_SMALL,
                    FFVS_XXXX, 0);
            ffvs_r1(g, V9X_SM_OP_RCP, FFVS_R_FACTOR, 0x1u, FFVS_R,
                    FFVS_R_FACTOR, FFVS_XXXX, 0);
            ffvs_rr(g, V9X_SM_OP_MUL, FFVS_R_FACTOR, 0x1u, FFVS_R,
                    FFVS_R_FACTOR, FFVS_XXXX, 0, FFVS_R, FFVS_R_FACTOR,
                    FFVS_YYYY, 0);
            ffvs_rr(g, V9X_SM_OP_MUL, FFVS_R_FACTOR, 0x1u, FFVS_R,
                    FFVS_R_FACTOR, FFVS_XXXX, 0, FFVS_R, FFVS_R_WORK,
                    FFVS_WWWW, 0);
            if (type == V9X_R3D_TNL_LIGHT_SPOT) {
                /* rho = -(L . axis); t = (rho - spot.y) spot.w;
                 * p = t^falloff where t > 0 (lit); inside = rho > spot.y;
                 * full = rho > spot.x; spot = p inside + full (1 - it). */
                ffvs_rr(g, V9X_SM_OP_DP3, FFVS_R_WORK, 0x1u, FFVS_R,
                        FFVS_R_L, FFVS_XYZW, 0, FFVS_C,
                        base + V9X_R3D_TNL_LF_DIRECTION, FFVS_XYZW, 0);
                ffvs_rr(g, V9X_SM_OP_ADD, FFVS_R_LIT, 0x2u, FFVS_R,
                        FFVS_R_WORK, FFVS_XXXX, 1, FFVS_C, spot, FFVS_YYYY,
                        1);
                ffvs_rr(g, V9X_SM_OP_MUL, FFVS_R_LIT, 0x2u, FFVS_R,
                        FFVS_R_LIT, FFVS_YYYY, 0, FFVS_C, spot, FFVS_WWWW,
                        0);
                ffvs_r1(g, V9X_SM_OP_MOV, FFVS_R_LIT, 0x1u, FFVS_C,
                        FFVS_C_LOG2E, FFVS_ONE_SWZ, 0);
                ffvs_r1(g, V9X_SM_OP_MOV, FFVS_R_LIT, 0x8u, FFVS_C, spot,
                        FFVS_ZZZZ, 0);
                ffvs_r1(g, V9X_SM_OP_LIT, FFVS_R_LIT, 0xfu, FFVS_R,
                        FFVS_R_LIT, FFVS_XYZW, 0);
                ffvs_rr(g, V9X_SM_OP_SLT, FFVS_R_WORK, 0x2u, FFVS_C, spot,
                        FFVS_YYYY, 0, FFVS_R, FFVS_R_WORK, FFVS_XXXX, 1);
                ffvs_rr(g, V9X_SM_OP_MUL, FFVS_R_LIT, 0x4u, FFVS_R,
                        FFVS_R_LIT, FFVS_ZZZZ, 0, FFVS_R, FFVS_R_WORK,
                        FFVS_YYYY, 0);
                ffvs_rr(g, V9X_SM_OP_SLT, FFVS_R_WORK, 0x4u, FFVS_C, spot,
                        FFVS_XXXX, 0, FFVS_R, FFVS_R_WORK, FFVS_XXXX, 1);
                ffvs_rr(g, V9X_SM_OP_ADD, FFVS_R_WORK, 0x8u, FFVS_C,
                        FFVS_C_LOG2E, FFVS_ONE_SWZ, 0, FFVS_R, FFVS_R_LIT,
                        FFVS_ZZZZ, 1);
                ffvs_mad(g, FFVS_R, FFVS_R_LIT, 0x4u, FFVS_R, FFVS_R_WORK,
                         FFVS_ZZZZ, FFVS_R, FFVS_R_WORK, FFVS_WWWW, FFVS_R,
                         FFVS_R_LIT, FFVS_ZZZZ);
                ffvs_rr(g, V9X_SM_OP_MUL, FFVS_R_FACTOR, 0x1u, FFVS_R,
                        FFVS_R_FACTOR, FFVS_XXXX, 0, FFVS_R, FFVS_R_LIT,
                        FFVS_ZZZZ, 0);
            }
        }

        /* sum += factor x light ambient x ambient source. */
        ffvs_rr(g, V9X_SM_OP_MUL, FFVS_R_PRODUCT, FFVS_XYZ, FFVS_C,
                base + V9X_R3D_TNL_LF_AMBIENT, FFVS_XYZW, 0, afile, aindex,
                FFVS_XYZW, 0);
        ffvs_mad(g, FFVS_R, FFVS_R_SUM, FFVS_XYZ, FFVS_R, FFVS_R_PRODUCT,
                 FFVS_XYZW, FFVS_R, FFVS_R_FACTOR, FFVS_XXXX, FFVS_R,
                 FFVS_R_SUM, FFVS_XYZW);
        /* n.l, kept where above 0: r6.x factor n.l, r6.y the mask. */
        ffvs_rr(g, V9X_SM_OP_DP3, FFVS_R_WORK, 0x1u, FFVS_R, FFVS_R_NORMAL,
                FFVS_XYZW, 0, FFVS_R, FFVS_R_L, FFVS_XYZW, 0);
        ffvs_rr(g, V9X_SM_OP_SLT, FFVS_R_WORK, 0x2u, FFVS_C, FFVS_C_LOG2E,
                FFVS_ZERO_SWZ, 0, FFVS_R, FFVS_R_WORK, FFVS_XXXX, 0);
        ffvs_rr(g, V9X_SM_OP_MUL, FFVS_R_WORK, 0x1u, FFVS_R, FFVS_R_WORK,
                FFVS_XXXX, 0, FFVS_R, FFVS_R_WORK, FFVS_YYYY, 0);
        ffvs_rr(g, V9X_SM_OP_MUL, FFVS_R_WORK, 0x1u, FFVS_R, FFVS_R_WORK,
                FFVS_XXXX, 0, FFVS_R, FFVS_R_FACTOR, FFVS_XXXX, 0);
        ffvs_rr(g, V9X_SM_OP_MUL, FFVS_R_PRODUCT, FFVS_XYZ, FFVS_C,
                base + V9X_R3D_TNL_LF_DIFFUSE, FFVS_XYZW, 0, dfile, dindex,
                FFVS_XYZW, 0);
        ffvs_mad(g, FFVS_R, FFVS_R_SUM, FFVS_XYZ, FFVS_R, FFVS_R_PRODUCT,
                 FFVS_XYZW, FFVS_R, FFVS_R_WORK, FFVS_XXXX, FFVS_R,
                 FFVS_R_SUM, FFVS_XYZW);

        if ((key->flags & V9X_R3D_TNL_SPECULAR) != 0ul) {
            /* H = unit(L + view); (n.h)^power where n.h > 0 (lit), times
             * the factor and the n.l mask. */
            ffvs_rr(g, V9X_SM_OP_ADD, FFVS_R_HALF, FFVS_XYZ, FFVS_R,
                    FFVS_R_L, FFVS_XYZW, 0, FFVS_R, FFVS_R_VIEW, FFVS_XYZW,
                    0);
            ffvs_normalize(g, FFVS_R_HALF, 0x4u, FFVS_ZZZZ);
            ffvs_rr(g, V9X_SM_OP_DP3, FFVS_R_LIT, 0x2u, FFVS_R,
                    FFVS_R_NORMAL, FFVS_XYZW, 0, FFVS_R, FFVS_R_HALF,
                    FFVS_XYZW, 0);
            ffvs_r1(g, V9X_SM_OP_MOV, FFVS_R_LIT, 0x1u, FFVS_C,
                    FFVS_C_LOG2E, FFVS_ONE_SWZ, 0);
            ffvs_r1(g, V9X_SM_OP_MOV, FFVS_R_LIT, 0x8u, FFVS_C,
                    V9X_R3D_TNL_VEC4_MATERIAL(0u) + V9X_R3D_TNL_MF_POWER,
                    FFVS_XXXX, 0);
            ffvs_r1(g, V9X_SM_OP_LIT, FFVS_R_LIT, 0xfu, FFVS_R, FFVS_R_LIT,
                    FFVS_XYZW, 0);
            ffvs_rr(g, V9X_SM_OP_MUL, FFVS_R_LIT, 0x4u, FFVS_R, FFVS_R_LIT,
                    FFVS_ZZZZ, 0, FFVS_R, FFVS_R_FACTOR, FFVS_XXXX, 0);
            ffvs_rr(g, V9X_SM_OP_MUL, FFVS_R_LIT, 0x4u, FFVS_R, FFVS_R_LIT,
                    FFVS_ZZZZ, 0, FFVS_R, FFVS_R_WORK, FFVS_YYYY, 0);
            ffvs_rr(g, V9X_SM_OP_MUL, FFVS_R_PRODUCT, FFVS_XYZ, FFVS_C,
                    base + V9X_R3D_TNL_LF_SPECULAR, FFVS_XYZW, 0, sfile,
                    sindex, FFVS_XYZW, 0);
            ffvs_mad(g, FFVS_R, FFVS_R_SPEC, FFVS_XYZ, FFVS_R,
                     FFVS_R_PRODUCT, FFVS_XYZW, FFVS_R, FFVS_R_LIT,
                     FFVS_ZZZZ, FFVS_R, FFVS_R_SPEC, FFVS_XYZW);
        }
    }

    /* The alphas: the diffuse source's, and 0. Then out, clamped. */
    ffvs_op(g, V9X_SM_OP_MOV, FFVS_R, FFVS_R_SUM, 0x8u, 0, dfile, dindex,
            FFVS_XYZW, 0, 0u, 0u, 0u, 0, 1u);
    ffvs_r1(g, V9X_SM_OP_MOV, FFVS_R_SPEC, 0x8u, FFVS_C, FFVS_C_LOG2E,
            FFVS_ZERO_SWZ, 0);
    ffvs_op(g, V9X_SM_OP_MOV, V9X_SM_FILE_ATTROUT, 0u, 0xfu, 1, FFVS_R,
            FFVS_R_SUM, FFVS_XYZW, 0, 0u, 0u, 0u, 0, 1u);
    ffvs_op(g, V9X_SM_OP_MOV, V9X_SM_FILE_ATTROUT, 1u, 0xfu, 1, FFVS_R,
            FFVS_R_SPEC, FFVS_XYZW, 0, 0u, 0u, 0u, 0, 1u);
}

/*
 * oPts: the vertex's size or the state's, under POINT_SCALE times the
 * viewport's height and 1 / sqrt(A + B d + C d d), d the eye position's
 * length, which is 1 / rsq as fog's is.
 */
static void ffvs_point(FFVS_GEN *g, const V9X_R3D_TNL_KEY *key)
{
    int own = (key->inputs & V9X_R3D_TNL_IN_PSIZE) != 0ul;
    v9x_u32 file = own ? V9X_SM_FILE_INPUT : V9X_SM_FILE_CONST;
    v9x_u32 index = own ? V9X_D3D_FFVS_V_PSIZE : V9X_R3D_TNL_VEC4_POINT;

    if ((key->flags & V9X_R3D_TNL_POINT_SCALE) == 0ul) {
        ffvs_op(g, V9X_SM_OP_MOV, V9X_SM_FILE_RASTOUT, FFVS_PTS, 0x1u, 0,
                file, index, FFVS_XXXX, 0, 0u, 0u, 0u, 0, 1u);
        return;
    }
    ffvs_rr(g, V9X_SM_OP_DP3, FFVS_R_WORK, 0x1u, FFVS_R, FFVS_R_EYE,
            FFVS_XYZW, 0, FFVS_R, FFVS_R_EYE, FFVS_XYZW, 0);
    ffvs_r1(g, V9X_SM_OP_RSQ, FFVS_R_WORK, 0x2u, FFVS_R, FFVS_R_WORK,
            FFVS_XXXX, 0);
    ffvs_r1(g, V9X_SM_OP_RCP, FFVS_R_WORK, 0x2u, FFVS_R, FFVS_R_WORK,
            FFVS_YYYY, 0);
    ffvs_rr(g, V9X_SM_OP_MUL, FFVS_R_WORK, 0x4u, FFVS_R, FFVS_R_WORK,
            FFVS_YYYY, 0, FFVS_C, V9X_R3D_TNL_VEC4_POINT_SCALE, FFVS_YYYY,
            0);
    ffvs_rr(g, V9X_SM_OP_ADD, FFVS_R_WORK, 0x4u, FFVS_R, FFVS_R_WORK,
            FFVS_ZZZZ, 0, FFVS_C, V9X_R3D_TNL_VEC4_POINT_SCALE, FFVS_XXXX,
            0);
    ffvs_mad(g, FFVS_R, FFVS_R_WORK, 0x4u, FFVS_R, FFVS_R_WORK, FFVS_XXXX,
             FFVS_C, V9X_R3D_TNL_VEC4_POINT_SCALE, FFVS_ZZZZ, FFVS_R,
             FFVS_R_WORK, FFVS_ZZZZ);
    ffvs_r1(g, V9X_SM_OP_RSQ, FFVS_R_WORK, 0x4u, FFVS_R, FFVS_R_WORK,
            FFVS_ZZZZ, 0);
    ffvs_rr(g, V9X_SM_OP_MUL, FFVS_R_WORK, 0x4u, FFVS_R, FFVS_R_WORK,
            FFVS_ZZZZ, 0, file, index, FFVS_XXXX, 0);
    ffvs_op(g, V9X_SM_OP_MUL, V9X_SM_FILE_RASTOUT, FFVS_PTS, 0x1u, 0,
            FFVS_R, FFVS_R_WORK, FFVS_ZZZZ, 0, FFVS_C,
            V9X_R3D_TNL_VEC4_POINT, FFVS_WWWW, 0, 2u);
}

/* The set in FFVS_R_L over its component by, and out. Lighting is done with
 * both registers. */
static void ffvs_divide(FFVS_GEN *g, v9x_u32 unit, v9x_u32 by)
{
    ffvs_r1(g, V9X_SM_OP_RCP, FFVS_R_WORK, 0x1u, FFVS_R, FFVS_R_L,
            by * 0x55u, 0);
    ffvs_rr(g, V9X_SM_OP_MUL, FFVS_R_L, (1u << by) - 1u, FFVS_R, FFVS_R_L,
            FFVS_XYZW, 0, FFVS_R, FFVS_R_WORK, FFVS_XXXX, 0);
    ffvs_op(g, V9X_SM_OP_MOV, V9X_SM_FILE_OUTPUT, unit, 0xfu, 0, FFVS_R,
            FFVS_R_L, FFVS_XYZW, 0, 0u, 0u, 0u, 0, 1u);
}

v9x_status v9x_d3d_ffvs_build(const V9X_R3D_TNL_KEY *key,
                              const V9X_D3D_FFVS_SETS *sets,
                              V9X_SM_PROGRAM *program)
{
    FFVS_GEN gen;
    FFVS_GEN *g = &gen;
    V9X_SM_INST *def;
    v9x_u32 unit;
    v9x_u32 c;
    v9x_u32 way;
    int lit;
    int normal;
    int view;

    if (key == 0 || program == 0 || program->inst == 0 ||
        v9x_r3d_tnl_key_check(key) != V9X_STATUS_OK ||
        ((key->flags & V9X_R3D_TNL_LIGHTING) != 0ul &&
         (key->model != V9X_R3D_TNL_MODEL_D3D7 ||
          (key->flags & V9X_R3D_TNL_TWO_SIDED) != 0ul))) {
        return V9X_STATUS_UNSUPPORTED;
    }
    g->program = program;
    g->full = 0u;
    program->version = 0xfffe0101ul;
    program->pixel = 0u;
    program->major = 1u;
    program->minor = 1u;
    program->count = 0u;

    /* What lighting and generated sets need made. */
    lit = (key->flags & V9X_R3D_TNL_LIGHTING) != 0ul;
    view = lit || ffvs_generates(key, V9X_R3D_TNL_GEN_REFLECTION);
    normal = view || ffvs_generates(key, V9X_R3D_TNL_GEN_NORMAL);

    /* The inputs the key reads. */
    ffvs_dcl(g, FFVS_V_POSITION, FFVS_USAGE_POSITION, 0u);
    if (normal && (key->inputs & V9X_R3D_TNL_IN_NORMAL) != 0ul) {
        ffvs_dcl(g, FFVS_V_NORMAL, FFVS_USAGE_NORMAL, 0u);
    }
    for (c = 0u; c < 2u; ++c) {
        if ((key->inputs & (V9X_R3D_TNL_IN_COLOR0 << c)) != 0ul) {
            ffvs_dcl(g, FFVS_V_COLOR0 + c, FFVS_USAGE_COLOR, c);
        }
    }
    for (unit = 0u; unit < ffvs_units(key); ++unit) {
        if (V9X_R3D_TNL_GEN(key->texture_gen, unit) ==
            V9X_R3D_TNL_GEN_NONE) {
            ffvs_dcl(g, FFVS_V_TEXTURE0 + unit, FFVS_USAGE_TEXCOORD,
                     sets != 0 ? sets->set[unit] : unit);
        }
    }
    if ((key->inputs & V9X_R3D_TNL_IN_PSIZE) != 0ul) {
        ffvs_dcl(g, V9X_D3D_FFVS_V_PSIZE, FFVS_USAGE_PSIZE, 0u);
    }
    /* def c90, log2 e, FLT_MAX, 0, 1; def c91, 1e-20, 0, 0, 0 */
    def = ffvs_inst(g, V9X_SM_OP_DEF, 0u);
    if (def != 0) {
        ffvs_dst(def, V9X_SM_FILE_CONST, FFVS_C_LOG2E, 0xfu, 0);
        def->imm[0] = FFVS_LOG2E_BITS;
        def->imm[1] = FFVS_FLT_MAX_BITS;
        def->imm[3] = FFVS_ONE_BITS;
    }
    def = ffvs_inst(g, V9X_SM_OP_DEF, 0u);
    if (def != 0) {
        ffvs_dst(def, V9X_SM_FILE_CONST, FFVS_C_SMALL, 0xfu, 0);
        def->imm[0] = FFVS_SMALL_BITS;
    }

    /* m4x4 oPos, v0, c[MVP] */
    ffvs_op(g, V9X_SM_OP_M4X4, V9X_SM_FILE_RASTOUT, FFVS_POS, 0xfu, 0,
            V9X_SM_FILE_INPUT, FFVS_V_POSITION, FFVS_XYZW, 0,
            V9X_SM_FILE_CONST, V9X_R3D_TNL_VEC4_MVP, FFVS_XYZW, 0, 2u);
    /* The eye position, for lighting, fog, generated sets and points that
     * shrink with distance. */
    if (view || key->fog_mode != V9X_R3D_TNL_FOG_NONE ||
        (key->flags & V9X_R3D_TNL_POINT_SCALE) != 0ul ||
        ffvs_generates(key, V9X_R3D_TNL_GEN_POSITION)) {
        ffvs_op(g, V9X_SM_OP_M4X4, V9X_SM_FILE_TEMP, FFVS_R_EYE, 0xfu, 0,
                V9X_SM_FILE_INPUT, FFVS_V_POSITION, FFVS_XYZW, 0,
                V9X_SM_FILE_CONST, V9X_R3D_TNL_VEC4_MODEL_VIEW, FFVS_XYZW,
                0, 2u);
    }

    if (normal) {
        ffvs_normal(g, key);
    }
    if (view) {
        ffvs_view(g, key);
    }
    if (lit) {
        ffvs_light(g, key);
    } else {
        /* mov_sat oD_c, v_c or the default. */
        for (c = 0u; c < 2u; ++c) {
            int present =
                (key->inputs & (V9X_R3D_TNL_IN_COLOR0 << c)) != 0ul;

            ffvs_op(g, V9X_SM_OP_MOV, V9X_SM_FILE_ATTROUT, c, 0xfu, 1,
                    present ? V9X_SM_FILE_INPUT : V9X_SM_FILE_CONST,
                    present ? FFVS_V_COLOR0 + c
                            : V9X_R3D_TNL_VEC4_DEFAULT(c),
                    FFVS_XYZW, 0, 0u, 0u, 0u, 0, 1u);
        }
    }

    /* The texture sets: the vertex's or generated, passed or through their
     * matrix. */
    for (unit = 0u; unit < ffvs_units(key); ++unit) {
        v9x_u32 file = V9X_SM_FILE_INPUT;
        v9x_u32 index = FFVS_V_TEXTURE0 + unit;
        v9x_u32 by = sets != 0 && sets->divide != 0u
                         ? V9X_R3D_TNL_DIVIDE(key->texture_divide, unit)
                         : 0u;
        v9x_u32 to_file = by != 0u ? FFVS_R : V9X_SM_FILE_OUTPUT;
        v9x_u32 to = by != 0u ? FFVS_R_L : unit;

        way = V9X_R3D_TNL_GEN(key->texture_gen, unit);
        if (way != V9X_R3D_TNL_GEN_NONE) {
            ffvs_generate(g, way);
            file = FFVS_R;
            index = FFVS_R_PRODUCT;
        } else if (sets != 0 && sets->floats[unit] != 0u &&
                   sets->floats[unit] < 3u &&
                   (key->texture_matrix & (1ul << unit)) != 0ul) {
            ffvs_extend(g, unit, sets->floats[unit]);
            file = FFVS_R;
            index = FFVS_R_PRODUCT;
        }
        if ((key->texture_matrix & (1ul << unit)) != 0ul) {
            ffvs_op(g, V9X_SM_OP_M4X4, to_file, to, 0xfu, 0,
                    file, index, FFVS_XYZW, 0,
                    V9X_SM_FILE_CONST, V9X_R3D_TNL_VEC4_TEXTURE(unit),
                    FFVS_XYZW, 0, 2u);
        } else {
            ffvs_op(g, V9X_SM_OP_MOV, to_file, to, 0xfu, 0,
                    file, index, FFVS_XYZW, 0, 0u, 0u, 0u, 0, 1u);
        }
        if (by != 0u) {
            ffvs_divide(g, unit, by);
        }
    }
    if ((key->flags & V9X_R3D_TNL_POINT_SIZE) != 0ul) {
        ffvs_point(g, key);
    }

    /* Fog over the eye position: r1.x the distance, then the factor. */
    if (key->fog_mode != V9X_R3D_TNL_FOG_NONE) {
        v9x_u32 fog = V9X_R3D_TNL_VEC4_FOG;

        if (key->fog_distance == V9X_R3D_TNL_FOG_RANGE) {
            /* dp3 r1.x, r0, r0; rsq r1.x, r1.x; rcp r1.x, r1.x */
            ffvs_op(g, V9X_SM_OP_DP3, V9X_SM_FILE_TEMP, FFVS_R_FOG, 0x1u, 0,
                    V9X_SM_FILE_TEMP, FFVS_R_EYE, FFVS_XYZW, 0,
                    V9X_SM_FILE_TEMP, FFVS_R_EYE, FFVS_XYZW, 0, 2u);
            ffvs_op(g, V9X_SM_OP_RSQ, V9X_SM_FILE_TEMP, FFVS_R_FOG, 0x1u, 0,
                    V9X_SM_FILE_TEMP, FFVS_R_FOG, FFVS_XXXX, 0, 0u, 0u, 0u,
                    0, 1u);
            ffvs_op(g, V9X_SM_OP_RCP, V9X_SM_FILE_TEMP, FFVS_R_FOG, 0x1u, 0,
                    V9X_SM_FILE_TEMP, FFVS_R_FOG, FFVS_XXXX, 0, 0u, 0u, 0u,
                    0, 1u);
        } else {
            /* max r1.x, r0.z, -r0.z */
            ffvs_op(g, V9X_SM_OP_MAX, V9X_SM_FILE_TEMP, FFVS_R_FOG, 0x1u, 0,
                    V9X_SM_FILE_TEMP, FFVS_R_EYE, FFVS_ZZZZ, 0,
                    V9X_SM_FILE_TEMP, FFVS_R_EYE, FFVS_ZZZZ, 1, 2u);
        }
        if (key->fog_mode == V9X_R3D_TNL_FOG_LINEAR) {
            /* add r1.y, c87.y, -r1.x; mul_sat oFog, r1.y, c87.w */
            ffvs_op(g, V9X_SM_OP_ADD, V9X_SM_FILE_TEMP, FFVS_R_FOG, 0x2u, 0,
                    V9X_SM_FILE_CONST, fog, FFVS_YYYY, 0,
                    V9X_SM_FILE_TEMP, FFVS_R_FOG, FFVS_XXXX, 1, 2u);
            ffvs_op(g, V9X_SM_OP_MUL, V9X_SM_FILE_RASTOUT, FFVS_FOG, 0x1u, 1,
                    V9X_SM_FILE_TEMP, FFVS_R_FOG, FFVS_YYYY, 0,
                    V9X_SM_FILE_CONST, fog, FFVS_WWWW, 0, 2u);
        } else {
            /* mul r1.x, r1.x, c87.z; [mul r1.x, r1.x, r1.x;]
             * mul r1.x, r1.x, -c90.x; exp r1.y, r1.x; mov_sat oFog, r1.y */
            ffvs_op(g, V9X_SM_OP_MUL, V9X_SM_FILE_TEMP, FFVS_R_FOG, 0x1u, 0,
                    V9X_SM_FILE_TEMP, FFVS_R_FOG, FFVS_XXXX, 0,
                    V9X_SM_FILE_CONST, fog, FFVS_ZZZZ, 0, 2u);
            if (key->fog_mode == V9X_R3D_TNL_FOG_EXP2) {
                ffvs_op(g, V9X_SM_OP_MUL, V9X_SM_FILE_TEMP, FFVS_R_FOG, 0x1u,
                        0, V9X_SM_FILE_TEMP, FFVS_R_FOG, FFVS_XXXX, 0,
                        V9X_SM_FILE_TEMP, FFVS_R_FOG, FFVS_XXXX, 0, 2u);
            }
            ffvs_op(g, V9X_SM_OP_MUL, V9X_SM_FILE_TEMP, FFVS_R_FOG, 0x1u, 0,
                    V9X_SM_FILE_TEMP, FFVS_R_FOG, FFVS_XXXX, 0,
                    V9X_SM_FILE_CONST, FFVS_C_LOG2E, FFVS_XXXX, 1, 2u);
            ffvs_op(g, V9X_SM_OP_EXP, V9X_SM_FILE_TEMP, FFVS_R_FOG, 0x2u, 0,
                    V9X_SM_FILE_TEMP, FFVS_R_FOG, FFVS_XXXX, 0, 0u, 0u, 0u,
                    0, 1u);
            ffvs_op(g, V9X_SM_OP_MOV, V9X_SM_FILE_RASTOUT, FFVS_FOG, 0x1u, 1,
                    V9X_SM_FILE_TEMP, FFVS_R_FOG, FFVS_YYYY, 0, 0u, 0u, 0u,
                    0, 1u);
        }
    }
    return g->full != 0u ? V9X_STATUS_INSUFFICIENT_MEMORY : V9X_STATUS_OK;
}
