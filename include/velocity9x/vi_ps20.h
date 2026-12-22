/*
 * GCN pixel shaders for Direct3D pixel shader 2.0: step 3a of
 * docs\plans\directx9c-shader-model-3.md. A ps_2_0 program read by
 * v9x_sm_parse (velocity9x/shader9.h) becomes GCN 3 words, built with the
 * encoder in vi_shader.c; GCN 2 and GCN 1 run them after
 * v9x_cik_shader_from_vi and v9x_si_shader_from_vi (cik_shader.h), which
 * keep their length. 2.x is refused here; 3.0 is taken in slices, below.
 *
 * ps_1_4 programs go through the same lowering by the 1.x rules (step 4e;
 * ddi9-on-win9x.md section 6's 1.4 table): r0 is the colour, copied to
 * oC0 at the end; every arithmetic result is shifted, then saturated or
 * held to desc->max1x; constants are held to [-1, 1] in the table;
 * bias, _bx2, invert and _x2 sources are computed into scratch VGPRs;
 * texld samples the stage its destination names (a cube by desc->cube),
 * with _dz/_dw; bem reads the table's BUMP block; texdepth writes oDepth;
 * phase zeroes the temporaries' alpha, the interpreter's choice.
 *
 * ps_3_0 (the PS 3.0 step, first slice): straight-line programs in 2.0's
 * instructions and registers (r0-r11, c0-c31, texld, oC0, oDepth), each
 * input v0-v9 read from the parameter its dcl's semantic names (COLORk
 * parameter k, TEXCOORDk 2 + k). Slice 5b adds flow control under exec
 * masks: if/ifc/if b#/if p0, else, rep and loop on i#,
 * break/breakc/breakp, call/callnz/label/ret (inlined),
 * setp and predicated arithmetic. Slice 5c adds vPos (the pixel's
 * whole-number centre, z w 0) and vFace (-1 or 1), from the SPI inputs
 * below. Slice 5d adds dsx/dsy (ds_swizzle_b32 quad mode), texldl,
 * texldd (2D only) and v#[aL] (inside a loop, over a run of declared
 * inputs, by v_movrels_b32). Slice 5e adds c32-c223 (the HIGH block,
 * windowed) and r12-r31 (above the fixed VGPRs). The other 3.0-only
 * instructions, a predicated texld, other semantics, oC1-oC3 and texldd
 * on a cube are refused, not mistranslated.
 *
 * ps_1_1 to ps_1_3 go through the same 1.x rules, with their own texture
 * registers t0-t3 (written by the texture instructions, then read and
 * written like temporaries), apart from the interpolated coordinates
 * they read: tex, texcoord, texkill, texbem(l), texreg2ar/gb/rgb, the
 * texm3x2 and texm3x3 forms, texdp3(tex), as ddi9-on-win9x.md section
 * 6's 1.1-1.3 table states them. A texm3x3 lookup needs a cube stage;
 * the others a 2D one, except tex and texreg2rgb, either. Volume stages
 * are refused.
 *
 * Pure. Each program is run in the host model of the GCN 3 instructions
 * (tests\host\gcn_sim.c) against the reference interpreter
 * (d3d_shader9_ref.c) in tests\host\test_vi_ps20.c. Nothing here has run
 * on a card yet.
 *
 * What the program expects:
 *
 *   v0:v1          PERSP_CENTER's i and j (SPI_PS_INPUT_ENA)
 *   v2 on          with info->position, POS_X_FLOAT and POS_Y_FLOAT
 *                  (the pixel's centre, x + 0.5); then, with
 *                  info->face, FRONT_FACE (FRONT_FACE_ALL_BITS: zero
 *                  for a back face, a clockwise triangle the front)
 *   parameter 0-1  v0 and v1 (the colours), x y z w
 *   parameter 2+N  t N, N 0 to 7, x y z w
 *   parameter 10   the fog factor, in x, with desc->fog
 *   s0:s1          the 64-bit address of the table below (two user
 *                  SGPRs, as vi_ps11's, so PRIM_MASK, which v_interp
 *                  reads through M0, is s2)
 *
 * The table is two: the descriptors from s0:s1 and the constants
 * CONST_TABLE dwords on, whose address the program computes into s4:s5,
 * because GCN 1 and 2 reach 1020 bytes from an SMRD's base
 * (cik_shader.h) and sixteen samplers' descriptors and 32 constants are
 * more than that together. Only the descriptors and constants a program
 * reads are loaded. When they do not all fit the SGPRs, the samplers'
 * descriptors, then the constants too, are loaded into reused windows of
 * SGPRs just before the instruction that needs them; every ps_2_0
 * program, all 32 constants and all 16 samplers at once, fits.
 *
 * It exports oC0 to MRT0, compressed (FP16 pairs, SPI_SHADER_COL_FORMAT
 * FP16_ABGR, as every Direct3D PS in vi_shader.c); just before the export
 * oC0 is in v2-v5 as floats. With desc->fog, oC0 is clamped to [0, 1] and
 * its colour blended towards the fog colour as (oC0 - fog) f + fog, as
 * vi_ps11's. A program that writes oDepth exports it to MRTZ first
 * (info->depth: SPI_SHADER_Z_FORMAT 32_R, DB_SHADER_CONTROL
 * Z_EXPORT_ENABLE); one that kills, or alpha-tests (desc->alpha_test),
 * needs DB_SHADER_CONTROL KILL_ENABLE. oC1-oC3 (multiple render targets)
 * are refused. A sampler in desc->unbound has no texture: its lookups
 * read (0, 0, 0, 1) and load no descriptors.
 *
 * Samplers are typed by the program's dcl: 2D, or cube (looked up as
 * vi_ps11.h describes). A volume sampler is refused.
 */
