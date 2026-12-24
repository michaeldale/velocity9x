/*
 * Direct3D shader tokens, vertex and pixel, versions 1.0 to 3.0, read into
 * one instruction list (step 2 of docs\plans\directx9c-shader-model-3.md).
 *
 * The token format is docs\specifications\ddi9-on-win9x.md section 6, from
 * the headers (MinGW d3d9types.h, the Windows SDK's shared\d3d9types.h and
 * um\d3dhal.h); which opcodes each version has and how many parameters
 * they take is Wine's dlls/wined3d/shader_sm1.c, tabled in that section.
 * Opcodes and register files keep the tokens' own numbers (D3DSIO_*,
 * D3DSPR_*), so a reader can check this list against the headers directly.
 *
 * The parser checks what it can without knowing a device: the version,
 * every instruction's shape and length, register numbers against the
 * version's limits (um\d3dhal.h 2341-2494), and that flow control nests.
 * What a device claims (D3DCAPS9's shader caps) is checked later, by the
 * validator against the claimed caps (plan step 2). The runtime validates
 * too, before the driver sees a shader; this does not rely on it, so a
 * malformed stream is refused rather than read past.
 *
 * Pure: src\display32\d3d\d3d_shader9.c, host-tested in
 * tests\host\test_d3d_shader9.c. It includes no Windows or DDK header, as
 * the portable core must not (docs\specifications\
 * win9x-driver-boundaries.md).
 */
#ifndef VELOCITY9X_SHADER9_H
#define VELOCITY9X_SHADER9_H

#include "velocity9x/types.h"

/* D3DSHADER_INSTRUCTION_OPCODE_TYPE, MinGW d3d9types.h 372-459. */
#define V9X_SM_OP_NOP          0u
#define V9X_SM_OP_MOV          1u
#define V9X_SM_OP_ADD          2u
#define V9X_SM_OP_SUB          3u
#define V9X_SM_OP_MAD          4u
#define V9X_SM_OP_MUL          5u
#define V9X_SM_OP_RCP          6u
#define V9X_SM_OP_RSQ          7u
#define V9X_SM_OP_DP3          8u
#define V9X_SM_OP_DP4          9u
#define V9X_SM_OP_MIN          10u
#define V9X_SM_OP_MAX          11u
#define V9X_SM_OP_SLT          12u
#define V9X_SM_OP_SGE          13u
#define V9X_SM_OP_EXP          14u
#define V9X_SM_OP_LOG          15u
#define V9X_SM_OP_LIT          16u
#define V9X_SM_OP_DST          17u
#define V9X_SM_OP_LRP          18u
#define V9X_SM_OP_FRC          19u
#define V9X_SM_OP_M4X4         20u
#define V9X_SM_OP_M4X3         21u
#define V9X_SM_OP_M3X4         22u
#define V9X_SM_OP_M3X3         23u
#define V9X_SM_OP_M3X2         24u
#define V9X_SM_OP_CALL         25u
#define V9X_SM_OP_CALLNZ       26u
#define V9X_SM_OP_LOOP         27u
#define V9X_SM_OP_RET          28u
#define V9X_SM_OP_ENDLOOP      29u
#define V9X_SM_OP_LABEL        30u
#define V9X_SM_OP_DCL          31u
#define V9X_SM_OP_POW          32u
#define V9X_SM_OP_CRS          33u
#define V9X_SM_OP_SGN          34u
#define V9X_SM_OP_ABS          35u
#define V9X_SM_OP_NRM          36u
#define V9X_SM_OP_SINCOS       37u
#define V9X_SM_OP_REP          38u
#define V9X_SM_OP_ENDREP       39u
#define V9X_SM_OP_IF           40u
#define V9X_SM_OP_IFC          41u
#define V9X_SM_OP_ELSE         42u
#define V9X_SM_OP_ENDIF        43u
#define V9X_SM_OP_BREAK        44u
#define V9X_SM_OP_BREAKC       45u
#define V9X_SM_OP_MOVA         46u
#define V9X_SM_OP_DEFB         47u
#define V9X_SM_OP_DEFI         48u
#define V9X_SM_OP_TEXCOORD     64u
#define V9X_SM_OP_TEXKILL      65u
#define V9X_SM_OP_TEX          66u     /* texld, texldp, texldb from 2.0 */
#define V9X_SM_OP_TEXBEM       67u
#define V9X_SM_OP_TEXBEML      68u
#define V9X_SM_OP_TEXREG2AR    69u
#define V9X_SM_OP_TEXREG2GB    70u
#define V9X_SM_OP_TEXM3X2PAD   71u
#define V9X_SM_OP_TEXM3X2TEX   72u
#define V9X_SM_OP_TEXM3X3PAD   73u
#define V9X_SM_OP_TEXM3X3TEX   74u
#define V9X_SM_OP_TEXM3X3DIFF  75u
#define V9X_SM_OP_TEXM3X3SPEC  76u
#define V9X_SM_OP_TEXM3X3VSPEC 77u
#define V9X_SM_OP_EXPP         78u
#define V9X_SM_OP_LOGP         79u
#define V9X_SM_OP_CND          80u
#define V9X_SM_OP_DEF          81u
#define V9X_SM_OP_TEXREG2RGB   82u
#define V9X_SM_OP_TEXDP3TEX    83u
#define V9X_SM_OP_TEXM3X2DEPTH 84u
#define V9X_SM_OP_TEXDP3       85u
#define V9X_SM_OP_TEXM3X3      86u
#define V9X_SM_OP_TEXDEPTH     87u
#define V9X_SM_OP_CMP          88u
#define V9X_SM_OP_BEM          89u
#define V9X_SM_OP_DP2ADD       90u
#define V9X_SM_OP_DSX          91u
#define V9X_SM_OP_DSY          92u
#define V9X_SM_OP_TEXLDD       93u
#define V9X_SM_OP_SETP         94u
#define V9X_SM_OP_TEXLDL       95u
#define V9X_SM_OP_BREAKP       96u
#define V9X_SM_OP_PHASE        0xfffdu
#define V9X_SM_OP_COMMENT      0xfffeu
#define V9X_SM_OP_END          0xffffu

