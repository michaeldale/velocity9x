/*
 * Vertex shader 1.1 and 2.0 (unrolled) as a GCN 3 vertex shader. See
 * velocity9x\vi_vs.h for
 * what the program expects; the rules are the reference's
 * (d3d_shader9_vs_ref.c). Written beside vi_ps20.c, not over shared
 * helpers lifted out of it, so the pixel path is not refactored before
 * this translator is tested; the lift is owed (the HW VP plan's status).
 *
 * The lowering follows vi_ps20.c's: one VOP3 a channel, negation as its
 * input modifier, saturate as its CLAMP; a VALU reads at most one SGPR
 * (the constant bus), so a second scalar source is moved to a VGPR first.
 * Every vector instruction computes its channels into the result VGPRs
 * and copies them to the destination after, so a destination that is
 * also a source reads what was there; the scalar instructions compute
 * into one VGPR and copy it to each channel the mask names.
 *
 * Where GCN differs from the rule, the lowering adds what the rule needs:
 *   rsq      of |x|.
 *   log      of |x|, then max with -FLT_MAX (v_log_f32 gives -infinity
 *            for 0).
 *   lit      power held to +-127.9961 with literal max and min; the
 *            power through v_mul_legacy_f32 (0 x -infinity = 0, so 0^0 =
 *            1); z kept only where x > 0 and y > 0, by v_cndmask.
 *   mov a0   floor, then to an integer, then times 16: a0 is kept as the
 *            byte offset of c[a0.x] from c0.
 *   rcp      1/-0 is -infinity on GCN where the reference gives +infinity
 *            (vi_ps20.c's note); not reconciled.
 *
 * VGPRs, allocated in this order as the program needs them: v0 the vertex
 * index; a quad for each input read; each temporary named; each output
 * written; a0 (relative programs); the result quad; two work VGPRs; two
 * for the constant bus; the relative constants (24: four for src0 and
 * src2, sixteen for src1's rows); and the defaults the exports use for
 * outputs not written, a quad each: (1 1 1 1), (0 0 0 1), (0 0 0 0) and
 * the fog's (1 0 0 0).
 *
 * SGPRs: s0:s1 the table, s2:s3 the constant block; s4-s7 and s8-s11
 * the inputs' V#s, loaded in
 * turn; s12-s15 the constants' V#; from s16 the constant windows, four
 * SGPRs a register, the least recently needed replaced and never one the
 * same instruction reads.
 */
#include "velocity9x/vi_vs.h"
#include "velocity9x/vi_shader.h"

#define VS_NONE        0xfffffffful
#define VS_INDEX_VGPR  0ul

#define VS_S_TABLE     0ul
#define VS_S_CONSTS    2ul      /* the constant block, s2:s3 */
#define VS_S_SHARP     4ul      /* two slots, 4 and 8 */
#define VS_S_CONST     12ul
#define VS_S_WINDOW    16ul
#define VS_WINDOWS     16ul
#define VS_SGPRS       (VS_S_WINDOW + 4ul * VS_WINDOWS)

#define VS_TEMPS       12ul
#define VS_OUT_TEX     8ul
/* The RASTOUT registers. */
#define VS_RAST_POS    0u
#define VS_RAST_FOG    1u
#define VS_RAST_PTS    2u

/* The table's entries, 16 bytes each. */
#define VS_ENTRY_BYTES 16ul

/* GCN 3 MUBUF: OFFSET 11:0, OFFEN 12, IDXEN 13, op 24:18; then VADDR,
 * VDATA, SRSRC/4 and SOFFSET (80h, inline 0). */
#define VS_MUBUF       0xe0000000ul
#define VS_MUBUF_OP    18u
#define VS_LOAD_DWORD  0x14ul
#define VS_LOAD_XYZW   0x03ul
#define VS_OFFEN       0x00001000ul
#define VS_IDXEN       0x00002000ul
#define VS_OFFSET_MAX  0x00000ffful
#define VS_SOFFSET_0   0x80000000ul

/* GFX8 SMEM s_load_dwordx4 with its 20-bit byte offset (gfx8_asm_smem.s):
 * 110000 op[25:18] imm[17] sdata[12:6] sbase/2[5:0]. */
#define VS_SMEM        0xc0000000ul
#define VS_SMEM_X4     2ul
#define VS_SMEM_IMM    0x00020000ul
#define VS_SMEM_OFFSET 0x000ffffful

/* s_waitcnt: everything; and lgkmcnt alone (VMCNT all ones at 3:0 and
 * 15:14, EXPCNT 6:4 all ones, LGKMCNT 11:8 zero). */
#define VS_WAIT_ALL    V9X_VI_WAITCNT_ALL
#define VS_WAIT_LGKM   0xc07ful

/* Operands: the 9-bit field, and negation. */
#define VS_FIELD       0x1fful
#define VS_NEGATE      0x10000ul
#define VS_ABSOLUTE    0x20000ul

/* Inline constants. */
#define VS_ZERO        0x80ul
#define VS_ONE         0xf2ul
#define VS_INT_4       0x84ul
#define VS_FLT_ONE     0x3f800000ul
#define VS_NEG_FLT_MAX 0xff7ffffful
#define VS_LIT_LIMIT   0x42fffefaul     /* 127.9961f */
#define VS_NEG_LIT     0xc2fffefaul

#define VS_ADD         V9X_VI_VOP3_FROM_VOP2(V9X_VI_VOP2_ADD_F32)
#define VS_SUB         V9X_VI_VOP3_FROM_VOP2(V9X_VI_VOP2_SUB_F32)
#define VS_MUL         V9X_VI_VOP3_FROM_VOP2(V9X_VI_VOP2_MUL_F32)
#define VS_MUL_LEGACY  V9X_VI_VOP3_FROM_VOP2(V9X_VI_VOP2_MUL_LEGACY_F32)
#define VS_MIN         V9X_VI_VOP3_FROM_VOP2(V9X_VI_VOP2_MIN_F32)
#define VS_MAX         V9X_VI_VOP3_FROM_VOP2(V9X_VI_VOP2_MAX_F32)
#define VS_CNDMASK     V9X_VI_VOP3_FROM_VOP2(V9X_VI_VOP2_CNDMASK_B32)
#define VS_LSHLREV     V9X_VI_VOP3_FROM_VOP2(V9X_VI_VOP2_LSHLREV_B32)
#define VS_RCP         V9X_VI_VOP3_FROM_VOP1(V9X_VI_VOP1_RCP_F32)
#define VS_RSQ         V9X_VI_VOP3_FROM_VOP1(V9X_VI_VOP1_RSQ_F32)
#define VS_EXP         V9X_VI_VOP3_FROM_VOP1(V9X_VI_VOP1_EXP_F32)
#define VS_LOG         V9X_VI_VOP3_FROM_VOP1(V9X_VI_VOP1_LOG_F32)
#define VS_FRACT       V9X_VI_VOP3_FROM_VOP1(V9X_VI_VOP1_FRACT_F32)
#define VS_LSHRREV     V9X_VI_VOP3_FROM_VOP2(0x10ul) /* v_lshrrev_b32 */
#define VS_AND         V9X_VI_VOP3_FROM_VOP2(V9X_VI_VOP2_AND_B32)
#define VS_UBYTE0      V9X_VI_VOP3_FROM_VOP1(V9X_VI_VOP1_CVT_F32_UBYTE0)
#define VS_INT_1       0x81ul
#define VS_INT_2       0x82ul
#define VS_INT_3       0x83ul
#define VS_TWO         0xf4ul           /* inline 2.0 */
/* Point mode's SGPRs, after the windows: s80-s87 the table's entries 17
 * and 18 (vi_vs.h). */
