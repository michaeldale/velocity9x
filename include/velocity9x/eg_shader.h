/*
 * AMD Evergreen shader words: control flow, ALU, vertex fetch, texture
 * fetch and export, and the few shaders the 3D bring-up uses.
 *
 * Pure policy, no I/O. Field layouts are Mesa's r600 eg_sq.h (Evergreen),
 * the clause and export forms its eg_asm.c eg_bytecode_cf_build; opcode
 * numbers are those Linux 3.9's hand-assembled blit shaders carry
 * (build\external\evergreen\). The encoder is held to those shaders bit
 * for bit by the host test, which rebuilds them.
 *
 * Shaders are arrays of dwords, little-endian, uploaded to VRAM at a
 * 256-byte boundary. Control-flow addresses count 8-byte units.
 */
#ifndef VELOCITY9X_EG_SHADER_H
#define VELOCITY9X_EG_SHADER_H

#include "velocity9x/status.h"

/* Control-flow instructions (CF_WORD1 / CF_ALLOC_EXPORT_WORD1 CF_INST,
 * and CF_ALU_WORD1 CF_INST for ALU). */
#define V9X_EG_CF_TC            0x01ul  /* texture fetch clause */
#define V9X_EG_CF_VC            0x02ul  /* vertex fetch clause */
#define V9X_EG_CF_EXPORT        0x53ul  /* not the last of its type */
#define V9X_EG_CF_EXPORT_DONE   0x54ul
#define V9X_EG_CF_ALU           0x08ul

/* Export types and array bases. */
#define V9X_EG_EXPORT_PIXEL     0ul
#define V9X_EG_EXPORT_POS       1ul
#define V9X_EG_EXPORT_PARAM     2ul
#define V9X_EG_EXPORT_POS0      60ul

/* ALU instructions (OP2) and sources. */
#define V9X_EG_ALU_MUL          0x01ul
#define V9X_EG_ALU_INTERP_XY    0xd6ul
#define V9X_EG_ALU_INTERP_ZW    0xd7ul
#define V9X_EG_ALU_SRC_PARAM    0x1c0ul

/* Fetches. */
#define V9X_EG_VTX_FETCH        0x00ul
#define V9X_EG_TEX_SAMPLE       0x10ul
/* SAMPLE with the source's w added to the level: AMD's manual (page
 * 9-275) says a constant in the instruction is, but Mesa's r600 gives
 * txb's bias in w (sfn_instr_tex.cpp), and the HD 5450 does that
 * (V9XD9 Ps20Bias, boot 190). */
#define V9X_EG_TEX_SAMPLE_LB    0x12ul
/* Shader 3.0's (AMD's manual, chapter 9). */
#define V9X_EG_TEX_SAMPLE_L     0x11ul
#define V9X_EG_TEX_SAMPLE_G     0x14ul
#define V9X_EG_TEX_GET_GRADIENTS_H 0x07ul
#define V9X_EG_TEX_GET_GRADIENTS_V 0x08ul
#define V9X_EG_TEX_SET_GRADIENTS_H 0x0bul
#define V9X_EG_TEX_SET_GRADIENTS_V 0x0cul
/* Flow control (CF_INST; Mesa's r600_isa.c has the same). */
#define V9X_EG_CF_LOOP_END      0x05ul
#define V9X_EG_CF_LOOP_START_DX10 0x06ul
#define V9X_EG_CF_LOOP_BREAK    0x09ul
#define V9X_EG_CF_JUMP          0x0aul
#define V9X_EG_CF_PUSH          0x0bul
#define V9X_EG_CF_ELSE          0x0dul
#define V9X_EG_CF_POP           0x0eul
#define V9X_EG_FMT_8_8_8_8      0x1aul
#define V9X_EG_FMT_32_32_FLOAT  0x1eul
#define V9X_EG_FMT_32_32_32_32_FLOAT 0x23ul

