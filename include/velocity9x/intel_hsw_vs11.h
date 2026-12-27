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

struct v9x_hsw_vs11_options {
    v9x_u8 texture_from[4];
    v9x_u8 fog;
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
};

/* The VUE slots the clip distances take, when options->clip. */
#define V9X_HSW_VS11_CLIP_SLOTS ((v9x_u8)2u)

struct v9x_hsw_vs11_kernel {
    v9x_u32 dwords;
    v9x_u8 constant_grfs;   /* at least 1 */
    v9x_u8 constants;       /* vec4s pushed, c0 up */
    v9x_u8 inputs;          /* at least 1 */
    v9x_u8 outputs;         /* V9X_HSW_VS11_OUTPUTS or _OUTPUTS_WIDE */
};

/*
 * Build the kernel into out (capacity dwords; null to measure). Each
 * instruction is stored as four whole words. UNSUPPORTED for a program
 * this compiler does not take; INSUFFICIENT_MEMORY when it does not fit.
 */
v9x_status v9x_intel_hsw_vs11_build(const V9X_VS11_PROGRAM *program,
                                    const struct v9x_hsw_vs11_options *options,
                                    v9x_u32 *out, v9x_u32 capacity,
                                    struct v9x_hsw_vs11_kernel *kernel);

#endif
