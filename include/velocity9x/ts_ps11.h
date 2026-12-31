/*
 * DirectX 8 pixel shaders 1.0 and 1.1 for TeraScale (Radeon HD 2000 to HD
 * 7000, not GCN): step 2 of docs\plans\ati-terascale-ps11.md. A program
 * read by v9x_ps11_parse (velocity9x/ps11.h) becomes a list of ALU groups,
 * texture clauses and one export, with no instruction words in it: each
 * generation's encoder writes the list in its own (Evergreen and Northern
 * Islands: v9x_eg_shader_from_ts, eg_shader.h).
 *
 * Pure. Each program is run in a host model of the shader core against the
 * reference interpreter (tests\host\test_ts_ps11.c), and an HD 5450 has
 * run them (docs\plans\ati-terascale-ps11.md).
 *
 * What the list keeps to, so that one list suits every generation:
 *
 *   - A group reads only registers that an earlier group wrote.
 *   - All of a group's slots read the same register as source 0, and the
 *     same as source 1 and as source 2. With source n read in cycle n
 *     (bank swizzle VEC_012) no two registers then meet at a read port.
 *   - A group reads one constant at most, so two halves of one constant,
 *     which every generation can fetch.
 *   - Only the four vector slots are used, but for RECIP and the other
 *     scalar instructions, each alone in its group.
 *   - A clause is at most 128 slots, a group's literal one of them.
 *   - A program has one kill, the last instruction of its last clause, as
 *     AMD's manual asks.
 */
#ifndef VELOCITY9X_TS_PS11_H
#define VELOCITY9X_TS_PS11_H

#include "velocity9x/ps11.h"
#include "velocity9x/status.h"
#include "velocity9x/types.h"

/* A slot's instruction. */
#define V9X_TS_OP_ADD       0u
#define V9X_TS_OP_MUL       1u
#define V9X_TS_OP_MAX       2u
#define V9X_TS_OP_MIN       3u
#define V9X_TS_OP_MOV       4u
#define V9X_TS_OP_DOT4      5u  /* in all four slots */
#define V9X_TS_OP_CUBE      6u  /* in all four slots */
#define V9X_TS_OP_RECIP     7u  /* alone in its group */
#define V9X_TS_OP_KILLGT    8u  /* kill where source 0 > source 1 */
#define V9X_TS_OP_MULADD    9u  /* three sources from here on: always */
#define V9X_TS_OP_CNDGT     10u /* writes, no scale, no absolute value */
/* Pixel shader 2.0's (ts_ps20.h). The scalar ones run in the fifth slot
 * alone, so like RECIP each is alone in its group. */
#define V9X_TS_OP_CNDGE     11u /* three sources, as CNDGT */
#define V9X_TS_OP_FRACT     12u
#define V9X_TS_OP_RSQ       13u /* scalar */
#define V9X_TS_OP_RSQ_CLAMPED 14u /* scalar: of 0, FLT_MAX */
#define V9X_TS_OP_EXP       15u /* scalar: 2 to the source */
#define V9X_TS_OP_LOG_CLAMPED 16u /* scalar, base 2: of 0, -FLT_MAX */
#define V9X_TS_OP_SIN       17u /* scalar: of turns, -1 to 1 */
#define V9X_TS_OP_COS       18u /* scalar, likewise */
/* Pixel shader 3.0's: 1 or 0, and the four that also take the pixels for
 * which they do not hold out of what follows. Each of those is the last
 * group of its clause. */
#define V9X_TS_OP_CNDE      19u /* three sources, as CNDGT */
#define V9X_TS_OP_FLOOR     20u
#define V9X_TS_OP_SETE      21u
#define V9X_TS_OP_SETGT     22u
#define V9X_TS_OP_SETGE     23u
#define V9X_TS_OP_SETNE     24u
#define V9X_TS_OP_PRED_SETE 25u
#define V9X_TS_OP_PRED_SETGT 26u
#define V9X_TS_OP_PRED_SETGE 27u
#define V9X_TS_OP_PRED_SETNE 28u
/* A vertex shader's (ts_vs.h): on whole numbers, but for the float one of
 * the two conversions takes and the other gives. */
#define V9X_TS_OP_FLT_TO_INT 29u
#define V9X_TS_OP_INT_TO_FLT 30u /* scalar */
#define V9X_TS_OP_LSHR_INT  31u
#define V9X_TS_OP_AND_INT   32u
#define V9X_TS_OP_COUNT     33u

/* Where a source comes from. */
#define V9X_TS_SRC_GPR      0u
#define V9X_TS_SRC_CONST    1u  /* reg: the table's constant */
#define V9X_TS_SRC_ZERO     2u
#define V9X_TS_SRC_ONE      3u
#define V9X_TS_SRC_HALF     4u
#define V9X_TS_SRC_LITERAL  5u  /* the slot's literal, one a group */