/* Swizzle selects. */
#define V9X_EG_SEL_X            0ul
#define V9X_EG_SEL_Y            1ul
#define V9X_EG_SEL_Z            2ul
#define V9X_EG_SEL_W            3ul
#define V9X_EG_SEL_0            4ul
#define V9X_EG_SEL_1            5ul
#define V9X_EG_SWIZZLE_XYZW     0x688ul  /* X | Y << 3 | Z << 6 | W << 9 */

/* Encoders: each writes its words to out and returns how many. */
v9x_u32 v9x_eg_cf_clause(v9x_u32 cf_inst, v9x_u32 addr, v9x_u32 count,
                         v9x_u32 *out);
v9x_u32 v9x_eg_cf_alu(v9x_u32 addr, v9x_u32 count, v9x_u32 *out);
/* done marks the last export of its type (EXPORT_DONE, else EXPORT). */
v9x_u32 v9x_eg_cf_export(v9x_u32 type, v9x_u32 array_base, v9x_u32 gpr,
                         v9x_u32 done, v9x_u32 end_of_program,
                         v9x_u32 barrier, v9x_u32 *out);
/* A vertex fetch from buffer 0 indexed by R0.x: dst_gpr takes
 * fetch_bytes at offset as data_format, its four channels selected. */
v9x_u32 v9x_eg_vtx_fetch(v9x_u32 dst_gpr, v9x_u32 offset,
                         v9x_u32 fetch_bytes, v9x_u32 data_format,
                         v9x_u32 sel_x, v9x_u32 sel_y, v9x_u32 sel_z,
                         v9x_u32 sel_w, v9x_u32 *out);
/* One INTERP_XY or INTERP_ZW slot: barycentric R0.(1 - slot % 2) against
 * a parameter, into dst_gpr.(slot), written or masked. */
v9x_u32 v9x_eg_alu_interp(v9x_u32 alu_inst, v9x_u32 slot, v9x_u32 param,
                          v9x_u32 dst_gpr, v9x_u32 write, v9x_u32 last,
                          v9x_u32 *out);
/* A two-source vector op, R(dst).(dst_chan) = R(src0).(chan0) op
 * R(src1).(chan1), written, bank swizzle VEC_012. */
v9x_u32 v9x_eg_alu_op2(v9x_u32 alu_inst, v9x_u32 src0_gpr,
                       v9x_u32 src0_chan, v9x_u32 src1_gpr,
                       v9x_u32 src1_chan, v9x_u32 dst_gpr, v9x_u32 dst_chan,
                       v9x_u32 last, v9x_u32 *out);
/* The general two-source form: each source a GPR number or
 * V9X_EG_ALU_SRC_LITERAL (its chan then picks literal x, y, z or w), with
 * flags V9X_EG_ALU_*. */
#define V9X_EG_ALU_ADD          0x00ul
#define V9X_EG_ALU_MAX          0x03ul
#define V9X_EG_ALU_MIN          0x04ul
#define V9X_EG_ALU_KILLGT       0x2dul  /* kill where src0 > src1 */
#define V9X_EG_ALU_SRC_LITERAL  0xfdul
#define V9X_EG_ALU_NEG_SRC1     0x1ul
#define V9X_EG_ALU_CLAMP        0x2ul
#define V9X_EG_ALU_ABS_SRC0     0x4ul
#define V9X_EG_ALU_ABS_SRC1     0x8ul
#define V9X_EG_ALU_NO_WRITE     0x10ul
v9x_u32 v9x_eg_alu_op2_ex(v9x_u32 alu_inst, v9x_u32 src0_sel,
                          v9x_u32 src0_chan, v9x_u32 src1_sel,
                          v9x_u32 src1_chan, v9x_u32 flags, v9x_u32 dst_gpr,
                          v9x_u32 dst_chan, v9x_u32 last, v9x_u32 *out);
/* SAMPLE from resource and sampler 0 at unnormalised R(src).xy into
 * R(dst).xyzw. */
