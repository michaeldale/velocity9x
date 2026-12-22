/*
 * Pixel shader 2.0 as GCN 3 pixel shaders. See velocity9x\vi_ps20.h for
 * what the program expects.
 *
 * The rules are the reference interpreter's (d3d_shader9_ref.c), which
 * keeps the instructions' documented special cases (docs\specifications\
 * ddi9-on-win9x.md section 6). Where GCN's instruction differs from the
 * rule, the lowering adds what the rule needs:
 *
 *   rsq      v_rsq_f32 of |x| (input modifier ABS).
 *   log      v_log_f32 of |x|, then v_max_f32 with -FLT_MAX: v_log_f32
 *            gives -infinity for 0, the rule -FLT_MAX.
 *   pow      2^(src1 log2|src0|) with v_mul_legacy_f32, DX9's multiply,
 *            so 0^0 = 2^(0 x -inf) = 1 where IEEE would give NaN; 0 to a
 *            positive power is 2^-inf = 0, to a negative one +infinity.
 *   nrm      v_rsq_f32 of the dot product, then v_min_f32 with FLT_MAX: a
 *            zero vector gives 0 x FLT_MAX = 0 in x y z and w FLT_MAX,
 *            never NaN.
 *   sincos   v_sin_f32 and v_cos_f32 take revolutions (GCN 3 ISA guide),
 *            so the angle is multiplied by 1 / 2 pi first.
 *   rcp      v_rcp_f32 gives +infinity for +0, as the rule; for -0 it
 *            gives -infinity where the interpreter gives +infinity (the
 *            page states no sign). Not reconciled.
 *
 * Each channel is its own VOP3 instruction: negation and |x| are VOP3's
 * input modifiers, _sat its CLAMP. A channel is written straight to its
 * destination unless the destination is also one of the instruction's
 * sources; then every channel is computed into result VGPRs first and
 * moved after, so later channels read what was there before. Scalar
 * results (dp3, rcp, ...) are computed once and copied to each channel.
 * Channels an instruction does not compute (crs's w, a matrix form's rows
 * past its last, sincos's z and w) are written 0 where the mask names
 * them, as the interpreter does; a valid 2.0 shader names none.
 *
 * The shader's constants are SGPRs, loaded from the constant table with
 * s_load, only the ones read. A VALU instruction on GCN 1 to 3 reads at
 * most one SGPR (the constant bus; VCC counts, the same SGPR twice counts
 * once), so v9x_vi_ps20_alu moves any second scalar source into a VGPR
 * first: mad r0, c2, c5, c7 still translates. VOP3 takes no literal on
 * GCN 3, so FLT_MAX and 1 / 2 pi are VOP2 literals.
 *
 * The program runs in whole-quad mode, as vi_ps11's, so the samplers'
 * implicit derivatives see whole quads; the pixels' own EXEC comes back
 * before the kill and the export. texkill folds the register's x, y and
 * z into a running minimum (from 0), tested once at the end: a kill
 * changes no value, so this is the interpreter's rule.
 *
 * VGPRs:
 *
 *   v0:v1       i and j; after the interpolation, the packed export
 *   v2-v5       oC0
 *   v6-v53      r0-r11
 *   v54-v85     t0-t7
 *   v86-v93     v0, v1
 *   v94-v97     an instruction's result channels, when its destination
 *               is also a source
 *   v98         an intermediate (a dot product, lrp's src1 - src2, a
 *               scalar result, texldp's 1 / w)
 *   v99         nrm's scale, sincos's angle in revolutions
 *   v100-v103   a sample's address (texldb's bias first)
 *   v104-v107   a sample's result
 *   v108, v109  scalar sources moved off the constant bus
 *   v110-v112   a cube's sc, tc and ma
 *   v113        the kill minimum
 *   v114        oDepth
 *   v115        the fog factor
 *   v116-v119   1.x source modifiers' results, used in turn
 *   v120, v121  1.1-1.3's texm3x pad rows
 *
 * 1.1-1.3's r0-r1 and texture registers t0-t3 are r0-r5's VGPRs.
 *
 * SGPRs: s0:s1 the table, s2 PRIM_MASK, s4:s5 the constant table (s0:s1
 * plus CONST_TABLE dwords), s6:s7 the pixels' EXEC, then from s8 in
 * fours (the alignment s_load_dwordx4/x8 and image_sample's T# and S#
 * need) the fog colour, the
 * constants read, and the samplers' descriptors, twelve SGPRs a sampler.
 * What does not fit is loaded into windows (v9x_vi_ps20_place): a
 * sampler's before the lookup that needs it unless a window already holds
 * it, the oldest replaced; a constant's before each instruction that reads
 * it, the least recently needed replaced, never one the same instruction
 * reads.
 */
#include "velocity9x/vi_ps20.h"
#include "velocity9x/vi_shader.h"

#define V9X_VI_PS20_R_OC       2ul
#define V9X_VI_PS20_R_TEMP     6ul
#define V9X_VI_PS20_R_TEX      54ul
#define V9X_VI_PS20_R_COLOR    86ul
#define V9X_VI_PS20_R_RESULT   94ul
#define V9X_VI_PS20_R_WORK     98ul
#define V9X_VI_PS20_R_SCALE    99ul
#define V9X_VI_PS20_R_ADDR     100ul
#define V9X_VI_PS20_R_TEXEL    104ul
#define V9X_VI_PS20_R_BUS      108ul
#define V9X_VI_PS20_R_CUBE_SC  110ul
#define V9X_VI_PS20_R_CUBE_TC  111ul
#define V9X_VI_PS20_R_CUBE_MA  112ul
#define V9X_VI_PS20_R_KILL     113ul
#define V9X_VI_PS20_R_DEPTH    114ul
#define V9X_VI_PS20_R_FOG      115ul
#define V9X_VI_PS20_R_MOD      116ul    /* four, used in turn */
#define V9X_VI_PS20_MOD_SLOTS  4ul
#define V9X_VI_PS20_R_PAD      120ul    /* 1.1-1.3: two texm3x pad rows */
#define V9X_VI_PS20_R_PRED     122ul    /* 3.0: p0 x y z w, 1.0 or 0.0 */
/* 3.0: vPos x y in 1.x's pad rows, which 3.0 has no use for, and vFace
 * past p0 (V9X_VI_PS20_VGPRS). */
#define V9X_VI_PS20_R_POS      V9X_VI_PS20_R_PAD
#define V9X_VI_PS20_R_FACE     126ul
/* 3.0: r12-r31 from the first VGPR past the fixed ones (vi_ps20.h). */
#define V9X_VI_PS20_R_TEMP_HIGH V9X_VI_PS20_VGPRS
/* The misc file's registers (ps_3_0 registers page): vPos 0, vFace 1. */
#define V9X_VI_PS20_MISC_POSITION 0u
#define V9X_VI_PS20_MISC_FACE     1u
/* The SPI's first input VGPR after PERSP_CENTER's i and j. */
#define V9X_VI_PS20_SPI_EXTRA  2ul

#define V9X_VI_PS20_S_DESC     0ul
#define V9X_VI_PS20_S_PRIM     2ul
#define V9X_VI_PS20_S_CONST    4ul      /* computed from s0:s1 */
#define V9X_VI_PS20_S_EXEC     6ul
#define V9X_VI_PS20_S_FIRST    8ul
/* SGPRs a GCN 3 wave may use beside VCC, as vi_ps11's budget. */
#define V9X_VI_PS20_S_LIMIT    96ul
/* A sampler's T# (eight) and S# (four). */
#define V9X_VI_PS20_S_SAMPLER  12ul
#define V9X_VI_PS20_WINDOWS    8ul
/* Constant windows: at most the 88 SGPRs' 22, at least the five one
 * instruction can read (m4x4's four rows and a constant src0). */
#define V9X_VI_PS20_CONST_WINDOWS 22ul
#define V9X_VI_PS20_CONST_LEAST   5ul

/* ps_2_0's temporaries, colours and texture coordinates (um\d3dhal.h). */
#define V9X_VI_PS20_TEMPS      12ul
#define V9X_VI_PS20_COLORS     2ul
#define V9X_VI_PS20_TEXCOORDS  8ul
/* ps_1_4's (ps_1_4 registers page): r0-r5, c0-c7, t0-t5; texdepth reads
 * r5. */
#define V9X_VI_PS20_TEMPS14    6ul
#define V9X_VI_PS20_CONSTS14   8ul
#define V9X_VI_PS20_DEPTH_TEMP 5ul
/* ps_1_1-1_3's r0-r1 and texture registers t0-t3 (registers page); the
 * texture registers are kept in the temporaries' slots 2-5. */
#define V9X_VI_PS20_TEMPS11    2ul
#define V9X_VI_PS20_TREG_SLOT  2ul
/* ps_3_0's input registers v0-v9 (registers page); this slice takes
 * those declared COLOR0-1 or TEXCOORD0-7, the parameters the vertex
 * carries. D3DDECLUSAGE values (umd3d9types.h). */
#define V9X_VI_PS20_INPUTS30   10ul
#define V9X_VI_PS20_USAGE_TEXCOORD 5ul
#define V9X_VI_PS20_USAGE_COLOR    10ul
/* 3.0 flow control (slice 5b): the deepest nesting the flow-control page
 * allows (24 dynamic, 4 loops, 4 calls), the SGPRs an if (its saved
 * EXEC) and a loop (saved EXEC, broken lanes, counter, kept even) take,
 * and the most the table's SGPRs give up for them. */
#define V9X_VI_PS20_NEST       32ul
#define V9X_VI_PS20_CALLS      4ul
#define V9X_VI_PS20_IF_SGPRS   2ul
#define V9X_VI_PS20_LOOP_SGPRS 6ul
#define V9X_VI_PS20_AL_SGPR    5ul      /* a loop's aL, after count */
#define V9X_VI_PS20_FLOW_SGPRS 48ul
#define V9X_VI_PS20_KIND_IF    1ul
#define V9X_VI_PS20_KIND_LOOP  2ul

/* The float inline constants. */
#define V9X_VI_PS20_ZERO       0x80ul
#define V9X_VI_PS20_HALF       0xf0ul
#define V9X_VI_PS20_NEG_HALF   0xf1ul
#define V9X_VI_PS20_ONE        0xf2ul
#define V9X_VI_PS20_NEG_ONE    0xf3ul
#define V9X_VI_PS20_TWO        0xf4ul
#define V9X_VI_PS20_SIGN_BIT   0x80000000ul
#define V9X_VI_PS20_FLOAT_ONE  0x3f800000ul

/* An operand: a 9-bit source field, and the input modifiers it takes. */
#define V9X_VI_PS20_FIELD      0x1fful
#define V9X_VI_PS20_NEGATE     0x10000ul
#define V9X_VI_PS20_ABSOLUTE   0x20000ul

/* Literals: FLT_MAX, -FLT_MAX and 1 / 2 pi as float bits. */
#define V9X_VI_PS20_FLT_MAX     0x7f7ffffful
#define V9X_VI_PS20_NEG_FLT_MAX 0xff7ffffful
#define V9X_VI_PS20_INV_TWO_PI  0x3e22f983ul

#define V9X_VI_PS20_ADD     V9X_VI_VOP3_FROM_VOP2(V9X_VI_VOP2_ADD_F32)
#define V9X_VI_PS20_SUB     V9X_VI_VOP3_FROM_VOP2(V9X_VI_VOP2_SUB_F32)
#define V9X_VI_PS20_MUL     V9X_VI_VOP3_FROM_VOP2(V9X_VI_VOP2_MUL_F32)
#define V9X_VI_PS20_MUL_LEGACY \
    V9X_VI_VOP3_FROM_VOP2(V9X_VI_VOP2_MUL_LEGACY_F32)
#define V9X_VI_PS20_MIN     V9X_VI_VOP3_FROM_VOP2(V9X_VI_VOP2_MIN_F32)
#define V9X_VI_PS20_MAX     V9X_VI_VOP3_FROM_VOP2(V9X_VI_VOP2_MAX_F32)
#define V9X_VI_PS20_CNDMASK V9X_VI_VOP3_FROM_VOP2(V9X_VI_VOP2_CNDMASK_B32)
#define V9X_VI_PS20_RCP     V9X_VI_VOP3_FROM_VOP1(V9X_VI_VOP1_RCP_F32)
#define V9X_VI_PS20_RSQ     V9X_VI_VOP3_FROM_VOP1(V9X_VI_VOP1_RSQ_F32)
#define V9X_VI_PS20_EXP     V9X_VI_VOP3_FROM_VOP1(V9X_VI_VOP1_EXP_F32)
#define V9X_VI_PS20_LOG     V9X_VI_VOP3_FROM_VOP1(V9X_VI_VOP1_LOG_F32)
#define V9X_VI_PS20_SIN     V9X_VI_VOP3_FROM_VOP1(V9X_VI_VOP1_SIN_F32)
#define V9X_VI_PS20_COS     V9X_VI_VOP3_FROM_VOP1(V9X_VI_VOP1_COS_F32)
#define V9X_VI_PS20_FRACT   V9X_VI_VOP3_FROM_VOP1(V9X_VI_VOP1_FRACT_F32)

/* dcl's sampler types (imm[2]) and texld's image TYPEs. */
#define V9X_VI_PS20_DCL_2D     2ul
#define V9X_VI_PS20_DCL_CUBE   3ul
/* A volume (slice 5f5): three coordinates as they stand, the T# 3D. */
#define V9X_VI_PS20_DCL_VOLUME 4ul
#define V9X_VI_PS20_DMASK_RGBA 0xful
#define V9X_VI_PS20_IDENTITY   0xe4ul   /* the swizzle .xyzw */
#define V9X_VI_PS20_NONE       0xfffffffful

typedef struct v9x_vi_ps20_gen {
    v9x_u32 *words;
    v9x_u32 capacity;
    v9x_u32 count;
    v9x_u32 overflow;
    v9x_u32 unsupported;
    const V9X_SM_PROGRAM *program;
    /* Where each loaded block starts (an SGPR), V9X_VI_PS20_NONE if it
     * is not loaded. */
    v9x_u32 s_const[V9X_VI_PS20_CONSTANTS];
    v9x_u32 s_sampler[V9X_VI_PS20_SAMPLERS];
    v9x_u32 s_fog;
    v9x_u32 s_next;
    /* The descriptor windows, when the samplers do not all fit: how many,
     * where the first starts, which sampler each holds, the next to
     * replace. */
    v9x_u32 windows;
    v9x_u32 window_first;
    v9x_u32 window_holds[V9X_VI_PS20_WINDOWS];
    v9x_u32 window_next;
    v9x_u32 sampler_type[V9X_VI_PS20_SAMPLERS];
    v9x_u32 unbound;        /* desc->unbound: lookups read (0, 0, 0, 1) */
    /* The constant windows, when the constants do not all fit: how many,
     * where the first starts, which constant each holds, and when each
     * was last needed (the instruction's stamp). */
    v9x_u32 const_windows;
    v9x_u32 const_first;
    v9x_u32 const_holds[V9X_VI_PS20_CONST_WINDOWS];
    v9x_u32 const_used[V9X_VI_PS20_CONST_WINDOWS];
    v9x_u32 const_stamp;
    /* Pixel shader 1.4: the 1.x rules on; arithmetic into the result
     * VGPRs (redirect); the next modifier scratch VGPR; the hold's bound
     * as float bits; each stage's bump matrix (an SGPR, or NONE). */
    v9x_u32 ps1x;
    v9x_u32 redirect;
    v9x_u32 mod_next;
    v9x_u32 max1x;
    v9x_u32 s_bump[V9X_VI_PS20_STAGES14];
    /* Pixel shader 1.1-1.3: their texture registers on (legacy); the pad
     * rows computed since the last texm3x; each stage's luminance block
     * (an SGPR, or NONE); desc->projected. */
    v9x_u32 legacy;
    v9x_u32 pads;
    v9x_u32 s_lum[V9X_VI_PS20_STAGES11];
    v9x_u32 projected;
    /* ps_3_0: each input register's parameter (the scan's). */
    v9x_u32 sm3;
    v9x_u32 input_param[V9X_VI_PS20_INPUTS30];
    /* SGPRs the table may use (S_LIMIT less the flow block); 3.0 flow:
     * the open ifs and loops, each one's kind and SGPRs, a loop's top
     * word and its two exit branches to patch; the next free flow SGPR;
     * each loaded i#'s and b# group's SGPRs (NONE if not loaded). */
    v9x_u32 s_limit;
    v9x_u32 flow_depth;
    v9x_u32 flow_kind[V9X_VI_PS20_NEST];
    v9x_u32 flow_sgpr[V9X_VI_PS20_NEST];
    v9x_u32 flow_top[V9X_VI_PS20_NEST];
    v9x_u32 flow_exit[V9X_VI_PS20_NEST][2];
    v9x_u32 flow_next;
    v9x_u32 s_int[16];
    v9x_u32 s_bool[4];
    /* aL (slice 5d): each loop frame's i#, NONE for a rep, and the
     * innermost loop's aL SGPR (its sixth flow SGPR), NONE outside. */
    v9x_u32 flow_int[V9X_VI_PS20_NEST];
    v9x_u32 flow_al[V9X_VI_PS20_NEST];
    v9x_u32 s_al;
    /* 3.0's c32 up: the SGPR pair a window load's address goes in. */
    v9x_u32 s_high;
    /* desc->gfx9: v#[aL] through GPR index mode. */
    v9x_u32 gfx9;
} V9X_VI_PS20_GEN;

/* What a program reads and writes, found before anything is emitted. */
typedef struct v9x_vi_ps20_scan {
    v9x_u32 constants;      /* bit k: c_k read                         */
    v9x_u32 params;         /* bit p: parameter p read                 */
    v9x_u32 samplers;       /* bit N: sampler N looked up              */
    v9x_u32 cube;           /* bit N: sampler N declared a cube        */
    v9x_u32 volume;         /* bit N: sampler N declared a volume      */
    v9x_u32 kills;
    v9x_u32 depth;
    v9x_u32 ps14;           /* a ps_1_4 program                        */
    v9x_u32 bump;           /* bit N: bem reads stage N's matrix       */
    v9x_u32 legacy;         /* a ps_1_1-1_3 program                    */
    v9x_u32 lum;            /* bit N: texbeml reads stage N's terms   */
    /* ps_3_0: on, and each input v0-v9's parameter by its dcl's
     * semantic (COLORk k, TEXCOORDk 2 + k), or NONE. */
    v9x_u32 sm3;
    v9x_u32 input_param[V9X_VI_PS20_INPUTS30];
    /* 3.0 flow: bit n, i n or b n read; the SGPRs the deepest flow
     * takes. */
    v9x_u32 ints;
    v9x_u32 bools;
    v9x_u32 flow_sgprs;
    /* 3.0: vPos and vFace read (slice 5c). */
    v9x_u32 position;
    v9x_u32 face;
    /* 3.0: c32 or above read; one past the highest temporary named. */
    v9x_u32 high;
    v9x_u32 temps_top;
    /* 3.0: loop (not rep) nesting as the scan walks, for v#[aL]. */
    v9x_u32 loops;
} V9X_VI_PS20_SCAN;

typedef union v9x_vi_ps20_float {
    float f;
    v9x_u32 bits;
} V9X_VI_PS20_FLOAT;

/* Where c_k lives in the constant table: CONST, or 3.0's HIGH block. */
static v9x_u32 v9x_vi_ps20_const_at(v9x_u32 k)
{
    return k < V9X_VI_PS20_CONSTANTS
               ? V9X_VI_PS20_CONST + 4ul * k
               : V9X_VI_PS20_HIGH + 4ul * (k - V9X_VI_PS20_CONSTANTS);
}

/* Whether program is a 3.0 one reading or defining c32 or above, whose
 * table carries the HIGH block (slice 5e). */
static int v9x_vi_ps20_reads_high(const V9X_SM_PROGRAM *program)
{
    v9x_u32 i;
    v9x_u32 s;

    if (program == 0 || program->major != 3ul) {
        return 0;
    }
    for (i = 0ul; i < program->count; ++i) {
        const V9X_SM_INST *inst = &program->inst[i];

        if (inst->op == V9X_SM_OP_DEF &&
            inst->dst.index >= V9X_VI_PS20_CONSTANTS) {
            return 1;
        }
        for (s = 0ul; s < inst->sources && s < 4ul; ++s) {
            if (inst->src[s].file == V9X_SM_FILE_CONST &&
                (v9x_u32)inst->src[s].index + 3ul >=
                    V9X_VI_PS20_CONSTANTS) {
                return 1;   /* a matrix form's rows may reach it */
            }
        }
    }
    return 0;
}

void v9x_vi_ps20_constants(const V9X_SM_PROGRAM *program,
                           const float (*c)[4], v9x_u32 c_count,
                           v9x_u32 table[V9X_VI_PS20_CONST_DWORDS])
{
    V9X_VI_PS20_FLOAT u;
    v9x_u32 count = V9X_VI_PS20_CONSTANTS;
    v9x_u32 k;
    v9x_u32 ch;
    v9x_u32 i;

    if (table == 0) {
        return;
    }
    if (v9x_vi_ps20_reads_high(program)) {
        count = V9X_VI_PS20_CONSTANTS30;
    }
    for (k = 0ul; k < count; ++k) {
        for (ch = 0ul; ch < 4ul; ++ch) {
            u.bits = 0ul;
            if (c != 0 && k < c_count) {
                u.f = c[k][ch];
            }
            table[v9x_vi_ps20_const_at(k) + ch] = u.bits;
        }
    }
    if (program == 0) {
        return;
    }

    /* The shader's def over the application's, as the interpreter's
     * setup does. */
    for (i = 0ul; i < program->count; ++i) {
        const V9X_SM_INST *inst = &program->inst[i];

        if (inst->op != V9X_SM_OP_DEF || inst->dst.index >= count) {
            continue;
        }
        for (ch = 0ul; ch < 4ul; ++ch) {
            table[v9x_vi_ps20_const_at(inst->dst.index) + ch] =
                inst->imm[ch];
        }
    }

    /* 1.4 constants range over -1 to 1 (the ps_1_x registers page), as
     * the interpreter holds them where read; here once, in the table. */
    if (program->major != 1ul) {
        return;
    }
    for (k = 0ul; k < 4ul * V9X_VI_PS20_CONSTANTS; ++k) {
        u.bits = table[V9X_VI_PS20_CONST + k];
        if (!(u.f >= -1.0f)) {
            u.f = -1.0f;            /* NaN too, as the interpreter */
        } else if (u.f > 1.0f) {
            u.f = 1.0f;
        }
        table[V9X_VI_PS20_CONST + k] = u.bits;
    }
}

void v9x_vi_ps20_bump(const float (*bump)[4],
                      v9x_u32 table[V9X_VI_PS20_CONST_DWORDS])
{
    V9X_VI_PS20_FLOAT u;
    v9x_u32 n;
    v9x_u32 k;

    if (bump == 0 || table == 0) {
        return;
    }
    for (n = 0ul; n < V9X_VI_PS20_STAGES14; ++n) {
        for (k = 0ul; k < 4ul; ++k) {
            u.f = bump[n][k];
            table[V9X_VI_PS20_BUMP + 4ul * n + k] = u.bits;
        }
    }
}

void v9x_vi_ps20_luminance(const float (*luminance)[2],
                           v9x_u32 table[V9X_VI_PS20_CONST_DWORDS])
{
    V9X_VI_PS20_FLOAT u;
    v9x_u32 n;

    if (luminance == 0 || table == 0) {
        return;
    }
    for (n = 0ul; n < V9X_VI_PS20_STAGES11; ++n) {
        u.f = luminance[n][0];
        table[V9X_VI_PS20_LUMINANCE + 4ul * n] = u.bits;
        u.f = luminance[n][1];
        table[V9X_VI_PS20_LUMINANCE + 4ul * n + 1ul] = u.bits;
        table[V9X_VI_PS20_LUMINANCE + 4ul * n + 2ul] = 0ul;
        table[V9X_VI_PS20_LUMINANCE + 4ul * n + 3ul] = 0ul;
    }
}

/* The flow-control page's largest loop count. */
#define V9X_VI_PS20_MAX_COUNT 255

