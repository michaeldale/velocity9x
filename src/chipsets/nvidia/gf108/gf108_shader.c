/*
 * The GF108 (Fermi) shader instruction encoder: ga102_shader.h's functions,
 * under GF108 names (gf108_d3d.h), for the instructions the fixed function,
 * DirectX 8's pixel shaders and vertex programs need. An instruction is 64 bits, and the
 * chip itself waits for a result that is not ready, so there is nothing to
 * schedule. The comment on each names the function it follows in Mesa's
 * nv50_ir_emit_nvc0.cpp. Pure arithmetic, no I/O.
 *
 * Mesa's notice, as its licence asks:
 *
 * Copyright 2011 Christoph Bumiller
 *
 * Permission is hereby granted, free of charge, to any person obtaining a
 * copy of this software and associated documentation files (the "Software"),
 * to deal in the Software without restriction, including without limitation
 * the rights to use, copy, modify, merge, publish, distribute, sublicense,
 * and/or sell copies of the Software, and to permit persons to whom the
 * Software is furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in
 * all copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT.  IN NO EVENT SHALL
 * THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR
 * OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE,
 * ARISING FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR
 * OTHER DEALINGS IN THE SOFTWARE.
 */
#include "velocity9x/gf108_d3d.h"

/* The register that reads as zero, and the predicate that is always true
 * where a second result would go. */
#define V9X_GF108_SH_ZERO            63ul

/* Where the register fields start, in the first word but for the third,
 * which is in the second. */
#define V9X_GF108_SH_AT_DST          14u
#define V9X_GF108_SH_AT_SRC0         20u
#define V9X_GF108_SH_AT_SRC1         26u
#define V9X_GF108_SH_AT_SRC2         17u
#define V9X_GF108_SH_AT_GUARD        10u
#define V9X_GF108_SH_GUARD_NOT       0x00002000ul

/* The second word's marks for a constant in the second or the third source,
 * and for a short immediate, both of those. */
#define V9X_GF108_SH_CONST1          0x00004000ul
#define V9X_GF108_SH_CONST2          0x00008000ul
#define V9X_GF108_SH_SHORT_IMM       0x0000c000ul
#define V9X_GF108_SH_AT_BUFFER       10u

/* The first word's lowest bits of an instruction with 32 bits of
 * immediate. */
#define V9X_GF108_SH_LONG            0x00000002ul

/* Opcodes, the second word's. */
#define V9X_GF108_SH_FADD            0x50000000ul
#define V9X_GF108_SH_FADD_LONG       0x28000000ul
#define V9X_GF108_SH_FMUL            0x58000000ul
#define V9X_GF108_SH_FMUL_LONG       0x30000000ul
#define V9X_GF108_SH_FMAD            0x30000000ul
#define V9X_GF108_SH_FMIN            0x080e0000ul
#define V9X_GF108_SH_FMAX            0x081e0000ul
#define V9X_GF108_SH_FSETP           0x200e0000ul
#define V9X_GF108_SH_SEL             0x20000000ul
#define V9X_GF108_SH_MOV             0x28000000ul
#define V9X_GF108_SH_MOV_LONG        0x18000000ul
#define V9X_GF108_SH_SFN             0xc8000000ul
#define V9X_GF108_SH_PREPARE         0x60000000ul
#define V9X_GF108_SH_LDC             0x14000000ul
#define V9X_GF108_SH_CVT             0x10000000ul
#define V9X_GF108_SH_VFETCH          0x06000000ul
#define V9X_GF108_SH_EXPORT          0x0a000000ul
#define V9X_GF108_SH_INTERP          0xc0000000ul
#define V9X_GF108_SH_TEX             0x80000000ul
#define V9X_GF108_SH_EXIT            0x80000000ul
#define V9X_GF108_SH_DISCARD         0x98000000ul

/* Rounding, bits 24:23 of the second word (roundMode_A). */
#define V9X_GF108_SH_ROUND_ZERO      (3ul << 23)

static void v9x_gf108_sh_invalid(struct v9x_ga102_sh *sh)
{
    sh->invalid = 1ul;
}

void v9x_ga102_sh_init(struct v9x_ga102_sh *sh, v9x_u32 *words, v9x_u32 max)
{
    sh->words = words;
    sh->max = max;
    sh->count = 0ul;
    sh->overflow = 0ul;
    sh->invalid = 0ul;
    sh->ended = 0ul;
    sh->registers = 0ul;
    sh->imm = 0ul;
    sh->imm_set = 0ul;
    sh->guard = V9X_GA102_SH_PT;
}

