/*
 * GA102 (GeForce RTX 3080) shader instruction encoder: the instructions a
 * fixed-function Direct3D pipeline needs, 128 bits each. Pure arithmetic,
 * no I/O. Step 0 of docs\plans\nvidia-ga102-3d.md.
 *
 * The encodings are Mesa's, from two programs written separately: the
 * older driver's nv50_ir_emit_gv100.cpp and NAK's sm70_encode.rs. The host
 * test holds every word against both. Nothing here has run on the card.
 *
 * The chip does not check that a result is ready: each instruction says
 * how long to stall and which of six barriers to wait on. The encoder
 * works both out from the registers named, by NAK's Ampere latencies
 * (sm80_instr_latencies.rs), so a caller never states them.
 *
 * A branch must be one that all 32 pixels of a group take or none does, by a
 * constant or by v9x_ga102_sh_any: the chip's barriers for pixels that part
 * are not used. Everything pending is finished with before a branch and
 * before a label, so the pieces between them are scheduled by themselves.
 */
#ifndef VELOCITY9X_GA102_SHADER_H
#define VELOCITY9X_GA102_SHADER_H

#include "velocity9x/types.h"

/*
 * An operand, packed in a v9x_u32: the file in bits 31:28, a constant
 * buffer in 23:19, modifiers in 18:16, and the register number or byte
 * offset in 15:0.
 *
 *   R    a general register; RZ reads as zero and discards a write
 *   C    a constant, c<buffer>[<byte offset>]
 *   IMM  the 32 bits v9x_ga102_sh_imm set for this instruction
 */
#define V9X_GA102_SH_FILE_SHIFT      28u
#define V9X_GA102_SH_FILE_R          0ul
#define V9X_GA102_SH_FILE_C          1ul
#define V9X_GA102_SH_FILE_IMM        2ul
#define V9X_GA102_SH_BUFFER_SHIFT    19u
#define V9X_GA102_SH_BUFFER_MAX      0x1ful
#define V9X_GA102_SH_R(n)  ((v9x_u32)(n))
#define V9X_GA102_SH_RZ    255ul
#define V9X_GA102_SH_C(buf, off) \
    ((V9X_GA102_SH_FILE_C << V9X_GA102_SH_FILE_SHIFT) | \
     ((v9x_u32)(buf) << V9X_GA102_SH_BUFFER_SHIFT) | (v9x_u32)(off))
#define V9X_GA102_SH_IMM   (V9X_GA102_SH_FILE_IMM << V9X_GA102_SH_FILE_SHIFT)

/*
 * NEG and ABS on a source of a float instruction, SAT (clamp to [0, 1]) on
 * the destination of fadd, fmul and fmad. Anywhere else, or on an
 * immediate, a modifier makes the program invalid.
 */
#define V9X_GA102_SH_MOD_NEG         0x00010000ul
#define V9X_GA102_SH_MOD_ABS         0x00020000ul
#define V9X_GA102_SH_MOD_SAT         0x00040000ul
#define V9X_GA102_SH_MODS            0x00070000ul
#define V9X_GA102_SH_NEG(operand) ((v9x_u32)(operand) | V9X_GA102_SH_MOD_NEG)
#define V9X_GA102_SH_ABS(operand) ((v9x_u32)(operand) | V9X_GA102_SH_MOD_ABS)
#define V9X_GA102_SH_SAT(operand) ((v9x_u32)(operand) | V9X_GA102_SH_MOD_SAT)

/* Predicates P0 to P6; PT is always true. NOT inverts one that is read. */
#define V9X_GA102_SH_PT              7ul
#define V9X_GA102_SH_PNOT            8ul

/* Ordered float comparisons; the U forms also hold when either side is
 * not a number. */
#define V9X_GA102_SH_CC_LT           0x1ul
#define V9X_GA102_SH_CC_EQ           0x2ul
#define V9X_GA102_SH_CC_LE           0x3ul
#define V9X_GA102_SH_CC_GT           0x4ul
#define V9X_GA102_SH_CC_NE           0x5ul
#define V9X_GA102_SH_CC_GE           0x6ul
#define V9X_GA102_SH_CC_LTU          0x9ul
#define V9X_GA102_SH_CC_EQU          0xaul
#define V9X_GA102_SH_CC_LEU          0xbul
#define V9X_GA102_SH_CC_GTU          0xcul
#define V9X_GA102_SH_CC_NEU          0xdul
#define V9X_GA102_SH_CC_GEU          0xeul

/* v9x_ga102_sh_mufu's functions, f32. The cosine and sine take turns, not
 * radians: both compilers multiply by 1 over 2 pi first. */
#define V9X_GA102_SH_MUFU_COS        0ul
#define V9X_GA102_SH_MUFU_SIN        1ul
#define V9X_GA102_SH_MUFU_EX2        2ul
#define V9X_GA102_SH_MUFU_LG2        3ul
#define V9X_GA102_SH_MUFU_RCP        4ul
#define V9X_GA102_SH_MUFU_RSQ        5ul
#define V9X_GA102_SH_MUFU_SQRT       8ul

