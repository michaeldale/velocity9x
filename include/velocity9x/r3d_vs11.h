/*
 * Direct3D 8 vertex shaders, version 1.0 and 1.1: the declaration and the
 * function as the runtime hands them to a DDI 8 driver (CREATEVERTEXSHADER,
 * docs\specifications\ddi8-on-win9x.md), parsed into one program, and a
 * reference interpreter for it.
 *
 * The interpreter is what the GPU kernels are held to in the host tests
 * (src\chipsets\intel\hsw_vs11.c) and what the CPU path runs where a draw
 * cannot go to the GPU. Its rules are Direct3D 8's, as the SDK states them:
 *   - a scalar instruction (rcp, rsq, exp, log, expp, logp) reads its
 *     source's fourth swizzled component: the w of an unswizzled source,
 *     the replicated one of src.x;
 *   - rsq and log take the absolute value; rcp 1/0 is +inf;
 *   - mov to a0.x floors;
 *   - c[a0.x + n] outside c0-c95 reads (0, 0, 0, 0);
 *   - lit's power is clamped to +-128.
 * expp and logp are computed in full precision: the partial precision the
 * SDK allows them is an allowance, not a requirement.
 *
 * Every field is 32 bits or a byte array, so the structure is the same in
 * the HAL and the host tests.
 */
#ifndef VELOCITY9X_R3D_VS11_H
#define VELOCITY9X_R3D_VS11_H

#include "velocity9x/shader9.h"
#include "velocity9x/status.h"
#include "velocity9x/types.h"

#define V9X_VS11_CONSTANTS     96u
/* What a program may read at the most: vs_2_0's c0-c255. A run's array
 * of constants has program->constants of them, 96 or 256. */
#define V9X_VS_CONSTANTS_MAX   256u

/* `count` constants of four values from c`first` on, as the words they come
 * in; those past the last constant are left out. A program sets them by the
 * hundred for each draw: one value at a time took 4 s of AquaMark 3's 443
 * on the t630. */
void v9x_vs11_set_constants(float constants[V9X_VS_CONSTANTS_MAX][4],
                            v9x_u32 first, v9x_u32 count,
                            const v9x_u32 *values);
#define V9X_VS11_INPUTS        16u
#define V9X_VS11_TEMPS         12u
/* vs_3_0 (2026-12-22): r0-r31, and after them the registers its flow
 * control is written out with (r3d_vs20.c): the masks of the open
 * dynamic blocks, p0, scratch, and outputs packed several to an o#.
 * Every program's temporaries index this many. */
#define V9X_VS30_TEMPS         32u
#define V9X_VS_TEMPS_MAX       48u
#define V9X_VS11_TEXCOORDS     8u
#define V9X_VS11_STREAMS       16u
/* Instructions of a program, a macro (m4x4 and the like) one of them:
 * 1.1 has 128 slots; 2.0 has 256, and more here where a loop or a
 * subroutine is written out for each time it runs (v9x_vs20_parse9). */
#define V9X_VS11_INSTRUCTIONS  1024u

/* Register files, as the token's type field (D3DSPR_*). */
#define V9X_VS11_FILE_TEMP    0u
#define V9X_VS11_FILE_INPUT   1u
#define V9X_VS11_FILE_CONST   2u
#define V9X_VS11_FILE_ADDR    3u
#define V9X_VS11_FILE_RASTOUT 4u  /* 0 oPos, 1 oFog, 2 oPts */
#define V9X_VS11_FILE_ATTROUT 5u  /* oD0, oD1 */
#define V9X_VS11_FILE_TEXOUT  6u  /* oT0-oT7 */

#define V9X_VS11_OUT_POS 0u
#define V9X_VS11_OUT_FOG 1u
#define V9X_VS11_OUT_PTS 2u

/* Opcodes (D3DSIO_*). */
#define V9X_VS11_NOP   0u
#define V9X_VS11_MOV   1u
#define V9X_VS11_ADD   2u
#define V9X_VS11_SUB   3u
#define V9X_VS11_MAD   4u
#define V9X_VS11_MUL   5u
#define V9X_VS11_RCP   6u
#define V9X_VS11_RSQ   7u
#define V9X_VS11_DP3   8u
#define V9X_VS11_DP4   9u
#define V9X_VS11_MIN   10u
#define V9X_VS11_MAX   11u
#define V9X_VS11_SLT   12u
#define V9X_VS11_SGE   13u
#define V9X_VS11_EXP   14u
#define V9X_VS11_LOG   15u
#define V9X_VS11_LIT   16u
#define V9X_VS11_DST   17u
#define V9X_VS11_FRC   19u
#define V9X_VS11_M4X4  20u
#define V9X_VS11_M4X3  21u
#define V9X_VS11_M3X4  22u
#define V9X_VS11_M3X3  23u
#define V9X_VS11_M3X2  24u
/* From 2.0 (v9x_vs20_parse9): mova rounds to nearest where mov to a0
 * floors; sincos writes the cosine to x and the sine to y; nrm divides
 * all four components by the length of the first three. */