void v9x_ga102_sh_imm(struct v9x_ga102_sh *sh, v9x_u32 bits)
{
    if (sh->imm_set != 0ul) {
        v9x_gf108_sh_invalid(sh);
    }
    sh->imm = bits;
    sh->imm_set = 1ul;
}

void v9x_ga102_sh_predicate(struct v9x_ga102_sh *sh, v9x_u32 pred)
{
    if (sh->guard != V9X_GA102_SH_PT || pred > 15ul) {
        v9x_gf108_sh_invalid(sh);
        return;
    }
    sh->guard = pred;
}

static v9x_u32 v9x_gf108_sh_file(v9x_u32 operand)
{
    return operand >> V9X_GA102_SH_FILE_SHIFT;
}

/*
 * A register's six bits, the first of count. As the later chip's encoder,
 * two registers start on an even one and three or four on a multiple of 4,
 * which this chip's texture results want.
 */
static v9x_u32 v9x_gf108_sh_reg(struct v9x_ga102_sh *sh, v9x_u32 operand,
                                v9x_u32 count)
{
    v9x_u32 reg = operand & ~V9X_GA102_SH_MODS;
    v9x_u32 align = count > 2ul ? 4ul : count;

    if (reg == V9X_GA102_SH_RZ) {
        return V9X_GF108_SH_ZERO;
    }
    if ((reg & (align - 1ul)) != 0ul || reg + count > V9X_GA102_SH_REGS) {
        v9x_gf108_sh_invalid(sh);
        return 0ul;
    }
    if (reg + count > sh->registers) {
        sh->registers = reg + count;
    }
    return reg;
}

/* A register with no modifiers. */
static v9x_u32 v9x_gf108_sh_plain(struct v9x_ga102_sh *sh, v9x_u32 operand,
                                  v9x_u32 count)
{
    if ((operand & V9X_GA102_SH_MODS) != 0ul) {
        v9x_gf108_sh_invalid(sh);
    }
    return v9x_gf108_sh_reg(sh, operand, count);
}

/* The instruction out, under the predicate set for it (emitPredicate). */
static void v9x_gf108_sh_emit(struct v9x_ga102_sh *sh, v9x_u32 low,
                              v9x_u32 high)
{
    low |= (sh->guard & V9X_GA102_SH_PT) << V9X_GF108_SH_AT_GUARD;
    if ((sh->guard & V9X_GA102_SH_PNOT) != 0ul) {
        low |= V9X_GF108_SH_GUARD_NOT;
    }
    /* An immediate nothing used is a mistake of the caller's. */
    if (sh->imm_set != 0ul || sh->ended != 0ul) {
        v9x_gf108_sh_invalid(sh);
    }
    sh->guard = V9X_GA102_SH_PT;
    if (sh->count + V9X_GA102_SH_WORDS > sh->max) {
        sh->overflow = 1ul;
        return;
    }
    sh->words[sh->count] = low;
    sh->words[sh->count + 1ul] = high;
    sh->count += V9X_GA102_SH_WORDS;
}

/* The modifiers operand has, which must be among allowed. */
static v9x_u32 v9x_gf108_sh_mods(struct v9x_ga102_sh *sh, v9x_u32 operand,
                                 v9x_u32 allowed)
{
    if ((operand & V9X_GA102_SH_MODS & ~allowed) != 0ul) {
        v9x_gf108_sh_invalid(sh);
    }
    return operand & V9X_GA102_SH_MODS;
}

/* setAddress16: a constant's byte offset over both words. */
static void v9x_gf108_sh_constant(struct v9x_ga102_sh *sh, v9x_u32 operand,
                                  v9x_u32 mark, v9x_u32 *word)
{
    v9x_u32 offset = operand & 0xfffful;
    v9x_u32 buffer = (operand >> V9X_GA102_SH_BUFFER_SHIFT) &
                     V9X_GA102_SH_BUFFER_MAX;

    if ((offset & 3ul) != 0ul || buffer > 15ul) {
        v9x_gf108_sh_invalid(sh);
        return;
    }
    word[0] |= (offset & 0x3ful) << V9X_GF108_SH_AT_SRC1;
    word[1] |= mark | (buffer << V9X_GF108_SH_AT_BUFFER) | (offset >> 6);
}

/* The 32 bits set for this instruction, which uses them up. */
static v9x_u32 v9x_gf108_sh_take_imm(struct v9x_ga102_sh *sh, v9x_u32 operand)
{
    if (sh->imm_set == 0ul || operand != V9X_GA102_SH_IMM) {
        v9x_gf108_sh_invalid(sh);
    }
    sh->imm_set = 0ul;
    return sh->imm;
}