#define VS_S_POINT     VS_SGPRS
#define VS_POINT_SX    (VS_S_POINT + 0ul)
#define VS_POINT_SY    (VS_S_POINT + 1ul)
#define VS_POINT_MIN   (VS_S_POINT + 2ul)
#define VS_POINT_MAX   (VS_S_POINT + 3ul)
#define VS_POINT_SIZE  (VS_S_POINT + 4ul)
/* Table fog's a and b, in the same eight. */
#define VS_FOG_A       (VS_S_POINT + 5ul)
#define VS_FOG_B       (VS_S_POINT + 6ul)
#define VS_POINT_SGPRS 8ul
/* The least W table fog divides z by: a vertex at or behind the eye. */
#define VS_FOG_W_MIN   0x358637bdul     /* 1e-6f */
#define VS_SIN         V9X_VI_VOP3_FROM_VOP1(V9X_VI_VOP1_SIN_F32)
#define VS_COS         V9X_VI_VOP3_FROM_VOP1(V9X_VI_VOP1_COS_F32)
#define VS_MINUS_ONE   0xf3ul           /* inline -1.0 */
#define VS_HALF        0xf0ul           /* inline 0.5 */
#define VS_FLT_MAX     0x7f7ffffful
#define VS_INV_TWO_PI  0x3e22f983ul     /* 1 / (2 pi): v_sin/v_cos take
                                           revolutions */
#define VS_FLOOR       V9X_VI_VOP3_FROM_VOP1(0x1ful)     /* v_floor_f32 */
#define VS_CVT_I32     V9X_VI_VOP3_FROM_VOP1(0x08ul)     /* v_cvt_i32_f32 */

typedef struct vs_gen {
    v9x_u32 *words;
    v9x_u32 capacity;
    v9x_u32 count;
    v9x_u32 unsupported;
    const struct v9x_vi_vs_desc *desc;
    /* Each register's first VGPR, VS_NONE where the program has none. */
    v9x_u32 input[V9X_VI_VS_INPUTS];
    v9x_u32 temp[VS_TEMPS];
    v9x_u32 pos;
    v9x_u32 fog;            /* a quad: (oFog, 0, 0, 0) */
    v9x_u32 pts;
    v9x_u32 d[2];
    v9x_u32 t[VS_OUT_TEX];
    v9x_u32 a0;
    v9x_u32 result;
    v9x_u32 work;
    v9x_u32 bus;
    v9x_u32 rel;
    v9x_u32 white;
    v9x_u32 w1;
    v9x_u32 zero;
    v9x_u32 fog1;
    v9x_u32 vgprs;
    v9x_u32 relative;
    v9x_u32 constants;      /* rows read directly, the highest and one */
    /* Point mode: the vertex index the inputs are fetched at (v0 >> 3),
     * and v0 itself for its corner; VS_INDEX_VGPR otherwise. */
    v9x_u32 fetch_index;
    /* The constant windows: which register each holds (VS_NONE), when it
     * was last needed. */
    v9x_u32 holds[VS_WINDOWS];
    v9x_u32 used[VS_WINDOWS];
    v9x_u32 stamp;
} VS_GEN;

static void vs_put(VS_GEN *g, v9x_u32 word)
{
    if (g->count < g->capacity) {
        g->words[g->count] = word;
    }
    ++g->count;
}

static void vs_put2(VS_GEN *g, const v9x_u32 *w)
{
    vs_put(g, w[0]);
    vs_put(g, w[1]);
}

static v9x_u32 vs_alloc(VS_GEN *g, v9x_u32 n)
{
    v9x_u32 at = g->vgprs;

    g->vgprs += n;
    return at;
}

/* An SGPR, VCC or EXEC: what the constant bus carries. */
static int vs_scalar(v9x_u32 field)
{
    return field < 104ul || field == V9X_VCC || field == V9X_VCC + 1ul;
}

/* A VOP3: vdst (an SGPR pair for a compare), three operands (an unused
 * one VS_ZERO), mods (V9X_VI_CLAMP). A second distinct scalar is moved to
 * a VGPR first; v_cndmask reads VCC, so any other scalar is. */
static void vs_alu(VS_GEN *g, v9x_u32 op, v9x_u32 vdst, v9x_u32 a,
                   v9x_u32 b, v9x_u32 c, v9x_u32 mods)
{
    v9x_u32 operand[3];
    v9x_u32 w[2];
    v9x_u32 kept = op == VS_CNDMASK ? V9X_VCC : VS_NONE;
    v9x_u32 spill = 0ul;
    v9x_u32 n;

    operand[0] = a;
    operand[1] = b;
    operand[2] = c;
    for (n = 0ul; n < 3ul; ++n) {
        v9x_u32 field = operand[n] & VS_FIELD;

        if (!vs_scalar(field) || field == kept) {
            continue;
        }
        if (kept == VS_NONE) {
            kept = field;
            continue;
        }
        vs_put(g, v9x_vi_vop1(V9X_VI_VOP1_MOV_B32, g->bus + spill, field));
        operand[n] = V9X_VI_VGPR(g->bus + spill) | (operand[n] & ~VS_FIELD);
        ++spill;
    }
    for (n = 0ul; n < 3ul; ++n) {
        if ((operand[n] & VS_NEGATE) != 0ul) {
            mods |= V9X_VI_NEG(n);
        }
        if ((operand[n] & VS_ABSOLUTE) != 0ul) {
            mods |= V9X_VI_ABS(n);
        }
    }
    v9x_vi_vop3(op, vdst, operand[0] & VS_FIELD, operand[1] & VS_FIELD,
                operand[2] & VS_FIELD, mods, w);
    vs_put2(g, w);
}

/* vdst = operand, clamped by mods: v_mov_b32, or a multiply by 1 for a
 * negated or clamped one (v_mov_b32 is a bit move). */
static void vs_copy(VS_GEN *g, v9x_u32 vdst, v9x_u32 operand, v9x_u32 mods)
{
    if ((operand & ~VS_FIELD) != 0ul || mods != 0ul) {
        vs_alu(g, VS_MUL, vdst, operand, VS_ONE, VS_ZERO, mods);
        return;
    }
    vs_put(g, v9x_vi_vop1(V9X_VI_VOP1_MOV_B32, vdst, operand));
}

/* A VOP2 with a literal src0: vdst = op(literal, vdst). */
static void vs_literal(VS_GEN *g, v9x_u32 op, v9x_u32 vdst, v9x_u32 literal)
{
    vs_put(g, v9x_vi_vop2(op, vdst, V9X_VI_LITERAL, vdst));
    vs_put(g, literal);
}

static void vs_smem_x4(VS_GEN *g, v9x_u32 sdst, v9x_u32 offset)
{
    vs_put(g, VS_SMEM | (VS_SMEM_X4 << 18) | VS_SMEM_IMM | (sdst << 6) |
              (VS_S_CONSTS / 2ul));
    vs_put(g, offset & VS_SMEM_OFFSET);
}

/* ---- Registers ----------------------------------------------------- */

static v9x_u32 vs_rows(v9x_u32 op)
{
    switch (op) {
    case V9X_SM_OP_M4X4:
    case V9X_SM_OP_M3X4:
        return 4ul;
    case V9X_SM_OP_M4X3:
    case V9X_SM_OP_M3X3:
        return 3ul;
    case V9X_SM_OP_M3X2:
        return 2ul;
    default:
        return 0ul;
    }
}

/* The a0 VGPR a relative register reads: the component its address token
 * names (always x before 2.0). */
static v9x_u32 vs_a0_of(const VS_GEN *g, const V9X_SM_REG *reg)
{
    return g->a0 + (reg->rel_component & 3u);
}

/* The relative VGPRs of source s, row r. */
static v9x_u32 vs_rel_vgpr(const VS_GEN *g, v9x_u32 s, v9x_u32 r)
{
    return g->rel + (s == 0ul ? 0ul : s == 1ul ? 4ul + 4ul * r : 20ul);
}

/* The window holding c_k, or VS_NONE. */
static v9x_u32 vs_window_of(const VS_GEN *g, v9x_u32 k)
{
    v9x_u32 w;

    for (w = 0ul; w < VS_WINDOWS; ++w) {
        if (g->holds[w] == k) {
            return w;
        }
    }
    return VS_NONE;
}

/* Raw channel ch of source s's register, row r on: a VGPR, or an SGPR
 * for a direct constant (loaded by vs_need). */
