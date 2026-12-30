/*
 * The GA102 shader instruction encoder. include\velocity9x\ga102_shader.h
 * declares it. Bit numbers are the instruction's, 0 to 127, as both Mesa
 * encoders write them; the comment on each instruction names the function
 * it follows in nv50_ir_emit_gv100.cpp. Pure arithmetic, no I/O.
 *
 * Mesa's notices, as its licence asks:
 *
 * Copyright 2020 Red Hat Inc.
 * Copyright 2022 Collabora, Ltd.
 * Copyright 2025 Red Hat.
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
 * THE COPYRIGHT HOLDER(S) OR AUTHOR(S) BE LIABLE FOR ANY CLAIM, DAMAGES OR
 * OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE,
 * ARISING FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR
 * OTHER DEALINGS IN THE SOFTWARE.
 */
#include "velocity9x/ga102_shader.h"

/* Fields every instruction has. */
#define V9X_GA102_SH_BIT_FORM        9u
#define V9X_GA102_SH_BIT_GUARD       12u
#define V9X_GA102_SH_BIT_GUARD_NOT   15u
#define V9X_GA102_SH_BIT_DST         16u
#define V9X_GA102_SH_BIT_SRC0        24u
#define V9X_GA102_SH_BIT_SRC1        32u
#define V9X_GA102_SH_BIT_SRC2        64u
/* The schedule (NAK's set_instr_deps). Bit 109, yield, stays clear: only
 * instructions we do not have ask for it. */
#define V9X_GA102_SH_BIT_DELAY       105u
#define V9X_GA102_SH_BIT_WRITE_BAR   110u
#define V9X_GA102_SH_BIT_READ_BAR    113u
#define V9X_GA102_SH_BIT_WAIT        116u
#define V9X_GA102_SH_NO_BAR          7ul
#define V9X_GA102_SH_DELAY_MAX       15ul
#define V9X_GA102_SH_ALL_BARS        0x3ful

/* emitFormA: which source the constant or immediate replaces. */
#define V9X_GA102_SH_FORM_RRR        1ul
#define V9X_GA102_SH_FORM_RRI        2ul
#define V9X_GA102_SH_FORM_RRC        3ul
#define V9X_GA102_SH_FORM_RIR        4ul
#define V9X_GA102_SH_FORM_RCR        5ul

/* Opcodes: nine bits where a form follows, twelve where none does. */
#define V9X_GA102_SH_OP_MOV          0x002ul
#define V9X_GA102_SH_OP_SEL          0x007ul
#define V9X_GA102_SH_OP_FMNMX        0x009ul
#define V9X_GA102_SH_OP_FSETP        0x00bul
#define V9X_GA102_SH_OP_FMUL         0x020ul
#define V9X_GA102_SH_OP_FADD         0x021ul
#define V9X_GA102_SH_OP_FFMA         0x023ul
#define V9X_GA102_SH_OP_VOTE         0x806ul
#define V9X_GA102_SH_OP_FSWZADD      0x822ul
#define V9X_GA102_SH_OP_F2I          0x105ul
#define V9X_GA102_SH_OP_FRND         0x107ul
#define V9X_GA102_SH_OP_MUFU         0x108ul
#define V9X_GA102_SH_OP_ALD          0x321ul
#define V9X_GA102_SH_OP_AST          0x322ul
#define V9X_GA102_SH_OP_IPA          0x326ul
#define V9X_GA102_SH_OP_NOP          0x918ul
#define V9X_GA102_SH_OP_BRA          0x947ul
#define V9X_GA102_SH_OP_EXIT         0x94dul
#define V9X_GA102_SH_OP_KILL         0x95bul
#define V9X_GA102_SH_OP_TEX          0xb60ul
#define V9X_GA102_SH_OP_TXD          0xb6cul
#define V9X_GA102_SH_OP_LDC          0xb82ul
#define V9X_GA102_SH_OP_SHFL         0xf89ul

/* Rounding, bits 79:78. */
#define V9X_GA102_SH_ROUND_NEAREST   0ul
#define V9X_GA102_SH_ROUND_DOWN      1ul
#define V9X_GA102_SH_ROUND_ZERO      3ul
/* An f32 where a size is a power of two of bytes. */
#define V9X_GA102_SH_SIZE_F32        2ul
/* ldc's size for eight bytes. */
#define V9X_GA102_SH_LOAD_8          5ul

#define V9X_GA102_SH_VOTE_ANY        1ul
/* shfl by butterfly: the pixel whose number differs in the bits of the
 * lane, within four, which bits 12:8 and 4:0 of the bounds say. */
#define V9X_GA102_SH_SHFL_BFLY       3ul
#define V9X_GA102_SH_SHFL_QUAD       0x1c03ul
/* fswzadd's two bits a pixel, the first highest: 1 a - b, 2 b - a. a is the
 * neighbour's value, so the left or upper pixel takes 1. */
#define V9X_GA102_SH_SWZ_ACROSS      0x66ul
#define V9X_GA102_SH_SWZ_DOWN        0x5aul

/*
 * Latencies, in cycles. NAK's Ampere tables give a fixed-latency result
 * 4 or 5 cycles to any reader we have and 5 to a later variable-latency
 * write of the same register; 6 covers both. A predicate takes 13 to guard
 * an instruction and 4 or 5 to be an operand; 13 covers both, and the
 * programs here use few.
 */
#define V9X_GA102_SH_LATENCY_REG     6ul
#define V9X_GA102_SH_LATENCY_PRED    13ul
/* calc_instr_deps.rs: a barrier can be waited on two cycles after the
 * instruction that raises it. */
#define V9X_GA102_SH_LATENCY_BAR     2ul
/* A variable-latency write must issue two cycles after a fixed-latency
 * read of the same register. Every variable instruction keeps the gap. */
#define V9X_GA102_SH_GAP_VARIABLE    2ul
/* Where the count of cycles starts over, which keeps the 16-bit numbers
 * whole. */
#define V9X_GA102_SH_CYCLE_LIMIT     0x8000ul
/* What NVIDIA's own programs give a branch. */
#define V9X_GA102_SH_HOLD_BRANCH     5ul

/* v9x_ga102_sh_emit's last argument: wait for nothing more than what the
 * instruction reads and writes; for all that is pending, as a branch or a
 * label; the same, as the program's end. */
#define V9X_GA102_SH_PLAIN           0
#define V9X_GA102_SH_FLOW            1
#define V9X_GA102_SH_FINISH          2

/* A register span an instruction reads or writes. */
struct v9x_ga102_sh_span {
    v9x_u32 first;
    v9x_u32 count;
};

#define V9X_GA102_SH_READS_MAX       3u
#define V9X_GA102_SH_WRITES_MAX      2u

/* An instruction being built, and what it touches. */
struct v9x_ga102_sh_insn {
    v9x_u32 w[4];
    struct v9x_ga102_sh_span reads[V9X_GA102_SH_READS_MAX];
    struct v9x_ga102_sh_span writes[V9X_GA102_SH_WRITES_MAX];
    v9x_u32 read_count;
    v9x_u32 write_count;
    /* Predicates by number, PT for none. */
    v9x_u32 pred_read;
    v9x_u32 pred_write;
    v9x_u32 variable;
    v9x_u32 imm_used;
};