/* A float whose low 12 bits are clear fits the short form (setImmediate). */
static int v9x_gf108_sh_is_long(const struct v9x_ga102_sh *sh,
                                v9x_u32 operand)
{
    return v9x_gf108_sh_file(operand) == V9X_GA102_SH_FILE_IMM &&
           (sh->imm & 0xffful) != 0ul;
}

/*
 * emitForm_A's sources: a in a register; b in any file, or c a constant. A
 * constant in c moves b to where c's register goes.
 */
static void v9x_gf108_sh_sources(struct v9x_ga102_sh *sh, v9x_u32 a,
                                 v9x_u32 b, v9x_u32 c, int three,
                                 v9x_u32 *word)
{
    v9x_u32 file = v9x_gf108_sh_file(b);
    v9x_u32 bits;

    if (v9x_gf108_sh_file(a) != V9X_GA102_SH_FILE_R) {
        v9x_gf108_sh_invalid(sh);
        return;
    }
    word[0] |= v9x_gf108_sh_reg(sh, a, 1ul) << V9X_GF108_SH_AT_SRC0;
    if (three && v9x_gf108_sh_file(c) != V9X_GA102_SH_FILE_R) {
        if (v9x_gf108_sh_file(c) != V9X_GA102_SH_FILE_C ||
            file != V9X_GA102_SH_FILE_R) {
            v9x_gf108_sh_invalid(sh);
            return;
        }
        v9x_gf108_sh_constant(sh, c, V9X_GF108_SH_CONST2, word);
        word[1] |= v9x_gf108_sh_reg(sh, b, 1ul) << V9X_GF108_SH_AT_SRC2;
        return;
    }
    if (three) {
        word[1] |= v9x_gf108_sh_reg(sh, c, 1ul) << V9X_GF108_SH_AT_SRC2;
    }
    if (file == V9X_GA102_SH_FILE_R) {
        word[0] |= v9x_gf108_sh_reg(sh, b, 1ul) << V9X_GF108_SH_AT_SRC1;
    } else if (file == V9X_GA102_SH_FILE_C) {
        v9x_gf108_sh_constant(sh, b, V9X_GF108_SH_CONST1, word);
    } else {
        bits = v9x_gf108_sh_take_imm(sh, b);
        if ((word[0] & V9X_GF108_SH_LONG) != 0ul) {
            word[0] |= (bits & 0x3ful) << V9X_GF108_SH_AT_SRC1;
            word[1] |= bits >> 6;
        } else if ((bits & 0xffful) != 0ul) {
            v9x_gf108_sh_invalid(sh);
        } else {
            word[0] |= ((bits >> 12) & 0x3ful) << V9X_GF108_SH_AT_SRC1;
            word[1] |= V9X_GF108_SH_SHORT_IMM | (bits >> 18);
        }
    }
}

#define V9X_GF108_SH_SIGNS \
    (V9X_GA102_SH_MOD_NEG | V9X_GA102_SH_MOD_ABS)

/* emitNegAbs12. */
static v9x_u32 v9x_gf108_sh_signs(struct v9x_ga102_sh *sh, v9x_u32 a,
                                  v9x_u32 b)
{
    v9x_u32 first = v9x_gf108_sh_mods(sh, a, V9X_GF108_SH_SIGNS);
    v9x_u32 second = v9x_gf108_sh_mods(sh, b, V9X_GF108_SH_SIGNS);

    return ((second & V9X_GA102_SH_MOD_ABS) != 0ul ? 1ul << 6 : 0ul) |
           ((first & V9X_GA102_SH_MOD_ABS) != 0ul ? 1ul << 7 : 0ul) |
           ((second & V9X_GA102_SH_MOD_NEG) != 0ul ? 1ul << 8 : 0ul) |
           ((first & V9X_GA102_SH_MOD_NEG) != 0ul ? 1ul << 9 : 0ul);
}

/* The destination's field; *saturate whether it is held to [0, 1]. */
static v9x_u32 v9x_gf108_sh_dst(struct v9x_ga102_sh *sh, v9x_u32 dst,
                                int *saturate)
{
    *saturate = v9x_gf108_sh_mods(sh, dst, V9X_GA102_SH_MOD_SAT) != 0ul;
    if (v9x_gf108_sh_file(dst) != V9X_GA102_SH_FILE_R) {
        v9x_gf108_sh_invalid(sh);
        return 0ul;
    }
    return v9x_gf108_sh_reg(sh, dst, 1ul) << V9X_GF108_SH_AT_DST;
}