/* D3DSHADER_PARAM_REGISTER_TYPE, MinGW d3d9types.h 533-554. CONST2-4
 * (11-13) are read as CONST with the index past 2047, 4095, 6143, as the
 * SDK's D3DSI_GETREGTYPE_RESOLVING_CONSTANTS does (um\d3dhal.h 1686). */
#define V9X_SM_FILE_TEMP       0u
#define V9X_SM_FILE_INPUT      1u
#define V9X_SM_FILE_CONST      2u
#define V9X_SM_FILE_ADDR       3u      /* vs a0 */
#define V9X_SM_FILE_TEXTURE    3u      /* ps t#, 1.x-2.x */
#define V9X_SM_FILE_RASTOUT    4u
#define V9X_SM_FILE_ATTROUT    5u
#define V9X_SM_FILE_OUTPUT     6u      /* vs oT# before 3.0, o# at 3.0 */
#define V9X_SM_FILE_CONSTINT   7u
#define V9X_SM_FILE_COLOROUT   8u
#define V9X_SM_FILE_DEPTHOUT   9u
#define V9X_SM_FILE_SAMPLER    10u
#define V9X_SM_FILE_CONSTBOOL  14u
#define V9X_SM_FILE_LOOP       15u     /* aL */
#define V9X_SM_FILE_TEMPFLOAT16 16u
#define V9X_SM_FILE_MISCTYPE   17u     /* vPos 0, vFace 1 */
#define V9X_SM_FILE_LABEL      18u
#define V9X_SM_FILE_PREDICATE  19u
#define V9X_SM_FILES           20u

/* Destination modifier bits (d3d9types.h 509-517) and the opcode-specific
 * control field (484, WK shared\d3d9types.h 950-951): the comparison of
 * ifc, breakc and setp (1 GT ... 6 LE), or texld's PROJECT / BIAS
 * (472-473) shifted down. */