void v9x_ga102_sh_init(struct v9x_ga102_sh *sh, v9x_u32 *words, v9x_u32 max)
{
    v9x_u32 index;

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
    sh->cycle = 0ul;
    sh->hold = 1ul;
    for (index = 0ul; index < V9X_GA102_SH_REGS; ++index) {
        sh->ready[index] = 0u;
        sh->write_bars[index] = 0u;
        sh->read_bars[index] = 0u;
    }
    for (index = 0ul; index < V9X_GA102_SH_PT; ++index) {
        sh->pred_ready[index] = 0u;
    }
    for (index = 0ul; index < V9X_GA102_SH_BARRIERS; ++index) {
        sh->bar_ready[index] = 0u;
    }
    sh->bars_used = 0ul;
    sh->bar_next = 0ul;
}

void v9x_ga102_sh_imm(struct v9x_ga102_sh *sh, v9x_u32 bits)
{
    if (sh->imm_set) {
        sh->invalid = 1ul;
    }
    sh->imm = bits;
    sh->imm_set = 1ul;
}

void v9x_ga102_sh_predicate(struct v9x_ga102_sh *sh, v9x_u32 pred)
{
    if (sh->guard != V9X_GA102_SH_PT || pred > 15ul) {
        sh->invalid = 1ul;
        return;
    }
    sh->guard = pred;
}

/* Put value in bits [bit, bit + width) of an instruction whose bits there
 * are clear. The one field that crosses a word is a constant's offset. */
static void v9x_ga102_sh_field(v9x_u32 *w, v9x_u32 bit, v9x_u32 width,
                               v9x_u32 value)
{
    v9x_u32 word = bit >> 5;
    v9x_u32 shift = bit & 31ul;

    w[word] |= value << shift;
    if (shift + width > 32ul) {
        w[word + 1ul] |= value >> (32ul - shift);
    }
}

static void v9x_ga102_sh_refield(v9x_u32 *w, v9x_u32 bit, v9x_u32 width,
                                 v9x_u32 value)
{
    v9x_u32 mask = ((1ul << width) - 1ul) << (bit & 31ul);

    w[bit >> 5] = (w[bit >> 5] & ~mask) | (value << (bit & 31ul));
}

static v9x_u32 v9x_ga102_sh_file(v9x_u32 operand)
{
    return operand >> V9X_GA102_SH_FILE_SHIFT;
}

static void v9x_ga102_sh_begin(struct v9x_ga102_sh_insn *insn, v9x_u32 op)
{
    insn->w[0] = op;
    insn->w[1] = 0ul;
    insn->w[2] = 0ul;
    insn->w[3] = 0ul;
    insn->read_count = 0ul;
    insn->write_count = 0ul;
    insn->pred_read = V9X_GA102_SH_PT;
    insn->pred_write = V9X_GA102_SH_PT;
    insn->variable = 0ul;
    insn->imm_used = 0ul;
}

/*
 * Name a register span at a field. RZ is encodable anywhere and touches
 * nothing. align is what a span of several registers must start on
 * (NAK's vector registers: even for two, a multiple of 4 above).
 */
static void v9x_ga102_sh_reg(struct v9x_ga102_sh *sh,
                             struct v9x_ga102_sh_insn *insn, v9x_u32 bit,
                             v9x_u32 reg, v9x_u32 count, int write)
{
    v9x_u32 align = count > 2ul ? 4ul : count;
    struct v9x_ga102_sh_span *span;

    if (reg > V9X_GA102_SH_RZ) {
        sh->invalid = 1ul;
        return;
    }
    v9x_ga102_sh_field(insn->w, bit, 8ul, reg);
    if (reg == V9X_GA102_SH_RZ) {
        return;
    }
    if ((reg & (align - 1ul)) != 0ul || reg + count > V9X_GA102_SH_REGS) {
        sh->invalid = 1ul;
        return;
    }
    if (write) {
        span = &insn->writes[insn->write_count];
        ++insn->write_count;
    } else {
        span = &insn->reads[insn->read_count];
        ++insn->read_count;
    }
    span->first = reg;
    span->count = count;
}

/* A register source with its sign bits, where the instruction has them. */
static void v9x_ga102_sh_src(struct v9x_ga102_sh *sh,
                             struct v9x_ga102_sh_insn *insn, v9x_u32 bit,
                             v9x_u32 neg_bit, v9x_u32 abs_bit,
                             v9x_u32 operand)
{
    if (v9x_ga102_sh_file(operand) != V9X_GA102_SH_FILE_R) {
        sh->invalid = 1ul;
        return;
    }
    v9x_ga102_sh_reg(sh, insn, bit, operand & 0xfffful, 1ul, 0);
    v9x_ga102_sh_field(insn->w, neg_bit, 1ul,
                       (operand & V9X_GA102_SH_MOD_NEG) != 0ul);
    v9x_ga102_sh_field(insn->w, abs_bit, 1ul,
                       (operand & V9X_GA102_SH_MOD_ABS) != 0ul);
}

/* The middle field: a register, a constant (emitCBUF: buffer at 54,
 * offset at 38) or 32 bits. Signs at 63 and 62. */
static void v9x_ga102_sh_middle(struct v9x_ga102_sh *sh,
                                struct v9x_ga102_sh_insn *insn,
                                v9x_u32 operand)
{
    v9x_u32 file = v9x_ga102_sh_file(operand);
    v9x_u32 offset = operand & 0xfffful;

    if (file == V9X_GA102_SH_FILE_R) {
        v9x_ga102_sh_src(sh, insn, V9X_GA102_SH_BIT_SRC1, 63ul, 62ul,
                         operand);
        return;
    }
    if (file == V9X_GA102_SH_FILE_IMM) {
        if (!sh->imm_set || operand != V9X_GA102_SH_IMM) {
            sh->invalid = 1ul;
            return;
        }
        insn->w[1] |= sh->imm;
        insn->imm_used = 1ul;
        return;
    }
    if (file != V9X_GA102_SH_FILE_C || (offset & 3ul) != 0ul) {
        sh->invalid = 1ul;
        return;
    }
    v9x_ga102_sh_field(insn->w, 38ul, 16ul, offset);
    v9x_ga102_sh_field(insn->w, 54ul, 5ul,
                       (operand >> V9X_GA102_SH_BUFFER_SHIFT) &
                       V9X_GA102_SH_BUFFER_MAX);
    v9x_ga102_sh_field(insn->w, 63ul, 1ul,
                       (operand & V9X_GA102_SH_MOD_NEG) != 0ul);
    v9x_ga102_sh_field(insn->w, 62ul, 1ul,
                       (operand & V9X_GA102_SH_MOD_ABS) != 0ul);
}

/* Refuse a modifier an instruction would drop. */
static void v9x_ga102_sh_only(struct v9x_ga102_sh *sh, v9x_u32 operand,
                              v9x_u32 allowed)
{
    if ((operand & V9X_GA102_SH_MODS & ~allowed) != 0ul) {
        sh->invalid = 1ul;
    }
}

/*
 * emitFormA: a in the first field; b in the middle and c last, or, when c
 * is not a register, c in the middle and b last. has_c is clear for an
 * instruction with two sources, whose last field stays clear.
 */