/* emitMOV: all four bytes, bits 8:5. */
void v9x_ga102_sh_mov(struct v9x_ga102_sh *sh, v9x_u32 dst, v9x_u32 src)
{
    v9x_u32 word[2];
    v9x_u32 file = v9x_gf108_sh_file(src);
    v9x_u32 bits;

    word[0] = 0x000001e4ul |
              (v9x_gf108_sh_plain(sh, dst, 1ul) << V9X_GF108_SH_AT_DST);
    word[1] = V9X_GF108_SH_MOV;
    if (file == V9X_GA102_SH_FILE_IMM) {
        bits = v9x_gf108_sh_take_imm(sh, src);
        word[0] = (word[0] & ~7ul) | V9X_GF108_SH_LONG |
                  ((bits & 0x3ful) << V9X_GF108_SH_AT_SRC1);
        word[1] = V9X_GF108_SH_MOV_LONG | (bits >> 6);
    } else if (file == V9X_GA102_SH_FILE_C) {
        (void)v9x_gf108_sh_mods(sh, src, 0ul);
        v9x_gf108_sh_constant(sh, src, V9X_GF108_SH_CONST1, word);
    } else {
        word[0] |= v9x_gf108_sh_plain(sh, src, 1ul) << V9X_GF108_SH_AT_SRC1;
    }
    v9x_gf108_sh_emit(sh, word[0], word[1]);
}

/* emitFADD. The long form cannot hold its result to [0, 1]. */
void v9x_ga102_sh_fadd(struct v9x_ga102_sh *sh, v9x_u32 dst, v9x_u32 a,
                       v9x_u32 b)
{
    v9x_u32 word[2];
    int saturate;
    int wide = v9x_gf108_sh_is_long(sh, b);

    word[0] = v9x_gf108_sh_dst(sh, dst, &saturate) |
              v9x_gf108_sh_signs(sh, a, b);
    word[1] = V9X_GF108_SH_FADD;
    if (wide) {
        word[0] |= V9X_GF108_SH_LONG;
        word[1] = V9X_GF108_SH_FADD_LONG;
    }
    if (saturate) {
        if (wide) {
            v9x_gf108_sh_invalid(sh);
        }
        word[1] |= 1ul << 17;
    }
    v9x_gf108_sh_sources(sh, a, b, 0ul, 0, word);
    v9x_gf108_sh_emit(sh, word[0], word[1]);
}

/* emitFMUL: one sign for the product. This chip takes no absolute value
 * here. */
static void v9x_gf108_sh_product(struct v9x_ga102_sh *sh, v9x_u32 dst,
                                 v9x_u32 a, v9x_u32 b, v9x_u32 round,
                                 v9x_u32 zero_wins)
{
    v9x_u32 word[2];
    v9x_u32 negate = v9x_gf108_sh_mods(sh, a, V9X_GA102_SH_MOD_NEG) ^
                     v9x_gf108_sh_mods(sh, b, V9X_GA102_SH_MOD_NEG);
    int saturate;

    word[0] = v9x_gf108_sh_dst(sh, dst, &saturate) | (zero_wins << 7);
    word[1] = V9X_GF108_SH_FMUL | round;
    if (v9x_gf108_sh_is_long(sh, b)) {
        if (round != 0ul) {
            v9x_gf108_sh_invalid(sh);
        }
        word[0] |= V9X_GF108_SH_LONG;
        word[1] = V9X_GF108_SH_FMUL_LONG;
    }
    if (saturate) {
        word[0] |= 1ul << 5;
    }
    v9x_gf108_sh_sources(sh, a, b, 0ul, 0, word);
    if (negate != 0ul) {
        /* In the long form this is the immediate's own sign. */
        word[1] ^= 1ul << 25;
    }
    v9x_gf108_sh_emit(sh, word[0], word[1]);
}

void v9x_ga102_sh_fmul(struct v9x_ga102_sh *sh, v9x_u32 dst, v9x_u32 a,
                       v9x_u32 b)
{
    v9x_gf108_sh_product(sh, dst, a, b, 0ul, 0ul);
}

void v9x_ga102_sh_fmul_rz(struct v9x_ga102_sh *sh, v9x_u32 dst, v9x_u32 a,
                          v9x_u32 b)
{
    v9x_gf108_sh_product(sh, dst, a, b, V9X_GF108_SH_ROUND_ZERO, 0ul);
}