static v9x_u32 vs_register(VS_GEN *g, const V9X_SM_REG *reg, v9x_u32 s,
                           v9x_u32 r, v9x_u32 ch)
{
    v9x_u32 index = (v9x_u32)reg->index + r;
    v9x_u32 w;

    switch (reg->file) {
    case V9X_SM_FILE_TEMP:
        if (index < VS_TEMPS && g->temp[index] != VS_NONE) {
            return V9X_VI_VGPR(g->temp[index] + ch);
        }
        break;
    case V9X_SM_FILE_INPUT:
        if (index < V9X_VI_VS_INPUTS && g->input[index] != VS_NONE) {
            return V9X_VI_VGPR(g->input[index] + ch);
        }
        break;
    case V9X_SM_FILE_CONST:
        if (reg->rel != 0u) {
            return V9X_VI_VGPR(vs_rel_vgpr(g, s, r) + ch);
        }
        w = vs_window_of(g, index);
        if (w != VS_NONE) {
            return VS_S_WINDOW + 4ul * w + ch;
        }
        break;
    default:
        break;
    }
    g->unsupported = 1ul;
    return VS_ZERO;
}

/* Channel k of source s (row r): swizzled, then its modifier: negation,
 * or abs and its negation (GCN takes the absolute value first, then
 * negates, as -abs means). */
static v9x_u32 vs_source(VS_GEN *g, const V9X_SM_INST *inst, v9x_u32 s,
                         v9x_u32 r, v9x_u32 k)
{
    const V9X_SM_REG *reg = &inst->src[s];
    v9x_u32 ch = ((v9x_u32)reg->swizzle >> (2u * (unsigned)k)) & 3ul;
    v9x_u32 operand = vs_register(g, reg, s, r, ch);

    switch (reg->mod) {
    case V9X_SM_SRC_NONE:
        return operand;
    case V9X_SM_SRC_NEG:
        return operand | VS_NEGATE;
    case V9X_SM_SRC_ABS:
        return operand | VS_ABSOLUTE;
    case V9X_SM_SRC_ABSNEG:
        return operand | VS_ABSOLUTE | VS_NEGATE;
    default:
        g->unsupported = 1ul;
        return operand;
    }
}

/* An operand's absolute value: abs set, a negation dropped. */
static v9x_u32 vs_abs(v9x_u32 operand)
{
    return (operand & ~VS_NEGATE) | VS_ABSOLUTE;
}

/*
 * Before inst: each direct constant it reads in a window (an s_load for
 * each missing, then one wait), and each relative one in its VGPRs, four
 * buffer_load_dword a row at a0's byte offset plus the register's, then
 * one wait.
 */
static void vs_need(VS_GEN *g, const V9X_SM_INST *inst)
{
    v9x_u32 need[16];
    v9x_u32 needs = 0ul;
    v9x_u32 loads = 0ul;
    v9x_u32 rel_loads = 0ul;
    v9x_u32 s;
    v9x_u32 r;
    v9x_u32 n;
    v9x_u32 w;

    ++g->stamp;
    for (s = 0ul; s < inst->sources && s < 3ul; ++s) {
        const V9X_SM_REG *reg = &inst->src[s];
        v9x_u32 rows = s == 1ul && vs_rows(inst->op) != 0ul
                           ? vs_rows(inst->op) : 1ul;

        if (reg->file != V9X_SM_FILE_CONST) {
            continue;
        }
        for (r = 0ul; r < rows; ++r) {
            v9x_u32 k = (v9x_u32)reg->index + r;

            if (reg->rel != 0u) {
                for (n = 0ul; n < 4ul; ++n) {
                    v9x_u32 offset = 16ul * k + 4ul * n;

                    if (offset > VS_OFFSET_MAX) {
                        g->unsupported = 1ul;
                        continue;
                    }
                    vs_put(g, VS_MUBUF | (VS_LOAD_DWORD << VS_MUBUF_OP) |
                              VS_OFFEN | offset);
                    vs_put(g, VS_SOFFSET_0 | ((VS_S_CONST / 4ul) << 16) |
                              ((vs_rel_vgpr(g, s, r) + n) << 8) |
                              vs_a0_of(g, reg));
                    ++rel_loads;
                }
                continue;
            }
            if (k >= V9X_VI_VS_CONSTANTS) {
                g->unsupported = 1ul;
                continue;
            }
            if (k >= g->constants) {
                g->constants = k + 1ul;
            }
            if (needs < 16ul) {
                need[needs++] = k;
            }
        }
    }
    /* Those already held stay; mark them needed now. */
    for (n = 0ul; n < needs; ++n) {
        w = vs_window_of(g, need[n]);
        if (w != VS_NONE) {
            g->used[w] = g->stamp;
        }
    }
    for (n = 0ul; n < needs; ++n) {
        v9x_u32 oldest = VS_NONE;

        if (vs_window_of(g, need[n]) != VS_NONE) {
            continue;
        }
        for (w = 0ul; w < VS_WINDOWS; ++w) {
            if (g->used[w] == g->stamp) {
                continue;
            }
            if (oldest == VS_NONE || g->used[w] < g->used[oldest]) {
                oldest = w;
            }
        }
        if (oldest == VS_NONE) {
            g->unsupported = 1ul;
            return;
        }
        g->holds[oldest] = need[n];
        g->used[oldest] = g->stamp;
        vs_smem_x4(g, VS_S_WINDOW + 4ul * oldest,
                   16ul * need[n]);
        ++loads;
    }
    if (loads != 0ul && rel_loads != 0ul) {
        vs_put(g, v9x_vi_s_waitcnt(VS_WAIT_ALL));
    } else if (loads != 0ul) {
        vs_put(g, v9x_vi_s_waitcnt(VS_WAIT_LGKM));
    } else if (rel_loads != 0ul) {
        vs_put(g, v9x_vi_s_waitcnt(VS_WAIT_ALL));
    }
}

/* The VGPR of channel k of inst's destination; VS_NONE for none. */
static v9x_u32 vs_dst(const VS_GEN *g, const V9X_SM_REG *dst, v9x_u32 k)
{
    v9x_u32 index = dst->index;

    switch (dst->file) {
    case V9X_SM_FILE_TEMP:
        return index < VS_TEMPS && g->temp[index] != VS_NONE
                   ? g->temp[index] + k : VS_NONE;
    case V9X_SM_FILE_RASTOUT:
        if (index == VS_RAST_POS) {
            return g->pos + k;
        }
        if (index == VS_RAST_FOG) {
            return k == 0ul ? g->fog : VS_NONE;
        }
        if (index == VS_RAST_PTS) {
            return k == 0ul ? g->pts : VS_NONE;
        }
        return VS_NONE;
    case V9X_SM_FILE_ATTROUT:
        return index < 2ul ? g->d[index] + k : VS_NONE;
    case V9X_SM_FILE_OUTPUT:
        return index < VS_OUT_TEX ? g->t[index] + k : VS_NONE;
    default:
        return VS_NONE;
    }
}

/* value (an operand) into channel k of inst's destination, if its mask
 * names it; oFog and oPts take channel 0 alone. */
static void vs_write(VS_GEN *g, const V9X_SM_INST *inst, v9x_u32 k,
                     v9x_u32 value)
{
    v9x_u32 vdst = vs_dst(g, &inst->dst, k);
    v9x_u32 clamp = (inst->dst.mod & V9X_SM_DST_SAT) != 0u ? V9X_VI_CLAMP
                                                            : 0ul;

    if ((inst->dst.mask & (1u << k)) == 0u || vdst == VS_NONE) {
        return;
    }
    vs_copy(g, vdst, value, clamp);
}

/* ---- Instructions -------------------------------------------------- */

/* work = a . b over n channels, b's row r. */
static void vs_dot(VS_GEN *g, const V9X_SM_INST *inst, v9x_u32 vdst,
                   v9x_u32 r, v9x_u32 n)
{
    v9x_u32 k;

    vs_alu(g, VS_MUL, vdst, vs_source(g, inst, 0ul, 0ul, 0ul),
           vs_source(g, inst, 1ul, r, 0ul), VS_ZERO, 0ul);
    for (k = 1ul; k < n; ++k) {
        vs_alu(g, V9X_VI_VOP3_MAD_F32, vdst,
               vs_source(g, inst, 0ul, 0ul, k),
               vs_source(g, inst, 1ul, r, k), V9X_VI_VGPR(vdst), 0ul);
    }
}