#define V9X_SM_DST_SAT         0x1u
#define V9X_SM_DST_PP          0x2u
#define V9X_SM_DST_CENTROID    0x4u
#define V9X_SM_CMP_GT          1u
#define V9X_SM_CMP_EQ          2u
#define V9X_SM_CMP_GE          3u
#define V9X_SM_CMP_LT          4u
#define V9X_SM_CMP_NE          5u
#define V9X_SM_CMP_LE          6u
#define V9X_SM_TEX_PROJECT     0x1u
#define V9X_SM_TEX_BIAS        0x2u

/* Source modifiers, the token's values (d3d9types.h 627-641). */
#define V9X_SM_SRC_NONE        0u
#define V9X_SM_SRC_NEG         1u
#define V9X_SM_SRC_BIAS        2u
#define V9X_SM_SRC_BIASNEG     3u
#define V9X_SM_SRC_SIGN        4u
#define V9X_SM_SRC_SIGNNEG     5u
#define V9X_SM_SRC_COMP        6u
#define V9X_SM_SRC_X2          7u
#define V9X_SM_SRC_X2NEG       8u
#define V9X_SM_SRC_DZ          9u
#define V9X_SM_SRC_DW          10u
#define V9X_SM_SRC_ABS         11u
#define V9X_SM_SRC_ABSNEG      12u
#define V9X_SM_SRC_NOT         13u

/* Instruction flags. */
#define V9X_SM_INST_COISSUE    0x1u    /* ps 1.x */
#define V9X_SM_INST_PREDICATED 0x2u    /* pred holds the predicate source */
#define V9X_SM_INST_HAS_DST    0x4u

/*
 * One register operand. For a source: swizzle two bits a channel, x in
 * 1:0, and mod a V9X_SM_SRC_*. For a destination: mask bit c for channel
 * c, mod the V9X_SM_DST_* bits and shift the 1.x result shift as the
 * token's signed four bits (1 _x2, 2 _x4, 3 _x8, 15 _d2, 14 _d4, 13 _d8;
 * ddi8-on-win9x.md section 6). rel says the index is relative: to rel_file
 * (a0 or aL) component rel_component, from 1.x vertex shaders' implicit
 * a0.x or 2.0's extra token.
 */
typedef struct v9x_sm_reg {
    v9x_u8 file;            /* V9X_SM_FILE_* */
    v9x_u8 swizzle;         /* source */
    v9x_u8 mask;            /* destination */
    v9x_u8 mod;
    v9x_u8 shift;
    v9x_u8 rel;
    v9x_u8 rel_file;
    v9x_u8 rel_component;
    v9x_u16 index;
    v9x_u16 pad;
} V9X_SM_REG;

/*
 * One instruction. dcl: imm[0] the usage (3:0), imm[1] its index (19:16),
 * imm[2] a sampler's texture type (30:27: 2 2D, 3 cube, 4 volume), dst the
 * register declared. def, defi: imm[0-3] the four values as bits; defb:
 * imm[0].
 */
typedef struct v9x_sm_inst {
    v9x_u16 op;             /* V9X_SM_OP_* */
    v9x_u8 control;         /* comparison or texld flags */
    v9x_u8 flags;           /* V9X_SM_INST_* */
    v9x_u8 sources;
    v9x_u8 pad[3];
    V9X_SM_REG dst;
    V9X_SM_REG pred;
    V9X_SM_REG src[4];
    v9x_u32 imm[4];
} V9X_SM_INST;

/*
 * A parsed shader. The caller points inst at room entries; the parser
 * fills count of them. version is the token as written; major and minor
 * its numbers, minor 1 for 2.x.
 */
typedef struct v9x_sm_program {
    v9x_u32 version;
    v9x_u32 pixel;          /* 1 a pixel shader, 0 a vertex shader */
    v9x_u32 major;
    v9x_u32 minor;
    v9x_u32 count;
    v9x_u32 room;
    V9X_SM_INST *inst;
} V9X_SM_PROGRAM;

/* How a parse ended. */
#define V9X_SM_OK          0u
#define V9X_SM_MALFORMED   1u  /* past the tokens, a length that does not
                                  match, no end token                    */
#define V9X_SM_VERSION     2u  /* not a version this reads               */
#define V9X_SM_UNSUPPORTED 3u  /* an opcode the version does not have    */
#define V9X_SM_INVALID     4u  /* a register, modifier or nesting the
                                  version does not allow                 */