void v9x_ga102_sh_fmul_dnz(struct v9x_ga102_sh *sh, v9x_u32 dst, v9x_u32 a,
                           v9x_u32 b)
{
    v9x_gf108_sh_product(sh, dst, a, b, 0ul, 1ul);
}

/* emitFMAD, which is fused: rounded once. An immediate has to fit the short
 * form. */
void v9x_ga102_sh_fmad(struct v9x_ga102_sh *sh, v9x_u32 dst, v9x_u32 a,
                       v9x_u32 b, v9x_u32 c)
{
    v9x_u32 word[2];
    v9x_u32 negate = v9x_gf108_sh_mods(sh, a, V9X_GA102_SH_MOD_NEG) ^
                     v9x_gf108_sh_mods(sh, b, V9X_GA102_SH_MOD_NEG);
    int saturate;

    word[0] = v9x_gf108_sh_dst(sh, dst, &saturate);
    word[1] = V9X_GF108_SH_FMAD;
    if (saturate) {
        word[0] |= 1ul << 5;
    }
    if (v9x_gf108_sh_mods(sh, c, V9X_GA102_SH_MOD_NEG) != 0ul) {
        word[0] |= 1ul << 8;
    }
    if (negate != 0ul) {
        word[0] |= 1ul << 9;
    }
    v9x_gf108_sh_sources(sh, a, b, c, 1, word);
    v9x_gf108_sh_emit(sh, word[0], word[1]);
}

/* emitMINMAX. */
static void v9x_gf108_sh_pick(struct v9x_ga102_sh *sh, v9x_u32 dst, v9x_u32 a,
                              v9x_u32 b, v9x_u32 op)
{
    v9x_u32 word[2];

    word[0] = (v9x_gf108_sh_plain(sh, dst, 1ul) << V9X_GF108_SH_AT_DST) |
              v9x_gf108_sh_signs(sh, a, b);
    word[1] = op;
    v9x_gf108_sh_sources(sh, a, b, 0ul, 0, word);
    v9x_gf108_sh_emit(sh, word[0], word[1]);
}

void v9x_ga102_sh_fmin(struct v9x_ga102_sh *sh, v9x_u32 dst, v9x_u32 a,
                       v9x_u32 b)
{
    v9x_gf108_sh_pick(sh, dst, a, b, V9X_GF108_SH_FMIN);
}

void v9x_ga102_sh_fmax(struct v9x_ga102_sh *sh, v9x_u32 dst, v9x_u32 a,
                       v9x_u32 b)
{
    v9x_gf108_sh_pick(sh, dst, a, b, V9X_GF108_SH_FMAX);
}

/* emitSET into a predicate, at 17; the inverse, at 14, goes to PT. The
 * condition's four bits are emitCondCode's, at 23 of the second word. */
void v9x_ga102_sh_fsetp(struct v9x_ga102_sh *sh, v9x_u32 p, v9x_u32 cc,
                        v9x_u32 a, v9x_u32 b)
{
    v9x_u32 word[2];

    if (p >= V9X_GA102_SH_PT || cc == 0ul || cc > V9X_GA102_SH_CC_GEU) {
        v9x_gf108_sh_invalid(sh);
        return;
    }
    word[0] = (p << 17) | (V9X_GA102_SH_PT << 14) |
              v9x_gf108_sh_signs(sh, a, b);
    word[1] = V9X_GF108_SH_FSETP | (cc << 23);
    v9x_gf108_sh_sources(sh, a, b, 0ul, 0, word);
    v9x_gf108_sh_emit(sh, word[0], word[1]);
}

/*
 * emitSELP's form, the predicate where the third register would be. It takes
 * 20 bits of immediate, so one of 32 goes by two moves, the second under the
 * predicate's inverse.
 */