/* The output scale, before the clamp. */
#define V9X_TS_SCALE_NONE   0u
#define V9X_TS_SCALE_MUL2   1u
#define V9X_TS_SCALE_MUL4   2u
#define V9X_TS_SCALE_DIV2   3u

struct v9x_ts_src {
    v9x_u16 reg;            /* a constant's place in a 3.0 table is past 255 */
    v9x_u8 kind;
    v9x_u8 chan;
    v9x_u8 neg;
    v9x_u8 abs;             /* taken before neg */
};

struct v9x_ts_slot {
    v9x_u8 op;
    v9x_u8 dst;
    v9x_u8 chan;
    v9x_u8 write;
    v9x_u8 scale;
    v9x_u8 clamp;
    v9x_u8 last;            /* ends its group */
    struct v9x_ts_src src[3];
    v9x_u32 literal;        /* float bits */
};

/* A lookup's coordinate selects: a channel of its source register, or 0. */
#define V9X_TS_SEL_ZERO     4u

struct v9x_ts_fetch {
    v9x_u8 unit;            /* resource and sampler: the texture stage */
    v9x_u8 src;
    v9x_u8 dst;
    v9x_u8 normalised;      /* bit c: coordinate c runs 0 to 1 */
    v9x_u8 sel[4];          /* a vertex fetch's index: sel[0] */
    v9x_u8 op;              /* V9X_TS_FETCH_* */
    v9x_u8 type;            /* a vertex fetch's D3DDECLTYPE */
    v9x_u16 offset;         /* and its bytes into the vertex */
};

/* What a fetch does: a lookup, its last coordinate added to the level, or
 * the level itself, or with the steps of the coordinates the two SETs
 * before it in its clause gave; or the steps across and down of its source
 * between the pixels of a quad. */
#define V9X_TS_FETCH_SAMPLE    0u
#define V9X_TS_FETCH_SAMPLE_LB 1u
#define V9X_TS_FETCH_SAMPLE_L  2u
#define V9X_TS_FETCH_SAMPLE_G  3u
#define V9X_TS_FETCH_GET_H     4u
#define V9X_TS_FETCH_GET_V     5u
#define V9X_TS_FETCH_SET_H     6u
#define V9X_TS_FETCH_SET_V     7u

/* In a VERTEX clause: element type at offset of the vertex src's channel
 * sel[0] numbers, from buffer unit. */
#define V9X_TS_FETCH_VERTEX    8u

#define V9X_TS_CLAUSE_ALU     0u
#define V9X_TS_CLAUSE_TEXTURE 1u
/* Flow control, a clause of nothing each. target is the clause a jump goes
 * to: for LOOP_START the one after its LOOP_END, for LOOP_END the one after
 * its LOOP_START, for BREAK the LOOP_END, for JUMP and ELSE the ELSE or POP
 * of their branch. pops is POP's. */
#define V9X_TS_CLAUSE_LOOP_START 2u
#define V9X_TS_CLAUSE_LOOP_END   3u
#define V9X_TS_CLAUSE_BREAK      4u
#define V9X_TS_CLAUSE_JUMP       5u
#define V9X_TS_CLAUSE_PUSH       6u
#define V9X_TS_CLAUSE_ELSE       7u
#define V9X_TS_CLAUSE_POP        8u
#define V9X_TS_CLAUSE_VERTEX     9u     /* as TEXTURE, of vertex fetches */
#define V9X_TS_NO_TARGET         0xffffu

struct v9x_ts_clause {
    v9x_u8 type;
    v9x_u8 constants;       /* an ALU clause that reads the table: the */
                            /* lines of 16 constants it locks          */
    v9x_u8 line;            /* the first of them; an operand's reg is  */
                            /* counted from it                         */
    v9x_u16 first;          /* into slot[] or fetch[] */
    v9x_u16 count;
    v9x_u16 length;         /* in slots, literals included */
    v9x_u16 target;         /* flow control's */
    v9x_u8 pops;
};

/* A ps_2_0 program's most: 64 instructions of 12 slots (a mad of three
 * constants), 32 lookups of 4, and the clears and the fog. A ps_3_0 one of
 * 512 instructions can need more than this and is then refused. */
#define V9X_TS_SLOTS_MAX    4096u
#define V9X_TS_FETCHES_MAX  512u
#define V9X_TS_CLAUSES_MAX  1024u
#define V9X_TS_INPUTS_MAX   11u
#define V9X_TS_PS11_INPUTS  6u     /* of them, a 1.1 program's */
#define V9X_TS_CLAUSE_SLOTS 128u