#define V9X_SM_FULL        5u  /* more instructions than room            */

/* Read dwords tokens into program (its inst and room set). On any status
 * but V9X_SM_OK the program is not to be used; *where is the index of the
 * token that stopped it. */
v9x_u32 v9x_sm_parse(const v9x_u32 *tokens, v9x_u32 dwords,
                     V9X_SM_PROGRAM *program, v9x_u32 *where);

/*
 * The reference interpreter (host only, d3d_shader9_ref.c): a 2.0, 2.x or
 * 3.0 pixel shader over one 2x2 quad, the four pixels in lock-step so
 * dsx, dsy and texld's implicit level of detail have neighbours. Lanes:
 * 0 at (x, y), 1 at (x + 1, y), 2 at (x, y + 1), 3 at (x + 1, y + 1).
 * fp32, with the instructions' documented special cases (Microsoft
 * Learn's asm reference, tabled in docs\specifications\ddi9-on-win9x.md
 * section 6). 1.0 and 1.1 pixel shaders run by the PS 1.1 rules
 * (ddi8-on-win9x.md section 6, d3d_ps11_ref.c), their result r0 in oC0;
 * 1.2-1.4 and vertex shaders are not run yet.
 */
#define V9X_SM_LANES 4u

/* How a texture instruction asks for its level of detail. */
#define V9X_SM_LOD_IMPLICIT  0u   /* texld, texldp: from ddx and ddy      */
#define V9X_SM_LOD_BIASED    1u   /* texldb: implicit plus value          */
#define V9X_SM_LOD_EXPLICIT  2u   /* texldl: value                        */
#define V9X_SM_LOD_GRADIENTS 3u   /* texldd: ddx and ddy as given         */

/* One texture lookup: the lane, the sampler and its dcl texture type (0
 * undeclared, 2 2D, 3 cube, 4 volume), the coordinates (texldp's already
 * divided by w), their derivatives across the quad (or texldd's own) and
 * the bias or level. */
typedef struct v9x_sm_texreq {
    v9x_u32 lane;
    v9x_u32 sampler;
    v9x_u32 type;
    v9x_u32 lod;            /* V9X_SM_LOD_* */
    float coord[4];
    float ddx[4];
    float ddy[4];
    float value;
} V9X_SM_TEXREQ;

typedef void (*v9x_sm_sample_fn)(void *user, const V9X_SM_TEXREQ *req,
                                 float rgba[4]);

/*
 * What a 1.x pixel shader takes from the texture stages, which 2.0 moved
 * into the shader: each stage's bump matrix (m00 m01 m10 m11) and
 * luminance scale and offset (texbem, texbeml), which stages have
 * projected coordinates (tex and texbem divide u and v by w), and which
 * are cube maps (looked up with three coordinates, type 3).
 */
typedef struct v9x_sm_stages {
    float bump[8][4];
    float luminance[8][2];
    v9x_u32 projected;
    v9x_u32 cube;
} V9X_SM_STAGES;

/* The application's constants, before the shader's def, defi and defb:
 * c_count float registers at c, and the integer and boolean ones. For a
 * 1.x shader also its stages (none when null) and PixelShader1xMaxValue,
 * the range its arithmetic and constants are held to (1.0 when 0;
 * ddi8-on-win9x.md section 6). */
typedef struct v9x_sm_constants {
    const float (*c)[4];
    v9x_u32 c_count;
    v9x_s32 i[16][4];
    v9x_u32 b[16];
    const V9X_SM_STAGES *stages;
    float ps1x_max;
} V9X_SM_CONSTANTS;

/* Each lane's inputs: v0-v9 (2.x reads v0 and v1, the colours), t0-t7
 * (before 3.0), vPos's x and y; and the primitive's vFace. */
typedef struct v9x_sm_quad {
    float v[V9X_SM_LANES][10][4];
    float t[V9X_SM_LANES][8][4];
    float pos[V9X_SM_LANES][2];
    float face;
} V9X_SM_QUAD;

/* Each lane's oC0-oC3 and oDepth; bit n of depth_written and killed for
 * lane n. A killed lane still runs to the end, its results not to be
 * used, as its neighbours' derivatives may read it. */
