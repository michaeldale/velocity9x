/*
 * PS 2.0, 2.x and 3.0 for SVGA3D: the parsed program written back as the
 * tokens it came from, with what the draw adds (d3d_svga_ps.h).
 *
 *   fog            oC0 is written to a spare temporary instead, held to
 *                  [0, 1] and blended to the fog colour by a factor the
 *                  vertex brings in an input the program does not read
 *   unbound        a lookup becomes a mov of 0, 0, 0, 1
 *   opaque         a lookup is followed by a mov of 1 into the channels
 *                  that took the texel's alpha
 *
 *   v#[aL]         the stream counts beside the loop in a temporary of its
 *                  own, and takes the input whose number the count names by
 *                  comparing it with each. VMware 26 takes the indexed form
 *                  and does not draw what it says (V9XD9 Sm3LodDeriv, boots
 *                  49 to 52), though its loops and their counts are right.
 *
 * The fog colour and the numbers sit in constant registers the program does
 * not read. A program that leaves none, or no temporary, or no input, where
 * one is needed is refused.
 */
#include "d3d_svga_ps.h"

#define V9X_SP9_PREDICATED   0x10000000ul
#define V9X_SP9_CONST_WORDS  7u             /* 224 bits */
#define V9X_SP9_INPUTS       10ul
#define V9X_SP9_TEMPS_2_0    12ul
#define V9X_SP9_TEMPS        32ul
#define V9X_SP9_USAGE_TEXCOORD 5ul
#define V9X_SP9_USAGE_COLOR    10ul
#define V9X_SP9_CHANNEL_Y    0x55ul
#define V9X_SP9_CHANNEL_Z    0xaaul
#define V9X_SP9_CHANNEL_W    0xfful
#define V9X_SP9_INDEXED_SOURCES 4u
#define V9X_SP9_NUMBERS      3u
#define V9X_SP9_LOOP_DEPTH   4u             /* ps_3_0's static nesting */

typedef struct v9x_sp9_gen {
    v9x_u32 *words;
    v9x_u32 capacity;
    v9x_u32 count;
    const V9X_D3D_SVGA_PS_DESC *desc;
    V9X_D3D_SVGA_PS_INFO *info;
    v9x_u32 read[V9X_SP9_CONST_WORDS];      /* c N is read */
    v9x_u32 defined[V9X_SP9_CONST_WORDS];   /* the program defines it */
    v9x_u32 temps;
    v9x_u32 inputs;         /* v N is declared or read */
    v9x_u32 samplers;       /* looked up */
    v9x_u32 fog_temp;       /* NONE without fog */
    v9x_u32 fog_source;     /* the factor's parameter token */
    /* v#[aL]: whether the program has one; the count of each open loop, a
     * channel each, the scratch beside it and the temporaries the inputs
     * are taken into, one a source; the registers holding 0 to 11; and
     * each integer constant's start and step as floats, NONE without. */
    int indexed;
    v9x_u32 count_temp;
    v9x_u32 scratch_temp;
    v9x_u32 input_temp[V9X_SP9_INDEXED_SOURCES];
    v9x_u32 numbers[V9X_SP9_NUMBERS];
    v9x_u32 counts;         /* bit N: a loop counts by i N */
    v9x_u32 count_constant[16];
    v9x_u32 loop_int[V9X_SP9_LOOP_DEPTH];
    v9x_u32 depth;
    int overflow;
} V9X_SP9_GEN;

static void v9x_sp9_put(V9X_SP9_GEN *gen, v9x_u32 word)
{
    if (gen->count >= gen->capacity) {
        gen->overflow = 1;
        return;
    }
    gen->words[gen->count] = word;
    ++gen->count;
}

/* How many registers from src[1] on a matrix form reads. */
static v9x_u32 v9x_sp9_rows(v9x_u32 op)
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
        return 1ul;
    }
}