static void vs_instruction(VS_GEN *g, const V9X_SM_INST *inst)
{
    v9x_u32 res = g->result;
    v9x_u32 work = g->work;
    v9x_u32 rows = vs_rows(inst->op);
    v9x_u32 k;

    vs_need(g, inst);

    /* mov a0.x (1.x): floor; mova (2.0): each component the mask names,
     * rounded to nearest as floor(x + 0.5), the reference's rule. Then to
     * an integer, times 16 (a byte offset). Every source channel is read
     * into the result VGPRs before a0 changes, so mova a0, c[a0.x] reads
     * the old a0. */
    if (inst->dst.file == V9X_SM_FILE_ADDR) {
        if ((inst->op != V9X_SM_OP_MOV && inst->op != V9X_SM_OP_MOVA) ||
            g->a0 == VS_NONE) {
            g->unsupported = 1ul;
            return;
        }
        for (k = 0ul; k < 4ul; ++k) {
            if ((inst->dst.mask & (1u << k)) == 0u) {
                continue;
            }
            if (inst->op == V9X_SM_OP_MOVA) {
                vs_alu(g, VS_ADD, res + k, vs_source(g, inst, 0ul, 0ul, k),
                       VS_HALF, VS_ZERO, 0ul);
                vs_alu(g, VS_FLOOR, res + k, V9X_VI_VGPR(res + k), VS_ZERO,
                       VS_ZERO, 0ul);
            } else {
                vs_alu(g, VS_FLOOR, res + k, vs_source(g, inst, 0ul, 0ul, k),
                       VS_ZERO, VS_ZERO, 0ul);
            }
        }
        for (k = 0ul; k < 4ul; ++k) {
            if ((inst->dst.mask & (1u << k)) == 0u) {
                continue;
            }
            vs_alu(g, VS_CVT_I32, g->a0 + k, V9X_VI_VGPR(res + k), VS_ZERO,
                   VS_ZERO, 0ul);
            vs_alu(g, VS_LSHLREV, g->a0 + k, VS_INT_4,
                   V9X_VI_VGPR(g->a0 + k), VS_ZERO, 0ul);
        }
        return;
    }

    switch (inst->op) {
    case V9X_SM_OP_MOV:
    case V9X_SM_OP_ADD:
    case V9X_SM_OP_SUB:
    case V9X_SM_OP_MUL:
    case V9X_SM_OP_MAD:
    case V9X_SM_OP_MIN:
    case V9X_SM_OP_MAX:
    case V9X_SM_OP_SLT:
    case V9X_SM_OP_SGE:
    case V9X_SM_OP_FRC:
    case V9X_SM_OP_LRP:
    case V9X_SM_OP_ABS:
    case V9X_SM_OP_SGN:
    case V9X_SM_OP_CRS:
        for (k = 0ul; k < 4ul; ++k) {
            v9x_u32 a;
            v9x_u32 b = VS_ZERO;

            if ((inst->dst.mask & (1u << k)) == 0u) {
                continue;
            }
            a = vs_source(g, inst, 0ul, 0ul, k);
            /* sgn's two 2.0 sources are scratch registers, not read. */
            if (inst->sources > 1u && inst->op != V9X_SM_OP_SGN) {
                b = vs_source(g, inst, 1ul, 0ul, k);
            }
            switch (inst->op) {
            /* lrp: src0 src1 + (1 - src0) src2, as src0 (src1 - src2) +
             * src2. */
            case V9X_SM_OP_LRP:
                vs_alu(g, VS_SUB, work, b, vs_source(g, inst, 2ul, 0ul, k),
                       VS_ZERO, 0ul);
                vs_alu(g, V9X_VI_VOP3_MAD_F32, res + k, a,
                       V9X_VI_VGPR(work), vs_source(g, inst, 2ul, 0ul, k),
                       0ul);
                continue;
            case V9X_SM_OP_ABS:
                vs_copy(g, res + k, vs_abs(a), 0ul);
                continue;
            /* sgn: 1 where > 0, then -1 where < 0, else 0. */
            case V9X_SM_OP_SGN:
                vs_alu(g, V9X_VI_VOPC_CMP_GT_F32, V9X_VCC, a, VS_ZERO,
                       VS_ZERO, 0ul);
                vs_alu(g, VS_CNDMASK, res + k, VS_ZERO, VS_ONE, V9X_VCC,
                       0ul);
                vs_alu(g, V9X_VI_VOPC_CMP_LT_F32, V9X_VCC, a, VS_ZERO,
                       VS_ZERO, 0ul);
                vs_alu(g, VS_CNDMASK, res + k, V9X_VI_VGPR(res + k),
                       VS_MINUS_ONE, V9X_VCC, 0ul);
                continue;
            /* crs: channel k is a_i b_j - a_j b_i, i and j the next two
             * of xyz; w is 0, as the reference leaves it. */
            case V9X_SM_OP_CRS:
            {
                v9x_u32 i = (k + 1ul) % 3ul;
                v9x_u32 j = (k + 2ul) % 3ul;

                if (k == 3ul) {
                    vs_copy(g, res + k, VS_ZERO, 0ul);
                    continue;
                }
                vs_alu(g, VS_MUL, work, vs_source(g, inst, 0ul, 0ul, j),
                       vs_source(g, inst, 1ul, 0ul, i), VS_ZERO, 0ul);
                vs_alu(g, V9X_VI_VOP3_MAD_F32, res + k,
                       vs_source(g, inst, 0ul, 0ul, i),
                       vs_source(g, inst, 1ul, 0ul, j),
                       V9X_VI_VGPR(work) | VS_NEGATE, 0ul);
                continue;
            }
            default:
                break;
            }
            switch (inst->op) {
            case V9X_SM_OP_MOV:
                vs_copy(g, res + k, a, 0ul);
                break;
            case V9X_SM_OP_ADD:
                vs_alu(g, VS_ADD, res + k, a, b, VS_ZERO, 0ul);
                break;
            case V9X_SM_OP_SUB:
                vs_alu(g, VS_SUB, res + k, a, b, VS_ZERO, 0ul);
                break;
            case V9X_SM_OP_MUL:
                vs_alu(g, VS_MUL, res + k, a, b, VS_ZERO, 0ul);
                break;
            case V9X_SM_OP_MAD:
                vs_alu(g, V9X_VI_VOP3_MAD_F32, res + k, a, b,
                       vs_source(g, inst, 2ul, 0ul, k), 0ul);
                break;
            case V9X_SM_OP_MIN:
                vs_alu(g, VS_MIN, res + k, a, b, VS_ZERO, 0ul);
                break;
            case V9X_SM_OP_MAX:
                vs_alu(g, VS_MAX, res + k, a, b, VS_ZERO, 0ul);
                break;
            case V9X_SM_OP_SLT:
            case V9X_SM_OP_SGE:
                vs_alu(g, inst->op == V9X_SM_OP_SLT ? V9X_VI_VOPC_CMP_LT_F32
                                                    : V9X_VI_VOPC_CMP_GE_F32,
                       V9X_VCC, a, b, VS_ZERO, 0ul);
                vs_alu(g, VS_CNDMASK, res + k, VS_ZERO, VS_ONE, V9X_VCC,
                       0ul);
                break;
            default:    /* frc */
                vs_alu(g, VS_FRACT, res + k, a, VS_ZERO, VS_ZERO, 0ul);
                break;
            }
        }
        for (k = 0ul; k < 4ul; ++k) {
            vs_write(g, inst, k, V9X_VI_VGPR(res + k));
        }
        return;

    case V9X_SM_OP_DP3:
    case V9X_SM_OP_DP4:
    case V9X_SM_OP_RCP:
    case V9X_SM_OP_RSQ:
    case V9X_SM_OP_EXP:
    case V9X_SM_OP_LOG:
    case V9X_SM_OP_LOGP:
    case V9X_SM_OP_POW:
        switch (inst->op) {
        /* pow: 2^(src1 log2|src0|), the multiply DX9's (0 x -infinity =
         * 0), so 0^0 = 1, 0^+ = 0 and 0^- = +infinity, as the
         * reference. */
        case V9X_SM_OP_POW:
            vs_alu(g, VS_LOG, work, vs_abs(vs_source(g, inst, 0ul, 0ul, 0ul)),
                   VS_ZERO, VS_ZERO, 0ul);
            vs_alu(g, VS_MUL_LEGACY, work, vs_source(g, inst, 1ul, 0ul, 0ul),
                   V9X_VI_VGPR(work), VS_ZERO, 0ul);
            vs_alu(g, VS_EXP, work, V9X_VI_VGPR(work), VS_ZERO, VS_ZERO,
                   0ul);
            break;
        case V9X_SM_OP_DP3:
        case V9X_SM_OP_DP4:
            vs_dot(g, inst, work, 0ul,
                   inst->op == V9X_SM_OP_DP4 ? 4ul : 3ul);
            break;
        case V9X_SM_OP_RCP:
            vs_alu(g, VS_RCP, work, vs_source(g, inst, 0ul, 0ul, 0ul),
                   VS_ZERO, VS_ZERO, 0ul);
            break;
        case V9X_SM_OP_RSQ:
            vs_alu(g, VS_RSQ, work,
                   (vs_source(g, inst, 0ul, 0ul, 0ul) & ~VS_NEGATE) |
                       VS_ABSOLUTE,
                   VS_ZERO, VS_ZERO, 0ul);
            break;
        case V9X_SM_OP_EXP:
            vs_alu(g, VS_EXP, work, vs_source(g, inst, 0ul, 0ul, 0ul),
                   VS_ZERO, VS_ZERO, 0ul);
            break;
        default:    /* log, logp */
            vs_alu(g, VS_LOG, work,
                   (vs_source(g, inst, 0ul, 0ul, 0ul) & ~VS_NEGATE) |
                       VS_ABSOLUTE,
                   VS_ZERO, VS_ZERO, 0ul);
            vs_literal(g, V9X_VI_VOP2_MAX_F32, work, VS_NEG_FLT_MAX);
            break;
        }
        for (k = 0ul; k < 4ul; ++k) {
            vs_write(g, inst, k, V9X_VI_VGPR(work));
        }
        return;

    /* nrm: xyzw times 1/sqrt(x^2 + y^2 + z^2), held to FLT_MAX for a
     * zero length (v_rsq_f32 gives +infinity). */
    case V9X_SM_OP_NRM:
        vs_alu(g, VS_MUL, work, vs_source(g, inst, 0ul, 0ul, 0ul),
               vs_source(g, inst, 0ul, 0ul, 0ul), VS_ZERO, 0ul);
        for (k = 1ul; k < 3ul; ++k) {
            vs_alu(g, V9X_VI_VOP3_MAD_F32, work,
                   vs_source(g, inst, 0ul, 0ul, k),
                   vs_source(g, inst, 0ul, 0ul, k), V9X_VI_VGPR(work), 0ul);
        }
        vs_alu(g, VS_RSQ, work, V9X_VI_VGPR(work), VS_ZERO, VS_ZERO, 0ul);
        vs_literal(g, V9X_VI_VOP2_MIN_F32, work, VS_FLT_MAX);
        for (k = 0ul; k < 4ul; ++k) {
            vs_alu(g, VS_MUL, res + k, vs_source(g, inst, 0ul, 0ul, k),
                   V9X_VI_VGPR(work), VS_ZERO, 0ul);
        }
        for (k = 0ul; k < 4ul; ++k) {
            vs_write(g, inst, k, V9X_VI_VGPR(res + k));
        }
        return;

    /* sincos: x the cosine, y the sine of src0's replicate, in
     * revolutions for GCN; z and w 0, as the reference leaves them. 2.0's
     * two constant sources are not read. */
    case V9X_SM_OP_SINCOS:
        vs_copy(g, work, vs_source(g, inst, 0ul, 0ul, 0ul), 0ul);
        vs_literal(g, V9X_VI_VOP2_MUL_F32, work, VS_INV_TWO_PI);
        vs_alu(g, VS_COS, res, V9X_VI_VGPR(work), VS_ZERO, VS_ZERO, 0ul);
        vs_alu(g, VS_SIN, res + 1ul, V9X_VI_VGPR(work), VS_ZERO, VS_ZERO,
               0ul);
        vs_copy(g, res + 2ul, VS_ZERO, 0ul);
        vs_copy(g, res + 3ul, VS_ZERO, 0ul);
        for (k = 0ul; k < 4ul; ++k) {
            vs_write(g, inst, k, V9X_VI_VGPR(res + k));
        }
        return;

    case V9X_SM_OP_EXPP:
    {
        v9x_u32 a = vs_source(g, inst, 0ul, 0ul, 0ul);

        vs_alu(g, VS_FLOOR, work, a, VS_ZERO, VS_ZERO, 0ul);
        vs_alu(g, VS_EXP, res, V9X_VI_VGPR(work), VS_ZERO, VS_ZERO, 0ul);
        vs_alu(g, VS_SUB, res + 1ul, a, V9X_VI_VGPR(work), VS_ZERO, 0ul);
        vs_alu(g, VS_EXP, res + 2ul, a, VS_ZERO, VS_ZERO, 0ul);
        vs_copy(g, res + 3ul, VS_ONE, 0ul);
        for (k = 0ul; k < 4ul; ++k) {
            vs_write(g, inst, k, V9X_VI_VGPR(res + k));
        }
        return;
    }

    case V9X_SM_OP_LIT:
    {
        v9x_u32 x = vs_source(g, inst, 0ul, 0ul, 0ul);
        v9x_u32 y = vs_source(g, inst, 0ul, 0ul, 1ul);
        v9x_u32 w = vs_source(g, inst, 0ul, 0ul, 3ul);

        /* z: y^power where x > 0 and y > 0, else 0. */
        vs_copy(g, work, w, 0ul);
        vs_literal(g, V9X_VI_VOP2_MIN_F32, work, VS_LIT_LIMIT);
        vs_literal(g, V9X_VI_VOP2_MAX_F32, work, VS_NEG_LIT);
        vs_alu(g, VS_LOG, res + 2ul, y, VS_ZERO, VS_ZERO, 0ul);
        vs_alu(g, VS_MUL_LEGACY, res + 2ul, V9X_VI_VGPR(work),
               V9X_VI_VGPR(res + 2ul), VS_ZERO, 0ul);
        vs_alu(g, VS_EXP, res + 2ul, V9X_VI_VGPR(res + 2ul), VS_ZERO,
               VS_ZERO, 0ul);
        vs_alu(g, VS_MIN, work, x, y, VS_ZERO, 0ul);
        vs_alu(g, V9X_VI_VOPC_CMP_GT_F32, V9X_VCC, V9X_VI_VGPR(work),
               VS_ZERO, VS_ZERO, 0ul);
        vs_alu(g, VS_CNDMASK, res + 2ul, VS_ZERO, V9X_VI_VGPR(res + 2ul),
               V9X_VCC, 0ul);
        /* y: max(x, 0); x and w: 1. */
        vs_alu(g, VS_MAX, res + 1ul, x, VS_ZERO, VS_ZERO, 0ul);
        vs_copy(g, res, VS_ONE, 0ul);
        vs_copy(g, res + 3ul, VS_ONE, 0ul);
        for (k = 0ul; k < 4ul; ++k) {
            vs_write(g, inst, k, V9X_VI_VGPR(res + k));
        }
        return;
    }

    case V9X_SM_OP_DST:
        vs_copy(g, res, VS_ONE, 0ul);
        vs_alu(g, VS_MUL, res + 1ul, vs_source(g, inst, 0ul, 0ul, 1ul),
               vs_source(g, inst, 1ul, 0ul, 1ul), VS_ZERO, 0ul);
        vs_copy(g, res + 2ul, vs_source(g, inst, 0ul, 0ul, 2ul), 0ul);
        vs_copy(g, res + 3ul, vs_source(g, inst, 1ul, 0ul, 3ul), 0ul);
        for (k = 0ul; k < 4ul; ++k) {
            vs_write(g, inst, k, V9X_VI_VGPR(res + k));
        }
        return;

    default:
        if (rows == 0ul) {
            g->unsupported = 1ul;
            return;
        }
        for (k = 0ul; k < rows; ++k) {
            vs_dot(g, inst, res + k, k,
                   inst->op == V9X_SM_OP_M4X4 || inst->op == V9X_SM_OP_M4X3
                       ? 4ul : 3ul);
        }
        for (k = 0ul; k < rows; ++k) {
            vs_write(g, inst, k, V9X_VI_VGPR(res + k));
        }
        return;
    }
}

