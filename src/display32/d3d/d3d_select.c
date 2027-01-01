#include "d3d_select.h"
#include "velocity9x/engine_abi.h"

v9x_u32 v9x_d3d_select_engine(int valid, v9x_u32 engine_type,
                              v9x_u32 engine_caps)
{
    /*
     * Mode first, chip second: the software engine is asked for by
     * capability, so a card with an S3D unit can still be given the
     * rasterizer, and a chip with no engine can have it at all.
     */
    if ((engine_caps & V9X_DD_ENGINE_CAP_D3D_SOFTWARE) != 0ul) {
        return V9X_D3D_SELECT_SOFTWARE;
    }
    if (!valid) {
        return V9X_D3D_SELECT_NONE;
    }

    /*
     * Only types with an engine in this binary. S3_TRIO64 has no S3D core
     * and selects nothing rather than inheriting another chip's caps. The
     * Mach64 engine is present but dormant: no ATI chip stamps its type.
     * The Rage II class has the Mach64 2D engine but no setup engine, so it
     * has its own (d3d_rage2.c) and never reaches d3d_mach64.c.
     */
    switch (engine_type) {
    case V9X_DD_ENGINE_TYPE_S3_VIRGE_DX:
        return V9X_D3D_SELECT_VIRGE;
    case V9X_DD_ENGINE_TYPE_INTEL_GEN3:
        /* The GM965 and Ironlake share the type for their ring and
         * blitter; their 3D engine is Gen4's, and only with CAP_D3D, as
         * Haswell's. */
        if ((engine_caps & V9X_DD_ENGINE_CAPS_I9XX_G4_3D) != 0ul) {
            if ((engine_caps & V9X_DD_ENGINE_CAP_D3D) == 0ul) {
                return V9X_D3D_SELECT_NONE;
            }
            return V9X_D3D_SELECT_GEN4;
        }
        return V9X_D3D_SELECT_GEN3;
    case V9X_DD_ENGINE_TYPE_ATI_MACH64:
        return V9X_D3D_SELECT_MACH64;
    case V9X_DD_ENGINE_TYPE_ATI_RAGE2:
        return V9X_D3D_SELECT_RAGE2;
    case V9X_DD_ENGINE_TYPE_SIS_6326:
        return V9X_D3D_SELECT_SIS6326;
    case V9X_DD_ENGINE_TYPE_MGA:
        /* One type for the family. The 2064W has no texture engine and its
         * hook stamps no CAP_D3D. The 2164W's stamps MGA_DEPTH32 beside it;
         * the Mystique's, with a 16-bit Z buffer only, does not. */
        if ((engine_caps & V9X_DD_ENGINE_CAP_D3D) == 0ul) {
            return V9X_D3D_SELECT_NONE;
        }
        if ((engine_caps & V9X_DD_ENGINE_CAP_MGA_DEPTH32) == 0ul) {
            return V9X_D3D_SELECT_MGA16;
        }
        return V9X_D3D_SELECT_MGA;
    case V9X_DD_ENGINE_TYPE_TDFX:
        /* The VSA-100: its hook stamps CAP_D3D beside the 2D engine, and a
         * build without the 3D engine selects nothing. */
        if ((engine_caps & V9X_DD_ENGINE_CAP_D3D) == 0ul) {
            return V9X_D3D_SELECT_NONE;
        }
        return V9X_D3D_SELECT_TDFX;
    case V9X_DD_ENGINE_TYPE_INTEL_GEN75:
        /* Haswell: hsw_hw16.c stamps CAP_D3D only when the mini-VDD opened
         * the render ring beside the blitter's. */
        if ((engine_caps & V9X_DD_ENGINE_CAP_D3D) == 0ul) {
            return V9X_D3D_SELECT_NONE;
        }
        /* Ivy Bridge runs the same builders with its own table: two
         * stages in one pass stopped the HD 4000 in 3DMark 2000's Game 1
         * (W9QI75E0, 2026-11-06), one stage did not. */
        /* Sandy Bridge carries Ivy Bridge's plane bit as well, so its own
         * is asked first. */
        if ((engine_caps & V9X_DD_ENGINE_CAP_GEN6_SNB) != 0ul) {
            return V9X_D3D_SELECT_GEN6;
        }
        if ((engine_caps & V9X_DD_ENGINE_CAP_GEN7_IVB) != 0ul) {
            return V9X_D3D_SELECT_GEN7;
        }
        return V9X_D3D_SELECT_GEN75;
    case V9X_DD_ENGINE_TYPE_ATI_RAGE128:
        /* The Rage 128: rage128_hw16.c stamps CAP_D3D beside the 2D
         * engine; without it the type selects nothing. */
        if ((engine_caps & V9X_DD_ENGINE_CAP_D3D) == 0ul) {
            return V9X_D3D_SELECT_NONE;
        }
        return V9X_D3D_SELECT_R128;
    case V9X_DD_ENGINE_TYPE_ATI_EVERGREEN:
        /* The HD 5450: cedar_hw16.c stamps CAP_D3D only when the
         * mini-VDD mapped the window the CP's ring, shaders and vertices
         * live in; without it the DMA engine serves DirectDraw alone. */
        if ((engine_caps & V9X_DD_ENGINE_CAP_D3D) == 0ul) {
            return V9X_D3D_SELECT_NONE;
        }
        if ((engine_caps & V9X_DD_ENGINE_CAP_EG_TRINITY) != 0ul) {
            return V9X_D3D_SELECT_EVERGREEN_TRINITY;
        }
        return V9X_D3D_SELECT_EVERGREEN;
    case V9X_DD_ENGINE_TYPE_ATI_VI:
        /* The R7E: carrizo_hw16.c stamps CAP_D3D only when the mini-VDD
         * mapped the window the CP's ring, shaders and vertices share with
         * SDMA's ring; without it SDMA serves DirectDraw alone. */
        if ((engine_caps & V9X_DD_ENGINE_CAP_D3D) == 0ul) {
            return V9X_D3D_SELECT_NONE;
        }
        if ((engine_caps & V9X_DD_ENGINE_CAP_VI_OLAND) != 0ul) {
            return V9X_D3D_SELECT_VI_OLAND;
        }
        /* Mullins (GCN 2): the Oland's DirectX 9 set without hardware
         * vertex processing (d3d_vi.c). */
        if ((engine_caps & V9X_DD_ENGINE_CAP_VI_MULLINS) != 0ul) {
            return V9X_D3D_SELECT_VI;
        }
        return V9X_D3D_SELECT_VI_CARRIZO;
    case V9X_DD_ENGINE_TYPE_ATI_SOC15:
        /* The Cezanne: the VI device in its GFX9 mode (d3d_vi.c, vi_cp.c
         * over eng_soc15.c's CP) under its own limits, once
         * cezanne_engine16.c stamps CAP_D3D; without it SDMA and DCN
         * serve DirectDraw alone. */
        if ((engine_caps & V9X_DD_ENGINE_CAP_D3D) == 0ul) {
            return V9X_D3D_SELECT_NONE;
        }
        return V9X_D3D_SELECT_VI_GFX9;
    case V9X_DD_ENGINE_TYPE_NV3:
        /* The RIVA 128: riva128_hw16.c stamps CAP_D3D beside the 2D
         * engine; without it the type selects nothing. */
        if ((engine_caps & V9X_DD_ENGINE_CAP_D3D) == 0ul) {
            return V9X_D3D_SELECT_NONE;
        }
        return V9X_D3D_SELECT_NV3;
    case V9X_DD_ENGINE_TYPE_ATI_RS690:
        /* The X1200 IGP: rs690_hw16.c stamps CAP_D3D beside the 2D
         * engine; without it the type selects nothing. */
        if ((engine_caps & V9X_DD_ENGINE_CAP_D3D) == 0ul) {
            return V9X_D3D_SELECT_NONE;
        }
        return V9X_D3D_SELECT_RS690;
    case V9X_DD_ENGINE_TYPE_ATI_RV515:
        /* The X1300: the X1200's Direct3D engine, which builds its state
         * through rv515_3d.c for this type; rv515_engine16.c stamps
         * CAP_D3D beside the 2D engine. Its own limits keep Z16 and one
         * texture stage. */
        if ((engine_caps & V9X_DD_ENGINE_CAP_D3D) == 0ul) {
            return V9X_D3D_SELECT_NONE;
        }
        return V9X_D3D_SELECT_RS690_X1300;
    case V9X_DD_ENGINE_TYPE_ATI_RV380:
        /* The X600: the same engine with the X1200's own state and the
         * X1300's mip rows, under limits of its own that start surfaces on
         * 32 bytes (d3d_rs690.c); rv380_hw16.c stamps CAP_D3D. */
        if ((engine_caps & V9X_DD_ENGINE_CAP_D3D) == 0ul) {
            return V9X_D3D_SELECT_NONE;
        }
        return V9X_D3D_SELECT_RS690_X600;
    case V9X_DD_ENGINE_TYPE_ATI_R600:
        /* The HD 2600 XT: cedar_hw16.c stamps CAP_D3D only when the
         * mini-VDD mapped the window the CP's ring, shaders and vertices
         * share with the DMA ring; without it DMA serves DirectDraw alone. */
        if ((engine_caps & V9X_DD_ENGINE_CAP_D3D) == 0ul) {
            return V9X_D3D_SELECT_NONE;
        }
        return V9X_D3D_SELECT_R600;
    case V9X_DD_ENGINE_TYPE_NV50:
        /* The GT218: gt218_hw16.c stamps CAP_D3D beside the 2D engine,
         * whose channel the Tesla 3D engine shares (d3d_nv50.c); without
         * it the type selects nothing. */
        if ((engine_caps & V9X_DD_ENGINE_CAP_D3D) == 0ul) {
            return V9X_D3D_SELECT_NONE;
        }
        return V9X_D3D_SELECT_NV50;
    case V9X_DD_ENGINE_TYPE_GA102:
        /* The RTX 3080: ga102_hw16.c stamps CAP_D3D beside the copy engine,
         * and the HAL takes it back when NVIDIA's files are not there
         * (dd16.c, caps_withheld). */
        if ((engine_caps & V9X_DD_ENGINE_CAP_D3D) == 0ul) {
            return V9X_D3D_SELECT_NONE;
        }
        return V9X_D3D_SELECT_GA102;
    case V9X_DD_ENGINE_TYPE_GF100:
        /* The GT 630: gf108_hw16.c stamps CAP_D3D beside the 2D engine,
         * whose channel this shares; the HAL takes it back where the card
         * has too little memory (caps_withheld). */
        if ((engine_caps & V9X_DD_ENGINE_CAP_D3D) == 0ul) {
            return V9X_D3D_SELECT_NONE;
        }
        return V9X_D3D_SELECT_GF108;
    case V9X_DD_ENGINE_TYPE_ATI_RV280:
        /* The Radeon 9250: rv280_hw16.c stamps CAP_D3D beside the 2D
         * engine; without it the type selects nothing. */
        if ((engine_caps & V9X_DD_ENGINE_CAP_D3D) == 0ul) {
            return V9X_D3D_SELECT_NONE;
        }
        return V9X_D3D_SELECT_RV280;
    case V9X_DD_ENGINE_TYPE_NV34:
        /* The FX 5200: nv34_hw16.c stamps CAP_D3D beside the 2D engine,
         * whose channel the Rankine 3D engine shares (d3d_nv34.c);
         * without it the type selects nothing. */
        if ((engine_caps & V9X_DD_ENGINE_CAP_D3D) == 0ul) {
            return V9X_D3D_SELECT_NONE;
        }
        return V9X_D3D_SELECT_NV34;
    case V9X_DD_ENGINE_TYPE_VM_SVGA3D:
        /* VMware's SVGA3D: vm_hw16.c stamps CAP_D3D with the type; the
         * user's setting takes it away and leaves nothing selected. */
        if ((engine_caps & V9X_DD_ENGINE_CAP_D3D) == 0ul) {
            return V9X_D3D_SELECT_NONE;
        }
        return V9X_D3D_SELECT_SVGA3D;
    default:
        return V9X_D3D_SELECT_NONE;
    }
}