static int v9x_sp9_scan_source(V9X_SP9_GEN *gen, const V9X_SM_REG *reg,
                               v9x_u32 rows)
{
    v9x_u32 index = reg->index;

    for (; rows != 0ul; --rows, ++index) {
        switch (reg->file) {
        case V9X_SM_FILE_CONST:
            if (index >= V9X_D3D_SVGA_PS_CONSTANTS) {
                return 0;
            }
            gen->read[index / 32ul] |= 1ul << (index % 32ul);
            break;
        case V9X_SM_FILE_TEMP:
            gen->temps |= 1ul << (index & 31ul);
            break;
        case V9X_SM_FILE_CONSTINT:
            gen->info->ints |= 1ul << (index & 15ul);
            break;
        case V9X_SM_FILE_CONSTBOOL:
            gen->info->bools |= 1ul << (index & 15ul);
            break;
        default:
            break;
        }
    }
    return 1;
}

/* A dcl: 2.x's v and t are the colours and the coordinate sets by number,
 * 3.0's v by semantic, of which the vertex has COLOR 0 and 1 and TEXCOORD
 * 0 to 7. */
static int v9x_sp9_scan_dcl(V9X_SP9_GEN *gen, const V9X_SM_INST *inst,
                            int sm3)
{
    v9x_u32 index = inst->dst.index;

    if (inst->dst.file == V9X_SM_FILE_INPUT) {
        gen->inputs |= 1ul << index;
        if (!sm3) {
            gen->info->colors |= 1ul << index;
            return index < 2ul;
        }
        if (inst->imm[0] == V9X_SP9_USAGE_COLOR && inst->imm[1] < 2ul) {
            gen->info->colors |= 1ul << inst->imm[1];
            return 1;
        }
        if (inst->imm[0] == V9X_SP9_USAGE_TEXCOORD &&
            inst->imm[1] < V9X_D3D_SVGA_PS_TEXCOORDS) {
            gen->info->coords |= 1ul << inst->imm[1];
            return 1;
        }
        return 0;
    }
    if (inst->dst.file == V9X_SM_FILE_TEXTURE && !sm3) {
        gen->info->coords |= 1ul << index;
    }
    return 1;
}

static int v9x_sp9_is_lookup(v9x_u32 op)
{
    return op == V9X_SM_OP_TEX || op == V9X_SM_OP_TEXLDL ||
           op == V9X_SM_OP_TEXLDD;
}

static int v9x_sp9_scan(V9X_SP9_GEN *gen, const V9X_SM_PROGRAM *program)
{
    v9x_u32 at;
    v9x_u32 s;

    for (at = 0ul; at < program->count; ++at) {
        const V9X_SM_INST *inst = &program->inst[at];
        v9x_u32 index = inst->dst.index;

        if (inst->op == V9X_SM_OP_DCL) {
            if (!v9x_sp9_scan_dcl(gen, inst, program->major == 3ul)) {
                return 0;
            }
            continue;
        }
        if (inst->op == V9X_SM_OP_DEF) {
            if (index >= V9X_D3D_SVGA_PS_CONSTANTS) {
                return 0;
            }
            gen->defined[index / 32ul] |= 1ul << (index % 32ul);
            continue;
        }
        if ((inst->flags & V9X_SM_INST_HAS_DST) != 0u) {
            if (inst->dst.file == V9X_SM_FILE_COLOROUT && index != 0ul) {
                return 0;       /* one render target */
            }
            if (inst->dst.file == V9X_SM_FILE_TEMP) {
                gen->temps |= 1ul << (index & 31ul);
            }
        }
        if (inst->op == V9X_SM_OP_LOOP) {
            gen->counts |= 1ul << (inst->src[1].index & 15u);
        }
        for (s = 0ul; s < inst->sources; ++s) {
            if (inst->src[s].rel != 0u) {
                if (inst->src[s].file != V9X_SM_FILE_INPUT) {
                    return 0;       /* ps_3_0 indexes nothing else */
                }
                gen->indexed = 1;
            }
            if (!v9x_sp9_scan_source(gen, &inst->src[s],
                                     s == 1ul ? v9x_sp9_rows(inst->op)
                                              : 1ul)) {
                return 0;
            }
        }
        if (v9x_sp9_is_lookup(inst->op)) {
            gen->samplers |= 1ul << (inst->src[1].index & 15u);
        }
    }
    return 1;
}