void v9x_ga102_sh_sel(struct v9x_ga102_sh *sh, v9x_u32 dst, v9x_u32 a,
                      v9x_u32 b, v9x_u32 pred)
{
    v9x_u32 word[2];
    v9x_u32 bits;

    if (pred > 15ul || ((a | b) & V9X_GA102_SH_MODS) != 0ul) {
        v9x_gf108_sh_invalid(sh);
        return;
    }
    if (v9x_gf108_sh_file(b) == V9X_GA102_SH_FILE_IMM) {
        if (sh->guard != V9X_GA102_SH_PT) {
            v9x_gf108_sh_invalid(sh);
            return;
        }
        bits = v9x_gf108_sh_take_imm(sh, b);
        if (a != dst) {
            v9x_ga102_sh_mov(sh, dst, a);
        }
        v9x_ga102_sh_imm(sh, bits);
        v9x_ga102_sh_predicate(sh, pred ^ V9X_GA102_SH_PNOT);
        v9x_ga102_sh_mov(sh, dst, V9X_GA102_SH_IMM);
        return;
    }
    word[0] = 0x00000004ul |
              (v9x_gf108_sh_plain(sh, dst, 1ul) << V9X_GF108_SH_AT_DST);
    word[1] = V9X_GF108_SH_SEL |
              ((pred & V9X_GA102_SH_PT) << V9X_GF108_SH_AT_SRC2);
    if ((pred & V9X_GA102_SH_PNOT) != 0ul) {
        word[1] |= 1ul << 20;
    }
    v9x_gf108_sh_sources(sh, a, b, 0ul, 0, word);
    v9x_gf108_sh_emit(sh, word[0], word[1]);
}

/* One over what makes ga102_shader.h's turns of radians, 2 pi's bits. */
#define V9X_GF108_SH_TWO_PI          0x40c90fdbul

/* emitPreOp: src, a register, made ready for the power of two (power 1) or
 * for the cosine and sine, which take radians here. */
static void v9x_gf108_sh_prepare(struct v9x_ga102_sh *sh, v9x_u32 dst,
                                 v9x_u32 power, v9x_u32 src)
{
    v9x_u32 mods = v9x_gf108_sh_mods(sh, src, V9X_GF108_SH_SIGNS);
    v9x_u32 low = (power << 5) |
                  (v9x_gf108_sh_plain(sh, dst, 1ul) << V9X_GF108_SH_AT_DST) |
                  (v9x_gf108_sh_reg(sh, src, 1ul) << V9X_GF108_SH_AT_SRC1);

    if ((mods & V9X_GA102_SH_MOD_ABS) != 0ul) {
        low |= 1ul << 6;
    }
    if ((mods & V9X_GA102_SH_MOD_NEG) != 0ul) {
        low |= 1ul << 8;
    }
    v9x_gf108_sh_emit(sh, low, V9X_GF108_SH_PREPARE);
}

/* emitSFnOp. The source is a register. Cosine, sine and the power of two
 * take theirs from emitPreOp, here in dst. */
void v9x_ga102_sh_mufu(struct v9x_ga102_sh *sh, v9x_u32 dst, v9x_u32 fn,
                       v9x_u32 src)
{
    v9x_u32 mods;
    v9x_u32 low;

    if (fn > V9X_GA102_SH_MUFU_RSQ || sh->guard != V9X_GA102_SH_PT ||
        v9x_gf108_sh_file(src) != V9X_GA102_SH_FILE_R) {
        v9x_gf108_sh_invalid(sh);
        return;
    }
    if (fn == V9X_GA102_SH_MUFU_COS || fn == V9X_GA102_SH_MUFU_SIN) {
        v9x_ga102_sh_imm(sh, V9X_GF108_SH_TWO_PI);
        v9x_ga102_sh_fmul(sh, dst, src, V9X_GA102_SH_IMM);
        src = dst;
    }
    if (fn <= V9X_GA102_SH_MUFU_EX2) {
        v9x_gf108_sh_prepare(sh, dst, fn == V9X_GA102_SH_MUFU_EX2 ? 1ul : 0ul,
                             src);
        src = dst;
    }
    mods = v9x_gf108_sh_mods(sh, src, V9X_GF108_SH_SIGNS);
    low = (fn << V9X_GF108_SH_AT_SRC1) |
          (v9x_gf108_sh_plain(sh, dst, 1ul) << V9X_GF108_SH_AT_DST) |
          (v9x_gf108_sh_reg(sh, src, 1ul) << V9X_GF108_SH_AT_SRC0);
    if ((mods & V9X_GA102_SH_MOD_ABS) != 0ul) {
        low |= 1ul << 7;
    }
    if ((mods & V9X_GA102_SH_MOD_NEG) != 0ul) {
        low |= 1ul << 9;
    }
    v9x_gf108_sh_emit(sh, low, V9X_GF108_SH_SFN);
}