#define V9X_TS_NO_DEPTH     0xffffffffu
#define V9X_TS_NO_REGISTER  0xffffffffu

/* What a 1.1 program's input is: the parameter the vertex shader
 * exports. */
#define V9X_TS_PARAM_DIFFUSE  0u
#define V9X_TS_PARAM_SPECULAR 1u
#define V9X_TS_PARAM_COORDS   2u    /* + the coordinate set */

/*
 * A translated program. About 170 KB, so the caller keeps one and does not
 * put it on a stack. Input n is in register n before the first clause: on
 * R6xx and R7xx the SPI loads it there, on Evergreen the encoder's first
 * clause does.
 */
struct v9x_ts_program {
    v9x_u32 input_count;            /* 1 at least */
    v9x_u8 input[V9X_TS_INPUTS_MAX]; /* V9X_TS_PARAM_* */
    v9x_u32 gprs;                   /* registers used */
    v9x_u32 colour;                 /* the register exported to target 0 */
    v9x_u32 depth;                  /* the register whose x is the */
                                    /* pixel's depth, or NO_DEPTH  */
    v9x_u32 kills;                  /* DB_SHADER_CONTROL KILL_ENABLE */
    /* ts_ps20.c's programs only: the table's first rows, of which the last
     * is read; none past them is, but the fog colour's of a pixel shader and
     * a vertex shader's figures (ts_ps20.h, ts_vs.h). */
    v9x_u32 constant_rows;
    /* 3.0: the registers the pixel's position and its triangle's facing
     * are loaded in, or NO_REGISTER; and the stack its flow needs. */
    v9x_u32 position;
    v9x_u32 face;
    v9x_u32 stack;
    /* Nonzero for a vertex shader, whose register 0 has the vertex's number
     * in x and which has no inputs or colour: the register its position is
     * exported from, and for each parameter its register and what of it goes
     * in each channel, three bits each: 0 to 3 its own, 4 zero, 5 one. */
    v9x_u32 vertex;
    v9x_u32 pos;
    v9x_u32 param[V9X_TS_INPUTS_MAX];
    v9x_u32 param_sel[V9X_TS_INPUTS_MAX];
    v9x_u32 slot_count;
    v9x_u32 fetch_count;
    v9x_u32 clause_count;
    struct v9x_ts_slot slot[V9X_TS_SLOTS_MAX];
    struct v9x_ts_fetch fetch[V9X_TS_FETCHES_MAX];
    struct v9x_ts_clause clause[V9X_TS_CLAUSES_MAX];
};

/*
 * The constant table, four floats a constant, in one locked line of 16:
 * the shader's c0 to c7 (its def, else the application's, clamped to
 * [-1, 1]), each stage's bump matrix m00 m01 m10 m11, the luminance scale
 * and offset of two stages a constant, and the fog colour, which the
 * caller writes.
 */
#define V9X_TS_PS11_CONST        0u
#define V9X_TS_PS11_BUMP         8u
#define V9X_TS_PS11_LUMINANCE    12u
#define V9X_TS_PS11_FOG          14u
#define V9X_TS_PS11_CONSTANTS    16u
#define V9X_TS_PS11_TABLE_DWORDS (V9X_TS_PS11_CONSTANTS * 4u)

struct v9x_ts_ps11_desc {
    v9x_u32 cube;           /* bit N: stage N is a cube map           */
    v9x_u32 projected;      /* bit N: stage N's u and v over w        */
    v9x_u32 unbound;        /* bit N: stage N has no texture: its     */
                            /* lookups read (0, 0, 0, 1), unsampled   */
    v9x_u32 fog;            /* fog after the shader: r0 clamped to    */
                            /* [0, 1], then (r0 - fog) f + fog, f the */
                            /* specular alpha (vi_ps11.h's rule)      */
};
/* The alpha test is not here: these chips have it in fixed function
 * (SX_ALPHA_TEST_CONTROL). */

/* The table's dwords for program and env, as float bits; the fog colour is
 * left as it is. */
void v9x_ts_ps11_constants(const V9X_PS11_PROGRAM *program,
                           const V9X_PS11_ENV *env,
                           v9x_u32 table[V9X_TS_PS11_TABLE_DWORDS]);

/*
 * program into out. V9X_STATUS_UNSUPPORTED for texbem on a cube stage,
 * which the interpreter gives no meaning; V9X_STATUS_INSUFFICIENT_MEMORY
 * if out is too small. Either way out is not to be used.
 */
v9x_status v9x_ts_ps11_build(const V9X_PS11_PROGRAM *program,
                             const struct v9x_ts_ps11_desc *desc,
                             struct v9x_ts_program *out);

#endif