/* The lowest constant register under `limit` the program neither reads nor
 * defines, taken; NONE when there is none. */
static v9x_u32 v9x_sp9_spare_constant(V9X_SP9_GEN *gen, v9x_u32 limit)
{
    v9x_u32 index;

    for (index = 0ul; index < limit; ++index) {
        v9x_u32 bit = 1ul << (index % 32ul);

        if (((gen->read[index / 32ul] | gen->defined[index / 32ul]) & bit) ==
            0ul) {
            gen->read[index / 32ul] |= bit;
            return index;
        }
    }
    return V9X_D3D_SVGA_PS_NONE;
}

/*
 * An input for the fog factor: COLOR1's alpha where the program reads no
 * COLOR1, else a coordinate set it does not read. Declared here; 0 when
 * the program reads them all.
 */
static int v9x_sp9_fog_input(V9X_SP9_GEN *gen, int sm3)
{
    V9X_D3D_SVGA_PS_INFO *info = gen->info;
    int colour = (info->colors & 2ul) == 0ul;
    v9x_u32 set = 0ul;
    v9x_u32 file = V9X_SM_FILE_INPUT;
    v9x_u32 reg = 1ul;
    v9x_u32 usage = 0ul;

    if (!colour) {
        while ((info->coords & (1ul << set)) != 0ul) {
            ++set;
        }
        if (set >= V9X_D3D_SVGA_PS_TEXCOORDS) {
            return 0;
        }
        file = V9X_SM_FILE_TEXTURE;
        reg = set;
    }
    if (sm3) {
        file = V9X_SM_FILE_INPUT;
        for (reg = 0ul; (gen->inputs & (1ul << reg)) != 0ul; ++reg) {
        }
        if (reg >= V9X_SP9_INPUTS) {
            return 0;
        }
        usage = colour ? V9X_SP9_USAGE_COLOR | (1ul << 16)
                       : V9X_SP9_USAGE_TEXCOORD | (set << 16);
    }
    info->fog_input = colour ? 1ul : 2ul + set;
    gen->fog_source = v9x_d3d_svga_ps_register(file, reg) |
                      (colour ? V9X_SP9_CHANNEL_W << 16 : 0ul);
    v9x_sp9_put(gen, V9X_SM_OP_DCL | (2ul << 24));
    v9x_sp9_put(gen, V9X_SPS_PARAM | usage);
    v9x_sp9_put(gen, v9x_d3d_svga_ps_register(file, reg) | (0xful << 16));
    return 1;
}

static void v9x_sp9_source(V9X_SP9_GEN *gen, const V9X_SM_REG *reg)
{
    v9x_sp9_put(gen, v9x_d3d_svga_ps_register(reg->file, reg->index) |
                         ((v9x_u32)reg->swizzle << 16) |
                         ((v9x_u32)reg->mod << 24));
}

/* An instruction of the stream's own; unused sources are 0. */
static void v9x_sp9_own(V9X_SP9_GEN *gen, v9x_u32 op, v9x_u32 dst, v9x_u32 a,
                        v9x_u32 b, v9x_u32 c)
{
    v9x_u32 sources = c != 0ul ? 3ul : b != 0ul ? 2ul : 1ul;

    v9x_sp9_put(gen, op | ((sources + 1ul) << 24));
    v9x_sp9_put(gen, dst);
    v9x_sp9_put(gen, a);
    if (sources > 1ul) {
        v9x_sp9_put(gen, b);
    }
    if (sources > 2ul) {
        v9x_sp9_put(gen, c);
    }
}