static void v9x_ga102_sh_form(struct v9x_ga102_sh *sh,
                              struct v9x_ga102_sh_insn *insn, v9x_u32 a,
                              v9x_u32 b, v9x_u32 c, int has_c)
{
    v9x_u32 b_file = v9x_ga102_sh_file(b);
    v9x_u32 c_file = has_c ? v9x_ga102_sh_file(c) : V9X_GA102_SH_FILE_R;
    v9x_u32 form = V9X_GA102_SH_FORM_RRR;

    v9x_ga102_sh_src(sh, insn, V9X_GA102_SH_BIT_SRC0, 72ul, 73ul, a);
    if (c_file != V9X_GA102_SH_FILE_R) {
        form = c_file == V9X_GA102_SH_FILE_C ? V9X_GA102_SH_FORM_RRC
                                             : V9X_GA102_SH_FORM_RRI;
        v9x_ga102_sh_middle(sh, insn, c);
        v9x_ga102_sh_src(sh, insn, V9X_GA102_SH_BIT_SRC2, 75ul, 74ul, b);
    } else {
        if (b_file != V9X_GA102_SH_FILE_R) {
            form = b_file == V9X_GA102_SH_FILE_C ? V9X_GA102_SH_FORM_RCR
                                                 : V9X_GA102_SH_FORM_RIR;
        }
        v9x_ga102_sh_middle(sh, insn, b);
        if (has_c) {
            v9x_ga102_sh_src(sh, insn, V9X_GA102_SH_BIT_SRC2, 75ul, 74ul,
                             c);
        }
    }
    v9x_ga102_sh_field(insn->w, V9X_GA102_SH_BIT_FORM, 3ul, form);
}

/* A predicate read as an operand, at 87 with its inversion at 90. */
static void v9x_ga102_sh_pred_src(struct v9x_ga102_sh *sh,
                                  struct v9x_ga102_sh_insn *insn,
                                  v9x_u32 pred)
{
    if (pred > 15ul) {
        sh->invalid = 1ul;
        return;
    }
    v9x_ga102_sh_field(insn->w, 87ul, 3ul, pred & 7ul);
    v9x_ga102_sh_field(insn->w, 90ul, 1ul, pred >> 3);
    insn->pred_read = pred & 7ul;
}

static v9x_u32 v9x_ga102_sh_later(v9x_u32 a, v9x_u32 b)
{
    return a > b ? a : b;
}

/*
 * The cycle the registers and predicates allow the instruction to issue
 * in, and the barriers it has to wait on. A read waits for the last write;
 * a write waits for the last write and for every read.
 */
static v9x_u32 v9x_ga102_sh_needs(const struct v9x_ga102_sh *sh,
                                  const struct v9x_ga102_sh_insn *insn,
                                  v9x_u32 *waits)
{
    v9x_u32 at = 0ul;
    v9x_u32 span;
    v9x_u32 reg;
    v9x_u32 end;

    for (span = 0ul; span < insn->read_count; ++span) {
        end = insn->reads[span].first + insn->reads[span].count;
        for (reg = insn->reads[span].first; reg < end; ++reg) {
            at = v9x_ga102_sh_later(at, sh->ready[reg]);
            *waits |= sh->write_bars[reg];
        }
    }
    for (span = 0ul; span < insn->write_count; ++span) {
        end = insn->writes[span].first + insn->writes[span].count;
        for (reg = insn->writes[span].first; reg < end; ++reg) {
            at = v9x_ga102_sh_later(at, sh->ready[reg]);
            *waits |= sh->write_bars[reg] | sh->read_bars[reg];
        }
    }
    reg = sh->guard & 7ul;
    if (reg != V9X_GA102_SH_PT) {
        at = v9x_ga102_sh_later(at, sh->pred_ready[reg]);
    }
    if (insn->pred_read != V9X_GA102_SH_PT) {
        at = v9x_ga102_sh_later(at, sh->pred_ready[insn->pred_read]);
    }
    if (insn->pred_write != V9X_GA102_SH_PT) {
        at = v9x_ga102_sh_later(at, sh->pred_ready[insn->pred_write]);
    }
    return at;
}

/* Take a barrier no register needs, or the oldest one, which is then
 * waited on first. */
static v9x_u32 v9x_ga102_sh_take_bar(struct v9x_ga102_sh *sh,
                                     v9x_u32 *waits)
{
    v9x_u32 tries;
    v9x_u32 bar;

    for (tries = 0ul; tries < V9X_GA102_SH_BARRIERS; ++tries) {
        bar = (sh->bar_next + tries) % V9X_GA102_SH_BARRIERS;
        if ((sh->bars_used & (1ul << bar)) == 0ul) {
            break;
        }
    }
    if (tries == V9X_GA102_SH_BARRIERS) {
        bar = sh->bar_next;
        *waits |= 1ul << bar;
    }
    sh->bar_next = (bar + 1ul) % V9X_GA102_SH_BARRIERS;
    sh->bars_used |= 1ul << bar;
    return bar;
}

/* Barriers that have been waited on protect nothing any more. */
static void v9x_ga102_sh_drop_bars(struct v9x_ga102_sh *sh, v9x_u32 waits)
{
    v9x_u32 reg;
    v9x_u8 keep = (v9x_u8)(~waits & V9X_GA102_SH_ALL_BARS);

    if (waits == 0ul) {
        return;
    }
    for (reg = 0ul; reg < V9X_GA102_SH_REGS; ++reg) {
        sh->write_bars[reg] = (v9x_u8)(sh->write_bars[reg] & keep);
        sh->read_bars[reg] = (v9x_u8)(sh->read_bars[reg] & keep);
    }
    sh->bars_used &= ~waits;
}

/* Record what the instruction, issuing at sh->cycle, leaves pending. */
static void v9x_ga102_sh_record(struct v9x_ga102_sh *sh,
                                const struct v9x_ga102_sh_insn *insn,
                                v9x_u32 write_bar, v9x_u32 read_bar)
{
    v9x_u32 span;
    v9x_u32 reg;
    v9x_u32 end;

    for (span = 0ul; span < insn->read_count; ++span) {
        end = insn->reads[span].first + insn->reads[span].count;
        sh->registers = v9x_ga102_sh_later(sh->registers, end);
        for (reg = insn->reads[span].first; reg < end; ++reg) {
            if (insn->variable) {
                sh->read_bars[reg] |= (v9x_u8)(1ul << read_bar);
            }
        }
    }
    for (span = 0ul; span < insn->write_count; ++span) {
        end = insn->writes[span].first + insn->writes[span].count;
        sh->registers = v9x_ga102_sh_later(sh->registers, end);
        for (reg = insn->writes[span].first; reg < end; ++reg) {
            if (insn->variable) {
                sh->write_bars[reg] = (v9x_u8)(1ul << write_bar);
            } else {
                sh->ready[reg] = (v9x_u16)(sh->cycle +
                                           V9X_GA102_SH_LATENCY_REG);
            }
        }
    }
    if (insn->pred_write != V9X_GA102_SH_PT) {
        sh->pred_ready[insn->pred_write] =
            (v9x_u16)(sh->cycle + V9X_GA102_SH_LATENCY_PRED);
    }
}

static v9x_u16 v9x_ga102_sh_less(v9x_u16 cycle, v9x_u32 by)
{
    return (v9x_u16)(cycle > by ? cycle - by : 0ul);
}

/* Count the cycles from the last instruction again. What was ready before it
 * is ready still. */