/* ---- The program --------------------------------------------------- */

/* Whether op is one vs_1_1 has that this translates. */
static int vs_known(v9x_u32 op)
{
    switch (op) {
    case V9X_SM_OP_MOV: case V9X_SM_OP_ADD: case V9X_SM_OP_SUB:
    case V9X_SM_OP_MUL: case V9X_SM_OP_MAD: case V9X_SM_OP_MIN:
    case V9X_SM_OP_MAX: case V9X_SM_OP_SLT: case V9X_SM_OP_SGE:
    case V9X_SM_OP_FRC: case V9X_SM_OP_DP3: case V9X_SM_OP_DP4:
    case V9X_SM_OP_RCP: case V9X_SM_OP_RSQ: case V9X_SM_OP_EXP:
    case V9X_SM_OP_LOG: case V9X_SM_OP_LOGP: case V9X_SM_OP_EXPP:
    case V9X_SM_OP_LIT: case V9X_SM_OP_DST: case V9X_SM_OP_M4X4:
    case V9X_SM_OP_M4X3: case V9X_SM_OP_M3X4: case V9X_SM_OP_M3X3:
    case V9X_SM_OP_M3X2:
    /* 2.0's, flow control unrolled first (v9x_sm_vs_flatten). */
    case V9X_SM_OP_ABS: case V9X_SM_OP_SGN: case V9X_SM_OP_NRM:
    case V9X_SM_OP_POW: case V9X_SM_OP_CRS: case V9X_SM_OP_LRP:
    case V9X_SM_OP_SINCOS: case V9X_SM_OP_MOVA:
        return 1;
    default:
        return 0;
    }
}