void v9x_vi_ps20_ints(const V9X_SM_PROGRAM *program,
                      const v9x_s32 (*ints)[4],
                      v9x_u32 table[V9X_VI_PS20_CONST_DWORDS])
{
    v9x_s32 v[16][4];
    v9x_u32 n;
    v9x_u32 k;
    v9x_u32 i;

    if (program == 0 || table == 0) {
        return;
    }
    for (n = 0ul; n < 16ul; ++n) {
        for (k = 0ul; k < 4ul; ++k) {
            v[n][k] = ints != 0 ? ints[n][k] : 0;
        }
    }
    for (i = 0ul; i < program->count; ++i) {
        const V9X_SM_INST *inst = &program->inst[i];

        if (inst->op == V9X_SM_OP_DEFI && inst->dst.index < 16u) {
            for (k = 0ul; k < 4ul; ++k) {
                v[inst->dst.index][k] = (v9x_s32)inst->imm[k];
            }
        }
    }
    for (n = 0ul; n < 16ul; ++n) {
        v9x_s32 count = v[n][0];

        count = count < 0 ? 0 : (count > V9X_VI_PS20_MAX_COUNT
                                     ? V9X_VI_PS20_MAX_COUNT : count);
        table[V9X_VI_PS20_INTS + 4ul * n] = (v9x_u32)count;
        for (k = 1ul; k < 4ul; ++k) {
            table[V9X_VI_PS20_INTS + 4ul * n + k] = (v9x_u32)v[n][k];
        }
    }
}

void v9x_vi_ps20_bools(const V9X_SM_PROGRAM *program, const v9x_u32 *bools,
                       v9x_u32 table[V9X_VI_PS20_CONST_DWORDS])
{
    v9x_u32 b[16];
    v9x_u32 n;
    v9x_u32 i;

    if (program == 0 || table == 0) {
        return;
    }
    for (n = 0ul; n < 16ul; ++n) {
        b[n] = bools != 0 && bools[n] != 0ul ? 1ul : 0ul;
    }
    for (i = 0ul; i < program->count; ++i) {
        const V9X_SM_INST *inst = &program->inst[i];

        if (inst->op == V9X_SM_OP_DEFB && inst->dst.index < 16u) {
            b[inst->dst.index] = inst->imm[0] != 0ul ? 1ul : 0ul;
        }
    }
    for (n = 0ul; n < 16ul; ++n) {
        table[V9X_VI_PS20_BOOLS + n] = b[n] != 0ul ? V9X_VI_PS20_FLOAT_ONE
                                                    : 0ul;
    }
}

/* ---- Emission ------------------------------------------------------ */

static void v9x_vi_ps20_put(V9X_VI_PS20_GEN *gen, const v9x_u32 *w,
                            v9x_u32 n)
{
    v9x_u32 i;

    for (i = 0ul; i < n; ++i) {
        if (gen->count < gen->capacity) {
            gen->words[gen->count] = w[i];
        } else {
            gen->overflow = 1ul;
        }
        ++gen->count;
    }
}

static void v9x_vi_ps20_put1(V9X_VI_PS20_GEN *gen, v9x_u32 word)
{
    v9x_vi_ps20_put(gen, &word, 1ul);
}

/* A VOP2 with a literal src0: vdst = op(literal, vdst). */
static void v9x_vi_ps20_literal(V9X_VI_PS20_GEN *gen, v9x_u32 op,
                                v9x_u32 vdst, v9x_u32 literal)
{
    v9x_vi_ps20_put1(gen, v9x_vi_vop2(op, vdst, V9X_VI_LITERAL, vdst));
    v9x_vi_ps20_put1(gen, literal);
}

/* An SGPR, VCC, M0 or EXEC: what the constant bus carries. Inline
 * constants and VGPRs do not count. */
static int v9x_vi_ps20_scalar(v9x_u32 field)
{
    return field < 104ul || field == V9X_VCC || field == V9X_VCC + 1ul ||
           field == V9X_VI_M0 || field == V9X_VI_EXEC ||
           field == V9X_VI_EXEC + 1ul;
}

/*
 * A VOP3 instruction: op, vdst (the SGPR pair for a compare), three
 * operands (an unused one V9X_VI_PS20_ZERO) and mods (V9X_VI_CLAMP).
 * Negation and |x| come from the operands. A second distinct scalar
 * source is moved into a VGPR first; v_cndmask_b32 reads VCC through
 * src2, so any scalar a or b is moved there.
 */
static void v9x_vi_ps20_alu(V9X_VI_PS20_GEN *gen, v9x_u32 op, v9x_u32 vdst,
                            v9x_u32 a, v9x_u32 b, v9x_u32 c, v9x_u32 mods)
{
    v9x_u32 operand[3];
    v9x_u32 w[2];
    v9x_u32 kept = V9X_VI_PS20_NONE;
    v9x_u32 spill = 0ul;
    v9x_u32 n;

    operand[0] = a;
    operand[1] = b;
    operand[2] = c;
    if (op == V9X_VI_PS20_CNDMASK) {
        kept = V9X_VCC;
    }
    for (n = 0ul; n < 3ul; ++n) {
        v9x_u32 field = operand[n] & V9X_VI_PS20_FIELD;

        if (!v9x_vi_ps20_scalar(field) || field == kept) {
            continue;
        }
        if (kept == V9X_VI_PS20_NONE) {
            kept = field;
            continue;
        }
        v9x_vi_ps20_put1(gen, v9x_vi_vop1(V9X_VI_VOP1_MOV_B32,
                                          V9X_VI_PS20_R_BUS + spill, field));
        operand[n] = V9X_VI_VGPR(V9X_VI_PS20_R_BUS + spill) |
                     (operand[n] & ~V9X_VI_PS20_FIELD);
        ++spill;
    }
    for (n = 0ul; n < 3ul; ++n) {
        if ((operand[n] & V9X_VI_PS20_NEGATE) != 0ul) {
            mods |= V9X_VI_NEG(n);
        }
        if ((operand[n] & V9X_VI_PS20_ABSOLUTE) != 0ul) {
            mods |= V9X_VI_ABS(n);
        }
    }
    v9x_vi_vop3(op, vdst, operand[0] & V9X_VI_PS20_FIELD,
                operand[1] & V9X_VI_PS20_FIELD,
                operand[2] & V9X_VI_PS20_FIELD, mods, w);
    v9x_vi_ps20_put(gen, w, 2ul);
}

/*
 * vdst = operand, clamped with mods V9X_VI_CLAMP: v_mov_b32, or, for a
 * modified or clamped operand, a multiply by 1.0. v_mov_b32 is a bit
 * move; input and output modifiers belong to float instructions.
 */
static void v9x_vi_ps20_copy(V9X_VI_PS20_GEN *gen, v9x_u32 vdst,
                             v9x_u32 operand, v9x_u32 mods)
{
    if ((operand & ~V9X_VI_PS20_FIELD) != 0ul || mods != 0ul) {
        v9x_vi_ps20_alu(gen, V9X_VI_PS20_MUL, vdst, operand,
                        V9X_VI_PS20_ONE, V9X_VI_PS20_ZERO, mods);
        return;
    }
    v9x_vi_ps20_put1(gen, v9x_vi_vop1(V9X_VI_VOP1_MOV_B32, vdst, operand));
}

/* |operand|: negation does not survive an absolute value. */
static v9x_u32 v9x_vi_ps20_abs(v9x_u32 operand)
{
    return (operand & ~V9X_VI_PS20_NEGATE) | V9X_VI_PS20_ABSOLUTE;
}

/* ---- Registers ----------------------------------------------------- */

static v9x_u32 v9x_vi_ps20_param_vgpr(v9x_u32 p);

/* Temporary n's first VGPR: r0-r11 in the fixed block, 3.0's r12-r31
 * above every fixed VGPR, so a program without them allocates none. */
static v9x_u32 v9x_vi_ps20_temp_vgpr(v9x_u32 n)
{
    return n < V9X_VI_PS20_TEMPS
               ? V9X_VI_PS20_R_TEMP + 4ul * n
               : V9X_VI_PS20_R_TEMP_HIGH + 4ul * (n - V9X_VI_PS20_TEMPS);
}

/* Raw component ch of reg, index + offset (a matrix form's row), as an
 * operand: a VGPR, or an SGPR for a constant. */
static v9x_u32 v9x_vi_ps20_register(V9X_VI_PS20_GEN *gen,
                                    const V9X_SM_REG *reg, v9x_u32 offset,
                                    v9x_u32 ch)
{
    v9x_u32 index = (v9x_u32)reg->index + offset;
    v9x_u32 ch_window;

    switch (reg->file) {
    case V9X_SM_FILE_TEMP:
        if (index < (gen->sm3 != 0ul ? V9X_VI_PS20_TEMPS30
                                     : V9X_VI_PS20_TEMPS)) {
            return V9X_VI_VGPR(v9x_vi_ps20_temp_vgpr(index) + ch);
        }
        break;
    case V9X_SM_FILE_INPUT:
        /* 3.0's v#[aL]: M0 = 4 aL (two adds; s_lshl's number differs on
         * GCN 1 and 2, s_add's does not), one wait state for the VALU's
         * read of M0 as before a v_interp, then v_movrels_b32 reads the
         * VGPR M0 past v#'s channel (the scan checked the run) into the
         * next of the four scratch VGPRs, so one instruction's sources
         * do not meet. GFX9 has no v_movrels: s_set_gpr_idx_on M0, SRC0
         * (M0[7:0] is already the index), a v_mov_b32 whose source is
         * read that many VGPRs on, s_set_gpr_idx_off (vi_shader.h). */
        if (gen->sm3 != 0ul && reg->rel != 0u) {
            v9x_u32 scratch = V9X_VI_PS20_R_MOD + gen->mod_next;

            if (gen->s_al == V9X_VI_PS20_NONE ||
                index >= V9X_VI_PS20_INPUTS30 ||
                gen->input_param[index] == V9X_VI_PS20_NONE) {
                break;
            }
            gen->mod_next = (gen->mod_next + 1ul) % V9X_VI_PS20_MOD_SLOTS;
            v9x_vi_ps20_put1(gen, V9X_VI_SOP2(V9X_VI_SOP2_ADD_U32, V9X_VI_M0,
                                              gen->s_al, gen->s_al));
            v9x_vi_ps20_put1(gen, V9X_VI_SOP2(V9X_VI_SOP2_ADD_U32, V9X_VI_M0,
                                              V9X_VI_M0, V9X_VI_M0));
            if (gen->gfx9 != 0ul) {
                v9x_vi_ps20_put1(gen, V9X_VI_SOPC(V9X_VI_SOPC_SET_GPR_IDX_ON,
                                                  V9X_VI_M0,
                                                  V9X_VI_GPR_IDX_SRC0));
                v9x_vi_ps20_put1(gen, v9x_vi_vop1(
                    V9X_VI_VOP1_MOV_B32, scratch,
                    V9X_VI_VGPR(v9x_vi_ps20_param_vgpr(
                                    gen->input_param[index]) + ch)));
                v9x_vi_ps20_put1(gen, V9X_VI_SOPP(
                    V9X_VI_SOPP_OP_SET_GPR_IDX_OFF, 0ul));
                return V9X_VI_VGPR(scratch);
            }
            v9x_vi_ps20_put1(gen, v9x_vi_s_nop(0ul));
            v9x_vi_ps20_put1(gen, v9x_vi_vop1(
                V9X_VI_VOP1_MOVRELS_B32, scratch,
                V9X_VI_VGPR(v9x_vi_ps20_param_vgpr(gen->input_param[index]) +
                            ch)));
            return V9X_VI_VGPR(scratch);
        }
        /* 3.0: the VGPRs of the parameter its semantic names. */
        if (gen->sm3 != 0ul) {
            if (index < V9X_VI_PS20_INPUTS30 &&
                gen->input_param[index] != V9X_VI_PS20_NONE) {
                return V9X_VI_VGPR(
                    v9x_vi_ps20_param_vgpr(gen->input_param[index]) + ch);
            }
            break;
        }
        if (index < V9X_VI_PS20_COLORS) {
            return V9X_VI_VGPR(V9X_VI_PS20_R_COLOR + 4ul * index + ch);
        }
        break;
    case V9X_SM_FILE_MISCTYPE:
        /* 3.0: vPos x y, its z w zero (the interpreter's choice: the
         * registers page leaves them undefined); vFace's ±1 in every
         * channel. The prologue (v9x_vi_ps20_misc_inputs) put them. */
        if (gen->sm3 != 0ul && index == V9X_VI_PS20_MISC_POSITION) {
            return ch < 2ul ? V9X_VI_VGPR(V9X_VI_PS20_R_POS + ch)
                            : V9X_VI_PS20_ZERO;
        }
        if (gen->sm3 != 0ul && index == V9X_VI_PS20_MISC_FACE) {
            return V9X_VI_VGPR(V9X_VI_PS20_R_FACE);
        }
        break;
    case V9X_SM_FILE_TEXTURE:
        /* 1.1-1.3: the texture register, not the coordinates. */
        if (gen->legacy != 0ul && index < V9X_VI_PS20_STAGES11) {
            return V9X_VI_VGPR(V9X_VI_PS20_R_TEMP +
                               4ul * (V9X_VI_PS20_TREG_SLOT + index) + ch);
        }
        if (gen->legacy == 0ul && index < V9X_VI_PS20_TEXCOORDS) {
            return V9X_VI_VGPR(V9X_VI_PS20_R_TEX + 4ul * index + ch);
        }
        break;
    case V9X_SM_FILE_CONST:
        if (index < V9X_VI_PS20_CONSTANTS &&
            gen->s_const[index] != V9X_VI_PS20_NONE) {
            return gen->s_const[index] + ch;
        }
        for (ch_window = 0ul; ch_window < gen->const_windows; ++ch_window) {
            if (gen->const_holds[ch_window] == index) {
                return gen->const_first + 4ul * ch_window + ch;
            }
        }
        break;
    default:
        break;
    }
    gen->unsupported = 1ul;
    return V9X_VI_PS20_ZERO;
}

/*
 * A 1.x source modifier (ps_1_x source register modifiers page) applied
 * to operand, into the next scratch VGPR: bias x - 0.5, _bx2 2x - 1,
 * invert 1 - x, _x2 2x, each optionally negated after (VOP3's input
 * negation on the scratch). Four scratch VGPRs used in turn cover the
 * three sources one instruction reads at once.
 */
static v9x_u32 v9x_vi_ps20_modify1x(V9X_VI_PS20_GEN *gen, v9x_u32 operand,
                                    v9x_u32 mod)
{
    v9x_u32 vdst = V9X_VI_PS20_R_MOD + gen->mod_next;

    gen->mod_next = (gen->mod_next + 1ul) % V9X_VI_PS20_MOD_SLOTS;
    switch (mod) {
    case V9X_SM_SRC_BIAS:
    case V9X_SM_SRC_BIASNEG:
        v9x_vi_ps20_alu(gen, V9X_VI_PS20_ADD, vdst, operand,
                        V9X_VI_PS20_NEG_HALF, V9X_VI_PS20_ZERO, 0ul);
        break;
    case V9X_SM_SRC_SIGN:
    case V9X_SM_SRC_SIGNNEG:
        v9x_vi_ps20_alu(gen, V9X_VI_VOP3_MAD_F32, vdst, operand,
                        V9X_VI_PS20_TWO, V9X_VI_PS20_NEG_ONE, 0ul);
        break;
    case V9X_SM_SRC_COMP:
        v9x_vi_ps20_alu(gen, V9X_VI_PS20_SUB, vdst, V9X_VI_PS20_ONE,
                        operand, V9X_VI_PS20_ZERO, 0ul);
        break;
    default:    /* _x2, -_x2 */
        v9x_vi_ps20_alu(gen, V9X_VI_PS20_MUL, vdst, operand,
                        V9X_VI_PS20_TWO, V9X_VI_PS20_ZERO, 0ul);
        break;
    }
    if (mod == V9X_SM_SRC_BIASNEG || mod == V9X_SM_SRC_SIGNNEG ||
        mod == V9X_SM_SRC_X2NEG) {
        return V9X_VI_VGPR(vdst) | V9X_VI_PS20_NEGATE;
    }
    return V9X_VI_VGPR(vdst);
}

/* Source channel k of reg, row offset: swizzled, then negated or |x|;
 * for 1.x, its modifier. */
static v9x_u32 v9x_vi_ps20_source(V9X_VI_PS20_GEN *gen,
                                  const V9X_SM_REG *reg, v9x_u32 offset,
                                  v9x_u32 k)
{
    v9x_u32 ch = ((v9x_u32)reg->swizzle >> (2u * (unsigned)k)) & 3ul;
    v9x_u32 operand = v9x_vi_ps20_register(gen, reg, offset, ch);

    if (gen->ps1x != 0ul) {
        switch (reg->mod) {
        case V9X_SM_SRC_NONE:
            return operand;
        case V9X_SM_SRC_NEG:
            return operand | V9X_VI_PS20_NEGATE;
        case V9X_SM_SRC_BIAS:
        case V9X_SM_SRC_BIASNEG:
        case V9X_SM_SRC_SIGN:
        case V9X_SM_SRC_SIGNNEG:
        case V9X_SM_SRC_COMP:
        case V9X_SM_SRC_X2:
        case V9X_SM_SRC_X2NEG:
            return v9x_vi_ps20_modify1x(gen, operand, reg->mod);
        default:
            gen->unsupported = 1ul;     /* |x|, or _dz/_dw off texld */
            return operand;
        }
    }
    switch (reg->mod) {
    case V9X_SM_SRC_NONE:
        return operand;
    case V9X_SM_SRC_NEG:
        return operand | V9X_VI_PS20_NEGATE;
    case V9X_SM_SRC_ABS:
        return operand | V9X_VI_PS20_ABSOLUTE;
    case V9X_SM_SRC_ABSNEG:
        return operand | V9X_VI_PS20_ABSOLUTE | V9X_VI_PS20_NEGATE;
    default:
        gen->unsupported = 1ul;     /* 1.x's bias, sign, complement, x2 */
        return operand;
    }
}

static v9x_u32 v9x_vi_ps20_rows(v9x_u32 op)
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

/* The channels inst writes: oDepth takes its value from channel 0. */
static v9x_u32 v9x_vi_ps20_mask(const V9X_SM_INST *inst)
{
    if (inst->dst.file == V9X_SM_FILE_DEPTHOUT) {
        return 1ul;
    }
    return (v9x_u32)inst->dst.mask & 0xful;
}

/* The VGPR holding channel k of inst's destination; a 1.x arithmetic
 * result's, before its shift and hold, the result VGPRs. */
static v9x_u32 v9x_vi_ps20_dst(const V9X_VI_PS20_GEN *gen,
                               const V9X_SM_INST *inst, v9x_u32 k)
{
    if (gen->redirect != 0ul) {
        return V9X_VI_PS20_R_RESULT + k;
    }
    switch (inst->dst.file) {
    case V9X_SM_FILE_COLOROUT:
        return V9X_VI_PS20_R_OC + k;
    case V9X_SM_FILE_DEPTHOUT:
        return V9X_VI_PS20_R_DEPTH;
    case V9X_SM_FILE_TEXTURE:   /* 1.1-1.3's texture register */
        return V9X_VI_PS20_R_TEMP +
               4ul * (V9X_VI_PS20_TREG_SLOT + inst->dst.index) + k;
    default:
        return v9x_vi_ps20_temp_vgpr(inst->dst.index) + k;
    }
}

/* Whether inst's destination is also one of its sources (a matrix
 * form's src1 over all its rows). */
static int v9x_vi_ps20_aliased(const V9X_SM_INST *inst)
{
    v9x_u32 s;

    if (inst->dst.file != V9X_SM_FILE_TEMP) {
        return 0;
    }
    for (s = 0ul; s < inst->sources && s < 4ul; ++s) {
        const V9X_SM_REG *src = &inst->src[s];
        v9x_u32 rows = s == 1ul ? v9x_vi_ps20_rows(inst->op) : 0ul;

        if (src->file != V9X_SM_FILE_TEMP) {
            continue;
        }
        if (src->index == inst->dst.index ||
            (rows != 0ul && inst->dst.index > src->index &&
             inst->dst.index < src->index + rows)) {
            return 1;
        }
    }
    return 0;
}

/* ---- Arithmetic ---------------------------------------------------- */

/* vdst = a . b over n channels (b's rows from offset), the last
 * instruction with mods. vdst must not be a source. */
static void v9x_vi_ps20_dot(V9X_VI_PS20_GEN *gen, v9x_u32 vdst,
                            const V9X_SM_REG *a, const V9X_SM_REG *b,
                            v9x_u32 offset, v9x_u32 n, v9x_u32 mods)
{
    v9x_u32 k;

    v9x_vi_ps20_alu(gen, V9X_VI_PS20_MUL, vdst,
                    v9x_vi_ps20_source(gen, a, 0ul, 0ul),
                    v9x_vi_ps20_source(gen, b, offset, 0ul),
                    V9X_VI_PS20_ZERO, n == 1ul ? mods : 0ul);
    for (k = 1ul; k < n; ++k) {
        v9x_vi_ps20_alu(gen, V9X_VI_VOP3_MAD_F32, vdst,
                        v9x_vi_ps20_source(gen, a, 0ul, k),
                        v9x_vi_ps20_source(gen, b, offset, k),
                        V9X_VI_VGPR(vdst), k + 1ul == n ? mods : 0ul);
    }
}

/*
 * The instructions with one scalar result (dp3, dp4, dp2add, rcp, rsq,
 * exp, log, pow): into R_WORK, then copied to each channel the mask names,
 * clamped there for _sat. Every source is read before any channel is
 * written, so a destination that is a source needs nothing more.
 */
static void v9x_vi_ps20_scalar_op(V9X_VI_PS20_GEN *gen,
                                  const V9X_SM_INST *inst, v9x_u32 clamp)
{
    v9x_u32 work = V9X_VI_PS20_R_WORK;
    v9x_u32 a = v9x_vi_ps20_source(gen, &inst->src[0], 0ul, 0ul);
    v9x_u32 mask = v9x_vi_ps20_mask(inst);
    v9x_u32 k;

    switch (inst->op) {
    case V9X_SM_OP_DP3:
    case V9X_SM_OP_DP4:
        v9x_vi_ps20_dot(gen, work, &inst->src[0], &inst->src[1], 0ul,
                        inst->op == V9X_SM_OP_DP4 ? 4ul : 3ul, 0ul);
        break;
    /* dp2add page: src0.x src1.x + src0.y src1.y + src2's replicate. */
    case V9X_SM_OP_DP2ADD:
        v9x_vi_ps20_dot(gen, work, &inst->src[0], &inst->src[1], 0ul, 2ul,
                        0ul);
        v9x_vi_ps20_alu(gen, V9X_VI_PS20_ADD, work, V9X_VI_VGPR(work),
                        v9x_vi_ps20_source(gen, &inst->src[2], 0ul, 0ul),
                        V9X_VI_PS20_ZERO, 0ul);
        break;
    case V9X_SM_OP_RCP:
        v9x_vi_ps20_alu(gen, V9X_VI_PS20_RCP, work, a, V9X_VI_PS20_ZERO,
                        V9X_VI_PS20_ZERO, 0ul);
        break;
    case V9X_SM_OP_RSQ:
        v9x_vi_ps20_alu(gen, V9X_VI_PS20_RSQ, work, v9x_vi_ps20_abs(a),
                        V9X_VI_PS20_ZERO, V9X_VI_PS20_ZERO, 0ul);
        break;
    case V9X_SM_OP_EXP:
        v9x_vi_ps20_alu(gen, V9X_VI_PS20_EXP, work, a, V9X_VI_PS20_ZERO,
                        V9X_VI_PS20_ZERO, 0ul);
        break;
    case V9X_SM_OP_LOG:
        v9x_vi_ps20_alu(gen, V9X_VI_PS20_LOG, work, v9x_vi_ps20_abs(a),
                        V9X_VI_PS20_ZERO, V9X_VI_PS20_ZERO, 0ul);
        v9x_vi_ps20_literal(gen, V9X_VI_VOP2_MAX_F32, work,
                            V9X_VI_PS20_NEG_FLT_MAX);
        break;
    default:    /* pow */
        v9x_vi_ps20_alu(gen, V9X_VI_PS20_LOG, work, v9x_vi_ps20_abs(a),
                        V9X_VI_PS20_ZERO, V9X_VI_PS20_ZERO, 0ul);
        v9x_vi_ps20_alu(gen, V9X_VI_PS20_MUL_LEGACY, work,
                        v9x_vi_ps20_source(gen, &inst->src[1], 0ul, 0ul),
                        V9X_VI_VGPR(work), V9X_VI_PS20_ZERO, 0ul);
        v9x_vi_ps20_alu(gen, V9X_VI_PS20_EXP, work, V9X_VI_VGPR(work),
                        V9X_VI_PS20_ZERO, V9X_VI_PS20_ZERO, 0ul);
        break;
    }
    for (k = 0ul; k < 4ul; ++k) {
        if ((mask & (1ul << k)) != 0ul) {
            v9x_vi_ps20_copy(gen, v9x_vi_ps20_dst(gen, inst, k),
                             V9X_VI_VGPR(work), clamp);
        }
    }
}