static void v9x_ga102_sh_rebase(struct v9x_ga102_sh *sh)
{
    v9x_u32 index;

    for (index = 0ul; index < V9X_GA102_SH_REGS; ++index) {
        sh->ready[index] = v9x_ga102_sh_less(sh->ready[index], sh->cycle);
    }
    for (index = 0ul; index < V9X_GA102_SH_PT; ++index) {
        sh->pred_ready[index] = v9x_ga102_sh_less(sh->pred_ready[index],
                                                  sh->cycle);
    }
    for (index = 0ul; index < V9X_GA102_SH_BARRIERS; ++index) {
        sh->bar_ready[index] = v9x_ga102_sh_less(sh->bar_ready[index],
                                                 sh->cycle);
    }
    sh->cycle = 0ul;
}

/*
 * Finish an instruction: its guard and schedule, and the delay of the one
 * before it, which is what holds this one back.
 */
static void v9x_ga102_sh_emit(struct v9x_ga102_sh *sh,
                              struct v9x_ga102_sh_insn *insn, int finish)
{
    v9x_u32 waits = 0ul;
    v9x_u32 at;
    v9x_u32 write_bar = V9X_GA102_SH_NO_BAR;
    v9x_u32 read_bar = V9X_GA102_SH_NO_BAR;
    v9x_u32 least = insn->variable ? V9X_GA102_SH_GAP_VARIABLE : 1ul;
    v9x_u32 index;

    if (sh->cycle > V9X_GA102_SH_CYCLE_LIMIT) {
        v9x_ga102_sh_rebase(sh);
    }
    at = v9x_ga102_sh_needs(sh, insn, &waits);
    least = v9x_ga102_sh_later(least, sh->hold);

    if (sh->imm_set != insn->imm_used || sh->ended) {
        sh->invalid = 1ul;
    }
    if (sh->count + V9X_GA102_SH_WORDS > sh->max) {
        sh->overflow = 1ul;
    }
    if (sh->invalid || sh->overflow) {
        return;
    }
    if (finish != V9X_GA102_SH_PLAIN) {
        waits = V9X_GA102_SH_ALL_BARS;
        for (index = 0ul; index < V9X_GA102_SH_REGS; ++index) {
            at = v9x_ga102_sh_later(at, sh->ready[index]);
        }
    }
    if (finish == V9X_GA102_SH_FLOW) {
        for (index = 0ul; index < V9X_GA102_SH_PT; ++index) {
            at = v9x_ga102_sh_later(at, sh->pred_ready[index]);
        }
    }

    v9x_ga102_sh_drop_bars(sh, waits);
    if (insn->variable && insn->write_count != 0ul) {
        write_bar = v9x_ga102_sh_take_bar(sh, &waits);
    }
    if (insn->variable && insn->read_count != 0ul) {
        read_bar = v9x_ga102_sh_take_bar(sh, &waits);
    }
    v9x_ga102_sh_drop_bars(sh, waits);
    if (write_bar != V9X_GA102_SH_NO_BAR) {
        sh->bars_used |= 1ul << write_bar;
    }
    if (read_bar != V9X_GA102_SH_NO_BAR) {
        sh->bars_used |= 1ul << read_bar;
    }

    for (index = 0ul; index < V9X_GA102_SH_BARRIERS; ++index) {
        if ((waits & (1ul << index)) != 0ul) {
            at = v9x_ga102_sh_later(at, sh->bar_ready[index]);
        }
    }

    if (sh->count != 0ul) {
        at = v9x_ga102_sh_later(at, sh->cycle + least);
        /* The longest latency is under the longest delay, so one
         * instruction can always hold the next back far enough. */
        v9x_ga102_sh_refield(&sh->words[sh->count - V9X_GA102_SH_WORDS],
                             V9X_GA102_SH_BIT_DELAY, 4ul, at - sh->cycle);
    }
    sh->cycle = at;
    sh->hold = 1ul;

    v9x_ga102_sh_field(insn->w, V9X_GA102_SH_BIT_GUARD, 3ul,
                       sh->guard & 7ul);
    v9x_ga102_sh_field(insn->w, V9X_GA102_SH_BIT_GUARD_NOT, 1ul,
                       sh->guard >> 3);
    v9x_ga102_sh_field(insn->w, V9X_GA102_SH_BIT_DELAY, 4ul,
                       finish == V9X_GA102_SH_FINISH ?
                           V9X_GA102_SH_DELAY_MAX : 1ul);
    v9x_ga102_sh_field(insn->w, V9X_GA102_SH_BIT_WRITE_BAR, 3ul, write_bar);
    v9x_ga102_sh_field(insn->w, V9X_GA102_SH_BIT_READ_BAR, 3ul, read_bar);
    v9x_ga102_sh_field(insn->w, V9X_GA102_SH_BIT_WAIT, 6ul, waits);

    v9x_ga102_sh_record(sh, insn, write_bar, read_bar);
    if (write_bar != V9X_GA102_SH_NO_BAR) {
        sh->bar_ready[write_bar] = (v9x_u16)(at + V9X_GA102_SH_LATENCY_BAR);
    }
    if (read_bar != V9X_GA102_SH_NO_BAR) {
        sh->bar_ready[read_bar] = (v9x_u16)(at + V9X_GA102_SH_LATENCY_BAR);
    }

    for (index = 0ul; index < V9X_GA102_SH_WORDS; ++index) {
        sh->words[sh->count + index] = insn->w[index];
    }
    sh->count += V9X_GA102_SH_WORDS;
    sh->imm_set = 0ul;
    sh->guard = V9X_GA102_SH_PT;
}

/* A destination register, with nothing but SAT allowed on it. */
static void v9x_ga102_sh_dst(struct v9x_ga102_sh *sh,
                             struct v9x_ga102_sh_insn *insn, v9x_u32 dst,
                             v9x_u32 allowed)
{
    v9x_ga102_sh_only(sh, dst, allowed);
    v9x_ga102_sh_reg(sh, insn, V9X_GA102_SH_BIT_DST,
                     dst & ~V9X_GA102_SH_MODS, 1ul, 1);
}

#define V9X_GA102_SH_NA (V9X_GA102_SH_MOD_NEG | V9X_GA102_SH_MOD_ABS)

/* emitMOV: all four lanes, bits 75:72. */
void v9x_ga102_sh_mov(struct v9x_ga102_sh *sh, v9x_u32 dst, v9x_u32 src)
{
    struct v9x_ga102_sh_insn insn;
    v9x_u32 file = v9x_ga102_sh_file(src);
    v9x_u32 form = V9X_GA102_SH_FORM_RRR;

    v9x_ga102_sh_begin(&insn, V9X_GA102_SH_OP_MOV);
    v9x_ga102_sh_only(sh, src, 0ul);
    v9x_ga102_sh_dst(sh, &insn, dst, 0ul);
    if (file != V9X_GA102_SH_FILE_R) {
        form = file == V9X_GA102_SH_FILE_C ? V9X_GA102_SH_FORM_RCR
                                           : V9X_GA102_SH_FORM_RIR;
    }
    v9x_ga102_sh_middle(sh, &insn, src);
    v9x_ga102_sh_field(insn.w, V9X_GA102_SH_BIT_FORM, 3ul, form);
    v9x_ga102_sh_field(insn.w, 72ul, 4ul, 0xful);
    v9x_ga102_sh_emit(sh, &insn, V9X_GA102_SH_PLAIN);
}

/* emitFADD: a second source that is not a register takes the third's
 * place, and the second is then RZ, as NAK has it. */