/* emitCVT from f32, both sizes 2 to the 2; low and high say to what. */
static void v9x_gf108_sh_convert(struct v9x_ga102_sh *sh, v9x_u32 dst,
                                 v9x_u32 src, v9x_u32 low, v9x_u32 high)
{
    v9x_u32 mods = v9x_gf108_sh_mods(sh, src, V9X_GF108_SH_SIGNS);
    v9x_u32 word[2];

    word[0] = 0x00000004ul | low | (2ul << 20) | (2ul << 23) |
              (v9x_gf108_sh_plain(sh, dst, 1ul) << V9X_GF108_SH_AT_DST);
    word[1] = V9X_GF108_SH_CVT | high;
    if ((mods & V9X_GA102_SH_MOD_ABS) != 0ul) {
        word[0] |= 1ul << 6;
    }
    if ((mods & V9X_GA102_SH_MOD_NEG) != 0ul) {
        word[0] |= 1ul << 8;
    }
    if (v9x_gf108_sh_file(src) == V9X_GA102_SH_FILE_C) {
        v9x_gf108_sh_constant(sh, src, V9X_GF108_SH_CONST1, word);
    } else if (v9x_gf108_sh_file(src) == V9X_GA102_SH_FILE_R) {
        word[0] |= v9x_gf108_sh_reg(sh, src, 1ul) << V9X_GF108_SH_AT_SRC1;
    } else {
        v9x_gf108_sh_invalid(sh);
    }
    v9x_gf108_sh_emit(sh, word[0], word[1]);
}

/* OP_FLOOR: down to a whole number, still a float. */
void v9x_ga102_sh_floor(struct v9x_ga102_sh *sh, v9x_u32 dst, v9x_u32 src)
{
    v9x_gf108_sh_convert(sh, dst, src, 1ul << 7, 1ul << 17);
}

/* Towards zero (ROUND_Z), to s32. */
void v9x_ga102_sh_whole(struct v9x_ga102_sh *sh, v9x_u32 dst, v9x_u32 src)
{
    v9x_gf108_sh_convert(sh, dst, src, 1ul << 7, (3ul << 17) | 0x04000000ul);
}

/* emitLOAD from a constant buffer, one word (emitLoadStoreType's 80h). */
void v9x_gf108_sh_indexed(struct v9x_ga102_sh *sh, v9x_u32 dst, v9x_u32 index,
                          v9x_u32 buffer, v9x_u32 offset)
{
    v9x_u32 word[2];

    word[0] = 0x00000086ul |
              (v9x_gf108_sh_plain(sh, dst, 1ul) << V9X_GF108_SH_AT_DST) |
              (v9x_gf108_sh_plain(sh, index, 1ul) << V9X_GF108_SH_AT_SRC0);
    word[1] = V9X_GF108_SH_LDC;
    if (offset > 0xfffful) {
        v9x_gf108_sh_invalid(sh);
    }
    v9x_gf108_sh_constant(sh, V9X_GA102_SH_C(buffer, offset), 0ul, word);
    v9x_gf108_sh_emit(sh, word[0], word[1]);
}

/* An attribute's address and word count, which vfetch and export share. */
static int v9x_gf108_sh_attribute(struct v9x_ga102_sh *sh, v9x_u32 address,
                                  v9x_u32 count)
{
    if (count == 0ul || count > 4ul || (address & 3ul) != 0ul ||
        address + count * 4ul > 0x400ul) {
        v9x_gf108_sh_invalid(sh);
        return 0;
    }
    return 1;
}

/* emitVFETCH: no index, and the vertex is this one. */
void v9x_ga102_sh_ald(struct v9x_ga102_sh *sh, v9x_u32 reg, v9x_u32 address,
                      v9x_u32 count)
{
    if (v9x_gf108_sh_attribute(sh, address, count)) {
        v9x_gf108_sh_emit(
            sh, 0x00000006ul | ((count - 1ul) << 5) |
                (v9x_gf108_sh_plain(sh, reg, count) << V9X_GF108_SH_AT_DST) |
                (V9X_GF108_SH_ZERO << V9X_GF108_SH_AT_SRC0) |
                (V9X_GF108_SH_ZERO << V9X_GF108_SH_AT_SRC1),
            V9X_GF108_SH_VFETCH | address);
    }
}

/* emitEXPORT. */
void v9x_ga102_sh_ast(struct v9x_ga102_sh *sh, v9x_u32 address, v9x_u32 reg,
                      v9x_u32 count)
{
    if (v9x_gf108_sh_attribute(sh, address, count)) {
        v9x_gf108_sh_emit(
            sh, 0x00000006ul | ((count - 1ul) << 5) |
                (V9X_GF108_SH_ZERO << V9X_GF108_SH_AT_SRC0) |
                (v9x_gf108_sh_plain(sh, reg, count) << V9X_GF108_SH_AT_SRC1),
            V9X_GF108_SH_EXPORT | address |
                (V9X_GF108_SH_ZERO << V9X_GF108_SH_AT_SRC2));
    }
}