/* One channel of the per-channel instructions into vdst. */
static void v9x_vi_ps20_channel(V9X_VI_PS20_GEN *gen,
                                const V9X_SM_INST *inst, v9x_u32 k,
                                v9x_u32 vdst, v9x_u32 clamp)
{
    v9x_u32 a = v9x_vi_ps20_source(gen, &inst->src[0], 0ul, k);
    v9x_u32 b = V9X_VI_PS20_ZERO;
    v9x_u32 c = V9X_VI_PS20_ZERO;
    v9x_u32 rows = v9x_vi_ps20_rows(inst->op);
    v9x_u32 work = V9X_VI_PS20_R_WORK;
    v9x_u32 i;
    v9x_u32 j;

    if (inst->sources > 1u && rows == 0ul) {
        b = v9x_vi_ps20_source(gen, &inst->src[1], 0ul, k);
    }
    if (inst->sources > 2u && rows == 0ul) {
        c = v9x_vi_ps20_source(gen, &inst->src[2], 0ul, k);
    }

    switch (inst->op) {
    case V9X_SM_OP_MOV:
        v9x_vi_ps20_copy(gen, vdst, a, clamp);
        return;
    case V9X_SM_OP_ABS:
        v9x_vi_ps20_copy(gen, vdst, v9x_vi_ps20_abs(a), clamp);
        return;
    case V9X_SM_OP_ADD:
        v9x_vi_ps20_alu(gen, V9X_VI_PS20_ADD, vdst, a, b, c, clamp);
        return;
    case V9X_SM_OP_SUB:
        v9x_vi_ps20_alu(gen, V9X_VI_PS20_SUB, vdst, a, b, c, clamp);
        return;
    case V9X_SM_OP_MUL:
        v9x_vi_ps20_alu(gen, V9X_VI_PS20_MUL, vdst, a, b, c, clamp);
        return;
    case V9X_SM_OP_MAD:
        v9x_vi_ps20_alu(gen, V9X_VI_VOP3_MAD_F32, vdst, a, b, c, clamp);
        return;
    case V9X_SM_OP_MIN:
        v9x_vi_ps20_alu(gen, V9X_VI_PS20_MIN, vdst, a, b,
                        V9X_VI_PS20_ZERO, clamp);
        return;
    case V9X_SM_OP_MAX:
        v9x_vi_ps20_alu(gen, V9X_VI_PS20_MAX, vdst, a, b,
                        V9X_VI_PS20_ZERO, clamp);
        return;
    case V9X_SM_OP_FRC:
        v9x_vi_ps20_alu(gen, V9X_VI_PS20_FRACT, vdst, a, V9X_VI_PS20_ZERO,
                        V9X_VI_PS20_ZERO, clamp);
        return;
    /* lrp page: src0 src1 + (1 - src0) src2, as src0 (src1 - src2) +
     * src2. */
    case V9X_SM_OP_LRP:
        v9x_vi_ps20_alu(gen, V9X_VI_PS20_SUB, work, b, c, V9X_VI_PS20_ZERO,
                        0ul);
        v9x_vi_ps20_alu(gen, V9X_VI_VOP3_MAD_F32, vdst, a,
                        V9X_VI_VGPR(work), c, clamp);
        return;
    /* cmp page: src1 where src0 >= 0, else src2. A NaN src0 fails the
     * compare on both sides and takes src2. */
    case V9X_SM_OP_CMP:
        v9x_vi_ps20_alu(gen, V9X_VI_VOPC_CMP_GE_F32, V9X_VCC, a,
                        V9X_VI_PS20_ZERO, V9X_VI_PS20_ZERO, 0ul);
        v9x_vi_ps20_alu(gen, V9X_VI_PS20_CNDMASK, vdst, c, b, V9X_VCC,
                        clamp);
        return;
    /* 1.x cnd: src1 where src0 > 0.5, strictly; a NaN src0 takes src2,
     * as the interpreter's compare. */
    case V9X_SM_OP_CND:
        v9x_vi_ps20_alu(gen, V9X_VI_VOPC_CMP_GT_F32, V9X_VCC, a,
                        V9X_VI_PS20_HALF, V9X_VI_PS20_ZERO, 0ul);
        v9x_vi_ps20_alu(gen, V9X_VI_PS20_CNDMASK, vdst, c, b, V9X_VCC,
                        clamp);
        return;
    /* crs page: the right-handed cross of xyz, each channel
     * a_i b_j - a_j b_i; w is not computed. */
    case V9X_SM_OP_CRS:
        if (k == 3ul) {
            v9x_vi_ps20_copy(gen, vdst, V9X_VI_PS20_ZERO, 0ul);
            return;
        }
        i = (k + 1ul) % 3ul;
        j = (k + 2ul) % 3ul;
        v9x_vi_ps20_alu(gen, V9X_VI_PS20_MUL, work,
                        v9x_vi_ps20_source(gen, &inst->src[0], 0ul, j),
                        v9x_vi_ps20_source(gen, &inst->src[1], 0ul, i),
                        V9X_VI_PS20_ZERO, 0ul);
        v9x_vi_ps20_alu(gen, V9X_VI_VOP3_MAD_F32, vdst,
                        v9x_vi_ps20_source(gen, &inst->src[0], 0ul, i),
                        v9x_vi_ps20_source(gen, &inst->src[1], 0ul, j),
                        V9X_VI_VGPR(work) | V9X_VI_PS20_NEGATE, clamp);
        return;
    /* nrm page: every channel times 1 / sqrt(x^2 + y^2 + z^2), the scale
     * computed once before the first channel. */
    case V9X_SM_OP_NRM:
        v9x_vi_ps20_alu(gen, V9X_VI_PS20_MUL, vdst, a,
                        V9X_VI_VGPR(V9X_VI_PS20_R_SCALE), V9X_VI_PS20_ZERO,
                        clamp);
        return;
    default:    /* the matrix forms: row k of src1 against src0 */
        if (k >= rows) {
            v9x_vi_ps20_copy(gen, vdst, V9X_VI_PS20_ZERO, 0ul);
            return;
        }
        v9x_vi_ps20_dot(gen, vdst, &inst->src[0], &inst->src[1], k,
                        inst->op == V9X_SM_OP_M4X4 ||
                        inst->op == V9X_SM_OP_M4X3 ? 4ul : 3ul, clamp);
        return;
    }
}

static void v9x_vi_ps20_arithmetic(V9X_VI_PS20_GEN *gen,
                                   const V9X_SM_INST *inst)
{
    v9x_u32 clamp = (inst->dst.mod & V9X_SM_DST_SAT) != 0u ? V9X_VI_CLAMP
                                                           : 0ul;
    v9x_u32 mask = v9x_vi_ps20_mask(inst);
    int aliased;
    v9x_u32 k;

    /* A 1.x result is saturated after its shift (v9x_vi_ps20_post). */
    if (gen->ps1x != 0ul) {
        clamp = 0ul;
    }

    switch (inst->op) {
    /* bem page (1.4): r = src0.r + M00 src1.r + M10 src1.g, g = src0.g +
     * M01 src1.r + M11 src1.g, M the bump matrix of the stage the
     * destination names, its m00 m01 m10 m11 in four SGPRs. The scan
     * allows only r and g. */
    case V9X_SM_OP_BEM:
    {
        v9x_u32 m = inst->dst.index < V9X_VI_PS20_STAGES14
                        ? gen->s_bump[inst->dst.index]
                        : V9X_VI_PS20_NONE;

        if (m == V9X_VI_PS20_NONE) {
            gen->unsupported = 1ul;
            return;
        }
        for (k = 0ul; k < 2ul; ++k) {
            if ((mask & (1ul << k)) == 0ul) {
                continue;
            }
            v9x_vi_ps20_alu(gen, V9X_VI_VOP3_MAD_F32, V9X_VI_PS20_R_WORK,
                            m + k,
                            v9x_vi_ps20_source(gen, &inst->src[1], 0ul, 0ul),
                            v9x_vi_ps20_source(gen, &inst->src[0], 0ul, k),
                            0ul);
            v9x_vi_ps20_alu(gen, V9X_VI_VOP3_MAD_F32,
                            v9x_vi_ps20_dst(gen, inst, k), m + 2ul + k,
                            v9x_vi_ps20_source(gen, &inst->src[1], 0ul, 1ul),
                            V9X_VI_VGPR(V9X_VI_PS20_R_WORK), clamp);
        }
        return;
    }
    case V9X_SM_OP_DP3:
    case V9X_SM_OP_DP4:
    case V9X_SM_OP_DP2ADD:
    case V9X_SM_OP_RCP:
    case V9X_SM_OP_RSQ:
    case V9X_SM_OP_EXP:
    case V9X_SM_OP_LOG:
    case V9X_SM_OP_POW:
        v9x_vi_ps20_scalar_op(gen, inst, clamp);
        return;
    /* sincos page: x the cosine and y the sine of src0's replicate, here
     * in revolutions; the 2.x form's two constant sources are not
     * needed. The angle is read before either channel is written. */
    case V9X_SM_OP_SINCOS:
        v9x_vi_ps20_copy(gen, V9X_VI_PS20_R_SCALE,
                         v9x_vi_ps20_source(gen, &inst->src[0], 0ul, 0ul),
                         0ul);
        v9x_vi_ps20_literal(gen, V9X_VI_VOP2_MUL_F32, V9X_VI_PS20_R_SCALE,
                            V9X_VI_PS20_INV_TWO_PI);
        for (k = 0ul; k < 4ul; ++k) {
            if ((mask & (1ul << k)) == 0ul) {
                continue;
            }
            if (k < 2ul) {
                v9x_vi_ps20_alu(gen, k == 0ul ? V9X_VI_PS20_COS
                                              : V9X_VI_PS20_SIN,
                                v9x_vi_ps20_dst(gen, inst, k),
                                V9X_VI_VGPR(V9X_VI_PS20_R_SCALE),
                                V9X_VI_PS20_ZERO, V9X_VI_PS20_ZERO, clamp);
            } else {
                v9x_vi_ps20_copy(gen, v9x_vi_ps20_dst(gen, inst, k),
                                 V9X_VI_PS20_ZERO, 0ul);
            }
        }
        return;
    case V9X_SM_OP_NRM:
        v9x_vi_ps20_dot(gen, V9X_VI_PS20_R_SCALE, &inst->src[0],
                        &inst->src[0], 0ul, 3ul, 0ul);
        v9x_vi_ps20_alu(gen, V9X_VI_PS20_RSQ, V9X_VI_PS20_R_SCALE,
                        V9X_VI_VGPR(V9X_VI_PS20_R_SCALE), V9X_VI_PS20_ZERO,
                        V9X_VI_PS20_ZERO, 0ul);
        v9x_vi_ps20_literal(gen, V9X_VI_VOP2_MIN_F32, V9X_VI_PS20_R_SCALE,
                            V9X_VI_PS20_FLT_MAX);
        break;
    default:
        break;
    }

    aliased = gen->redirect == 0ul && v9x_vi_ps20_aliased(inst);
    for (k = 0ul; k < 4ul; ++k) {
        if ((mask & (1ul << k)) != 0ul) {
            v9x_vi_ps20_channel(gen, inst, k,
                                aliased ? V9X_VI_PS20_R_RESULT + k
                                        : v9x_vi_ps20_dst(gen, inst, k),
                                clamp);
        }
    }
    if (!aliased) {
        return;
    }
    for (k = 0ul; k < 4ul; ++k) {
        if ((mask & (1ul << k)) != 0ul) {
            v9x_vi_ps20_copy(gen, v9x_vi_ps20_dst(gen, inst, k),
                             V9X_VI_VGPR(V9X_VI_PS20_R_RESULT + k), 0ul);
        }
    }
}

/*
 * A 1.x arithmetic result, in the result VGPRs, shifted (_x2 _x4 _x8,
 * _d2 _d4 _d8: the shift field's 1-3 and 15-13) then saturated or held
 * to [-max1x, max1x], the interpreter's order (ddi8-on-win9x.md section
 * 6). The factors are VOP2 literals; VOP3 takes none on GCN 3.
 */
static void v9x_vi_ps20_post(V9X_VI_PS20_GEN *gen, const V9X_SM_INST *inst)
{
    static const v9x_u32 factor[16] = {
        0ul, 0x40000000ul, 0x40800000ul, 0x41000000ul,
        0ul, 0ul, 0ul, 0ul, 0ul, 0ul, 0ul, 0ul, 0ul,
        0x3e000000ul, 0x3e800000ul, 0x3f000000ul
    };
    v9x_u32 bits = factor[inst->dst.shift & 15u];
    v9x_u32 mask = v9x_vi_ps20_mask(inst);
    v9x_u32 k;

    for (k = 0ul; k < 4ul; ++k) {
        v9x_u32 v = V9X_VI_PS20_R_RESULT + k;

        if ((mask & (1ul << k)) == 0ul) {
            continue;
        }
        if (bits != 0ul) {
            v9x_vi_ps20_literal(gen, V9X_VI_VOP2_MUL_F32, v, bits);
        }
        if ((inst->dst.mod & V9X_SM_DST_SAT) != 0u) {
            v9x_vi_ps20_copy(gen, v, V9X_VI_VGPR(v), V9X_VI_CLAMP);
            continue;
        }
        v9x_vi_ps20_literal(gen, V9X_VI_VOP2_MAX_F32, v,
                            gen->max1x | V9X_VI_PS20_SIGN_BIT);
        v9x_vi_ps20_literal(gen, V9X_VI_VOP2_MIN_F32, v, gen->max1x);
    }
}

/* A 1.x arithmetic instruction into the result VGPRs, then its shift and
 * hold. */
static void v9x_vi_ps20_compute1x(V9X_VI_PS20_GEN *gen,
                                  const V9X_SM_INST *inst)
{
    gen->redirect = 1ul;
    v9x_vi_ps20_arithmetic(gen, inst);
    gen->redirect = 0ul;
    v9x_vi_ps20_post(gen, inst);
}

/* The result VGPRs into inst's destination, the channels it writes. */
static void v9x_vi_ps20_commit1x(V9X_VI_PS20_GEN *gen,
                                 const V9X_SM_INST *inst)
{
    v9x_u32 mask = v9x_vi_ps20_mask(inst);
    v9x_u32 k;

    for (k = 0ul; k < 4ul; ++k) {
        if ((mask & (1ul << k)) != 0ul) {
            v9x_vi_ps20_copy(gen, v9x_vi_ps20_dst(gen, inst, k),
                             V9X_VI_VGPR(V9X_VI_PS20_R_RESULT + k), 0ul);
        }
    }
}

/* ---- Texture ------------------------------------------------------- */

/* s_load_dwordx<dwords> of a table's dwords from index (the table's
 * address in sbase) into SGPRs from sdst. */
static void v9x_vi_ps20_load_at(V9X_VI_PS20_GEN *gen, v9x_u32 dwords,
                                v9x_u32 sdst, v9x_u32 sbase, v9x_u32 index)
{
    v9x_u32 w[2];

    if (v9x_vi_s_load(dwords, sdst, sbase, index * 4ul, w) == 0ul) {
        gen->unsupported = 1ul;
        return;
    }
    v9x_vi_ps20_put(gen, w, 2ul);
}

/* The same into the next free four (or more); returns the first. */
static v9x_u32 v9x_vi_ps20_load(V9X_VI_PS20_GEN *gen, v9x_u32 dwords,
                                v9x_u32 sbase, v9x_u32 index)
{
    v9x_u32 sdst = gen->s_next;

    gen->s_next += dwords < 4ul ? 4ul : dwords;
    if (gen->s_next > gen->s_limit) {
        gen->unsupported = 1ul;
        return V9X_VI_PS20_S_FIRST;
    }
    v9x_vi_ps20_load_at(gen, dwords, sdst, sbase, index);
    return sdst;
}

/* Where sampler's T# is (its S# eight SGPRs on): preloaded, or in a
 * window, loading it there first when no window holds it, the oldest
 * load replaced. Every sample waits for its result, so no lookup is in
 * flight on the window being replaced. */
static v9x_u32 v9x_vi_ps20_descriptors(V9X_VI_PS20_GEN *gen,
                                       v9x_u32 sampler)
{
    v9x_u32 at;
    v9x_u32 n;

    if (gen->windows == 0ul) {
        return gen->s_sampler[sampler];
    }
    for (n = 0ul; n < gen->windows; ++n) {
        if (gen->window_holds[n] == sampler) {
            return gen->window_first + V9X_VI_PS20_S_SAMPLER * n;
        }
    }
    n = gen->window_next;
    gen->window_next = (n + 1ul) % gen->windows;
    gen->window_holds[n] = sampler;
    at = gen->window_first + V9X_VI_PS20_S_SAMPLER * n;
    v9x_vi_ps20_load_at(gen, 8ul, at, V9X_VI_PS20_S_DESC,
                        V9X_VI_PS20_T_SHARP + 8ul * sampler);
    v9x_vi_ps20_load_at(gen, 4ul, at + 8ul, V9X_VI_PS20_S_DESC,
                        V9X_VI_PS20_S_SHARP + 4ul * sampler);
    v9x_vi_ps20_put1(gen, v9x_vi_s_waitcnt(V9X_VI_WAITCNT_ALL));
    return at;
}

/*
 * The direction in VGPRs base to base + 2 to a cube face and its
 * coordinates, as vi_ps11's (Mesa's ac_prepare_cube_coords): (sc / |ma| +
 * 1.5, tc / |ma| + 1.5, face). The 1.5 is not an inline constant and VOP3
 * takes no literal on GCN 3, so it is + 1.0 in the v_mad and + 0.5
 * after. The face is computed after sc, tc and ma, and its instruction
 * reads x y z before it writes over z.
 */
static void v9x_vi_ps20_cube(V9X_VI_PS20_GEN *gen, v9x_u32 base)
{
    v9x_u32 x = V9X_VI_VGPR(base);
    v9x_u32 y = V9X_VI_VGPR(base + 1ul);
    v9x_u32 z = V9X_VI_VGPR(base + 2ul);
    v9x_u32 sc = V9X_VI_PS20_R_CUBE_SC;
    v9x_u32 tc = V9X_VI_PS20_R_CUBE_TC;
    v9x_u32 ma = V9X_VI_PS20_R_CUBE_MA;
    v9x_u32 n;

    v9x_vi_ps20_alu(gen, V9X_VI_VOP3_CUBESC_F32, sc, x, y, z, 0ul);
    v9x_vi_ps20_alu(gen, V9X_VI_VOP3_CUBETC_F32, tc, x, y, z, 0ul);
    v9x_vi_ps20_alu(gen, V9X_VI_VOP3_CUBEMA_F32, ma, x, y, z, 0ul);
    v9x_vi_ps20_alu(gen, V9X_VI_VOP3_CUBEID_F32, base + 2ul, x, y, z, 0ul);
    v9x_vi_ps20_alu(gen, V9X_VI_PS20_RCP, ma,
                    V9X_VI_VGPR(ma) | V9X_VI_PS20_ABSOLUTE,
                    V9X_VI_PS20_ZERO, V9X_VI_PS20_ZERO, 0ul);
    v9x_vi_ps20_alu(gen, V9X_VI_VOP3_MAD_F32, base, V9X_VI_VGPR(sc),
                    V9X_VI_VGPR(ma), V9X_VI_PS20_ONE, 0ul);
    v9x_vi_ps20_alu(gen, V9X_VI_VOP3_MAD_F32, base + 1ul, V9X_VI_VGPR(tc),
                    V9X_VI_VGPR(ma), V9X_VI_PS20_ONE, 0ul);
    for (n = 0ul; n < 2ul; ++n) {
        v9x_vi_ps20_put1(gen, v9x_vi_vop2(V9X_VI_VOP2_ADD_F32, base + n,
                                          V9X_VI_PS20_HALF, base + n));
    }
}

/*
 * texld, texldp, texldb (texld page: a 2D sampler reads .xy, a cube
 * .xyz; texldp divides every coordinate by w; texldb adds w to the level
 * of detail, image_sample_b's first address VGPR). The coordinates are
 * copied into the address before the destination is written, so it may
 * be the coordinate register. The sampler's swizzle picks the channels.
 */
/* A sampler with no texture reads (0, 0, 0, 1), unsampled, as vi_ps11's
 * unbound stages (Direct3D's value for no texture); swizzle picks the
 * channels. */
static void v9x_vi_ps20_unbound(V9X_VI_PS20_GEN *gen,
                                const V9X_SM_INST *inst, v9x_u32 swizzle)
{
    v9x_u32 k;

    for (k = 0ul; k < 4ul; ++k) {
        v9x_u32 ch = (swizzle >> (2u * (unsigned)k)) & 3ul;

        if ((v9x_vi_ps20_mask(inst) & (1ul << k)) != 0ul) {
            v9x_vi_ps20_copy(gen, v9x_vi_ps20_dst(gen, inst, k),
                             ch == 3ul ? V9X_VI_PS20_ONE : V9X_VI_PS20_ZERO,
                             0ul);
        }
    }
}

/* The sample at the address VGPRs (a cube's already folded) through
 * sampler, into inst's destination, channel k the texel's swizzled
 * channel, clamped with clamp. op is image_sample's variant
 * (V9X_VI_MIMG_SAMPLE_B, _L, _D), or 0 for image_sample itself. */
static void v9x_vi_ps20_sample(V9X_VI_PS20_GEN *gen, const V9X_SM_INST *inst,
                               v9x_u32 sampler, int cube, v9x_u32 op,
                               v9x_u32 swizzle, v9x_u32 clamp)
{
    v9x_u32 t_sharp = v9x_vi_ps20_descriptors(gen, sampler);
    v9x_u32 w[2];
    v9x_u32 k;

    v9x_vi_image_sample(V9X_VI_PS20_R_TEXEL, V9X_VI_PS20_R_ADDR, t_sharp,
                        t_sharp + 8ul, V9X_VI_PS20_DMASK_RGBA, w);
    if (cube) {
        w[0] |= V9X_VI_MIMG_DA;
    }
    if (op != 0ul) {
        w[0] = (w[0] & ~V9X_VI_MIMG_OP_MASK) | op;
    }
    v9x_vi_ps20_put(gen, w, 2ul);
    v9x_vi_ps20_put1(gen, v9x_vi_s_waitcnt(V9X_VI_WAITCNT_ALL));

    for (k = 0ul; k < 4ul; ++k) {
        v9x_u32 ch = (swizzle >> (2u * (unsigned)k)) & 3ul;

        if ((v9x_vi_ps20_mask(inst) & (1ul << k)) != 0ul) {
            v9x_vi_ps20_copy(gen, v9x_vi_ps20_dst(gen, inst, k),
                             V9X_VI_VGPR(V9X_VI_PS20_R_TEXEL + ch), clamp);
        }
    }
}