/* A quad of VGPRs set to (x y z w), each an inline operand. */
static void vs_fill(VS_GEN *g, v9x_u32 at, v9x_u32 x, v9x_u32 y, v9x_u32 z,
                    v9x_u32 w)
{
    vs_put(g, v9x_vi_vop1(V9X_VI_VOP1_MOV_B32, at, x));
    vs_put(g, v9x_vi_vop1(V9X_VI_VOP1_MOV_B32, at + 1ul, y));
    vs_put(g, v9x_vi_vop1(V9X_VI_VOP1_MOV_B32, at + 2ul, z));
    vs_put(g, v9x_vi_vop1(V9X_VI_VOP1_MOV_B32, at + 3ul, w));
}

/*
 * Point mode, after the program (vi_vs.h): v0's corner, bit 0 right and
 * bit 1 bottom, places this vertex at its corner of the point's square.
 * The size, oPts or the default, held to min then max, is the square's
 * side in pixels; half of it is size / viewport width in clip x (the
 * viewport maps 2 units to its width), times W, rightward for a right
 * corner; clip y is up, so a bottom corner moves down. With sprites,
 * every oT# takes (u, v) = (right, bottom) as 0 or 1.
 */
static void vs_point(VS_GEN *g, v9x_u32 sprite)
{
    v9x_u32 res = g->result;
    v9x_u32 size = g->work;
    v9x_u32 n;

    if (g->pos == VS_NONE) {
        return;
    }
    if (g->pts != VS_NONE) {
        vs_copy(g, size, V9X_VI_VGPR(g->pts), 0ul);
    } else {
        vs_put(g, v9x_vi_vop1(V9X_VI_VOP1_MOV_B32, size, VS_POINT_SIZE));
    }
    vs_alu(g, VS_MAX, size, V9X_VI_VGPR(size), VS_POINT_MIN, VS_ZERO, 0ul);
    vs_alu(g, VS_MIN, size, V9X_VI_VGPR(size), VS_POINT_MAX, VS_ZERO, 0ul);

    /* u = v0 & 1 and v = (v0 & 2) / 2, as floats. */
    vs_alu(g, VS_AND, res, VS_INT_1, V9X_VI_VGPR(VS_INDEX_VGPR), VS_ZERO,
           0ul);
    vs_alu(g, VS_UBYTE0, res, V9X_VI_VGPR(res), VS_ZERO, VS_ZERO, 0ul);
    vs_alu(g, VS_AND, res + 1ul, VS_INT_2, V9X_VI_VGPR(VS_INDEX_VGPR),
           VS_ZERO, 0ul);
    vs_alu(g, VS_UBYTE0, res + 1ul, V9X_VI_VGPR(res + 1ul), VS_ZERO,
           VS_ZERO, 0ul);
    vs_alu(g, VS_MUL, res + 1ul, V9X_VI_VGPR(res + 1ul), VS_HALF, VS_ZERO,
           0ul);

    /* x += (2u - 1) size sx W; y += (1 - 2v) size sy W. */
    vs_alu(g, V9X_VI_VOP3_MAD_F32, res + 2ul, V9X_VI_VGPR(res), VS_TWO,
           VS_MINUS_ONE, 0ul);
    vs_alu(g, VS_MUL, res + 2ul, V9X_VI_VGPR(res + 2ul), V9X_VI_VGPR(size),
           VS_ZERO, 0ul);
    vs_alu(g, VS_MUL, res + 2ul, V9X_VI_VGPR(res + 2ul), VS_POINT_SX,
           VS_ZERO, 0ul);
    vs_alu(g, V9X_VI_VOP3_MAD_F32, g->pos, V9X_VI_VGPR(res + 2ul),
           V9X_VI_VGPR(g->pos + 3ul), V9X_VI_VGPR(g->pos), 0ul);
    vs_alu(g, V9X_VI_VOP3_MAD_F32, res + 3ul, V9X_VI_VGPR(res + 1ul),
           VS_TWO | VS_NEGATE, VS_ONE, 0ul);
    vs_alu(g, VS_MUL, res + 3ul, V9X_VI_VGPR(res + 3ul), V9X_VI_VGPR(size),
           VS_ZERO, 0ul);
    vs_alu(g, VS_MUL, res + 3ul, V9X_VI_VGPR(res + 3ul), VS_POINT_SY,
           VS_ZERO, 0ul);
    vs_alu(g, V9X_VI_VOP3_MAD_F32, g->pos + 1ul, V9X_VI_VGPR(res + 3ul),
           V9X_VI_VGPR(g->pos + 3ul), V9X_VI_VGPR(g->pos + 1ul), 0ul);

    if (!sprite) {
        return;
    }
    for (n = 0ul; n < VS_OUT_TEX; ++n) {
        if (g->t[n] == VS_NONE) {
            continue;
        }
        vs_copy(g, g->t[n], V9X_VI_VGPR(res), 0ul);
        vs_copy(g, g->t[n] + 1ul, V9X_VI_VGPR(res + 1ul), 0ul);
    }
}

/*
 * Table fog, after the program (vi_vs.h): the fog quad's x from the
 * position. A vertex at or behind the eye has no z / W; dividing by the
 * least W instead leaves it far in front of the near plane, so the part
 * of the triangle that is drawn runs from no fog there.
 */
static void vs_table_fog(VS_GEN *g, v9x_u32 fog)
{
    v9x_u32 res = g->result;
    v9x_u32 depth;

    if (g->pos == VS_NONE) {
        return;
    }
    if ((fog & V9X_VI_VS_FOG_W) != 0ul) {
        depth = V9X_VI_VGPR(g->pos + 3ul);
    } else {
        vs_copy(g, res, V9X_VI_VGPR(g->pos + 3ul), 0ul);
        vs_literal(g, V9X_VI_VOP2_MAX_F32, res, VS_FOG_W_MIN);
        vs_alu(g, VS_RCP, res, V9X_VI_VGPR(res), VS_ZERO, VS_ZERO, 0ul);
        vs_alu(g, VS_MUL, res, V9X_VI_VGPR(g->pos + 2ul),
               V9X_VI_VGPR(res), VS_ZERO, 0ul);
        depth = V9X_VI_VGPR(res);
    }
    vs_alu(g, V9X_VI_VOP3_MAD_F32, res, depth, VS_FOG_B, VS_FOG_A, 0ul);
    if ((fog & V9X_VI_VS_FOG_MODE) == V9X_VI_VS_FOG_EXP2) {
        vs_alu(g, VS_MUL, res, V9X_VI_VGPR(res) | VS_NEGATE,
               V9X_VI_VGPR(res), VS_ZERO, 0ul);
    }
    if ((fog & V9X_VI_VS_FOG_MODE) != V9X_VI_VS_FOG_LINEAR) {
        vs_alu(g, VS_EXP, res, V9X_VI_VGPR(res), VS_ZERO, VS_ZERO, 0ul);
    }
    vs_copy(g, g->fog, V9X_VI_VGPR(res), V9X_VI_CLAMP);
}