#define V9X_VS11_LRP    18u
#define V9X_VS11_POW    32u
#define V9X_VS11_CRS    33u
#define V9X_VS11_SGN    34u
#define V9X_VS11_ABS    35u
#define V9X_VS11_NRM    36u
#define V9X_VS11_SINCOS 37u
#define V9X_VS11_MOVA   46u
#define V9X_VS11_EXPP  78u
#define V9X_VS11_LOGP  79u

/* Declaration data types (D3DVSDT_*). */
#define V9X_VS11_FLOAT1   0u
#define V9X_VS11_FLOAT2   1u
#define V9X_VS11_FLOAT3   2u
#define V9X_VS11_FLOAT4   3u
#define V9X_VS11_D3DCOLOR 4u
#define V9X_VS11_UBYTE4   5u
#define V9X_VS11_SHORT2   6u
#define V9X_VS11_SHORT4   7u
/* Direct3D 9's (D3DDECLTYPE; 2026-12-22, the vs_3_0 claim's DeclTypes):
 * normalised bytes and shorts, and halves. UDEC3 and DEC3N are not
 * taken. */
#define V9X_VS11_UBYTE4N   8u
#define V9X_VS11_SHORT2N   9u
#define V9X_VS11_SHORT4N   10u
#define V9X_VS11_USHORT2N  11u
#define V9X_VS11_USHORT4N  12u
#define V9X_VS11_FLOAT16_2 15u
#define V9X_VS11_FLOAT16_4 16u

/*
 * An operand. A source's swizzle is the token's, x's component in 1:0 up
 * to w's in 7:6 (the EU's ChanSel order); a destination's mask x in bit 0
 * up to w in bit 3. relative: 0, or 1 + k for c[a0.k + index] (1.x has
 * a0.x alone).
 */
typedef struct v9x_vs11_operand {
    v9x_u8 file;
    v9x_u8 index;
    v9x_u8 swizzle;     /* source */
    v9x_u8 mask;        /* destination */
    v9x_u8 negate;
    v9x_u8 relative;
    v9x_u8 reserved[2];
} V9X_VS11_OPERAND;

/*
 * pred (vs_3_0, 2026-12-22): pred[0] 0, or 1 + the temporary whose
 * components gate the write - destination component c is written only
 * where that register's component pred[1] selects for c (the swizzle, as
 * a source's) is not 0, or is 0 with pred[2] set; pred[3] saturates the
 * result into 0-1 first.
 */
typedef struct v9x_vs11_inst {
    v9x_u32 opcode;
    v9x_u32 sources;
    V9X_VS11_OPERAND dst;
    V9X_VS11_OPERAND src[3];
    v9x_u8 pred[4];
} V9X_VS11_INST;

/* A declared input: vertex register reg from stream at byte offset, of
 * the declaration's type. */
typedef struct v9x_vs11_element {
    v9x_u32 stream;
    v9x_u32 offset;
    v9x_u32 type;
    v9x_u32 reg;
} V9X_VS11_ELEMENT;

typedef struct v9x_vs11_program {
    v9x_u32 version;            /* 0x0100, 0x0101, 0x0200, 0x0300; 0 a
                                 * declaration alone */
    v9x_u32 constants;          /* that it may read: 96 or 256 */
    v9x_u32 count;
    V9X_VS11_INST inst[V9X_VS11_INSTRUCTIONS];
    v9x_u32 elements;
    V9X_VS11_ELEMENT element[V9X_VS11_INPUTS];
    v9x_u32 streams;            /* a bit a stream the declaration names */
    v9x_u32 stream_bytes[V9X_VS11_STREAMS];  /* bytes the declaration reads */
    /* The declaration's own constants (D3DVSD_CONST): a bit a register in
     * defined, the values in value. */
    v9x_u32 defined[(V9X_VS_CONSTANTS_MAX + 31u) / 32u];
    float value[V9X_VS_CONSTANTS_MAX][4];
    v9x_u32 inputs_read;        /* a bit a v register */
    v9x_u32 temps_used;         /* a bit an r register */
    v9x_u32 temps_used_hi;      /* the same for r32-r47 (vs_3_0) */
    /* Outputs written: bit 0 oPos, 1 oFog, 2 oPts, 3 oD0, 4 oD1, 5 + n
     * oTn. */
    v9x_u32 outputs;
    v9x_u32 const_limit;        /* one past the highest c read directly */
    v9x_u32 relative;           /* any c[a0.x + n] */
    v9x_s32 relative_low;       /* the least and greatest n of them */
    v9x_s32 relative_high;
    v9x_u32 instructions;       /* slots, a macro as its expansion */
    /* The b# and i# of the application's that decided its flow: it is
     * the program for those values alone (v9x_vs20_parse9). */
    v9x_u32 bools_used;
    v9x_u32 ints_used;
} V9X_VS11_PROGRAM;