static void v9x_vi_ps20_texture(V9X_VI_PS20_GEN *gen,
                                const V9X_SM_INST *inst)
{
    const V9X_SM_REG *coord = &inst->src[0];
    v9x_u32 sampler = inst->src[1].index;
    int cube = gen->sampler_type[sampler] == V9X_VI_PS20_DCL_CUBE;
    int volume = gen->sampler_type[sampler] == V9X_VI_PS20_DCL_VOLUME;
    int biased = inst->op == V9X_SM_OP_TEX &&
                 (inst->control & V9X_SM_TEX_BIAS) != 0u;
    v9x_u32 base = biased ? V9X_VI_PS20_R_ADDR + 1ul : V9X_VI_PS20_R_ADDR;
    v9x_u32 n = cube || volume ? 3ul : 2ul;
    v9x_u32 clamp = (inst->dst.mod & V9X_SM_DST_SAT) != 0u ? V9X_VI_CLAMP
                                                           : 0ul;
    v9x_u32 k;

    if ((gen->unbound & (1ul << sampler)) != 0ul) {
        v9x_vi_ps20_unbound(gen, inst, inst->src[1].swizzle);
        return;
    }

    /*
     * 3.0's texldl (texldl page: the level is src0.w) and texldd (texldd
     * page: src2 and src3 the x and y gradients). image_sample_l takes
     * the level after the coordinates, a cube's after its face;
     * image_sample_d takes ds/dx dt/dx ds/dy dt/dy before them, 2D only
     * here (the scan refuses a cube). Every source is read before the
     * destination is written.
     */
    if (inst->op == V9X_SM_OP_TEXLDL) {
        for (k = 0ul; k < n; ++k) {
            v9x_vi_ps20_copy(gen, V9X_VI_PS20_R_ADDR + k,
                             v9x_vi_ps20_source(gen, coord, 0ul, k), 0ul);
        }
        v9x_vi_ps20_copy(gen, V9X_VI_PS20_R_ADDR + n,
                         v9x_vi_ps20_source(gen, coord, 0ul, 3ul), 0ul);
        if (cube) {
            v9x_vi_ps20_cube(gen, V9X_VI_PS20_R_ADDR);
        }
        v9x_vi_ps20_sample(gen, inst, sampler, cube, V9X_VI_MIMG_SAMPLE_L,
                           inst->src[1].swizzle, clamp);
        return;
    }
    if (inst->op == V9X_SM_OP_TEXLDD) {
        for (k = 0ul; k < 2ul; ++k) {
            v9x_vi_ps20_copy(gen, V9X_VI_PS20_R_ADDR + k,
                             v9x_vi_ps20_source(gen, &inst->src[2], 0ul, k),
                             0ul);
            v9x_vi_ps20_copy(gen, V9X_VI_PS20_R_ADDR + 2ul + k,
                             v9x_vi_ps20_source(gen, &inst->src[3], 0ul, k),
                             0ul);
            v9x_vi_ps20_copy(gen, V9X_VI_PS20_R_ADDR + 4ul + k,
                             v9x_vi_ps20_source(gen, coord, 0ul, k), 0ul);
        }
        v9x_vi_ps20_sample(gen, inst, sampler, 0, V9X_VI_MIMG_SAMPLE_D,
                           inst->src[1].swizzle, clamp);
        return;
    }

    if ((inst->control & V9X_SM_TEX_PROJECT) != 0u) {
        v9x_vi_ps20_alu(gen, V9X_VI_PS20_RCP, V9X_VI_PS20_R_WORK,
                        v9x_vi_ps20_source(gen, coord, 0ul, 3ul),
                        V9X_VI_PS20_ZERO, V9X_VI_PS20_ZERO, 0ul);
        for (k = 0ul; k < n; ++k) {
            v9x_vi_ps20_alu(gen, V9X_VI_PS20_MUL, base + k,
                            v9x_vi_ps20_source(gen, coord, 0ul, k),
                            V9X_VI_VGPR(V9X_VI_PS20_R_WORK),
                            V9X_VI_PS20_ZERO, 0ul);
        }
    } else {
        for (k = 0ul; k < n; ++k) {
            v9x_vi_ps20_copy(gen, base + k,
                             v9x_vi_ps20_source(gen, coord, 0ul, k), 0ul);
        }
    }
    if (biased) {
        v9x_vi_ps20_copy(gen, V9X_VI_PS20_R_ADDR,
                         v9x_vi_ps20_source(gen, coord, 0ul, 3ul), 0ul);
    }
    if (cube) {
        v9x_vi_ps20_cube(gen, base);
    }
    v9x_vi_ps20_sample(gen, inst, sampler, cube,
                       biased ? V9X_VI_MIMG_SAMPLE_B : 0ul,
                       inst->src[1].swizzle, clamp);
}

/*
 * dsx and dsy (dsx/dsy pages): the source's rate of change across the
 * quad, its right column less its left (dsx) or its bottom row less its
 * top (dsy), the same in each lane of a row or column, as the
 * interpreter takes it. GCN has no derivative instruction: each channel
 * goes to R_WORK (modifiers applied), ds_swizzle_b32 in quad mode puts
 * the neighbour's and the lane's own row or column start in two address
 * VGPRs, and v_sub_f32 takes the difference (Mesa does the same on GFX6
 * and 7, which have no DPP). The swizzle reads 0 from a lane EXEC lacks;
 * whole-quad mode keeps every lane of the quad, outside dynamic flow.
 * M0 is set to -1 first, as LLVM does for every DS instruction on GFX6
 * and 7; the program's v_interps, the only M0 readers, are behind it.
 * Results go to the texel VGPRs first, so the destination may be the
 * source.
 */
#define V9X_VI_PS20_QUAD_RIGHT  V9X_VI_DS_QUAD(1, 1, 3, 3)
#define V9X_VI_PS20_QUAD_LEFT   V9X_VI_DS_QUAD(0, 0, 2, 2)
#define V9X_VI_PS20_QUAD_BOTTOM V9X_VI_DS_QUAD(2, 3, 2, 3)
#define V9X_VI_PS20_QUAD_TOP    V9X_VI_DS_QUAD(0, 1, 0, 1)
#define V9X_VI_PS20_M0_ALL      0xc1ul      /* inline -1 */

static void v9x_vi_ps20_derivative(V9X_VI_PS20_GEN *gen,
                                   const V9X_SM_INST *inst)
{
    int dsx = inst->op == V9X_SM_OP_DSX;
    v9x_u32 clamp = (inst->dst.mod & V9X_SM_DST_SAT) != 0u ? V9X_VI_CLAMP
                                                           : 0ul;
    v9x_u32 mask = v9x_vi_ps20_mask(inst);
    v9x_u32 k;

    v9x_vi_ps20_put1(gen, v9x_vi_s_mov_m0(V9X_VI_PS20_M0_ALL));
    for (k = 0ul; k < 4ul; ++k) {
        if ((mask & (1ul << k)) == 0ul) {
            continue;
        }
        v9x_vi_ps20_copy(gen, V9X_VI_PS20_R_WORK,
                         v9x_vi_ps20_source(gen, &inst->src[0], 0ul, k), 0ul);
        v9x_vi_ps20_put1(gen, V9X_VI_DS_WORD0(V9X_VI_DS_SWIZZLE_B32,
                                              dsx ? V9X_VI_PS20_QUAD_RIGHT
                                                  : V9X_VI_PS20_QUAD_BOTTOM));
        v9x_vi_ps20_put1(gen, V9X_VI_DS_WORD1(V9X_VI_PS20_R_ADDR,
                                              V9X_VI_PS20_R_WORK));
        v9x_vi_ps20_put1(gen, V9X_VI_DS_WORD0(V9X_VI_DS_SWIZZLE_B32,
                                              dsx ? V9X_VI_PS20_QUAD_LEFT
                                                  : V9X_VI_PS20_QUAD_TOP));
        v9x_vi_ps20_put1(gen, V9X_VI_DS_WORD1(V9X_VI_PS20_R_ADDR + 1ul,
                                              V9X_VI_PS20_R_WORK));
        v9x_vi_ps20_put1(gen, v9x_vi_s_waitcnt(V9X_VI_WAITCNT_ALL));
        v9x_vi_ps20_alu(gen, V9X_VI_PS20_SUB, V9X_VI_PS20_R_TEXEL + k,
                        V9X_VI_VGPR(V9X_VI_PS20_R_ADDR),
                        V9X_VI_VGPR(V9X_VI_PS20_R_ADDR + 1ul),
                        V9X_VI_PS20_ZERO, 0ul);
    }
    for (k = 0ul; k < 4ul; ++k) {
        if ((mask & (1ul << k)) != 0ul) {
            v9x_vi_ps20_copy(gen, v9x_vi_ps20_dst(gen, inst, k),
                             V9X_VI_VGPR(V9X_VI_PS20_R_TEXEL + k), clamp);
        }
    }
}

/*
 * A 1.4 texld or texcrd source's first n channels into the address
 * VGPRs: the register swizzled, then _dz or _dw (ps_1_4 modifiers page:
 * x and y over z or w, 1 where the divisor is 0, as the interpreter; z
 * and w left as read). The divisor is read from the register, so the
 * address VGPRs may already hold x and y.
 */
static void v9x_vi_ps20_coords14(V9X_VI_PS20_GEN *gen,
                                 const V9X_SM_REG *src, v9x_u32 n)
{
    V9X_SM_REG reg = *src;
    v9x_u32 d;
    v9x_u32 k;

    reg.mod = V9X_SM_SRC_NONE;
    for (k = 0ul; k < n; ++k) {
        v9x_vi_ps20_copy(gen, V9X_VI_PS20_R_ADDR + k,
                         v9x_vi_ps20_source(gen, &reg, 0ul, k), 0ul);
    }
    if (src->mod != V9X_SM_SRC_DZ && src->mod != V9X_SM_SRC_DW) {
        return;
    }
    d = v9x_vi_ps20_source(gen, &reg, 0ul,
                           src->mod == V9X_SM_SRC_DZ ? 2ul : 3ul);
    v9x_vi_ps20_alu(gen, V9X_VI_PS20_RCP, V9X_VI_PS20_R_WORK, d,
                    V9X_VI_PS20_ZERO, V9X_VI_PS20_ZERO, 0ul);
    v9x_vi_ps20_alu(gen, V9X_VI_VOPC_CMP_EQ_F32, V9X_VCC, d,
                    V9X_VI_PS20_ZERO, V9X_VI_PS20_ZERO, 0ul);
    for (k = 0ul; k < 2ul; ++k) {
        v9x_vi_ps20_alu(gen, V9X_VI_PS20_MUL, V9X_VI_PS20_R_ADDR + k,
                        V9X_VI_VGPR(V9X_VI_PS20_R_ADDR + k),
                        V9X_VI_VGPR(V9X_VI_PS20_R_WORK), V9X_VI_PS20_ZERO,
                        0ul);
        v9x_vi_ps20_alu(gen, V9X_VI_PS20_CNDMASK, V9X_VI_PS20_R_ADDR + k,
                        V9X_VI_VGPR(V9X_VI_PS20_R_ADDR + k),
                        V9X_VI_PS20_ONE, V9X_VCC, 0ul);
    }
}

/*
 * The 1.4 texture instructions (ddi9-on-win9x.md section 6's 1.4 table):
 * texld samples stage N, its destination's number, at the source's
 * coordinates (a cube stage's three, else two); texcrd copies all four;
 * texdepth makes r5.r / r5.g the pixel's depth, 1 where r5.g is 0. None
 * is shifted or held.
 */
static void v9x_vi_ps20_texture14(V9X_VI_PS20_GEN *gen,
                                  const V9X_SM_INST *inst)
{
    v9x_u32 stage = inst->dst.index;
    int cube = gen->sampler_type[stage] == V9X_VI_PS20_DCL_CUBE;
    v9x_u32 clamp = (inst->dst.mod & V9X_SM_DST_SAT) != 0u ? V9X_VI_CLAMP
                                                           : 0ul;
    v9x_u32 r = V9X_VI_PS20_R_TEMP + 4ul * V9X_VI_PS20_DEPTH_TEMP;
    v9x_u32 k;

    if (inst->op == V9X_SM_OP_TEXDEPTH) {
        v9x_vi_ps20_alu(gen, V9X_VI_PS20_RCP, V9X_VI_PS20_R_WORK,
                        V9X_VI_VGPR(r + 1ul), V9X_VI_PS20_ZERO,
                        V9X_VI_PS20_ZERO, 0ul);
        v9x_vi_ps20_alu(gen, V9X_VI_PS20_MUL, V9X_VI_PS20_R_DEPTH,
                        V9X_VI_VGPR(r), V9X_VI_VGPR(V9X_VI_PS20_R_WORK),
                        V9X_VI_PS20_ZERO, 0ul);
        v9x_vi_ps20_alu(gen, V9X_VI_VOPC_CMP_EQ_F32, V9X_VCC,
                        V9X_VI_VGPR(r + 1ul), V9X_VI_PS20_ZERO,
                        V9X_VI_PS20_ZERO, 0ul);
        v9x_vi_ps20_alu(gen, V9X_VI_PS20_CNDMASK, V9X_VI_PS20_R_DEPTH,
                        V9X_VI_VGPR(V9X_VI_PS20_R_DEPTH), V9X_VI_PS20_ONE,
                        V9X_VCC, 0ul);
        return;
    }
    if (inst->op == V9X_SM_OP_TEXCOORD) {
        v9x_vi_ps20_coords14(gen, &inst->src[0], 4ul);
        for (k = 0ul; k < 4ul; ++k) {
            if ((v9x_vi_ps20_mask(inst) & (1ul << k)) != 0ul) {
                v9x_vi_ps20_copy(gen, v9x_vi_ps20_dst(gen, inst, k),
                                 V9X_VI_VGPR(V9X_VI_PS20_R_ADDR + k), clamp);
            }
        }
        return;
    }
    if ((gen->unbound & (1ul << stage)) != 0ul) {
        v9x_vi_ps20_unbound(gen, inst, V9X_VI_PS20_IDENTITY);
        return;
    }
    v9x_vi_ps20_coords14(gen, &inst->src[0], cube ? 3ul : 2ul);
    if (cube) {
        v9x_vi_ps20_cube(gen, V9X_VI_PS20_R_ADDR);
    }
    v9x_vi_ps20_sample(gen, inst, stage, cube, 0, V9X_VI_PS20_IDENTITY,
                       clamp);
}

/* vdst = set . src.rgb, set's x y z in the VGPRs from tc; the source
 * with its modifier (_bx2) through v9x_vi_ps20_source. */
static void v9x_vi_ps20_dot11(V9X_VI_PS20_GEN *gen, v9x_u32 vdst, v9x_u32 tc,
                              const V9X_SM_REG *src)
{
    v9x_u32 k;

    v9x_vi_ps20_alu(gen, V9X_VI_PS20_MUL, vdst, V9X_VI_VGPR(tc),
                    v9x_vi_ps20_source(gen, src, 0ul, 0ul), V9X_VI_PS20_ZERO,
                    0ul);
    for (k = 1ul; k < 3ul; ++k) {
        v9x_vi_ps20_alu(gen, V9X_VI_VOP3_MAD_F32, vdst, V9X_VI_VGPR(tc + k),
                        v9x_vi_ps20_source(gen, src, 0ul, k),
                        V9X_VI_VGPR(vdst), 0ul);
    }
}

/* u or v (k 0 or 1) of set tc into vdst: divided by w on a projected
 * stage, the interpreter's rule for tex and texbem. */
static void v9x_vi_ps20_uv11(V9X_VI_PS20_GEN *gen, v9x_u32 vdst, v9x_u32 tc,
                             v9x_u32 k, int projected)
{
    if (!projected) {
        v9x_vi_ps20_copy(gen, vdst, V9X_VI_VGPR(tc + k), 0ul);
        return;
    }
    v9x_vi_ps20_alu(gen, V9X_VI_PS20_RCP, V9X_VI_PS20_R_WORK,
                    V9X_VI_VGPR(tc + 3ul), V9X_VI_PS20_ZERO, V9X_VI_PS20_ZERO,
                    0ul);
    v9x_vi_ps20_alu(gen, V9X_VI_PS20_MUL, vdst, V9X_VI_VGPR(tc + k),
                    V9X_VI_VGPR(V9X_VI_PS20_R_WORK), V9X_VI_PS20_ZERO, 0ul);
}

/*
 * The 1.1-1.3 texture instructions (ddi9-on-win9x.md section 6's
 * 1.1-1.3 table; ddi8-on-win9x.md section 6 for 1.1's): t N is written
 * from stage N and coordinate set N.
 *
 *   texcoord     the set's x y z clamped to [0, 1], w 1
 *   tex          stage N at the set's u v (over w where projected), a
 *                cube stage at its x y z
 *   texbem(l)    u + M00 r + M10 g, v + M01 r + M11 g; texbeml then
 *                scales rgb by b times the luminance scale plus offset
 *   texreg2*     the source's (a, r), (g, b) or (r, g[, b])
 *   texm3x2/3    pad rows dot the set with the source's rgb; the last
 *                samples them (tex), makes depth (texm3x2depth, z / w,
 *                1 where w is 0), writes them (texm3x3, w 1), or samples
 *                their reflection about the eye vector E, R = 2 (N.E) /
 *                (N.N) N - E (spec: E a constant; vspec: the sets' w)
 *   texdp3(tex)  the dot into all four, or sampled at (dot, 0)
 *
 * A lookup of a stage with no texture reads (0, 0, 0, 1), unscaled.
 */
static void v9x_vi_ps20_texture11(V9X_VI_PS20_GEN *gen,
                                  const V9X_SM_INST *inst)
{
    const V9X_SM_REG *src = &inst->src[0];
    v9x_u32 stage = inst->dst.index;
    v9x_u32 tc = V9X_VI_PS20_R_TEX + 4ul * stage;
    v9x_u32 addr = V9X_VI_PS20_R_ADDR;
    v9x_u32 work = V9X_VI_PS20_R_WORK;
    v9x_u32 scale = V9X_VI_PS20_R_SCALE;
    int cube = gen->sampler_type[stage] == V9X_VI_PS20_DCL_CUBE;
    int projected = (gen->projected & (1ul << stage)) != 0ul;
    int unbound = (gen->unbound & (1ul << stage)) != 0ul;
    v9x_u32 e[3];
    v9x_u32 m;
    v9x_u32 k;

    switch (inst->op) {
    case V9X_SM_OP_TEXCOORD:
        for (k = 0ul; k < 3ul; ++k) {
            v9x_vi_ps20_copy(gen, v9x_vi_ps20_dst(gen, inst, k),
                             V9X_VI_VGPR(tc + k), V9X_VI_CLAMP);
        }
        v9x_vi_ps20_copy(gen, v9x_vi_ps20_dst(gen, inst, 3ul),
                         V9X_VI_PS20_ONE, 0ul);
        return;

    case V9X_SM_OP_TEXM3X2PAD:
    case V9X_SM_OP_TEXM3X3PAD:
        v9x_vi_ps20_dot11(gen, V9X_VI_PS20_R_PAD + (gen->pads & 1ul), tc,
                          src);
        ++gen->pads;
        return;

    case V9X_SM_OP_TEXM3X2DEPTH:
        gen->pads = 0ul;
        v9x_vi_ps20_dot11(gen, work, tc, src);
        v9x_vi_ps20_alu(gen, V9X_VI_PS20_RCP, scale, V9X_VI_VGPR(work),
                        V9X_VI_PS20_ZERO, V9X_VI_PS20_ZERO, 0ul);
        v9x_vi_ps20_alu(gen, V9X_VI_PS20_MUL, V9X_VI_PS20_R_DEPTH,
                        V9X_VI_VGPR(V9X_VI_PS20_R_PAD), V9X_VI_VGPR(scale),
                        V9X_VI_PS20_ZERO, 0ul);
        v9x_vi_ps20_alu(gen, V9X_VI_VOPC_CMP_EQ_F32, V9X_VCC,
                        V9X_VI_VGPR(work), V9X_VI_PS20_ZERO, V9X_VI_PS20_ZERO,
                        0ul);
        v9x_vi_ps20_alu(gen, V9X_VI_PS20_CNDMASK, V9X_VI_PS20_R_DEPTH,
                        V9X_VI_VGPR(V9X_VI_PS20_R_DEPTH), V9X_VI_PS20_ONE,
                        V9X_VCC, 0ul);
        return;

    case V9X_SM_OP_TEXM3X3:
        gen->pads = 0ul;
        v9x_vi_ps20_dot11(gen, work, tc, src);
        for (k = 0ul; k < 2ul; ++k) {
            v9x_vi_ps20_copy(gen, v9x_vi_ps20_dst(gen, inst, k),
                             V9X_VI_VGPR(V9X_VI_PS20_R_PAD + k), 0ul);
        }
        v9x_vi_ps20_copy(gen, v9x_vi_ps20_dst(gen, inst, 2ul),
                         V9X_VI_VGPR(work), 0ul);
        v9x_vi_ps20_copy(gen, v9x_vi_ps20_dst(gen, inst, 3ul),
                         V9X_VI_PS20_ONE, 0ul);
        return;

    case V9X_SM_OP_TEXDP3:
        v9x_vi_ps20_dot11(gen, work, tc, src);
        for (k = 0ul; k < 4ul; ++k) {
            v9x_vi_ps20_copy(gen, v9x_vi_ps20_dst(gen, inst, k),
                             V9X_VI_VGPR(work), 0ul);
        }
        return;

    default:
        break;
    }

    /* The lookups. The last of a texm3x form ends its pad rows, sampled
     * or not. */
    if (inst->op == V9X_SM_OP_TEXM3X2TEX || inst->op == V9X_SM_OP_TEXM3X3TEX ||
        inst->op == V9X_SM_OP_TEXM3X3SPEC ||
        inst->op == V9X_SM_OP_TEXM3X3VSPEC) {
        gen->pads = 0ul;
    }
    if (unbound) {
        v9x_vi_ps20_unbound(gen, inst, V9X_VI_PS20_IDENTITY);
        return;
    }

    switch (inst->op) {
    case V9X_SM_OP_TEX:
        if (cube) {
            for (k = 0ul; k < 3ul; ++k) {
                v9x_vi_ps20_copy(gen, addr + k, V9X_VI_VGPR(tc + k), 0ul);
            }
            break;
        }
        v9x_vi_ps20_uv11(gen, addr, tc, 0ul, projected);
        v9x_vi_ps20_uv11(gen, addr + 1ul, tc, 1ul, projected);
        break;

    case V9X_SM_OP_TEXBEM:
    case V9X_SM_OP_TEXBEML:
        m = gen->s_bump[stage];
        if (m == V9X_VI_PS20_NONE) {
            gen->unsupported = 1ul;
            return;
        }
        for (k = 0ul; k < 2ul; ++k) {
            v9x_vi_ps20_uv11(gen, addr + k, tc, k, projected);
            v9x_vi_ps20_alu(gen, V9X_VI_VOP3_MAD_F32, addr + k, m + k,
                            v9x_vi_ps20_source(gen, src, 0ul, 0ul),
                            V9X_VI_VGPR(addr + k), 0ul);
            v9x_vi_ps20_alu(gen, V9X_VI_VOP3_MAD_F32, addr + k, m + 2ul + k,
                            v9x_vi_ps20_source(gen, src, 0ul, 1ul),
                            V9X_VI_VGPR(addr + k), 0ul);
        }
        if (inst->op == V9X_SM_OP_TEXBEML) {
            if (gen->s_lum[stage] == V9X_VI_PS20_NONE) {
                gen->unsupported = 1ul;
                return;
            }
            v9x_vi_ps20_alu(gen, V9X_VI_VOP3_MAD_F32, scale,
                            v9x_vi_ps20_source(gen, src, 0ul, 2ul),
                            gen->s_lum[stage], gen->s_lum[stage] + 1ul, 0ul);
        }
        break;

    case V9X_SM_OP_TEXREG2AR:
    case V9X_SM_OP_TEXREG2GB:
    case V9X_SM_OP_TEXREG2RGB:
    {
        static const v9x_u32 channels[3][3] = {
            { 3ul, 0ul, 2ul }, { 1ul, 2ul, 2ul }, { 0ul, 1ul, 2ul }
        };
        v9x_u32 form = inst->op == V9X_SM_OP_TEXREG2AR ? 0ul :
                       (inst->op == V9X_SM_OP_TEXREG2GB ? 1ul : 2ul);

        for (k = 0ul; k < (cube ? 3ul : 2ul); ++k) {
            v9x_vi_ps20_copy(gen, addr + k,
                             v9x_vi_ps20_source(gen, src, 0ul,
                                                channels[form][k]), 0ul);
        }
        break;
    }

    case V9X_SM_OP_TEXDP3TEX:
        v9x_vi_ps20_dot11(gen, addr, tc, src);
        v9x_vi_ps20_copy(gen, addr + 1ul, V9X_VI_PS20_ZERO, 0ul);
        break;

    case V9X_SM_OP_TEXM3X2TEX:
        v9x_vi_ps20_dot11(gen, addr + 1ul, tc, src);
        v9x_vi_ps20_copy(gen, addr, V9X_VI_VGPR(V9X_VI_PS20_R_PAD), 0ul);
        break;

    default:    /* texm3x3tex, texm3x3spec, texm3x3vspec */
        v9x_vi_ps20_dot11(gen, addr + 2ul, tc, src);
        for (k = 0ul; k < 2ul; ++k) {
            v9x_vi_ps20_copy(gen, addr + k,
                             V9X_VI_VGPR(V9X_VI_PS20_R_PAD + k), 0ul);
        }
        if (inst->op == V9X_SM_OP_TEXM3X3TEX) {
            break;
        }
        for (k = 0ul; k < 3ul; ++k) {
            e[k] = inst->op == V9X_SM_OP_TEXM3X3SPEC
                       ? v9x_vi_ps20_source(gen, &inst->src[1], 0ul, k)
                       : V9X_VI_VGPR(V9X_VI_PS20_R_TEX +
                                     4ul * (stage + k - 2ul) + 3ul);
        }
        /* work = N.E, scale = 2 / N.N, then each channel scale work N - E. */
        v9x_vi_ps20_alu(gen, V9X_VI_PS20_MUL, work, V9X_VI_VGPR(addr), e[0],
                        V9X_VI_PS20_ZERO, 0ul);
        v9x_vi_ps20_alu(gen, V9X_VI_PS20_MUL, scale, V9X_VI_VGPR(addr),
                        V9X_VI_VGPR(addr), V9X_VI_PS20_ZERO, 0ul);
        for (k = 1ul; k < 3ul; ++k) {
            v9x_vi_ps20_alu(gen, V9X_VI_VOP3_MAD_F32, work,
                            V9X_VI_VGPR(addr + k), e[k], V9X_VI_VGPR(work),
                            0ul);
            v9x_vi_ps20_alu(gen, V9X_VI_VOP3_MAD_F32, scale,
                            V9X_VI_VGPR(addr + k), V9X_VI_VGPR(addr + k),
                            V9X_VI_VGPR(scale), 0ul);
        }
        v9x_vi_ps20_alu(gen, V9X_VI_PS20_RCP, scale, V9X_VI_VGPR(scale),
                        V9X_VI_PS20_ZERO, V9X_VI_PS20_ZERO, 0ul);
        v9x_vi_ps20_alu(gen, V9X_VI_PS20_MUL, work, V9X_VI_VGPR(work),
                        V9X_VI_VGPR(scale), V9X_VI_PS20_ZERO, 0ul);
        v9x_vi_ps20_alu(gen, V9X_VI_PS20_MUL, work, V9X_VI_VGPR(work),
                        V9X_VI_PS20_TWO, V9X_VI_PS20_ZERO, 0ul);
        for (k = 0ul; k < 3ul; ++k) {
            v9x_vi_ps20_alu(gen, V9X_VI_VOP3_MAD_F32, addr + k,
                            V9X_VI_VGPR(work), V9X_VI_VGPR(addr + k),
                            e[k] | V9X_VI_PS20_NEGATE, 0ul);
        }
        break;
    }

    if (cube) {
        v9x_vi_ps20_cube(gen, addr);
    }
    v9x_vi_ps20_sample(gen, inst, stage, cube, 0, V9X_VI_PS20_IDENTITY, 0ul);
    if (inst->op == V9X_SM_OP_TEXBEML) {
        for (k = 0ul; k < 3ul; ++k) {
            v9x_u32 v = v9x_vi_ps20_dst(gen, inst, k);

            v9x_vi_ps20_alu(gen, V9X_VI_PS20_MUL, v, V9X_VI_VGPR(v),
                            V9X_VI_VGPR(scale), V9X_VI_PS20_ZERO, 0ul);
        }
    }
}