/* v9x_ga102_sh_ipa's modes. PASS serves both perspective and linear
 * varyings; the shader header says which the varying is. */
#define V9X_GA102_SH_IPA_PASS        0ul
#define V9X_GA102_SH_IPA_FLAT        1ul

/* Texture shapes, and where the level of detail comes from. */
#define V9X_GA102_SH_TEX_2D          1ul
#define V9X_GA102_SH_TEX_3D          2ul
#define V9X_GA102_SH_TEX_CUBE        3ul
#define V9X_GA102_SH_LOD_AUTO        0ul
#define V9X_GA102_SH_LOD_ZERO        1ul
#define V9X_GA102_SH_LOD_BIAS        2ul
#define V9X_GA102_SH_LOD_LEVEL       3ul

/* A quad's neighbour, or the difference to it, across or down. */
#define V9X_GA102_SH_ACROSS          1ul
#define V9X_GA102_SH_DOWN            2ul

#define V9X_GA102_SH_WORDS           4ul
#define V9X_GA102_SH_BARRIERS        6ul
/* The hardware keeps two of the 255 for itself (NAK hw_reserved_gprs). */
#define V9X_GA102_SH_REGS            253ul

struct v9x_ga102_sh {
    v9x_u32 *words;
    v9x_u32 max;
    v9x_u32 count;
    /* Set by a write past max, or by something the chip cannot encode; the
     * program is then unusable. */
    v9x_u32 overflow;
    v9x_u32 invalid;
    v9x_u32 ended;
    /* One more than the highest register named. */
    v9x_u32 registers;
    /* v9x_ga102_sh_imm's and v9x_ga102_sh_predicate's values for the next
     * instruction. */
    v9x_u32 imm;
    v9x_u32 imm_set;
    v9x_u32 guard;
    /* The cycle the last instruction issues in, counted from the first or
     * from where the count last started over; and the least it holds the
     * next one back. */
    v9x_u32 cycle;
    v9x_u32 hold;
    /* The cycle each register's last fixed-latency result can be read. */
    v9x_u16 ready[V9X_GA102_SH_REGS];
    v9x_u16 pred_ready[V9X_GA102_SH_PT];
    /* The barriers, as bits, that say a register has been written by, or
     * read by, an instruction whose latency is not fixed. */
    v9x_u8 write_bars[V9X_GA102_SH_REGS];
    v9x_u8 read_bars[V9X_GA102_SH_REGS];
    /* The cycle each barrier can first be waited on, and those in use. */
    v9x_u16 bar_ready[V9X_GA102_SH_BARRIERS];
    v9x_u32 bars_used;
    v9x_u32 bar_next;
};

void v9x_ga102_sh_init(struct v9x_ga102_sh *sh, v9x_u32 *words, v9x_u32 max);

/* The bits V9X_GA102_SH_IMM stands for in the next instruction. */
void v9x_ga102_sh_imm(struct v9x_ga102_sh *sh, v9x_u32 bits);
/* The next instruction runs only where the predicate holds. */
void v9x_ga102_sh_predicate(struct v9x_ga102_sh *sh, v9x_u32 pred);

/* dst = src, 32 bits; src any file. */
void v9x_ga102_sh_mov(struct v9x_ga102_sh *sh, v9x_u32 dst, v9x_u32 src);
/* dst = a + b; b any file. In these and below, a is a register, results
 * are f32, and rounding is to nearest. */
void v9x_ga102_sh_fadd(struct v9x_ga102_sh *sh, v9x_u32 dst, v9x_u32 a,
                       v9x_u32 b);
/* dst = a * b; b any file. */
void v9x_ga102_sh_fmul(struct v9x_ga102_sh *sh, v9x_u32 dst, v9x_u32 a,
                       v9x_u32 b);
/* The same rounded toward zero, which NAK's authors found a perspective
 * varying's multiply by w needs. */
void v9x_ga102_sh_fmul_rz(struct v9x_ga102_sh *sh, v9x_u32 dst, v9x_u32 a,
                          v9x_u32 b);
/* The same, but zero times anything is zero, infinity too: DirectX's. */
void v9x_ga102_sh_fmul_dnz(struct v9x_ga102_sh *sh, v9x_u32 dst, v9x_u32 a,
                           v9x_u32 b);
/* dst = the largest whole number not above src; src any file. */
void v9x_ga102_sh_floor(struct v9x_ga102_sh *sh, v9x_u32 dst, v9x_u32 src);
/* dst = src rounded towards zero, as a signed whole number; src any file. */
void v9x_ga102_sh_whole(struct v9x_ga102_sh *sh, v9x_u32 dst, v9x_u32 src);
/* The two registers from the even dst on = the 8 bytes of c<buffer> from
 * offset plus register index, a signed count of bytes. Past either end of
 * the buffer the chip reads zero. The encoding has a size of 16 bytes, on
 * which this chip stops (M-Y594FB, boot 97). */
void v9x_ga102_sh_constants(struct v9x_ga102_sh *sh, v9x_u32 dst,
                            v9x_u32 index, v9x_u32 buffer,
                            v9x_u32 offset);
