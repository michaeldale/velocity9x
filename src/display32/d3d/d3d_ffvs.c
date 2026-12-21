/*
 * Fixed function as a vs_1_1 program: see d3d_ffvs.h. Each piece is the
 * T&L reference's equation (r3d_tnl_ref.c) in vertex shader instructions:
 *   clip      m4x4 of the position by the block's MVP rows.
 *   colours   the vertex's, or the block's default, clamped (_sat).
 *   textures  passed, or m4x4 by the set's matrix where the key says.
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
#define FFVS_USAGE_TEXCOORD 5u
#define FFVS_USAGE_COLOR    10u

/* The RASTOUT registers. */
#define FFVS_POS 0u
#define FFVS_FOG 1u

/* Temporaries: r0 the eye position, r1 fog's work. */
#define FFVS_R_EYE 0u
#define FFVS_R_FOG 1u

/* The program's own constants: c90 (log2 e, 0, 0, 0). */
#define FFVS_C_LOG2E      V9X_D3D_FFVS_DEF_FIRST
#define FFVS_LOG2E_BITS   0x3fb8aa3bul     /* 1.442695f */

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

v9x_status v9x_d3d_ffvs_build(const V9X_R3D_TNL_KEY *key,
                              V9X_SM_PROGRAM *program)
{
    FFVS_GEN gen;
    FFVS_GEN *g = &gen;
    V9X_SM_INST *def;
    v9x_u32 unit;
    v9x_u32 c;

    if (key == 0 || program == 0 || program->inst == 0 ||
        v9x_r3d_tnl_key_check(key) != V9X_STATUS_OK ||
        (key->flags & V9X_R3D_TNL_LIGHTING) != 0ul) {
        return V9X_STATUS_UNSUPPORTED;
    }
    g->program = program;
    g->full = 0u;
    program->version = 0xfffe0101ul;
    program->pixel = 0u;
    program->major = 1u;
    program->minor = 1u;
    program->count = 0u;

    /* The inputs the key reads. */
    ffvs_dcl(g, FFVS_V_POSITION, FFVS_USAGE_POSITION, 0u);
    for (c = 0u; c < 2u; ++c) {
        if ((key->inputs & (V9X_R3D_TNL_IN_COLOR0 << c)) != 0ul) {
            ffvs_dcl(g, FFVS_V_COLOR0 + c, FFVS_USAGE_COLOR, c);
        }
    }
    for (unit = 0u; unit < key->texture_count; ++unit) {
        ffvs_dcl(g, FFVS_V_TEXTURE0 + unit, FFVS_USAGE_TEXCOORD, unit);
    }
    /* def c90, log2 e, 0, 0, 0 */
    def = ffvs_inst(g, V9X_SM_OP_DEF, 0u);
    if (def != 0) {
        ffvs_dst(def, V9X_SM_FILE_CONST, FFVS_C_LOG2E, 0xfu, 0);
        def->imm[0] = FFVS_LOG2E_BITS;
    }

    /* m4x4 oPos, v0, c[MVP] */
    ffvs_op(g, V9X_SM_OP_M4X4, V9X_SM_FILE_RASTOUT, FFVS_POS, 0xfu, 0,
            V9X_SM_FILE_INPUT, FFVS_V_POSITION, FFVS_XYZW, 0,
            V9X_SM_FILE_CONST, V9X_R3D_TNL_VEC4_MVP, FFVS_XYZW, 0, 2u);

    /* mov_sat oD_c, v_c or the default. */
    for (c = 0u; c < 2u; ++c) {
        int present = (key->inputs & (V9X_R3D_TNL_IN_COLOR0 << c)) != 0ul;

        ffvs_op(g, V9X_SM_OP_MOV, V9X_SM_FILE_ATTROUT, c, 0xfu, 1,
                present ? V9X_SM_FILE_INPUT : V9X_SM_FILE_CONST,
                present ? FFVS_V_COLOR0 + c : V9X_R3D_TNL_VEC4_DEFAULT(c),
                FFVS_XYZW, 0, 0u, 0u, 0u, 0, 1u);
    }

    /* The texture sets: passed, or through their matrix. */
    for (unit = 0u; unit < key->texture_count; ++unit) {
        if ((key->texture_matrix & (1ul << unit)) != 0ul) {
            ffvs_op(g, V9X_SM_OP_M4X4, V9X_SM_FILE_OUTPUT, unit, 0xfu, 0,
                    V9X_SM_FILE_INPUT, FFVS_V_TEXTURE0 + unit, FFVS_XYZW, 0,
                    V9X_SM_FILE_CONST, V9X_R3D_TNL_VEC4_TEXTURE(unit),
                    FFVS_XYZW, 0, 2u);
        } else {
            ffvs_op(g, V9X_SM_OP_MOV, V9X_SM_FILE_OUTPUT, unit, 0xfu, 0,
                    V9X_SM_FILE_INPUT, FFVS_V_TEXTURE0 + unit, FFVS_XYZW, 0,
                    0u, 0u, 0u, 0, 1u);
        }
    }

    /* Fog over the eye position: r1.x the distance, then the factor. */
    if (key->fog_mode != V9X_R3D_TNL_FOG_NONE) {
        v9x_u32 fog = V9X_R3D_TNL_VEC4_FOG;

        ffvs_op(g, V9X_SM_OP_M4X4, V9X_SM_FILE_TEMP, FFVS_R_EYE, 0xfu, 0,
                V9X_SM_FILE_INPUT, FFVS_V_POSITION, FFVS_XYZW, 0,
                V9X_SM_FILE_CONST, V9X_R3D_TNL_VEC4_MODEL_VIEW, FFVS_XYZW,
                0, 2u);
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
