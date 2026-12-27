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

#include "velocity9x/status.h"
#include "velocity9x/types.h"

#define V9X_VS11_CONSTANTS     96u
#define V9X_VS11_INPUTS        16u
#define V9X_VS11_TEMPS         12u
#define V9X_VS11_TEXCOORDS     8u
#define V9X_VS11_STREAMS       16u
/* Instruction slots: 128, with a macro (m4x4 and the like) one of them. */
#define V9X_VS11_INSTRUCTIONS  128u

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

/*
 * An operand. A source's swizzle is the token's, x's component in 1:0 up
 * to w's in 7:6 (the EU's ChanSel order); a destination's mask x in bit 0
 * up to w in bit 3. relative: c[a0.x + index].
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

typedef struct v9x_vs11_inst {
    v9x_u32 opcode;
    v9x_u32 sources;
    V9X_VS11_OPERAND dst;
    V9X_VS11_OPERAND src[3];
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
    v9x_u32 version;            /* 0x0100 or 0x0101; 0 a declaration alone */
    v9x_u32 count;
    V9X_VS11_INST inst[V9X_VS11_INSTRUCTIONS];
    v9x_u32 elements;
    V9X_VS11_ELEMENT element[V9X_VS11_INPUTS];
    v9x_u32 streams;            /* a bit a stream the declaration names */
    v9x_u32 stream_bytes[V9X_VS11_STREAMS];  /* bytes the declaration reads */
    /* The declaration's own constants (D3DVSD_CONST): a bit a register in
     * defined, the values in value. */
    v9x_u32 defined[(V9X_VS11_CONSTANTS + 31u) / 32u];
    float value[V9X_VS11_CONSTANTS][4];
    v9x_u32 inputs_read;        /* a bit a v register */
    v9x_u32 temps_used;         /* a bit an r register */
    /* Outputs written: bit 0 oPos, 1 oFog, 2 oPts, 3 oD0, 4 oD1, 5 + n
     * oTn. */
    v9x_u32 outputs;
    v9x_u32 const_limit;        /* one past the highest c read directly */
    v9x_u32 relative;           /* any c[a0.x + n] */
    v9x_s32 relative_low;       /* the least and greatest n of them */
    v9x_s32 relative_high;
    v9x_u32 instructions;       /* slots, a macro as its expansion */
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

/* Run the program on one vertex: c the 96 constants, v the 16 inputs. */
void v9x_vs11_run(const V9X_VS11_PROGRAM *program, const float (*c)[4],
                  const float (*v)[4], V9X_VS11_OUTPUT *out);

#endif