#ifndef VELOCITY9X_VI_PS20_H
#define VELOCITY9X_VI_PS20_H

#include "velocity9x/shader9.h"
#include "velocity9x/status.h"
#include "velocity9x/types.h"

#define V9X_VI_PS20_USER_SGPRS     2ul
#define V9X_VI_PS20_PARAM_COLOR    0ul
#define V9X_VI_PS20_PARAM_TEXTURE  2ul
#define V9X_VI_PS20_PARAM_FOG      10ul
#define V9X_VI_PS20_PARAMS         11ul
/* desc->flat only: colour 1 again, interpolated, for its alpha. */
#define V9X_VI_PS20_PARAM_SMOOTH   V9X_VI_PS20_PARAMS

/* ps_2_0's register files (um\d3dhal.h 2424-2494). */
#define V9X_VI_PS20_SAMPLERS       16ul
#define V9X_VI_PS20_CONSTANTS      32ul

/*
 * The descriptor table, in dwords from the address in s0:s1:
 *
 *   T_SHARP + 8 N     sampler N's image descriptor (TYPE 2D, or CUBE
 *                     for a dcl_cube sampler)
 *   S_SHARP + 4 N     sampler N's sampler descriptor
 *
 * The constant table, CONST_TABLE dwords on, in dwords from its start:
 *
 *   CONST + 4 k       c_k x y z w: the shader's def, else the
 *                     application's (v9x_vi_ps20_constants)
 *   FOG               the fog colour r g b, then the alpha test's
 *                     reference (a float on [0, 1]); both the caller's
 *   BUMP + 4 N        stage N's bump matrix m00 m01 m10 m11, for 1.4's
 *                     bem and 1.1-1.3's texbem (v9x_vi_ps20_bump)
 *   LUMINANCE + 4 N   stage N's luminance scale and offset, then two
 *                     zeros, for texbeml (v9x_vi_ps20_luminance)
 *   INTS + 4 N        i N for 3.0's loops: the count (x, held to 0-255),
 *                     then y z w as given (v9x_vi_ps20_ints)
 *   BOOLS + N         b N as the float 1.0 or 0.0, so a float compare
 *                     reads it (v9x_vi_ps20_bools)
 *   HIGH + 4 (k - 32) 3.0's c32-c223, as CONST's (slice 5e): there only
 *                     for a program that reads them (info->table_dwords),
 *                     and past what an SMRD reaches from either base on
 *                     GCN 1, so each window load computes its address
 */