/* ---- Scan and build ------------------------------------------------ */

/* The parameter an input register is interpolated from, or NONE. */
static v9x_u32 v9x_vi_ps20_param(v9x_u32 file, v9x_u32 index)
{
    if (file == V9X_SM_FILE_INPUT && index < V9X_VI_PS20_COLORS) {
        return V9X_VI_PS20_PARAM_COLOR + index;
    }
    if (file == V9X_SM_FILE_TEXTURE && index < V9X_VI_PS20_TEXCOORDS) {
        return V9X_VI_PS20_PARAM_TEXTURE + index;
    }
    return V9X_VI_PS20_NONE;
}

/*
 * v#[aL]'s reach from input base: the run of declared inputs base,
 * base + 1, ... whose parameters' VGPRs follow one another four apart,
 * all interpolated, since v_movrels steps through VGPRs (v9x_vi_ps20_
 * register). TEXCOORD0-7 then COLOR0-1 in register order is one run.
 * aL past the run reads whatever VGPRs follow it: the ps_3_0 registers
 * page leaves an index past the declared inputs undefined, and nothing
 * here can bound aL, which the application sets. 0 when base itself is
 * not declared.
 */
static int v9x_vi_ps20_relative(V9X_VI_PS20_SCAN *scan, v9x_u32 base)
{
    v9x_u32 first;
    v9x_u32 j;

    if (base >= V9X_VI_PS20_INPUTS30 ||
        scan->input_param[base] == V9X_VI_PS20_NONE) {
        return 0;
    }
    first = v9x_vi_ps20_param_vgpr(scan->input_param[base]);
    for (j = 0ul; base + j < V9X_VI_PS20_INPUTS30; ++j) {
        v9x_u32 p = scan->input_param[base + j];

        if (p == V9X_VI_PS20_NONE ||
            v9x_vi_ps20_param_vgpr(p) != first + 4ul * j) {
            break;
        }
        scan->params |= 1ul << p;
    }
    return 1;
}

/* A register read: in range for the version (1.4's t registers only
 * through texld, texcrd and texkill), and what it loads. */
static int v9x_vi_ps20_read(V9X_VI_PS20_SCAN *scan, const V9X_SM_REG *reg,
                            v9x_u32 rows)
{
    v9x_u32 temps = scan->ps14 != 0ul ? V9X_VI_PS20_TEMPS14
                                      : V9X_VI_PS20_TEMPS;
    v9x_u32 constants = scan->ps14 != 0ul || scan->legacy != 0ul
                            ? V9X_VI_PS20_CONSTS14
                            : V9X_VI_PS20_CONSTANTS;
    v9x_u32 r;

    if (scan->legacy != 0ul) {
        temps = V9X_VI_PS20_TEMPS11;
    }
    /* 3.0's one relative address, v#[aL], inside a loop (not in a
     * matrix form's rows). */
    if (reg->rel != 0u) {
        return scan->sm3 != 0ul && reg->file == V9X_SM_FILE_INPUT &&
               reg->rel_file == V9X_SM_FILE_LOOP && scan->loops != 0ul &&
               rows == 0ul && v9x_vi_ps20_relative(scan, reg->index);
    }
    for (r = 0ul; r < (rows == 0ul ? 1ul : rows); ++r) {
        v9x_u32 index = (v9x_u32)reg->index + r;
        v9x_u32 param = v9x_vi_ps20_param(reg->file, index);

        /* 3.0: v# by its dcl's semantic; there is no t#. */
        if (scan->sm3 != 0ul && (reg->file == V9X_SM_FILE_INPUT ||
                                 reg->file == V9X_SM_FILE_TEXTURE)) {
            if (reg->file != V9X_SM_FILE_INPUT ||
                index >= V9X_VI_PS20_INPUTS30 ||
                scan->input_param[index] == V9X_VI_PS20_NONE) {
                return 0;
            }
            scan->params |= 1ul << scan->input_param[index];
            continue;
        }
        /* 3.0: vPos and vFace, from the SPI's own inputs. */
        if (scan->sm3 != 0ul && reg->file == V9X_SM_FILE_MISCTYPE) {
            if (index == V9X_VI_PS20_MISC_POSITION) {
                scan->position = 1ul;
            } else if (index == V9X_VI_PS20_MISC_FACE) {
                scan->face = 1ul;
            } else {
                return 0;
            }
            continue;
        }
        /* 1.1-1.3: t# is a texture register, loaded by nothing. */
        if (scan->legacy != 0ul && reg->file == V9X_SM_FILE_TEXTURE) {
            if (index >= V9X_VI_PS20_STAGES11) {
                return 0;
            }
            continue;
        }

        if (scan->ps14 != 0ul && reg->file == V9X_SM_FILE_TEXTURE &&
            index >= V9X_VI_PS20_STAGES14) {
            return 0;
        }
        if (param != V9X_VI_PS20_NONE) {
            scan->params |= 1ul << param;
        } else if (reg->file == V9X_SM_FILE_CONST && index < constants) {
            scan->constants |= 1ul << index;
        } else if (reg->file == V9X_SM_FILE_CONST && scan->sm3 != 0ul &&
                   index < V9X_VI_PS20_CONSTANTS30) {
            scan->high = 1ul;   /* c32-c223: windows, from HIGH */
        } else if (reg->file == V9X_SM_FILE_TEMP &&
                   index < (scan->sm3 != 0ul ? V9X_VI_PS20_TEMPS30
                                             : temps)) {
            if (index >= scan->temps_top) {
                scan->temps_top = index + 1ul;
            }
        } else {
            return 0;
        }
    }
    return 1;
}

/* Whether op is a ps_1_4 instruction this lowering emits (ps_1_4
 * instructions page, less the declarations handled apart). */
static int v9x_vi_ps20_known14(v9x_u32 op)
{
    switch (op) {
    case V9X_SM_OP_MOV:
    case V9X_SM_OP_ADD:
    case V9X_SM_OP_SUB:
    case V9X_SM_OP_MAD:
    case V9X_SM_OP_MUL:
    case V9X_SM_OP_DP3:
    case V9X_SM_OP_DP4:
    case V9X_SM_OP_LRP:
    case V9X_SM_OP_CND:
    case V9X_SM_OP_CMP:
    case V9X_SM_OP_BEM:
    case V9X_SM_OP_TEX:
    case V9X_SM_OP_TEXCOORD:
    case V9X_SM_OP_TEXKILL:
    case V9X_SM_OP_TEXDEPTH:
    case V9X_SM_OP_PHASE:
        return 1;
    default:
        return 0;
    }
}

/* Whether a 1.4 arithmetic source modifier is one the page allows. */
static int v9x_vi_ps20_mod14(v9x_u32 mod)
{
    switch (mod) {
    case V9X_SM_SRC_NONE:
    case V9X_SM_SRC_NEG:
    case V9X_SM_SRC_BIAS:
    case V9X_SM_SRC_BIASNEG:
    case V9X_SM_SRC_SIGN:
    case V9X_SM_SRC_SIGNNEG:
    case V9X_SM_SRC_COMP:
    case V9X_SM_SRC_X2:
    case V9X_SM_SRC_X2NEG:
        return 1;
    default:
        return 0;
    }
}

/*
 * Read a ps_1_4 program: what it loads, and whether everything in it is
 * 1.4 this translates. Stage N's type comes from desc->cube (1.4
 * declares no samplers). A co-issued instruction must follow an
 * arithmetic one and write other channels, so the pair's results can
 * share the result VGPRs. 0 when it is not.
 */
static int v9x_vi_ps20_scan14(const V9X_SM_PROGRAM *program,
                              const struct v9x_vi_ps20_desc *desc,
                              V9X_VI_PS20_GEN *gen, V9X_VI_PS20_SCAN *scan)
{
    v9x_u32 previous = 0ul;     /* the last arithmetic mask, else 0 */
    v9x_u32 i;
    v9x_u32 s;

    for (i = 0ul; i < program->count; ++i) {
        const V9X_SM_INST *inst = &program->inst[i];
        const V9X_SM_REG *dst = &inst->dst;
        v9x_u32 mask = (v9x_u32)dst->mask & 0xful;
        v9x_u32 shift = (v9x_u32)dst->shift & 15ul;
        int coissued = (inst->flags & V9X_SM_INST_COISSUE) != 0u;

        if (inst->op == V9X_SM_OP_NOP || inst->op == V9X_SM_OP_DEF) {
            continue;
        }
        if (!v9x_vi_ps20_known14(inst->op) ||
            (inst->flags & V9X_SM_INST_PREDICATED) != 0u ||
            (coissued && (previous == 0ul || (previous & mask) != 0ul))) {
            return 0;
        }
        previous = 0ul;

        switch (inst->op) {
        case V9X_SM_OP_PHASE:
            continue;
        case V9X_SM_OP_TEXKILL:
            if ((dst->file != V9X_SM_FILE_TEMP &&
                 dst->file != V9X_SM_FILE_TEXTURE) ||
                !v9x_vi_ps20_read(scan, dst, 0ul)) {
                return 0;
            }
            scan->kills = 1ul;
            continue;
        case V9X_SM_OP_TEXDEPTH:
            if (dst->file != V9X_SM_FILE_TEMP ||
                dst->index != V9X_VI_PS20_DEPTH_TEMP) {
                return 0;
            }
            scan->depth = 1ul;
            continue;
        default:
            break;
        }

        if (dst->file != V9X_SM_FILE_TEMP ||
            dst->index >= V9X_VI_PS20_TEMPS14 || dst->rel != 0u ||
            (dst->mod & ~(V9X_SM_DST_SAT | V9X_SM_DST_PP)) != 0u) {
            return 0;
        }

        /* texld and texcrd: t or (texld only) r, with _dz or _dw. */
        if (inst->op == V9X_SM_OP_TEX || inst->op == V9X_SM_OP_TEXCOORD) {
            const V9X_SM_REG *src = &inst->src[0];

            if (shift != 0ul || inst->sources < 1u ||
                (src->file != V9X_SM_FILE_TEXTURE &&
                 !(src->file == V9X_SM_FILE_TEMP &&
                   inst->op == V9X_SM_OP_TEX)) ||
                (src->mod != V9X_SM_SRC_NONE && src->mod != V9X_SM_SRC_DZ &&
                 src->mod != V9X_SM_SRC_DW) ||
                !v9x_vi_ps20_read(scan, src, 0ul)) {
                return 0;
            }
            if (inst->op == V9X_SM_OP_TEX) {
                scan->samplers |= 1ul << dst->index;
                gen->sampler_type[dst->index] = V9X_VI_PS20_DCL_2D;
                if ((desc->cube & (1ul << dst->index)) != 0ul) {
                    gen->sampler_type[dst->index] = V9X_VI_PS20_DCL_CUBE;
                    scan->cube |= 1ul << dst->index;
                }
            }
            continue;
        }

        /* Arithmetic: the shifts _x2 _x4 _x8 _d2 _d4 _d8 (or none). */
        if (shift > 3ul && shift < 13ul) {
            return 0;
        }
        for (s = 0ul; s < inst->sources && s < 4ul; ++s) {
            const V9X_SM_REG *src = &inst->src[s];

            if (src->file == V9X_SM_FILE_TEXTURE ||
                !v9x_vi_ps20_mod14(src->mod) ||
                !v9x_vi_ps20_read(scan, src, 0ul)) {
                return 0;
            }
        }
        if (inst->op == V9X_SM_OP_BEM) {
            if ((mask & ~3ul) != 0ul) {
                return 0;
            }
            scan->bump |= 1ul << dst->index;
        }
        previous = coissued ? 0ul : mask;
    }
    return 1;
}

/* Whether op is an instruction this lowering emits. */
static int v9x_vi_ps20_known(v9x_u32 op)
{
    switch (op) {
    case V9X_SM_OP_MOV:
    case V9X_SM_OP_ADD:
    case V9X_SM_OP_SUB:
    case V9X_SM_OP_MAD:
    case V9X_SM_OP_MUL:
    case V9X_SM_OP_RCP:
    case V9X_SM_OP_RSQ:
    case V9X_SM_OP_DP3:
    case V9X_SM_OP_DP4:
    case V9X_SM_OP_MIN:
    case V9X_SM_OP_MAX:
    case V9X_SM_OP_EXP:
    case V9X_SM_OP_LOG:
    case V9X_SM_OP_LRP:
    case V9X_SM_OP_FRC:
    case V9X_SM_OP_M4X4:
    case V9X_SM_OP_M4X3:
    case V9X_SM_OP_M3X4:
    case V9X_SM_OP_M3X3:
    case V9X_SM_OP_M3X2:
    case V9X_SM_OP_POW:
    case V9X_SM_OP_CRS:
    case V9X_SM_OP_ABS:
    case V9X_SM_OP_NRM:
    case V9X_SM_OP_SINCOS:
    case V9X_SM_OP_CMP:
    case V9X_SM_OP_DP2ADD:
    case V9X_SM_OP_TEX:
    case V9X_SM_OP_TEXKILL:
        return 1;
    default:
        return 0;
    }
}

/* 3.0's lookups with their own level of detail, and the derivatives
 * (slice 5d); the scan takes them for a 3.0 program only. */
static int v9x_vi_ps20_known30(v9x_u32 op)
{
    return op == V9X_SM_OP_TEXLDL || op == V9X_SM_OP_TEXLDD ||
           op == V9X_SM_OP_DSX || op == V9X_SM_OP_DSY;
}

/* A lookup: its sampler is src1. */
static int v9x_vi_ps20_lookup(v9x_u32 op)
{
    return op == V9X_SM_OP_TEX || op == V9X_SM_OP_TEXLDL ||
           op == V9X_SM_OP_TEXLDD;
}

/* Read the program: what it loads, and whether everything in it is
 * 2.0 this translates. 0 when it is not. */
/* The 1.1-1.3 texture instructions: 0 for one that is not, else what it
 * samples: NONE nothing, 2D a 2D stage, CUBE a cube stage, EITHER. */
#define V9X_VI_PS20_TEX11_NOT     0ul
#define V9X_VI_PS20_TEX11_NONE    1ul
#define V9X_VI_PS20_TEX11_2D      2ul
#define V9X_VI_PS20_TEX11_CUBE    3ul
#define V9X_VI_PS20_TEX11_EITHER  4ul

static v9x_u32 v9x_vi_ps20_tex11(v9x_u32 op)
{
    switch (op) {
    case V9X_SM_OP_TEXCOORD:
    case V9X_SM_OP_TEXKILL:
    case V9X_SM_OP_TEXM3X2PAD:
    case V9X_SM_OP_TEXM3X3PAD:
    case V9X_SM_OP_TEXM3X2DEPTH:
    case V9X_SM_OP_TEXM3X3:
    case V9X_SM_OP_TEXDP3:
        return V9X_VI_PS20_TEX11_NONE;
    case V9X_SM_OP_TEXBEM:
    case V9X_SM_OP_TEXBEML:
    case V9X_SM_OP_TEXREG2AR:
    case V9X_SM_OP_TEXREG2GB:
    case V9X_SM_OP_TEXM3X2TEX:
    case V9X_SM_OP_TEXDP3TEX:
        return V9X_VI_PS20_TEX11_2D;
    case V9X_SM_OP_TEXM3X3TEX:
    case V9X_SM_OP_TEXM3X3SPEC:
    case V9X_SM_OP_TEXM3X3VSPEC:
        return V9X_VI_PS20_TEX11_CUBE;
    case V9X_SM_OP_TEX:
    case V9X_SM_OP_TEXREG2RGB:
        return V9X_VI_PS20_TEX11_EITHER;
    default:
        return V9X_VI_PS20_TEX11_NOT;
    }
}

/* Whether op is a 1.1-1.3 arithmetic instruction at minor (instructions
 * page: dp4 and cmp from 1.2). */
static int v9x_vi_ps20_arith11(v9x_u32 op, v9x_u32 minor)
{
    switch (op) {
    case V9X_SM_OP_MOV:
    case V9X_SM_OP_ADD:
    case V9X_SM_OP_SUB:
    case V9X_SM_OP_MAD:
    case V9X_SM_OP_MUL:
    case V9X_SM_OP_DP3:
    case V9X_SM_OP_LRP:
    case V9X_SM_OP_CND:
        return 1;
    case V9X_SM_OP_DP4:
    case V9X_SM_OP_CMP:
        return minor >= 2ul;
    default:
        return 0;
    }
}

/* The interpolated set s reads, for a 1.1-1.3 texture instruction. */
static void v9x_vi_ps20_set11(V9X_VI_PS20_SCAN *scan, v9x_u32 set)
{
    scan->params |= 1ul << (V9X_VI_PS20_PARAM_TEXTURE + set);
}

/*
 * Read a ps_1_1-1_3 program (ddi9-on-win9x.md section 6's 1.1-1.3 table).
 * A texture instruction writes t N, N 0 to 3, and reads set N; its source
 * is an earlier texture register, unswizzled, plain or _bx2. A texm3x
 * form's pad rows must come straight before its last instruction, and
 * nothing else in between. Stage types come from desc->cube; a stage of
 * the wrong type is refused. Co-issue as 1.4's. 0 when it is not.
 */