/*
 * What the rasterizer takes of a shader before 3.0: oD0, oD1 and oFog held
 * to 0..1 (V9XD9's SwvsRange rows: Direct3D's own vertex processing holds
 * the colours so). The parameters are interpolated as they are exported
 * and no pixel shader clamps its v#, so it is done here: 3DMark03's Mother
 * Nature adds an oD0 of about -13 to a rock's textures, which drew it
 * black. table_fog says the factor is vs_table_fog's, held already. Once
 * at the end, not at each write: a program may write an output in pieces,
 * and cannot read one.
 */
static void vs_output_range(VS_GEN *g, int table_fog)
{
    v9x_u32 n;
    v9x_u32 k;

    for (n = 0ul; n < 2ul; ++n) {
        if (g->d[n] == VS_NONE) {
            continue;
        }
        for (k = 0ul; k < 4ul; ++k) {
            vs_copy(g, g->d[n] + k, V9X_VI_VGPR(g->d[n] + k), V9X_VI_CLAMP);
        }
    }
    if (g->fog != VS_NONE && !table_fog) {
        vs_copy(g, g->fog, V9X_VI_VGPR(g->fog), V9X_VI_CLAMP);
    }
}

static void vs_export(VS_GEN *g, v9x_u32 target, int done, v9x_u32 v)
{
    v9x_u32 w[2];

    (void)v9x_vi_exp(target, done, 0, v, v + 1ul, v + 2ul, v + 3ul, w);
    vs_put2(g, w);
}

v9x_status v9x_vi_vs_build(v9x_u32 *words, v9x_u32 capacity,
                           const V9X_SM_PROGRAM *program,
                           const struct v9x_vi_vs_desc *desc,
                           struct v9x_vi_vs_info *info)
{
    static VS_GEN gen;
    VS_GEN *g = &gen;
    v9x_u32 written = 0ul;      /* bit: pos 0, fog 1, pts 2, d 3-4, t 5- */
    v9x_u32 inputs = 0ul;
    v9x_u32 temps = 0ul;
    v9x_u32 slot = 0ul;
    v9x_u32 i;
    v9x_u32 s;
    v9x_u32 n;

    if (words == 0 || program == 0 || desc == 0 || info == 0 ||
        program->pixel != 0u ||
        (program->major != 1u && program->major != 2u)) {
        return V9X_STATUS_UNSUPPORTED;
    }
    for (i = 0ul; i < sizeof(gen); ++i) {
        ((v9x_u8 *)&gen)[i] = 0u;
    }
    g->words = words;
    g->capacity = capacity;
    g->desc = desc;

    /* What the program reads and writes. */
    for (i = 0ul; i < program->count; ++i) {
        const V9X_SM_INST *inst = &program->inst[i];

        switch (inst->op) {
        case V9X_SM_OP_DCL:
        case V9X_SM_OP_DEF:
        case V9X_SM_OP_DEFI:
        case V9X_SM_OP_DEFB:
        case V9X_SM_OP_NOP:
        case V9X_SM_OP_COMMENT:
        case V9X_SM_OP_END:
            continue;
        default:
            break;
        }
        /* Flow control, and anything still relative to aL, is the
         * unroller's to remove first. */
        if (inst->src[0].rel_file == V9X_SM_FILE_LOOP ||
            inst->src[1].rel_file == V9X_SM_FILE_LOOP ||
            inst->src[2].rel_file == V9X_SM_FILE_LOOP) {
            return V9X_STATUS_UNSUPPORTED;
        }
        if (!vs_known(inst->op) ||
            (inst->flags & V9X_SM_INST_PREDICATED) != 0u) {
            return V9X_STATUS_UNSUPPORTED;
        }
        for (s = 0ul; s < inst->sources && s < 3ul; ++s) {
            const V9X_SM_REG *reg = &inst->src[s];
            v9x_u32 rows = s == 1ul && vs_rows(inst->op) != 0ul
                               ? vs_rows(inst->op) : 1ul;

            for (n = 0ul; n < rows; ++n) {
                v9x_u32 index = (v9x_u32)reg->index + n;

                if (reg->file == V9X_SM_FILE_INPUT &&
                    index < V9X_VI_VS_INPUTS) {
                    inputs |= 1ul << index;
                } else if (reg->file == V9X_SM_FILE_TEMP &&
                           index < VS_TEMPS) {
                    temps |= 1ul << index;
                }
            }
            if (reg->rel != 0u) {
                g->relative = 1ul;
            }
        }
        switch (inst->dst.file) {
        case V9X_SM_FILE_TEMP:
            if (inst->dst.index < VS_TEMPS) {
                temps |= 1ul << inst->dst.index;
            }
            break;
        case V9X_SM_FILE_RASTOUT:
            if (inst->dst.index <= VS_RAST_PTS) {
                written |= 1ul << inst->dst.index;
            }
            break;
        case V9X_SM_FILE_ATTROUT:
            if (inst->dst.index < 2u) {
                written |= 8ul << inst->dst.index;
            }
            break;
        case V9X_SM_FILE_OUTPUT:
            if (inst->dst.index < VS_OUT_TEX) {
                written |= 32ul << inst->dst.index;
            }
            break;
        case V9X_SM_FILE_ADDR:
            g->relative = 1ul;
            break;
        default:
            return V9X_STATUS_UNSUPPORTED;
        }
    }
    for (n = 0ul; n < V9X_VI_VS_INPUTS; ++n) {
        if ((inputs & (1ul << n)) != 0ul &&
            (desc->defaulted & (1ul << n)) == 0ul &&
            desc->offset[n] > VS_OFFSET_MAX) {
            return V9X_STATUS_UNSUPPORTED;
        }
    }

    /* Sprites replace every oT#'s u and v, written or not. */
    if ((desc->points & V9X_VI_VS_SPRITE) != 0ul) {
        written |= 0xfful << 5;
    }
    /* Table fog takes oFog's quad, written or not. */
    if (desc->fog != 0ul) {
        written |= 1ul << VS_RAST_FOG;
    }

    /* The VGPRs, in the order the header gives. */
    g->vgprs = VS_INDEX_VGPR + 1ul;
    g->fetch_index = desc->points != 0ul ? vs_alloc(g, 1ul) : VS_INDEX_VGPR;
    for (n = 0ul; n < V9X_VI_VS_INPUTS; ++n) {
        g->input[n] = (inputs & (1ul << n)) != 0ul ? vs_alloc(g, 4ul)
                                                   : VS_NONE;
    }
    for (n = 0ul; n < VS_TEMPS; ++n) {
        g->temp[n] = (temps & (1ul << n)) != 0ul ? vs_alloc(g, 4ul)
                                                 : VS_NONE;
    }
    g->white = VS_NONE;
    g->pos = (written & 1ul) != 0ul ? vs_alloc(g, 4ul) : VS_NONE;
    g->fog = (written & 2ul) != 0ul ? vs_alloc(g, 4ul) : VS_NONE;
    g->pts = (written & 4ul) != 0ul ? vs_alloc(g, 1ul) : VS_NONE;
    for (n = 0ul; n < 2ul; ++n) {
        g->d[n] = (written & (8ul << n)) != 0ul ? vs_alloc(g, 4ul) : VS_NONE;
    }
    for (n = 0ul; n < VS_OUT_TEX; ++n) {
        g->t[n] = (written & (32ul << n)) != 0ul ? vs_alloc(g, 4ul)
                                                 : VS_NONE;
    }
    g->a0 = g->relative != 0ul ? vs_alloc(g, 4ul) : VS_NONE;
    g->result = vs_alloc(g, 4ul);
    g->work = vs_alloc(g, 2ul);
    g->bus = vs_alloc(g, 2ul);
    g->rel = g->relative != 0ul ? vs_alloc(g, 24ul) : VS_NONE;
    g->white = vs_alloc(g, 4ul);
    g->w1 = vs_alloc(g, 4ul);
    g->zero = vs_alloc(g, 4ul);
    g->fog1 = vs_alloc(g, 4ul);
    for (n = 0ul; n < VS_WINDOWS; ++n) {
        g->holds[n] = VS_NONE;
    }

