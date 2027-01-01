#include <stdio.h>

#include "velocity9x/engine_abi.h"
#include "../../src/display32/d3d/d3d_select.h"

static unsigned int failures = 0u;
#define CHECK(e) do { if (!(e)) { \
    printf("FAIL %s:%u: %s\n", __FILE__, (unsigned int)__LINE__, #e); \
    ++failures; } } while (0)

struct select_case {
    int valid;
    v9x_u32 type;
    v9x_u32 caps;
    v9x_u32 expected;
};

static void test_every_engine_type(void)
{
    static const struct select_case cases[] = {
        /* A valid descriptor selects the chip's own engine or none. */
        { 1, V9X_DD_ENGINE_TYPE_NONE, V9X_DD_ENGINE_CAP_D3D,
          V9X_D3D_SELECT_NONE },
        { 1, V9X_DD_ENGINE_TYPE_S3_VIRGE_DX, V9X_DD_ENGINE_CAP_D3D,
          V9X_D3D_SELECT_VIRGE },
        { 1, V9X_DD_ENGINE_TYPE_S3_TRIO64, V9X_DD_ENGINE_CAP_D3D,
          V9X_D3D_SELECT_NONE },
        { 1, V9X_DD_ENGINE_TYPE_INTEL_GEN3, V9X_DD_ENGINE_CAP_D3D,
          V9X_D3D_SELECT_GEN3 },
        /* Mach64 selects its own engine, never another chip's. */
        { 1, V9X_DD_ENGINE_TYPE_ATI_MACH64, V9X_DD_ENGINE_CAP_D3D,
          V9X_D3D_SELECT_MACH64 },
        { 0, V9X_DD_ENGINE_TYPE_ATI_MACH64, V9X_DD_ENGINE_CAP_D3D,
          V9X_D3D_SELECT_NONE },
        /* The Rage II class has the Mach64 2D engine but no setup engine:
         * it selects its own CPU-setup engine, never d3d_mach64.c. */
        { 1, V9X_DD_ENGINE_TYPE_ATI_RAGE2, V9X_DD_ENGINE_CAP_D3D,
          V9X_D3D_SELECT_RAGE2 },
        { 1, V9X_DD_ENGINE_TYPE_ATI_RAGE2,
          V9X_DD_ENGINE_CAP_SOLID_FILL | V9X_DD_ENGINE_CAP_SCREEN_COPY,
          V9X_D3D_SELECT_RAGE2 },
        { 0, V9X_DD_ENGINE_TYPE_ATI_RAGE2, V9X_DD_ENGINE_CAP_D3D,
          V9X_D3D_SELECT_NONE },
        { 1, V9X_DD_ENGINE_TYPE_ATI_RAGE2, V9X_DD_ENGINE_CAP_D3D_SOFTWARE,
          V9X_D3D_SELECT_SOFTWARE },
        /* The SiS 6326's engine is d3d_sis6326.c; an invalid descriptor
         * selects nothing, and software still wins. */
        { 1, V9X_DD_ENGINE_TYPE_SIS_6326, V9X_DD_ENGINE_CAP_D3D,
          V9X_D3D_SELECT_SIS6326 },
        { 1, V9X_DD_ENGINE_TYPE_SIS_6326,
          V9X_DD_ENGINE_CAP_SOLID_FILL | V9X_DD_ENGINE_CAP_SCREEN_COPY,
          V9X_D3D_SELECT_SIS6326 },
        { 0, V9X_DD_ENGINE_TYPE_SIS_6326, V9X_DD_ENGINE_CAP_D3D,
          V9X_D3D_SELECT_NONE },
        { 1, V9X_DD_ENGINE_TYPE_SIS_6326, V9X_DD_ENGINE_CAP_D3D_SOFTWARE,
          V9X_D3D_SELECT_SOFTWARE },
        /* One MGA type for the family: the 2064W has a 2D engine and no 3D
         * one, so the type selects d3d_mga.c only with the D3D cap. The
         * 2164W's hook stamps MGA_DEPTH32 beside it and gets the 32-bit Z
         * record; the Mystique's does not and gets Z16 only. */
        { 1, V9X_DD_ENGINE_TYPE_MGA,
          V9X_DD_ENGINE_CAP_SOLID_FILL | V9X_DD_ENGINE_CAP_SCREEN_COPY,
          V9X_D3D_SELECT_NONE },
        { 1, V9X_DD_ENGINE_TYPE_MGA,
          V9X_DD_ENGINE_CAP_SOLID_FILL | V9X_DD_ENGINE_CAP_D3D |
              V9X_DD_ENGINE_CAP_MGA_DEPTH32,
          V9X_D3D_SELECT_MGA },
        { 1, V9X_DD_ENGINE_TYPE_MGA,
          V9X_DD_ENGINE_CAP_SOLID_FILL | V9X_DD_ENGINE_CAP_D3D,
          V9X_D3D_SELECT_MGA16 },
        { 1, V9X_DD_ENGINE_TYPE_MGA, V9X_DD_ENGINE_CAP_MGA_DEPTH32,
          V9X_D3D_SELECT_NONE },
        { 0, V9X_DD_ENGINE_TYPE_MGA, V9X_DD_ENGINE_CAP_D3D,
          V9X_D3D_SELECT_NONE },
        { 1, V9X_DD_ENGINE_TYPE_MGA, V9X_DD_ENGINE_CAP_D3D_SOFTWARE,
          V9X_D3D_SELECT_SOFTWARE },
        /* The VSA-100 selects d3d_tdfx.c only with the D3D cap its hook
         * stamps, as the MGA does; invalid selects nothing, and software
         * still wins. */
        { 1, V9X_DD_ENGINE_TYPE_TDFX,
          V9X_DD_ENGINE_CAP_SOLID_FILL | V9X_DD_ENGINE_CAP_SCREEN_COPY,
          V9X_D3D_SELECT_NONE },
        { 1, V9X_DD_ENGINE_TYPE_TDFX,
          V9X_DD_ENGINE_CAP_SOLID_FILL | V9X_DD_ENGINE_CAP_D3D,
          V9X_D3D_SELECT_TDFX },
        { 0, V9X_DD_ENGINE_TYPE_TDFX, V9X_DD_ENGINE_CAP_D3D,
          V9X_D3D_SELECT_NONE },
        { 1, V9X_DD_ENGINE_TYPE_TDFX, V9X_DD_ENGINE_CAP_D3D_SOFTWARE,
          V9X_D3D_SELECT_SOFTWARE },
        /* Haswell: the blitter alone selects nothing; the render ring's
         * CAP_D3D selects the Gen7.5 engine; software still wins. */
        { 1, V9X_DD_ENGINE_TYPE_INTEL_GEN75,
          V9X_DD_ENGINE_CAP_SOLID_FILL | V9X_DD_ENGINE_CAP_SCREEN_COPY,
          V9X_D3D_SELECT_NONE },
        { 1, V9X_DD_ENGINE_TYPE_INTEL_GEN75, V9X_DD_ENGINE_CAP_D3D,
          V9X_D3D_SELECT_GEN75 },
        { 0, V9X_DD_ENGINE_TYPE_INTEL_GEN75, V9X_DD_ENGINE_CAP_D3D,
          V9X_D3D_SELECT_NONE },
        { 1, V9X_DD_ENGINE_TYPE_INTEL_GEN75, V9X_DD_ENGINE_CAP_D3D_SOFTWARE,
          V9X_D3D_SELECT_SOFTWARE },
        /* Ivy Bridge on the same engine: its identity bit selects its own
         * table (one texture stage), only with CAP_D3D; software wins. */
        { 1, V9X_DD_ENGINE_TYPE_INTEL_GEN75,
          V9X_DD_ENGINE_CAP_D3D | V9X_DD_ENGINE_CAP_GEN7_IVB,
          V9X_D3D_SELECT_GEN7 },
        { 1, V9X_DD_ENGINE_TYPE_INTEL_GEN75, V9X_DD_ENGINE_CAP_GEN7_IVB,
          V9X_D3D_SELECT_NONE },
        { 1, V9X_DD_ENGINE_TYPE_INTEL_GEN75,
          V9X_DD_ENGINE_CAP_D3D_SOFTWARE | V9X_DD_ENGINE_CAP_GEN7_IVB,
          V9X_D3D_SELECT_SOFTWARE },
        /* Sandy Bridge carries the Ivy Bridge plane bit too; its own bit
         * selects the Gen6 table, only with CAP_D3D. */
        { 1, V9X_DD_ENGINE_TYPE_INTEL_GEN75,
          V9X_DD_ENGINE_CAP_D3D | V9X_DD_ENGINE_CAP_GEN7_IVB |
              V9X_DD_ENGINE_CAP_GEN6_SNB,
          V9X_D3D_SELECT_GEN6 },
        { 1, V9X_DD_ENGINE_TYPE_INTEL_GEN75,
          V9X_DD_ENGINE_CAP_GEN7_IVB | V9X_DD_ENGINE_CAP_GEN6_SNB,
          V9X_D3D_SELECT_NONE },
        /* The Rage 128: the 2D engine alone selects nothing; CAP_D3D
         * selects the CCE engine; software still wins. */
        { 1, V9X_DD_ENGINE_TYPE_ATI_RAGE128,
          V9X_DD_ENGINE_CAP_SOLID_FILL | V9X_DD_ENGINE_CAP_SCREEN_COPY,
          V9X_D3D_SELECT_NONE },
        { 1, V9X_DD_ENGINE_TYPE_ATI_RAGE128, V9X_DD_ENGINE_CAP_D3D,
          V9X_D3D_SELECT_R128 },
        { 0, V9X_DD_ENGINE_TYPE_ATI_RAGE128, V9X_DD_ENGINE_CAP_D3D,
          V9X_D3D_SELECT_NONE },
        { 1, V9X_DD_ENGINE_TYPE_ATI_RAGE128, V9X_DD_ENGINE_CAP_D3D_SOFTWARE,
          V9X_D3D_SELECT_SOFTWARE },
        /* Evergreen: the DMA engine alone selects nothing; CAP_D3D, the
         * 3D window mapped, selects the CP engine; software still wins. */
        { 1, V9X_DD_ENGINE_TYPE_ATI_EVERGREEN,
          V9X_DD_ENGINE_CAP_SOLID_FILL | V9X_DD_ENGINE_CAP_SCREEN_COPY,
          V9X_D3D_SELECT_NONE },
        { 1, V9X_DD_ENGINE_TYPE_ATI_EVERGREEN, V9X_DD_ENGINE_CAP_D3D,
          V9X_D3D_SELECT_EVERGREEN },
        { 1, V9X_DD_ENGINE_TYPE_ATI_EVERGREEN,
          V9X_DD_ENGINE_CAP_D3D | V9X_DD_ENGINE_CAP_EG_JUNIPER,
          V9X_D3D_SELECT_EVERGREEN },
        { 1, V9X_DD_ENGINE_TYPE_ATI_EVERGREEN,
          V9X_DD_ENGINE_CAP_D3D | V9X_DD_ENGINE_CAP_EG_TRINITY,
          V9X_D3D_SELECT_EVERGREEN_TRINITY },
        { 0, V9X_DD_ENGINE_TYPE_ATI_EVERGREEN, V9X_DD_ENGINE_CAP_D3D,
          V9X_D3D_SELECT_NONE },
        { 1, V9X_DD_ENGINE_TYPE_ATI_EVERGREEN,
          V9X_DD_ENGINE_CAP_D3D_SOFTWARE, V9X_D3D_SELECT_SOFTWARE },
        /* Carrizo: SDMA alone selects nothing; CAP_D3D, the window the CP
         * shares mapped, selects the CP engine; software still wins. */
        { 1, V9X_DD_ENGINE_TYPE_ATI_VI,
          V9X_DD_ENGINE_CAP_SOLID_FILL | V9X_DD_ENGINE_CAP_SCREEN_COPY,
          V9X_D3D_SELECT_NONE },
        { 1, V9X_DD_ENGINE_TYPE_ATI_VI, V9X_DD_ENGINE_CAP_D3D,
          V9X_D3D_SELECT_VI_CARRIZO },
        /* Mullins: the plain VI device, named by its identity bit. */
        { 1, V9X_DD_ENGINE_TYPE_ATI_VI,
          V9X_DD_ENGINE_CAP_D3D | V9X_DD_ENGINE_CAP_VI_MULLINS,
          V9X_D3D_SELECT_VI },
        /* The Oland: its own limits, two stages. */
        { 1, V9X_DD_ENGINE_TYPE_ATI_VI,
          V9X_DD_ENGINE_CAP_D3D | V9X_DD_ENGINE_CAP_VI_OLAND,
          V9X_D3D_SELECT_VI_OLAND },
        { 0, V9X_DD_ENGINE_TYPE_ATI_VI, V9X_DD_ENGINE_CAP_D3D,
          V9X_D3D_SELECT_NONE },
        { 1, V9X_DD_ENGINE_TYPE_ATI_VI, V9X_DD_ENGINE_CAP_D3D_SOFTWARE,
          V9X_D3D_SELECT_SOFTWARE },
        /* The Cezanne: SDMA and flips alone select nothing; CAP_D3D, the
         * CP left running, selects the VI device's GFX9 table; software
         * still wins. */
        { 1, V9X_DD_ENGINE_TYPE_ATI_SOC15,
          V9X_DD_ENGINE_CAP_SOLID_FILL | V9X_DD_ENGINE_CAP_SCREEN_COPY |
              V9X_DD_ENGINE_CAP_FLIP,
          V9X_D3D_SELECT_NONE },
        { 1, V9X_DD_ENGINE_TYPE_ATI_SOC15, V9X_DD_ENGINE_CAP_D3D,
          V9X_D3D_SELECT_VI_GFX9 },
        { 0, V9X_DD_ENGINE_TYPE_ATI_SOC15, V9X_DD_ENGINE_CAP_D3D,
          V9X_D3D_SELECT_NONE },
        { 1, V9X_DD_ENGINE_TYPE_ATI_SOC15, V9X_DD_ENGINE_CAP_D3D_SOFTWARE,
          V9X_D3D_SELECT_SOFTWARE },
        /* The RIVA 128: the 2D engine alone selects nothing; CAP_D3D
         * selects the D3D object's engine; software still wins. */
        { 1, V9X_DD_ENGINE_TYPE_NV3,
          V9X_DD_ENGINE_CAP_SOLID_FILL | V9X_DD_ENGINE_CAP_SCREEN_COPY,
          V9X_D3D_SELECT_NONE },
        { 1, V9X_DD_ENGINE_TYPE_NV3, V9X_DD_ENGINE_CAP_D3D,
          V9X_D3D_SELECT_NV3 },
        { 0, V9X_DD_ENGINE_TYPE_NV3, V9X_DD_ENGINE_CAP_D3D,
          V9X_D3D_SELECT_NONE },
        { 1, V9X_DD_ENGINE_TYPE_NV3, V9X_DD_ENGINE_CAP_D3D_SOFTWARE,
          V9X_D3D_SELECT_SOFTWARE },
        /* The FX 5200: the 2D engine alone selects nothing; CAP_D3D
         * selects the Rankine 3D engine (d3d_nv34.c); software still
         * wins. */
        { 1, V9X_DD_ENGINE_TYPE_NV34,
          V9X_DD_ENGINE_CAP_SOLID_FILL | V9X_DD_ENGINE_CAP_SCREEN_COPY,
          V9X_D3D_SELECT_NONE },
        { 1, V9X_DD_ENGINE_TYPE_NV34, V9X_DD_ENGINE_CAP_D3D,
          V9X_D3D_SELECT_NV34 },
        { 0, V9X_DD_ENGINE_TYPE_NV34, V9X_DD_ENGINE_CAP_D3D,
          V9X_D3D_SELECT_NONE },
        { 1, V9X_DD_ENGINE_TYPE_NV34, V9X_DD_ENGINE_CAP_D3D_SOFTWARE,
          V9X_D3D_SELECT_SOFTWARE },
        /* VMware's SVGA3D, and the user's choice of none or software. */
        { 1, V9X_DD_ENGINE_TYPE_VM_SVGA3D, V9X_DD_ENGINE_CAP_D3D,
          V9X_D3D_SELECT_SVGA3D },
        { 1, V9X_DD_ENGINE_TYPE_VM_SVGA3D, 0ul, V9X_D3D_SELECT_NONE },
        { 1, V9X_DD_ENGINE_TYPE_VM_SVGA3D, V9X_DD_ENGINE_CAP_D3D_SOFTWARE,
          V9X_D3D_SELECT_SOFTWARE },
        /* The GT218: the 2D engine alone selects nothing; CAP_D3D selects
         * the Tesla 3D engine (d3d_nv50.c); software still wins. */
        { 1, V9X_DD_ENGINE_TYPE_NV50,
          V9X_DD_ENGINE_CAP_SOLID_FILL | V9X_DD_ENGINE_CAP_SCREEN_COPY,
          V9X_D3D_SELECT_NONE },
        { 1, V9X_DD_ENGINE_TYPE_NV50, V9X_DD_ENGINE_CAP_D3D,
          V9X_D3D_SELECT_NV50 },
        { 0, V9X_DD_ENGINE_TYPE_NV50, V9X_DD_ENGINE_CAP_D3D,
          V9X_D3D_SELECT_NONE },
        { 1, V9X_DD_ENGINE_TYPE_NV50, V9X_DD_ENGINE_CAP_D3D_SOFTWARE,
          V9X_D3D_SELECT_SOFTWARE },
        /* The RTX 3080, on the GT218's terms. */
        { 1, V9X_DD_ENGINE_TYPE_GA102,
          V9X_DD_ENGINE_CAP_SOLID_FILL | V9X_DD_ENGINE_CAP_SCREEN_COPY,
          V9X_D3D_SELECT_NONE },
        { 1, V9X_DD_ENGINE_TYPE_GA102, V9X_DD_ENGINE_CAP_D3D,
          V9X_D3D_SELECT_GA102 },
        { 0, V9X_DD_ENGINE_TYPE_GA102, V9X_DD_ENGINE_CAP_D3D,
          V9X_D3D_SELECT_NONE },
        { 1, V9X_DD_ENGINE_TYPE_GA102, V9X_DD_ENGINE_CAP_D3D_SOFTWARE,
          V9X_D3D_SELECT_SOFTWARE },
        /* The GT 630, likewise. */
        { 1, V9X_DD_ENGINE_TYPE_GF100, V9X_DD_ENGINE_CAP_FLIP,
          V9X_D3D_SELECT_NONE },
        { 1, V9X_DD_ENGINE_TYPE_GF100, V9X_DD_ENGINE_CAP_D3D,
          V9X_D3D_SELECT_GF108 },
        { 0, V9X_DD_ENGINE_TYPE_GF100, V9X_DD_ENGINE_CAP_D3D,
          V9X_D3D_SELECT_NONE },
        { 1, V9X_DD_ENGINE_TYPE_GF100, V9X_DD_ENGINE_CAP_D3D_SOFTWARE,
          V9X_D3D_SELECT_SOFTWARE },
        /* The RS690: the 2D engine alone selects nothing; CAP_D3D selects
         * the register-write 3D engine; software still wins. */
        { 1, V9X_DD_ENGINE_TYPE_ATI_RS690,
          V9X_DD_ENGINE_CAP_SOLID_FILL | V9X_DD_ENGINE_CAP_SCREEN_COPY,
          V9X_D3D_SELECT_NONE },
        { 1, V9X_DD_ENGINE_TYPE_ATI_RS690, V9X_DD_ENGINE_CAP_D3D,
          V9X_D3D_SELECT_RS690 },
        { 0, V9X_DD_ENGINE_TYPE_ATI_RS690, V9X_DD_ENGINE_CAP_D3D,
          V9X_D3D_SELECT_NONE },
        { 1, V9X_DD_ENGINE_TYPE_ATI_RS690, V9X_DD_ENGINE_CAP_D3D_SOFTWARE,
          V9X_D3D_SELECT_SOFTWARE },
        /* The HD 2600 XT: the DMA engine alone selects nothing; CAP_D3D,
         * the window the CP shares with the DMA ring mapped, selects the
         * CP engine; software still wins. */
        { 1, V9X_DD_ENGINE_TYPE_ATI_R600,
          V9X_DD_ENGINE_CAP_SOLID_FILL | V9X_DD_ENGINE_CAP_SCREEN_COPY,
          V9X_D3D_SELECT_NONE },
        { 1, V9X_DD_ENGINE_TYPE_ATI_R600, V9X_DD_ENGINE_CAP_D3D,
          V9X_D3D_SELECT_R600 },
        { 0, V9X_DD_ENGINE_TYPE_ATI_R600, V9X_DD_ENGINE_CAP_D3D,
          V9X_D3D_SELECT_NONE },
        { 1, V9X_DD_ENGINE_TYPE_ATI_R600, V9X_DD_ENGINE_CAP_D3D_SOFTWARE,
          V9X_D3D_SELECT_SOFTWARE },
        /* The Radeon 9250: the 2D engine alone selects nothing; CAP_D3D
         * selects the register-write R200 engine; software still wins. */
        { 1, V9X_DD_ENGINE_TYPE_ATI_RV280,
          V9X_DD_ENGINE_CAP_SOLID_FILL | V9X_DD_ENGINE_CAP_SCREEN_COPY,
          V9X_D3D_SELECT_NONE },
        { 1, V9X_DD_ENGINE_TYPE_ATI_RV280, V9X_DD_ENGINE_CAP_D3D,
          V9X_D3D_SELECT_RV280 },
        { 0, V9X_DD_ENGINE_TYPE_ATI_RV280, V9X_DD_ENGINE_CAP_D3D,
          V9X_D3D_SELECT_NONE },
        { 1, V9X_DD_ENGINE_TYPE_ATI_RV280, V9X_DD_ENGINE_CAP_D3D_SOFTWARE,
          V9X_D3D_SELECT_SOFTWARE },
        /* The X1300: the X1200's register-write engine under its own
         * type; the 2D engine alone selects nothing; software still
         * wins. */
        { 1, V9X_DD_ENGINE_TYPE_ATI_RV515,
          V9X_DD_ENGINE_CAP_SOLID_FILL | V9X_DD_ENGINE_CAP_SCREEN_COPY,
          V9X_D3D_SELECT_NONE },
        { 1, V9X_DD_ENGINE_TYPE_ATI_RV515, V9X_DD_ENGINE_CAP_D3D,
          V9X_D3D_SELECT_RS690_X1300 },
        { 0, V9X_DD_ENGINE_TYPE_ATI_RV515, V9X_DD_ENGINE_CAP_D3D,
          V9X_D3D_SELECT_NONE },
        { 1, V9X_DD_ENGINE_TYPE_ATI_RV515, V9X_DD_ENGINE_CAP_D3D_SOFTWARE,
          V9X_D3D_SELECT_SOFTWARE },
        /* The X600: the X1200's register-write engine under its own
         * type and its own limits (Z24S8); the 2D engine alone selects
         * nothing; software still wins. */
        { 1, V9X_DD_ENGINE_TYPE_ATI_RV380,
          V9X_DD_ENGINE_CAP_SOLID_FILL | V9X_DD_ENGINE_CAP_SCREEN_COPY,
          V9X_D3D_SELECT_NONE },
        { 1, V9X_DD_ENGINE_TYPE_ATI_RV380, V9X_DD_ENGINE_CAP_D3D,
          V9X_D3D_SELECT_RS690_X600 },
        { 0, V9X_DD_ENGINE_TYPE_ATI_RV380, V9X_DD_ENGINE_CAP_D3D,
          V9X_D3D_SELECT_NONE },
        { 1, V9X_DD_ENGINE_TYPE_ATI_RV380, V9X_DD_ENGINE_CAP_D3D_SOFTWARE,
          V9X_D3D_SELECT_SOFTWARE },
        /* A type past every engine (18 became the X1300's, 19 the
         * FX 5200's, 20 the Cezanne's SOC15, 21 the X600's). */
        { 1, 22ul, V9X_DD_ENGINE_CAP_D3D, V9X_D3D_SELECT_NONE },
        { 1, 0xfffffffful, 0ul, V9X_D3D_SELECT_NONE },

        /* The publish-time case the old default got wrong: an unstamped
         * descriptor used to publish the ViRGE's caps. */
        { 0, V9X_DD_ENGINE_TYPE_NONE, 0ul, V9X_D3D_SELECT_NONE },
        { 0, V9X_DD_ENGINE_TYPE_S3_VIRGE_DX, V9X_DD_ENGINE_CAP_D3D,
          V9X_D3D_SELECT_NONE },
        { 0, V9X_DD_ENGINE_TYPE_INTEL_GEN3, V9X_DD_ENGINE_CAP_D3D,
          V9X_D3D_SELECT_NONE },

        /* Software is chosen by capability, before validity and type. */
        { 0, V9X_DD_ENGINE_TYPE_NONE, V9X_DD_ENGINE_CAP_D3D_SOFTWARE,
          V9X_D3D_SELECT_SOFTWARE },
        { 1, V9X_DD_ENGINE_TYPE_S3_VIRGE_DX,
          V9X_DD_ENGINE_CAP_D3D | V9X_DD_ENGINE_CAP_D3D_SOFTWARE,
          V9X_D3D_SELECT_SOFTWARE },
        { 1, V9X_DD_ENGINE_TYPE_ATI_MACH64, V9X_DD_ENGINE_CAP_D3D_SOFTWARE,
          V9X_D3D_SELECT_SOFTWARE },

        /* Mismatched caps and type: the type decides which engine; the
         * 16-bit side, not this selector, decides whether D3D is exposed. */
        { 1, V9X_DD_ENGINE_TYPE_S3_VIRGE_DX, 0ul, V9X_D3D_SELECT_VIRGE },
        { 1, V9X_DD_ENGINE_TYPE_INTEL_GEN3, V9X_DD_ENGINE_CAP_SOLID_FILL,
          V9X_D3D_SELECT_GEN3 },
        { 1, V9X_DD_ENGINE_TYPE_S3_TRIO64,
          V9X_DD_ENGINE_CAP_D3D | V9X_DD_ENGINE_CAP_S3D_TWO_PASS,
          V9X_D3D_SELECT_NONE }
    };
    unsigned int index;

    for (index = 0u; index < sizeof(cases) / sizeof(cases[0]); ++index) {
        CHECK(v9x_d3d_select_engine(cases[index].valid, cases[index].type,
                                    cases[index].caps) ==
              cases[index].expected);
    }
}

unsigned int v9x_run_d3d_select_tests(void)
{
    test_every_engine_type();
    return failures;
}