void v9x_ga102_sh_fadd(struct v9x_ga102_sh *sh, v9x_u32 dst, v9x_u32 a,
                       v9x_u32 b)
{
    struct v9x_ga102_sh_insn insn;

    v9x_ga102_sh_begin(&insn, V9X_GA102_SH_OP_FADD);
    v9x_ga102_sh_only(sh, a, V9X_GA102_SH_NA);
    v9x_ga102_sh_only(sh, b, V9X_GA102_SH_NA);
    v9x_ga102_sh_dst(sh, &insn, dst, V9X_GA102_SH_MOD_SAT);
    if (v9x_ga102_sh_file(b) == V9X_GA102_SH_FILE_R) {
        v9x_ga102_sh_form(sh, &insn, a, b, 0ul, 0);
    } else {
        v9x_ga102_sh_form(sh, &insn, a, V9X_GA102_SH_RZ, b, 1);
    }
    v9x_ga102_sh_field(insn.w, 77ul, 1ul,
                       (dst & V9X_GA102_SH_MOD_SAT) != 0ul);
    v9x_ga102_sh_emit(sh, &insn, V9X_GA102_SH_PLAIN);
}

/* emitFMUL: 84 holds the power of two the result is scaled by, biased by
 * 4. The third source is RZ, as NAK has it. */
static void v9x_ga102_sh_fmul_round(struct v9x_ga102_sh *sh, v9x_u32 dst,
                                    v9x_u32 a, v9x_u32 b, v9x_u32 round,
                                    v9x_u32 zero_wins)
{
    struct v9x_ga102_sh_insn insn;

    v9x_ga102_sh_begin(&insn, V9X_GA102_SH_OP_FMUL);
    v9x_ga102_sh_only(sh, a, V9X_GA102_SH_NA);
    v9x_ga102_sh_only(sh, b, V9X_GA102_SH_NA);
    v9x_ga102_sh_dst(sh, &insn, dst, V9X_GA102_SH_MOD_SAT);
    v9x_ga102_sh_form(sh, &insn, a, b, V9X_GA102_SH_RZ, 1);
    v9x_ga102_sh_field(insn.w, 76ul, 1ul, zero_wins);
    v9x_ga102_sh_field(insn.w, 77ul, 1ul,
                       (dst & V9X_GA102_SH_MOD_SAT) != 0ul);
    v9x_ga102_sh_field(insn.w, 78ul, 2ul, round);
    v9x_ga102_sh_field(insn.w, 84ul, 3ul, 4ul);
    v9x_ga102_sh_emit(sh, &insn, V9X_GA102_SH_PLAIN);
}

void v9x_ga102_sh_fmul(struct v9x_ga102_sh *sh, v9x_u32 dst, v9x_u32 a,
                       v9x_u32 b)
{
    v9x_ga102_sh_fmul_round(sh, dst, a, b, V9X_GA102_SH_ROUND_NEAREST, 0ul);
}

void v9x_ga102_sh_fmul_rz(struct v9x_ga102_sh *sh, v9x_u32 dst, v9x_u32 a,
                          v9x_u32 b)
{
    v9x_ga102_sh_fmul_round(sh, dst, a, b, V9X_GA102_SH_ROUND_ZERO, 0ul);
}

void v9x_ga102_sh_fmul_dnz(struct v9x_ga102_sh *sh, v9x_u32 dst, v9x_u32 a,
                           v9x_u32 b)
{
    v9x_ga102_sh_fmul_round(sh, dst, a, b, V9X_GA102_SH_ROUND_NEAREST, 1ul);
}

/* emitFFMA. */
void v9x_ga102_sh_fmad(struct v9x_ga102_sh *sh, v9x_u32 dst, v9x_u32 a,
                       v9x_u32 b, v9x_u32 c)
{
    struct v9x_ga102_sh_insn insn;

    v9x_ga102_sh_begin(&insn, V9X_GA102_SH_OP_FFMA);
    v9x_ga102_sh_only(sh, a, V9X_GA102_SH_NA);
    v9x_ga102_sh_only(sh, b, V9X_GA102_SH_NA);
    v9x_ga102_sh_only(sh, c, V9X_GA102_SH_NA);
    v9x_ga102_sh_dst(sh, &insn, dst, V9X_GA102_SH_MOD_SAT);
    v9x_ga102_sh_form(sh, &insn, a, b, c, 1);
    v9x_ga102_sh_field(insn.w, 77ul, 1ul,
                       (dst & V9X_GA102_SH_MOD_SAT) != 0ul);
    v9x_ga102_sh_emit(sh, &insn, V9X_GA102_SH_PLAIN);
}

/* emitFMNMX: the smaller where the predicate holds, so PT for a minimum
 * and its inverse for a maximum. */
static void v9x_ga102_sh_fmnmx(struct v9x_ga102_sh *sh, v9x_u32 dst,
                               v9x_u32 a, v9x_u32 b, v9x_u32 smaller)
{
    struct v9x_ga102_sh_insn insn;

    v9x_ga102_sh_begin(&insn, V9X_GA102_SH_OP_FMNMX);
    v9x_ga102_sh_only(sh, a, V9X_GA102_SH_NA);
    v9x_ga102_sh_only(sh, b, V9X_GA102_SH_NA);
    v9x_ga102_sh_dst(sh, &insn, dst, 0ul);
    v9x_ga102_sh_form(sh, &insn, a, b, 0ul, 0);
    v9x_ga102_sh_pred_src(sh, &insn, smaller);
    v9x_ga102_sh_emit(sh, &insn, V9X_GA102_SH_PLAIN);
}

void v9x_ga102_sh_fmin(struct v9x_ga102_sh *sh, v9x_u32 dst, v9x_u32 a,
                       v9x_u32 b)
{
    v9x_ga102_sh_fmnmx(sh, dst, a, b, V9X_GA102_SH_PT);
}

void v9x_ga102_sh_fmax(struct v9x_ga102_sh *sh, v9x_u32 dst, v9x_u32 a,
                       v9x_u32 b)
{
    v9x_ga102_sh_fmnmx(sh, dst, a, b, V9X_GA102_SH_PT | V9X_GA102_SH_PNOT);
}

/* emitFSETP: the result at 81, its inverse at 84 to PT, combined by AND
 * (75:74 clear) with PT. */
void v9x_ga102_sh_fsetp(struct v9x_ga102_sh *sh, v9x_u32 p, v9x_u32 cc,
                        v9x_u32 a, v9x_u32 b)
{
    struct v9x_ga102_sh_insn insn;

    v9x_ga102_sh_begin(&insn, V9X_GA102_SH_OP_FSETP);
    if (p >= V9X_GA102_SH_PT || cc == 0ul || cc > V9X_GA102_SH_CC_GEU) {
        sh->invalid = 1ul;
        return;
    }
    v9x_ga102_sh_only(sh, a, V9X_GA102_SH_NA);
    v9x_ga102_sh_only(sh, b, V9X_GA102_SH_NA);
    v9x_ga102_sh_form(sh, &insn, a, b, 0ul, 0);
    v9x_ga102_sh_field(insn.w, 76ul, 4ul, cc);
    v9x_ga102_sh_field(insn.w, 81ul, 3ul, p);
    v9x_ga102_sh_field(insn.w, 84ul, 3ul, V9X_GA102_SH_PT);
    v9x_ga102_sh_pred_src(sh, &insn, V9X_GA102_SH_PT);
    insn.pred_write = p;
    v9x_ga102_sh_emit(sh, &insn, V9X_GA102_SH_PLAIN);
}