v9x_u32 v9x_eg_tex_sample(v9x_u32 src_gpr, v9x_u32 dst_gpr, v9x_u32 *out);
/* The same at a normalised R(src).xy, 0 to 1 across the texture. */
v9x_u32 v9x_eg_tex_sample_normalised(v9x_u32 src_gpr, v9x_u32 dst_gpr,
                                     v9x_u32 *out);

/*
 * One ALU instruction, every field the pixel shader translator needs
 * (docs\plans\ati-terascale-ps11.md step 1). The opcode numbers are the
 * Evergreen column of Mesa's r600_isa.c, the fields its eg_sq.h; the host
 * test holds the words to ones built from Mesa's own macros.
 *
 * A three-source op (V9X_EG_ALU_OP3 set in inst) always writes its result
 * and has no absolute-value bits and no output scale: v9x_eg_alu_encode
 * returns 0 and writes nothing when asked for either.
 */
#define V9X_EG_ALU_OP3          0x10000ul   /* not a hardware bit */
#define V9X_EG_ALU_MOV          0x19ul
#define V9X_EG_ALU_RECIP_IEEE   0x86ul      /* the scalar slot only */
/* Pixel shader 2.0's, from LLVM 17's R600Instructions.td and
 * EvergreenInstructions.td; the scalar slot only, but for FRACT. SIN and
 * COS take turns within -1 and 1. */
#define V9X_EG_ALU_FRACT        0x10ul
#define V9X_EG_ALU_FLOOR        0x14ul
#define V9X_EG_ALU_SETE         0x08ul
#define V9X_EG_ALU_SETGT        0x09ul
#define V9X_EG_ALU_SETGE        0x0aul
#define V9X_EG_ALU_SETNE        0x0bul
#define V9X_EG_ALU_LSHR_INT      0x16ul
#define V9X_EG_ALU_AND_INT       0x30ul
#define V9X_EG_ALU_FLT_TO_INT    0x50ul
#define V9X_EG_ALU_INT_TO_FLT    0x9bul
#define V9X_EG_ALU_PRED_SETE    0x20ul
#define V9X_EG_ALU_PRED_SETGT   0x21ul
#define V9X_EG_ALU_PRED_SETGE   0x22ul
#define V9X_EG_ALU_PRED_SETNE   0x23ul
#define V9X_EG_ALU_EXP_IEEE     0x81ul
#define V9X_EG_ALU_LOG_CLAMPED  0x82ul
#define V9X_EG_ALU_RECIPSQRT_CLAMPED 0x87ul
#define V9X_EG_ALU_RECIPSQRT_IEEE 0x89ul
#define V9X_EG_ALU_SIN          0x8dul
#define V9X_EG_ALU_COS          0x8eul
#define V9X_EG_ALU_DOT4         0xbeul      /* all four vector slots */
#define V9X_EG_ALU_CUBE         0xc0ul      /* all four vector slots */
#define V9X_EG_ALU_MULADD       (V9X_EG_ALU_OP3 | 0x14ul)
#define V9X_EG_ALU_CNDE         (V9X_EG_ALU_OP3 | 0x19ul)
#define V9X_EG_ALU_CNDGT        (V9X_EG_ALU_OP3 | 0x1aul)
#define V9X_EG_ALU_CNDGE        (V9X_EG_ALU_OP3 | 0x1bul)

/* Sources beside the GPRs: constants the clause has locked (32 through
 * each of two sets), and the inline values. */
#define V9X_EG_ALU_SRC_KCACHE0  128ul
#define V9X_EG_ALU_SRC_KCACHE1  160ul
#define V9X_EG_ALU_SRC_0        0xf8ul
#define V9X_EG_ALU_SRC_1        0xf9ul
#define V9X_EG_ALU_SRC_HALF     0xfcul

/* The output scale, applied before the clamp. */
#define V9X_EG_ALU_OMOD_NONE    0ul
#define V9X_EG_ALU_OMOD_MUL2    1ul
#define V9X_EG_ALU_OMOD_MUL4    2ul
#define V9X_EG_ALU_OMOD_DIV2    3ul

