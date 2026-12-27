/*
 * Haswell (Gen7.5) vertex kernels from Direct3D 8 vertex shaders 1.x
 * (include\velocity9x\r3d_vs11.h). One SIMD4x2 kernel per program and
 * options; tests\host\test_intel_hsw_vs11.c runs them in the host EU model
 * against the interpreter (v9x_vs11_run).
 *
 * The register map:
 *
 *   g0          the thread payload header
 *   g1..gC      push constants: c0 to c(constants - 1), two to a GRF (c_i
 *               at g(1 + i/2), byte (i % 2) * 16); C = constant_grfs. A
 *               program with c[a0.x + n] pushes all 96.
 *   g(C+1)..    the inputs v0 to v(inputs - 1), one vec4 each
 *   after them  r0-r11, the outputs before they are written out, a0's
 *               base, a fetched constant, scratch
 *   g112        the URB write header
 *   g113        the VUE header slot, zero
 *   g114        oPos
 *   g115..      the attributes in the order SBE reads a T&L kernel's
 *               (intel_hsw_vs.h): colour 0, colour 1, texture 0 and 1,
 *               and with `wide` textures 2 and 3
 *
 * The colours leave saturated; colour 1's alpha is oFog.x, saturated, when
 * the options fog. Texture slot s carries oT(texture_from[s]), or zero for
 * V9X_HSW_VS11_NO_TEXTURE.
 *
 * c[a0.x + n]: mov a0.x floors its source, clamps it so every relative
 * read the program makes stays inside c0-c95, and leaves in a0.0-a0.7
 * each channel's byte address of that constant's component (two vertices,
 * four components); a relative read is then one Align1 MOV through a0
 * (V9X_HSW_EU_FILE_GRF_IND), into a register the instruction reads as an
 * ordinary source.
 */
#ifndef VELOCITY9X_INTEL_HSW_VS11_H
#define VELOCITY9X_INTEL_HSW_VS11_H

#include "velocity9x/status.h"
#include "velocity9x/types.h"
#include "velocity9x/r3d_vs11.h"

#define V9X_HSW_VS11_NO_TEXTURE ((v9x_u8)0xffu)
/* VUE GRFs after the URB header: VUE header, position, then four
 * attributes, or six when wide. */
#define V9X_HSW_VS11_OUTPUTS      ((v9x_u8)6u)
#define V9X_HSW_VS11_OUTPUTS_WIDE ((v9x_u8)8u)
/* wide 2 (2026-12-21): the eleven attributes a DirectX 9 pixel shader's
 * kernel reads (V9X_HSW_WIDE9_ATTRIBUTES' order: v0, v1, t0-t7, the fog
 * factor), and one of padding: a URB write is whole pairs of GRFs. */
#define V9X_HSW_VS11_WIDE9         ((v9x_u8)2u)
#define V9X_HSW_VS11_OUTPUTS_WIDE9 ((v9x_u8)14u)

struct v9x_hsw_vs11_options {
    v9x_u8 texture_from[8];     /* 4-7 read only when wide is 2 */
    v9x_u8 fog;
    /* 1: six attributes; V9X_HSW_VS11_WIDE9: eleven, colour 1's alpha
     * its own and oFog (1 without fog) in the last; with clip, written
     * in two URB messages (sixteen slots). Not with points: UNSUPPORTED. */
    v9x_u8 wide;
    /* A point list (2026-12-20): the point's width into the VUE header's
     * fourth dword - oPts.x where the program writes it, else point[0] -
     * clamped to point[1] and point[2] (float bits; read only with
     * points), as the CPU path's v9x_d3d_tnl_cpu_vs. */
    v9x_u8 points;
    /* User clip planes (2026-12-20): bit k plane k, (a, b, c, d) float
     * bits in plane[k], in clip space as Direct3D gives them under a
     * vertex shader. The distances oPos . plane[k] go into two VUE slots
     * after the position, distances 0-3 then 4-7, the attributes two
     * slots later (kernel->outputs two more), for the clipper's user
     * clip distance test. 0: none, the VUE as before. */
    v9x_u8 clip;
    v9x_u32 point[3];
    v9x_u32 plane[6][4];
    /* A program that reads c[a0 + n] past c95 (vs_2_0, 256 constants):
     * the constants its draws can hold - one past the highest the
     * application has set or the program defines - which are pushed when
     * they fit, a0 clamped inside them (2026-12-22). 0: all it may read. */
    v9x_u16 reach;
};

/* The VUE slots the clip distances take, when options->clip. */
#define V9X_HSW_VS11_CLIP_SLOTS ((v9x_u8)2u)

/* The push constants Gen7.5 gives a stage, 64 GRFs, in vec4s. */
#define V9X_HSW_VS11_PUSH_MAX 128u

struct v9x_hsw_vs11_kernel {
    v9x_u32 dwords;
    v9x_u8 constant_grfs;   /* at least 1 */
    v9x_u8 constants;       /* vec4s pushed, c0 up, or packed */
    /* A program past c95 that names every constant it reads: those
     * alone are pushed, vec4 k constant map[k] (2026-12-21). */
    v9x_u8 packed;
    v9x_u8 map[V9X_HSW_VS11_PUSH_MAX];
    v9x_u8 inputs;          /* at least 1 */
    v9x_u8 outputs;         /* V9X_HSW_VS11_OUTPUTS or _OUTPUTS_WIDE */
    /*
     * A program whose c[a0 + n] reach more constants than are pushed
     * (2026-12-22, 3DMark03's skinning, c0-c195): those it names directly
     * packed (map), and every c[a0 + n] pulled - a SIMD4x2 sampler ld
     * from binding table entry V9X_HSW_VS11_PULL_ENTRY, an R32G32B32A32
     * surface of one row, texel u = base + k holding ck, for k below
     * pull_constants. base is an integer the draw puts in the .x of
     * pushed vec4 pull_slot. 0 for a kernel that pulls nothing.
     */
    v9x_u8 pull;
    v9x_u8 pull_slot;
    v9x_u16 pull_constants;
};

/* The vertex stage's binding table entry for pulled constants. */
#define V9X_HSW_VS11_PULL_ENTRY 0u

/*
 * Build the kernel into out (capacity dwords; null to measure). Each
 * instruction is stored as four whole words. UNSUPPORTED for a program
 * this compiler does not take; INSUFFICIENT_MEMORY when it does not fit.
 */
/*
 * Nonzero: a program that reads constants relatively pulls them all
 * (sampler LD, as past V9X_HSW_VS11_PUSH_MAX), never through a0. Ivy
 * Bridge's a0 reads came back wrong on the HD 4000 (V9XTNLP VsAlt and the
 * bones, 2026-12-27); Mesa's Gen7 vertex shaders pull theirs too.
 */
void v9x_intel_hsw_vs11_set_pull_relative(int pull);

v9x_status v9x_intel_hsw_vs11_build(const V9X_VS11_PROGRAM *program,
                                    const struct v9x_hsw_vs11_options *options,
                                    v9x_u32 *out, v9x_u32 capacity,
                                    struct v9x_hsw_vs11_kernel *kernel);

#endif