static int v9x_vi_ps20_scan11(const V9X_SM_PROGRAM *program,
                              const struct v9x_vi_ps20_desc *desc,
                              V9X_VI_PS20_GEN *gen, V9X_VI_PS20_SCAN *scan)
{
    v9x_u32 previous = 0ul;     /* the last arithmetic mask, else 0 */
    v9x_u32 pads = 0ul;         /* pad rows waiting for their last  */
    v9x_u32 pad_rows = 0ul;     /* 2 for texm3x2pad, 3 for texm3x3pad */
    v9x_u32 i;
    v9x_u32 s;

    for (i = 0ul; i < program->count; ++i) {
        const V9X_SM_INST *inst = &program->inst[i];
        const V9X_SM_REG *dst = &inst->dst;
        v9x_u32 mask = (v9x_u32)dst->mask & 0xful;
        v9x_u32 shift = (v9x_u32)dst->shift & 15ul;
        v9x_u32 kind = v9x_vi_ps20_tex11(inst->op);
        int coissued = (inst->flags & V9X_SM_INST_COISSUE) != 0u;
        int cube;

        if (inst->op == V9X_SM_OP_NOP || inst->op == V9X_SM_OP_DEF) {
            continue;
        }
        if ((inst->flags & V9X_SM_INST_PREDICATED) != 0u ||
            (coissued && (previous == 0ul || (previous & mask) != 0ul))) {
            return 0;
        }
        previous = 0ul;

        if (kind != V9X_VI_PS20_TEX11_NOT) {
            v9x_u32 stage = dst->index;
            int padded = inst->op == V9X_SM_OP_TEXM3X2PAD ||
                         inst->op == V9X_SM_OP_TEXM3X3PAD;
            int last2 = inst->op == V9X_SM_OP_TEXM3X2TEX ||
                        inst->op == V9X_SM_OP_TEXM3X2DEPTH;
            int last3 = inst->op == V9X_SM_OP_TEXM3X3TEX ||
                        inst->op == V9X_SM_OP_TEXM3X3SPEC ||
                        inst->op == V9X_SM_OP_TEXM3X3VSPEC ||
                        inst->op == V9X_SM_OP_TEXM3X3;

            if (dst->file != V9X_SM_FILE_TEXTURE ||
                stage >= V9X_VI_PS20_STAGES11 || dst->rel != 0u ||
                dst->mod != 0u || shift != 0ul) {
                return 0;
            }

            /* The texm3x sequences: pads, then the last, nothing between;
             * the pad rows are set m, m + 1 (, m + 2) by the registers. */
            if (padded) {
                v9x_u32 rows = inst->op == V9X_SM_OP_TEXM3X2PAD ? 2ul : 3ul;

                if ((pads != 0ul && pad_rows != rows) || pads + 1ul >= rows) {
                    return 0;
                }
                pad_rows = rows;
                ++pads;
            } else if (last2 || last3) {
                if (pads != (last2 ? 1ul : 2ul) ||
                    pad_rows != (last2 ? 2ul : 3ul)) {
                    return 0;
                }
                pads = 0ul;
            } else if (pads != 0ul) {
                return 0;
            }

            /* The source: an earlier texture register (texreg2*, texbem,
             * the dot forms), plain or _bx2; texm3x3spec's second a
             * constant, plain. */
            for (s = 0ul; s < inst->sources && s < 2ul; ++s) {
                const V9X_SM_REG *src = &inst->src[s];

                if (src->swizzle != V9X_VI_PS20_IDENTITY || src->rel != 0u) {
                    return 0;
                }
                if (s == 1ul) {
                    if (inst->op != V9X_SM_OP_TEXM3X3SPEC ||
                        src->file != V9X_SM_FILE_CONST ||
                        src->mod != V9X_SM_SRC_NONE ||
                        !v9x_vi_ps20_read(scan, src, 0ul)) {
                        return 0;
                    }
                    continue;
                }
                if (src->file != V9X_SM_FILE_TEXTURE || src->index >= stage ||
                    (src->mod != V9X_SM_SRC_NONE &&
                     src->mod != V9X_SM_SRC_SIGN)) {
                    return 0;
                }
            }

            /* The interpolated sets read: set N, and for texm3x3vspec the
             * eye vector in the three sets' w. texreg2* read none. */
            if (inst->op != V9X_SM_OP_TEXREG2AR &&
                inst->op != V9X_SM_OP_TEXREG2GB &&
                inst->op != V9X_SM_OP_TEXREG2RGB) {
                v9x_vi_ps20_set11(scan, stage);
            }
            if (inst->op == V9X_SM_OP_TEXM3X3VSPEC) {
                if (stage < 2ul) {
                    return 0;
                }
                v9x_vi_ps20_set11(scan, stage - 1ul);
                v9x_vi_ps20_set11(scan, stage - 2ul);
            }

            cube = (desc->cube & (1ul << stage)) != 0ul;
            if ((kind == V9X_VI_PS20_TEX11_2D && cube) ||
                (kind == V9X_VI_PS20_TEX11_CUBE && !cube)) {
                return 0;
            }
            if (kind != V9X_VI_PS20_TEX11_NONE) {
                scan->samplers |= 1ul << stage;
                gen->sampler_type[stage] = cube ? V9X_VI_PS20_DCL_CUBE
                                                : V9X_VI_PS20_DCL_2D;
                if (cube) {
                    scan->cube |= 1ul << stage;
                }
            }
            if (inst->op == V9X_SM_OP_TEXBEM ||
                inst->op == V9X_SM_OP_TEXBEML) {
                scan->bump |= 1ul << stage;
            }
            if (inst->op == V9X_SM_OP_TEXBEML) {
                scan->lum |= 1ul << stage;
            }
            if (inst->op == V9X_SM_OP_TEXKILL) {
                scan->kills = 1ul;
            }
            if (inst->op == V9X_SM_OP_TEXM3X2DEPTH) {
                scan->depth = 1ul;
            }
            continue;
        }

        /* Arithmetic: r0-r1 or t0-t3; shifts _x2 _x4 _d2 (or none). */
        if (pads != 0ul || !v9x_vi_ps20_arith11(inst->op, program->minor) ||
            (dst->file != V9X_SM_FILE_TEMP &&
             dst->file != V9X_SM_FILE_TEXTURE) ||
            dst->index >= (dst->file == V9X_SM_FILE_TEMP
                               ? V9X_VI_PS20_TEMPS11
                               : V9X_VI_PS20_STAGES11) ||
            dst->rel != 0u ||
            (dst->mod & ~(V9X_SM_DST_SAT | V9X_SM_DST_PP)) != 0u ||
            (shift != 0ul && shift != 1ul && shift != 2ul && shift != 15ul)) {
            return 0;
        }
        for (s = 0ul; s < inst->sources && s < 4ul; ++s) {
            const V9X_SM_REG *src = &inst->src[s];

            if (!v9x_vi_ps20_mod14(src->mod) ||
                src->mod == V9X_SM_SRC_X2 || src->mod == V9X_SM_SRC_X2NEG ||
                !v9x_vi_ps20_read(scan, src, 0ul)) {
                return 0;
            }
        }
        previous = coissued ? 0ul : mask;
    }
    return pads == 0ul;
}

/* The instruction index of label n, or NONE. */
static v9x_u32 v9x_vi_ps20_label(const V9X_SM_PROGRAM *program, v9x_u32 n)
{
    v9x_u32 i;

    for (i = 0ul; i < program->count; ++i) {
        if (program->inst[i].op == V9X_SM_OP_LABEL &&
            program->inst[i].src[0].index == n) {
            return i;
        }
    }
    return V9X_VI_PS20_NONE;
}

/* A flow condition's operand: b n or p0 (one channel by its swizzle). */
static int v9x_vi_ps20_flag30(V9X_VI_PS20_SCAN *scan, const V9X_SM_REG *reg)
{
    if (reg->rel != 0u) {
        return 0;
    }
    if (reg->file == V9X_SM_FILE_CONSTBOOL && reg->index < 16u) {
        scan->bools |= 1ul << reg->index;
        return reg->mod == V9X_SM_SRC_NONE;
    }
    return reg->file == V9X_SM_FILE_PREDICATE && reg->index == 0u &&
           (reg->mod == V9X_SM_SRC_NONE || reg->mod == V9X_SM_SRC_NOT);
}

/*
 * One 3.0 flow-control instruction's operands (slice 5b): 1 when it is
 * one and they are taken, 0 when it is one and they are not, -1 when it
 * is not a flow instruction. The structure is the walk's.
 */
static int v9x_vi_ps20_flow30(V9X_VI_PS20_SCAN *scan, const V9X_SM_INST *inst)
{
    switch (inst->op) {
    case V9X_SM_OP_DEFI:
    case V9X_SM_OP_DEFB:
        return inst->dst.index < 16u;
    case V9X_SM_OP_IF:
        return v9x_vi_ps20_flag30(scan, &inst->src[0]);
    case V9X_SM_OP_IFC:
    case V9X_SM_OP_BREAKC:
        return inst->control >= V9X_SM_CMP_GT &&
               inst->control <= V9X_SM_CMP_LE &&
               v9x_vi_ps20_read(scan, &inst->src[0], 0ul) &&
               v9x_vi_ps20_read(scan, &inst->src[1], 0ul);
    case V9X_SM_OP_ENDLOOP:
        if (scan->loops != 0ul) {
            --scan->loops;
        }
        return 1;
    case V9X_SM_OP_ELSE:
    case V9X_SM_OP_ENDIF:
    case V9X_SM_OP_ENDREP:
    case V9X_SM_OP_BREAK:
    case V9X_SM_OP_RET:
    case V9X_SM_OP_LABEL:
    case V9X_SM_OP_CALL:
        return 1;
    case V9X_SM_OP_REP:
        if (inst->src[0].file != V9X_SM_FILE_CONSTINT ||
            inst->src[0].index >= 16u) {
            return 0;
        }
        scan->ints |= 1ul << inst->src[0].index;
        return 1;
    case V9X_SM_OP_LOOP:
        /* aL is read through v#[aL] only (v9x_vi_ps20_relative). */
        if (inst->src[1].file != V9X_SM_FILE_CONSTINT ||
            inst->src[1].index >= 16u) {
            return 0;
        }
        scan->ints |= 1ul << inst->src[1].index;
        ++scan->loops;
        return 1;
    case V9X_SM_OP_BREAKP:
        return v9x_vi_ps20_flag30(scan, &inst->src[0]) &&
               inst->src[0].file == V9X_SM_FILE_PREDICATE;
    case V9X_SM_OP_CALLNZ:
        return v9x_vi_ps20_flag30(scan, &inst->src[1]);
    case V9X_SM_OP_SETP:
        return inst->dst.file == V9X_SM_FILE_PREDICATE &&
               inst->dst.index == 0u &&
               inst->control >= V9X_SM_CMP_GT &&
               inst->control <= V9X_SM_CMP_LE &&
               (inst->flags & V9X_SM_INST_PREDICATED) == 0u &&
               v9x_vi_ps20_read(scan, &inst->src[0], 0ul) &&
               v9x_vi_ps20_read(scan, &inst->src[1], 0ul);
    default:
        return -1;
    }
}

/*
 * Walk a 3.0 program's flow from start: the main program (to its ret,
 * a label or the end) or, in_label, a subroutine body (to its ret). Each
 * if must close, each loop end its own kind, each break sit inside a loop
 * of the same body, each call find its label within four calls. *most
 * gets the highest flow SGPR count reached from base (an if 2, a loop 6,
 * a callnz 2 around its body). 0 when the structure is not taken.
 */
static int v9x_vi_ps20_walk30(const V9X_SM_PROGRAM *program, v9x_u32 start,
                              int in_label, v9x_u32 base, v9x_u32 calls,
                              v9x_u32 *most)
{
    v9x_u32 kind[V9X_VI_PS20_NEST];
    v9x_u32 depth = 0ul;
    v9x_u32 loops = 0ul;
    v9x_u32 now = base;
    v9x_u32 i;

    for (i = start; i < program->count; ++i) {
        const V9X_SM_INST *inst = &program->inst[i];
        v9x_u32 target;

        switch (inst->op) {
        case V9X_SM_OP_IF:
        case V9X_SM_OP_IFC:
            if (depth >= V9X_VI_PS20_NEST) {
                return 0;
            }
            kind[depth++] = V9X_SM_OP_IF;
            now += V9X_VI_PS20_IF_SGPRS;
            break;
        case V9X_SM_OP_ELSE:
            if (depth == 0ul || kind[depth - 1ul] != V9X_SM_OP_IF) {
                return 0;
            }
            break;
        case V9X_SM_OP_ENDIF:
            if (depth == 0ul || kind[depth - 1ul] != V9X_SM_OP_IF) {
                return 0;
            }
            --depth;
            now -= V9X_VI_PS20_IF_SGPRS;
            break;
        case V9X_SM_OP_REP:
        case V9X_SM_OP_LOOP:
            if (depth >= V9X_VI_PS20_NEST) {
                return 0;
            }
            kind[depth++] = inst->op;
            ++loops;
            now += V9X_VI_PS20_LOOP_SGPRS;
            break;
        case V9X_SM_OP_ENDREP:
        case V9X_SM_OP_ENDLOOP:
            if (depth == 0ul ||
                kind[depth - 1ul] != (inst->op == V9X_SM_OP_ENDREP
                                          ? V9X_SM_OP_REP : V9X_SM_OP_LOOP)) {
                return 0;
            }
            --depth;
            --loops;
            now -= V9X_VI_PS20_LOOP_SGPRS;
            break;
        case V9X_SM_OP_BREAK:
        case V9X_SM_OP_BREAKC:
        case V9X_SM_OP_BREAKP:
            if (loops == 0ul) {
                return 0;
            }
            break;
        case V9X_SM_OP_CALL:
        case V9X_SM_OP_CALLNZ:
            target = v9x_vi_ps20_label(program, inst->src[0].index);
            if (calls >= V9X_VI_PS20_CALLS || target == V9X_VI_PS20_NONE ||
                !v9x_vi_ps20_walk30(program, target + 1ul, 1,
                                    now + (inst->op == V9X_SM_OP_CALLNZ
                                               ? V9X_VI_PS20_IF_SGPRS : 0ul),
                                    calls + 1ul, most)) {
                return 0;
            }
            break;
        case V9X_SM_OP_RET:
            return depth == 0ul;
        case V9X_SM_OP_LABEL:
            return !in_label && depth == 0ul;
        default:
            break;
        }
        if (now > *most) {
            *most = now;
        }
    }
    return !in_label && depth == 0ul;
}

static int v9x_vi_ps20_scan(const V9X_SM_PROGRAM *program,
                            const struct v9x_vi_ps20_desc *desc,
                            V9X_VI_PS20_GEN *gen, V9X_VI_PS20_SCAN *scan)
{
    v9x_u32 i;
    v9x_u32 s;
    v9x_u32 graded = 0ul;   /* bit N: texldd looks up sampler N */

    scan->constants = 0ul;
    scan->params = 0ul;
    scan->samplers = 0ul;
    scan->cube = 0ul;
    scan->volume = 0ul;
    scan->kills = 0ul;
    scan->depth = 0ul;
    scan->ps14 = 0ul;
    scan->bump = 0ul;
    scan->legacy = 0ul;
    scan->lum = 0ul;
    scan->ints = 0ul;
    scan->bools = 0ul;
    scan->flow_sgprs = 0ul;
    scan->position = 0ul;
    scan->face = 0ul;
    scan->loops = 0ul;
    scan->high = 0ul;
    scan->temps_top = 0ul;
    scan->sm3 = 0ul;
    for (i = 0ul; i < V9X_VI_PS20_INPUTS30; ++i) {
        scan->input_param[i] = V9X_VI_PS20_NONE;
    }
    if (program->pixel && program->major == 1ul && program->minor == 4ul) {
        scan->ps14 = 1ul;
        return v9x_vi_ps20_scan14(program, desc, gen, scan);
    }
    if (program->pixel && program->major == 1ul && program->minor >= 1ul &&
        program->minor <= 3ul) {
        scan->legacy = 1ul;
        return v9x_vi_ps20_scan11(program, desc, gen, scan);
    }
    /* ps_3_0's first slice (the PS 3.0 step): straight-line programs in
     * 2.0's instruction set and registers, their inputs by semantic.
     * Flow control, vPos and vFace, the 3.0-only instructions, r12 and
     * up, and c32 and up are refused here for now. */
    if (program->pixel && program->major == 3ul && program->minor == 0ul) {
        scan->sm3 = 1ul;
    } else if (!program->pixel || program->major != 2ul ||
               program->minor != 0ul) {
        return 0;
    }
    for (i = 0ul; i < program->count; ++i) {
        const V9X_SM_INST *inst = &program->inst[i];
        const V9X_SM_REG *dst = &inst->dst;

        if (inst->op == V9X_SM_OP_NOP || inst->op == V9X_SM_OP_DEF) {
            continue;
        }
        if (inst->op == V9X_SM_OP_DCL) {
            /* 3.0: an input's semantic is its parameter: COLORk k,
             * TEXCOORDk 2 + k. vPos and vFace (the misc file, no
             * usage) are what their reads ask of the SPI. */
            if (scan->sm3 != 0ul && dst->file == V9X_SM_FILE_MISCTYPE) {
                if (dst->index > V9X_VI_PS20_MISC_FACE) {
                    return 0;
                }
                continue;
            }
            if (scan->sm3 != 0ul && dst->file == V9X_SM_FILE_INPUT) {
                if (dst->index >= V9X_VI_PS20_INPUTS30) {
                    return 0;
                }
                if (inst->imm[0] == V9X_VI_PS20_USAGE_COLOR &&
                    inst->imm[1] < V9X_VI_PS20_COLORS) {
                    scan->input_param[dst->index] =
                        V9X_VI_PS20_PARAM_COLOR + inst->imm[1];
                } else if (inst->imm[0] == V9X_VI_PS20_USAGE_TEXCOORD &&
                           inst->imm[1] < V9X_VI_PS20_TEXCOORDS) {
                    scan->input_param[dst->index] =
                        V9X_VI_PS20_PARAM_TEXTURE + inst->imm[1];
                } else {
                    return 0;
                }
                continue;
            }
            if (scan->sm3 != 0ul && dst->file != V9X_SM_FILE_SAMPLER) {
                return 0;
            }
            if (dst->file != V9X_SM_FILE_SAMPLER) {
                continue;
            }
            if (dst->index >= V9X_VI_PS20_SAMPLERS ||
                (inst->imm[2] != V9X_VI_PS20_DCL_2D &&
                 inst->imm[2] != V9X_VI_PS20_DCL_CUBE &&
                 inst->imm[2] != V9X_VI_PS20_DCL_VOLUME)) {
                return 0;
            }
            gen->sampler_type[dst->index] = inst->imm[2];
            if (inst->imm[2] == V9X_VI_PS20_DCL_CUBE) {
                scan->cube |= 1ul << dst->index;
            }
            if (inst->imm[2] == V9X_VI_PS20_DCL_VOLUME) {
                scan->volume |= 1ul << dst->index;
            }
            continue;
        }
        /* 3.0: flow control's own operands; the walk below checks the
         * structure. */
        if (scan->sm3 != 0ul) {
            int flow = v9x_vi_ps20_flow30(scan, inst);

            if (flow == 0) {
                return 0;
            }
            if (flow == 1) {
                continue;
            }
        }
        if (!v9x_vi_ps20_known(inst->op) &&
            !(scan->sm3 != 0ul && v9x_vi_ps20_known30(inst->op))) {
            return 0;
        }
        if (inst->op == V9X_SM_OP_TEXLDD) {
            graded |= 1ul << (inst->src[1].index & 15u);
        }
        /* A predicated instruction: 3.0 arithmetic under p0, plain or
         * negated; not a lookup, a derivative or a kill. */
        if ((inst->flags & V9X_SM_INST_PREDICATED) != 0u &&
            (scan->sm3 == 0ul || v9x_vi_ps20_lookup(inst->op) ||
             v9x_vi_ps20_known30(inst->op) ||
             inst->op == V9X_SM_OP_TEXKILL ||
             !v9x_vi_ps20_flag30(scan, &inst->pred) ||
             inst->pred.file != V9X_SM_FILE_PREDICATE)) {
            return 0;
        }

        /* texkill reads the register its operand names (3.0: r# or v#). */
        if (inst->op == V9X_SM_OP_TEXKILL) {
            if ((dst->file != V9X_SM_FILE_TEMP &&
                 dst->file != V9X_SM_FILE_TEXTURE &&
                 !(scan->sm3 != 0ul && dst->file == V9X_SM_FILE_INPUT)) ||
                !v9x_vi_ps20_read(scan, dst, 0ul)) {
                return 0;
            }
            scan->kills = 1ul;
            continue;
        }

        for (s = 0ul; s < inst->sources && s < 4ul; ++s) {
            const V9X_SM_REG *src = &inst->src[s];

            if (v9x_vi_ps20_lookup(inst->op) && s == 1ul) {
                if (src->file != V9X_SM_FILE_SAMPLER ||
                    src->index >= V9X_VI_PS20_SAMPLERS) {
                    return 0;
                }
                scan->samplers |= 1ul << src->index;
                continue;
            }
            /* sincos's two constant sources are not read. */
            if (inst->op == V9X_SM_OP_SINCOS && s > 0ul) {
                continue;
            }
            if (!v9x_vi_ps20_read(scan, src,
                                  s == 1ul ? v9x_vi_ps20_rows(inst->op)
                                           : 0ul)) {
                return 0;
            }
        }

        if ((dst->mod & ~(V9X_SM_DST_SAT | V9X_SM_DST_PP)) != 0u ||
            dst->rel != 0u) {
            return 0;
        }
        if (dst->file == V9X_SM_FILE_DEPTHOUT && dst->index == 0u) {
            scan->depth = 1ul;
        } else if (dst->file == V9X_SM_FILE_TEMP &&
                   dst->index < (scan->sm3 != 0ul ? V9X_VI_PS20_TEMPS30
                                                  : V9X_VI_PS20_TEMPS)) {
            if ((v9x_u32)dst->index >= scan->temps_top) {
                scan->temps_top = (v9x_u32)dst->index + 1ul;
            }
        } else if (!(dst->file == V9X_SM_FILE_COLOROUT &&
                     dst->index == 0u)) {
            return 0;       /* oC1-oC3 among them */
        }
    }

    /* Every sampler looked up must be declared; texldd's 2D (a cube's
     * gradients would need its face transform, not done here). */
    for (s = 0ul; s < V9X_VI_PS20_SAMPLERS; ++s) {
        if ((scan->samplers & (1ul << s)) != 0ul &&
            gen->sampler_type[s] == 0ul) {
            return 0;
        }
        if ((graded & (1ul << s)) != 0ul &&
            gen->sampler_type[s] != V9X_VI_PS20_DCL_2D) {
            return 0;
        }
    }
    /* 3.0: the flow's structure, and the SGPRs its deepest point needs,
     * within what the table can give up. */
    if (scan->sm3 != 0ul &&
        (!v9x_vi_ps20_walk30(program, 0ul, 0, 0ul, 0ul, &scan->flow_sgprs) ||
         scan->flow_sgprs > V9X_VI_PS20_FLOW_SGPRS)) {
        return 0;
    }
    return 1;
}

/* The VGPRs parameter p is interpolated into. */
static v9x_u32 v9x_vi_ps20_param_vgpr(v9x_u32 p)
{
    if (p == V9X_VI_PS20_PARAM_FOG) {
        return V9X_VI_PS20_R_FOG;
    }
    if (p >= V9X_VI_PS20_PARAM_TEXTURE) {
        return V9X_VI_PS20_R_TEX + 4ul * (p - V9X_VI_PS20_PARAM_TEXTURE);
    }
    return V9X_VI_PS20_R_COLOR + 4ul * (p - V9X_VI_PS20_PARAM_COLOR);
}

/* Parameter attr's first channels into VGPRs from vdst: p1 and p2, but the
 * first `flat` channels as the first vertex left them, and then any left
 * from PARAM_SMOOTH (vi_ps20.h). */
static void v9x_vi_ps20_interp(V9X_VI_PS20_GEN *gen, v9x_u32 vdst,
                               v9x_u32 attr, v9x_u32 channels, v9x_u32 flat)
{
    v9x_u32 c;

    for (c = 0ul; c < channels; ++c) {
        if (c < flat) {
            v9x_vi_ps20_put1(gen, v9x_vi_vintrp(V9X_VI_VINTRP_MOV_F32,
                                                vdst + c,
                                                V9X_VI_VINTRP_SRC_P0, attr,
                                                c));
            continue;
        }
        if (flat != 0ul) {
            attr = V9X_VI_PS20_PARAM_SMOOTH;
        }
        v9x_vi_ps20_put1(gen, v9x_vi_vintrp(V9X_VI_VINTRP_P1_F32, vdst + c,
                                            0ul, attr, c));
        v9x_vi_ps20_put1(gen, v9x_vi_vintrp(V9X_VI_VINTRP_P2_F32, vdst + c,
                                            1ul, attr, c));
    }
}

static v9x_u32 v9x_vi_ps20_count(v9x_u32 bits)
{
    v9x_u32 n = 0ul;

    while (bits != 0ul) {
        bits &= bits - 1ul;
        ++n;
    }
    return n;
}

/* Every sampler the program reads, loaded now. */
static void v9x_vi_ps20_preload_samplers(V9X_VI_PS20_GEN *gen,
                                         const V9X_VI_PS20_SCAN *scan)
{
    v9x_u32 n;

    for (n = 0ul; n < V9X_VI_PS20_SAMPLERS; ++n) {
        if ((scan->samplers & (1ul << n)) == 0ul) {
            continue;
        }
        gen->s_sampler[n] = v9x_vi_ps20_load(
            gen, 8ul, V9X_VI_PS20_S_DESC, V9X_VI_PS20_T_SHARP + 8ul * n);
        (void)v9x_vi_ps20_load(gen, 4ul, V9X_VI_PS20_S_DESC,
                               V9X_VI_PS20_S_SHARP + 4ul * n);
    }
}

/*
 * Place the fog colour, the constants and the samplers' descriptors in
 * the SGPRs, in the first of these that fits:
 *
 *   1. everything loaded now;
 *   2. the constants loaded now, the samplers through windows (all that
 *      fit beside the constants, at least one);
 *   3. the constants through windows: the samplers loaded now if that
 *      leaves CONST_LEAST windows, else through as many sampler windows
 *      as leave them; the constants get the rest.
 *
 * 88 SGPRs, less four for fog, always reach 3, so nothing ps_2_0 allows
 * (32 constants, 16 samplers) is refused for room.
 */