#define V9X_VI_PS20_T_SHARP        0ul
#define V9X_VI_PS20_S_SHARP        128ul
#define V9X_VI_PS20_DESC_DWORDS    192ul
#define V9X_VI_PS20_CONST_TABLE    192ul
#define V9X_VI_PS20_CONST          0ul
#define V9X_VI_PS20_FOG            128ul
#define V9X_VI_PS20_ALPHA_REF      131ul
#define V9X_VI_PS20_BUMP           132ul
#define V9X_VI_PS20_STAGES14       6ul
#define V9X_VI_PS20_LUMINANCE      156ul
#define V9X_VI_PS20_STAGES11       4ul
#define V9X_VI_PS20_INTS           172ul
#define V9X_VI_PS20_BOOLS          236ul
#define V9X_VI_PS20_CONST_DWORDS   252ul
#define V9X_VI_PS20_TABLE_DWORDS   (V9X_VI_PS20_CONST_TABLE + \
                                    V9X_VI_PS20_CONST_DWORDS)
/* 3.0's c32-c223 after them (um\d3dhal.h: 224 float constants). */
#define V9X_VI_PS20_CONSTANTS30    224ul
#define V9X_VI_PS20_HIGH           V9X_VI_PS20_CONST_DWORDS
#define V9X_VI_PS20_HIGH_DWORDS    (4ul * (V9X_VI_PS20_CONSTANTS30 - \
                                           V9X_VI_PS20_CONSTANTS))
#define V9X_VI_PS20_TABLE30_DWORDS (V9X_VI_PS20_TABLE_DWORDS + \
                                    V9X_VI_PS20_HIGH_DWORDS)

/* The VGPRs a program allocates at least (SPI_SHADER_PGM_RSRC1 VGPRS),
 * and where oC0 is before the export. 3.0's r12-r31 sit above them, four
 * VGPRs each, and a program that writes them allocates as far as the
 * highest (info->vgprs, at most V9X_VI_PS20_VGPRS30). */
#define V9X_VI_PS20_VGPRS          127ul
#define V9X_VI_PS20_TEMPS30        32ul
#define V9X_VI_PS20_VGPRS30        (V9X_VI_PS20_VGPRS + 4ul * \
                                    (V9X_VI_PS20_TEMPS30 - 12ul))
#define V9X_VI_PS20_OC0            2ul
/* The words an engine keeps for one long kernel: 16384 (64 KiB). A
 * 512-slot ps_3_0 of 511 mads over c0-c223, each reloading a window,
 * lowers to 6971 (test_vi_ps20.c); a longer lowering is refused by the
 * build (INSUFFICIENT_MEMORY), not mistranslated. */
#define V9X_VI_PS20_WORDS_MAX      16384ul

struct v9x_vi_ps20_desc {
    v9x_u32 fog;            /* fog after the shader                   */
    v9x_u32 unbound;        /* bit N: sampler N has no texture        */
    /* The alpha test after it: the pixel kept where clamp(oC0.a) FUNC
     * ref holds, alpha_func a V9X_VI_VOPC_CMPX_* (vi_shader.h), ref the
     * table's ALPHA_REF; vi_ps11.h's rule. */
    v9x_u32 alpha_test;
    v9x_u32 alpha_func;
    /* Pixel shader 1.4 only (DirectX 9 step 4e): bit N, stage N is a
     * cube (1.4 declares no samplers); and PixelShader1xMaxValue as
     * float bits, the range every arithmetic result is held to. */
    v9x_u32 cube;
    v9x_u32 max1x;
    /* Pixel shader 1.1-1.3: bit N, stage N is projected (its tex and
     * texbem divide u and v by w; D3DTTFF_PROJECTED). The cube bits and
     * max1x above apply to them as to 1.4. */
    v9x_u32 projected;
    /* GFX9 (the Cezanne): 3.0's v#[aL] reads through GPR index mode, not
     * v_movrels_b32, which GFX9 does not have (vi_shader.h). Every other
     * word is the same: docs/decisions/2026-12-19-gfx9-shader-words.md. */
    v9x_u32 gfx9;
    /* Direct3D's flat shading, for a vertex shader on the chip: v0, and
     * v1's red, green and blue, as the triangle's first vertex left them.
     * v1's alpha is interpolated still, from PARAM_SMOOTH: a flat input
     * holds the vertices' own values, not the differences p1 and p2 want.
     * The draw sets flat_params (vi_3d.h) to 2 too: without FLAT_SHADE,
     * P0 is not always the first vertex. */
    v9x_u32 flat;
};