typedef struct v9x_sm_result {
    float oc[V9X_SM_LANES][4][4];
    float depth[V9X_SM_LANES];
    v9x_u32 depth_written;
    v9x_u32 killed;
} V9X_SM_RESULT;

/* Run program over the quad. V9X_SM_OK, V9X_SM_UNSUPPORTED for a shader
 * it does not run, V9X_SM_INVALID for one that goes wrong at run time
 * (a call too deep, a sampler with no sample function). */
v9x_u32 v9x_sm_run(const V9X_SM_PROGRAM *program,
                   const V9X_SM_CONSTANTS *constants,
                   const V9X_SM_QUAD *quad, v9x_sm_sample_fn sample,
                   void *user, V9X_SM_RESULT *result);

/*
 * The vertex shader reference (host only, d3d_shader9_vs_ref.c): a 1.1 or
 * 2.0 vertex shader over one vertex, which the GCN translator (vi_vs.h) is
 * held to. 2.0's static flow control (if b#, rep and loop on i#, call,
 * callnz b#, ret, label) runs as written, on the constants' i and b with
 * the shader's defi and defb over them. Its inputs v0-v15 as the
 * declaration fetched them; its
 * outputs, each bit of written one register the program wrote (oPos 0,
 * oFog 1, oPts 2, oD0-oD1 3-4, oT0-oT7 5-12). Constants are c_count
 * registers; any other index, a relative one included, reads 0. Outputs
 * not written hold oD0 (1, 1, 1, 1), oT# (0, 0, 0, 1), oFog 1, the rest 0.
 * oD0, oD1 and oFog are what the rasterizer takes: held to 0..1.
 */
#define V9X_SM_VS_INPUTS      16u
#define V9X_SM_VS_WROTE_POS   0x001u
#define V9X_SM_VS_WROTE_FOG   0x002u
#define V9X_SM_VS_WROTE_PTS   0x004u
#define V9X_SM_VS_WROTE_D0    0x008u
#define V9X_SM_VS_WROTE_T0    0x020u

typedef struct v9x_sm_vs_input {
    float v[V9X_SM_VS_INPUTS][4];
} V9X_SM_VS_INPUT;

typedef struct v9x_sm_vs_output {
    float pos[4];
    float fog;
    float pts;
    float d[2][4];
    float t[8][4];
    v9x_u32 written;
} V9X_SM_VS_OUTPUT;

/* Run program, a vs_1_1 or vs_2_0, on input. V9X_SM_OK, or
 * V9X_SM_UNSUPPORTED for a program it does not run (another version,
 * 2.x's dynamic flow control and predicates), V9X_SM_INVALID for one that
 * goes wrong at run time (a call to no label, calls too deep). */
v9x_u32 v9x_sm_run_vs(const V9X_SM_PROGRAM *program,
                      const V9X_SM_CONSTANTS *constants,
                      const V9X_SM_VS_INPUT *input,
                      V9X_SM_VS_OUTPUT *output);

/*
 * A vs_2_0's static flow control unrolled (d3d_shader9_vsflat.c, in the
 * HAL): the instructions the program runs for these integer and boolean
 * constants (the shader's defi and defb over constants' i and b), in the
 * order it runs them, with no flow-control instruction left. Each
 * register relative to aL becomes the register aL then names; a0-relative
 * ones stay. dcl, def, defi and defb are kept, first. The GCN translator
 * takes straight-line code only; a draw's program is this, made again
 * when the constants it branched on change.
 *
 * out's inst and room are the caller's. V9X_SM_OK; V9X_SM_UNSUPPORTED for
 * what is not static (ifc, break, breakc, setp, predicates: 2.x) or not a
 * vertex shader 2.0 or 2.x; V9X_SM_FULL past room instructions;
 * V9X_SM_INVALID for a call to no label, calls deeper than
 * V9X_SM_FLAT_CALLS, or an aL-relative index below 0.
 */
#define V9X_SM_FLAT_CALLS 4u

v9x_u32 v9x_sm_vs_flatten(const V9X_SM_PROGRAM *program,
                          const V9X_SM_CONSTANTS *constants,
                          V9X_SM_PROGRAM *out);

#endif