/* emitSEL. */
void v9x_ga102_sh_sel(struct v9x_ga102_sh *sh, v9x_u32 dst, v9x_u32 a,
                      v9x_u32 b, v9x_u32 pred)
{
    struct v9x_ga102_sh_insn insn;

    v9x_ga102_sh_begin(&insn, V9X_GA102_SH_OP_SEL);
    v9x_ga102_sh_only(sh, a, 0ul);
    v9x_ga102_sh_only(sh, b, 0ul);
    v9x_ga102_sh_dst(sh, &insn, dst, 0ul);
    v9x_ga102_sh_form(sh, &insn, a, b, 0ul, 0);
    v9x_ga102_sh_pred_src(sh, &insn, pred);
    v9x_ga102_sh_emit(sh, &insn, V9X_GA102_SH_PLAIN);
}

/* What mufu and frnd share: one source, in the middle field, and a result
 * whose latency is not fixed. */
static void v9x_ga102_sh_unary(struct v9x_ga102_sh *sh,
                               struct v9x_ga102_sh_insn *insn, v9x_u32 dst,
                               v9x_u32 src)
{
    v9x_u32 file = v9x_ga102_sh_file(src);
    v9x_u32 form = V9X_GA102_SH_FORM_RRR;

    v9x_ga102_sh_only(sh, src, V9X_GA102_SH_NA);
    v9x_ga102_sh_dst(sh, insn, dst, 0ul);
    if (file != V9X_GA102_SH_FILE_R) {
        form = file == V9X_GA102_SH_FILE_C ? V9X_GA102_SH_FORM_RCR
                                           : V9X_GA102_SH_FORM_RIR;
    }
    v9x_ga102_sh_middle(sh, insn, src);
    v9x_ga102_sh_field(insn->w, V9X_GA102_SH_BIT_FORM, 3ul, form);
    insn->variable = 1ul;
}

/* emitMUFU. */
void v9x_ga102_sh_mufu(struct v9x_ga102_sh *sh, v9x_u32 dst, v9x_u32 fn,
                       v9x_u32 src)
{
    struct v9x_ga102_sh_insn insn;

    v9x_ga102_sh_begin(&insn, V9X_GA102_SH_OP_MUFU);
    if (fn > V9X_GA102_SH_MUFU_SQRT) {
        sh->invalid = 1ul;
        return;
    }
    v9x_ga102_sh_unary(sh, &insn, dst, src);
    v9x_ga102_sh_field(insn.w, 74ul, 4ul, fn);
    v9x_ga102_sh_emit(sh, &insn, V9X_GA102_SH_PLAIN);
}

/* emitFRND, OP_FLOOR: f32 to f32. */
void v9x_ga102_sh_floor(struct v9x_ga102_sh *sh, v9x_u32 dst, v9x_u32 src)
{
    struct v9x_ga102_sh_insn insn;

    v9x_ga102_sh_begin(&insn, V9X_GA102_SH_OP_FRND);
    v9x_ga102_sh_unary(sh, &insn, dst, src);
    v9x_ga102_sh_field(insn.w, 75ul, 2ul, V9X_GA102_SH_SIZE_F32);
    v9x_ga102_sh_field(insn.w, 78ul, 2ul, V9X_GA102_SH_ROUND_DOWN);
    v9x_ga102_sh_field(insn.w, 84ul, 2ul, V9X_GA102_SH_SIZE_F32);
    v9x_ga102_sh_emit(sh, &insn, V9X_GA102_SH_PLAIN);
}

/* What ald and ast share: the address at 40, the word count at 74, and no
 * indirect offset. */
static int v9x_ga102_sh_attribute(struct v9x_ga102_sh *sh,
                                  struct v9x_ga102_sh_insn *insn,
                                  v9x_u32 address, v9x_u32 count)
{
    if (count == 0ul || count > 4ul || (address & 3ul) != 0ul ||
        address + count * 4ul > 0x400ul) {
        sh->invalid = 1ul;
        return 0;
    }
    v9x_ga102_sh_field(insn->w, V9X_GA102_SH_BIT_SRC0, 8ul,
                       V9X_GA102_SH_RZ);
    v9x_ga102_sh_field(insn->w, 40ul, 10ul, address);
    v9x_ga102_sh_field(insn->w, 74ul, 2ul, count - 1ul);
    insn->variable = 1ul;
    return 1;
}

/* emitALD: the vertex, at 32, is this one. */
void v9x_ga102_sh_ald(struct v9x_ga102_sh *sh, v9x_u32 reg, v9x_u32 address,
                      v9x_u32 count)
{
    struct v9x_ga102_sh_insn insn;

    v9x_ga102_sh_begin(&insn, V9X_GA102_SH_OP_ALD);
    if (!v9x_ga102_sh_attribute(sh, &insn, address, count)) {
        return;
    }
    v9x_ga102_sh_field(insn.w, 32ul, 8ul, V9X_GA102_SH_RZ);
    v9x_ga102_sh_reg(sh, &insn, V9X_GA102_SH_BIT_DST, reg, count, 1);
    v9x_ga102_sh_emit(sh, &insn, V9X_GA102_SH_PLAIN);
}

/* emitAST: the vertex is at 64. */
void v9x_ga102_sh_ast(struct v9x_ga102_sh *sh, v9x_u32 address, v9x_u32 reg,
                      v9x_u32 count)
{
    struct v9x_ga102_sh_insn insn;

    v9x_ga102_sh_begin(&insn, V9X_GA102_SH_OP_AST);
    if (!v9x_ga102_sh_attribute(sh, &insn, address, count)) {
        return;
    }
    v9x_ga102_sh_field(insn.w, 64ul, 8ul, V9X_GA102_SH_RZ);
    v9x_ga102_sh_reg(sh, &insn, V9X_GA102_SH_BIT_SRC1, reg, count, 0);
    v9x_ga102_sh_emit(sh, &insn, V9X_GA102_SH_PLAIN);
}

/* emitF2I, f32 to s32. */
void v9x_ga102_sh_whole(struct v9x_ga102_sh *sh, v9x_u32 dst, v9x_u32 src)
{
    struct v9x_ga102_sh_insn insn;

    v9x_ga102_sh_begin(&insn, V9X_GA102_SH_OP_F2I);
    v9x_ga102_sh_unary(sh, &insn, dst, src);
    v9x_ga102_sh_field(insn.w, 72ul, 1ul, 1ul);
    v9x_ga102_sh_field(insn.w, 75ul, 2ul, V9X_GA102_SH_SIZE_F32);
    v9x_ga102_sh_field(insn.w, 78ul, 2ul, V9X_GA102_SH_ROUND_ZERO);
    v9x_ga102_sh_field(insn.w, 84ul, 2ul, V9X_GA102_SH_SIZE_F32);
    insn.variable = 1ul;
    v9x_ga102_sh_emit(sh, &insn, V9X_GA102_SH_PLAIN);
}