/* emitINTERP, OP_LINTERP: the varying as the rasterizer has it, over w when
 * the header calls it perspective, or a flat one's constant (mode 2). */
void v9x_ga102_sh_ipa(struct v9x_ga102_sh *sh, v9x_u32 dst, v9x_u32 address,
                      v9x_u32 mode)
{
    if (address >= 0x400ul || (address & 3ul) != 0ul ||
        mode > V9X_GA102_SH_IPA_FLAT) {
        v9x_gf108_sh_invalid(sh);
        return;
    }
    v9x_gf108_sh_emit(
        sh, (mode == V9X_GA102_SH_IPA_FLAT ? 2ul << 6 : 0ul) |
            (v9x_gf108_sh_plain(sh, dst, 1ul) << V9X_GF108_SH_AT_DST) |
            (V9X_GF108_SH_ZERO << V9X_GF108_SH_AT_SRC0) |
            (V9X_GF108_SH_ZERO << V9X_GF108_SH_AT_SRC1),
        V9X_GF108_SH_INTERP | address |
            (V9X_GF108_SH_ZERO << V9X_GF108_SH_AT_SRC2));
}

/*
 * emitTEX, "p mode" as Mesa calls it: every fetch waits for the one before.
 * There is no handle here: the instruction names a texture and a sampler the
 * stage has bound, one number for both, which is the handle's place in the
 * constants. The components go to registers in a row, so ba is rg's next
 * two. A bias or a level is in extra.
 */
void v9x_ga102_sh_tex(struct v9x_ga102_sh *sh, v9x_u32 rg, v9x_u32 ba,
                      v9x_u32 coords, v9x_u32 extra, v9x_u32 buffer,
                      v9x_u32 handle, v9x_u32 shape, v9x_u32 lod,
                      v9x_u32 mask, v9x_u32 live)
{
    v9x_u32 parts = 0ul;
    v9x_u32 index;
    v9x_u32 low = 0x00000106ul;
    v9x_u32 high = V9X_GF108_SH_TEX;

    for (index = 0ul; index < 4ul; ++index) {
        parts += (mask >> index) & 1ul;
    }
    if (shape < V9X_GA102_SH_TEX_2D || shape > V9X_GA102_SH_TEX_CUBE ||
        lod > V9X_GA102_SH_LOD_LEVEL || mask == 0ul || mask > 0xful ||
        buffer != 0ul || handle > 15ul || live > 1ul ||
        rg == V9X_GA102_SH_RZ || coords == V9X_GA102_SH_RZ ||
        (lod >= V9X_GA102_SH_LOD_BIAS) != (extra != V9X_GA102_SH_RZ) ||
        ba != (parts > 2ul ? rg + 2ul : V9X_GA102_SH_RZ)) {
        v9x_gf108_sh_invalid(sh);
        return;
    }
    low |= (live << 9) |
           (v9x_gf108_sh_plain(sh, rg, parts) << V9X_GF108_SH_AT_DST) |
           (v9x_gf108_sh_plain(sh, coords,
                               shape == V9X_GA102_SH_TEX_2D ? 2ul : 3ul)
            << V9X_GF108_SH_AT_SRC0) |
           (v9x_gf108_sh_plain(sh, extra, 1ul) << V9X_GF108_SH_AT_SRC1);
    if (lod == V9X_GA102_SH_LOD_BIAS) {
        high |= 0x04000000ul;
    } else if (lod == V9X_GA102_SH_LOD_LEVEL) {
        high |= 0x06000000ul;
    } else if (lod == V9X_GA102_SH_LOD_ZERO) {
        high |= 0x02000000ul;
    }
    /* The texture, the sampler, the mask, and the dimensions less one, a
     * cube's 3. */
    high |= handle | (handle << 8) | (mask << 14) |
            ((shape == V9X_GA102_SH_TEX_2D ? 1ul :
              shape == V9X_GA102_SH_TEX_3D ? 2ul : 3ul) << 20);
    v9x_gf108_sh_emit(sh, low, high);
}

/* emitFlow: 1E0h, no condition but the predicate. */
void v9x_ga102_sh_kill(struct v9x_ga102_sh *sh)
{
    v9x_gf108_sh_emit(sh, 0x000001e7ul, V9X_GF108_SH_DISCARD);
}

void v9x_ga102_sh_exit(struct v9x_ga102_sh *sh)
{
    v9x_gf108_sh_emit(sh, 0x000001e7ul, V9X_GF108_SH_EXIT);
    sh->ended = 1ul;
}