static v9x_u32 v9x_sp9_read(v9x_u32 file, v9x_u32 reg, v9x_u32 swizzle)
{
    return v9x_d3d_svga_ps_register(file, reg) | (swizzle << 16);
}

static v9x_u32 v9x_sp9_write(v9x_u32 temp, v9x_u32 mask)
{
    return v9x_d3d_svga_ps_register(V9X_SM_FILE_TEMP, temp) | (mask << 16);
}

static v9x_u32 v9x_sp9_float(v9x_s32 value)
{
    union {
        float value;
        v9x_u32 bits;
    } convert;

    convert.value = (float)value;
    return convert.bits;
}

/* The current loop's count, as a source. */
static v9x_u32 v9x_sp9_count(const V9X_SP9_GEN *gen)
{
    return v9x_sp9_read(V9X_SM_FILE_TEMP, gen->count_temp,
                        (gen->depth - 1ul) * 0x55ul);
}

/* A loop opens: its count starts. Before the loop instruction, which would
 * have it start again at each turn. */
static int v9x_sp9_open_loop(V9X_SP9_GEN *gen, const V9X_SM_INST *inst)
{
    v9x_u32 counter = inst->src[1].index & 15u;

    if (gen->depth == V9X_SP9_LOOP_DEPTH) {
        return 0;
    }
    gen->loop_int[gen->depth] = counter;
    ++gen->depth;
    v9x_sp9_own(gen, V9X_SM_OP_MOV,
                v9x_sp9_write(gen->count_temp, 1ul << (gen->depth - 1ul)),
                v9x_sp9_read(V9X_SM_FILE_CONST, gen->count_constant[counter],
                             V9X_SP9_CHANNEL_Y), 0ul, 0ul);
    return 1;
}

/* And closes: the count steps, before the instruction that turns it. */
static void v9x_sp9_close_loop(V9X_SP9_GEN *gen)
{
    v9x_sp9_own(gen, V9X_SM_OP_ADD,
                v9x_sp9_write(gen->count_temp, 1ul << (gen->depth - 1ul)),
                v9x_sp9_count(gen),
                v9x_sp9_read(V9X_SM_FILE_CONST,
                             gen->count_constant[gen->loop_int[gen->depth -
                                                              1ul]],
                             V9X_SP9_CHANNEL_Z), 0ul);
    --gen->depth;
}

/*
 * v base[aL] into a temporary: zero, then each declared input from base on
 * where the count is its distance from base. cmp takes its first choice
 * where a value is at least 0, and minus a square is so at 0 alone; the
 * counts are whole numbers, exact as floats.
 */
static void v9x_sp9_take_input(V9X_SP9_GEN *gen, v9x_u32 base, v9x_u32 temp)
{
    v9x_u32 scratch = v9x_sp9_read(V9X_SM_FILE_TEMP, gen->scratch_temp, 0ul);
    v9x_u32 reg;

    v9x_sp9_own(gen, V9X_SM_OP_MOV, v9x_sp9_write(temp, 0xful),
                v9x_sp9_read(V9X_SM_FILE_CONST, gen->numbers[0], 0ul), 0ul,
                0ul);
    for (reg = base; reg < V9X_SP9_INPUTS; ++reg) {
        v9x_u32 away = reg - base;

        if ((gen->inputs & (1ul << reg)) == 0ul) {
            continue;
        }
        v9x_sp9_own(gen, V9X_SM_OP_SUB,
                    v9x_sp9_write(gen->scratch_temp, 0x1ul),
                    v9x_sp9_count(gen),
                    v9x_sp9_read(V9X_SM_FILE_CONST, gen->numbers[away / 4ul],
                                 (away % 4ul) * 0x55ul), 0ul);
        v9x_sp9_own(gen, V9X_SM_OP_MUL,
                    v9x_sp9_write(gen->scratch_temp, 0x1ul), scratch, scratch,
                    0ul);
        v9x_sp9_own(gen, V9X_SM_OP_CMP, v9x_sp9_write(temp, 0xful),
                    scratch | V9X_SPS_NEGATE,
                    v9x_sp9_read(V9X_SM_FILE_INPUT, reg, V9X_SPS_XYZW),
                    v9x_sp9_read(V9X_SM_FILE_TEMP, temp, V9X_SPS_XYZW));
    }
}