/* emitLDC, the plain mode: the register and the offset added. */
void v9x_ga102_sh_constants(struct v9x_ga102_sh *sh, v9x_u32 dst,
                            v9x_u32 index, v9x_u32 buffer, v9x_u32 offset)
{
    struct v9x_ga102_sh_insn insn;

    v9x_ga102_sh_begin(&insn, V9X_GA102_SH_OP_LDC);
    if (buffer > V9X_GA102_SH_BUFFER_MAX || offset > 0xfffful ||
        (offset & 7ul) != 0ul || dst >= V9X_GA102_SH_RZ) {
        sh->invalid = 1ul;
        return;
    }
    v9x_ga102_sh_reg(sh, &insn, V9X_GA102_SH_BIT_DST, dst, 2ul, 1);
    v9x_ga102_sh_reg(sh, &insn, V9X_GA102_SH_BIT_SRC0, index, 1ul, 0);
    v9x_ga102_sh_field(insn.w, 38ul, 16ul, offset);
    v9x_ga102_sh_field(insn.w, 54ul, 5ul, buffer);
    v9x_ga102_sh_field(insn.w, 73ul, 3ul, V9X_GA102_SH_LOAD_8);
    insn.variable = 1ul;
    v9x_ga102_sh_emit(sh, &insn, V9X_GA102_SH_PLAIN);
}

/* emitIPA: no offset register, no predicate result. */
void v9x_ga102_sh_ipa(struct v9x_ga102_sh *sh, v9x_u32 dst, v9x_u32 address,
                      v9x_u32 mode)
{
    struct v9x_ga102_sh_insn insn;

    v9x_ga102_sh_begin(&insn, V9X_GA102_SH_OP_IPA);
    if (address >= 0x400ul || (address & 3ul) != 0ul ||
        mode > V9X_GA102_SH_IPA_FLAT) {
        sh->invalid = 1ul;
        return;
    }
    v9x_ga102_sh_dst(sh, &insn, dst, 0ul);
    v9x_ga102_sh_field(insn.w, 32ul, 8ul, V9X_GA102_SH_RZ);
    v9x_ga102_sh_field(insn.w, 64ul, 8ul, address >> 2);
    v9x_ga102_sh_field(insn.w, 78ul, 2ul, mode);
    v9x_ga102_sh_field(insn.w, 81ul, 3ul, V9X_GA102_SH_PT);
    insn.variable = 1ul;
    v9x_ga102_sh_emit(sh, &insn, V9X_GA102_SH_PLAIN);
}

static v9x_u32 v9x_ga102_sh_bits(v9x_u32 mask)
{
    v9x_u32 count = 0ul;

    while (mask != 0ul) {
        count += mask & 1ul;
        mask >>= 1;
    }
    return count;
}

/*
 * emitTEX, with the handle in a constant buffer. 84 is the cache priority
 * both encoders give an ordinary fetch.
 *
 * The first group is every coordinate, the second the bias or level, as
 * both compilers group them (nak_nir_lower_tex.c; texConstraintGM107 in
 * nv50_ir_ra.cpp). Until 2026-12-29 z was named in the second: the lookups
 * that had one also kept it after y, where the first group reads it.
 */
void v9x_ga102_sh_tex(struct v9x_ga102_sh *sh, v9x_u32 rg, v9x_u32 ba,
                      v9x_u32 coords, v9x_u32 extra, v9x_u32 buffer,
                      v9x_u32 handle, v9x_u32 shape, v9x_u32 lod,
                      v9x_u32 mask, v9x_u32 live)
{
    struct v9x_ga102_sh_insn insn;
    v9x_u32 parts = v9x_ga102_sh_bits(mask);

    v9x_ga102_sh_begin(&insn, V9X_GA102_SH_OP_TEX);
    if (shape < V9X_GA102_SH_TEX_2D || shape > V9X_GA102_SH_TEX_CUBE ||
        lod > V9X_GA102_SH_LOD_LEVEL || mask == 0ul || mask > 0xful ||
        buffer > V9X_GA102_SH_BUFFER_MAX ||
        handle >= 0x4000ul || live > 1ul || coords >= V9X_GA102_SH_RZ ||
        rg >= V9X_GA102_SH_RZ ||
        (lod >= V9X_GA102_SH_LOD_BIAS) != (extra != V9X_GA102_SH_RZ) ||
        (parts > 2ul) != (ba != V9X_GA102_SH_RZ)) {
        sh->invalid = 1ul;
        return;
    }
    v9x_ga102_sh_reg(sh, &insn, V9X_GA102_SH_BIT_DST, rg,
                     parts > 1ul ? 2ul : 1ul, 1);
    v9x_ga102_sh_reg(sh, &insn, V9X_GA102_SH_BIT_SRC2, ba,
                     parts > 3ul ? 2ul : 1ul, 1);
    v9x_ga102_sh_reg(sh, &insn, V9X_GA102_SH_BIT_SRC0, coords,
                     shape == V9X_GA102_SH_TEX_2D ? 2ul : 3ul, 0);
    v9x_ga102_sh_reg(sh, &insn, V9X_GA102_SH_BIT_SRC1, extra, 1ul, 0);
    v9x_ga102_sh_field(insn.w, 40ul, 14ul, handle);
    v9x_ga102_sh_field(insn.w, 54ul, 5ul, buffer);
    v9x_ga102_sh_field(insn.w, 61ul, 2ul, shape);
    v9x_ga102_sh_field(insn.w, 72ul, 4ul, mask);
    v9x_ga102_sh_field(insn.w, 81ul, 3ul, V9X_GA102_SH_PT);
    v9x_ga102_sh_field(insn.w, 84ul, 3ul, 1ul);
    v9x_ga102_sh_field(insn.w, 87ul, 3ul, lod);
    v9x_ga102_sh_field(insn.w, 90ul, 1ul, live);
    insn.variable = 1ul;
    v9x_ga102_sh_emit(sh, &insn, V9X_GA102_SH_PLAIN);
}

/* emitTXD. The gradients are the second group, as NAK's nak_nir_lower_tex.c
 * and nouveau's handleTXD have them. */
void v9x_ga102_sh_tex_gradients(struct v9x_ga102_sh *sh, v9x_u32 rg,
                                v9x_u32 ba, v9x_u32 coords,
                                v9x_u32 gradients, v9x_u32 buffer,
                                v9x_u32 handle, v9x_u32 mask, v9x_u32 live)
{
    struct v9x_ga102_sh_insn insn;
    v9x_u32 parts = v9x_ga102_sh_bits(mask);

    v9x_ga102_sh_begin(&insn, V9X_GA102_SH_OP_TXD);
    if (mask == 0ul || mask > 0xful || buffer > V9X_GA102_SH_BUFFER_MAX ||
        handle >= 0x4000ul || live > 1ul || coords >= V9X_GA102_SH_RZ ||
        gradients >= V9X_GA102_SH_RZ || rg >= V9X_GA102_SH_RZ ||
        (parts > 2ul) != (ba != V9X_GA102_SH_RZ)) {
        sh->invalid = 1ul;
        return;
    }
    v9x_ga102_sh_reg(sh, &insn, V9X_GA102_SH_BIT_DST, rg,
                     parts > 1ul ? 2ul : 1ul, 1);
    v9x_ga102_sh_reg(sh, &insn, V9X_GA102_SH_BIT_SRC2, ba,
                     parts > 3ul ? 2ul : 1ul, 1);
    v9x_ga102_sh_reg(sh, &insn, V9X_GA102_SH_BIT_SRC0, coords, 2ul, 0);
    v9x_ga102_sh_reg(sh, &insn, V9X_GA102_SH_BIT_SRC1, gradients, 4ul, 0);
    v9x_ga102_sh_field(insn.w, 40ul, 14ul, handle);
    v9x_ga102_sh_field(insn.w, 54ul, 5ul, buffer);
    v9x_ga102_sh_field(insn.w, 61ul, 2ul, V9X_GA102_SH_TEX_2D);
    v9x_ga102_sh_field(insn.w, 72ul, 4ul, mask);
    v9x_ga102_sh_field(insn.w, 81ul, 3ul, V9X_GA102_SH_PT);
    v9x_ga102_sh_field(insn.w, 90ul, 1ul, live);
    insn.variable = 1ul;
    v9x_ga102_sh_emit(sh, &insn, V9X_GA102_SH_PLAIN);
}