struct v9x_eg_alu_src {
    v9x_u32 sel;            /* a GPR number or V9X_EG_ALU_SRC_* */
    v9x_u32 chan;
    v9x_u32 neg;
    v9x_u32 abs;            /* taken before neg */
};

struct v9x_eg_alu {
    v9x_u32 inst;           /* V9X_EG_ALU_* */
    struct v9x_eg_alu_src src[3];
    v9x_u32 dst_gpr;
    v9x_u32 dst_chan;
    v9x_u32 write;
    v9x_u32 omod;
    v9x_u32 clamp;
    v9x_u32 bank_swizzle;   /* 0 VEC_012, the order sources are read in */
    v9x_u32 last;           /* ends its group */
};
v9x_u32 v9x_eg_alu_encode(const struct v9x_eg_alu *alu, v9x_u32 *out);

/* An ALU clause that reads constants: `lines` (1 or 2) lines of 16
 * four-float constants from `line` of constant buffer `buffer`, seen as
 * V9X_EG_ALU_SRC_KCACHE0 on. */
#define V9X_EG_KCACHE_LINE_CONSTANTS 16ul
v9x_u32 v9x_eg_cf_alu_constants(v9x_u32 addr, v9x_u32 count, v9x_u32 buffer,
                                v9x_u32 line, v9x_u32 lines, v9x_u32 *out);

/* SAMPLE from resource and sampler `unit` at R(src), its four coordinates
 * picked by src_swizzle (V9X_EG_SEL_* in threes of bits, x lowest), bit c
 * of normalised set where coordinate c runs 0 to 1. */
v9x_u32 v9x_eg_tex_sample_unit(v9x_u32 unit, v9x_u32 src_gpr,
                               v9x_u32 src_swizzle, v9x_u32 normalised,
                               v9x_u32 dst_gpr, v9x_u32 *out);

/*
 * A translated pixel shader (velocity9x/ts_ps11.h) as Evergreen words, its
 * inputs interpolated first: parameter n is the draw's nth interpolant,
 * R0.xy its barycentrics, and constant buffer 0 holds the table.
 * V9X_STATUS_INSUFFICIENT_MEMORY, and nothing written, when it needs more
 * than capacity dwords.
 */
struct v9x_ts_program;
v9x_status v9x_eg_shader_from_ts(const struct v9x_ts_program *program,
                                 v9x_u32 *out, v9x_u32 capacity,
                                 v9x_u32 *words);

/* The shaders. Each writes up to V9X_EG_SHADER_DWORDS_MAX dwords and
 * returns the count. */
#define V9X_EG_SHADER_DWORDS_MAX 128u

/* Linux 3.9's blit: VS fetches position (R1) and texture coordinate (R0)
 * as two floats each, 16-byte stride; PS interpolates and samples. */
v9x_u32 v9x_eg_shader_blit_vs(v9x_u32 *out);
v9x_u32 v9x_eg_shader_blit_ps(v9x_u32 *out);

/* Gouraud: VS fetches position (R1) and colour (R0) as four floats each,
 * 32-byte stride, and exports them; PS interpolates all four colour
 * channels and exports them. */
v9x_u32 v9x_eg_shader_gouraud_vs(v9x_u32 *out);
v9x_u32 v9x_eg_shader_gouraud_ps(v9x_u32 *out);

/* Modulate, Direct3D's default texture stage: VS fetches position (R1)
 * and colour (R0) as four floats and a texel coordinate (R2) as two,
 * 40-byte stride, and exports them as POS0, PARAM0 and PARAM1; PS
 * interpolates the coordinate into R1 and the colour into R0, samples R1
 * and exports colour times texel. The VS needs 3 GPRs, the PS 2; the SPI
 * needs two interpolants, semantics 0 and 1. */