/* The instruction with its indexed sources taken into temporaries first.
 * 0 for one outside a loop of the main program. */
static int v9x_sp9_unindex(V9X_SP9_GEN *gen, const V9X_SM_INST *inst,
                           V9X_SM_INST *plain)
{
    v9x_u32 s;

    *plain = *inst;
    for (s = 0ul; s < inst->sources; ++s) {
        if (inst->src[s].rel == 0u) {
            continue;
        }
        if (gen->depth == 0ul) {
            return 0;
        }
        v9x_sp9_take_input(gen, inst->src[s].index, gen->input_temp[s]);
        plain->src[s].file = (v9x_u8)V9X_SM_FILE_TEMP;
        plain->src[s].index = (v9x_u16)gen->input_temp[s];
        plain->src[s].rel = 0u;
    }
    return 1;
}

/* An instruction's destination token; oC0 goes to the fog's temporary. */
static v9x_u32 v9x_sp9_destination(const V9X_SP9_GEN *gen,
                                   const V9X_SM_REG *reg, v9x_u32 mask)
{
    v9x_u32 to = reg->file == V9X_SM_FILE_COLOROUT &&
                         gen->fog_temp != V9X_D3D_SVGA_PS_NONE
                     ? v9x_d3d_svga_ps_register(V9X_SM_FILE_TEMP,
                                                gen->fog_temp)
                     : v9x_d3d_svga_ps_register(reg->file, reg->index);

    return to | (mask << 16) | ((v9x_u32)reg->mod << 20);
}

/* mov of a constant into `mask` of a lookup's destination, under the
 * lookup's predicate. */
static void v9x_sp9_instead(V9X_SP9_GEN *gen, const V9X_SM_INST *inst,
                            v9x_u32 mask, v9x_u32 constant, v9x_u32 swizzle)
{
    int predicated = (inst->flags & V9X_SM_INST_PREDICATED) != 0u;

    v9x_sp9_put(gen, V9X_SM_OP_MOV | ((predicated ? 3ul : 2ul) << 24) |
                         (predicated ? V9X_SP9_PREDICATED : 0ul));
    v9x_sp9_put(gen, v9x_sp9_destination(gen, &inst->dst, mask));
    if (predicated) {
        v9x_sp9_source(gen, &inst->pred);
    }
    v9x_sp9_put(gen, v9x_d3d_svga_ps_register(V9X_SM_FILE_CONST, constant) |
                         (swizzle << 16));
}

/* One instruction as it came. */
static void v9x_sp9_same(V9X_SP9_GEN *gen, const V9X_SM_INST *inst)
{
    v9x_u32 start = gen->count;
    v9x_u32 at;

    v9x_sp9_put(gen, 0ul);
    if (inst->op == V9X_SM_OP_DCL) {
        v9x_sp9_put(gen, V9X_SPS_PARAM | inst->imm[0] |
                             (inst->imm[1] << 16) | (inst->imm[2] << 27));
    }
    if ((inst->flags & V9X_SM_INST_HAS_DST) != 0u) {
        v9x_sp9_put(gen, v9x_sp9_destination(gen, &inst->dst,
                                             inst->dst.mask));
    }
    if ((inst->flags & V9X_SM_INST_PREDICATED) != 0u) {
        v9x_sp9_source(gen, &inst->pred);
    }
    if (inst->op == V9X_SM_OP_DEF || inst->op == V9X_SM_OP_DEFI) {
        for (at = 0ul; at < 4ul; ++at) {
            v9x_sp9_put(gen, inst->imm[at]);
        }
    } else if (inst->op == V9X_SM_OP_DEFB) {
        v9x_sp9_put(gen, inst->imm[0]);
    }
    for (at = 0ul; at < inst->sources; ++at) {
        v9x_sp9_source(gen, &inst->src[at]);
    }
    if (!gen->overflow) {
        gen->words[start] =
            (v9x_u32)inst->op | ((v9x_u32)inst->control << 16) |
            ((gen->count - start - 1ul) << 24) |
            ((inst->flags & V9X_SM_INST_PREDICATED) != 0u
                 ? V9X_SP9_PREDICATED : 0ul);
    }
}