    /* Point mode: the vertex is v0 >> 3. The point's figures and table
     * fog's (the table's entries 17 and 18) in s80-s87. */
    if (desc->points != 0ul) {
        vs_alu(g, VS_LSHRREV, g->fetch_index, VS_INT_3,
               V9X_VI_VGPR(VS_INDEX_VGPR), VS_ZERO, 0ul);
    }
    if (desc->points != 0ul || desc->fog != 0ul) {
        v9x_u32 w[2];

        if (v9x_vi_s_load(8ul, VS_S_POINT, VS_S_TABLE,
                          VS_ENTRY_BYTES * V9X_VI_VS_TABLE_POINT, w) == 0ul) {
            return V9X_STATUS_UNSUPPORTED;
        }
        vs_put2(g, w);
    }

    /* The inputs: each V# (two SGPR slots in turn, each load waited for),
     * then its format load; the constants' V#. */
    for (n = 0ul; n < V9X_VI_VS_INPUTS; ++n) {
        v9x_u32 sharp = VS_S_SHARP + 4ul * slot;
        v9x_u32 w[2];

        if (g->input[n] == VS_NONE) {
            continue;
        }
        /* No element: (0, 0, 0, 1), not fetched (vi_vs.h). */
        if ((desc->defaulted & (1ul << n)) != 0ul) {
            vs_fill(g, g->input[n], VS_ZERO, VS_ZERO, VS_ZERO, VS_ONE);
            continue;
        }
        if (v9x_vi_s_load(4ul, sharp, VS_S_TABLE, VS_ENTRY_BYTES * n, w) ==
            0ul) {
            return V9X_STATUS_UNSUPPORTED;
        }
        vs_put2(g, w);
        vs_put(g, v9x_vi_s_waitcnt(VS_WAIT_LGKM));
        vs_put(g, VS_MUBUF | (VS_LOAD_XYZW << VS_MUBUF_OP) | VS_IDXEN |
                  (desc->offset[n] & VS_OFFSET_MAX));
        vs_put(g, VS_SOFFSET_0 | ((sharp / 4ul) << 16) |
                  (g->input[n] << 8) | g->fetch_index);
        slot ^= 1ul;
    }
    if (g->relative != 0ul) {
        v9x_u32 w[2];

        if (v9x_vi_s_load(4ul, VS_S_CONST, VS_S_TABLE,
                          VS_ENTRY_BYTES * V9X_VI_VS_TABLE_CONST_SHARP,
                          w) == 0ul) {
            return V9X_STATUS_UNSUPPORTED;
        }
        vs_put2(g, w);
        for (n = 0ul; n < 4ul; ++n) {
            vs_put(g, v9x_vi_vop1(V9X_VI_VOP1_MOV_B32, g->a0 + n, VS_ZERO));
        }
    }

    /* The defaults, and each written output's starting value (the
     * reference's, shader9.h). */
    vs_fill(g, g->white, VS_ONE, VS_ONE, VS_ONE, VS_ONE);
    vs_fill(g, g->w1, VS_ZERO, VS_ZERO, VS_ZERO, VS_ONE);
    vs_fill(g, g->zero, VS_ZERO, VS_ZERO, VS_ZERO, VS_ZERO);
    vs_fill(g, g->fog1, VS_ONE, VS_ZERO, VS_ZERO, VS_ZERO);
    if (g->pos != VS_NONE) {
        vs_fill(g, g->pos, VS_ZERO, VS_ZERO, VS_ZERO, VS_ZERO);
    }
    if (g->fog != VS_NONE) {
        vs_fill(g, g->fog, VS_ONE, VS_ZERO, VS_ZERO, VS_ZERO);
    }
    if (g->d[0] != VS_NONE) {
        vs_fill(g, g->d[0], VS_ONE, VS_ONE, VS_ONE, VS_ONE);
    }
    if (g->d[1] != VS_NONE) {
        vs_fill(g, g->d[1], VS_ZERO, VS_ZERO, VS_ZERO, VS_ZERO);
    }
    for (n = 0ul; n < VS_OUT_TEX; ++n) {
        if (g->t[n] != VS_NONE) {
            vs_fill(g, g->t[n], VS_ZERO, VS_ZERO, VS_ZERO, VS_ONE);
        }
    }
    vs_put(g, v9x_vi_s_waitcnt(VS_WAIT_ALL));

    for (i = 0ul; i < program->count && g->unsupported == 0ul; ++i) {
        const V9X_SM_INST *inst = &program->inst[i];

        if (inst->op == V9X_SM_OP_DCL || inst->op == V9X_SM_OP_DEF ||
            inst->op == V9X_SM_OP_DEFI || inst->op == V9X_SM_OP_DEFB ||
            inst->op == V9X_SM_OP_NOP || inst->op == V9X_SM_OP_COMMENT ||
            inst->op == V9X_SM_OP_END) {
            continue;
        }
        vs_instruction(g, inst);
    }
    if (g->unsupported != 0ul) {
        return V9X_STATUS_UNSUPPORTED;
    }
    if (desc->points != 0ul) {
        /* The SGPR loads made before the inputs: waited for by the
         * inputs' own waits, or the last one before the defaults. */
        vs_point(g, desc->points & V9X_VI_VS_SPRITE);
    }
    if (desc->fog != 0ul) {
        vs_table_fog(g, desc->fog);
    }
    vs_output_range(g, desc->fog != 0ul);

    /* The wide vertex's parameters, then the position, done. */
    vs_export(g, V9X_VI_EXP_PARAM0, 0,
              g->d[0] != VS_NONE ? g->d[0] : g->white);
    vs_export(g, V9X_VI_EXP_PARAM0 + 1ul, 0,
              g->d[1] != VS_NONE ? g->d[1] : g->zero);
    for (n = 0ul; n < VS_OUT_TEX; ++n) {
        vs_export(g, V9X_VI_EXP_PARAM0 + 2ul + n, 0,
                  g->t[n] != VS_NONE ? g->t[n] : g->w1);
    }
    vs_export(g, V9X_VI_EXP_PARAM0 + 10ul, 0,
              g->fog != VS_NONE ? g->fog : g->fog1);
    vs_export(g, V9X_VI_EXP_POS0, 1,
              g->pos != VS_NONE ? g->pos : g->zero);
    vs_put(g, V9X_VI_S_ENDPGM);

    if (g->count > capacity) {
        return V9X_STATUS_INSUFFICIENT_MEMORY;
    }
    info->words = g->count;
    info->vgprs = g->vgprs;
    info->sgprs = VS_SGPRS +
                  (desc->points != 0ul || desc->fog != 0ul
                       ? VS_POINT_SGPRS : 0ul);
    info->inputs = inputs & ~desc->defaulted;
    info->relative = g->relative;
    info->constants = g->relative != 0ul ? V9X_VI_VS_CONSTANTS
                                         : g->constants;
    return V9X_STATUS_OK;
}

void v9x_vi_vs_constants(const V9X_SM_PROGRAM *program, const float (*c)[4],
                         v9x_u32 c_count, v9x_u32 *table, v9x_u32 count)
{
    const v9x_u32 *from = (const v9x_u32 *)c;
    v9x_u32 given = c == 0 ? 0ul : 4ul * (c_count < count ? c_count : count);
    v9x_u32 i;
    v9x_u32 k;

    if (table == 0) {
        return;
    }
    /* As bits: a float load and store for each is slower, and may change
     * a NaN's. */
    for (i = 0ul; i < given; ++i) {
        table[i] = from[i];
    }
    for (; i < 4ul * count; ++i) {
        table[i] = 0ul;
    }
    if (program == 0) {
        return;
    }
    for (i = 0ul; i < program->count; ++i) {
        const V9X_SM_INST *inst = &program->inst[i];

        if (inst->op != V9X_SM_OP_DEF || inst->dst.index >= count) {
            continue;
        }
        for (k = 0ul; k < 4ul; ++k) {
            table[4ul * inst->dst.index + k] = inst->imm[k];
        }
    }
}