static int v9x_vi_ps20_place(V9X_VI_PS20_GEN *gen,
                             const V9X_VI_PS20_SCAN *scan, v9x_u32 fog)
{
    v9x_u32 constants = v9x_vi_ps20_count(scan->constants);
    v9x_u32 samplers = v9x_vi_ps20_count(scan->samplers);
    v9x_u32 room;
    v9x_u32 n;
    int constants_loaded = 0;
    int samplers_loaded = 0;

    if (fog != 0ul) {
        gen->s_fog = v9x_vi_ps20_load(gen, 4ul, V9X_VI_PS20_S_CONST,
                                      V9X_VI_PS20_FOG);
    }
    /* 1.4's bump matrices, beside the fog block: at most six, and with
     * eight constants and six stages windows still fit. */
    for (n = 0ul; n < V9X_VI_PS20_STAGES14; ++n) {
        if ((scan->bump & (1ul << n)) != 0ul) {
            gen->s_bump[n] = v9x_vi_ps20_load(gen, 4ul, V9X_VI_PS20_S_CONST,
                                              V9X_VI_PS20_BUMP + 4ul * n);
        }
    }
    /* And 1.1-1.3's texbeml terms: at most four blocks. */
    for (n = 0ul; n < V9X_VI_PS20_STAGES11; ++n) {
        if ((scan->lum & (1ul << n)) != 0ul) {
            gen->s_lum[n] = v9x_vi_ps20_load(gen, 4ul, V9X_VI_PS20_S_CONST,
                                             V9X_VI_PS20_LUMINANCE + 4ul * n);
        }
    }
    /* And 3.0's loop counts (each i# read, its four dwords) and booleans
     * (four to a block), before the constants: flow reads them all. */
    for (n = 0ul; n < 16ul; ++n) {
        if ((scan->ints & (1ul << n)) != 0ul) {
            gen->s_int[n] = v9x_vi_ps20_load(gen, 4ul, V9X_VI_PS20_S_CONST,
                                             V9X_VI_PS20_INTS + 4ul * n);
        }
    }
    for (n = 0ul; n < 4ul; ++n) {
        if ((scan->bools & (0xful << (4ul * n))) != 0ul) {
            gen->s_bool[n] = v9x_vi_ps20_load(gen, 4ul, V9X_VI_PS20_S_CONST,
                                              V9X_VI_PS20_BOOLS + 4ul * n);
        }
    }
    /* 3.0's c32 up: the SGPR pair each window load's computed address
     * goes in (v9x_vi_ps20_need_constants), from the pool like any
     * block, four taken so the windows stay four-aligned for
     * s_load_dwordx4. Not the top of the 96: the first card run put it
     * at s94-s95 and the draw wrote no pixel. */
    if (scan->high != 0ul) {
        gen->s_high = gen->s_next;
        gen->s_next += 4ul;
    }
    room = gen->s_limit - gen->s_next;

    /* 3.0's c32 up are never preloaded (192 of them would not fit), so a
     * program reading any windows all its constants. */
    if (scan->high == 0ul &&
        (4ul * constants + V9X_VI_PS20_S_SAMPLER * samplers <= room ||
         4ul * constants + V9X_VI_PS20_S_SAMPLER <= room)) {
        for (n = 0ul; n < V9X_VI_PS20_CONSTANTS; ++n) {
            if ((scan->constants & (1ul << n)) != 0ul) {
                gen->s_const[n] = v9x_vi_ps20_load(
                    gen, 4ul, V9X_VI_PS20_S_CONST,
                    V9X_VI_PS20_CONST + 4ul * n);
            }
        }
        constants_loaded = 1;
        if (gen->s_next + V9X_VI_PS20_S_SAMPLER * samplers <=
            gen->s_limit) {
            v9x_vi_ps20_preload_samplers(gen, scan);
            return gen->unsupported == 0ul;
        }
        gen->windows = (gen->s_limit - gen->s_next) /
                       V9X_VI_PS20_S_SAMPLER;
    } else if (V9X_VI_PS20_S_SAMPLER * samplers +
               4ul * V9X_VI_PS20_CONST_LEAST <= room) {
        v9x_vi_ps20_preload_samplers(gen, scan);
        samplers_loaded = 1;
    } else {
        gen->windows = (room - 4ul * V9X_VI_PS20_CONST_LEAST) /
                       V9X_VI_PS20_S_SAMPLER;
    }

    if (gen->windows > V9X_VI_PS20_WINDOWS) {
        gen->windows = V9X_VI_PS20_WINDOWS;
    }
    if (gen->windows > samplers) {
        gen->windows = samplers;
    }
    if (samplers != 0ul && !samplers_loaded && gen->windows == 0ul) {
        return 0;
    }
    gen->window_first = gen->s_next;
    gen->s_next += V9X_VI_PS20_S_SAMPLER * gen->windows;

    /* The constants not loaded above get windows of their own. */
    if ((constants != 0ul || scan->high != 0ul) && !constants_loaded) {
        gen->const_windows = (gen->s_limit - gen->s_next) / 4ul;
        if (gen->const_windows > V9X_VI_PS20_CONST_WINDOWS) {
            gen->const_windows = V9X_VI_PS20_CONST_WINDOWS;
        }
        if (gen->const_windows < V9X_VI_PS20_CONST_LEAST) {
            return 0;
        }
        gen->const_first = gen->s_next;
        gen->s_next += 4ul * gen->const_windows;
    }
    return gen->unsupported == 0ul;
}

/*
 * Before an instruction, with the constants in windows: every constant it
 * reads into a window, the least recently used window not needed by this
 * instruction replaced, then a wait for the loads. An instruction reads at
 * most CONST_LEAST constants (an m4x4's four rows and a constant src0),
 * so the windows always hold all of one instruction's.
 */
static void v9x_vi_ps20_need_constants(V9X_VI_PS20_GEN *gen,
                                       const V9X_SM_INST *inst)
{
    v9x_u32 loaded = 0ul;
    v9x_u32 s;
    v9x_u32 r;
    v9x_u32 n;

    ++gen->const_stamp;
    for (s = 0ul; s < inst->sources && s < 4ul; ++s) {
        const V9X_SM_REG *src = &inst->src[s];
        v9x_u32 rows = s == 1ul ? v9x_vi_ps20_rows(inst->op) : 0ul;

        if (src->file != V9X_SM_FILE_CONST ||
            (inst->op == V9X_SM_OP_SINCOS && s > 0ul)) {
            continue;
        }
        for (r = 0ul; r < (rows == 0ul ? 1ul : rows); ++r) {
            v9x_u32 index = (v9x_u32)src->index + r;
            v9x_u32 victim = V9X_VI_PS20_NONE;

            for (n = 0ul; n < gen->const_windows; ++n) {
                if (gen->const_holds[n] == index) {
                    break;
                }
            }
            if (n < gen->const_windows) {
                gen->const_used[n] = gen->const_stamp;
                continue;
            }
            for (n = 0ul; n < gen->const_windows; ++n) {
                if (gen->const_used[n] == gen->const_stamp) {
                    continue;   /* this instruction's */
                }
                if (victim == V9X_VI_PS20_NONE ||
                    gen->const_used[n] < gen->const_used[victim]) {
                    victim = n;
                }
            }
            if (victim == V9X_VI_PS20_NONE) {
                gen->unsupported = 1ul;
                return;
            }
            gen->const_holds[victim] = index;
            gen->const_used[victim] = gen->const_stamp;
            /* c32 up: the table's HIGH block is past an SMRD's reach
             * from s0:s1 and s4:s5 on GCN 1 (1020 bytes, cik_shader.h),
             * so its address goes in s_high first: s_add_u32 with the
             * byte offset, s_addc_u32 for the carry. SCC is not live
             * here: flow's compare and branch are emitted together. */
            if (index >= V9X_VI_PS20_CONSTANTS) {
                v9x_vi_ps20_put1(gen, V9X_VI_SOP2(V9X_VI_SOP2_ADD_U32,
                                                  gen->s_high,
                                                  V9X_VI_PS20_S_DESC,
                                                  V9X_VI_LITERAL));
                v9x_vi_ps20_put1(gen, 4ul * (V9X_VI_PS20_CONST_TABLE +
                                             v9x_vi_ps20_const_at(index)));
                v9x_vi_ps20_put1(gen, V9X_VI_SOP2(V9X_VI_SOP2_ADDC_U32,
                                                  gen->s_high + 1ul,
                                                  V9X_VI_PS20_S_DESC + 1ul,
                                                  V9X_VI_PS20_ZERO));
                v9x_vi_ps20_load_at(gen, 4ul,
                                    gen->const_first + 4ul * victim,
                                    gen->s_high, 0ul);
            } else {
                v9x_vi_ps20_load_at(gen, 4ul,
                                    gen->const_first + 4ul * victim,
                                    V9X_VI_PS20_S_CONST,
                                    V9X_VI_PS20_CONST + 4ul * index);
            }
            loaded = 1ul;
        }
    }
    if (loaded != 0ul) {
        v9x_vi_ps20_put1(gen, v9x_vi_s_waitcnt(V9X_VI_WAITCNT_ALL));
    }
}

/* ---- 3.0 flow control (slice 5b) ----------------------------------- */

/* VOPC v_cmp_*_f32 for a D3DSPC compare (vi_shader.h's 40h-4Fh run):
 * ordered, except NE, which holds for NaN as the interpreter's != does
 * (v_cmp_neq_f32). */
#define V9X_VI_PS20_CMP_EQ_F32  0x42ul
#define V9X_VI_PS20_CMP_LE_F32  0x43ul
#define V9X_VI_PS20_CMP_NEQ_F32 0x4dul

static v9x_u32 v9x_vi_ps20_compare(v9x_u32 control)
{
    switch (control) {
    case V9X_SM_CMP_GT: return V9X_VI_VOPC_CMP_GT_F32;
    case V9X_SM_CMP_EQ: return V9X_VI_PS20_CMP_EQ_F32;
    case V9X_SM_CMP_GE: return V9X_VI_VOPC_CMP_GE_F32;
    case V9X_SM_CMP_LT: return V9X_VI_VOPC_CMP_LT_F32;
    case V9X_SM_CMP_NE: return V9X_VI_PS20_CMP_NEQ_F32;
    default:            return V9X_VI_PS20_CMP_LE_F32;
    }
}

/* VCC = the condition, per active lane (a VOPC leaves the others 0):
 * src0.x CMP src1.x for ifc and breakc; b n (a float 1.0 or 0.0 in an
 * SGPR) or p0's swizzled channel (negated by NOT) for the rest. */
static void v9x_vi_ps20_condition(V9X_VI_PS20_GEN *gen,
                                  const V9X_SM_INST *inst, v9x_u32 flag)
{
    const V9X_SM_REG *reg = &inst->src[flag];
    v9x_u32 operand;

    if (inst->op == V9X_SM_OP_IFC || inst->op == V9X_SM_OP_BREAKC) {
        v9x_vi_ps20_alu(gen, v9x_vi_ps20_compare(inst->control), V9X_VCC,
                        v9x_vi_ps20_source(gen, &inst->src[0], 0ul, 0ul),
                        v9x_vi_ps20_source(gen, &inst->src[1], 0ul, 0ul),
                        V9X_VI_PS20_ZERO, 0ul);
        return;
    }
    if (reg->file == V9X_SM_FILE_CONSTBOOL) {
        operand = gen->s_bool[reg->index / 4u] + (reg->index & 3u);
    } else {
        operand = V9X_VI_VGPR(V9X_VI_PS20_R_PRED +
                              ((v9x_u32)reg->swizzle & 3ul));
    }
    v9x_vi_ps20_alu(gen, reg->mod == V9X_SM_SRC_NOT ? V9X_VI_PS20_CMP_EQ_F32
                                                    : V9X_VI_PS20_CMP_NEQ_F32,
                    V9X_VCC, operand, V9X_VI_PS20_ZERO, V9X_VI_PS20_ZERO, 0ul);
}

/* The innermost open loop's broken-lanes pair, or NONE. */
static v9x_u32 v9x_vi_ps20_broken(const V9X_VI_PS20_GEN *gen)
{
    v9x_u32 d = gen->flow_depth;

    while (d > 0ul) {
        --d;
        if (gen->flow_kind[d] == V9X_VI_PS20_KIND_LOOP) {
            return gen->flow_sgpr[d] + 2ul;
        }
    }
    return V9X_VI_PS20_NONE;
}

static void v9x_vi_ps20_andn2_broken(V9X_VI_PS20_GEN *gen)
{
    v9x_u32 broken = v9x_vi_ps20_broken(gen);

    if (broken != V9X_VI_PS20_NONE) {
        v9x_vi_ps20_put1(gen, V9X_VI_SOP2(V9X_VI_SOP2_ANDN2_B64, V9X_VI_EXEC,
                                          V9X_VI_EXEC, broken));
    }
}

/* Open an if (or a callnz) on the condition in VCC: its saved EXEC in two
 * flow SGPRs, EXEC narrowed to the lanes the condition holds in. */
static void v9x_vi_ps20_open_if(V9X_VI_PS20_GEN *gen)
{
    v9x_u32 saved = gen->flow_next;

    gen->flow_kind[gen->flow_depth] = V9X_VI_PS20_KIND_IF;
    gen->flow_sgpr[gen->flow_depth] = saved;
    ++gen->flow_depth;
    gen->flow_next += V9X_VI_PS20_IF_SGPRS;
    v9x_vi_ps20_put1(gen, V9X_VI_SOP1(V9X_VI_SOP1_AND_SAVEEXEC_B64, saved,
                                      V9X_VCC));
}

/* Close an if: the saved EXEC back, less the innermost loop's broken
 * lanes (the interpreter's ENDIF). */
static void v9x_vi_ps20_close_if(V9X_VI_PS20_GEN *gen)
{
    --gen->flow_depth;
    gen->flow_next -= V9X_VI_PS20_IF_SGPRS;
    v9x_vi_ps20_put1(gen, v9x_vi_s_mov_b64(V9X_VI_EXEC,
                                           gen->flow_sgpr[gen->flow_depth]));
    v9x_vi_ps20_andn2_broken(gen);
}

/* The constant windows forgotten: a loop's back edge reaches code whose
 * windows were placed for its first pass. */
static void v9x_vi_ps20_forget_windows(V9X_VI_PS20_GEN *gen)
{
    v9x_u32 n;

    for (n = 0ul; n < V9X_VI_PS20_WINDOWS; ++n) {
        gen->window_holds[n] = V9X_VI_PS20_NONE;
    }
    for (n = 0ul; n < V9X_VI_PS20_CONST_WINDOWS; ++n) {
        gen->const_holds[n] = V9X_VI_PS20_NONE;
    }
}

/* A SOPP branch at word `at` to word `to`, as its signed dword offset. */
static void v9x_vi_ps20_patch(V9X_VI_PS20_GEN *gen, v9x_u32 at, v9x_u32 op,
                              v9x_u32 to)
{
    if (at < gen->capacity) {
        gen->words[at] = V9X_VI_SOPP(op, (to - at - 1ul) & 0xfffful);
    }
}

/*
 * rep or loop over i n's count (rep and loop pages: x, here held to 0-255
 * in the table): the entry EXEC and an empty broken mask in flow SGPRs,
 * the count copied into a third. The top leaves when the count is spent
 * or no lane is left; each pass ends by counting down, taking EXEC back
 * to the entry lanes not broken, and branching to the top.
 */
/* A rep (al 0) or loop (al 1) on i n. A loop also keeps aL in its sixth
 * SGPR: i n's y to start, z added each turn (loop page), the innermost
 * loop's the one v#[aL] reads; a rep leaves aL as it was, the
 * interpreter's rule. */
static void v9x_vi_ps20_open_loop(V9X_VI_PS20_GEN *gen, v9x_u32 n,
                                  int al)
{
    v9x_u32 base = gen->flow_next;
    v9x_u32 d = gen->flow_depth;

    gen->flow_kind[d] = V9X_VI_PS20_KIND_LOOP;
    gen->flow_sgpr[d] = base;
    gen->flow_int[d] = al ? n : V9X_VI_PS20_NONE;
    gen->flow_al[d] = gen->s_al;
    ++gen->flow_depth;
    gen->flow_next += V9X_VI_PS20_LOOP_SGPRS;
    v9x_vi_ps20_put1(gen, v9x_vi_s_mov_b64(base, V9X_VI_EXEC));
    v9x_vi_ps20_put1(gen, v9x_vi_s_mov_b64(base + 2ul, V9X_VI_PS20_ZERO));
    v9x_vi_ps20_put1(gen, V9X_VI_SOP2(V9X_VI_SOP2_ADD_U32, base + 4ul,
                                      gen->s_int[n], V9X_VI_PS20_ZERO));
    if (al) {
        v9x_vi_ps20_put1(gen, V9X_VI_SOP2(V9X_VI_SOP2_ADD_U32,
                                          base + V9X_VI_PS20_AL_SGPR,
                                          gen->s_int[n] + 1ul,
                                          V9X_VI_PS20_ZERO));
        gen->s_al = base + V9X_VI_PS20_AL_SGPR;
    }
    v9x_vi_ps20_forget_windows(gen);
    gen->flow_top[d] = gen->count;
    v9x_vi_ps20_put1(gen, V9X_VI_SOPC(V9X_VI_SOPC_CMP_EQ_U32, base + 4ul,
                                      V9X_VI_PS20_ZERO));
    gen->flow_exit[d][0] = gen->count;
    v9x_vi_ps20_put1(gen, V9X_VI_SOPP(V9X_VI_SOPP_OP_CBRANCH_SCC1, 0ul));
    gen->flow_exit[d][1] = gen->count;
    v9x_vi_ps20_put1(gen, V9X_VI_SOPP(V9X_VI_SOPP_OP_CBRANCH_EXECZ, 0ul));
}

#define V9X_VI_PS20_INLINE_ONE 0x81ul    /* the integer inline constant 1 */

static void v9x_vi_ps20_close_loop(V9X_VI_PS20_GEN *gen)
{
    v9x_u32 d = gen->flow_depth - 1ul;
    v9x_u32 base = gen->flow_sgpr[d];
    v9x_u32 at;

    v9x_vi_ps20_put1(gen, V9X_VI_SOP2(V9X_VI_SOP2_SUB_U32, base + 4ul,
                                      base + 4ul, V9X_VI_PS20_INLINE_ONE));
    if (gen->flow_int[d] != V9X_VI_PS20_NONE) {
        v9x_vi_ps20_put1(gen, V9X_VI_SOP2(V9X_VI_SOP2_ADD_U32,
                                          base + V9X_VI_PS20_AL_SGPR,
                                          base + V9X_VI_PS20_AL_SGPR,
                                          gen->s_int[gen->flow_int[d]] + 2ul));
    }
    v9x_vi_ps20_put1(gen, V9X_VI_SOP2(V9X_VI_SOP2_ANDN2_B64, V9X_VI_EXEC,
                                      base, base + 2ul));
    at = gen->count;
    v9x_vi_ps20_put1(gen, 0ul);
    v9x_vi_ps20_patch(gen, at, V9X_VI_SOPP_OP_BRANCH, gen->flow_top[d]);
    v9x_vi_ps20_patch(gen, gen->flow_exit[d][0], V9X_VI_SOPP_OP_CBRANCH_SCC1,
                      gen->count);
    v9x_vi_ps20_patch(gen, gen->flow_exit[d][1],
                      V9X_VI_SOPP_OP_CBRANCH_EXECZ, gen->count);
    /* After the loop every lane that entered goes on. */
    v9x_vi_ps20_put1(gen, v9x_vi_s_mov_b64(V9X_VI_EXEC, base));
    v9x_vi_ps20_forget_windows(gen);
    gen->flow_depth = d;
    gen->flow_next -= V9X_VI_PS20_LOOP_SGPRS;
    gen->s_al = gen->flow_al[d];
}

/* setp_comp page: per channel of the mask, p0 = src0 CMP src1, as 1.0
 * or 0.0, in the active lanes. */
static void v9x_vi_ps20_setp(V9X_VI_PS20_GEN *gen, const V9X_SM_INST *inst)
{
    v9x_u32 k;

    for (k = 0ul; k < 4ul; ++k) {
        if (((v9x_u32)inst->dst.mask & (1ul << k)) == 0ul) {
            continue;
        }
        v9x_vi_ps20_alu(gen, v9x_vi_ps20_compare(inst->control), V9X_VCC,
                        v9x_vi_ps20_source(gen, &inst->src[0], 0ul, k),
                        v9x_vi_ps20_source(gen, &inst->src[1], 0ul, k),
                        V9X_VI_PS20_ZERO, 0ul);
        v9x_vi_ps20_alu(gen, V9X_VI_PS20_CNDMASK, V9X_VI_PS20_R_PRED + k,
                        V9X_VI_PS20_ZERO, V9X_VI_PS20_ONE, V9X_VCC, 0ul);
    }
}

/* A predicated arithmetic instruction: computed into the result VGPRs,
 * then each channel it writes takes the result where p0's channel (by
 * the predicate's swizzle, NOT negating) holds, else keeps its value. */
static void v9x_vi_ps20_predicated(V9X_VI_PS20_GEN *gen,
                                   const V9X_SM_INST *inst)
{
    v9x_u32 mask = v9x_vi_ps20_mask(inst);
    v9x_u32 k;

    gen->redirect = 1ul;
    v9x_vi_ps20_arithmetic(gen, inst);
    gen->redirect = 0ul;
    for (k = 0ul; k < 4ul; ++k) {
        v9x_u32 ch = ((v9x_u32)inst->pred.swizzle >> (2u * (unsigned)k)) &
                     3ul;
        v9x_u32 dst;

        if ((mask & (1ul << k)) == 0ul) {
            continue;
        }
        dst = v9x_vi_ps20_dst(gen, inst, k);
        v9x_vi_ps20_alu(gen, inst->pred.mod == V9X_SM_SRC_NOT
                                 ? V9X_VI_PS20_CMP_EQ_F32
                                 : V9X_VI_PS20_CMP_NEQ_F32,
                        V9X_VCC, V9X_VI_VGPR(V9X_VI_PS20_R_PRED + ch),
                        V9X_VI_PS20_ZERO, V9X_VI_PS20_ZERO, 0ul);
        v9x_vi_ps20_alu(gen, V9X_VI_PS20_CNDMASK, dst, V9X_VI_VGPR(dst),
                        V9X_VI_VGPR(V9X_VI_PS20_R_RESULT + k), V9X_VCC, 0ul);
    }
}

static void v9x_vi_ps20_kill(V9X_VI_PS20_GEN *gen, const V9X_SM_INST *inst);

/*
 * A 3.0 program's instructions from start: the main program (to its ret,
 * a label or the end) or, in_label, a subroutine body (to its ret). A
 * call is the label's body inlined (the walk bounded the depth); callnz
 * wraps it in an if.
 */