static void v9x_sp9_lookup(V9X_SP9_GEN *gen, const V9X_SM_INST *inst)
{
    v9x_u32 bit = 1ul << (inst->src[1].index & 15u);
    v9x_u32 alpha = 0ul;
    v9x_u32 channel;

    if ((gen->desc->unbound & bit) != 0ul) {
        v9x_sp9_instead(gen, inst, inst->dst.mask, gen->info->empty_constant,
                        inst->src[1].swizzle);
        return;
    }
    v9x_sp9_same(gen, inst);
    if ((gen->desc->opaque & bit) == 0ul) {
        return;
    }
    for (channel = 0ul; channel < 4ul; ++channel) {
        if (((inst->src[1].swizzle >> (2ul * channel)) & 3ul) == 3ul) {
            alpha |= 1ul << channel;
        }
    }
    alpha &= inst->dst.mask;
    if (alpha != 0ul) {
        v9x_sp9_instead(gen, inst, alpha, gen->info->empty_constant,
                        V9X_SP9_CHANNEL_W);
    }
}

/* The fog, where the main program ends. */
static void v9x_sp9_fog(V9X_SP9_GEN *gen)
{
    v9x_u32 temp = v9x_d3d_svga_ps_register(V9X_SM_FILE_TEMP, gen->fog_temp);

    v9x_sp9_put(gen, V9X_SM_OP_MOV | (2ul << 24));
    v9x_sp9_put(gen, temp | (0xful << 16) | V9X_SPS_SATURATE);
    v9x_sp9_put(gen, temp | (V9X_SPS_XYZW << 16));
    v9x_sp9_put(gen, V9X_SM_OP_LRP | (4ul << 24));
    v9x_sp9_put(gen, temp | (0x7ul << 16));
    v9x_sp9_put(gen, gen->fog_source);
    v9x_sp9_put(gen, temp | (V9X_SPS_XYZW << 16));
    v9x_sp9_put(gen, v9x_d3d_svga_ps_register(V9X_SM_FILE_CONST,
                                              gen->info->fog_constant) |
                         (V9X_SPS_XYZW << 16));
    v9x_sp9_put(gen, V9X_SM_OP_MOV | (2ul << 24));
    v9x_sp9_put(gen, v9x_d3d_svga_ps_register(V9X_SM_FILE_COLOROUT, 0ul) |
                         (0xful << 16));
    v9x_sp9_put(gen, temp | (V9X_SPS_XYZW << 16));
}

/* The lowest temporary the program does not name, taken; NONE when it names
 * them all. */
static v9x_u32 v9x_sp9_spare_temp(V9X_SP9_GEN *gen)
{
    v9x_u32 temp;

    for (temp = 0ul; temp < V9X_SP9_TEMPS; ++temp) {
        if ((gen->temps & (1ul << temp)) == 0ul) {
            gen->temps |= 1ul << temp;
            return temp;
        }
    }
    return V9X_D3D_SVGA_PS_NONE;
}