/* What a built program needs from the draw beside its code. */
struct v9x_vi_ps20_info {
    v9x_u32 words;          /* code dwords                            */
    v9x_u32 vgprs;          /* V9X_VI_PS20_VGPRS                      */
    v9x_u32 sgprs;          /* the highest SGPR read or written, + 1  */
    v9x_u32 kills;          /* DB_SHADER_CONTROL KILL_ENABLE          */
    v9x_u32 depth;          /* it exports depth: Z_EXPORT_ENABLE      */
    v9x_u32 params;         /* bit p: parameter p is interpolated     */
    v9x_u32 samplers;       /* bit N: sampler N is read               */
    v9x_u32 cube;           /* bit N: sampler N is a cube             */
    v9x_u32 windowed;       /* descriptors loaded at each lookup      */
    v9x_u32 const_windowed; /* constants loaded before each use       */
    /* 3.0's vPos and vFace (slice 5c): the SPI inputs the program
     * expects after v0:v1, as "What the program expects" lists them. */
    v9x_u32 position;       /* POS_X_FLOAT and POS_Y_FLOAT            */
    v9x_u32 face;           /* FRONT_FACE, FRONT_FACE_ALL_BITS        */
    /* The table's dwords from s0:s1 the program reads: TABLE_DWORDS, or
     * TABLE30_DWORDS for a 3.0 program that reads c32 or above. */
    v9x_u32 table_dwords;
    /* Slice 5f5: bit N, sampler N is declared a volume (three
     * coordinates, a 3D T#); texldd refuses one. */
    v9x_u32 volume;
};

/* The constant table's c0-c31 for program over the application's
 * c_count constants at c (fewer read as zero), as float bits; the fog
 * colour is left as it is. For a 3.0 program that reads c32 or above
 * also the HIGH block, c32-c223, so table then has HIGH_DWORDS more room
 * (info->table_dwords says which). */
void v9x_vi_ps20_constants(const V9X_SM_PROGRAM *program,
                           const float (*c)[4], v9x_u32 c_count,
                           v9x_u32 table[V9X_VI_PS20_CONST_DWORDS]);

/* The constant table's bump matrices for 1.4's bem: stage N's m00 m01
 * m10 m11 from bump[N], N 0 to 5, as float bits. */
void v9x_vi_ps20_bump(const float (*bump)[4],
                      v9x_u32 table[V9X_VI_PS20_CONST_DWORDS]);

/* The constant table's luminance terms for texbeml: stage N's scale and
 * offset from luminance[N], N 0 to 3, as float bits, then two zeros. */
void v9x_vi_ps20_luminance(const float (*luminance)[2],
                           v9x_u32 table[V9X_VI_PS20_CONST_DWORDS]);

/* The constant table's i0-i15 for program over the application's ints
 * (the program's defi replacing them): each count held to 0-255, the
 * interpreter's rule (d3d_shader9_ref.c), y z w as given. */
void v9x_vi_ps20_ints(const V9X_SM_PROGRAM *program,
                      const v9x_s32 (*ints)[4],
                      v9x_u32 table[V9X_VI_PS20_CONST_DWORDS]);

/* The constant table's b0-b15 for program over the application's bools
 * (nonzero true; the program's defb replacing them), as float bits. */
void v9x_vi_ps20_bools(const V9X_SM_PROGRAM *program, const v9x_u32 *bools,
                       v9x_u32 table[V9X_VI_PS20_CONST_DWORDS]);

/*
 * The program into words (capacity in dwords). V9X_STATUS_UNSUPPORTED for
 * a shader this does not translate (not ps_2_0 or ps_1_1-1_4, a register,
 * modifier or instruction outside its version, oC1-oC3, a volume
 * sampler),
 * V9X_STATUS_INSUFFICIENT_MEMORY when it does not fit capacity; it is
 * refused, not mistranslated.
 */
v9x_status v9x_vi_ps20_build(v9x_u32 *words, v9x_u32 capacity,
                             const V9X_SM_PROGRAM *program,
                             const struct v9x_vi_ps20_desc *desc,
                             struct v9x_vi_ps20_info *info);

#endif