#define V9X_VS11_WRITES_POS  0x1ul
#define V9X_VS11_WRITES_FOG  0x2ul
#define V9X_VS11_WRITES_PTS  0x4ul
#define V9X_VS11_WRITES_D0   0x8ul
#define V9X_VS11_WRITES_D1   0x10ul
#define V9X_VS11_WRITES_T(n) (0x20ul << (n))

/*
 * Parse a declaration (decl_dwords DWORDs, END included or not) and a
 * function (code_dwords, 0 for a declaration alone). UNSUPPORTED for what
 * a 1.1 shader may not do or this tree does not take (tessellation, a
 * version past 1.1, an unknown opcode or register); INVALID_ARGUMENT for a
 * malformed stream.
 */
v9x_status v9x_vs11_parse(const v9x_u32 *decl, v9x_u32 decl_dwords,
                          const v9x_u32 *code, v9x_u32 code_dwords,
                          V9X_VS11_PROGRAM *program);

/*
 * The same program from Direct3D 9's two halves (2026-12-21): a vertex
 * declaration's elements (D3DVERTEXELEMENT9, 8 bytes each: stream, offset,
 * type, method, usage, usage index; D3DDECL_END included or not) and a
 * vs_1_1 function, whose dcl instructions name each v register's usage and
 * whose def instructions carry its constants. Elements the function does
 * not declare are left out. scratch takes the function without its dcl
 * and def (code_dwords at most) while it is parsed. UNSUPPORTED also for
 * an input the declaration does not have, a method other than DEFAULT and
 * a type Direct3D 8 lacks; version 2.0 and up are not taken here.
 */
v9x_status v9x_vs11_parse9(const v9x_u8 *elements, v9x_u32 element_count,
                           const v9x_u32 *code, v9x_u32 code_dwords,
                           v9x_u32 *scratch, v9x_u32 scratch_dwords,
                           V9X_VS11_PROGRAM *program);

/* The elements for the inputs a function declares: declared[n] 1 + (usage
 * | index << 8) of v n's dcl, 0 for none. UNSUPPORTED for an input read
 * that is not declared or not in the declaration. */
v9x_status v9x_vs11_bind9(const v9x_u8 *elements, v9x_u32 element_count,
                          const v9x_u32 declared[V9X_VS11_INPUTS],
                          V9X_VS11_PROGRAM *program);

/* A context's integer and boolean constants, i0-i15 and b0-b15. */
typedef struct v9x_vs20_flow {
    v9x_s32 i[16][4];
    v9x_u32 b[16];
} V9X_VS20_FLOW;

/*
 * The same from a vs_2_0 function (r3d_vs20.c, 2026-12-21): its static
 * flow control resolved with flow's values - and the function's own defi
 * and defb - so the program is straight-line and holds for those values.
 * work takes the parsed tokens (work_room instructions; 2.0 has at most
 * 256 slots, and its dcl, def and label beside them). UNSUPPORTED also
 * where what is written out passes V9X_VS11_INSTRUCTIONS.
 */
v9x_status v9x_vs20_parse9(const v9x_u8 *elements, v9x_u32 element_count,
                           const v9x_u32 *code, v9x_u32 code_dwords,
                           const V9X_VS20_FLOW *flow, V9X_SM_INST *work,
                           v9x_u32 work_room, V9X_VS11_PROGRAM *program);

/* A declaration type's bytes; 0 for an unknown type. */
v9x_u32 v9x_vs11_type_bytes(v9x_u32 type);

/* One input from its bytes as the vertex fetch reads it: (0, 0, 0, 1) for
 * the components the type lacks; D3DCOLOR's bytes B G R A to x y z w. */
void v9x_vs11_fetch(v9x_u32 type, const v9x_u8 *bytes, float out[4]);

/* What a run writes. An output the program does not write is oPos's and
 * oTn's (0, 0, 0, 0), or the V9X_VS11_DEFAULT_* below. */
typedef struct v9x_vs11_output {
    float position[4];
    float color[2][4];
    float texture[V9X_VS11_TEXCOORDS][4];
    float fog;
    float point_size;
} V9X_VS11_OUTPUT;

/* The values an output holds until the program writes it. */
#define V9X_VS11_DEFAULT_COLOR0 1.0f   /* oD0 (1, 1, 1, 1) */
#define V9X_VS11_DEFAULT_COLOR1 0.0f   /* oD1 (0, 0, 0, 0) */
#define V9X_VS11_DEFAULT_FOG    1.0f   /* oFog: no fog */

/* Run the program on one vertex: c the program->constants constants, v the
 * 16 inputs. */
void v9x_vs11_run(const V9X_VS11_PROGRAM *program, const float (*c)[4],
                  const float (*v)[4], V9X_VS11_OUTPUT *out);

#endif