/* def of a register, the program's own from here on. */
static void v9x_sp9_define(V9X_SP9_GEN *gen, v9x_u32 reg, v9x_s32 x,
                           v9x_s32 y, v9x_s32 z, v9x_s32 w)
{
    gen->defined[reg / 32ul] |= 1ul << (reg % 32ul);
    v9x_sp9_put(gen, V9X_SM_OP_DEF | (5ul << 24));
    v9x_sp9_put(gen, v9x_d3d_svga_ps_register(V9X_SM_FILE_CONST, reg) |
                         (0xful << 16));
    v9x_sp9_put(gen, v9x_sp9_float(x));
    v9x_sp9_put(gen, v9x_sp9_float(y));
    v9x_sp9_put(gen, v9x_sp9_float(z));
    v9x_sp9_put(gen, v9x_sp9_float(w));
}

/* What v#[aL] needs: the temporaries, the numbers, and the start and step
 * of every integer a loop counts by, the program's own (defi) defined here
 * and the application's left to v9x_d3d_svga_ps9_constants. */
static int v9x_sp9_prepare_index(V9X_SP9_GEN *gen,
                                 const V9X_SM_PROGRAM *program)
{
    V9X_D3D_SVGA_PS_INFO *info = gen->info;
    v9x_u32 at;
    v9x_u32 counter;

    gen->count_temp = v9x_sp9_spare_temp(gen);
    gen->scratch_temp = v9x_sp9_spare_temp(gen);
    for (at = 0ul; at < V9X_SP9_INDEXED_SOURCES; ++at) {
        gen->input_temp[at] = v9x_sp9_spare_temp(gen);
    }
    if (gen->input_temp[V9X_SP9_INDEXED_SOURCES - 1ul] ==
        V9X_D3D_SVGA_PS_NONE) {
        return 0;
    }
    for (at = 0ul; at < V9X_SP9_NUMBERS; ++at) {
        v9x_s32 first = (v9x_s32)(at * 4ul);

        gen->numbers[at] = v9x_sp9_spare_constant(gen,
                                                  V9X_D3D_SVGA_PS_CONSTANTS);
        if (gen->numbers[at] == V9X_D3D_SVGA_PS_NONE) {
            return 0;
        }
        v9x_sp9_define(gen, gen->numbers[at], first, first + 1, first + 2,
                       first + 3);
    }
    for (counter = 0ul; counter < 16ul; ++counter) {
        v9x_u32 reg;

        if ((gen->counts & (1ul << counter)) == 0ul) {
            continue;
        }
        reg = v9x_sp9_spare_constant(gen, V9X_D3D_SVGA_PS_CONSTANTS);
        if (reg == V9X_D3D_SVGA_PS_NONE) {
            return 0;
        }
        gen->count_constant[counter] = reg;
        for (at = 0ul; at < program->count; ++at) {
            const V9X_SM_INST *inst = &program->inst[at];

            if (inst->op == V9X_SM_OP_DEFI && inst->dst.index == counter) {
                v9x_sp9_define(gen, reg, 0l, (v9x_s32)inst->imm[1],
                               (v9x_s32)inst->imm[2], 0l);
                break;
            }
        }
        if (at == program->count) {
            info->loop_int[info->loops] = counter;
            info->loop_constant[info->loops] = reg;
            ++info->loops;
        }
    }
    return 1;
}