#define V9X_EG_MODULATE_STRIDE  40ul
v9x_u32 v9x_eg_shader_modulate_vs(v9x_u32 *out);
v9x_u32 v9x_eg_shader_modulate_ps(v9x_u32 *out);

/* Direct3D: the VS fetches the render core's 32-byte TL vertex (position
 * R1, colour R0 as normalised bytes in memory order, and textured, tu/tv
 * R2), 3 GPRs textured and 2 not; the PS for one texture op takes 2. */
#define V9X_EG_D3D_STRIDE       32ul
#define V9X_EG_D3D_OP_NONE      0ul
#define V9X_EG_D3D_OP_REPLACE   1ul
#define V9X_EG_D3D_OP_MODULATE  2ul
/* B, G and R modulated, alpha the texel's: DX5 MODULATE on a texture with
 * alpha (docs\issues\2026-11-17-oland-nature-tree-leaves-missing-most-
 * frames.md). The lit PS (v9x_eg_shader_d3d_ps_built) only: it has no
 * slot. */
#define V9X_EG_D3D_OP_MODULATE_RGB 3ul
/* A decal stage (the core's V9X_R3D_COLOROP_INPUT, limits->color_input):
 * the vertex's colour, with alpha the texel's or the texel's times the
 * vertex's. The lit PS only, likewise. */
#define V9X_EG_D3D_OP_INPUT        4ul
#define V9X_EG_D3D_OP_INPUT_MODULATE 5ul
v9x_u32 v9x_eg_shader_d3d_vs(v9x_u32 textured, v9x_u32 *out);
v9x_u32 v9x_eg_shader_d3d_ps(v9x_u32 op, v9x_u32 *out);

/*
 * The Direct3D shaders with specular and fog. The VS also fetches the
 * specular dword (offset 20, normalised bytes in memory order: B, G, R,
 * and the fog factor in A) into R3 and exports it as the last parameter:
 * PARAM0 colour, PARAM1 the texel coordinate when textured, then
 * specular. The PS takes the op as v9x_eg_shader_d3d_ps does, then adds
 * the specular RGB (clamped) when `specular`, then with `fog` blends to
 * fog_color (a D3DCOLOR's 0x00RRGGBB) by the factor: fog + f * (colour -
 * fog), alpha untouched. The fog colour is carried as ALU literals, so a
 * PS is built for each fog colour; at up to 92 dwords it is larger than a
 * shader slot. The VS uses 4 GPRs, the PS 3, and the SPI
 * V9X_EG_D3D_INTERPOLANTS of them.
 */
#define V9X_EG_D3D_SPECULAR_OFFSET 20ul
#define V9X_EG_D3D_INTERPOLANTS(textured) ((textured) != 0ul ? 3ul : 2ul)
v9x_u32 v9x_eg_shader_d3d_vs_lit(v9x_u32 textured, v9x_u32 *out);
v9x_u32 v9x_eg_shader_d3d_ps_lit(v9x_u32 op, v9x_u32 specular, v9x_u32 fog,
                                 v9x_u32 fog_color, v9x_u32 *out);

/*
 * The lit PS with a source colour key: before the op, a texel whose B, G
 * and R each lie within key_tolerance of key (floats' bits, in memory
 * order) is killed. The texel is compared as sampled, so a filtered
 * texel that blends the key with another colour is not. A keyed PS uses
 * one more GPR, V9X_EG_D3D_PS_GPRS of them, and its draw needs
 * DB_SHADER_CONTROL's KILL_ENABLE (eg_3d.h, state kill).
 */
struct v9x_eg_d3d_ps {
    v9x_u32 op;              /* V9X_EG_D3D_OP_* */
    v9x_u32 specular;
    v9x_u32 fog;
    v9x_u32 fog_color;       /* D3DCOLOR, 0x00RRGGBB */
    v9x_u32 color_key;
    v9x_u32 key[3];          /* B, G, R */
    v9x_u32 key_tolerance;
};
#define V9X_EG_D3D_PS_GPRS(color_key) ((color_key) != 0ul ? 4ul : 3ul)
v9x_u32 v9x_eg_shader_d3d_ps_built(const struct v9x_eg_d3d_ps *ps,
                                   v9x_u32 *out);