static void v9x_vi_ps20_emit30(V9X_VI_PS20_GEN *gen,
                               const V9X_SM_PROGRAM *program, v9x_u32 start,
                               int in_label)
{
    v9x_u32 i;

    for (i = start; i < program->count; ++i) {
        const V9X_SM_INST *inst = &program->inst[i];
        v9x_u32 target;

        switch (inst->op) {
        case V9X_SM_OP_NOP:
        case V9X_SM_OP_DCL:
        case V9X_SM_OP_DEF:
        case V9X_SM_OP_DEFI:
        case V9X_SM_OP_DEFB:
            continue;
        case V9X_SM_OP_RET:
        case V9X_SM_OP_LABEL:
            return;
        default:
            break;
        }
        if (gen->const_windows != 0ul) {
            v9x_vi_ps20_need_constants(gen, inst);
        }
        switch (inst->op) {
        case V9X_SM_OP_IF:
        case V9X_SM_OP_IFC:
            v9x_vi_ps20_condition(gen, inst, 0ul);
            v9x_vi_ps20_open_if(gen);
            break;
        case V9X_SM_OP_ELSE:
            v9x_vi_ps20_put1(gen, V9X_VI_SOP2(
                V9X_VI_SOP2_ANDN2_B64, V9X_VI_EXEC,
                gen->flow_sgpr[gen->flow_depth - 1ul], V9X_VI_EXEC));
            v9x_vi_ps20_andn2_broken(gen);
            break;
        case V9X_SM_OP_ENDIF:
            v9x_vi_ps20_close_if(gen);
            break;
        case V9X_SM_OP_REP:
            v9x_vi_ps20_open_loop(gen, inst->src[0].index, 0);
            break;
        case V9X_SM_OP_LOOP:
            v9x_vi_ps20_open_loop(gen, inst->src[1].index, 1);
            break;
        case V9X_SM_OP_ENDREP:
        case V9X_SM_OP_ENDLOOP:
            v9x_vi_ps20_close_loop(gen);
            break;
        case V9X_SM_OP_BREAK:
            v9x_vi_ps20_put1(gen, V9X_VI_SOP2(V9X_VI_SOP2_OR_B64,
                                              v9x_vi_ps20_broken(gen),
                                              v9x_vi_ps20_broken(gen),
                                              V9X_VI_EXEC));
            v9x_vi_ps20_put1(gen, v9x_vi_s_mov_b64(V9X_VI_EXEC,
                                                   V9X_VI_PS20_ZERO));
            break;
        case V9X_SM_OP_BREAKC:
        case V9X_SM_OP_BREAKP:
            v9x_vi_ps20_condition(gen, inst, 0ul);
            v9x_vi_ps20_put1(gen, V9X_VI_SOP2(V9X_VI_SOP2_OR_B64,
                                              v9x_vi_ps20_broken(gen),
                                              v9x_vi_ps20_broken(gen),
                                              V9X_VCC));
            v9x_vi_ps20_put1(gen, V9X_VI_SOP2(V9X_VI_SOP2_ANDN2_B64,
                                              V9X_VI_EXEC, V9X_VI_EXEC,
                                              V9X_VCC));
            break;
        case V9X_SM_OP_CALL:
        case V9X_SM_OP_CALLNZ:
            target = v9x_vi_ps20_label(program, inst->src[0].index);
            if (inst->op == V9X_SM_OP_CALLNZ) {
                v9x_vi_ps20_condition(gen, inst, 1ul);
                v9x_vi_ps20_open_if(gen);
            }
            v9x_vi_ps20_emit30(gen, program, target + 1ul, 1);
            if (inst->op == V9X_SM_OP_CALLNZ) {
                v9x_vi_ps20_close_if(gen);
            }
            break;
        case V9X_SM_OP_SETP:
            v9x_vi_ps20_setp(gen, inst);
            break;
        case V9X_SM_OP_TEX:
        case V9X_SM_OP_TEXLDL:
        case V9X_SM_OP_TEXLDD:
            v9x_vi_ps20_texture(gen, inst);
            break;
        case V9X_SM_OP_DSX:
        case V9X_SM_OP_DSY:
            v9x_vi_ps20_derivative(gen, inst);
            break;
        case V9X_SM_OP_TEXKILL:
            v9x_vi_ps20_kill(gen, inst);
            break;
        default:
            if ((inst->flags & V9X_SM_INST_PREDICATED) != 0u) {
                v9x_vi_ps20_predicated(gen, inst);
            } else {
                v9x_vi_ps20_arithmetic(gen, inst);
            }
            break;
        }
    }
    (void)in_label;
}

/* texkill page: the pixel goes when any of x, y, z is below 0 (1.1-1.3:
 * of the set, not the register), folded into the running minimum. */
static void v9x_vi_ps20_kill(V9X_VI_PS20_GEN *gen, const V9X_SM_INST *inst)
{
    v9x_u32 c;

    for (c = 0ul; c < 3ul; ++c) {
        v9x_vi_ps20_put1(gen, v9x_vi_vop2(
            V9X_VI_VOP2_MIN_F32, V9X_VI_PS20_R_KILL,
            gen->legacy != 0ul
                ? V9X_VI_VGPR(V9X_VI_PS20_R_TEX + 4ul * inst->dst.index + c)
                : v9x_vi_ps20_register(gen, &inst->dst, 0ul, c),
            V9X_VI_PS20_R_KILL));
    }
}

/*
 * 3.0's vPos and vFace from the SPI inputs after v0:v1 (SPI_PS_INPUT_ENA
 * bit order: POS_X_FLOAT, POS_Y_FLOAT, FRONT_FACE), copied out before
 * anything writes v2 up (oC0 lives there).
 *
 * vPos: the hardware's position is the pixel's centre in its own frame,
 * x + 0.5; D3D9 puts the centre on the whole number (the PA is told so,
 * PIX_CENTER clear, d3d_vi.c), and vPos is that number. So 0.5 off.
 *
 * vFace: with FRONT_FACE_ALL_BITS the input is zero for a back face and
 * nonzero for a front one (vi_3d.c's SPI_BARYC_CNTL); ACO tests it the
 * same way. vFace's sign is all D3D9 defines, so -1 or 1. Which winding
 * is front is PA_SU_SC_MODE_CNTL FACE's business (vi_3d.c).
 */
static void v9x_vi_ps20_misc_inputs(V9X_VI_PS20_GEN *gen,
                                    const V9X_VI_PS20_SCAN *scan)
{
    v9x_u32 at = V9X_VI_PS20_SPI_EXTRA;
    v9x_u32 c;

    if (scan->position != 0ul) {
        for (c = 0ul; c < 2ul; ++c) {
            v9x_vi_ps20_alu(gen, V9X_VI_PS20_ADD, V9X_VI_PS20_R_POS + c,
                            V9X_VI_VGPR(at + c), V9X_VI_PS20_NEG_HALF,
                            V9X_VI_PS20_ZERO, 0ul);
        }
        at += 2ul;
    }
    if (scan->face != 0ul) {
        v9x_vi_ps20_alu(gen, V9X_VI_VOPC_CMP_EQ_U32, V9X_VCC,
                        V9X_VI_VGPR(at), V9X_VI_PS20_ZERO, V9X_VI_PS20_ZERO,
                        0ul);
        v9x_vi_ps20_alu(gen, V9X_VI_PS20_CNDMASK, V9X_VI_PS20_R_FACE,
                        V9X_VI_PS20_ONE, V9X_VI_PS20_NEG_ONE, V9X_VCC, 0ul);
    }
}

v9x_status v9x_vi_ps20_build(v9x_u32 *words, v9x_u32 capacity,
                             const V9X_SM_PROGRAM *program,
                             const struct v9x_vi_ps20_desc *desc,
                             struct v9x_vi_ps20_info *info)
{
    V9X_VI_PS20_GEN gen;
    V9X_VI_PS20_SCAN scan;
    v9x_u32 w[2];
    v9x_u32 branch = V9X_VI_PS20_NONE;
    v9x_u32 alpha_branch = V9X_VI_PS20_NONE;
    v9x_u32 looked_up;
    v9x_u32 params;
    v9x_u32 i;
    v9x_u32 c;

    if (words == 0 || program == 0 || desc == 0 || info == 0) {
        return V9X_STATUS_INVALID_ARGUMENT;
    }
    gen.words = words;
    gen.capacity = capacity;
    gen.count = 0ul;
    gen.overflow = 0ul;
    gen.unsupported = 0ul;
    gen.program = program;
    gen.s_fog = V9X_VI_PS20_NONE;
    gen.s_next = V9X_VI_PS20_S_FIRST;
    gen.windows = 0ul;
    gen.window_first = 0ul;
    gen.window_next = 0ul;
    gen.const_windows = 0ul;
    gen.const_first = 0ul;
    gen.const_stamp = 0ul;
    for (i = 0ul; i < V9X_VI_PS20_CONST_WINDOWS; ++i) {
        gen.const_holds[i] = V9X_VI_PS20_NONE;
        gen.const_used[i] = 0ul;
    }
    for (i = 0ul; i < V9X_VI_PS20_CONSTANTS; ++i) {
        gen.s_const[i] = V9X_VI_PS20_NONE;
    }
    for (i = 0ul; i < V9X_VI_PS20_SAMPLERS; ++i) {
        gen.s_sampler[i] = V9X_VI_PS20_NONE;
        gen.sampler_type[i] = 0ul;
    }
    for (i = 0ul; i < V9X_VI_PS20_WINDOWS; ++i) {
        gen.window_holds[i] = V9X_VI_PS20_NONE;
    }
    for (i = 0ul; i < V9X_VI_PS20_STAGES14; ++i) {
        gen.s_bump[i] = V9X_VI_PS20_NONE;
    }
    for (i = 0ul; i < V9X_VI_PS20_STAGES11; ++i) {
        gen.s_lum[i] = V9X_VI_PS20_NONE;
    }
    gen.legacy = 0ul;
    gen.pads = 0ul;
    gen.sm3 = 0ul;
    gen.s_limit = V9X_VI_PS20_S_LIMIT;
    gen.flow_depth = 0ul;
    gen.flow_next = V9X_VI_PS20_S_LIMIT;
    gen.s_al = V9X_VI_PS20_NONE;
    gen.s_high = V9X_VI_PS20_NONE;
    for (i = 0ul; i < 16ul; ++i) {
        gen.s_int[i] = V9X_VI_PS20_NONE;
    }
    for (i = 0ul; i < 4ul; ++i) {
        gen.s_bool[i] = V9X_VI_PS20_NONE;
    }
    gen.projected = desc->projected;
    gen.gfx9 = desc->gfx9;
    gen.redirect = 0ul;
    gen.mod_next = 0ul;
    /* PixelShader1xMaxValue, 1 when the caller gives none, as the
     * interpreter's. */
    gen.max1x = desc->max1x != 0ul ? desc->max1x : V9X_VI_PS20_FLOAT_ONE;
    if (!v9x_vi_ps20_scan(program, desc, &gen, &scan)) {
        return V9X_STATUS_UNSUPPORTED;
    }
    gen.legacy = scan.legacy;
    gen.sm3 = scan.sm3;
    for (i = 0ul; i < V9X_VI_PS20_INPUTS30; ++i) {
        gen.input_param[i] = scan.input_param[i];
    }
    gen.ps1x = scan.ps14 != 0ul || scan.legacy != 0ul ? 1ul : 0ul;
    /* 3.0 flow's SGPRs come off the top of the table's. */
    gen.s_limit = V9X_VI_PS20_S_LIMIT - scan.flow_sgprs;
    gen.flow_next = gen.s_limit;
    looked_up = scan.samplers;
    gen.unbound = desc->unbound & looked_up;
    scan.samplers &= ~gen.unbound;      /* no descriptors to load */
    params = scan.params;
    if (desc->fog != 0ul) {
        params |= 1ul << V9X_VI_PS20_PARAM_FOG;
    }

    /* The pixels' EXEC kept and whole-quad mode on; M0 from PRIM_MASK;
     * the constant table's address, CONST_TABLE dwords past s0:s1, into
     * s4:s5 (s_add_u32 carries into SCC, s_addc_u32 adds it); then the
     * table blocks the program reads, while M0 settles. */
    v9x_vi_ps20_put1(&gen, v9x_vi_s_mov_b64(V9X_VI_PS20_S_EXEC,
                                            V9X_VI_EXEC));
    v9x_vi_ps20_put1(&gen, v9x_vi_s_wqm_b64(V9X_VI_EXEC, V9X_VI_EXEC));
    v9x_vi_ps20_put1(&gen, v9x_vi_s_mov_m0(V9X_VI_PS20_S_PRIM));
    v9x_vi_ps20_put1(&gen, V9X_VI_SOP2(V9X_VI_SOP2_ADD_U32,
                                       V9X_VI_PS20_S_CONST,
                                       V9X_VI_PS20_S_DESC, V9X_VI_LITERAL));
    v9x_vi_ps20_put1(&gen, 4ul * V9X_VI_PS20_CONST_TABLE);
    v9x_vi_ps20_put1(&gen, V9X_VI_SOP2(V9X_VI_SOP2_ADDC_U32,
                                       V9X_VI_PS20_S_CONST + 1ul,
                                       V9X_VI_PS20_S_DESC + 1ul,
                                       V9X_VI_PS20_ZERO));
    if (!v9x_vi_ps20_place(&gen, &scan,
                           desc->fog != 0ul || desc->alpha_test != 0ul)) {
        return V9X_STATUS_UNSUPPORTED;
    }
    /* GCN 3 wants one wait state between a SALU write of M0 and a
     * v_interp that reads it (vi_shader.c's PSs). */
    v9x_vi_ps20_put1(&gen, v9x_vi_s_nop(0ul));
    for (i = 0ul; i < V9X_VI_PS20_PARAMS; ++i) {
        if ((params & (1ul << i)) != 0ul) {
            v9x_vi_ps20_interp(&gen, v9x_vi_ps20_param_vgpr(i), i,
                               i == V9X_VI_PS20_PARAM_FOG ? 1ul : 4ul,
                               desc->flat == 0ul ||
                                       i >= V9X_VI_PS20_PARAM_TEXTURE
                                   ? 0ul
                                   : i == V9X_VI_PS20_PARAM_COLOR ? 4ul
                                                                  : 3ul);
        }
    }
    v9x_vi_ps20_put1(&gen, v9x_vi_s_waitcnt(V9X_VI_WAITCNT_ALL));
    v9x_vi_ps20_misc_inputs(&gen, &scan);

    /* oC0's channels the program leaves unwritten export 0; the kill
     * minimum starts at 0, so only a negative channel lowers it. */
    for (c = 0ul; c < 4ul; ++c) {
        v9x_vi_ps20_copy(&gen, V9X_VI_PS20_R_OC + c, V9X_VI_PS20_ZERO, 0ul);
    }
    if (scan.kills != 0ul) {
        v9x_vi_ps20_copy(&gen, V9X_VI_PS20_R_KILL, V9X_VI_PS20_ZERO, 0ul);
    }
    /* 1.4's r0-r5 (1.1-1.3's r0-r1 and t0-t3, the same slots) start at
     * 0, as the interpreter's: a channel read before it is written
     * (texcrd's .rgb leaves alpha) reads 0. */
    if (gen.ps1x != 0ul) {
        for (c = 0ul; c < 4ul * V9X_VI_PS20_TEMPS14; ++c) {
            v9x_vi_ps20_copy(&gen, V9X_VI_PS20_R_TEMP + c, V9X_VI_PS20_ZERO,
                             0ul);
        }
    }
    /* 3.0: p0 starts false, as the interpreter's; the program then
     * goes by its flow (v9x_vi_ps20_emit30), not in order. */
    if (gen.sm3 != 0ul) {
        for (c = 0ul; c < 4ul; ++c) {
            v9x_vi_ps20_copy(&gen, V9X_VI_PS20_R_PRED + c, V9X_VI_PS20_ZERO,
                             0ul);
        }
        v9x_vi_ps20_emit30(&gen, program, 0ul, 0);
    }

    for (i = gen.sm3 != 0ul ? program->count : 0ul; i < program->count;
         ++i) {
        const V9X_SM_INST *inst = &program->inst[i];
        const V9X_SM_INST *pair = 0;

        if (gen.const_windows != 0ul && inst->op != V9X_SM_OP_DEF &&
            inst->op != V9X_SM_OP_DCL) {
            v9x_vi_ps20_need_constants(&gen, inst);
        }

        /* 1.4: a co-issued pair reads its sources before either writes,
         * so both compute into the result VGPRs (their channels apart,
         * the scan's rule) and are committed after. 1.4's eight
         * constants always load whole (v9x_vi_ps20_place's first or
         * second case), so no window is needed for the pair. */
        if (gen.ps1x != 0ul && i + 1ul < program->count &&
            (program->inst[i + 1ul].flags & V9X_SM_INST_COISSUE) != 0u) {
            pair = &program->inst[i + 1ul];
            if (gen.const_windows != 0ul) {
                return V9X_STATUS_UNSUPPORTED;
            }
        }
        switch (inst->op) {
        case V9X_SM_OP_NOP:
        case V9X_SM_OP_DCL:
        case V9X_SM_OP_DEF:
            break;
        case V9X_SM_OP_TEX:
        case V9X_SM_OP_TEXCOORD:
        case V9X_SM_OP_TEXDEPTH:
            if (gen.legacy != 0ul) {
                v9x_vi_ps20_texture11(&gen, inst);
            } else if (gen.ps1x != 0ul) {
                v9x_vi_ps20_texture14(&gen, inst);
            } else {
                v9x_vi_ps20_texture(&gen, inst);
            }
            break;
        /* phase page: the temporaries' alpha does not persist across
         * the marker; 0 here, the interpreter's choice. */
        case V9X_SM_OP_PHASE:
            for (c = 0ul; c < V9X_VI_PS20_TEMPS14; ++c) {
                v9x_vi_ps20_copy(&gen, V9X_VI_PS20_R_TEMP + 4ul * c + 3ul,
                                 V9X_VI_PS20_ZERO, 0ul);
            }
            break;
        /* texkill page: the pixel goes when any of x, y, z is below 0;
         * at 1.1-1.3 of the set, not the register. */
        case V9X_SM_OP_TEXKILL:
            v9x_vi_ps20_kill(&gen, inst);
            break;
        default:
            if (gen.legacy != 0ul &&
                v9x_vi_ps20_tex11(inst->op) != V9X_VI_PS20_TEX11_NOT) {
                v9x_vi_ps20_texture11(&gen, inst);
                break;
            }
            if (gen.ps1x == 0ul) {
                v9x_vi_ps20_arithmetic(&gen, inst);
                break;
            }
            v9x_vi_ps20_compute1x(&gen, inst);
            if (pair != 0) {
                v9x_vi_ps20_compute1x(&gen, pair);
                ++i;
            }
            v9x_vi_ps20_commit1x(&gen, inst);
            if (pair != 0) {
                v9x_vi_ps20_commit1x(&gen, pair);
            }
            break;
        }
    }

    /* A 1.x shader's colour is r0. */
    if (gen.ps1x != 0ul) {
        for (c = 0ul; c < 4ul; ++c) {
            v9x_vi_ps20_copy(&gen, V9X_VI_PS20_R_OC + c,
                             V9X_VI_VGPR(V9X_VI_PS20_R_TEMP + c), 0ul);
        }
    }

    /* The pixels' own EXEC back, so no kill or export acts for a helper
     * lane. The v_cmpx keeps the pixels where 0 <= the minimum; a wave
     * left with none branches to the null export, as vi_ps11's. */
    v9x_vi_ps20_put1(&gen, v9x_vi_s_mov_b64(V9X_VI_EXEC, V9X_VI_PS20_S_EXEC));
    if (scan.kills != 0ul) {
        v9x_vi_ps20_put1(&gen, v9x_vi_vopc(V9X_VI_VOPC_CMPX_LE_F32,
                                           V9X_VI_PS20_ZERO,
                                           V9X_VI_PS20_R_KILL));
        branch = gen.count;
        v9x_vi_ps20_put1(&gen, v9x_vi_s_cbranch_execz(0ul));
    }

    /* Fog after the shader: oC0 clamped, then its colour towards the fog
     * colour by the factor, as vi_ps11's. */
    if (desc->fog != 0ul) {
        for (c = 0ul; c < 4ul; ++c) {
            v9x_vi_ps20_copy(&gen, V9X_VI_PS20_R_OC + c,
                             V9X_VI_VGPR(V9X_VI_PS20_R_OC + c),
                             V9X_VI_CLAMP);
        }
        for (c = 0ul; c < 3ul; ++c) {
            v9x_vi_ps20_alu(&gen, V9X_VI_PS20_SUB, V9X_VI_PS20_R_WORK,
                            V9X_VI_VGPR(V9X_VI_PS20_R_OC + c), gen.s_fog + c,
                            V9X_VI_PS20_ZERO, 0ul);
            v9x_vi_ps20_alu(&gen, V9X_VI_VOP3_MAD_F32, V9X_VI_PS20_R_OC + c,
                            V9X_VI_VGPR(V9X_VI_PS20_R_WORK),
                            V9X_VI_VGPR(V9X_VI_PS20_R_FOG), gen.s_fog + c,
                            0ul);
        }
    }

    /* The alpha test, which GCN has no fixed function for: oC0.a clamped
     * to [0, 1] against the reference in the fog block's fourth dword,
     * "alpha FUNC ref", as vi_ps11's. A wave left with no pixel branches
     * to the null export. */
    if (desc->alpha_test != 0ul) {
        v9x_vi_ps20_copy(&gen, V9X_VI_PS20_R_WORK,
                         V9X_VI_VGPR(V9X_VI_PS20_R_OC + 3ul), V9X_VI_CLAMP);
        v9x_vi_ps20_put1(&gen, v9x_vi_vop1(V9X_VI_VOP1_MOV_B32,
                                           V9X_VI_PS20_R_SCALE,
                                           gen.s_fog + 3ul));
        v9x_vi_ps20_put1(&gen, v9x_vi_vopc(desc->alpha_func,
                                           V9X_VI_VGPR(V9X_VI_PS20_R_WORK),
                                           V9X_VI_PS20_R_SCALE));
        alpha_branch = gen.count;
        v9x_vi_ps20_put1(&gen, v9x_vi_s_cbranch_execz(0ul));
    }

    /* oDepth to MRTZ, channel 0 alone (SPI_SHADER_Z_FORMAT 32_R), before
     * the colour export that ends the program. */
    if (scan.depth != 0ul) {
        v9x_vi_exp(V9X_VI_EXP_MRTZ, 0, 0, V9X_VI_PS20_R_DEPTH,
                   V9X_VI_PS20_R_DEPTH, V9X_VI_PS20_R_DEPTH,
                   V9X_VI_PS20_R_DEPTH, w);
        w[0] = (w[0] & ~V9X_VI_EXP_EN_MASK) | 1ul;
        v9x_vi_ps20_put(&gen, w, 2ul);
    }

    /* oC0 packed into v0:v1 and exported compressed (vi_shader.h). */
    v9x_vi_cvt_pkrtz(0ul, V9X_VI_VGPR(V9X_VI_PS20_R_OC),
                     V9X_VI_VGPR(V9X_VI_PS20_R_OC + 1ul), w);
    v9x_vi_ps20_put(&gen, w, 2ul);
    v9x_vi_cvt_pkrtz(1ul, V9X_VI_VGPR(V9X_VI_PS20_R_OC + 2ul),
                     V9X_VI_VGPR(V9X_VI_PS20_R_OC + 3ul), w);
    v9x_vi_ps20_put(&gen, w, 2ul);
    v9x_vi_exp_compr(V9X_VI_EXP_MRT0, 1, 1, 0ul, 1ul, w);
    v9x_vi_ps20_put(&gen, w, 2ul);
    v9x_vi_ps20_put1(&gen, V9X_VI_S_ENDPGM);
    if (branch != V9X_VI_PS20_NONE || alpha_branch != V9X_VI_PS20_NONE) {
        if (branch != V9X_VI_PS20_NONE && branch < gen.capacity) {
            gen.words[branch] =
                v9x_vi_s_cbranch_execz(gen.count - branch - 1ul);
        }
        if (alpha_branch != V9X_VI_PS20_NONE &&
            alpha_branch < gen.capacity) {
            gen.words[alpha_branch] =
                v9x_vi_s_cbranch_execz(gen.count - alpha_branch - 1ul);
        }
        v9x_vi_exp_null_done(w);
        v9x_vi_ps20_put(&gen, w, 2ul);
        v9x_vi_ps20_put1(&gen, V9X_VI_S_ENDPGM);
    }

    if (gen.unsupported != 0ul) {
        return V9X_STATUS_UNSUPPORTED;
    }
    if (gen.overflow != 0ul) {
        return V9X_STATUS_INSUFFICIENT_MEMORY;
    }
    info->words = gen.count;
    info->vgprs = V9X_VI_PS20_VGPRS +
                  (scan.temps_top > V9X_VI_PS20_TEMPS
                       ? 4ul * (scan.temps_top - V9X_VI_PS20_TEMPS) : 0ul);
    info->table_dwords = v9x_vi_ps20_reads_high(program)
                             ? V9X_VI_PS20_TABLE30_DWORDS
                             : V9X_VI_PS20_TABLE_DWORDS;
    info->sgprs = scan.flow_sgprs != 0ul ? V9X_VI_PS20_S_LIMIT : gen.s_next;
    info->kills = scan.kills != 0ul || desc->alpha_test != 0ul ? 1ul : 0ul;
    info->depth = scan.depth;
    info->params = params;
    info->samplers = looked_up;
    info->cube = scan.cube;
    info->volume = scan.volume;
    info->windowed = gen.windows != 0ul ? 1ul : 0ul;
    info->const_windowed = gen.const_windows != 0ul ? 1ul : 0ul;
    info->position = scan.position;
    info->face = scan.face;
    return V9X_STATUS_OK;
}