/* The registers the draw's additions need, and the fog's input. */
static int v9x_sp9_prepare(V9X_SP9_GEN *gen, const V9X_SM_PROGRAM *program)
{
    const V9X_D3D_SVGA_PS_DESC *desc = gen->desc;
    v9x_u32 limit = program->major == 3ul ? V9X_D3D_SVGA_PS_CONSTANTS : 32ul;
    v9x_u32 temp;

    if (((desc->unbound | desc->opaque) & gen->samplers) != 0ul) {
        gen->info->empty_constant = v9x_sp9_spare_constant(gen, limit);
        if (gen->info->empty_constant == V9X_D3D_SVGA_PS_NONE) {
            return 0;
        }
    }
    if (gen->indexed && !v9x_sp9_prepare_index(gen, program)) {
        return 0;
    }
    /* Marked 2.0 with r12 or higher: the host is told 2.x, which has them. */
    if (program->major == 2ul &&
        (gen->temps >> V9X_SP9_TEMPS_2_0) != 0ul) {
        gen->words[0] = V9X_SPS_VERSION_2_X;
    }
    if (desc->fog == V9X_D3D_SVGA_PS_FOG_NONE) {
        return 1;
    }
    gen->info->fog_constant = v9x_sp9_spare_constant(gen, limit);
    temp = v9x_sp9_spare_temp(gen);
    if (gen->info->fog_constant == V9X_D3D_SVGA_PS_NONE ||
        temp == V9X_D3D_SVGA_PS_NONE) {
        return 0;
    }
    gen->fog_temp = temp;
    if (program->major == 2ul && temp >= V9X_SP9_TEMPS_2_0) {
        gen->words[0] = V9X_SPS_VERSION_2_X;
    }
    return v9x_sp9_fog_input(gen, program->major == 3ul);
}

v9x_u32 v9x_d3d_svga_ps9_build(v9x_u32 *words, v9x_u32 capacity,
                               const V9X_SM_PROGRAM *program,
                               const V9X_D3D_SVGA_PS_DESC *desc,
                               V9X_D3D_SVGA_PS_INFO *info)
{
    V9X_SP9_GEN gen;
    V9X_SM_INST plain;
    v9x_u32 at;
    int fogged;

    gen.indexed = 0;
    gen.counts = 0ul;
    gen.depth = 0ul;
    gen.words = words;
    gen.capacity = capacity;
    gen.count = 0ul;
    gen.desc = desc;
    gen.info = info;
    for (at = 0ul; at < V9X_SP9_CONST_WORDS; ++at) {
        gen.read[at] = 0ul;
        gen.defined[at] = 0ul;
    }
    gen.temps = 0ul;
    gen.inputs = 0ul;
    gen.samplers = 0ul;
    gen.fog_temp = V9X_D3D_SVGA_PS_NONE;
    gen.fog_source = 0ul;
    gen.overflow = 0;

    v9x_sp9_put(&gen, program->version);
    if (gen.overflow || !v9x_sp9_scan(&gen, program) ||
        !v9x_sp9_prepare(&gen, program)) {
        return 0ul;
    }
    fogged = gen.fog_temp == V9X_D3D_SVGA_PS_NONE;
    for (at = 0ul; at < program->count; ++at) {
        const V9X_SM_INST *inst = &program->inst[at];

        /* The main program ends at its ret, which only the outermost level
         * has, or at the first subroutine's label. */
        if (!fogged && (inst->op == V9X_SM_OP_RET ||
                        inst->op == V9X_SM_OP_LABEL)) {
            v9x_sp9_fog(&gen);
            fogged = 1;
        }
        if (gen.indexed) {
            if (inst->op == V9X_SM_OP_LOOP &&
                !v9x_sp9_open_loop(&gen, inst)) {
                return 0ul;
            }
            if (inst->op == V9X_SM_OP_ENDLOOP) {
                v9x_sp9_close_loop(&gen);
            }
            if (!v9x_sp9_unindex(&gen, inst, &plain)) {
                return 0ul;
            }
            inst = &plain;
        }
        if (v9x_sp9_is_lookup(inst->op)) {
            v9x_sp9_lookup(&gen, inst);
        } else {
            v9x_sp9_same(&gen, inst);
        }
    }
    if (!fogged) {
        v9x_sp9_fog(&gen);
    }
    v9x_sp9_put(&gen, V9X_SPS_END);

    for (at = 0ul; at < V9X_D3D_SVGA_PS_CONSTANTS; ++at) {
        if ((gen.read[at / 32ul] & ~gen.defined[at / 32ul] &
             (1ul << (at % 32ul))) != 0ul) {
            info->constants = at + 1ul;
        }
    }
    return gen.overflow ? 0ul : gen.count;
}