/* dst = a * b + c, fused; one of b and c may be a constant or immediate. */
void v9x_ga102_sh_fmad(struct v9x_ga102_sh *sh, v9x_u32 dst, v9x_u32 a,
                       v9x_u32 b, v9x_u32 c);
void v9x_ga102_sh_fmin(struct v9x_ga102_sh *sh, v9x_u32 dst, v9x_u32 a,
                       v9x_u32 b);
void v9x_ga102_sh_fmax(struct v9x_ga102_sh *sh, v9x_u32 dst, v9x_u32 a,
                       v9x_u32 b);
/* Predicate p (0 to 6) = a compared with b by cc (V9X_GA102_SH_CC_*). */
void v9x_ga102_sh_fsetp(struct v9x_ga102_sh *sh, v9x_u32 p, v9x_u32 cc,
                        v9x_u32 a, v9x_u32 b);
/* dst = pred ? a : b, 32 bits. */
void v9x_ga102_sh_sel(struct v9x_ga102_sh *sh, v9x_u32 dst, v9x_u32 a,
                      v9x_u32 b, v9x_u32 pred);
/* dst = function(src), f32 (V9X_GA102_SH_MUFU_*); src any file. */
void v9x_ga102_sh_mufu(struct v9x_ga102_sh *sh, v9x_u32 dst, v9x_u32 fn,
                       v9x_u32 src);

/*
 * Vertex attributes: count (1 to 4) words between the registers from reg
 * and the attribute's byte address. reg must be a multiple of 2 for two
 * words and of 4 for three or four.
 */
void v9x_ga102_sh_ald(struct v9x_ga102_sh *sh, v9x_u32 reg, v9x_u32 address,
                      v9x_u32 count);
void v9x_ga102_sh_ast(struct v9x_ga102_sh *sh, v9x_u32 address, v9x_u32 reg,
                      v9x_u32 count);
/* dst = the varying at a byte address. A perspective one still has to be
 * multiplied by w (1 over the varying at 7Ch) with fmul_rz. */
void v9x_ga102_sh_ipa(struct v9x_ga102_sh *sh, v9x_u32 dst, v9x_u32 address,
                      v9x_u32 mode);
/*
 * A texture fetch. The handle is the word at c<buffer>[handle * 4]. The
 * coordinates come from the registers at coords: x and y from an even one
 * and the next, or x, y and z, for 3D and cube, from a multiple of 4 on. A
 * bias or a level is in the register extra, RZ when there is neither. The
 * components mask selects go in order to the even register rg and the
 * next, then to the even register ba and the next (RZ if two or fewer).
 * live: no later fetch takes its level of detail from this one's result.
 */
void v9x_ga102_sh_tex(struct v9x_ga102_sh *sh, v9x_u32 rg, v9x_u32 ba,
                      v9x_u32 coords, v9x_u32 extra, v9x_u32 buffer,
                      v9x_u32 handle, v9x_u32 shape, v9x_u32 lod,
                      v9x_u32 mask, v9x_u32 live);

/* The same of a 2D texture with its level of detail from the gradients in
 * the four registers from the multiple of 4 on: du/dx, du/dy, dv/dx, dv/dy. */
void v9x_ga102_sh_tex_gradients(struct v9x_ga102_sh *sh, v9x_u32 rg,
                                v9x_u32 ba, v9x_u32 coords,
                                v9x_u32 gradients, v9x_u32 buffer,
                                v9x_u32 handle, v9x_u32 mask, v9x_u32 live);

/* dst = register src as the quad's neighbour in direction (ACROSS, DOWN)
 * has it. */
void v9x_ga102_sh_neighbour(struct v9x_ga102_sh *sh, v9x_u32 dst,
                            v9x_u32 src, v9x_u32 direction);
/* dst = the right pixel's value less the left's, or the lower's less the
 * upper's: other is the neighbour's, own this pixel's, both registers. */
void v9x_ga102_sh_difference(struct v9x_ga102_sh *sh, v9x_u32 dst,
                             v9x_u32 other, v9x_u32 own, v9x_u32 direction);
/* Predicate p = whether pred holds for any pixel of the group. */
void v9x_ga102_sh_any(struct v9x_ga102_sh *sh, v9x_u32 p, v9x_u32 pred);

/*
 * A place to branch to, and a branch, taken where the predicate set for it
 * holds. Both give their own place; v9x_ga102_sh_target joins them, in either
 * order.
 */
v9x_u32 v9x_ga102_sh_label(struct v9x_ga102_sh *sh);
v9x_u32 v9x_ga102_sh_branch(struct v9x_ga102_sh *sh);
void v9x_ga102_sh_target(struct v9x_ga102_sh *sh, v9x_u32 branch,
                         v9x_u32 label);

/* Discard the fragment, where the predicate holds. The header must say so
 * too. */
void v9x_ga102_sh_kill(struct v9x_ga102_sh *sh);
/* End the program, once everything before has finished. */
void v9x_ga102_sh_exit(struct v9x_ga102_sh *sh);

#endif