/* emitSHFL, lane and bounds both immediate. */
void v9x_ga102_sh_neighbour(struct v9x_ga102_sh *sh, v9x_u32 dst,
                            v9x_u32 src, v9x_u32 direction)
{
    struct v9x_ga102_sh_insn insn;

    v9x_ga102_sh_begin(&insn, V9X_GA102_SH_OP_SHFL);
    if (direction != V9X_GA102_SH_ACROSS && direction != V9X_GA102_SH_DOWN) {
        sh->invalid = 1ul;
        return;
    }
    v9x_ga102_sh_only(sh, src, 0ul);
    v9x_ga102_sh_dst(sh, &insn, dst, 0ul);
    v9x_ga102_sh_reg(sh, &insn, V9X_GA102_SH_BIT_SRC0, src, 1ul, 0);
    v9x_ga102_sh_field(insn.w, 40ul, 13ul, V9X_GA102_SH_SHFL_QUAD);
    v9x_ga102_sh_field(insn.w, 53ul, 5ul, direction);
    v9x_ga102_sh_field(insn.w, 58ul, 2ul, V9X_GA102_SH_SHFL_BFLY);
    v9x_ga102_sh_field(insn.w, 81ul, 3ul, V9X_GA102_SH_PT);
    insn.variable = 1ul;
    v9x_ga102_sh_emit(sh, &insn, V9X_GA102_SH_PLAIN);
}

/* emitFSWZADD, as both compilers follow a shfl with it for a derivative. */
void v9x_ga102_sh_difference(struct v9x_ga102_sh *sh, v9x_u32 dst,
                             v9x_u32 other, v9x_u32 own, v9x_u32 direction)
{
    struct v9x_ga102_sh_insn insn;

    v9x_ga102_sh_begin(&insn, V9X_GA102_SH_OP_FSWZADD);
    if (direction != V9X_GA102_SH_ACROSS && direction != V9X_GA102_SH_DOWN) {
        sh->invalid = 1ul;
        return;
    }
    v9x_ga102_sh_only(sh, other, 0ul);
    v9x_ga102_sh_only(sh, own, 0ul);
    v9x_ga102_sh_dst(sh, &insn, dst, 0ul);
    v9x_ga102_sh_reg(sh, &insn, V9X_GA102_SH_BIT_SRC0, other, 1ul, 0);
    v9x_ga102_sh_reg(sh, &insn, V9X_GA102_SH_BIT_SRC2, own, 1ul, 0);
    v9x_ga102_sh_field(insn.w, 32ul, 8ul,
                       direction == V9X_GA102_SH_ACROSS ?
                           V9X_GA102_SH_SWZ_ACROSS : V9X_GA102_SH_SWZ_DOWN);
    v9x_ga102_sh_emit(sh, &insn, V9X_GA102_SH_PLAIN);
}

/* emitVOTE, without the mask it can also give. */
void v9x_ga102_sh_any(struct v9x_ga102_sh *sh, v9x_u32 p, v9x_u32 pred)
{
    struct v9x_ga102_sh_insn insn;

    v9x_ga102_sh_begin(&insn, V9X_GA102_SH_OP_VOTE);
    if (p >= V9X_GA102_SH_PT) {
        sh->invalid = 1ul;
        return;
    }
    v9x_ga102_sh_field(insn.w, V9X_GA102_SH_BIT_DST, 8ul, V9X_GA102_SH_RZ);
    v9x_ga102_sh_field(insn.w, 72ul, 2ul, V9X_GA102_SH_VOTE_ANY);
    v9x_ga102_sh_field(insn.w, 81ul, 3ul, p);
    v9x_ga102_sh_pred_src(sh, &insn, pred);
    insn.pred_write = p;
    v9x_ga102_sh_emit(sh, &insn, V9X_GA102_SH_PLAIN);
}

/* ---- Flow control. ---- */

/* emitNOP, which is what both compilers hang a label on. */
v9x_u32 v9x_ga102_sh_label(struct v9x_ga102_sh *sh)
{
    struct v9x_ga102_sh_insn insn;
    v9x_u32 at = sh->count;

    v9x_ga102_sh_begin(&insn, V9X_GA102_SH_OP_NOP);
    v9x_ga102_sh_emit(sh, &insn, V9X_GA102_SH_FLOW);
    return at;
}

/* emitBRA. Until v9x_ga102_sh_target it goes to the next instruction. */
v9x_u32 v9x_ga102_sh_branch(struct v9x_ga102_sh *sh)
{
    struct v9x_ga102_sh_insn insn;
    v9x_u32 at = sh->count;

    v9x_ga102_sh_begin(&insn, V9X_GA102_SH_OP_BRA);
    v9x_ga102_sh_pred_src(sh, &insn, V9X_GA102_SH_PT);
    v9x_ga102_sh_emit(sh, &insn, V9X_GA102_SH_FLOW);
    sh->hold = V9X_GA102_SH_HOLD_BRANCH;
    return at;
}

/* The distance is from the instruction after, in words, signed, in bits 81
 * to 34. */
void v9x_ga102_sh_target(struct v9x_ga102_sh *sh, v9x_u32 branch,
                         v9x_u32 label)
{
    v9x_u32 distance = label - (branch + V9X_GA102_SH_WORDS);
    v9x_u32 *w = sh->words + branch;

    if (sh->overflow != 0ul || sh->invalid != 0ul) {
        return;                 /* the places are not the program's */
    }
    if (branch >= sh->count || label >= sh->count ||
        (w[0] & 0xffful) != V9X_GA102_SH_OP_BRA) {
        sh->invalid = 1ul;
        return;
    }
    v9x_ga102_sh_refield(w, 34ul, 30ul, distance & 0x3ffffffful);
    v9x_ga102_sh_refield(w, 64ul, 18ul,
                         (distance & 0x80000000ul) != 0ul ? 0x3fffful : 0ul);
}

/* emitKILL. */
void v9x_ga102_sh_kill(struct v9x_ga102_sh *sh)
{
    struct v9x_ga102_sh_insn insn;

    v9x_ga102_sh_begin(&insn, V9X_GA102_SH_OP_KILL);
    v9x_ga102_sh_pred_src(sh, &insn, V9X_GA102_SH_PT);
    insn.variable = 1ul;
    v9x_ga102_sh_emit(sh, &insn, V9X_GA102_SH_PLAIN);
}

/* emitEXIT. The schedule is the one Mesa's built-in GV100 code gives it:
 * the longest delay, and a wait on all six barriers. */
void v9x_ga102_sh_exit(struct v9x_ga102_sh *sh)
{
    struct v9x_ga102_sh_insn insn;

    if (sh->guard != V9X_GA102_SH_PT) {
        sh->invalid = 1ul;
        return;
    }
    v9x_ga102_sh_begin(&insn, V9X_GA102_SH_OP_EXIT);
    v9x_ga102_sh_pred_src(sh, &insn, V9X_GA102_SH_PT);
    v9x_ga102_sh_emit(sh, &insn, V9X_GA102_SH_FINISH);
    sh->ended = 1ul;
}