/*
 * The vertex shader for a translated pixel shader: a 112-byte vertex, the
 * position and then six four-float parameters (diffuse, specular and four
 * coordinate sets, V9X_TS_PARAM_*'s order), exported as POS0 and PARAM0 to
 * PARAM5. Each fetch is a mega-fetch of its own 16 bytes: one covers 64
 * at most, so no one fetch can cover this vertex for the others.
 */
#define V9X_EG_WIDE_PARAMS      6ul
#define V9X_EG_WIDE_STRIDE      112ul
#define V9X_EG_WIDE_VS_GPRS     7ul
v9x_u32 v9x_eg_shader_wide_vs(v9x_u32 *out);

/* The same for DirectX 9's wide vertex (r3d.h, V9X_R3D_SHADER9_FLOATS):
 * the position, then v0, v1, t0 to t7 and the fog factor in x, which are
 * V9X_TS_PS20_PARAM_*'s eleven. 76 dwords. */
#define V9X_EG_WIDE9_PARAMS     11ul
#define V9X_EG_WIDE9_STRIDE     192ul
#define V9X_EG_WIDE9_VS_GPRS    12ul
v9x_u32 v9x_eg_shader_wide9_vs(v9x_u32 *out);

/*
 * The vertex shader for a translated pixel shader over Direct3D's own
 * vertices with a second coordinate pair: a D3DTLVERTEX, then tu1 tv1. Four
 * parameters, V9X_TS_PARAM_*'s first four: diffuse and specular, their
 * D3DCOLOR bytes with red into x, and coordinate sets 0 and 1 as
 * (u, v, 0, 1). One mega-fetch covers the vertex; the rest are
 * mini-fetches of it.
 */
#define V9X_EG_TWO_PARAMS       4ul
#define V9X_EG_TWO_STRIDE       40ul
#define V9X_EG_TWO_VS_GPRS      5ul
v9x_u32 v9x_eg_shader_two_vs(v9x_u32 *out);

/* value / max as an IEEE single's bits, rounded to nearest, without
 * floating point: a unorm channel as the sampler reads it. max is 1 to
 * 65535, value at most max. */
v9x_u32 v9x_eg_unorm_float_bits(v9x_u32 value, v9x_u32 max);

/* The HAL's shader slots in its VRAM window (eg_3d.h,
 * V9X_EG_WINDOW_SHADERS, one V9X_EG_WINDOW_SHADER_BYTES each): the two
 * Direct3D VSs, the PS for each op in V9X_EG_D3D_OP_* order, then the two
 * lit VSs, and the two for translated pixel shaders, which Trinity does not
 * have. A lit PS goes with its batch, not in a slot, and a translated one
 * into the cache at V9X_EG_WINDOW_PROGRAMS. */
#define V9X_EG_SLOT_VS           0ul
#define V9X_EG_SLOT_VS_TEXTURED  1ul
#define V9X_EG_SLOT_PS_FIRST     2ul /* + V9X_EG_D3D_OP_* */
#define V9X_EG_SLOT_VS_LIT       5ul
#define V9X_EG_SLOT_VS_LIT_TEXTURED 6ul
#define V9X_EG_SLOT_VS_TWO       7ul
#define V9X_EG_SLOT_VS_WIDE      8ul
/* Longer than a slot, so it is the last, with nothing after it before
 * V9X_EG_WINDOW_PROGRAMS. */
#define V9X_EG_SLOT_VS_WIDE9     9ul
#define V9X_EG_SLOT_COUNT        10ul
/* Of those, the ones Trinity runs, relocated by v9x_cm_shader_from_eg. */
#define V9X_EG_SLOT_COUNT_CAYMAN 7ul

#endif
