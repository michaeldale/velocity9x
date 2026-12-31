/*
 * Chip-neutral Direct3D core for V9XHAL.DLL.
 *
 * Everything about this driver's Direct3D that is not about a particular
 * chip: the context pool, the texture handle table, render-state
 * bookkeeping, the software clipper, and the DDHAL entry points DDRAW calls.
 * The chip half is behind V9X_D3D_ENGINE_OPS in d3d_internal.h. This file
 * writes no hardware register and names no chip's register vocabulary, which
 * is the property the split exists to create; check-tree.ps1 asserts it rather
 * than leaving it to this comment.
 *
 * Split out of d3d_virge.c on 2026-08-29. The bodies here are the ones that
 * passed the DirectDraw/Direct3D probe before the split, moved unchanged;
 * what changed is where the ViRGE's own numbers come from, which is now
 * ops->limits rather than a literal in the routine.
 *
 * Nothing outside this file reaches into it. DriverInit calls v9x_d3d_publish
 * to fill the shared block's D3D fields and callback tables, and DDRAW then
 * calls the V9xD3d* entry points directly. Two gates keep a chip without an
 * S3D core out: the 16-bit side nulls lpD3D* and GetDriverInfo for any engine
 * whose engine_caps lack D3D, and v9x_d3d_engine() below resolves no engine
 * for one this file has no implementation for.
 */
#include "d3d_internal.h"
/* offsetof only: a header of macros, nothing the nodefaultlibs link must
 * find, for the layout assertions against the neutral core's vertex. */
#include <stddef.h>
#include "r3d/r3d.h"
#include "r3d/r3d_cull.h"
#include "r3d/r3d_runs.h"
#include "r3d/r3d_records.h"
#include "r3d/r3d_validate.h"
#include "velocity9x/r3d_abi.h"
#include "velocity9x/startup_logo.h"
#include "velocity9x/blt_mask.h"
#include "velocity9x/surface_range.h"
#include "velocity9x/texfmt.h"
/* V9X_PCI_DEVICE_TURKS_675D, for the Evergreen renderer name. */
#include "velocity9x/ati_mach64.h"
#include "velocity9x/nvidia.h"
#include "d3d_state.h"
#include "d3d_select.h"
#include "d3d_dp2.h"
#include "d3d_caps8.h"
#include "d3d_caps9.h"
#include "d3d_ps9.h"

/* d3d_caps9.h's host-built tail is V9X_D3DCAPS9's, field for field. */
typedef char v9x_d3d_assert_caps9_tail[
    sizeof(V9X_D3DCAPS9) == V9X_D3D_CAPS9_BYTES &&
    sizeof(V9X_D3DCAPS8) == V9X_D3D_CAPS9_TAIL_OFFSET &&
    sizeof(V9X_D3D_CAPS9_TAIL) ==
        V9X_D3D_CAPS9_BYTES - V9X_D3D_CAPS9_TAIL_OFFSET ? 1 : -1];
#include "d3d_dp2_ring.h"
#include "d3d_handles.h"
#include "d3d_sblock.h"
#include "d3d_soft_rows.h"
#include "d3d_soft_census.h"
#include "d3d_tnl.h"
#include "d3d_vp.h"
#include "d3d_vs9_funcs.h"
#include "d3d_stretch.h"
#include "d3d_ffvs.h"
#include "d3d_tnl_cpu.h"
#include "velocity9x/diag_identity.h"
#include "velocity9x/diag_log.h"
#include "velocity9x/diagpaths.h"


#if V9X_C3_SERVE_D3D_CALLBACKS2
static const BYTE v9x_guid_d3d_callbacks2[16] = {
    0xe1u, 0x84u, 0xa5u, 0x0bu, 0xb6u, 0x70u, 0xd0u, 0x11u,
    0x88u, 0x9du, 0x00u, 0xaau, 0x00u, 0xbbu, 0xb7u, 0x6au
};
#endif

/*
 * GUID_D3DExtendedCaps, transcribed from the Windows 98 DDK's DDRAWI.H:
 *   0x7de41f80, 0x9d93, 0x11d0, {0x89,0xab,0x00,0xa0,0xc9,0x05,0x41,0x29}
 *
 * Its Data1 is what the 2026-09-20 ViRGE run saw the runtime asking for and
 * being refused. Laid out little-endian, the way the guidInfo bytes arrive.
 */
static const BYTE v9x_guid_d3d_extended_caps[16] = {
    0x80u, 0x1fu, 0xe4u, 0x7du, 0x93u, 0x9du, 0xd0u, 0x11u,
    0x89u, 0xabu, 0x00u, 0xa0u, 0xc9u, 0x05u, 0x41u, 0x29u
};

/*
 * The two DDI 6 GUIDs, from the Windows SDK's ddrawi.h (the Windows 98 DDK
 * has neither):
 *   GUID_D3DCallbacks3  0xddf41230, 0xec0a, 0x11d0,
 *                       {0xa9,0xb6,0x00,0xaa,0x00,0xc0,0x99,0x3e}
 *   GUID_ZPixelFormats  0x93869880, 0x36cf, 0x11d1,
 *                       {0x9b,0x1b,0x00,0xaa,0x00,0xbb,0xb8,0xae}
 * Both Data1 values are in the GUID table of the Rage XL's DxDiag run
 * (2026-10-06), asked for and declined.
 */
static const BYTE v9x_guid_d3d_callbacks3[16] = {
    0x30u, 0x12u, 0xf4u, 0xddu, 0x0au, 0xecu, 0xd0u, 0x11u,
    0xa9u, 0xb6u, 0x00u, 0xaau, 0x00u, 0xc0u, 0x99u, 0x3eu
};

static const BYTE v9x_guid_z_pixel_formats[16] = {
    0x80u, 0x98u, 0x86u, 0x93u, 0xcfu, 0x36u, 0xd1u, 0x11u,
    0x9bu, 0x1bu, 0x00u, 0xaau, 0x00u, 0xbbu, 0xb8u, 0xaeu
};

/*
 * GUID_D3DParseUnknownCommandCallback, ddrawi.h:
 *   0x2e04ffa0, 0x98e4, 0x11d1, {0x8c,0xe1,0x00,0xa0,0xc9,0x06,0x29,0xa8}
 *
 * NOT optional on this runtime, whatever the documentation implies. Read
 * out of Windows 98's DDRAW.DLL (4.09.0000.0904, the DirectX 9.0c runtime)
 * on 2026-10-06: when the global data carries D3DDEVCAPS_DRAWPRIMITIVES2,
 * the code after the GUID_D3DCallbacks3 query requires that table to pass
 * its flag/pointer check, requires DrawPrimitives2 AND
 * ValidateTextureStageState non-null, and then offers its parser through
 * this GUID and requires DDHAL_DRIVER_HANDLED with DD_OK. Any failure skips
 * the rest of the driver's setup, and DirectDraw runs the device without
 * its HAL: "DDraw Status: Not Available" in DxDiag, which is what four
 * builds did before the code was read
 * (docs\probe\a8u4i5-rage-xl-pci-2026-10-06\README.md).
 */
static const BYTE v9x_guid_d3d_parse_unknown[16] = {
    0xa0u, 0xffu, 0x04u, 0x2eu, 0xe4u, 0x98u, 0xd1u, 0x11u,
    0x8cu, 0xe1u, 0x00u, 0xa0u, 0xc9u, 0x06u, 0x29u, 0xa8u
};

/*
 * GUID_DDMoreSurfaceCaps, ddrawi.h:
 *   0x3b8a0466, 0xf269, 0x11d1, {0x88,0x0b,0x00,0xc0,0x4f,0xd9,0x30,0xc5}
 *
 * DDMORESURFACECAPS: dwSize, ddsCapsMore (DDSCAPSEX, dwCaps2-4) - the
 * DDSCAPS2 bits video memory may have - then for each heap the extended
 * caps it may not hold and may hold only as an alternative (two DDSCAPSEX).
 * Without DDSCAPS2_CUBEMAP there, the Direct3D 8 runtime made a managed
 * cube in system memory and no copy in video memory: no CreateSurface and
 * no TEXBLT reached the driver (the 4570, boot 130, V9XPS.LOG).
 */
static const BYTE v9x_guid_more_surface_caps[16] = {
    0x66u, 0x04u, 0x8au, 0x3bu, 0x69u, 0xf2u, 0xd1u, 0x11u,
    0x88u, 0x0bu, 0x00u, 0xc0u, 0x4fu, 0xd9u, 0x30u, 0xc5u
};

/* At most two heaps: stolen memory, and the Gen3 texture pool when the
 * engine has one (dd16.c, vmiData.dwNumHeaps). The answer carries one
 * 24-byte record per published heap. */
#define V9X_DD_MORE_SURFACE_CAPS_HEAPS 2ul
#define V9X_DD_MORE_SURFACE_CAPS_BYTES \
    (16ul + 24ul * V9X_DD_MORE_SURFACE_CAPS_HEAPS)

/* GUID_Miscellaneous2Callbacks, ddrawi.h (di:127), DDI 7's:
 *   0x406b2f00, 0x3e5a, 0x11d1, {0xb6,0x40,0x00,0xaa,0x00,0xa1,0xf9,0x6a} */
static const BYTE v9x_guid_misc2_callbacks[16] = {
    0x00u, 0x2fu, 0x6bu, 0x40u, 0x5au, 0x3eu, 0xd1u, 0x11u,
    0xb6u, 0x40u, 0x00u, 0xaau, 0x00u, 0xa1u, 0xf9u, 0x6au
};

/* GUID_GetDriverInfo2, which is GUID_DDStereoMode (DDK d3dhal.h 1398;
 * ddrawi.h): 0xf828169c, 0xa8e8, 0x11d2,
 * {0xa1,0xf2,0x00,0xa0,0xc9,0x83,0xea,0xf6}. DDI 8's. */
static const BYTE v9x_guid_get_driver_info2[16] = {
    0x9cu, 0x16u, 0x28u, 0xf8u, 0xe8u, 0xa8u, 0xd2u, 0x11u,
    0xa1u, 0xf2u, 0x00u, 0xa0u, 0xc9u, 0x83u, 0xeau, 0xf6u
};

/* The runtime's parser, from the GUID above. One per process space is
 * enough: it is the same DDRAW.DLL entry for every driver object. */
static V9X_D3D_PARSE_UNKNOWN_FN v9x_d3d_parse_unknown;

static V9X_D3D_CONTEXT v9x_d3d_contexts[V9X_D3D_CONTEXT_COUNT];
/* The depth grab's fallback (v9x_d3d_frame_grab_depth): the last depth
 * surface any context bound, and the process that bound it. GTA SA draws
 * its last full-screen passes with no depth surface, so at the flip its
 * context holds none (M-VEYK4N boot 271: five frames grabbed, no depth).
 * HAL statics are shared by every process; the pid keeps another's out. */
static V9X_DD_SURFACE_LCL *v9x_d3d_grab_depth_surface;
static DWORD v9x_d3d_grab_depth_pid;
/* The HAL's data section is shared. An opt-in belongs to a particular
 * context slot, not to the last process that happened to open DirectDraw. */
static int v9x_d3d_logo_enabled[V9X_D3D_CONTEXT_COUNT];
static int v9x_d3d_logo_any;

/* StartupLogo=1, and not a program that must not show it. Asked once a
 * process, as the record is made (v9x_d3d_program_here). */
static int v9x_d3d_logo_wanted(void)
{
    char setting[4];

    return GetPrivateProfileStringA("Velocity9x", "StartupLogo", "",
               setting, sizeof(setting), "SYSTEM.INI") == 1ul &&
           setting[0] == '1' && GetModuleHandleA("V9XD32.EXE") == 0 &&
           GetModuleHandleA("V9XDDP.EXE") == 0 &&
           GetModuleHandleA("DXDIAG.EXE") == 0;
}

DWORD v9x_d3d_logo_format(V9X_DD_SURFACE_LCL *target)
{
    DWORD i;

    if (!v9x_d3d_logo_any || target == 0 || target->lpGbl == 0 ||
        (target->ddsCaps & (V9X_DDSCAPS_BACKBUFFER | V9X_DDSCAPS_FLIP)) == 0ul ||
        (target->ddsCaps & V9X_DDSCAPS_SYSTEMMEMORY) != 0ul) {
        return 0ul;
    }
    for (i = 0ul; i < V9X_D3D_CONTEXT_COUNT; ++i) {
        const V9X_D3D_CONTEXT *c = &v9x_d3d_contexts[i];

        if (v9x_d3d_logo_enabled[i] && c->active && c->target == target &&
            c->pid == GetCurrentProcessId() && c->width == v9x_hal->fb.width &&
            c->height == v9x_hal->fb.height && c->pitch == v9x_hal->fb.pitch) {
            return c->target_format;
        }
    }
    return 0ul;
}

/*
 * A DDI 9 context's pixel shader 2.0 state (step 4b of docs\plans\
 * directx9c-shader-model-3.md, d3d_ps9.h), beside its context slot rather
 * than in it: 1.5 KiB more in V9X_D3D_CONTEXT pushed two functions that
 * hold one on the stack past the HAL's 2 KiB frame limit. SETPIXELSHADER-
 * CONST's c0-c223; each of samplers 0-15 as its texture stage states set
 * it (stage N's TEXCOORDINDEX also names the set t N reads); and the
 * triangles drawn and draws dropped under a 2.0 shader.
 */
/* PS 3.0's integer and boolean registers, i0-i15 and b0-b15 (d3dhal.h
 * 2424-2494). */
#define V9X_D3D_PS9_INTS 16ul

typedef struct v9x_d3d_ps9_state {
    float constants[V9X_D3D_PS9_CONSTANTS][4];
    /* SETPIXELSHADERCONSTI's i0-i15 and SETPIXELSHADERCONSTB's b0-b15,
     * which a 3.0 program's loops and branches read (PS 3.0 slice 5b). */
    v9x_s32 ints[V9X_D3D_PS9_INTS][4];
    v9x_u32 bools[V9X_D3D_PS9_INTS];
    V9X_D3D_PS_STAGE stage[V9X_D3D_PS9_SAMPLERS];
    DWORD triangles;
    DWORD dropped;
    /* V9X_R3D_SHADER9's constants_version: set from the counter below
     * by every write of constants, ints or bools (v9x_d3d_ps9_touch). */
    DWORD version;
} V9X_D3D_PS9_STATE;

static V9X_D3D_PS9_STATE v9x_d3d_ps9_states[V9X_D3D_CONTEXT_COUNT];
static DWORD v9x_d3d_ps9_versions;

/* ps9's constants, ints or bools were written: a version no other state
 * or earlier write has had, never 0. */
static void v9x_d3d_ps9_touch(V9X_D3D_PS9_STATE *ps9)
{
    if (++v9x_d3d_ps9_versions == 0ul) {
        ++v9x_d3d_ps9_versions;
    }
    ps9->version = v9x_d3d_ps9_versions;
}

static V9X_D3D_PS9_STATE *v9x_d3d_ps9_state(const V9X_D3D_CONTEXT *context)
{
    DWORD index = (DWORD)(context - v9x_d3d_contexts);

    return &v9x_d3d_ps9_states[index < V9X_D3D_CONTEXT_COUNT ? index : 0ul];
}

/*
 * DirectX 8 vertex shaders (r3d_vs11.h; plan item 1, 2026-12-19). Beside
 * the context, as the PS 2.0 state is: SETVERTEXSHADER's handle (odd; 0
 * when the context draws by FVF), SETVERTEXSHADERCONST's c0-c95, and
 * streams 1-15 (stream 0 is ddi8_stream). The programs are in a table of
 * their own, by context and handle, parsed at CREATEVERTEXSHADER.
 */
typedef struct v9x_d3d_vs_state {
    DWORD handle;
    float c[V9X_VS_CONSTANTS_MAX][4];
    DWORD serial;
    DWORD stream[V9X_VS11_STREAMS];
    DWORD stride[V9X_VS11_STREAMS];
    DWORD offset[V9X_VS11_STREAMS];     /* SETSTREAMSOURCE2's, 1-15 */
    DWORD c_high;               /* one past the highest constant set */
    DWORD triangles;            /* on the CPU path */
    DWORD gpu;                  /* on the vertex stage */
    DWORD dropped;
    /* A declaration alone over several streams, or out of FVF order
     * (2026-12-20): its handle, and each element's offset in the FVF
     * vertex its streams are gathered into (v9x_d3d_vs_repack_draw),
     * stride bytes a vertex. 0 otherwise. */
    DWORD repack;
    DWORD repack_stride;
    DWORD repack_to[V9X_VS11_INPUTS];
    /* DirectX 9 (2026-12-21): the function and the layout id (or FVF)
     * set and the FVF that one describes, dirty9 until a draw has chosen
     * the program for them (v9x_d3d_vs9_select); decl, what handle's
     * table entry is paired with, 0 for DirectX 8; and the context's
     * V9X_D3D_VS9_STORE. */
    DWORD func9;
    DWORD decl9;
    DWORD fvf9;
    DWORD dirty9;
    DWORD decl;
    void *store9;
    V9X_VS20_FLOW flow;         /* SETVERTEXSHADERCONSTI and ...CONSTB */
} V9X_D3D_VS_STATE;

typedef const float (*V9X_D3D_VS_CONSTANTS)[4];

static V9X_D3D_VS_STATE v9x_d3d_vs_states[V9X_D3D_CONTEXT_COUNT];

static V9X_D3D_VS_STATE *v9x_d3d_vs_state(const V9X_D3D_CONTEXT *context)
{
    DWORD index = (DWORD)(context - v9x_d3d_contexts);

    return &v9x_d3d_vs_states[index < V9X_D3D_CONTEXT_COUNT ? index : 0ul];
}

/* 128 since 2026-12-20 (32 before), across every context of every
 * process: a DirectX 8 program that keeps a shader per material would have
 * had the oldest evicted under it, its draws then made with no program.
 * An eviction is logged (vs-evicted). */
#define V9X_D3D_VS_TABLE_SLOTS 128u

static void v9x_d3d_ps_log(const char *tag, DWORD a, DWORD b, DWORD c,
                           DWORD d);
static void v9x_d3d_vs9_free_store(void *memory);

typedef struct v9x_d3d_vs_shader {
    const V9X_D3D_CONTEXT *context;     /* null: free */
    DWORD handle;
    DWORD decl;                         /* DirectX 9's half; else 0 */
    DWORD parsed;                       /* v9x_vs11_parse's status */
    DWORD age;
    V9X_VS20_FLOW flow;         /* the values a vs_2_0 was walked with */
    V9X_VS11_PROGRAM program;
} V9X_D3D_VS_SHADER;

static V9X_D3D_VS_SHADER v9x_d3d_vs_table[V9X_D3D_VS_TABLE_SLOTS];
static DWORD v9x_d3d_vs_age;
/* Since the last context's end (vs-table in V9XPS.LOG): DirectX 9 pairs
 * parsed, entries evicted, and selections made. */
static DWORD v9x_d3d_vs_pairs;
static DWORD v9x_d3d_vs_evictions;
static DWORD v9x_d3d_vs_selects;

/* Whether a program is the one for the flow constants set now. */
static int v9x_d3d_vs_flows(const V9X_D3D_VS_SHADER *e,
                            const V9X_VS20_FLOW *flow)
{
    DWORD n;

    if ((e->program.bools_used | e->program.ints_used) == 0ul) {
        return 1;
    }
    for (n = 0ul; n < 16ul; ++n) {
        if (((e->program.bools_used >> n) & 1ul) != 0ul &&
            (e->flow.b[n] != 0ul) != (flow->b[n] != 0ul)) {
            return 0;
        }
        if (((e->program.ints_used >> n) & 1ul) != 0ul &&
            (e->flow.i[n][0] != flow->i[n][0] ||
             e->flow.i[n][1] != flow->i[n][1] ||
             e->flow.i[n][2] != flow->i[n][2])) {
            return 0;
        }
    }
    return 1;
}

static V9X_D3D_VS_SHADER *v9x_d3d_vs_find(const V9X_D3D_CONTEXT *context,
                                          DWORD handle, DWORD decl)
{
    DWORD i;

    for (i = 0ul; i < V9X_D3D_VS_TABLE_SLOTS; ++i) {
        if (v9x_d3d_vs_table[i].context == context &&
            v9x_d3d_vs_table[i].handle == handle &&
            v9x_d3d_vs_table[i].decl == decl &&
            v9x_d3d_vs_flows(&v9x_d3d_vs_table[i],
                             &v9x_d3d_vs_state(context)->flow)) {
            return &v9x_d3d_vs_table[i];
        }
    }
    return 0;
}

/* The slot for (context, handle, decl): its own, a free one, or the oldest. */
static V9X_D3D_VS_SHADER *v9x_d3d_vs_slot(const V9X_D3D_CONTEXT *context,
                                          DWORD handle, DWORD decl)
{
    V9X_D3D_VS_SHADER *slot = v9x_d3d_vs_find(context, handle, decl);
    DWORD i;

    if (slot != 0) {
        return slot;
    }
    slot = &v9x_d3d_vs_table[0];
    for (i = 0ul; i < V9X_D3D_VS_TABLE_SLOTS; ++i) {
        V9X_D3D_VS_SHADER *e = &v9x_d3d_vs_table[i];

        if (e->context == 0) {
            return e;
        }
        if (e->age < slot->age) {
            slot = e;
        }
    }
    ++v9x_d3d_vs_evictions;
    v9x_d3d_ps_log("vs-evicted", slot->handle, handle,
                   (DWORD)(slot->context - v9x_d3d_contexts),
                   (DWORD)(context - v9x_d3d_contexts));
    return slot;
}

static void v9x_d3d_vs_forget(const V9X_D3D_CONTEXT *context)
{
    DWORD i;

    for (i = 0ul; i < V9X_D3D_VS_TABLE_SLOTS; ++i) {
        if (v9x_d3d_vs_table[i].context == context) {
            v9x_d3d_vs_table[i].context = 0;
            v9x_d3d_vs_table[i].handle = 0ul;
        }
    }
    v9x_d3d_vs_state(context)->handle = 0ul;
}

/* The program a draw runs, or null when the context draws by FVF or its
 * shader did not parse (*dropped then set). */
static const V9X_VS11_PROGRAM *v9x_d3d_vs_current(
    const V9X_D3D_CONTEXT *context, int *dropped)
{
    const V9X_D3D_VS_STATE *vs = v9x_d3d_vs_state(context);
    const V9X_D3D_VS_SHADER *e;

    *dropped = 0;
    if (vs->handle == 0ul) {
        return 0;
    }
    e = v9x_d3d_vs_find(context, vs->handle, vs->decl);
    if (e == 0 || e->parsed != (DWORD)V9X_STATUS_OK ||
        e->program.version == 0ul) {
        *dropped = 1;
        return 0;
    }
    return &e->program;
}

/*
 * DDI 9 vertex declarations no FVF describes, as layouts
 * (v9x_dp2_decl_layout): what software vertex processing sends for a
 * vs_3_0, FLOAT4 colours and all (docs\decisions\2026-12-06-sm3-swvp-
 * measurement.md). Beside the context, as the PS 2.0 state is: slot k
 * belongs to the context's ddi9_decl_handle[k]. `current` is the slot
 * SETVERTEXSHADERDECL chose, or NONE when the context draws by FVF.
 */
#define V9X_D3D_DDI9_LAYOUT_NONE 0xfffffffful

typedef struct v9x_d3d_ddi9_layouts {
    V9X_DP2_FVF layout[V9X_D3D_DDI9_DECLS];
    DWORD valid;                        /* bit k: layout[k] holds one */
    DWORD current;
} V9X_D3D_DDI9_LAYOUTS;

static V9X_D3D_DDI9_LAYOUTS v9x_d3d_ddi9_layouts[V9X_D3D_CONTEXT_COUNT];

static V9X_D3D_DDI9_LAYOUTS *v9x_d3d_ddi9_layouts_of(
    const V9X_D3D_CONTEXT *context)
{
    DWORD index = (DWORD)(context - v9x_d3d_contexts);

    return &v9x_d3d_ddi9_layouts[index < V9X_D3D_CONTEXT_COUNT ? index
                                                               : 0ul];
}

static V9X_D3D_TEXTURE v9x_d3d_textures[V9X_D3D_TEXTURE_COUNT];
/* Where TextureCreate looks for a free slot first. */
static DWORD v9x_d3d_texture_next;
/*
 * The CreateSurfaceEx handles every DDI 7 local object has announced
 * (d3d_handles.h; the DDI 7 block below), one table per process: a local
 * object is a process's own, and so are the handles in it. Each table is
 * the process's own memory, found by process ID here. A static table is
 * paid for in the DLL's file, and the 512 entries that fit the ATI floppy
 * were full in Half-Life's Direct3D mode, whose handles passed 1,600 (the
 * 4570, boot 95). A slot whose process has gone is taken in turn when
 * none is free; its memory went with the process.
 *
 * A process ID is not proof: Windows 9x gave 3DMark 2001 SE the ID of a
 * V9XD32 that had just exited, and the HAL faulted reading V9XD32's table
 * at an address 3DMark did not have (boot 96). So each table carries a
 * mark and the stamp of the slot that made it, both checked in this
 * process before the slot's table is used; a slot that fails is the old
 * process's, and is replaced.
 */
#define V9X_D3D_HANDLE_PROCESSES 8u
#define V9X_D3D_HANDLE_MARK      0x48443756ul   /* "V7DH" */

typedef struct v9x_d3d_handle_block {
    DWORD mark;
    DWORD stamp;
    V9X_D3D_HANDLES handles;
} V9X_D3D_HANDLE_BLOCK;

static struct {
    DWORD pid;
    DWORD stamp;
    V9X_D3D_HANDLE_BLOCK *block;
} v9x_d3d_handle_tables[V9X_D3D_HANDLE_PROCESSES];
static DWORD v9x_d3d_handle_table_next;
static DWORD v9x_d3d_handle_stamp;

/* Whether a slot's table is this process's own. */
static int v9x_d3d_handle_slot_ours(DWORD slot, DWORD pid)
{
    const V9X_D3D_HANDLE_BLOCK *block = v9x_d3d_handle_tables[slot].block;

    /* Only the mark and stamp are probed: the table is one allocation, so
     * a first page that is this process's and carries this slot's stamp
     * is the whole of it. Probing all of it (16,384 entries) walked every
     * page on each lookup, several a draw: 16-20 % of a GCN draw on the
     * t630 (docs\decisions\2026-12-21-gcn-per-draw-cost.md). */
    return v9x_d3d_handle_tables[slot].pid == pid && block != 0 &&
           !IsBadWritePtr((void *)block, 2ul * sizeof(DWORD)) &&
           block->mark == V9X_D3D_HANDLE_MARK &&
           block->stamp == v9x_d3d_handle_tables[slot].stamp;
}

/* This process's table; made when `make` and it has none. Null when there
 * is none, or no memory for one. */
static V9X_D3D_HANDLES *v9x_d3d_handles_here(int make)
{
    DWORD pid = GetCurrentProcessId();
    V9X_D3D_HANDLE_BLOCK *block;
    DWORD slot;

    for (slot = 0ul; slot < V9X_D3D_HANDLE_PROCESSES; ++slot) {
        if (v9x_d3d_handle_slot_ours(slot, pid)) {
            return &v9x_d3d_handle_tables[slot].block->handles;
        }
    }
    if (!make) {
        return 0;
    }
    block = (V9X_D3D_HANDLE_BLOCK *)VirtualAlloc(
        0, sizeof(V9X_D3D_HANDLE_BLOCK), MEM_COMMIT | MEM_RESERVE,
        PAGE_READWRITE);
    if (block == 0) {
        return 0;
    }
    v9x_d3d_handles_init(&block->handles);
    block->mark = V9X_D3D_HANDLE_MARK;
    block->stamp = ++v9x_d3d_handle_stamp;
    /* A free slot, else one this process ID held before, else the next in
     * turn. */
    for (slot = 0ul; slot < V9X_D3D_HANDLE_PROCESSES; ++slot) {
        if (v9x_d3d_handle_tables[slot].block == 0 ||
            v9x_d3d_handle_tables[slot].pid == pid) {
            break;
        }
    }
    if (slot == V9X_D3D_HANDLE_PROCESSES) {
        slot = v9x_d3d_handle_table_next++ % V9X_D3D_HANDLE_PROCESSES;
    }
    v9x_d3d_handle_tables[slot].pid = pid;
    v9x_d3d_handle_tables[slot].stamp = block->stamp;
    v9x_d3d_handle_tables[slot].block = block;
    return &block->handles;
}

/*
 * What KERNEL32 says of the calling program, asked once a process: its file
 * name, its entry in [Velocity9x.Direct3DDdi] of SYSTEM.INI, whether it
 * shows the start-up logo, whether it has loaded D3D8.DLL or D3D9.DLL, and
 * whether the HAL is loaded in it.
 *
 * GetDriverInfo asked again at every query, and the runtime queries right
 * after a mode change, in the program's own thread and under DirectDraw's
 * locks. Max Payne as the first 3D program of a boot froze Windows 98 there
 * on most starts (the M4800, 2026-12-21): a recorder on the serial port had
 * its main thread in v9x_d3d_ddi_listed's GetModuleFileNameA for as long as
 * it was watched, waiting inside KERNEL32, with the disk and other threads
 * still running. QUARTZ.DLL was being loaded in the program just then: a
 * load holds KERNEL32's loader lock, and one that then needs the Win16
 * mutex, which a DirectDraw callback runs under, waits for us as we wait
 * for it. That second half is inferred, not seen. So whatever needs the
 * loader is done early (v9x_d3d_program_prepare): Max Payne's launcher
 * queries seconds before the game changes the mode. A program that has
 * loaded neither runtime is still asked about, as it may load one later.
 *
 * The process's own memory, marked and stamped as the handle tables are and
 * for the same reason: Windows 9x hands a process ID out again.
 */
#define V9X_D3D_PROGRAM_MARK 0x47503756ul   /* "V7PG" */
#define V9X_D3D_DDI_PROGRAMS "Velocity9x.Direct3DDdi"

typedef struct v9x_d3d_program {
    DWORD mark;
    DWORD stamp;
    UINT listed;        /* the SYSTEM.INI level, 0 when it has none */
    int runtime8;       /* D3D8.DLL or D3D9.DLL seen loaded */
    int hal_loaded;     /* v9x_watch_note has seen the HAL loaded */
    int logo;           /* v9x_d3d_logo_wanted */
    int prepared;       /* v9x_d3d_program_prepare has run */
    char name[V9X_DIAG_PROCESS_NAME_BYTES];     /* cut to fit; "" unknown */
} V9X_D3D_PROGRAM;

static struct {
    DWORD pid;
    DWORD stamp;
    V9X_D3D_PROGRAM *program;
} v9x_d3d_programs[V9X_D3D_HANDLE_PROCESSES];
static DWORD v9x_d3d_program_next;
static DWORD v9x_d3d_program_stamp;

/* This process's record, made on the first call. Null without memory. */
static V9X_D3D_PROGRAM *v9x_d3d_program_here(void)
{
    char path[MAX_PATH];
    const char *name = path;
    const char *at;
    V9X_D3D_PROGRAM *program;
    DWORD pid = GetCurrentProcessId();
    DWORD slot;

    for (slot = 0ul; slot < V9X_D3D_HANDLE_PROCESSES; ++slot) {
        program = v9x_d3d_programs[slot].program;
        if (v9x_d3d_programs[slot].pid == pid && program != 0 &&
            !IsBadWritePtr(program, sizeof(*program)) &&
            program->mark == V9X_D3D_PROGRAM_MARK &&
            program->stamp == v9x_d3d_programs[slot].stamp) {
            return program;
        }
    }
    program = (V9X_D3D_PROGRAM *)VirtualAlloc(
        0, sizeof(*program), MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (program == 0) {
        return 0;
    }
    path[0] = '\0';
    if (GetModuleFileNameA(0, path, sizeof(path)) == 0ul) {
        path[0] = '\0';
    }
    path[sizeof(path) - 1u] = '\0';
    for (at = path; *at != '\0'; ++at) {
        if (*at == '\\' || *at == '/' || *at == ':') {
            name = at + 1;
        }
    }
    v9x_diag_base_name(program->name, path, (v9x_u32)sizeof(program->name));
    program->listed = *name == '\0'
        ? 0u : GetPrivateProfileIntA(V9X_D3D_DDI_PROGRAMS, name, 0,
                                     "SYSTEM.INI");
    program->runtime8 = 0;
    program->hal_loaded = 0;
    program->logo = v9x_d3d_logo_wanted();
    program->prepared = 0;
    program->mark = V9X_D3D_PROGRAM_MARK;
    program->stamp = ++v9x_d3d_program_stamp;
    for (slot = 0ul; slot < V9X_D3D_HANDLE_PROCESSES; ++slot) {
        if (v9x_d3d_programs[slot].program == 0 ||
            v9x_d3d_programs[slot].pid == pid) {
            break;
        }
    }
    if (slot == V9X_D3D_HANDLE_PROCESSES) {
        slot = v9x_d3d_program_next++ % V9X_D3D_HANDLE_PROCESSES;
    }
    v9x_d3d_programs[slot].pid = pid;
    v9x_d3d_programs[slot].stamp = program->stamp;
    v9x_d3d_programs[slot].program = program;
    return program;
}

/*
 * What CreateSurface and ContextCreate would first ask of KERNEL32's loader,
 * at a DirectX 8 or 9 program's first GetDriverInfo2 instead: the HAL loaded
 * into the process for its watch, and DirectDraw's two allocator entries,
 * which are looked up once a boot, by whichever program comes first.
 */
static void v9x_d3d_program_prepare(void)
{
    V9X_D3D_PROGRAM *program = v9x_d3d_program_here();

    if (program == 0 || program->prepared) {
        return;
    }
    program->prepared = 1;
    v9x_watch_note();
    (void)v9x_d3d_place_prepare();
}

int v9x_d3d_program_hal_loaded(int seen)
{
    V9X_D3D_PROGRAM *program = v9x_d3d_program_here();

    if (program == 0) {
        return 0;
    }
    if (seen) {
        program->hal_loaded = 1;
    }
    return program->hal_loaded;
}

/* The DDI levels v9x_d3d_dp2_for_process answers: zero is DDI 5, and any
 * non-zero level has DrawPrimitives2. DDI 8 is DDI 7 and GetDriverInfo2
 * (docs\plans\haswell-ddi8-pixel-shaders.md). */
#define V9X_D3D_DDI5 0
#define V9X_D3D_DDI6 1
#define V9X_D3D_DDI7 2
#define V9X_D3D_DDI8 3

/*
 * Whether a DDI 7 process is told about the T&L device (hardware T&L
 * step 6). Offered since 2026-12-21 (sdz), on an engine that runs T&L
 * (tnl_available, Haswell). It was held back while it was slower than the
 * runtime transforming on the CPU and left objects out: 3DMark 2001 SE
 * scores 28377 to 28553 with it on the M4800, against 16277 on the
 * runtime's T&L when it was last compared (2026-12-18), and UT2003 and
 * Max Payne draw right. DirectX 9 is not told of it
 * (v9x_d3d_caps9_software_vertices). 0 hides it again.
 * docs/decisions/2026-10-27-haswell-tnl-step6-d3d-device.md.
 *
 * 2026-12-18, the M4800 (docs\decisions\2026-12-17-hd4600m-tiled-render-
 * targets.md): offered to DDI 8 as well, with object-space vertices fetched
 * as they lie (draw_tnl_fvf). What it lacked and what is left:
 * docs/plans/hd4600-tnl-gaps.md.
 */
#define V9X_D3D_TNL_DEVICE_OFFERED 1

/*
 * Whether DirectX 9 is told of the T&L device and vertex shaders 2.0
 * (2026-12-21), on an engine that pairs one with a DirectX 9 pixel shader
 * (draw_vs11_shader9). 0 leaves the vertices to the runtime
 * (v9x_d3d_caps9_software_vertices).
 */
#define V9X_D3D_VS9_CLAIMED 1
/* And vs_3_0 with it (2026-12-22): its per-vertex flow written out as
 * predication (r3d_vs20.c). 0 claims vs_2_0 alone, as before. */
#define V9X_D3D_VS30_CLAIMED 1

/*
 * Whether DirectX 8 is told the T&L device blends by index
 * (MaxVertexBlendMatrixIndex 255, else 0). The CPU path blends by index
 * (v9x_d3d_tnl_indexed; V9XTNLP's IndexBlend, IndexRow and IndexCol
 * match the runtime's), but 2026-12-19 on the M4800 3DMark 2001 SE's
 * Lobby took it when offered and fell from 361.8 to 246.5 fps (179.0 to
 * 121.0 high), the score from 25280 to 23059: without the cap it skins
 * on the runtime's own vertex processing, faster than the CPU path.
 * Claim it once the vertex kernels blend (a palette read by index).
 */
#define V9X_D3D_TNL_INDEXED_CLAIMED 0

/*
 * The vertex shader census: DirectX 8 is told vertex shaders 1.1, 96
 * constants and 16 streams, and every CREATEVERTEXSHADER's declaration
 * and code, the streams set and each shader's first draw go to
 * C:\V9XDIAG\V9XVS.LOG; draws under a shader are not drawn. 0 in every
 * build that is not that measurement.
 */
#define V9X_D3D_VS_CENSUS 0

/*
 * Whether DirectX 8 is told the T&L device runs vertex shaders 1.1 (96
 * constants), with V9X_D3D_TNL_DEVICE_OFFERED (2026-12-19). Triangles go
 * to the vertex stage (ops->draw_vs11, the kernels of hsw_vs11.c), the
 * rest - points, lines, projected stages, user clip planes, a declaration
 * the vertex fetch does not take - through the interpreter on the CPU
 * path (v9x_d3d_tnl_cpu_setup_vs). On the M4800 3DMark 2001 SE went from
 * 25417 to 29080 (Nature 134.5 to 169.5 fps, Vertex Shader 193 to 347,
 * Advanced Pixel Shader 86 to 256); on the CPU path alone it was 10540.
 */
#define V9X_D3D_VS11_CLAIMED 1
/* 1: every vertex shader draw on the CPU path, none to the vertex stage
 * (draw_vs11). For a comparison only. */
#define V9X_D3D_VS11_ALL_CPU 0

/* Whether DirectX 8 is told the driver allocates index buffers
 * (HWINDEXBUFFER), which then come through the execute-buffer callbacks
 * as the vertex buffers do. */
#define V9X_D3D_HW_INDEX_BUFFERS 1

/*
 * Every object-space DDI 8 draw through the CPU path (d3d_tnl_cpu.h)
 * instead of the vertex kernels: a measurement switch, 0 in every build
 * that is not one. Draws under a pixel shader or the stages' own program
 * take the CPU path whatever it says.
 */
#define V9X_D3D_TNL_ALL_CPU 0

/* The CPU path's draws and triangles in and out, for the T&L summary at
 * ContextDestroy (V9XD7.LOG tnl-cpu). */
static DWORD v9x_d3d_cpu_draws;
static DWORD v9x_d3d_cpu_in;
static DWORD v9x_d3d_cpu_out;

/*
 * Whether a DDI 9 object answers GETDDIVERSION with DX9_DDI_VERSION (step
 * 1 of docs\plans\directx9c-shader-model-3.md). Answered with step 1's
 * first caps, the DirectX 9.0c runtime offered no HAL (the 4570's Oland,
 * boots 342-343). Its debug build named why, one requirement at a time
 * (boots 347-352): D3DDEVCAPS2_STREAMOFFSET, D3DCAPS2_DYNAMICTEXTURES and
 * the scissor test (d3d_caps9.c), then responses read back from the
 * command buffer (v9x_d3d_draw_primitives2_body). With all four V9XD9
 * draws and scissors right at DDI 9
 * (docs\decisions\2026-12-06-ddi9-step1-requirements.md). 0 declines it,
 * and DirectX 9 programs fall back to DDI 8.
 */
#define V9X_D3D_DDI9_VERSION_CLAIMED 1

/*
 * Pixel shader 1.1, four textures and cube maps are claimed to a DDI 8
 * process on an engine with draw_shader (steps 5b and 5c of docs\plans\
 * haswell-ddi8-pixel-shaders.md); the one engine with it places cubes
 * whole in create_surface. This switch is for measurement only: a
 * ValidateTextureStageState that answers every DDI 8 question one pass.
 * Built with 1 for step 3, which recorded what 3DMark 2001 SE's shaders
 * draw with (V9XPS.LOG).
 */
#define V9X_D3D_VTSS_ONE_PASS 0

static void v9x_d3d_ddi7_log(const char *tag, DWORD a, DWORD b, DWORD c,
                             DWORD d);
static void v9x_d3d_ddi7_log_always(const char *tag, DWORD a, DWORD b,
                                    DWORD c, DWORD d);
static void v9x_d3d_ps_log(const char *tag, DWORD a, DWORD b, DWORD c,
                           DWORD d);
static void v9x_d3d_ps_log(const char *tag, DWORD a, DWORD b, DWORD c,
                           DWORD d);
static int v9x_d3d_ddi_for_object(void);
static void v9x_d3d_vp_feed(const V9X_D3D_CONTEXT *context, v9x_u32 op,
                            v9x_u32 count, const v9x_u8 *payload,
                            v9x_u32 bytes);
static int v9x_d3d_dp2_for_process(void);
static int v9x_d3d_runtime8_loaded(void);
static v9x_u32 v9x_d3d_float_bits(float value);
static void v9x_d3d_vs_why_log(void);
static void v9x_d3d_vol_log(const char *tag, DWORD a, DWORD b, DWORD c,
                            DWORD d);
static int v9x_d3d_ddi9_for_object(void);
static void v9x_d3d_ddi9_summary(const V9X_D3D_CONTEXT *context);
static DWORD v9x_d3d_surface_handle_of(const V9X_DD_SURFACE_LCL *lcl);
/* The depth-range scan (v9x_d3d_zcensus_vertices_of), every vertex of
 * every DX5 list: measurement builds only (2026-12-20; it ran in every
 * build, on after its log lines ran out). */
#define V9X_D3D_ZRANGE_CENSUS 0
#if V9X_D3D_ZRANGE_CENSUS
static void v9x_d3d_zcensus_vertices_of(const V9X_D3DTLVERTEX *vertices,
                                        DWORD count);
#endif
struct v9x_d3d_dp2_user;
static int v9x_d3d_tnl_cpu_needed(const struct v9x_d3d_dp2_user *user);
static void v9x_d3d_tnl_cpu_prim(struct v9x_d3d_dp2_user *user,
                                 const v9x_u8 *a, const v9x_u8 *b,
                                 const v9x_u8 *c);

/*
 * The T&L census (measurement builds only): what object-space draws carry
 * that the T&L device does not do yet - vertex blending, coordinate
 * generation, texture transforms, stages under a shader - into
 * C:\V9XDIAG\V9XTNL.LOG. 0 in every build that is not a measurement.
 */
#define V9X_D3D_TNL_CENSUS 0
#if V9X_D3D_TNL_CENSUS
static void v9x_d3d_census_once(const char *tag, DWORD what, DWORD value);
#define V9X_D3D_PST_SEEN(why, what) v9x_d3d_census_once("pst", (why), (what))
#else
#define V9X_D3D_PST_SEEN(why, what) ((void)0)
#endif
/* ps_tnl_draw's declines, each counted by the census. */
#define V9X_D3D_PST_NO(why) \
    do { V9X_D3D_PST_SEEN((DWORD)(why), 0ul); return 0; } while (0)
#if V9X_D3D_TNL_CENSUS
static void v9x_d3d_census_transform(DWORD type);
static void v9x_d3d_census_line(const char *tag, DWORD a, DWORD b, DWORD c,
                                DWORD d);
static void v9x_d3d_census_rs(DWORD rs, DWORD value);
static void v9x_d3d_census_tss(DWORD stage, DWORD state, DWORD value);
static void v9x_d3d_census_draw(DWORD fvf, DWORD kind, DWORD blend,
                                DWORD cubes);
#endif

/*
 * The list builder's staging for v9x_d3d_draw_list, which is 6 KB and is
 * NOT on the stack on purpose.
 *
 * On the stack it was a 6,216-byte frame under a 6,868-byte DrawPrimitives
 * frame, and Final Reality's render thread had committed only 16 KB of its
 * 1 MB stack when it called in. The draw path's first push into the page
 * below the committed limit killed the process, with no fault dialog and no
 * V9XTRACE.INI, instead of growing the stack
 * (docs\issues\2026-09-30-final-reality-robots-faults-inside-drawprimitives-on-the-netbook.md).
 * The obvious alternative, probing the stack a page at a time, assumes that
 * a first touch of that page from inside a HAL callback grows the stack,
 * which is exactly what did not happen.
 *
 * One buffer serves every caller: DirectDraw holds the Win16 mutex around
 * every HAL callback (measured,
 * docs\decisions\2026-09-26-98se-directdraw-holds-the-win16-mutex-around-every-hal-callback-measured.md),
 * nothing in the HAL waits or yields inside one, and v9x_d3d_draw_list is
 * never re-entered: its sink goes to an engine, not back through here.
 */
static V9X_R3D_VERTEX v9x_d3d_list_staging[V9X_D3D_BATCH_MAX * 3u];
/* A DrawPrimitives2 run as long as the batch keeps a record end per
 * triangle (r3d_records.h). */
typedef char v9x_d3d_assert_records_max[
    V9X_D3D_BATCH_MAX <= V9X_R3D_RECORDS_MAX ? 1 : -1];

/* The engine's batch bound (V9X_D3D_ENGINE_LIMITS batch_triangles):
 * V9X_D3D_INDEXED_BATCH unless it names one up to V9X_D3D_BATCH_MAX. */
static DWORD v9x_d3d_batch_triangles(const V9X_D3D_ENGINE_OPS *ops)
{
    DWORD triangles = ops != 0 && ops->limits != 0
                          ? ops->limits->batch_triangles : 0ul;

    if (triangles == 0ul || triangles > (DWORD)V9X_D3D_BATCH_MAX) {
        return (DWORD)V9X_D3D_INDEXED_BATCH;
    }
    return triangles;
}

/*
 * The triangles a draw callback gathers before handing them to
 * v9x_d3d_draw_list: DrawPrimitives' record run, and DrawOneIndexedPrimitive's
 * copy out of the vertex pool. Off the stack for the reason above; as stack
 * arrays they made 6,868- and 6,292-byte frames, touched at the bottom on
 * entry.
 *
 * One buffer for both, because neither body calls the other and the Win16
 * mutex serializes the callbacks. It must stay distinct from the staging:
 * v9x_d3d_draw_list reads this as its input while it writes survivors there.
 */
static V9X_D3DTLVERTEX v9x_d3d_gather[V9X_D3D_INDEXED_BATCH * 3u];

/*
 * Direct3D's pixel centres, moved onto an engine's.
 *
 * Direct3D puts a pixel's centre on its whole coordinate. The render core's
 * contract, the CPU rasterizer and some engines sample at x + 0.5, OpenGL's
 * rule (docs\specifications\cpu-rasterizer-contract.md, Coverage), and
 * Direct3D vertices reached them unmoved: V9XDDP's TexPhase, a 16x16
 * texture drawn 1:1 and point-sampled, read the next texel along on the
 * GMA 950 (netbook boot 177) and the Voodoo4 (A8U4I5 boots 438-441), where
 * 3dfx's driver read each texel, and Half-Life's point-sampled console
 * font lost strokes. Other engines sample at Direct3D's centres: the
 * ViRGE's coverage was Direct3D's, and moving its vertices broke it
 * (Hellbender guest, 2026-10-13). So each engine says which it is
 * (V9X_D3D_ENGINE_LIMITS.pixel_centre_half), and only the x + 0.5 ones have
 * Direct3D's triangles moved.
 *
 * The move comes before the clip - after would leave a full-screen quad's
 * 640 at 640.5 - and in a copy: v9x_d3d_draw_list's input is often the
 * application's own array, and a run refused and resent record by record
 * would otherwise move twice. v9x_d3d_draw_list has the list builder move
 * each triangle into its staging (V9X_R3D_LIST.pixel_offset), which costs
 * no buffer of its own; RenderPrimitive moves its local copy here. The
 * render interface's vertices follow the contract and pass through
 * neither.
 */
#define V9X_D3D_PIXEL_CENTRE 0.5f

/*
 * The move ops' engine makes itself as it copies each vertex
 * (V9X_D3D_ENGINE_LIMITS.centre_in_engine): half a pixel, or none. Only an
 * engine the core does not clip for, so nothing is cut before the move;
 * RenderPrimitive's own clip still cuts at the target's edge, and that
 * engine's scissor at the same edge keeps the pixels it would have.
 */
static float v9x_d3d_engine_centre(const V9X_D3D_ENGINE_OPS *ops)
{
    return ops->limits->pixel_centre_half != 0ul &&
                   ops->limits->centre_in_engine != 0ul &&
                   ops->limits->clip_in_core == 0ul
               ? V9X_D3D_PIXEL_CENTRE
               : 0.0f;
}

/* The move the core makes for ops' engine: half a pixel, or none. */
static float v9x_d3d_centre_offset(const V9X_D3D_ENGINE_OPS *ops)
{
    if (v9x_d3d_engine_centre(ops) != 0.0f) {
        return 0.0f;
    }
    return ops->limits->pixel_centre_half != 0ul ? V9X_D3D_PIXEL_CENTRE
                                                 : 0.0f;
}

static void v9x_d3d_centre(const V9X_D3D_ENGINE_OPS *ops,
                           V9X_D3DTLVERTEX *vertices, DWORD count)
{
    float offset = v9x_d3d_centre_offset(ops);
    DWORD index;

    if (offset == 0.0f) {
        return;
    }
    for (index = 0ul; index < count; ++index) {
        vertices[index].sx += offset;
        vertices[index].sy += offset;
    }
}

/* Source colour keys by surface; see ddhal_internal.h. */
static V9X_D3D_COLOR_KEY v9x_d3d_color_keys[V9X_D3D_COLOR_KEY_COUNT];

V9X_D3D_COLOR_KEY *v9x_d3d_color_key_find(const V9X_DD_SURFACE_LCL *surface)
{
    DWORD index;

    if (surface == 0) {
        return 0;
    }
    for (index = 0ul; index < V9X_D3D_COLOR_KEY_COUNT; ++index) {
        if (v9x_d3d_color_keys[index].surface == surface) {
            return &v9x_d3d_color_keys[index];
        }
    }
    return 0;
}

/* The source key into this process's held copies of surface (defined with
 * the copies below). */
static void v9x_d3d_held_key(const V9X_DD_SURFACE_LCL *surface, DWORD low,
                             DWORD high);

void v9x_d3d_color_key_set(const V9X_DD_SURFACE_LCL *surface, DWORD flags,
                           DWORD low, DWORD high)
{
    V9X_D3D_COLOR_KEY *entry;

    /* Only a source blit key means "these texels are transparent". A
     * destination key or an overlay key is something else, and a call that
     * clears the source key (no SRCBLT flag) is treated as removal below
     * only when it names that key. */
    if (surface == 0 || (flags & V9X_DDCKEY_SRCBLT) == 0ul) {
        return;
    }
    entry = v9x_d3d_color_key_find(surface);
    if (entry == 0) {
        /* First free slot. Not through v9x_d3d_color_key_find(0): that
         * refuses a null surface by design, and asking it for one found
         * nothing - measured as color_key_draws staying at zero on the
         * probe's keyed rung while the draw path had reached this table. */
        DWORD index;

        for (index = 0ul; index < V9X_D3D_COLOR_KEY_COUNT; ++index) {
            if (v9x_d3d_color_keys[index].surface == 0) {
                entry = &v9x_d3d_color_keys[index];
                break;
            }
        }
    }
    /* Before the table: an engine that reads the key from the surface needs
     * it in the copy whether or not the table has room. */
    v9x_d3d_held_key(surface, low, high);
    if (entry == 0) {
        return;                              /* table full: key not honoured */
    }
    entry->surface = surface;
    entry->low = low;
    entry->high = high;
    entry->dirty = 1ul;
}

void v9x_d3d_color_key_touch(const V9X_DD_SURFACE_LCL *surface)
{
    V9X_D3D_COLOR_KEY *entry = v9x_d3d_color_key_find(surface);

    if (entry != 0) {
        entry->dirty = 1ul;
    }
}

void v9x_d3d_color_key_forget(const V9X_DD_SURFACE_LCL *surface)
{
    V9X_D3D_COLOR_KEY *entry = v9x_d3d_color_key_find(surface);

    if (entry != 0) {
        entry->surface = 0;
        entry->dirty = 0ul;
    }
}

/* Rewritten 4444 alpha masks by surface; see ddhal_internal.h. */
static V9X_D3D_ALPHA_MASK v9x_d3d_alpha_masks[V9X_D3D_ALPHA_MASK_COUNT];

static V9X_D3D_ALPHA_MASK *v9x_d3d_alpha_mask_find(
    const V9X_DD_SURFACE_LCL *surface)
{
    DWORD index;

    for (index = 0ul; index < V9X_D3D_ALPHA_MASK_COUNT; ++index) {
        if (v9x_d3d_alpha_masks[index].surface == surface) {
            return &v9x_d3d_alpha_masks[index];
        }
    }
    return 0;
}

V9X_D3D_ALPHA_MASK *v9x_d3d_alpha_mask_entry(
    const V9X_DD_SURFACE_LCL *surface)
{
    V9X_D3D_ALPHA_MASK *entry;

    if (surface == 0) {
        return 0;
    }
    entry = v9x_d3d_alpha_mask_find(surface);
    if (entry != 0) {
        return entry;
    }
    /* A free slot is one naming no surface. */
    entry = v9x_d3d_alpha_mask_find(0);
    if (entry != 0) {
        entry->surface = surface;
        entry->key = 0ul;
    }
    return entry;
}

void v9x_d3d_alpha_mask_touch(const V9X_DD_SURFACE_LCL *surface)
{
    V9X_D3D_ALPHA_MASK *entry;

    if (surface == 0) {
        return;
    }
    entry = v9x_d3d_alpha_mask_find(surface);
    if (entry != 0) {
        entry->key = 0ul;
    }
}

void v9x_d3d_alpha_mask_forget(const V9X_DD_SURFACE_LCL *surface)
{
    V9X_D3D_ALPHA_MASK *entry;

    if (surface == 0) {
        return;
    }
    entry = v9x_d3d_alpha_mask_find(surface);
    if (entry != 0) {
        entry->surface = 0;
        entry->key = 0ul;
    }
}
static V9X_D3DHAL_CALLBACKS2 v9x_d3d_callbacks2;
/* GUID_D3DCallbacks3's answer, served only at DDI 6. */
static V9X_D3DHAL_CALLBACKS3 v9x_d3d_callbacks3;
DWORD __stdcall V9xD3dClear2(V9X_D3DHAL_CLEAR2DATA *data);

static const V9X_D3D_ENGINE_OPS *v9x_d3d_selected_ops(v9x_u32 selection)
{
    switch (selection) {
    case V9X_D3D_SELECT_SOFTWARE:
        return &v9x_d3d_engine_soft;
    case V9X_D3D_SELECT_VIRGE:
        return &v9x_d3d_engine_virge;
    case V9X_D3D_SELECT_GEN3:
        return &v9x_d3d_engine_i9xx;
    case V9X_D3D_SELECT_MACH64:
        return &v9x_d3d_engine_mach64;
    case V9X_D3D_SELECT_RAGE2:
        return &v9x_d3d_engine_rage2;
    case V9X_D3D_SELECT_SIS6326:
        return &v9x_d3d_engine_sis6326;
    case V9X_D3D_SELECT_MGA:
        return &v9x_d3d_engine_mga;
    case V9X_D3D_SELECT_MGA16:
        return &v9x_d3d_engine_mga16;
    case V9X_D3D_SELECT_TDFX:
        return &v9x_d3d_engine_tdfx;
    case V9X_D3D_SELECT_GEN75:
        return &v9x_d3d_engine_hsw;
    case V9X_D3D_SELECT_GEN7:
        return &v9x_d3d_engine_hsw_ivb;
    case V9X_D3D_SELECT_GEN6:
        return &v9x_d3d_engine_hsw_snb;
    case V9X_D3D_SELECT_GEN4:
        return &v9x_d3d_engine_g4;
    case V9X_D3D_SELECT_R128:
        return &v9x_d3d_engine_r128;
    case V9X_D3D_SELECT_EVERGREEN:
        return &v9x_d3d_engine_eg;
    case V9X_D3D_SELECT_EVERGREEN_TRINITY:
        return &v9x_d3d_engine_eg_trinity;
    case V9X_D3D_SELECT_VI:
        return &v9x_d3d_engine_vi;
    case V9X_D3D_SELECT_VI_OLAND:
        return &v9x_d3d_engine_vi_oland;
    case V9X_D3D_SELECT_VI_CARRIZO:
        return &v9x_d3d_engine_vi_carrizo;
    case V9X_D3D_SELECT_VI_GFX9:
        return &v9x_d3d_engine_vi_gfx9;
    case V9X_D3D_SELECT_NV3:
        return &v9x_d3d_engine_nv3;
    case V9X_D3D_SELECT_RS690:
        return &v9x_d3d_engine_rs690;
    case V9X_D3D_SELECT_RS690_X600:
        return &v9x_d3d_engine_rs690_x600;
    case V9X_D3D_SELECT_R600:
        return &v9x_d3d_engine_r6;
    case V9X_D3D_SELECT_NV50:
        return &v9x_d3d_engine_nv50;
    case V9X_D3D_SELECT_GA102:
        return &v9x_d3d_engine_ga102;
    case V9X_D3D_SELECT_GF108:
        return &v9x_d3d_engine_gf108;
    case V9X_D3D_SELECT_RV280:
        return &v9x_d3d_engine_rv280;
    case V9X_D3D_SELECT_NV34:
        return &v9x_d3d_engine_nv34;
    case V9X_D3D_SELECT_SVGA3D:
        return &v9x_d3d_engine_svga;
    default:
        return 0;
    }
}

/*
 * Which engine draws for this chip.
 *
 * The same shape as ddhal_core.c's v9x_engine32(), and for the same reason:
 * one HAL binary carries every engine and every family links it, so the
 * engine_type the 16-bit side filled in is what decides whose code runs. A
 * chip with no D3D implementation resolves null here and every entry point
 * below declines, which is a second gate behind the 16-bit capability clamp
 * rather than a replacement for it.
 */
const V9X_D3D_ENGINE_OPS *v9x_d3d_engine(void)
{
    if (v9x_hal == 0 || (v9x_hal->engine.flags & V9X_DD_ENGINE_VALID) == 0ul) {
        return 0;
    }
    /*
     * The software rasterizer by capability, then the chip by engine_type;
     * d3d_select.c holds the rule and its test. Gen3 resolves and then
     * reports itself not ready until its submission path is trusted.
     */
    return v9x_d3d_selected_ops(
        v9x_d3d_select_engine(1, v9x_hal->engine.engine_type,
                              v9x_hal->engine.engine_caps));
}

/*
 * Haswell's engine or Ivy Bridge's: the same d3d_hsw.c, whose render
 * engine clears (v9x_d3d_hsw_color_fill) and shadows both run on.
 */
static int v9x_d3d_engine_gen7(void)
{
    const V9X_D3D_ENGINE_OPS *ops = v9x_d3d_engine();

    return ops == &v9x_d3d_engine_hsw || ops == &v9x_d3d_engine_hsw_ivb;
}

/*
 * How wide a depth pixel is on this chip, for the 2D side's depth fill.
 *
 * Resolved through v9x_d3d_engine() rather than v9x_d3d_publish_engine(),
 * because this is asked at blit time, when the descriptor is valid and the
 * answer must be the fitted chip's. Zero on a chip with no D3D engine, which
 * is what makes DDBLT_DEPTHFILL decline there: a card with no depth buffers
 * can be asked to clear one only by a caller that has gone wrong.
 */
/*
 * A depth surface's cell, from its own pixel format.
 *
 * DirectDraw records the depth a Z surface was made at in ddpfSurface,
 * DDPF_ZBUFFER with the bit depth in the RGB bit-count slot. A surface
 * that carries no format of its own is taken as the engine's 16-bit one,
 * which is what every depth surface was before 32-bit ones existed. 32
 * bits is 4 bytes only on an engine with depth32_bits; any other size, or
 * 32 on an engine without, is 0, which refuses it. A stencil format is the
 * engine's 32-bit cell with its stencil and nothing else. The rule is
 * v9x_texfmt_depth_cell (texfmt.h), host-tested; CanCreateSurface asks it
 * too, through v9x_d3d_depth_format_bytes.
 */
static DWORD v9x_d3d_depth_format_cell(const V9X_D3D_ENGINE_LIMITS *limits,
                                       const V9X_DDPIXELFORMAT *format)
{
    struct v9x_texfmt want;

    if (format == 0) {
        return v9x_texfmt_depth_cell(0, limits->depth_bits_per_pixel,
                                     limits->depth32_bits,
                                     limits->stencil_bits);
    }
    want.flags = format->dwFlags;
    want.bits = format->dwRGBBitCount;
    want.red = format->dwRBitMask;
    want.green = format->dwGBitMask;
    want.blue = format->dwBBitMask;
    want.alpha = format->dwRGBAlphaBitMask;
    return v9x_texfmt_depth_cell(&want, limits->depth_bits_per_pixel,
                                 limits->depth32_bits, limits->stencil_bits);
}

static DWORD v9x_d3d_depth_cell_bytes(const V9X_D3D_ENGINE_LIMITS *limits,
                                      const V9X_DD_SURFACE_LCL *surface)
{
    if (surface == 0 || surface->lpGbl == 0 ||
        (surface->dwFlags & V9X_DDRAWISURF_HASPIXELFORMAT) == 0ul) {
        return v9x_d3d_depth_format_cell(limits, 0);
    }
    return v9x_d3d_depth_format_cell(limits, &surface->lpGbl->ddpfSurface);
}

static void v9x_d3d_context_stencil_defaults(V9X_D3D_CONTEXT *context);

/* Bits of stencil in a depth surface v9x_d3d_depth_cell_bytes accepted:
 * the engine's stencil_bits for a DDPF_STENCILBUFFER format, else 0. */
static DWORD v9x_d3d_depth_cell_stencil(const V9X_D3D_ENGINE_LIMITS *limits,
                                        const V9X_DD_SURFACE_LCL *surface)
{
    const V9X_DDPIXELFORMAT *format;

    if (surface == 0 || surface->lpGbl == 0 ||
        (surface->dwFlags & V9X_DDRAWISURF_HASPIXELFORMAT) == 0ul) {
        return 0ul;
    }
    format = &surface->lpGbl->ddpfSurface;
    if ((format->dwFlags & V9X_DDPF_STENCILBUFFER) == 0ul) {
        return 0ul;
    }
    return limits->stencil_bits;
}

void v9x_d3d_zs_layout(DWORD *depth_mask, DWORD *stencil_mask,
                       DWORD *stencil_shift)
{
    const V9X_D3D_ENGINE_OPS *ops = v9x_d3d_engine();
    v9x_u32 depth;
    v9x_u32 stencil;
    v9x_u32 shift;

    v9x_d3d_state_zs_layout(24ul, 8ul,
                            ops != 0 && ops->limits != 0
                                ? ops->limits->depth32_shift : 0ul,
                            &depth, &stencil, &shift);
    *depth_mask = depth;
    *stencil_mask = stencil;
    *stencil_shift = shift;
}

/* Only the D24S8 layout: 24 bits of depth and an 8-bit stencil beside it
 * (above it on Gen3, below it on the FX 5200: v9x_d3d_zs_layout), the one
 * masked fills (blt_mask.h) and Gen3's blitter channels cut. */
int v9x_d3d_depth_has_stencil(const V9X_DD_SURFACE_LCL *surface)
{
    const V9X_D3D_ENGINE_OPS *ops = v9x_d3d_engine();

    if (ops == 0 || ops->limits == 0 ||
        ops->limits->depth32_bits != 24ul ||
        ops->limits->stencil_bits != 8ul ||
        v9x_d3d_depth_cell_bytes(ops->limits, surface) != 4ul) {
        return 0;
    }
    return v9x_d3d_depth_cell_stencil(ops->limits, surface) != 0ul;
}

DWORD v9x_d3d_depth_bytes_per_pixel(const V9X_DD_SURFACE_LCL *surface)
{
    const V9X_D3D_ENGINE_OPS *ops = v9x_d3d_engine();

    if (ops == 0 || ops->limits == 0) {
        return 0ul;
    }
    return v9x_d3d_depth_cell_bytes(ops->limits, surface);
}

DWORD v9x_d3d_depth_format_bytes(const V9X_DDPIXELFORMAT *format)
{
    const V9X_D3D_ENGINE_OPS *ops = v9x_d3d_engine();

    if (ops == 0 || ops->limits == 0) {
        return 0ul;
    }
    return v9x_d3d_depth_format_cell(ops->limits, format);
}

/* The fitted engine's depth32_bits: how many bits of a 32-bit depth cell
 * hold depth, 0 with no engine or none taking one. */
static DWORD v9x_d3d_depth32_bits(void)
{
    const V9X_D3D_ENGINE_OPS *ops = v9x_d3d_engine();

    if (ops == 0 || ops->limits == 0) {
        return 0ul;
    }
    return ops->limits->depth32_bits;
}

/* Whether the fitted engine's depth buffers are tiled (the limits'
 * depth_tiled); zero on a chip with no D3D engine. */
int v9x_d3d_depth_tiled(void)
{
    const V9X_D3D_ENGINE_OPS *ops = v9x_d3d_engine();

    if (ops == 0 || ops->limits == 0) {
        return 0;
    }
    return ops->limits->depth_tiled != 0ul;
}

/* The depth grab's header: magic, then the surface's width, height, pitch
 * in bytes, cell bytes, stencil flag, offset in the frame buffer, and the
 * bytes that follow. */
#define V9X_D3D_ZGRAB_MAGIC        0x4252475aul  /* "ZGRB" */
#define V9X_D3D_ZGRAB_HEADER_WORDS 8u
/* What follows: the depth rows on the 32-row block a SW_4KB_Z buffer
 * keeps, and a D24S8's stencil plane after them (gfx9_zorder.h), at most
 * this much; enough for an 800x600 D24S8 with room to spare. */
#define V9X_D3D_ZGRAB_ROW_ALIGN    64ul
#define V9X_D3D_ZGRAB_MAX_BYTES    0x00800000ul

/*
 * The frame grab's draw half (diagnostic, same record): GTA SA's band holds
 * a depth plane at FD79xx in front of far scenery at FF79xx (M-VEYK4N boot
 * 271). With software vertex processing every draw arrives transformed, so
 * each draw's depth range and screen rectangle name the one that wrote it.
 * Recorded only while a grab is armed, the first V9X_D3D_DRAWLOG_ENTRIES
 * draws after each flip; the grab writes the frame it shows. HAL statics
 * are shared by every process, so each record carries its process.
 */
#define V9X_D3D_DRAWLOG_ENTRIES 4096u
#define V9X_D3D_DRAWLOG_WORDS   32u
#define V9X_D3D_DRAWLOG_MAGIC   0x57415244ul  /* "DRAW" */
#define V9X_D3D_DRAWLOG_HEADER_WORDS 8u
/* Vertices one record reads at most; the rest of a draw is not scanned. */
#define V9X_D3D_DRAWLOG_SCAN_MAX 65536ul

static DWORD v9x_d3d_drawlog[V9X_D3D_DRAWLOG_ENTRIES][V9X_D3D_DRAWLOG_WORDS];
static DWORD v9x_d3d_drawlog_seq;
/* Draws seen after flip v9x_d3d_drawlog_seq; may exceed the entries. */
static DWORD v9x_d3d_drawlog_seen;
/*
 * The first V9X_D3D_DRAWLOG_VERT_DRAWS records' vertices as the draw uses
 * them (x, y, z, rhw float bits, up to V9X_D3D_DRAWLOG_VERT_MAX each),
 * written after the records: GTA's sky (records 19-22 on boot 276) covers
 * the screen by its ranges, yet far scenery shows outside the band, so
 * where its triangles fall needs the corners themselves.
 */
#define V9X_D3D_DRAWLOG_VERT_DRAWS 128u
#define V9X_D3D_DRAWLOG_VERT_MAX   64u
static DWORD v9x_d3d_drawlog_verts[V9X_D3D_DRAWLOG_VERT_DRAWS]
                                  [V9X_D3D_DRAWLOG_VERT_MAX * 4u];

/* The state record being filled (v9x_d3d_drawlog_state), 0 when the last
 * record taken was of another kind. */
static DWORD *v9x_d3d_drawlog_states;

/* A float's bits as an unsigned key that sorts as the float does. */
static DWORD v9x_d3d_drawlog_key(DWORD bits)
{
    if ((bits & 0x80000000ul) != 0ul) {
        return ~bits;
    }
    return bits | 0x80000000ul;
}

static void v9x_d3d_drawlog_extend(DWORD *record, DWORD at, DWORD bits)
{
    if (v9x_d3d_drawlog_key(bits) < v9x_d3d_drawlog_key(record[at])) {
        record[at] = bits;
    }
    if (v9x_d3d_drawlog_key(bits) > v9x_d3d_drawlog_key(record[at + 1u])) {
        record[at + 1u] = bits;
    }
}

/* The vertices a draw of count primitives uses (Direct3D's own counts). */
static DWORD v9x_d3d_drawlog_vertices(DWORD primitive, DWORD count)
{
    switch (primitive) {
    case V9X_D3DPT_POINTLIST:
        return count;
    case V9X_D3DPT_LINELIST:
        return count * 2ul;
    case V9X_D3DPT_LINESTRIP:
        return count + 1ul;
    case V9X_D3DPT_TRIANGLELIST:
        return count * 3ul;
    default:
        return count + 2ul;
    }
}

/*
 * One record: 0 the flip it follows; 1 op | path << 8 | primitive << 16
 * (path 0 fixed function, 1 a 1.x shader or the stages' own program, 2 a
 * 2.0 shader); 2 primitives;
 * 3 vertices read; 4 FVF; 5 pixel shader handle; 6 ZENABLE | ZWRITE << 8 |
 * ZFUNC << 16 | ALPHABLENDENABLE << 24; 7 SRCBLEND | DESTBLEND << 16;
 * 8-13 float bits of z min, z max, x min, x max, y min, y max; 14 the
 * target's offset; 15 the depth's offset, FFFFFFFF with none. The
 * position is the first four floats of a transformed vertex.
 */
/* The next record of the frame, with the fields every kind shares set
 * (0, 6, 7, 14, 15, the ranges empty); 0 when no grab is armed or the
 * frame's records are full. */
static DWORD *v9x_d3d_drawlog_slot(const V9X_D3D_CONTEXT *context)
{
    DWORD *record;
    DWORD seq;
    DWORD k;

    if (v9x_hal == 0 || v9x_hal->d3d_diagnostics.frame_grab_remaining == 0ul) {
        return 0;
    }
    seq = v9x_present_sequence();
    if (seq != v9x_d3d_drawlog_seq) {
        v9x_d3d_drawlog_seq = seq;
        v9x_d3d_drawlog_seen = 0ul;
    }
    if (v9x_d3d_drawlog_seen++ >= V9X_D3D_DRAWLOG_ENTRIES) {
        return 0;
    }
    record = v9x_d3d_drawlog[v9x_d3d_drawlog_seen - 1ul];
    for (k = 0u; k < V9X_D3D_DRAWLOG_WORDS; ++k) {
        record[k] = 0ul;
    }
    v9x_d3d_drawlog_states = 0;
    record[0] = seq;
    record[6] = (context->z_enable & 0xfful) |
                ((context->z_write & 0xfful) << 8) |
                ((context->z_func & 0xfful) << 16) |
                ((context->alpha_blend_enable & 0xfful) << 24);
    record[7] = (context->src_blend & 0xfffful) |
                ((context->dest_blend & 0xfffful) << 16);
    /* Empty ranges: min above max, so the first vertex sets both. */
    for (k = 8u; k < 14u; k += 2u) {
        record[k] = 0x7f800000ul;
        record[k + 1u] = 0xff800000ul;
    }
    record[14] = context->target_offset;
    record[15] = context->zbuffer != 0 ? context->depth_offset : 0xfffffffful;
    return record;
}

/*
 * A Clear2 in the frame's sequence, so its place among the draws shows:
 * 1 V9X_D3D_DRAWLOG_CLEAR | flags << 8 (D3DCLEAR_*); 2 rectangles; 4 the
 * colour; 5 the stencil value; 8 and 9 the depth value's float bits; 10-13
 * the rectangles' union as floats. The caller has saved the FPU.
 */
#define V9X_D3D_DRAWLOG_CLEAR 0xfful

static void v9x_d3d_drawlog_clear(const V9X_D3D_CONTEXT *context,
                                  const V9X_D3DHAL_CLEAR2DATA *data)
{
    DWORD *record = v9x_d3d_drawlog_slot(context);
    LONG box[4];
    float edge;
    DWORD r;
    DWORD k;

    if (record == 0) {
        return;
    }
    record[1] = V9X_D3D_DRAWLOG_CLEAR | ((data->dwFlags & 0xfful) << 8);
    record[2] = data->dwNumRects;
    record[4] = data->dwFillColor;
    record[5] = data->dwFillStencil;
    record[8] = *(const DWORD *)&data->dvFillDepth;
    record[9] = record[8];
    if (data->dwNumRects == 0ul) {
        return;
    }
    box[0] = data->lpRects[0].x1;
    box[1] = data->lpRects[0].y1;
    box[2] = data->lpRects[0].x2;
    box[3] = data->lpRects[0].y2;
    for (r = 1ul; r < data->dwNumRects; ++r) {
        const V9X_D3DRECT *rect = &data->lpRects[r];

        box[0] = rect->x1 < box[0] ? rect->x1 : box[0];
        box[1] = rect->y1 < box[1] ? rect->y1 : box[1];
        box[2] = rect->x2 > box[2] ? rect->x2 : box[2];
        box[3] = rect->y2 > box[3] ? rect->y2 : box[3];
    }
    /* x1, x2, y1, y2 into the x and y range fields. */
    for (k = 0u; k < 4u; ++k) {
        edge = (float)box[k == 0u ? 0 : (k == 1u ? 2 : (k == 2u ? 1 : 3))];
        record[10u + k] = *(const DWORD *)&edge;
    }
}

/*
 * Render states in the frame's sequence: 1 V9X_D3D_DRAWLOG_STATE | pairs
 * << 8; 2-13 up to six state, value pairs, consecutive states sharing a
 * record. GTA's sky draws with ZWRITE on and ZFUNC ALWAYS at depth 0.990,
 * which hides every far object after it; what the runtime sent around it
 * is the evidence.
 */
#define V9X_D3D_DRAWLOG_STATE     0xfeul
#define V9X_D3D_DRAWLOG_STATE_MAX 6ul

static void v9x_d3d_drawlog_state(const V9X_D3D_CONTEXT *context,
                                  DWORD state, DWORD value)
{
    DWORD *record = v9x_d3d_drawlog_states;
    DWORD pairs;

    if (record == 0 ||
        ((record[1] >> 8) & 0xfful) >= V9X_D3D_DRAWLOG_STATE_MAX ||
        record[0] != v9x_present_sequence()) {
        record = v9x_d3d_drawlog_slot(context);
        if (record == 0) {
            return;
        }
        record[1] = V9X_D3D_DRAWLOG_STATE;
        v9x_d3d_drawlog_states = record;
    }
    pairs = (record[1] >> 8) & 0xfful;
    record[2ul + pairs * 2ul] = state;
    record[3ul + pairs * 2ul] = value;
    record[1] = V9X_D3D_DRAWLOG_STATE | ((pairs + 1ul) << 8);
}

/*
 * VIEWPORTINFO (x, y, width, height into 2-5) or ZRANGE (MinZ, MaxZ float
 * bits into 8 and 9) in the frame's sequence: 1 V9X_D3D_DRAWLOG_VIEW | op
 * << 8.
 */
#define V9X_D3D_DRAWLOG_VIEW 0xfdul

static void v9x_d3d_drawlog_view(const V9X_D3D_CONTEXT *context, v9x_u32 op,
                                 const DWORD *words, DWORD count)
{
    DWORD *record;
    const DWORD *last;
    DWORD k;

    if (count == 0ul) {
        return;
    }
    record = v9x_d3d_drawlog_slot(context);
    if (record == 0) {
        return;
    }
    record[1] = V9X_D3D_DRAWLOG_VIEW | ((op & 0xfful) << 8);
    if (op == V9X_DP2OP_ZRANGE) {
        last = words + (count - 1ul) * 2ul;
        record[8] = last[0];
        record[9] = last[1];
        return;
    }
    last = words + (count - 1ul) * 4ul;
    for (k = 0ul; k < 4ul; ++k) {
        record[2ul + k] = last[k];
    }
}

/*
 * A target binding in the frame's sequence: 1 V9X_D3D_DRAWLOG_TARGET |
 * route << 8 (1 the DP2 records, 2 the SetRenderTarget callback); 2 the
 * context's DDI 8 flag; 3 ZENABLE | ZWRITEENABLE << 8 before the binding;
 * 6 the same field after it, as every record's; 14 and 15 the new target
 * and depth. GTA's sky still drew with depth on in one frame of boot 278
 * after the DP2 route kept the states; which route bound that frame's
 * target is the question.
 */
#define V9X_D3D_DRAWLOG_TARGET          0xfcul
#define V9X_D3D_DRAWLOG_TARGET_DP2      1ul
#define V9X_D3D_DRAWLOG_TARGET_CALLBACK 2ul

static void v9x_d3d_drawlog_target(const V9X_D3D_CONTEXT *context,
                                   DWORD route, DWORD z_enable, DWORD z_write)
{
    DWORD *record = v9x_d3d_drawlog_slot(context);

    if (record == 0) {
        return;
    }
    record[1] = V9X_D3D_DRAWLOG_TARGET | (route << 8);
    record[2] = context->ddi8;
    record[3] = (z_enable & 0xfful) | ((z_write & 0xfful) << 8);
}

static V9X_D3D_SURFACE_HANDLE *v9x_d3d_ddi7_surface(
    const V9X_D3D_CONTEXT *context, DWORD handle);

/*
 * What the stages of a DDI 8 or 9 draw were set to, in the record's words
 * 16 to 31: 16 the ops, a byte each - stage 0's colour and alpha, stage
 * 1's; 17 and 18 the two stages' arguments, a byte each - colour 1 and 2,
 * alpha 1 and 2; 19 the texture factor; 20 and 21 the first vertex's two
 * words after its position, the colours where the format has both; 22 to
 * 24 and 25 to 27 each stage's texture: its handle, its width and height,
 * and its FourCC or alpha mask; 28 specular, fog and alpha test.
 */
#define V9X_D3D_DRAWLOG_STAGES 16u

static DWORD v9x_d3d_drawlog_four(DWORD a, DWORD b, DWORD c, DWORD d)
{
    return (a & 0xfful) | ((b & 0xfful) << 8) | ((c & 0xfful) << 16) |
           ((d & 0xfful) << 24);
}

static void v9x_d3d_drawlog_stages(const V9X_D3D_CONTEXT *context,
                                   const V9X_DP2_DRAW *draw, DWORD *words)
{
    const V9X_D3D_SURFACE_HANDLE *entry;
    const V9X_DD_SURFACE_LCL *surface;
    const DWORD *first;
    DWORD stage;

    words[0] = v9x_d3d_drawlog_four(
        context->stage_color_op, context->stage_alpha_op,
        context->stage1_color_op, context->stage1_alpha_op);
    words[1] = v9x_d3d_drawlog_four(
        context->stage_color_arg1, context->stage_color_arg2,
        context->stage_alpha_arg1, context->stage_alpha_arg2);
    words[2] = v9x_d3d_drawlog_four(
        context->stage1_color_arg1, context->stage1_color_arg2,
        context->stage1_alpha_arg1, context->stage1_alpha_arg2);
    words[3] = context->texture_factor;
    if (draw->indices == 0 && draw->first < draw->vertex_count &&
        draw->vertex_stride >= 24ul) {
        first = (const DWORD *)(draw->vertices +
                                draw->first * draw->vertex_stride);
        words[4] = first[4];
        words[5] = first[5];
    }
    for (stage = 0ul; stage < 2ul; ++stage) {
        words[6ul + stage * 3ul] = context->ddi8_ps_stage[stage].texture;
        entry = v9x_d3d_ddi7_surface(context,
                                     context->ddi8_ps_stage[stage].texture);
        if (entry == 0 || entry->surface == 0) {
            continue;
        }
        surface = (const V9X_DD_SURFACE_LCL *)entry->surface;
        if (surface->lpGbl == 0) {
            continue;
        }
        words[7ul + stage * 3ul] = (DWORD)surface->lpGbl->wWidth |
                                   ((DWORD)surface->lpGbl->wHeight << 16);
        words[8ul + stage * 3ul] =
            (surface->lpGbl->ddpfSurface.dwFlags & V9X_DDPF_RGB) != 0ul
                ? surface->lpGbl->ddpfSurface.dwRGBAlphaBitMask
                : surface->lpGbl->ddpfSurface.dwFourCC;
    }
    words[12] = (context->specular_enable != 0ul ? 1ul : 0ul) |
                (context->fog_enable != 0ul ? 2ul : 0ul) |
                (context->alpha_test_enable != 0ul ? 4ul : 0ul);
}

static void v9x_d3d_drawlog_record(const V9X_D3D_CONTEXT *context,
                                   v9x_u32 op, DWORD path,
                                   const V9X_DP2_DRAW *draw)
{
    DWORD *record = v9x_d3d_drawlog_slot(context);
    DWORD slot = v9x_d3d_drawlog_seen - 1ul;
    DWORD wanted;
    DWORD read = 0ul;
    DWORD k;

    if (record == 0) {
        return;
    }
    record[1] = (op & 0xfful) | (path << 8) | ((draw->primitive & 0xfful) << 16);
    record[2] = draw->count;
    record[4] = context->ddi8_fvf;
    record[5] = context->ddi8_ps;
    v9x_d3d_drawlog_stages(context, draw, &record[V9X_D3D_DRAWLOG_STAGES]);

    wanted = v9x_d3d_drawlog_vertices(draw->primitive, draw->count);
    if (wanted > V9X_D3D_DRAWLOG_SCAN_MAX) {
        wanted = V9X_D3D_DRAWLOG_SCAN_MAX;
    }
    for (k = 0ul; k < wanted; ++k) {
        DWORD vertex;
        const DWORD *position;

        if (draw->indices != 0) {
            DWORD at = draw->first + k;
            v9x_s32 index;

            if (at >= draw->index_count) {
                break;
            }
            index = draw->index_bytes == 4ul
                ? (v9x_s32)((const v9x_u32 *)draw->indices)[at]
                : (v9x_s32)((const v9x_u16 *)draw->indices)[at];
            index += draw->base;
            if (index < 0l) {
                continue;
            }
            vertex = (DWORD)index;
        } else {
            vertex = draw->first + k;
        }
        if (vertex >= draw->vertex_count) {
            continue;
        }
        position = (const DWORD *)(draw->vertices +
                                   vertex * draw->vertex_stride);
        v9x_d3d_drawlog_extend(record, 8u, position[2]);
        v9x_d3d_drawlog_extend(record, 10u, position[0]);
        v9x_d3d_drawlog_extend(record, 12u, position[1]);
        if (slot < V9X_D3D_DRAWLOG_VERT_DRAWS &&
            read < V9X_D3D_DRAWLOG_VERT_MAX) {
            DWORD *corner = &v9x_d3d_drawlog_verts[slot][read * 4ul];

            corner[0] = position[0];
            corner[1] = position[1];
            corner[2] = position[2];
            corner[3] = position[3];
        }
        ++read;
    }
    record[3] = read;
}

/* The grabbed frame's draws: those recorded after the flip before this
 * one, when the log holds that frame. */
static void v9x_d3d_frame_grab_draws(DWORD index)
{
    char path[] = V9X_DIAG_DRAWLOG_BIN;
    DWORD header[V9X_D3D_DRAWLOG_HEADER_WORDS];
    DWORD frame = v9x_present_sequence() - 1ul;
    DWORD kept;
    DWORD written = 0ul;
    HANDLE file;

    if (v9x_d3d_drawlog_seq != frame) {
        v9x_d3d_ddi7_log("drawlog-none", index, frame, v9x_d3d_drawlog_seq,
                         0ul);
        return;
    }
    kept = v9x_d3d_drawlog_seen < V9X_D3D_DRAWLOG_ENTRIES
        ? v9x_d3d_drawlog_seen : V9X_D3D_DRAWLOG_ENTRIES;
    header[0] = V9X_D3D_DRAWLOG_MAGIC;
    header[1] = V9X_D3D_DRAWLOG_WORDS;
    header[2] = frame;
    header[3] = v9x_d3d_drawlog_seen;
    header[4] = kept;
    header[5] = v9x_hal->fb.width;
    header[6] = v9x_hal->fb.height;
    /* The vertex block's draws; each V9X_D3D_DRAWLOG_VERT_MAX x 4 words,
     * of which the record's word 3 (up to the maximum) are filled. */
    header[7] = kept < V9X_D3D_DRAWLOG_VERT_DRAWS
        ? kept : V9X_D3D_DRAWLOG_VERT_DRAWS;

    path[sizeof(path) - 6u] = (char)('0' + index);
    file = v9x_debug_file(path, 0ul, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL);
    if (file == INVALID_HANDLE_VALUE || file == 0) {
        v9x_d3d_ddi7_log("drawlog-open", index, 0ul, 0ul, 0ul);
        return;
    }
    (void)WriteFile(file, header, sizeof(header), &written, 0);
    (void)WriteFile(file, v9x_d3d_drawlog,
                    kept * V9X_D3D_DRAWLOG_WORDS * sizeof(DWORD), &written, 0);
    (void)WriteFile(file, v9x_d3d_drawlog_verts,
                    header[7] * V9X_D3D_DRAWLOG_VERT_MAX * 4ul * sizeof(DWORD),
                    &written, 0);
    (void)CloseHandle(file);
    v9x_d3d_ddi7_log("drawlog", index, frame, v9x_d3d_drawlog_seen, kept);
}

/*
 * The frame grab's depth half (diagnostic, docs\issues\2026-12-19-cezanne-
 * gta-sa-quits-before-menu.md): GTA SA's white band on the Cezanne steps in
 * 32-pixel units, the shape of SW_4KB_Z blocks, so the depth buffer as the
 * engine left it is the evidence. Written raw, as the engine holds it, for
 * the host to decode; only when a grab is armed, at the flip that grabs.
 * The rows are rounded up generously rather than per family: past the
 * allocation is other video memory, harmless to read.
 */
void v9x_d3d_frame_grab_depth(DWORD index)
{
    char path[] = V9X_DIAG_ZGRAB_BIN;
    DWORD header[V9X_D3D_ZGRAB_HEADER_WORDS];
    const V9X_D3D_CONTEXT *context = 0;
    V9X_DD_SURFACE_LCL *zbuffer;
    DWORD pid = GetCurrentProcessId();
    DWORD offset;
    DWORD pitch;
    DWORD rows;
    DWORD bytes;
    DWORD written = 0ul;
    HANDLE file;
    DWORD i;

    if (v9x_hal == 0 || v9x_hal->fb.linear_base == 0ul || index > 9ul) {
        return;
    }
    v9x_d3d_frame_grab_draws(index);
    for (i = 0ul; i < V9X_D3D_CONTEXT_COUNT; ++i) {
        if (v9x_d3d_contexts[i].active != 0ul &&
            v9x_d3d_contexts[i].pid == pid &&
            v9x_d3d_contexts[i].zbuffer != 0) {
            context = &v9x_d3d_contexts[i];
        }
    }
    /* No context of this process has depth bound at the flip: the last
     * depth surface this process bound, which is the frame's. */
    if (context != 0) {
        zbuffer = context->zbuffer;
    } else if (v9x_d3d_grab_depth_surface != 0 &&
               v9x_d3d_grab_depth_pid == pid) {
        zbuffer = v9x_d3d_grab_depth_surface;
    } else {
        v9x_d3d_ddi7_log("zgrab-none", index, pid, v9x_d3d_grab_depth_pid,
                         (DWORD)v9x_d3d_grab_depth_surface);
        return;
    }
    if (zbuffer->lpGbl == 0 || zbuffer->lpGbl->lPitch <= 0l) {
        v9x_d3d_ddi7_log("zgrab-unplaced", index, (DWORD)zbuffer, 0ul, 0ul);
        return;
    }
    offset = v9x_surface_offset(zbuffer);
    pitch = (DWORD)zbuffer->lpGbl->lPitch;
    rows = ((DWORD)zbuffer->lpGbl->wHeight + V9X_D3D_ZGRAB_ROW_ALIGN - 1ul) &
           ~(V9X_D3D_ZGRAB_ROW_ALIGN - 1ul);
    bytes = pitch * rows;
    if (v9x_d3d_depth_has_stencil(zbuffer)) {
        bytes += bytes / 4ul + pitch * V9X_D3D_ZGRAB_ROW_ALIGN;
    }
    if (bytes > V9X_D3D_ZGRAB_MAX_BYTES) {
        bytes = V9X_D3D_ZGRAB_MAX_BYTES;
    }
    if (offset == 0xfffffffful || offset >= v9x_hal->fb.vram_bytes) {
        v9x_d3d_ddi7_log("zgrab-offset", index, offset,
                         v9x_hal->fb.vram_bytes, 0ul);
        return;
    }
    if (bytes > v9x_hal->fb.vram_bytes - offset) {
        bytes = v9x_hal->fb.vram_bytes - offset;
    }
    header[0] = V9X_D3D_ZGRAB_MAGIC;
    header[1] = (DWORD)zbuffer->lpGbl->wWidth;
    header[2] = (DWORD)zbuffer->lpGbl->wHeight;
    header[3] = pitch;
    header[4] = v9x_d3d_depth_bytes_per_pixel(zbuffer);
    header[5] = v9x_d3d_depth_has_stencil(zbuffer) ? 1ul : 0ul;
    header[6] = offset;
    header[7] = bytes;

    path[sizeof(path) - 6u] = (char)('0' + index);
    file = v9x_debug_file(path, 0ul, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL);
    if (file == INVALID_HANDLE_VALUE || file == 0) {
        v9x_d3d_ddi7_log("zgrab-open", index, 0ul, 0ul, 0ul);
        return;
    }
    (void)WriteFile(file, header, sizeof(header), &written, 0);
    (void)WriteFile(file, (const void *)(v9x_hal->fb.linear_base + offset),
                    bytes, &written, 0);
    (void)CloseHandle(file);
    /* The last argument: 1 when a context had the surface bound at the
     * flip, 0 when it came from the last binding. */
    v9x_d3d_ddi7_log("zgrab", index, offset, bytes, context != 0 ? 1ul : 0ul);
}

/* A DDBLT_DEPTHFILL value as the fitted engine's depth buffer holds it
 * (v9x_d3d_state_depth_fill); unchanged on a chip with no D3D engine. */
DWORD v9x_d3d_depth_fill_value(DWORD value, DWORD bytes_per_pixel)
{
    const V9X_D3D_ENGINE_OPS *ops = v9x_d3d_engine();

    if (ops == 0 || ops->limits == 0) {
        return value;
    }
    /* A 32-bit cell holds depth32_bits of depth; the fill is masked to
     * them, so the full-scale 0xFFFFFFFF the runtime sends for a 32-bit
     * Z buffer is the far plane. */
    if (bytes_per_pixel == 4ul && ops->limits->depth32_bits != 0ul) {
        return v9x_d3d_state_depth_fill(value, ops->limits->depth32_bits,
                                        0ul) << ops->limits->depth32_shift;
    }
    return v9x_d3d_state_depth_fill(value,
                                    ops->limits->depth_bits_per_pixel,
                                    ops->limits->depth_fill_shift);
}

/*
 * Re-read the render target's address from DirectDraw before it is used.
 *
 * A flip does not move pixels: DDRAW swaps the fpVidMem of the front and
 * back surface objects, so the same back-buffer object the application (and
 * this context) holds points at a different page after every flip. The
 * address recorded at ContextCreate/SetRenderTarget is therefore right for
 * exactly one frame; from the second frame on, every other frame was being
 * rendered straight into the page on the monitor. Final Reality on the
 * emulated ViRGE flickered for that reason on 2026-09-03, after its flips
 * were correctly paced - the stock driver on the same emulator did not.
 *
 * The lookup is the one place every draw entry passes through, and both
 * engines read target_offset per draw, so this is the whole fix. Pitch,
 * size and format are the chain's, identical on both pages; an offset the
 * registers cannot express keeps the validated one rather than a sentinel.
 */
/*
 * A render target's offset: in stolen memory, or in the texture pool where
 * the engine renders there (limits->pool_targets, Gen3) and the surface is
 * not one the display scans out. A primary or flip-chain buffer is never
 * placed in the pool, and is not looked for there either. The caller still
 * bounds the footprint (v9x_surface_range_fits).
 */
static DWORD v9x_d3d_target_offset(const V9X_D3D_ENGINE_LIMITS *limits,
                                   const V9X_DD_SURFACE_LCL *target)
{
    if (limits != 0 && limits->pool_targets != 0ul &&
        (target->ddsCaps & (V9X_DDSCAPS_PRIMARYSURFACE |
                            V9X_DDSCAPS_BACKBUFFER |
                            V9X_DDSCAPS_FLIP)) == 0ul) {
        return v9x_surface_sample_offset(target);
    }
    return v9x_surface_offset(target);
}

static void v9x_d3d_refresh_target(V9X_D3D_CONTEXT *context)
{
    const V9X_D3D_ENGINE_OPS *ops = v9x_d3d_engine();
    DWORD offset;

    if (context->target == 0) {
        return;
    }
    offset = v9x_d3d_target_offset(ops != 0 ? ops->limits : 0,
                                   context->target);
    if (offset == 0xfffffffful) {
        return;
    }
    context->target_offset = offset;
    if (v9x_hal != 0) {
        v9x_hal->d3d_diagnostics.target_offset = offset;
        v9x_hal->d3d_diagnostics.target_pitch = context->pitch;
        v9x_hal->d3d_diagnostics.target_width = context->width;
        v9x_hal->d3d_diagnostics.target_height = context->height;
    }
}

/* The live context a handle names, nothing of its target read. */
static V9X_D3D_CONTEXT *v9x_d3d_context_find(DWORD handle)
{
    DWORD index;

    for (index = 0ul; index < V9X_D3D_CONTEXT_COUNT; ++index) {
        if ((DWORD)&v9x_d3d_contexts[index] == handle &&
            v9x_d3d_contexts[index].active != 0ul) {
            return &v9x_d3d_contexts[index];
        }
    }
    return 0;
}

static V9X_D3D_CONTEXT *v9x_d3d_context_from_handle(DWORD handle)
{
    V9X_D3D_CONTEXT *context = v9x_d3d_context_find(handle);

    if (context != 0) {
        v9x_d3d_refresh_target(context);
    }
    return context;
}

/*
 * Every draw batch, through one place, so the present trace records the
 * destination the engine was ACTUALLY given rather than whatever a later
 * context lookup happened to leave in the diagnostics. The context index
 * goes with it: a trace that cannot name the context cannot tell a second
 * context's target from the same context rebound.
 */
static const V9X_D3D_ENGINE_OPS *v9x_d3d_publish_engine(void);

/* Whether the published engine draws MODULATE2X on either unit of a
 * two-unit draw (limits->modulate2x). */
static int v9x_d3d_engine_modulate2x(void)
{
    const V9X_D3D_ENGINE_OPS *ops = v9x_d3d_publish_engine();

    return ops != 0 && ops->limits != 0 &&
           (ops->limits->modulate2x & V9X_D3D_MODULATE2X_TWO) != 0ul;
}

/* Whether stage 0 is a doubled texture times vertex colour
 * (v9x_d3d_state_stage0_modulate2x). */
static int v9x_d3d_stage0_is_modulate2x(const V9X_D3D_CONTEXT *context)
{
    V9X_D3D_STATE_STAGE stage0;

    stage0.color_op = context->stage_color_op;
    stage0.color_arg1 = context->stage_color_arg1;
    stage0.color_arg2 = context->stage_color_arg2;
    stage0.alpha_op = context->stage_alpha_op;
    stage0.alpha_arg1 = context->stage_alpha_arg1;
    stage0.alpha_arg2 = context->stage_alpha_arg2;
    return v9x_d3d_state_stage0_modulate2x(&stage0);
}

/* Whether this engine draws a doubled stage 0 on one stage itself. */
static int v9x_d3d_context_stage0_modulate2x(const V9X_D3D_ENGINE_OPS *ops,
                                             const V9X_D3D_CONTEXT *context)
{
    if (ops == 0 || ops->limits == 0 ||
        (ops->limits->modulate2x & V9X_D3D_MODULATE2X_ONE) == 0ul) {
        return 0;
    }
    return v9x_d3d_stage0_is_modulate2x(context);
}

/* Whether this engine draws stage 0 as a decal - the vertex's colour, the
 * texture's alpha (v9x_d3d_state_stage0_color_input) - and how the alpha
 * is taken. */
static int v9x_d3d_context_stage0_color_input(const V9X_D3D_ENGINE_OPS *ops,
                                              const V9X_D3D_CONTEXT *context,
                                              DWORD *alpha_op)
{
    V9X_D3D_STATE_STAGE stage0;
    v9x_u32 op = 0ul;

    if (ops == 0 || ops->limits == 0 || ops->limits->color_input == 0ul) {
        return 0;
    }
    stage0.color_op = context->stage_color_op;
    stage0.color_arg1 = context->stage_color_arg1;
    stage0.color_arg2 = context->stage_color_arg2;
    stage0.alpha_op = context->stage_alpha_op;
    stage0.alpha_arg1 = context->stage_alpha_arg1;
    stage0.alpha_arg2 = context->stage_alpha_arg2;
    if (!v9x_d3d_state_stage0_color_input(&stage0, &op)) {
        return 0;
    }
    *alpha_op = (DWORD)op;
    return 1;
}

/*
 * The batch as the neutral core describes it, from the context: the three
 * surfaces resolved here, because they are DirectDraw's, and the render
 * state through d3d_state.c, whose identity mapping the compiler checks.
 * An engine on ops->draw reads this and nothing else of the context.
 *
 * The texture is resolved once per batch rather than once per triangle as
 * the engines did through v9x_d3d_context_texture_surface, so the
 * draws_no_handle and draws_handle_unresolved counters count batches from
 * here on (docs\plans\opengl-1.1-icd.md, Phase 1b).
 */
static int v9x_d3d_target_alpha(const V9X_DD_SURFACE_LCL *target);

static void v9x_d3d_describe_draw(const V9X_D3D_ENGINE_OPS *ops,
                                  V9X_D3D_CONTEXT *context,
                                  V9X_R3D_DRAW *draw)
{
    V9X_D3D_STATE_RAW raw;

    draw->target.offset = context->target_offset;
    draw->target.pitch = context->pitch;
    draw->target.width = context->width;
    draw->target.height = context->height;
    draw->target.format = context->target_format;
    draw->target.object = context->target;
    /* An A8R8G8B8 target on an engine that keeps its alpha. */
    draw->target_alpha = v9x_d3d_target_alpha(context->target) ? 1ul : 0ul;
    draw->srgb_write = context->ddi9 != 0ul ? context->srgb_write : 0ul;
    draw->depth.offset = context->depth_offset;
    draw->depth.pitch = context->depth_pitch;
    draw->depth.width = context->width;
    draw->depth.height = context->height;
    draw->depth.format = context->depth_bytes == 4ul ? V9X_R3D_DEPTH_Z24X8
                                                     : V9X_R3D_DEPTH_Z16;
    draw->depth.object = context->zbuffer;
    draw->texture.object = v9x_d3d_context_texture_surface(context);
    /* Direct3D never states the render interface's explicit fields; zero
     * them, since `draw` is the caller's uninitialised local. */
    draw->texture.levels = 0;
    draw->texture.level_count = 0ul;
    draw->explicit_state = 0ul;
    draw->vertex_alpha_opaque = 0ul;
    draw->centre_offset = v9x_d3d_engine_centre(ops);
    draw->texture1.object = 0;
    draw->texture1.levels = 0;
    draw->texture1.level_count = 0ul;
    draw->texcoords1 = 0;
    raw.z_enable = context->z_enable;
    raw.z_write = context->z_write;
    raw.z_func = context->z_func;
    raw.alpha_blend_enable = context->alpha_blend_enable;
    raw.src_blend = context->src_blend;
    raw.dest_blend = context->dest_blend;
    raw.texture_min = context->texture_min;
    raw.texture_mag = context->texture_mag;
    raw.texture_blend = context->texture_blend;
    raw.texture_alpha_diffuse = context->texture_alpha_diffuse;
    raw.texture_address = context->texture_address;
    raw.texture_border = context->texture_border;
    raw.texture_wrap = context->texture_wrap;
    raw.wrap_u = context->wrap_u;
    raw.wrap_v = context->wrap_v;
    raw.shade_mode = context->shade_mode;
    raw.specular_enable = context->specular_enable;
    raw.fog_enable = context->fog_enable;
    raw.fog_color = context->fog_color;
    raw.alpha_test_enable = context->alpha_test_enable;
    raw.alpha_func = context->alpha_func;
    raw.alpha_ref = context->alpha_ref;
    raw.alpha_force = context->alpha_force;
    raw.color_key_enable = context->color_key_enable;
    raw.stencil_bits = context->stencil_bits;
    raw.stencil_enable = context->stencil_enable;
    raw.stencil_func = context->stencil_func;
    raw.stencil_ref = context->stencil_ref;
    raw.stencil_fail = context->stencil_fail;
    raw.stencil_zfail = context->stencil_zfail;
    raw.stencil_pass = context->stencil_pass;
    raw.stencil_mask = context->stencil_mask;
    raw.stencil_write_mask = context->stencil_write_mask;
    raw.blend_op = context->blend_op;
    raw.blend_factor = context->blend_factor;
    raw.color_write = context->color_write;
    raw.depth_bias = context->depth_bias;
    raw.slope_bias = context->slope_bias;
    /* ZBIAS, nearer for more, a step of a 16-bit depth buffer each - the
     * same depth whatever the buffer's format (2026-12-19) - and since
     * 2026-12-20 as many times the polygon's depth slope too, as Wine
     * draws DirectX 7's ZBIAS (glPolygonOffset(-zbias, -zbias), its
     * legacy depth bias): a decal's flat polygon and the surface under
     * it may differ across a pixel by more than a constant step. */
    if (raw.depth_bias == 0ul && raw.slope_bias == 0ul &&
        context->zbias != 0ul && context->zbias <= 16ul) {
        raw.depth_bias =
            v9x_d3d_float_bits(-(float)(long)context->zbias / 65536.0f);
        raw.slope_bias = v9x_d3d_float_bits(-(float)(long)context->zbias);
    }
    raw.texture_lod_bias = context->stage_lod_bias;
    raw.texture_address_u = context->texture_address_u;
    raw.texture_address_v = context->texture_address_v;
    raw.texture_anisotropy =
        context->stage_min == V9X_D3DTFN_ANISOTROPIC ? context->stage_max_aniso
                                                     : 0ul;
    raw.stencil_two_sided = context->stencil_two_sided;
    raw.stencil_ccw_func = context->stencil_ccw_func;
    raw.stencil_ccw_fail = context->stencil_ccw_fail;
    raw.stencil_ccw_zfail = context->stencil_ccw_zfail;
    raw.stencil_ccw_pass = context->stencil_ccw_pass;
    v9x_d3d_state_fill(&raw, draw);
    /* No depth surface bound: nothing to test or write, whatever ZENABLE
     * says. A DDI 8 context keeps its ZENABLE across a target without one
     * (v9x_d3d_ddi7_set_target), as v9x_r3d_draw_body's path does. */
    if (context->zbuffer == 0) {
        draw->depth_enable = 0ul;
        draw->depth_write = 0ul;
    }

    /* A doubled stage 0 stated beside its DX5 blend, for an engine that
     * draws it (limits->modulate2x); zero otherwise, since `draw` is the
     * caller's uninitialised local. A two-unit draw's describe_unit1
     * writes both units' combines over this. */
    draw->texture.color_op = 0ul;
    if (v9x_d3d_context_stage0_modulate2x(ops, context)) {
        draw->texture.color_op = V9X_R3D_COLOROP_MODULATE2X;
    } else {
        DWORD alpha_op;

        /* A decal stage (limits->color_input): the vertex's colour, the
         * texture's alpha as alpha_op says. */
        if (v9x_d3d_context_stage0_color_input(ops, context, &alpha_op)) {
            draw->texture.color_op = V9X_R3D_COLOROP_INPUT;
            draw->texture.alpha_op = alpha_op;
        }
    }
}

/* A byte of the census's packed state; a value past 255 reads as 255. */
static DWORD v9x_d3d_census_byte(DWORD value)
{
    return value > 0xfful ? 0xfful : value;
}

/*
 * What an untextured batch is. Diagnostics only: nothing here changes a
 * draw. The first triangle stands for the batch, which is what Direct3D's
 * render state already does - one state per batch.
 *
 * Varying coordinates are the tell. The Rage XL's lost lightmaps carried
 * tu/tv of 0.25 to 0.97 with no texture bound; geometry an application
 * means to draw untextured leaves them constant, usually zero.
 */
static void v9x_d3d_census_untextured(const V9X_D3D_CONTEXT *context,
                                      const V9X_D3DTLVERTEX *vertices)
{
    V9X_D3D_DIAGNOSTICS *diag;

    if (v9x_hal == 0 || context->texture_handle != 0ul || vertices == 0) {
        return;
    }
    diag = &v9x_hal->d3d_diagnostics;
    if (context->alpha_blend_enable == 0ul) {
        ++diag->no_handle_blend_off;
    } else if (context->src_blend == V9X_D3DBLEND_DESTCOLOR ||
               context->dest_blend == V9X_D3DBLEND_SRCCOLOR) {
        ++diag->no_handle_blend_modulate;
    } else {
        ++diag->no_handle_blend_other;
    }
    if (vertices[0].tu != vertices[1].tu || vertices[0].tu != vertices[2].tu ||
        vertices[0].tv != vertices[1].tv || vertices[0].tv != vertices[2].tv) {
        ++diag->no_handle_with_uv;
    }
    if ((vertices[0].color & 0x00fffffful) == 0x00fffffful) {
        ++diag->no_handle_white;
    }
    diag->no_handle_last_state =
        v9x_d3d_census_byte(context->src_blend) |
        (v9x_d3d_census_byte(context->dest_blend) << 8) |
        (v9x_d3d_census_byte(context->alpha_blend_enable) << 16) |
        (v9x_d3d_census_byte(context->texture_blend) << 24);
    diag->no_handle_last_color = vertices[0].color;
}

static V9X_D3D_TEXTURE *v9x_d3d_texture_from_handle(DWORD handle,
                                                     DWORD context);

/* D3DTSS_MINFILTER and MIPFILTER folded into the one DX5 value. Anything
 * past LINEAR (anisotropic) is drawn linear, which is what this caps claim. */
static DWORD v9x_d3d_min_filter_fold(DWORD min, DWORD mip)
{
    int linear = min >= V9X_D3DTFG_LINEAR;

    if (mip <= V9X_D3DTFP_NONE) {
        return linear ? V9X_D3DFILTER_LINEAR : V9X_D3DFILTER_NEAREST;
    }
    if (mip == V9X_D3DTFP_POINT) {
        return linear ? V9X_D3DFILTER_MIPLINEAR : V9X_D3DFILTER_MIPNEAREST;
    }
    return linear ? V9X_D3DFILTER_LINEARMIPLINEAR
                  : V9X_D3DFILTER_LINEARMIPNEAREST;
}

/* Stages 0 and 1 as v9x_d3d_state_stages reads them, stage 2 folded into
 * stage 0 where it is a final multiply by the vertex colour; unit0 and
 * unit1 receive the combines on TWO. */
static DWORD v9x_d3d_stage_pair(const V9X_D3D_CONTEXT *context,
                                V9X_R3D_TEXTURE *unit0,
                                V9X_R3D_TEXTURE *unit1)
{
    V9X_D3D_STATE_STAGE stage0;
    V9X_D3D_STATE_STAGE stage1;
    V9X_D3D_STATE_STAGE stage2;

    stage0.color_op = context->stage_color_op;
    stage0.color_arg1 = context->stage_color_arg1;
    stage0.color_arg2 = context->stage_color_arg2;
    stage0.alpha_op = context->stage_alpha_op;
    stage0.alpha_arg1 = context->stage_alpha_arg1;
    stage0.alpha_arg2 = context->stage_alpha_arg2;
    stage1.color_op = context->stage1_color_op;
    stage1.color_arg1 = context->stage1_color_arg1;
    stage1.color_arg2 = context->stage1_color_arg2;
    stage1.alpha_op = context->stage1_alpha_op;
    stage1.alpha_arg1 = context->stage1_alpha_arg1;
    stage1.alpha_arg2 = context->stage1_alpha_arg2;
    stage2.color_op = context->stage2_color_op;
    stage2.color_arg1 = context->stage2_color_arg1;
    stage2.color_arg2 = context->stage2_color_arg2;
    stage2.alpha_op = context->stage2_alpha_op;
    stage2.alpha_arg1 = context->stage2_alpha_arg1;
    stage2.alpha_arg2 = context->stage2_alpha_arg2;
    (void)v9x_d3d_state_stage2_fold(&stage0, &stage1, &stage2);
    return v9x_d3d_state_stages(&stage0, &stage1, unit0, unit1,
                                v9x_d3d_engine_modulate2x());
}

/* Whether stage 2 does something the two units cannot take: stages 1 and
 * 2 both enabled, and stage 2 not the final multiply by the vertex
 * colour v9x_d3d_state_stage2_fold moves to stage 0. 3DMark 2001 SE's
 * Dragothic lights so at stage 2; drawn through the stages' own program
 * instead of folded it ran at half its rate (192 fps for 391 Low, 62 for
 * 182 High, the M4800, 2026-12-19). */
/* Whether DDI 8's fourth blend stage does anything: stages 1 to 3
 * enabled, the cascade reaching it (2026-12-19). The units never draw it,
 * and the stages' own program does, as a fourth stage of its own. */ int v9x_d3d_stage3_on(const V9X_D3D_CONTEXT *context)
{
    return context->stage1_color_op != V9X_D3DTOP_DISABLE &&
           context->stage2_color_op != V9X_D3DTOP_DISABLE &&
           context->stage3_color_op != V9X_D3DTOP_DISABLE;
}

static int v9x_d3d_stage2_unfolded(const V9X_D3D_CONTEXT *context)
{
    V9X_D3D_STATE_STAGE stage0;
    V9X_D3D_STATE_STAGE stage1;
    V9X_D3D_STATE_STAGE stage2;

    if (context->stage1_color_op == V9X_D3DTOP_DISABLE ||
        context->stage2_color_op == V9X_D3DTOP_DISABLE) {
        return 0;
    }
    stage0.color_op = context->stage_color_op;
    stage0.color_arg1 = context->stage_color_arg1;
    stage0.color_arg2 = context->stage_color_arg2;
    stage0.alpha_op = context->stage_alpha_op;
    stage0.alpha_arg1 = context->stage_alpha_arg1;
    stage0.alpha_arg2 = context->stage_alpha_arg2;
    stage1.color_op = context->stage1_color_op;
    stage1.color_arg1 = context->stage1_color_arg1;
    stage1.color_arg2 = context->stage1_color_arg2;
    stage1.alpha_op = context->stage1_alpha_op;
    stage1.alpha_arg1 = context->stage1_alpha_arg1;
    stage1.alpha_arg2 = context->stage1_alpha_arg2;
    stage2.color_op = context->stage2_color_op;
    stage2.color_arg1 = context->stage2_color_arg1;
    stage2.color_arg2 = context->stage2_color_arg2;
    stage2.alpha_op = context->stage2_alpha_op;
    stage2.alpha_arg1 = context->stage2_alpha_arg1;
    stage2.alpha_arg2 = context->stage2_alpha_arg2;
    return v9x_d3d_state_stage2_fold(&stage0, &stage1, &stage2) == 0ul;
}

/* One axis's D3DTEXTUREADDRESS for a texture's address_u or address_v
 * (slice 5f3): WRAP to MIRRORONCE as stated, anything else 0, which an
 * engine reads as the combined address. */
static DWORD v9x_d3d_axis_address(DWORD address)
{
    return address >= V9X_R3D_ADDRESS_WRAP &&
           address <= V9X_R3D_ADDRESS_MIRRORONCE ? address : 0ul;
}

/*
 * Stage 1 as the draw's second unit, over a draw describe_draw filled:
 * both units' combines, unit 1's texture, filters and address. 0 - with
 * texture1 left unbound - when the engine draws one stage, stage 0 binds
 * no texture, the pair is not one pass, stage 1's handle names no texture,
 * or its U and V address modes differ, which the draw has one field for.
 * An address d3dtypes.h does not define is CLAMP, as for stage 0
 * (v9x_d3d_state_fill).
 */
static int v9x_d3d_describe_unit1(const V9X_D3D_ENGINE_OPS *ops,
                                  V9X_D3D_CONTEXT *context,
                                  V9X_R3D_DRAW *draw)
{
    V9X_R3D_TEXTURE unit0 = draw->texture;
    V9X_R3D_TEXTURE *unit1 = &draw->texture1;
    V9X_D3D_TEXTURE *texture1;
    DWORD address = context->stage1_address_u;

    if (ops->limits->texture_stages < 2ul || draw->texture.object == 0 ||
        address != context->stage1_address_v ||
        v9x_d3d_stage_pair(context, &unit0, unit1) != V9X_D3D_STAGES_TWO) {
        return 0;
    }
    texture1 = v9x_d3d_texture_from_handle(context->stage1_texture,
                                           (DWORD)context);
    if (texture1 == 0 || texture1->lcl == 0) {
        return 0;
    }
    draw->texture.color_op = unit0.color_op;
    draw->texture.alpha_op = unit0.alpha_op;
    unit1->object = texture1->lcl;
    unit1->min_filter = v9x_d3d_min_filter_fold(context->stage1_min,
                                                context->stage1_mip);
    unit1->mag_filter = context->stage1_mag;
    unit1->op = 0ul;
    unit1->alpha_diffuse = 0ul;
    unit1->address = address >= V9X_R3D_ADDRESS_WRAP &&
                     address <= V9X_R3D_ADDRESS_BORDER
                         ? address : V9X_R3D_ADDRESS_CLAMP;
    unit1->border = context->texture_border;
    unit1->wrap_u = 0ul;
    unit1->wrap_v = 0ul;
    unit1->wrap_either = 0ul;
    unit1->levels = 0;
    unit1->level_count = 0ul;
    unit1->format = 0ul;
    unit1->mip = 0ul;
    unit1->env_color = 0ul;
    unit1->lod_bias = context->stage1_lod_bias;
    unit1->srgb = 0ul;
    unit1->border = context->stage1_border;
    unit1->address_u = v9x_d3d_axis_address(context->stage1_address_u);
    unit1->address_v = v9x_d3d_axis_address(context->stage1_address_v);
    unit1->anisotropy = context->stage1_min == V9X_D3DTFN_ANISOTROPIC
                            ? context->stage1_max_aniso : 0ul;
    return 1;
}

/*
 * The second-unit pairs of the DrawPrimitives2 batch being drawn, two
 * floats a vertex beside the vertices draw_batch is given; null for every
 * other batch (v9x_d3d_draw_two_units). The Win16 lock serialises every
 * path here, as it does for the gather and the fog scratch.
 */
static const float *v9x_d3d_batch_uv1;

/*
 * The state census (V9X_D3D_DIAGNOSTICS census_*): the batch's state key
 * into the first slot that holds it or is free, with the last batch's fog
 * colour, first vertex colours and texture masks beside it. Diagnostics
 * only; nothing here changes a draw.
 */
static DWORD v9x_d3d_census_float_bits(float value)
{
    union {
        float f;
        DWORD u;
    } pun;

    pun.f = value;
    return pun.u;
}

/* A texture coordinate clamped into [0, side - 1] texels, rounded to the
 * nearest by the FPU's own store (a cast would need Watcom's __CHP, which
 * the HAL does not link). A sample for diagnostics, not a sampler. */
static DWORD v9x_d3d_census_texel_index(float coordinate, DWORD side)
{
    float at = coordinate * (float)side;
    LONG index;

    if (!(at > 0.0f)) {
        return 0ul;
    }
    if (at >= (float)side) {
        return side - 1ul;
    }
    index = v9x_float_to_long(at);
    if (index < 0l) {
        return 0ul;
    }
    if ((DWORD)index >= side) {
        return side - 1ul;
    }
    return (DWORD)index;
}

static void v9x_d3d_census_record(const V9X_R3D_DRAW *draw,
                                  const V9X_D3DTLVERTEX *vertices,
                                  DWORD triangle_count)
{
    V9X_D3D_DIAGNOSTICS *diag = &v9x_hal->d3d_diagnostics;
    const V9X_DD_SURFACE_LCL *texture;
    DWORD key;
    DWORD slot;
    DWORD vertex;

    key = v9x_d3d_state_census_key(draw);
    for (slot = 0ul; slot < V9X_D3D_STATE_CENSUS_SLOTS; ++slot) {
        if (diag->census_count[slot] == 0ul || diag->census_key[slot] == key) {
            break;
        }
    }
    if (slot == V9X_D3D_STATE_CENSUS_SLOTS) {
        ++diag->census_overflow;
        return;
    }
    diag->census_key[slot] = key;
    ++diag->census_count[slot];
    diag->census_fog_color[slot] = draw->fog_color;
    diag->census_diffuse[slot] = vertices != 0 ? vertices[0].color : 0ul;
    diag->census_specular[slot] = vertices != 0 ? vertices[0].specular : 0ul;
    diag->census_texture_rmask[slot] = 0ul;
    diag->census_texture_amask[slot] = 0ul;
    diag->census_texture_size[slot] = 0ul;
    diag->census_texel[slot] = 0ul;
    if (vertices != 0) {
        for (vertex = 0ul; vertex < triangle_count * 3ul; ++vertex) {
            DWORD specular = vertices[vertex].specular;
            DWORD most = diag->census_specular_max[slot];
            DWORD channel;

            diag->census_specular_or[slot] |= specular;
            for (channel = 0ul; channel < 24ul; channel += 8ul) {
                if (((specular >> channel) & 0xfful) >
                    ((most >> channel) & 0xfful)) {
                    most = (most & ~(0xfful << channel)) |
                           (specular & (0xfful << channel));
                }
            }
            diag->census_specular_max[slot] = most;
            if (((specular >> 16) & 0xfful) >
                ((diag->census_specular_reddest[slot] >> 16) & 0xfful)) {
                diag->census_specular_reddest[slot] = specular;
            }
        }
        diag->census_tu[slot] = v9x_d3d_census_float_bits(vertices[0].tu);
        diag->census_tv[slot] = v9x_d3d_census_float_bits(vertices[0].tv);
    }
    texture = (const V9X_DD_SURFACE_LCL *)draw->texture.object;
    if (texture == 0 || texture->lpGbl == 0) {
        return;
    }
    if ((texture->dwFlags & V9X_DDRAWISURF_HASPIXELFORMAT) != 0ul) {
        diag->census_texture_rmask[slot] =
            texture->lpGbl->ddpfSurface.dwRBitMask;
        diag->census_texture_amask[slot] =
            texture->lpGbl->ddpfSurface.dwRGBAlphaBitMask;
    }
    diag->census_texture_size[slot] =
        (DWORD)texture->lpGbl->wWidth | ((DWORD)texture->lpGbl->wHeight << 16);
    /* The texel the first vertex samples, for a 16-bit texture in video
     * memory: what the engine should read there. */
    if (vertices != 0 && texture->lpGbl->wWidth != 0u &&
        texture->lpGbl->wHeight != 0u && texture->lpGbl->lPitch > 0l &&
        v9x_hal->fb.linear_base != 0ul &&
        ((texture->dwFlags & V9X_DDRAWISURF_HASPIXELFORMAT) == 0ul
             ? v9x_hal->fb.bits_per_pixel == 16ul
             : texture->lpGbl->ddpfSurface.dwRGBBitCount == 16ul)) {
        DWORD offset = v9x_surface_offset(texture);
        DWORD x = v9x_d3d_census_texel_index(vertices[0].tu,
                                             texture->lpGbl->wWidth);
        DWORD y = v9x_d3d_census_texel_index(vertices[0].tv,
                                             texture->lpGbl->wHeight);
        DWORD at = offset + y * (DWORD)texture->lpGbl->lPitch + x * 2ul;

        if (offset != 0xfffffffful && at + 2ul <= v9x_hal->fb.vram_bytes) {
            diag->census_texel[slot] =
                *(const v9x_u16 *)(v9x_hal->fb.linear_base + at);
        }
    }
}

/*
 * A draw into the page the last flip is taking off the screen, while that
 * flip is pending, waits for the flip. Flip returns once the address is
 * written; the scanout takes it at the next blank, and until then the
 * monitor is still being sent the old page. Direct3D does not ask
 * GetFlipStatus before it draws. A program that clears the page first is
 * held by the clear (v9x_blt_flip_guard); one that draws over the whole
 * screen without a clear was held only by the engines with a wait of
 * their own, and on the rest its first draws changed the picture being
 * shown (docs\issues\2026-12-06-github-43-x1300-stale-band-at-top.md).
 *
 * Here, ahead of every engine entry, so that an engine cannot miss it. An
 * engine that still waits for itself finds nothing pending; one that must
 * not be waited for first says so (limits flip_waits_itself). A program
 * with three buffers never draws there. A wait that runs out goes ahead,
 * as the Blt and Lock rules do.
 */
static void v9x_d3d_flip_guard(const V9X_D3D_ENGINE_OPS *ops,
                               DWORD target_offset)
{
    int waited;

    if (target_offset != v9x_present_retiring_offset() ||
        (ops->limits != 0 && ops->limits->flip_waits_itself != 0ul) ||
        !v9x_flip_pending()) {
        return;
    }
    waited = v9x_flip_wait_done();
    if (waited != V9X_FLIP_WAIT_NONE) {
        ++v9x_hal->d3d_diagnostics.draws_flip_waited;
        if (waited == V9X_FLIP_WAIT_TIMEOUT) {
            ++v9x_hal->d3d_diagnostics.draws_flip_wait_timeouts;
        }
    }
}

/*
 * One batch to the engine, by whichever entry it serves. A batch with
 * pairs goes on two units when the engine accepts that draw; otherwise
 * it is drawn as stage 0 alone, which is what every build before this
 * one drew, and counted.
 */
static int v9x_d3d_dispatch_engine(const V9X_D3D_ENGINE_OPS *ops,
                                   V9X_D3D_CONTEXT *context,
                                   const V9X_D3DTLVERTEX *vertices,
                                   DWORD triangle_count)
{
    V9X_R3D_DRAW draw;

    v9x_d3d_flip_guard(ops, context->target_offset);
    if (ops->draw == 0) {
        return ops->draw_triangles(context, vertices, triangle_count);
    }
    v9x_d3d_describe_draw(ops, context, &draw);
    /* Measurement only, and only when a run arms it: off, the batch pays
     * this one test. */
    if ((v9x_hal->hsw_flush_omit & V9X_DD_MEASURE_CENSUS) != 0ul) {
        v9x_d3d_census_record(&draw, vertices, triangle_count);
    }
    if (v9x_d3d_batch_uv1 != 0) {
        if (v9x_d3d_describe_unit1(ops, context, &draw)) {
            draw.texcoords1 = v9x_d3d_batch_uv1;
            if (ops->accepts == 0 || ops->accepts(&draw)) {
                ++v9x_hal->d3d_diagnostics.two_unit_batches;
                return ops->draw(&draw, (const V9X_R3D_VERTEX *)vertices,
                                 triangle_count);
            }
            draw.texcoords1 = 0;
            draw.texture1.object = 0;
        }
        ++v9x_hal->d3d_diagnostics.two_unit_declined;
    }
    return ops->draw(&draw, (const V9X_R3D_VERTEX *)vertices, triangle_count);
}

/*
 * Table fog's copy of a batch. The vertices handed in may be the
 * application's own buffer, the gather or the list staging, so the factors
 * go into a buffer of their own; the Win16 mutex serializes the callbacks
 * that reach here, as for those two.
 */
static V9X_D3DTLVERTEX v9x_d3d_fog_scratch[V9X_D3D_BATCH_MAX * 3u];
/* Set while the CPU T&L path hands on the vertices it transformed
 * (v9x_d3d_cpu_flush): their depth is the projection's, as the vertex
 * kernels' is, and the W-buffer leaves it so both draws agree. */
static int v9x_d3d_cpu_emitting;

/*
 * The W-buffer's depth (ZENABLE D3DZB_USEW, 2026-12-20): 1 - rhw * w_near,
 * 0 at the near w and rising with w, clamped to 0..1. Affine in rhw, so
 * planar in screen space as sz is, and the engine interpolates it exactly;
 * a program's sz is not read. The depth buffer's own precision is a z
 * buffer's with its near plane at WINFO's near w.
 */
static float v9x_d3d_w_depth(const V9X_D3D_CONTEXT *context, float rhw)
{
    union {
        DWORD bits;
        float value;
    } w_near;
    float depth;

    w_near.bits = context->w_near;
    depth = 1.0f - rhw * w_near.value;
    if (!(depth > 0.0f)) {
        return 0.0f;
    }
    return depth > 1.0f ? 1.0f : depth;
}

static void v9x_d3d_w_depths(const V9X_D3D_CONTEXT *context,
                             V9X_D3DTLVERTEX *vertices, DWORD count)
{
    DWORD index;

    for (index = 0ul; index < count; ++index) {
        vertices[index].sz = v9x_d3d_w_depth(context, vertices[index].rhw);
    }
}

/* Whether a pre-transformed draw's vertices are rewritten before the
 * engine has them - table fog's factors, the W-buffer's depths - so a path
 * that hands the engine the program's own vertices declines. */
static int v9x_d3d_rewrites_vertices(const V9X_D3D_CONTEXT *context)
{
    return (context->w_buffer != 0ul && !v9x_d3d_cpu_emitting) ||
           v9x_d3d_fog_table_active(context->fog_enable, &context->fog_table);
}

static int v9x_d3d_dispatch_draw(const V9X_D3D_ENGINE_OPS *ops,
                                 V9X_D3D_CONTEXT *context,
                                 const V9X_D3DTLVERTEX *vertices,
                                 DWORD triangle_count)
{
    DWORD chunk;
    DWORD index;
    int table_fog;

    if (triangle_count != 0ul) {
        v9x_d3d_census_untextured(context, vertices);
    }
    table_fog = v9x_d3d_fog_table_active(context->fog_enable,
                                         &context->fog_table);
    if (!table_fog && (context->w_buffer == 0ul || v9x_d3d_cpu_emitting)) {
        return v9x_d3d_dispatch_engine(ops, context, vertices,
                                       triangle_count);
    }

    /* Table fog: each vertex's specular alpha becomes the table's factor at
     * its depth, and the engine fogs it as vertex fog (d3d_fog.h). */
    if (v9x_hal != 0 && table_fog) {
        ++v9x_hal->d3d_diagnostics.fog_table_batches;
        v9x_hal->d3d_diagnostics.fog_table_last_mode =
            context->fog_table.mode;
        v9x_hal->d3d_diagnostics.fog_table_last_start =
            context->fog_table.start;
        v9x_hal->d3d_diagnostics.fog_table_last_end = context->fog_table.end;
        v9x_hal->d3d_diagnostics.fog_table_last_density =
            context->fog_table.density;
    }
    while (triangle_count != 0ul) {
        chunk = triangle_count > v9x_d3d_batch_triangles(ops)
            ? v9x_d3d_batch_triangles(ops) : triangle_count;
        /* The HAL links no runtime, so no memcpy. */
        for (index = 0ul; index < chunk * 3ul; ++index) {
            v9x_d3d_fog_scratch[index] = vertices[index];
        }
        if (table_fog) {
            v9x_d3d_fog_table_apply(&context->fog_table,
                                    (V9X_R3D_VERTEX *)v9x_d3d_fog_scratch,
                                    chunk * 3ul);
        }
        if (context->w_buffer != 0ul && !v9x_d3d_cpu_emitting) {
            v9x_d3d_w_depths(context, v9x_d3d_fog_scratch, chunk * 3ul);
        }
        if (!v9x_d3d_dispatch_engine(ops, context, v9x_d3d_fog_scratch,
                                     chunk)) {
            return 0;
        }
        vertices += chunk * 3ul;
        triangle_count -= chunk;
        /* The pairs, when there are any, keep their place beside the
         * vertices; the caller restores the pointer. */
        if (v9x_d3d_batch_uv1 != 0) {
            v9x_d3d_batch_uv1 += chunk * 3ul * 2ul;
        }
    }
    return 1;
}

/* Batches between samples of the retrace source's duty cycle. */
#define V9X_D3D_VBLANK_SAMPLE_EVERY 16ul
static DWORD v9x_d3d_vblank_batches;

static int v9x_d3d_draw_batch(const V9X_D3D_ENGINE_OPS *ops,
                              V9X_D3D_CONTEXT *context,
                              const V9X_D3DTLVERTEX *vertices,
                              DWORD triangle_count)
{
    /* The retrace source's duty cycle, sampled where the batches are. A
     * real vertical blank is a few per cent of a frame; a ratio near 1 is
     * a source that always says yes, which would release every buffer
     * before its latch. Sampling is about when this code ran, so it is
     * taken whether or not the batch goes on to be submitted. One batch in
     * V9X_D3D_VBLANK_SAMPLE_EVERY: the read is an uncached register read,
     * on the Oland 1.2 % of 3DMark 2000's samples when every batch paid
     * it, and the ratio needs no more (docs\decisions\2026-11-17-oland-
     * queued-flips.md). */
    if ((++v9x_d3d_vblank_batches % V9X_D3D_VBLANK_SAMPLE_EVERY) == 0ul) {
        ++v9x_hal->d3d_diagnostics.vblank_samples;
        if (v9x_in_vblank()) {
            ++v9x_hal->d3d_diagnostics.vblank_in_blank;
        }
    }
    /*
     * Everything that claims a draw HAPPENED is recorded after the backend
     * returns, and only if it returned success.
     *
     * Two reasons, both of which produced a wrong reading first. The
     * backends wait here - d3d_i9xx.c for a pending flip since intel78,
     * d3d_virge.c since 2026-09-19 - and that wait calls v9x_flip_done,
     * which emits the FLIP_DONE record; tracing the draw first wrote
     * ACCEPTED, DRAW, DONE for a batch that had correctly waited, the
     * exact pattern this ring exists to call premature reuse. And a
     * backend can REFUSE: the ViRGE path returns without submitting when
     * its flip wait runs out, so a record taken regardless would claim a
     * submission that never happened, and would consume the first-draw
     * marker so the real submission went untraced.
     *
     * And a backend's SUCCESS is not a submission either: the ViRGE path
     * returns success without launching a command for a degenerate
     * triangle, a thin one, and a blend its unit cannot express, and
     * returns failure from the middle of a batch whose earlier triangles
     * DID launch. So neither the return value nor the ordering decides
     * this. The submission count, incremented where commands actually
     * reach the hardware, does; the rule that consumes the marker is in
     * src\common\drawnote.c and is tested there.
     */
    {
        DWORD before = v9x_present_submissions();
        int ok = v9x_d3d_dispatch_draw(ops, context, vertices,
                                       triangle_count);
        int submitted = v9x_present_submissions() != before ? 1 : 0;

        /*
         * Into the buffer the panel was last told to show? Counted per
         * SUBMITTED batch, so it does not depend on the ring's length.
         * Zero across a run says the engine was never aimed at the
         * presented buffer; a large count is premature reuse or a stale
         * binding, and the trace says which by where it sits relative to
         * the flip.
         */
        if (submitted &&
            context->target_offset == v9x_present_flip_offset()) {
            ++v9x_hal->d3d_diagnostics.draws_into_presented;
        }
        if (v9x_present_draw_record(submitted)) {
            v9x_present_trace(V9X_PRESENT_TRACE_DRAW,
                              (DWORD)(context - v9x_d3d_contexts),
                              context->target_offset);
        }
        return ok;
    }
}

/* Whether ops' engine takes indexed calls whole on this machine. */
static int v9x_d3d_takes_indexed(const V9X_D3D_ENGINE_OPS *ops)
{
    return ops->draw_indexed != 0 && ops->draw != 0 &&
           (ops->indexed_available == 0 || ops->indexed_available());
}

static const V9X_R3D_RECT *v9x_d3d_viewport_rect(
    const V9X_D3D_CONTEXT *context, V9X_R3D_RECT *out);

/*
 * Whether a viewport or scissor smaller than the target would cut some
 * vertex of pool, moved as the list path moves it. No engine's draw_indexed
 * cuts to it, so such a call is the list path's, which does
 * (v9x_d3d_viewport_rect). A pool vertex no index names counts too: that
 * costs the call its short way, never its picture.
 */
static int v9x_d3d_pool_cut(const V9X_D3D_ENGINE_OPS *ops,
                            const V9X_D3D_CONTEXT *context,
                            const V9X_R3D_VERTEX *pool, DWORD vertex_count)
{
    V9X_R3D_RECT viewport;
    const V9X_R3D_RECT *rect = v9x_d3d_viewport_rect(context, &viewport);
    float offset = v9x_d3d_centre_offset(ops);
    DWORD index;

    if (rect == 0) {
        return 0;
    }
    for (index = 0ul; index < vertex_count; ++index) {
        float x = pool[index].sx + offset;
        float y = pool[index].sy + offset;

        if (!(x >= rect->left && x <= rect->right && y >= rect->top &&
              y <= rect->bottom)) {
            return 1;
        }
    }
    return 0;
}

/*
 * Whether every vertex of pool has one colour and one specular. A flat
 * triangle takes both from its first vertex (v9x_r3d_flat_triangle),
 * which vertices shared between triangles cannot say, so flat indexed
 * calls are declined (v9x_d3d_draw_indexed_whole). With one colour
 * throughout there is nothing to choose: flat and Gouraud draw the same.
 * Half-Life draws its world so, and 815,302 of its calls went the long way
 * on the GMA 950. The specular alpha, the fog factor, is interpolated
 * under both, so it may differ.
 */
static int v9x_d3d_pool_one_colour(const V9X_R3D_VERTEX *pool,
                                   DWORD vertex_count)
{
    const V9X_D3DTLVERTEX *vertex = (const V9X_D3DTLVERTEX *)pool;
    DWORD index;

    for (index = 1ul; index < vertex_count; ++index) {
        if (vertex[index].color != vertex[0].color ||
            ((vertex[index].specular ^ vertex[0].specular) &
             0x00fffffful) != 0ul) {
            return 0;
        }
    }
    return 1;
}

/*
 * Indexed triangles to an engine that takes indices whole: index_count
 * indices into vertex_count vertices of pool, a list or a strip. -1 when
 * it declines (the caller expands them as before), otherwise its answer.
 * What draw_batch records about a submitted batch is recorded here too,
 * once for the call.
 */
static int v9x_d3d_draw_indexed_whole(
    const V9X_D3D_ENGINE_OPS *ops, V9X_D3D_CONTEXT *context,
    const V9X_R3D_VERTEX *pool, DWORD vertex_count,
    const v9x_u16 *indices, DWORD index_count, int strip, const float *uv1)
{
    V9X_R3D_DRAW draw;
    DWORD misc = v9x_hal->d3d_global.hwCaps.dpcTriCaps.dwMiscCaps;
    DWORD cull = v9x_r3d_cull_honoured(
        context->cull_mode,
        (misc & V9X_D3DPMISCCAPS_CULLCW) != 0ul,
        (misc & V9X_D3DPMISCCAPS_CULLCCW) != 0ul);
    DWORD before = v9x_present_submissions();
    int result;
    int submitted;

    if (v9x_d3d_pool_cut(ops, context, pool, vertex_count)) {
        ++v9x_hal->d3d_diagnostics.indexed_decline[
            V9X_D3D_INDEXED_DECLINE_GUARD];
        ++v9x_hal->d3d_diagnostics.indexed_engine_declined;
        return -1;
    }
    v9x_d3d_describe_draw(ops, context, &draw);
    /* Declined here for every engine: some interpolate a flat call, and
     * one with a flat control of its own may take another vertex of a
     * strip. The list path copies each triangle's colour. */
    if (draw.shade_mode == V9X_R3D_SHADE_FLAT) {
        if (!v9x_d3d_pool_one_colour(pool, vertex_count)) {
            ++v9x_hal->d3d_diagnostics.indexed_decline[
                V9X_D3D_INDEXED_DECLINE_STATE];
            ++v9x_hal->d3d_diagnostics.indexed_engine_declined;
            return -1;
        }
        draw.shade_mode = V9X_R3D_SHADE_GOURAUD;
    }
    /* Stage 1's pairs, one per pool vertex (limits indexed_two_units): a
     * unit the engine cannot describe is the list path's to draw. */
    if (uv1 != 0) {
        if (!v9x_d3d_describe_unit1(ops, context, &draw)) {
            return -1;
        }
        draw.texcoords1 = uv1;
    }
    /* The state census, as v9x_d3d_dispatch_engine takes it: without this
     * an engine that draws indices whole (Gen3, 3DMark 2001 SE) recorded
     * nothing. Its per-vertex fields read the pool, so "first vertex" is
     * the pool's, not necessarily one the indices draw. Measurement only. */
    if ((v9x_hal->hsw_flush_omit & V9X_DD_MEASURE_CENSUS) != 0ul) {
        v9x_d3d_census_record(&draw, (const V9X_D3DTLVERTEX *)pool,
                              vertex_count / 3ul);
    }
    v9x_d3d_flip_guard(ops, draw.target.offset);
    result = ops->draw_indexed(&draw, pool, vertex_count, indices,
                               index_count, strip, cull);
    if (result < 0) {
        ++v9x_hal->d3d_diagnostics.indexed_engine_declined;
        return -1;
    }
    ++v9x_hal->d3d_diagnostics.indexed_engine_calls;
    submitted = v9x_present_submissions() != before ? 1 : 0;
    if (submitted && context->target_offset == v9x_present_flip_offset()) {
        ++v9x_hal->d3d_diagnostics.draws_into_presented;
    }
    if (v9x_present_draw_record(submitted)) {
        v9x_present_trace(V9X_PRESENT_TRACE_DRAW,
                          (DWORD)(context - v9x_d3d_contexts),
                          context->target_offset);
    }
    return result;
}

/*
 * An indexed list of pre-transformed vertices to an engine that fetches
 * them as they lie (ops->draw_indexed_fvf), as v9x_d3d_draw_indexed_whole
 * hands a converted pool over. -1 when it declines.
 */
static float v9x_d3d_fvf_two_marker[2];

static int v9x_d3d_draw_indexed_fvf_whole(
    const V9X_D3D_ENGINE_OPS *ops, V9X_D3D_CONTEXT *context,
    const V9X_D3D_FVF_SOURCE *source, const v9x_u16 *indices,
    DWORD index_count, int two)
{
    V9X_R3D_DRAW draw;
    DWORD misc = v9x_hal->d3d_global.hwCaps.dpcTriCaps.dwMiscCaps;
    DWORD cull = v9x_r3d_cull_honoured(
        context->cull_mode,
        (misc & V9X_D3DPMISCCAPS_CULLCW) != 0ul,
        (misc & V9X_D3DPMISCCAPS_CULLCCW) != 0ul);
    DWORD before = v9x_present_submissions();
    int result;
    int submitted;

    v9x_d3d_describe_draw(ops, context, &draw);
    if (two) {
        if (!v9x_d3d_describe_unit1(ops, context, &draw)) {
            return -1;
        }
        /* Two stages, said as the pool path says it; never read. */
        draw.texcoords1 = v9x_d3d_fvf_two_marker;
    }
    result = ops->draw_indexed_fvf(&draw, source, indices, index_count,
                                   cull);
    if (result < 0) {
        return -1;
    }
    ++v9x_hal->d3d_diagnostics.indexed_engine_calls;
    submitted = v9x_present_submissions() != before ? 1 : 0;
    if (submitted && context->target_offset == v9x_present_flip_offset()) {
        ++v9x_hal->d3d_diagnostics.draws_into_presented;
    }
    if (v9x_present_draw_record(submitted)) {
        v9x_present_trace(V9X_PRESENT_TRACE_DRAW,
                          (DWORD)(context - v9x_d3d_contexts),
                          context->target_offset);
    }
    return result;
}

/* A DrawOneIndexedPrimitive call, whole (v9x_d3d_draw_indexed_whole). */
static int v9x_d3d_draw_indexed_engine(
    const V9X_D3D_ENGINE_OPS *ops, V9X_D3D_CONTEXT *context,
    const V9X_D3DHAL_DRAWONEINDEXEDPRIMITIVEDATA *data)
{
    return v9x_d3d_draw_indexed_whole(
        ops, context, (const V9X_R3D_VERTEX *)data->lpvVertices,
        data->dwNumVertices, (const v9x_u16 *)data->lpwIndices,
        data->dwNumIndices,
        data->PrimitiveType == V9X_D3DPT_TRIANGLESTRIP ? 1 : 0, 0);
}

/* A handle is an entry's address, so it is checked, not searched for: a
 * scan of the table per draw grew with the table. */
static V9X_D3D_TEXTURE *v9x_d3d_texture_from_handle(DWORD handle,
                                                     DWORD context)
{
    DWORD base = (DWORD)&v9x_d3d_textures[0];
    DWORD offset;
    V9X_D3D_TEXTURE *texture;

    if (handle < base) {
        return 0;
    }
    offset = handle - base;
    if (offset % (DWORD)sizeof(V9X_D3D_TEXTURE) != 0ul ||
        offset / (DWORD)sizeof(V9X_D3D_TEXTURE) >= V9X_D3D_TEXTURE_COUNT) {
        return 0;
    }
    texture = &v9x_d3d_textures[offset / (DWORD)sizeof(V9X_D3D_TEXTURE)];
    if (texture->active == 0ul || texture->context != context) {
        return 0;
    }
    return texture;
}

/*
 * Where a surface pointer came from, recorded with it when it is refused.
 *
 * The fault address names the helper and not its caller, and the helper has
 * ten of them. Numbered rather than named because the value crosses into a
 * capture file; the mask below is one bit per site, so a boot reports every
 * site that ever handed over a bad pointer and not only the last.
 */
/* Sites 1 and 2 (the teardown scan and the bound-texture lookup) are retired:
 * both now read the value resolved at creation and dereference nothing. The
 * numbers are not reused so an older capture still reads. */
#define V9X_D3D_LCL_SITE_TARGET           3ul
#define V9X_D3D_LCL_SITE_ZBUFFER          4ul
/* Sites 5 and 6 (the colour-key touches in TextureSwap) are retired for the
 * same reason; the swap moves the resolved value with its wrapper. */
#define V9X_D3D_LCL_SITE_ONEPRIM_EXE      7ul
#define V9X_D3D_LCL_SITE_PRIMS_EXE        8ul
#define V9X_D3D_LCL_SITE_RENDERPRIM_EXE   9ul
#define V9X_D3D_LCL_SITE_RENDERPRIM_TL   10ul
#define V9X_D3D_LCL_SITE_TEXTURE_CREATE  11ul
/* The render interface's texture surface (its target and depth go through
 * v9x_d3d_set_target, and are counted as sites 3 and 4). */
#define V9X_D3D_LCL_SITE_R3D_TEXTURE     12ul

static V9X_DD_SURFACE_LCL *v9x_d3d_surface_lcl(void *surface, DWORD site);

/*
 * The Direct3D clients seen in this DLL's lifetime.
 *
 * Eight is enough to say "one application" or "more than one", which is the
 * question: a capture whose counters are cumulative from the boot cannot be
 * attributed to a run without it. Beyond eight the distinct count keeps
 * rising and the table stops growing, because the exact number matters far
 * less than whether it is one.
 */
/*
 * The most render states this driver will walk in one block.
 *
 * A backstop, not a limit on what an application may send: the real bound is
 * the execute buffer's extent, and this only catches a buffer that reports
 * none. 1024 states is 8 KB, against the 276 intel96 measured - and against
 * the 64 that used to make a longer block apply nothing at all.
 */
#define V9X_D3D_STATE_MAX 1024u

#define V9X_D3D_CLIENT_SLOTS 8u
static DWORD v9x_d3d_clients[V9X_D3D_CLIENT_SLOTS];
static DWORD v9x_d3d_client_count = 0ul;

static void v9x_d3d_note_client(DWORD pid)
{
    DWORD index;

    if (v9x_hal == 0 || pid == 0ul) {
        return;
    }
    v9x_hal->d3d_diagnostics.d3d_pid_last = pid;
    if (v9x_hal->d3d_diagnostics.d3d_pid_first == 0ul) {
        v9x_hal->d3d_diagnostics.d3d_pid_first = pid;
    }

    for (index = 0ul; index < v9x_d3d_client_count &&
                      index < (DWORD)V9X_D3D_CLIENT_SLOTS; ++index) {
        if (v9x_d3d_clients[index] == pid) {
            return;
        }
    }

    if (v9x_d3d_client_count < (DWORD)V9X_D3D_CLIENT_SLOTS) {
        v9x_d3d_clients[v9x_d3d_client_count] = pid;
    }
    ++v9x_d3d_client_count;
    ++v9x_hal->d3d_diagnostics.d3d_pid_distinct;
}

/*
 * The calling program, into the trace identity's process table
 * (diag_identity.h), so a snapshot can say which programs its counters came
 * from. Both callers run in the application's own process - DirectDraw
 * calls the HAL there, and the ICD is loaded into it - so the module that
 * started the process is the program. KERNEL32 only: the r3d caller holds
 * the Win16 mutex.
 */
static void v9x_d3d_note_process(v9x_u32 kind)
{
    const V9X_D3D_PROGRAM *program;

    /* A Glide or OpenGL program may reach the HAL here before any
     * CreateSurface: start its process watch (ddhal_watch.c). */
    v9x_watch_note();
    if (v9x_hal == 0) {
        return;
    }
    program = v9x_d3d_program_here();
    if (program == 0 || program->name[0] == '\0') {
        return;
    }
    v9x_diag_note_process(&v9x_hal->identity, program->name, kind,
                          GetTickCount());
}

static void v9x_d3d_textures_destroy_context(DWORD context)
{
    DWORD index;

    for (index = 0ul; index < V9X_D3D_TEXTURE_COUNT; ++index) {
        if (v9x_d3d_textures[index].active != 0ul &&
            v9x_d3d_textures[index].context == context) {
            v9x_d3d_textures[index].active = 0ul;
            v9x_d3d_textures[index].context = 0ul;
            v9x_d3d_textures[index].surface = 0;
            v9x_d3d_textures[index].lcl = 0;
        }
    }
}

/*
 * A surface is going away; no context may still draw into it or depth-test
 * against it. The runtime can destroy a context's render target before the
 * context: GTA San Andreas did as it closed on M-VEYK4N (boot 237), and
 * V9xD3dContextDestroy's lookup then re-read the target's address
 * (v9x_d3d_refresh_target) from the freed surface and faulted in
 * v9x_surface_offset (V9XTRACE.INI: C0000005 at its eleventh byte, EAX
 * the surface DestroySurface had just been given; docs\issues\
 * 2026-12-19-cezanne-gta-sa-quits-before-menu.md). A context left without
 * a target draws nothing until SetRenderTarget names one, as a raw
 * context starts.
 */
void v9x_d3d_contexts_forget_surface(const V9X_DD_SURFACE_LCL *surface)
{
    DWORD index;

    if (surface == 0) {
        return;
    }
    for (index = 0ul; index < V9X_D3D_CONTEXT_COUNT; ++index) {
        if (v9x_d3d_contexts[index].target == surface) {
            v9x_d3d_contexts[index].target = 0;
        }
        if (v9x_d3d_contexts[index].zbuffer == surface) {
            v9x_d3d_contexts[index].zbuffer = 0;
        }
    }
    if (v9x_d3d_grab_depth_surface == surface) {
        v9x_d3d_grab_depth_surface = 0;
    }
}

/*
 * A surface is going away; no texture record may still name it.
 *
 * Not part of the context lifetime, and that is the point. An application can
 * release a texture's surface without calling TextureDestroy - the runtime
 * destroys handles with their context, not with their surface - and the
 * record then held a pointer to a freed lpLcl for the sampler to read. That
 * is reachable today and this closes it; DestroySurface already forgets a
 * colour key by surface, and this is the same call beside it for the same
 * reason.
 */
void v9x_d3d_textures_forget_surface(const V9X_DD_SURFACE_LCL *surface)
{
    DWORD index;

    if (surface == 0) {
        return;
    }
    /* A DDI 7 handle naming it names nothing now. */
    if (v9x_d3d_handles_here(0) != 0) {
        (void)v9x_d3d_handles_drop_surface(v9x_d3d_handles_here(0), surface);
    }
    /* Compared as the value resolved at creation. Reading the wrapper here
     * is what intel55 measured (site 1, twice in one boot): a wrapper freed
     * earlier answers "no surface", compares unequal, and the entry is never
     * cleared. */
    for (index = 0ul; index < V9X_D3D_TEXTURE_COUNT; ++index) {
        if (v9x_d3d_textures[index].active != 0ul &&
            v9x_d3d_textures[index].lcl == surface) {
            v9x_d3d_textures[index].active = 0ul;
            v9x_d3d_textures[index].context = 0ul;
            v9x_d3d_textures[index].surface = 0;
            v9x_d3d_textures[index].lcl = 0;
        }
    }
}

/* A surface's DDSCAPS2 bits, from its DDRAWI_DDRAWSURFACE_MORE
 * (V9X_DD_SURFACE_MORE_CAPS2); zero when that is not readable. */
static void v9x_d3d_log_line(const char *path, const char *tag, DWORD a,
                             DWORD b, DWORD c, DWORD d);
static DWORD v9x_d3d_surface_caps2_of(const V9X_DD_SURFACE_LCL *lcl);

/* Driver vertex buffers, measuring (2026-12-18): what the runtime asks of
 * the execute-buffer callbacks, into C:\V9XDIAG\V9XEXB.LOG. */
static DWORD v9x_d3d_exebuf_lines;

void v9x_d3d_exebuf_note(const char *tag, const V9X_DD_SURFACE_LCL *lcl,
                         DWORD a, DWORD b)
{
    /* The census's alone: off in every build that is not a measurement. */
    if (!V9X_D3D_TNL_CENSUS || v9x_d3d_exebuf_lines >= 800ul) {
        return;
    }
    ++v9x_d3d_exebuf_lines;
    v9x_d3d_log_line("C:\\V9XDIAG\\V9XEXB.LOG", tag,
                     lcl != 0 ? lcl->ddsCaps : 0ul,
                     lcl != 0 ? v9x_d3d_surface_caps2_of(lcl) : 0ul,
                     lcl != 0 && lcl->lpGbl != 0 ? (DWORD)lcl->lpGbl->lPitch
                                                 : 0ul,
                     a);
    v9x_d3d_log_line("C:\\V9XDIAG\\V9XEXB.LOG", "  +", b,
                     lcl != 0 && lcl->lpGbl != 0 ? lcl->lpGbl->fpVidMem
                                                 : 0ul,
                     (DWORD)lcl, 0ul);
}

/*
 * An execute buffer's lock or destruction, for an engine that keeps vertex
 * buffers on the GPU (ops->vertex_buffer): DirectDraw's static vertex
 * buffers alone - DDSCAPS2_VERTEXBUFFER without HINTDYNAMIC - whose
 * memory DirectDraw allocated and the callbacks declined.
 */
#define V9X_D3D_CAPS2_HINTDYNAMIC  0x00000004ul
#define V9X_D3D_CAPS2_VERTEXBUFFER 0x00000020ul
/* DDI 8's index buffers, with HWINDEXBUFFER claimed (2026-12-20,
 * V9XEXB.LOG: 0x04000004 dynamic, 0x04000008 static). */
#define V9X_D3D_CAPS2_INDEXBUFFER  0x04000000ul

/* Whether the execute-buffer callbacks are this engine's for its GPU
 * copies of static vertex buffers (ddhal_core.c's shared heap). */
int v9x_d3d_exebuf_claimed(void)
{
    const V9X_D3D_ENGINE_OPS *ops = v9x_d3d_engine();

    return ops != 0 && ops->vertex_buffer != 0;
}

void v9x_d3d_exebuf_event(DWORD event, const V9X_DD_SURFACE_LCL *lcl,
                          DWORD lpDD, DWORD flags)
{
    const V9X_D3D_ENGINE_OPS *ops = v9x_d3d_publish_engine();
    DWORD caps2;

    if (ops == 0 || ops->vertex_buffer == 0 || lcl == 0 ||
        lcl->lpGbl == 0 || lcl->lpGbl->fpVidMem == 0ul) {
        return;
    }
    if (event == V9X_D3D_VB_LOCK) {
        caps2 = v9x_d3d_surface_caps2_of(lcl);
        if ((caps2 & (V9X_D3D_CAPS2_VERTEXBUFFER |
                      V9X_D3D_CAPS2_INDEXBUFFER)) == 0ul ||
            (caps2 & V9X_D3D_CAPS2_HINTDYNAMIC) != 0ul ||
            lcl->lpGbl->lPitch <= 0l) {
            return;
        }
    }
    ops->vertex_buffer(event, lcl->lpGbl->fpVidMem,
                       (DWORD)lcl->lpGbl->lPitch, lpDD, flags);
}

static DWORD v9x_d3d_surface_caps2_of(const V9X_DD_SURFACE_LCL *lcl)
{
    const BYTE *more;

    if (lcl == 0 || IsBadReadPtr(lcl, sizeof(*lcl)) ||
        lcl->lpSurfMore == 0ul) {
        return 0ul;
    }
    more = (const BYTE *)lcl->lpSurfMore;
    if (IsBadReadPtr(more, V9X_DD_SURFACE_MORE_CAPS2 + 4ul)) {
        return 0ul;
    }
    return *(const DWORD *)(more + V9X_DD_SURFACE_MORE_CAPS2);
}

/* A surface's size as one word for the logs: width high, height low. */
static DWORD v9x_d3d_surface_size_of(const V9X_DD_SURFACE_LCL *lcl)
{
    if (lcl == 0 || lcl->lpGbl == 0 ||
        IsBadReadPtr(lcl->lpGbl, sizeof(*lcl->lpGbl))) {
        return 0ul;
    }
    return ((DWORD)lcl->lpGbl->wWidth << 16) | (DWORD)lcl->lpGbl->wHeight;
}

/*
 * Step 5c records what a cube's CreateSurface carries before placing one:
 * the list's order, each surface's caps, DDSCAPS2 and size, and what the
 * engine did (V9XPS.LOG, cube-* lines).
 */
DWORD v9x_d3d_create_surface(V9X_DDHAL_CREATESURFACEDATA *data)
{
    const V9X_D3D_ENGINE_OPS *ops = v9x_d3d_engine();
    V9X_DD_SURFACE_LCL **list;
    DWORD caps2 = 0ul;
    DWORD result;
    DWORD n;

    if (data == 0 || ops == 0 || ops->create_surface == 0) {
        return V9X_DDHAL_DRIVER_NOTHANDLED;
    }
    list = (V9X_DD_SURFACE_LCL **)data->lplpSList;
    if (data->dwSCnt != 0ul && list != 0) {
        caps2 = v9x_d3d_surface_caps2_of(list[0]);
    }
    /* A volume, as for a cube: 3DMark03 on the R7 250 stopped at "Unable
     * to create volume texture" and nothing in the logs said which. The
     * depth is in DDSCAPS4 (the more-surface's caps4, as d3d_vi.c reads
     * it); the pixel format's flags, FourCC or bit count, and masks. */
    if ((caps2 & V9X_DDSCAPS2_VOLUME) != 0ul && list[0]->lpGbl != 0) {
        const V9X_DDPIXELFORMAT *pf = &list[0]->lpGbl->ddpfSurface;
        int has_pf =
            (list[0]->dwFlags & V9X_DDRAWISURF_HASPIXELFORMAT) != 0ul;
        DWORD depth = 0ul;

        if (list[0]->lpSurfMore != 0ul &&
            !IsBadReadPtr((const BYTE *)list[0]->lpSurfMore,
                          V9X_DD_SURFACE_MORE_CAPS4 + 4ul)) {
            depth = *(const DWORD *)((const BYTE *)list[0]->lpSurfMore +
                                     V9X_DD_SURFACE_MORE_CAPS4);
        }
        v9x_d3d_vol_log("vol-create", data->dwSCnt, list[0]->ddsCaps, depth,
                       v9x_d3d_surface_size_of(list[0]));
        v9x_d3d_vol_log("vol-pf", has_pf ? pf->dwFlags : 0xfffffffful,
                       has_pf ? pf->dwFourCC : 0ul,
                       has_pf ? pf->dwRGBBitCount : 0ul,
                       has_pf ? pf->dwRBitMask : 0ul);
    }
    if ((caps2 & V9X_DDSCAPS2_CUBEMAP) != 0ul) {
        v9x_d3d_ps_log("cube-create", data->dwSCnt, list[0]->ddsCaps, caps2,
                       v9x_d3d_surface_size_of(list[0]));
        for (n = 0ul; n < data->dwSCnt; ++n) {
            v9x_d3d_ps_log("cube-surf", n, list[n]->ddsCaps,
                           v9x_d3d_surface_caps2_of(list[n]),
                           v9x_d3d_surface_size_of(list[n]));
        }
    }
    /* Step 5d: a texture whose pixel format is not RGB - a bump format -
     * as the runtime describes it. */
    if (data->dwSCnt != 0ul && list != 0 &&
        (list[0]->ddsCaps & V9X_DDSCAPS_TEXTURE) != 0ul &&
        (list[0]->dwFlags & V9X_DDRAWISURF_HASPIXELFORMAT) != 0ul &&
        list[0]->lpGbl != 0 &&
        (list[0]->lpGbl->ddpfSurface.dwFlags & V9X_DDPF_RGB) == 0ul) {
        const V9X_DDPIXELFORMAT *pf = &list[0]->lpGbl->ddpfSurface;

        v9x_d3d_ps_log("surf-pf", pf->dwFlags, pf->dwFourCC,
                       pf->dwRGBBitCount,
                       v9x_d3d_surface_size_of(list[0]));
        v9x_d3d_ps_log("surf-pf-masks", pf->dwRBitMask, pf->dwGBitMask,
                       pf->dwBBitMask, pf->dwRGBAlphaBitMask);
    }
    /* A primary chain, before and after the engine: whether the primary
     * already has its address, the mode's size, and where the first back
     * buffer went (the X1300's 4 KiB flip placement, d3d_place.c). */
    if (data->dwSCnt != 0ul && list != 0 && list[0] != 0 &&
        list[0]->lpGbl != 0 &&
        (list[0]->ddsCaps & V9X_DDSCAPS_PRIMARYSURFACE) != 0ul) {
        v9x_d3d_ps_log("flip-create", data->dwSCnt, list[0]->ddsCaps,
                       list[0]->lpGbl->fpVidMem,
                       (v9x_hal->fb.width << 16) | v9x_hal->fb.height);
        /* A new chain: the old one's flip order says nothing of it. */
        v9x_present_history_reset();
    }
    result = ops->create_surface(data);
    if (data->dwSCnt > 1ul && list != 0 && list[0] != 0 && list[1] != 0 &&
        list[1]->lpGbl != 0 &&
        (list[0]->ddsCaps & V9X_DDSCAPS_PRIMARYSURFACE) != 0ul) {
        v9x_d3d_ps_log("flip-placed", result, list[1]->ddsCaps,
                       list[1]->lpGbl->fpVidMem,
                       ((DWORD)list[1]->lpGbl->wWidth << 16) |
                       (DWORD)list[1]->lpGbl->wHeight);
    }
    if (data->dwSCnt != 0ul && list != 0 &&
        (list[0]->ddsCaps & V9X_DDSCAPS_TEXTURE) != 0ul &&
        (list[0]->dwFlags & V9X_DDRAWISURF_HASPIXELFORMAT) != 0ul &&
        list[0]->lpGbl != 0 &&
        (list[0]->lpGbl->ddpfSurface.dwFlags & V9X_DDPF_RGB) == 0ul) {
        v9x_d3d_ps_log("surf-pf-placed", result, data->dwSCnt,
                       list[0]->lpGbl->fpVidMem,
                       (DWORD)list[0]->lpGbl->lPitch);
    }
    /* A Z buffer or a render-target texture: the engine's answer, its size
     * and where it went; and for one the engine left or refused, the
     * largest block each heap could still give. 3DMark03's Game Test 4 on
     * the GMA 950 stopped on a Z buffer from 2026-12-07 with nothing on
     * record saying which was short. */
    if (data->dwSCnt != 0ul && list != 0 && list[0] != 0 &&
        list[0]->lpGbl != 0 &&
        (list[0]->ddsCaps & V9X_DDSCAPS_SYSTEMMEMORY) == 0ul &&
        ((list[0]->ddsCaps & V9X_DDSCAPS_ZBUFFER) != 0ul ||
         (list[0]->ddsCaps & (V9X_DDSCAPS_TEXTURE | V9X_DDSCAPS_3DDEVICE)) ==
             (V9X_DDSCAPS_TEXTURE | V9X_DDSCAPS_3DDEVICE))) {
        int placed = result == V9X_DDHAL_DRIVER_HANDLED &&
                     data->ddRVal == V9X_DD_OK;

        v9x_d3d_vol_log(placed ? "target-placed" : "target-left",
                        list[0]->ddsCaps, v9x_d3d_surface_size_of(list[0]),
                        placed ? list[0]->lpGbl->fpVidMem -
                                     v9x_hal->fb.linear_base : 0ul,
                        placed ? (DWORD)list[0]->lpGbl->lPitch : 0ul);
        if (!placed) {
            v9x_d3d_vol_log("target-room",
                            v9x_d3d_place_largest(data->lpDD, 0),
                            v9x_d3d_place_largest(data->lpDD, 1),
                            v9x_hal->fb.vram_bytes,
                            v9x_hal->engine.pool_bytes);
        }
    }
    if ((caps2 & V9X_DDSCAPS2_VOLUME) != 0ul) {
        v9x_d3d_vol_log("vol-created", result, data->ddRVal,
                       list[0]->lpGbl != 0 ? list[0]->lpGbl->fpVidMem : 0ul,
                       list[0]->lpGbl != 0 ? (DWORD)list[0]->lpGbl->lPitch
                                           : 0ul);
    }
    if ((caps2 & V9X_DDSCAPS2_CUBEMAP) != 0ul) {
        v9x_d3d_ps_log("cube-created", result, data->ddRVal,
                       list[0]->lpGbl != 0 ? list[0]->lpGbl->fpVidMem : 0ul,
                       list[0]->lpGbl != 0 ? (DWORD)list[0]->lpGbl->lPitch
                                           : 0ul);
    }
    return result;
}

void v9x_d3d_destroy_surface(V9X_DDHAL_DESTROYSURFACEDATA *data)
{
    const V9X_D3D_ENGINE_OPS *ops = v9x_d3d_engine();

    if (data == 0 || ops == 0 || ops->destroy_surface == 0) {
        return;
    }
    ops->destroy_surface(data);
}

void v9x_d3d_lock_surface(const V9X_DD_SURFACE_LCL *surface)
{
    const V9X_D3D_ENGINE_OPS *ops = v9x_d3d_engine();

    if (surface == 0 || ops == 0 || ops->lock_surface == 0) {
        return;
    }
    ops->lock_surface(surface);
}

void v9x_d3d_unlock_surface(const V9X_DD_SURFACE_LCL *surface)
{
    const V9X_D3D_ENGINE_OPS *ops = v9x_d3d_engine();

    if (surface == 0 || ops == 0 || ops->unlock_surface == 0) {
        return;
    }
    ops->unlock_surface(surface);
}

void v9x_d3d_surface_access(const V9X_DD_SURFACE_LCL *surface, int write)
{
    const V9X_D3D_ENGINE_OPS *ops = v9x_d3d_engine();

    if (ops == 0 || ops->surface_access == 0) {
        return;
    }
    ops->surface_access(surface, write);
}

void v9x_d3d_surface_written(const V9X_DD_SURFACE_LCL *surface)
{
    const V9X_D3D_ENGINE_OPS *ops = v9x_d3d_engine();

    if (surface == 0 || ops == 0 || ops->surface_written == 0) {
        return;
    }
    ops->surface_written(surface);
}

void v9x_d3d_cpu_access(const V9X_DD_SURFACE_LCL *surface)
{
    const V9X_D3D_ENGINE_OPS *ops = v9x_d3d_engine();

    if (surface == 0 || ops == 0 || ops->cpu_access == 0) {
        return;
    }
    ops->cpu_access(surface);
}

/*
 * The surface the context has a texture bound to, or null.
 *
 * The one service the engine asks of the core: the handle table is core
 * state, and whether the surface behind a handle is sampleable is an engine
 * question, so the lookup is here and the judgement is there.
 */
V9X_DD_SURFACE_LCL *v9x_d3d_context_texture_surface(
    const V9X_D3D_CONTEXT *context)
{
    V9X_D3D_TEXTURE *texture;

    if (context == 0 || context->texture_handle == 0ul) {
        /*
         * No handle is not an error - untextured geometry is ordinary. It is
         * counted because intel94 measured 3DMark99 drawing 96.5 per cent of
         * its primitives untextured with every refusal counter at zero, and
         * a zero here was the only way that could happen. Which zero it is
         * decides the fix, so the two are separated.
         */
        if (v9x_hal != 0) {
            ++v9x_hal->d3d_diagnostics.draws_no_handle;
        }
        return 0;
    }
    texture = v9x_d3d_texture_from_handle(context->texture_handle,
                                           (DWORD)context);
    if (texture == 0 || texture->lcl == 0) {
        /* A handle that names no live texture of this context. Unlike the
         * case above this is a defect wherever it comes from: the
         * application bound something, and the binding was lost. */
        if (v9x_hal != 0) {
            ++v9x_hal->d3d_diagnostics.draws_handle_unresolved;
        }
        return 0;
    }
    return texture->lcl;
}

DWORD __stdcall V9xD3dRenderPrimitive(
    V9X_D3DHAL_RENDERPRIMITIVEDATA *data);

/*
 * The screen-space clipper and the list builder live in the neutral render
 * core, src\display32
3d
3d_clip.c, since Phase 1a of the OpenGL plan
 * (2026-09-26); what stays here is the Direct3D context's part of each
 * call - the render target's size - and the two decisions the list builder asks the front end for. The
 * V9X_D3DTLVERTEX arrays are handed over as V9X_R3D_VERTEX, the same layout
 * field for field: the size is asserted here, the offsets on the host.
 */
typedef char v9x_d3d_assert_r3d_vertex[
    sizeof(V9X_R3D_VERTEX) == sizeof(V9X_D3DTLVERTEX) ? 1 : -1];
typedef char v9x_d3d_assert_r3d_list_staging[
    V9X_D3D_BATCH_MAX * 3u * sizeof(V9X_R3D_VERTEX) == 49152u ? 1 : -1];
typedef char v9x_d3d_assert_r3d_vertex_offsets[
    (offsetof(V9X_R3D_VERTEX, sx) == offsetof(V9X_D3DTLVERTEX, sx) &&
     offsetof(V9X_R3D_VERTEX, rhw) == offsetof(V9X_D3DTLVERTEX, rhw) &&
     offsetof(V9X_R3D_VERTEX, color) == offsetof(V9X_D3DTLVERTEX, color) &&
     offsetof(V9X_R3D_VERTEX, specular) == offsetof(V9X_D3DTLVERTEX, specular) &&
     offsetof(V9X_R3D_VERTEX, tu) == offsetof(V9X_D3DTLVERTEX, tu) &&
     offsetof(V9X_R3D_VERTEX, tv) == offsetof(V9X_D3DTLVERTEX, tv)) ? 1 : -1];
typedef char v9x_d3d_assert_r3d_fan[
    V9X_D3D_MAX_FAN_TRIANGLES == V9X_R3D_MAX_FAN_TRIANGLES ? 1 : -1];

/*
 * The context's viewport as a clip rectangle in out, clamped to the
 * target, or null when there is none or it covers the whole target.
 *
 * Null keeps every engine's path as it was: the core cuts to the target
 * only where clip_in_core asks, and a guard-band engine is sent the
 * triangle whole. A viewport smaller than the target is honoured by no
 * guard band and no target scissor, so it is cut here, in the core, for
 * every engine alike (docs\issues\2026-12-03-si-aps-water-red.md).
 */
static const V9X_R3D_RECT *v9x_d3d_viewport_rect(
    const V9X_D3D_CONTEXT *context, V9X_R3D_RECT *out)
{
    DWORD left = 0ul;
    DWORD top = 0ul;
    DWORD right = context->width;
    DWORD bottom = context->height;

    if (context->viewport_set != 0ul &&
        context->viewport_x < context->width &&
        context->viewport_y < context->height) {
        left = context->viewport_x;
        top = context->viewport_y;
        right = context->viewport_x + context->viewport_width;
        bottom = context->viewport_y + context->viewport_height;
        if (right > context->width || right < context->viewport_x) {
            right = context->width;
        }
        if (bottom > context->height || bottom < context->viewport_y) {
            bottom = context->height;
        }
    }
    /* DDI 9's scissor test cuts the same way, intersected with the
     * viewport; an empty intersection leaves an empty rectangle, which
     * passes nothing. */
    if (context->ddi9_scissor_enable != 0ul) {
        if (context->ddi9_scissor[0] > left) {
            left = context->ddi9_scissor[0];
        }
        if (context->ddi9_scissor[1] > top) {
            top = context->ddi9_scissor[1];
        }
        if (context->ddi9_scissor[2] < right) {
            right = context->ddi9_scissor[2];
        }
        if (context->ddi9_scissor[3] < bottom) {
            bottom = context->ddi9_scissor[3];
        }
        if (right < left) {
            right = left;
        }
        if (bottom < top) {
            bottom = top;
        }
    }
    if (left == 0ul && top == 0ul && right == context->width &&
        bottom == context->height) {
        return 0;
    }
    out->left = (float)(long)left;
    out->top = (float)(long)top;
    out->right = (float)(long)right;
    out->bottom = (float)(long)bottom;
    return out;
}

/* A DDI 9 scissor change: what was gathered under the old one is drawn
 * first, as for a viewport change (v9x_d3d_viewport_record). */
static void v9x_d3d_ps_flush(void);
static void v9x_d3d_dp2_draw_run(void);

static void v9x_d3d_scissor_record(V9X_D3D_CONTEXT *context, DWORD enable,
                                   const DWORD *rect)
{
    DWORD i;

    if (enable == context->ddi9_scissor_enable &&
        (rect == 0 || (rect[0] == context->ddi9_scissor[0] &&
                       rect[1] == context->ddi9_scissor[1] &&
                       rect[2] == context->ddi9_scissor[2] &&
                       rect[3] == context->ddi9_scissor[3]))) {
        return;
    }
    v9x_d3d_dp2_draw_run();
    v9x_d3d_ps_flush();
    context->ddi9_scissor_enable = enable;
    if (rect != 0) {
        for (i = 0ul; i < 4ul; ++i) {
            context->ddi9_scissor[i] = rect[i];
        }
    }
}

static int v9x_d3d_clip_triangle(const V9X_D3D_CONTEXT *context,
                                 const V9X_D3DTLVERTEX *triangle,
                                 V9X_D3DTLVERTEX *result)
{
    if (v9x_d3d_engine() == 0) {
        return -1;
    }
    return v9x_r3d_clip_triangle((const V9X_R3D_VERTEX *)triangle,
                                 (float)context->width,
                                 (float)context->height,
                                 (V9X_R3D_VERTEX *)result);
}

/*
 * Whether this triangle is a back face the application asked to remove.
 *
 * The mode applied is the context's, gated on the caps the engine published
 * (r3d_cull.h says why): describe_caps wrote them into the shared block, and
 * the same bits are what the application read before choosing a cull mode.
 * Decided on the vertices as handed over - before clipping, which keeps the
 * winding, and after the strip builders, which swap every odd triangle so
 * that a strip arrives here with one consistent winding.
 */
static unsigned long v9x_d3d_cull_mode(const V9X_D3D_CONTEXT *context)
{
    DWORD misc = v9x_hal != 0
        ? v9x_hal->d3d_global.hwCaps.dpcTriCaps.dwMiscCaps : 0ul;

    return v9x_r3d_cull_honoured(context->cull_mode,
                                 (misc & V9X_D3DPMISCCAPS_CULLCW) != 0ul,
                                 (misc & V9X_D3DPMISCCAPS_CULLCCW) != 0ul);
}

static int v9x_d3d_triangle_culled(const V9X_D3D_CONTEXT *context,
                                   const V9X_D3DTLVERTEX *triangle)
{
    unsigned long mode = v9x_d3d_cull_mode(context);

    return v9x_r3d_cull_triangle(mode,
                                 triangle[0].sx, triangle[0].sy,
                                 triangle[1].sx, triangle[1].sy,
                                 triangle[2].sx, triangle[2].sy);
}

/*
 * Slice 5f6 of docs\plans\directx9c-shader-model-3.md. Whether this
 * context's points take their size and sprites: a DirectX 9 context on
 * an engine with V9X_D3D_DX9_POINT, the one the caps tell so. Told
 * MaxPointSize 1, as every other context is, the runtime draws sized
 * points as triangles itself (measured, docs\decisions\
 * 2026-12-07-ps30-caps-5f6-points.md).
 */
static int v9x_d3d_points_sized(const V9X_D3D_CONTEXT *context)
{
    const V9X_D3D_ENGINE_OPS *ops = v9x_d3d_engine();

    return (context->ddi9 != 0ul ||
            (V9X_D3D_TNL_DEVICE_OFFERED && context->ddi8 != 0ul &&
             context->tnl != 0)) &&
           ops != 0 && ops->limits != 0 &&
           (ops->limits->dx9_features & V9X_D3D_DX9_POINT) != 0ul;
}

/* Whether its pre-transformed triangles are cut to 0 <= z <= 1: claimed
 * CLIPTLVERTS, the runtime leaves that to the driver while D3DRS_CLIPPING
 * is on, and draws z outside the range otherwise (measured, as above).
 * DirectX 8's runtime tells programs so whatever the driver claims, and
 * makes no cut itself (docs\issues\2026-12-23-dx8-pretransformed-depth-
 * not-cut.md), so every DirectX 8 context is cut. */
static int v9x_d3d_depth_clipped(const V9X_D3D_CONTEXT *context)
{
    if (context->clipping == 0ul) {
        return 0;
    }
    if (context->ddi8 != 0ul && context->ddi9 == 0ul) {
        return 1;
    }
    return v9x_d3d_points_sized(context);
}

static float v9x_d3d_bits_float(DWORD bits)
{
    union {
        DWORD bits;
        float value;
    } stored;

    stored.bits = bits;
    return stored.value;
}

/* A point's side under the context's states (v9x_dp2_point_size). */
static float v9x_d3d_point_side(const V9X_D3D_CONTEXT *context,
                                const V9X_DP2_FVF *layout,
                                const v9x_u8 *vertex)
{
    return v9x_dp2_point_size(layout, vertex,
                              v9x_d3d_bits_float(context->point_size),
                              v9x_d3d_bits_float(context->point_size_min),
                              v9x_d3d_bits_float(context->point_size_max),
                              V9X_D3D_CAPS9_MAX_POINT_SIZE);
}

/* A sprite corner's coordinates into the first sets of a wide vertex
 * (sets floats of four from V9X_D3D_PS9_WIDE_T, the 1.x vertex's place
 * for them too): every set's x and y, as POINTSPRITEENABLE replaces
 * them all. */
static void v9x_d3d_sprite_sets(float *wide, v9x_u32 sets, v9x_u32 corner)
{
    float u;
    float v;
    v9x_u32 s;

    v9x_dp2_point_corner(corner, &u, &v);
    for (s = 0ul; s < sets; ++s) {
        wide[V9X_D3D_PS9_WIDE_T + s * 4ul] = u;
        wide[V9X_D3D_PS9_WIDE_T + s * 4ul + 1ul] = v;
    }
}

/* What the list builder is given back: the engine and the context a batch
 * is drawn on, behind the void pointer the neutral core carries. */
typedef struct v9x_d3d_list_sink {
    const V9X_D3D_ENGINE_OPS *ops;
    V9X_D3D_CONTEXT *context;
    unsigned long cull_mode;    /* once per list, not per triangle */
    /* A records run's second-unit pairs (V9X_R3D_RECORDS.texcoords1) and
     * the storage they sit beside: a batch's pairs are at its offset from
     * uv1_base. Null for every sink but the DrawPrimitives2 run's. */
    const V9X_R3D_VERTEX *uv1_base;
    const float *uv1;
} V9X_D3D_LIST_SINK;

static int v9x_d3d_list_batch(void *user, const V9X_R3D_VERTEX *vertices,
                              v9x_u32 triangle_count)
{
    V9X_D3D_LIST_SINK *sink = (V9X_D3D_LIST_SINK *)user;

    return v9x_d3d_draw_batch(sink->ops, sink->context,
                              (const V9X_D3DTLVERTEX *)vertices,
                              triangle_count);
}

static int v9x_d3d_list_culled(void *user, const V9X_R3D_VERTEX *triangle)
{
    V9X_D3D_LIST_SINK *sink = (V9X_D3D_LIST_SINK *)user;

    if (sink->cull_mode == V9X_R3D_CULL_NONE) {
        return 0;
    }
    return v9x_r3d_cull_triangle(sink->cull_mode,
                                 triangle[0].sx, triangle[0].sy,
                                 triangle[1].sx, triangle[1].sy,
                                 triangle[2].sx, triangle[2].sy);
}

/*
 * A triangle the clipper refused, counted (clip_guard_dropped), with the
 * vertex of it farthest from the origin kept as float bits. A non-finite
 * coordinate compares as nothing under Open Watcom (r3d_clip.c), so the
 * pick is by magnitude bits: for finite floats of either sign, the larger
 * magnitude has the larger bits once the sign is masked off, and a NaN or
 * infinity, whose exponent is all ones, sorts above every finite value.
 */
#define V9X_D3D_FLOAT_MAGNITUDE 0x7ffffffful

static v9x_u32 v9x_d3d_float_bits(float value)
{
    union {
        float value;
        v9x_u32 bits;
    } stored;

    stored.value = value;
    return stored.bits;
}

static void v9x_d3d_note_guard_drop(const V9X_R3D_VERTEX *triangle)
{
    v9x_u32 best = 0ul;
    v9x_u32 index;

    if (v9x_hal == 0) {
        return;
    }
    ++v9x_hal->d3d_diagnostics.clip_guard_dropped;
    for (index = 0ul; index < 3ul; ++index) {
        v9x_u32 x = v9x_d3d_float_bits(triangle[index].sx);
        v9x_u32 y = v9x_d3d_float_bits(triangle[index].sy);
        v9x_u32 far_bits = (x & V9X_D3D_FLOAT_MAGNITUDE) >
                                   (y & V9X_D3D_FLOAT_MAGNITUDE)
                               ? (x & V9X_D3D_FLOAT_MAGNITUDE)
                               : (y & V9X_D3D_FLOAT_MAGNITUDE);

        if (index == 0ul || far_bits > best) {
            best = far_bits;
            v9x_hal->d3d_diagnostics.clip_guard_last_x = x;
            v9x_hal->d3d_diagnostics.clip_guard_last_y = y;
        }
    }
}

/*
 * A triangle list from one of the DX5 entry points, clipped where the engine
 * needs it, then drawn; r3d_clip.c says how the runs and fans are formed.
 */
static int v9x_d3d_draw_list(const V9X_D3D_ENGINE_OPS *ops,
                             V9X_D3D_CONTEXT *context,
                             const V9X_D3DTLVERTEX *vertices,
                             DWORD triangle_count)
{
    V9X_D3D_LIST_SINK sink;
    V9X_R3D_LIST list;
    V9X_R3D_LIST_STATS stats;
    V9X_R3D_RECT viewport;
    int ok;

    sink.ops = ops;
    sink.context = context;
    sink.cull_mode = v9x_d3d_cull_mode(context);
    sink.uv1_base = 0;
    sink.uv1 = 0;
    list.width = (float)context->width;
    list.height = (float)context->height;
    list.clip_in_core = ops->limits->clip_in_core;
    list.batch = v9x_d3d_list_batch;
    list.culled = v9x_d3d_list_culled;
    list.user = &sink;
    list.staging = v9x_d3d_list_staging;
    list.staging_triangles = (v9x_u32)v9x_d3d_batch_triangles(ops);
    list.stats = &stats;
    /* Onto the engine's pixel centres, in the staging (v9x_d3d_centre). */
    list.pixel_offset = v9x_d3d_centre_offset(ops);
    list.clip_rect = v9x_d3d_viewport_rect(context, &viewport);
    list.flat = context->shade_mode == V9X_D3DSHADE_FLAT ? 1ul : 0ul;
#if V9X_D3D_ZRANGE_CENSUS
    v9x_d3d_zcensus_vertices_of(vertices, triangle_count * 3ul);
#endif
    ok = v9x_r3d_draw_list(&list, (const V9X_R3D_VERTEX *)vertices,
                           triangle_count);
    if (v9x_hal != 0) {
        ++v9x_hal->d3d_diagnostics.r3d_list_calls;
        v9x_hal->d3d_diagnostics.r3d_list_triangles_in +=
            stats.triangles_in;
        v9x_hal->d3d_diagnostics.r3d_list_culled +=
            stats.triangles_culled;
        v9x_hal->d3d_diagnostics.r3d_list_clipped +=
            stats.triangles_clipped;
        v9x_hal->d3d_diagnostics.r3d_list_sink_batches +=
            stats.sink_batches;
        if (stats.triangles_refused != 0ul) {
            v9x_d3d_note_guard_drop(stats.refused);
            v9x_hal->d3d_diagnostics.clip_guard_dropped +=
                stats.triangles_refused - 1ul;
        }
    }
    return ok;
}

/*
 * The DirectDraw surface wrapper's local half, or nothing.
 *
 * THE POINTER IS NOT OURS. It arrives in a HAL callback's data block, and
 * this function used to test it for null and then read lpLcl - which is
 * exactly what it did on 2026-09-16 when Final Reality issued its first
 * RenderPrimitive with an lpExeBuf or lpTLBuf that was non-null and not a
 * surface. The HAL took an access violation at the `mov eax,0x4[eax]` that
 * reads that field and the application died with it, in two consecutive
 * boots, at the same module offset both times
 * (docs\issues\2026-09-16-final-reality-renders-black-and-the-hal-faults.md).
 *
 * A HAL cannot validate a pointer the runtime hands it. What it can do is
 * refuse to die on one: IsBadReadPtr asks the kernel whether the two dwords
 * are readable, and a callback that returns "no surface" produces a refused
 * draw, which the caller already handles everywhere this is used.
 *
 * Why this is worth a kernel call on a path taken twice per primitive: the
 * alternative measured behaviour is the whole application terminating. It is
 * also the only instrument that can say WHICH pointer was bad - the counters
 * carry the value, and a bad pointer that is merely refused leaves a number
 * behind rather than a machine somebody had to power off.
 *
 * IsBadReadPtr is a KERNEL32 import, which is the only DLL this HAL is
 * permitted to import from and already does.
 */
static V9X_DD_SURFACE_LCL *v9x_d3d_surface_lcl(void *surface, DWORD site)
{
    V9X_DD_SURFACE_INT *wrapper = (V9X_DD_SURFACE_INT *)surface;

    if (wrapper == 0) {
        return 0;
    }
    if (IsBadReadPtr(wrapper, sizeof(V9X_DD_SURFACE_INT))) {
        if (v9x_hal != 0) {
            ++v9x_hal->d3d_diagnostics.surface_int_rejected;
            v9x_hal->d3d_diagnostics.surface_int_last = (DWORD)wrapper;
            /* The site, and the set of sites. A capture that named only the
             * last one could be read as naming the only one, which is the
             * mistake this whole field exists to stop being repeated. */
            v9x_hal->d3d_diagnostics.surface_int_site = site;
            if (site != 0ul && site < 32ul) {
                v9x_hal->d3d_diagnostics.surface_int_sites |=
                    (1ul << site);
            }
        }
        return 0;
    }
    return wrapper->lpLcl;
}

/*
 * Which of the three target layouts a pixel format describes, or none: the
 * two 16 bpp ones, and XRGB8888 for a 32 bpp desktop
 * (docs\plans\32bpp-acceleration-and-3d.md, Phase 2).
 *
 * A format that is not one of these is refused by the caller rather than
 * guessed at: a driver that rendered 5:6:5 into a surface described as 5:5:5
 * would shift every colour by a bit with every HRESULT reporting success -
 * which is exactly what happened on 2026-09-02 when only display-layout
 * targets were classified and an offscreen one fell through to a default.
 * Which layouts an engine draws is the engine's answer, asked separately
 * (v9x_d3d_engine_renders).
 */
static int v9x_d3d_target_format_of(const V9X_DDPIXELFORMAT *format,
                                    DWORD *format_out)
{
    if (format == 0 || format_out == 0 ||
        format->dwSize != sizeof(V9X_DDPIXELFORMAT) ||
        (format->dwFlags & V9X_DDPF_RGB) == 0ul) {
        return 0;
    }
    if (format->dwRGBBitCount == 32ul &&
        format->dwRBitMask == 0x00ff0000ul &&
        format->dwGBitMask == 0x0000ff00ul &&
        format->dwBBitMask == 0x000000fful) {
        *format_out = V9X_D3D_TARGET_FORMAT_XRGB8888;
        return 1;
    }
    if (format->dwRGBBitCount != 16ul) {
        return 0;
    }
    if (format->dwRBitMask == 0x0000f800ul &&
        format->dwGBitMask == 0x000007e0ul &&
        format->dwBBitMask == 0x0000001ful) {
        *format_out = V9X_D3D_TARGET_FORMAT_RGB565;
        return 1;
    }
    if (format->dwRBitMask == 0x00007c00ul &&
        format->dwGBitMask == 0x000003e0ul &&
        format->dwBBitMask == 0x0000001ful) {
        *format_out = V9X_D3D_TARGET_FORMAT_XRGB1555;
        return 1;
    }
    return 0;
}

/*
 * A float render target's layout (V9X_D3D_TARGET_FORMAT_R16F up) by its
 * D3DFORMAT, under DDPF_D3DFORMAT or DDPF_FOURCC, where the engine draws
 * them (limits.float_targets). 0 for anything else.
 */
static int v9x_d3d_target_float_of(const V9X_D3D_ENGINE_LIMITS *limits,
                                   const V9X_DDPIXELFORMAT *format,
                                   DWORD *format_out)
{
    if (limits == 0 || limits->float_targets == 0ul || format == 0 ||
        (format->dwFlags & (V9X_DDPF_D3DFORMAT | V9X_DDPF_FOURCC)) == 0ul ||
        format->dwFourCC < V9X_D3DFMT_R16F ||
        format->dwFourCC > V9X_D3DFMT_A32B32G32R32F) {
        return 0;
    }
    /* Only the four-channel ones where the engine has no channel selects
     * (limits.float_four_channel). */
    if (limits->float_four_channel != 0ul &&
        format->dwFourCC != V9X_D3DFMT_A16B16G16R16F &&
        format->dwFourCC != V9X_D3DFMT_A32B32G32R32F) {
        return 0;
    }
    *format_out = V9X_D3D_TARGET_FORMAT_R16F +
                  (format->dwFourCC - V9X_D3DFMT_R16F);
    return 1;
}

/*
 * Whether a context's target keeps an alpha: a 32-bit surface with its own
 * format whose alpha is the top byte (A8R8G8B8), on an engine that keeps
 * what it draws there (limits.alpha_targets). Classified as XRGB8888 like
 * X8R8G8B8 (v9x_d3d_target_format_of); this is what tells them apart for
 * the clear's top byte.
 */
static int v9x_d3d_target_alpha(const V9X_DD_SURFACE_LCL *target)
{
    const V9X_D3D_ENGINE_OPS *ops = v9x_d3d_engine();
    const V9X_DDPIXELFORMAT *format;

    if (target == 0 || target->lpGbl == 0 || ops == 0 || ops->limits == 0 ||
        ops->limits->alpha_targets == 0ul ||
        (target->dwFlags & V9X_DDRAWISURF_HASPIXELFORMAT) == 0ul) {
        return 0;
    }
    format = &target->lpGbl->ddpfSurface;
    /* A16B16G16R16F and A32B32G32R32F keep theirs too. */
    if (ops->limits->float_targets != 0ul &&
        (format->dwFlags & (V9X_DDPF_D3DFORMAT | V9X_DDPF_FOURCC)) != 0ul &&
        (format->dwFourCC == V9X_D3DFMT_A16B16G16R16F ||
         format->dwFourCC == V9X_D3DFMT_A32B32G32R32F)) {
        return 1;
    }
    return (format->dwFlags & V9X_DDPF_ALPHAPIXELS) != 0ul &&
           format->dwRGBBitCount == 32ul &&
           format->dwRGBAlphaBitMask == 0xff000000ul;
}

/* Bytes a pixel of a classified target layout occupies. */
static DWORD v9x_d3d_target_bytes(DWORD format)
{
    static const BYTE float_bytes[6] = { 2u, 4u, 8u, 4u, 8u, 16u };

    if (V9X_D3D_TARGET_IS_FLOAT(format)) {
        return (DWORD)float_bytes[format - V9X_D3D_TARGET_FORMAT_R16F];
    }
    return format == V9X_D3D_TARGET_FORMAT_XRGB8888 ? 4ul : 2ul;
}

/*
 * Whether the engine draws a target of this layout on the current desktop.
 *
 * A target's pixel size must be the desktop's. Each engine's draw packs for
 * the target's format, but the fills a clear falls back to
 * (v9x_hal_color_fill) and the engine's own setup take their pixel size from
 * the mode, so a 16 bpp offscreen target on a 32 bpp desktop, or the
 * reverse, would be filled at the wrong width. Every engine refused that
 * already, by refusing any mode but 16 bpp.
 */
static int v9x_d3d_engine_renders(const V9X_D3D_ENGINE_LIMITS *limits,
                                  DWORD format)
{
    /* A float target is offscreen and cleared by the engine alone
     * (v9x_d3d_hsw_color_fill): no fill at the mode's width reaches it. */
    if (V9X_D3D_TARGET_IS_FLOAT(format)) {
        return v9x_hal != 0 && limits->float_targets != 0ul &&
               limits->target_pitch_max_xrgb8888 != 0ul;
    }
    if (v9x_hal == 0 ||
        v9x_hal->fb.bits_per_pixel != v9x_d3d_target_bytes(format) * 8ul) {
        return 0;
    }
    if (format == V9X_D3D_TARGET_FORMAT_XRGB8888) {
        return limits->target_pitch_max_xrgb8888 != 0ul;
    }
    return limits->target_bits_per_pixel == 16ul;
}

/* The engine's pitch limit for a target of this layout. */
static DWORD v9x_d3d_target_pitch_max(const V9X_D3D_ENGINE_LIMITS *limits,
                                      DWORD format)
{
    return format == V9X_D3D_TARGET_FORMAT_XRGB8888 ||
                   V9X_D3D_TARGET_IS_FLOAT(format)
               ? limits->target_pitch_max_xrgb8888
               : limits->target_pitch_max;
}

/* Whether the engine draws on a desktop of this depth at all: the
 * ContextCreate gate, before there is a target to classify. */
static int v9x_d3d_engine_renders_bpp(const V9X_D3D_ENGINE_LIMITS *limits,
                                      DWORD bits_per_pixel)
{
    if (bits_per_pixel == 32ul) {
        return limits->target_pitch_max_xrgb8888 != 0ul;
    }
    return bits_per_pixel == limits->target_bits_per_pixel;
}

/*
 * Record why a depth surface was refused, and return the failure so the
 * caller can write "return v9x_d3d_depth_reject(REASON);" in place of a bare
 * "return 0;". Every arm of the depth validation below has its own reason,
 * because the whole point of the field is that one guest run should say which
 * check fired rather than only that one did.
 */
static int v9x_d3d_depth_reject(DWORD reason)
{
    if (v9x_hal != 0) {
        v9x_hal->d3d_diagnostics.depth_reject = reason;
    }
    return 0;
}

/*
 * The context's target and depth buffer from their local objects. DDI 5 and
 * 6 name them by interface wrapper (v9x_d3d_set_target); DDI 7 names them
 * by LCL in ContextCreate and by CreateSurfaceEx handle in SETRENDERTARGET.
 * depth_offered: a depth surface was named, whether or not it resolved.
 */
static int v9x_d3d_set_target_lcl(V9X_D3D_CONTEXT *context,
                                  V9X_DD_SURFACE_LCL *target,
                                  V9X_DD_SURFACE_LCL *depth,
                                  int depth_offered)
{
    const V9X_D3D_ENGINE_OPS *ops = v9x_d3d_engine();
    const V9X_D3D_ENGINE_LIMITS *limits;
    V9X_DD_SURFACE_GBL *global;
    DWORD offset;
    DWORD last_byte;
    DWORD pitch;
    DWORD width;
    DWORD height;
    DWORD depth_offset = 0ul;
    DWORD depth_pitch = 0ul;
    DWORD target_format = V9X_D3D_TARGET_FORMAT_RGB565;
    DWORD pixel_bytes;
    DWORD depth_cell = 0ul;
    int primary;
    int display_layout;

    /*
     * Record the offer before anything can reject it, and key it off zbuffer
     * rather than depth: a non-null lpDDSZ that resolves to no lpLcl leaves
     * depth null, and that case must not read as "the runtime passed no depth
     * surface" - it is the one path on which the driver renders without depth
     * while every HRESULT reports success.
     */
    if (v9x_hal != 0 && depth_offered) {
        ++v9x_hal->d3d_diagnostics.depth_offered;
        v9x_hal->d3d_diagnostics.depth_caps = depth != 0 ? depth->ddsCaps
                                                         : 0ul;
        v9x_hal->d3d_diagnostics.depth_offset = 0ul;
        v9x_hal->d3d_diagnostics.depth_pitch = 0ul;
        v9x_hal->d3d_diagnostics.depth_reject =
            depth != 0 ? V9X_D3D_ZREJECT_NONE : V9X_D3D_ZREJECT_NO_LCL;
    }

    if (ops == 0 || context == 0 || target == 0 || target->lpGbl == 0 ||
        (target->ddsCaps & V9X_DDSCAPS_SYSTEMMEMORY) != 0ul) {
        return 0;
    }
    limits = ops->limits;
    global = target->lpGbl;
    offset = v9x_d3d_target_offset(limits, target);
    primary = (target->ddsCaps & V9X_DDSCAPS_PRIMARYSURFACE) != 0ul;
    display_layout = (target->ddsCaps &
        (V9X_DDSCAPS_PRIMARYSURFACE | V9X_DDSCAPS_BACKBUFFER)) != 0ul;
    pitch = (DWORD)global->lPitch;
    width = global->wWidth;
    height = global->wHeight;
    /* Low byte: 0x80 marks raw DDRAW metadata; bits 1:0 identify
     * offscreen/primary/backbuffer. The following event records the pitch
     * actually selected after display-layout normalization. */
    v9x_trace_push(V9X_TRACE_D3D_TARGET_LAYOUT,
                   ((pitch & 0xfffful) << 16) |
                   ((v9x_hal->fb.bits_per_pixel & 0xfful) << 8) | 0x80ul |
                   (primary ? 1ul : (display_layout ? 2ul : 0ul)));
    if (display_layout) {
        V9X_DDPIXELFORMAT *format = &v9x_hal->info.vmiData.ddpfDisplay;

        /* DDRAW's primary/flip-chain metadata has varied across the legacy
         * runtime paths. The scanout descriptor is authoritative for these
         * display-sized surfaces: using a stale surface pitch here creates
         * diagonal/striped S3D output and can walk beyond the page.
         *
         * A primary away from offset 0 is refused unless it heads a flip
         * chain: Flip swaps the buffers' video memory, so the front buffer
         * of a three-buffer chain sits at 0 one flip in three, and Glide's
         * grRenderBuffer(GR_BUFFER_FRONTBUFFER) clears were refused the
         * other two. The extent checks below bound it like any target. */
        if ((primary && offset != 0ul &&
             (target->ddsCaps & V9X_DDSCAPS_FLIP) == 0ul) ||
            !v9x_d3d_engine_renders_bpp(limits,
                                        v9x_hal->fb.bits_per_pixel) ||
            v9x_hal->info.vmiData.lDisplayPitch !=
                (LONG)v9x_hal->fb.pitch) {
            return 0;
        }
        /*
         * 5:6:5 or 5:5:5, and which one is recorded rather than assumed.
         *
         * This was a check for exactly 5:6:5 and nothing else. A 5:5:5 desktop
         * is the mode in which the S3D triangle engine's output lands in the
         * right channels, because that engine has no RGB565 destination
         * format at all - so refusing 5:5:5 here refused the only display mode
         * in which hardware Direct3D on this silicon is correct.
         */
        if (!v9x_d3d_target_format_of(format, &target_format)) {
            return 0;
        }
        pitch = v9x_hal->fb.pitch;
        width = v9x_hal->fb.width;
        height = v9x_hal->fb.height;
    } else {
        /*
         * An offscreen render target is in its own format when it carries one
         * and in the display's when it does not - DDRAW allocates ddpfSurface
         * only in the differing case, which DDRAWISURF_HASPIXELFORMAT reports,
         * so reading it unconditionally would read past the allocation.
         *
         * Classified for the same reason the display-layout branch is, and it
         * was not until 2026-09-02: the probe's 64x64 target took this branch,
         * kept a default of 5:6:5, and had 0xF800 written into a surface
         * everything else described as 5:5:5. A format that is neither layout
         * - a 32 bpp offscreen surface, say - is refused here, where before it
         * passed the size checks and was rasterized as 16 bits.
         */
        const V9X_DDPIXELFORMAT *format =
            (target->dwFlags & V9X_DDRAWISURF_HASPIXELFORMAT) != 0ul
                ? &global->ddpfSurface
                : &v9x_hal->info.vmiData.ddpfDisplay;

        if (!v9x_d3d_target_format_of(format, &target_format) &&
            ((target->dwFlags & V9X_DDRAWISURF_HASPIXELFORMAT) == 0ul ||
             !v9x_d3d_target_float_of(limits, format, &target_format))) {
            return 0;
        }
    }
    if (!v9x_d3d_engine_renders(limits, target_format)) {
        return 0;
    }
    pixel_bytes = v9x_d3d_target_bytes(target_format);
    v9x_trace_push(V9X_TRACE_D3D_TARGET_LAYOUT,
                   ((pitch & 0xfffful) << 16) |
                   ((v9x_hal->fb.bits_per_pixel & 0xfful) << 8) |
                   (primary ? 1ul : (display_layout ? 2ul : 0ul)));
    if (offset == 0xfffffffful || (!display_layout && global->lPitch <= 0l) ||
        (pitch & (limits->target_pitch_align - 1ul)) != 0ul ||
        pitch > v9x_d3d_target_pitch_max(limits, target_format) ||
        width == 0ul || width > pitch / pixel_bytes || height == 0ul ||
        width > limits->target_dimension_max ||
        height > limits->target_dimension_max) {
        return 0;
    }
    last_byte = (height - 1ul) * pitch + width * pixel_bytes;
    /* Wholly in stolen memory, or wholly in the texture pool where the
     * engine renders there; never across the two. */
    if (v9x_surface_range_fits(offset, last_byte, v9x_hal->fb.vram_bytes,
                               v9x_hal->engine.pool_offset,
                               v9x_hal->engine.pool_bytes,
                               limits->pool_targets) == V9X_FALSE) {
        return 0;
    }
    if (offset >= v9x_hal->fb.vram_bytes) {
        ++v9x_hal->d3d_diagnostics.target_pool_bound;
        v9x_d3d_ddi7_log("target-in-pool", offset, pitch, width, height);
    }
    if (depth != 0) {
        /* The surface's own cell (v9x_d3d_depth_cell_bytes): 4 for a 32-bit
         * depth buffer on an engine that takes one, the engine's 16-bit
         * size otherwise, 0 for a size it does not take. */
        DWORD depth_bytes = v9x_d3d_depth_cell_bytes(limits, depth);
        DWORD depth_last_byte;
        DWORD depth_expected;

        /*
         * One arm per reason. This was a single disjunction; it is split
         * because a run that reaches here and refuses has to say which check
         * refused, and folding six conditions into one return makes the
         * cheapest question - is the surface in system memory, or merely the
         * wrong size - cost another guest round trip to answer.
         */
        if (depth->lpGbl == 0) {
            return v9x_d3d_depth_reject(V9X_D3D_ZREJECT_NO_GBL);
        }
        if ((depth->ddsCaps & V9X_DDSCAPS_ZBUFFER) == 0ul) {
            return v9x_d3d_depth_reject(V9X_D3D_ZREJECT_NOT_ZBUFFER);
        }
        if ((depth->ddsCaps & V9X_DDSCAPS_SYSTEMMEMORY) != 0ul) {
            return v9x_d3d_depth_reject(V9X_D3D_ZREJECT_SYSTEM_MEMORY);
        }
        if (depth_bytes == 0ul) {
            return v9x_d3d_depth_reject(V9X_D3D_ZREJECT_FORMAT);
        }
        if (depth->lpGbl->lPitch <= 0l) {
            return v9x_d3d_depth_reject(V9X_D3D_ZREJECT_PITCH);
        }
        if (depth->lpGbl->wWidth < width || depth->lpGbl->wHeight < height) {
            return v9x_d3d_depth_reject(V9X_D3D_ZREJECT_DIMENSIONS);
        }
        /* In stolen memory, or in the texture pool where Gen3 put a Z
         * buffer stolen memory had no room for (v9x_d3d_i9xx_create_depth);
         * bounded below by the range it is in. */
        depth_offset = v9x_surface_sample_offset(depth);
        depth_pitch = (DWORD)depth->lpGbl->lPitch;
        if (v9x_hal != 0) {
            v9x_hal->d3d_diagnostics.depth_offset = depth_offset;
            v9x_hal->d3d_diagnostics.depth_pitch = depth_pitch;
        }
        /*
         * The footprint is measured on the depth surface's own dimensions
         * rather than the render target's. The target is never larger - that
         * is checked just above - so the old form was not out of bounds, but
         * it was correct only because the hardware clip rectangle happens to
         * be programmed from the target. Bounding the surface by its own size
         * makes it safe by construction instead of by coincidence.
         */
        depth_last_byte =
            ((DWORD)depth->lpGbl->wHeight - 1ul) * depth_pitch +
            (DWORD)depth->lpGbl->wWidth * depth_bytes;
        /*
         * The engine drops the low three bits of the depth base address, so an
         * unaligned offset would have the chip addressing up to seven bytes
         * below what was validated here. dwZBufferAlign = 8 asks DirectDraw
         * for an aligned surface; it does not promise one.
         */
        if ((depth_offset & 7ul) != 0ul) {
            return v9x_d3d_depth_reject(V9X_D3D_ZREJECT_UNALIGNED);
        }
        /*
         * And it must not overlap the visible framebuffer.
         *
         * Everything else here bounds the depth surface inside VRAM, which
         * includes the scanned-out region. Depth writes landing there are the
         * one failure in this feature that is destructive rather than merely
         * wrong - the screen fills with depth values - so the region is
         * excluded explicitly rather than left to the heap always allocating
         * above it.
         */
        if (depth_offset < v9x_hal->fb.visible_bytes) {
            return v9x_d3d_depth_reject(V9X_D3D_ZREJECT_OVERLAPS_FB);
        }
        /*
         * The DDK ignores lPitch for depth and programs its own stride,
         * (width * bytes + 7) & ~7 (D3DDRV.C:71). If DirectDraw's pitch
         * disagrees with that, the driver and the chip hold different ideas of
         * where each depth row starts and nothing downstream can tell which is
         * right - so refuse rather than pick one.
         */
        depth_expected =
            (((DWORD)depth->lpGbl->wWidth * depth_bytes) + 7ul) & ~7ul;
        /* An engine that programs the surface's own pitch may have one wider
         * than the packed row (depth_pitch_own); it may never be narrower. */
        if (limits->depth_pitch_own != 0ul
                ? depth_pitch < depth_expected
                : depth_pitch != depth_expected) {
            return v9x_d3d_depth_reject(V9X_D3D_ZREJECT_PITCH);
        }
        /* A 32-bit cell's rows are as wide as an XRGB8888 target's, and
         * bounded as one where the engine has that bound: the MGA's Z at
         * 1280 pixels is 5120 bytes, past its 16 bpp 4096. */
        if ((depth_pitch & (limits->target_pitch_align - 1ul)) != 0ul ||
            depth_pitch > (depth_bytes == 4ul &&
                                   limits->target_pitch_max_xrgb8888 != 0ul
                               ? limits->target_pitch_max_xrgb8888
                               : limits->target_pitch_max)) {
            return v9x_d3d_depth_reject(V9X_D3D_ZREJECT_PITCH);
        }
        {
            /* The end of the range the surface lies in: a pool Z may not
             * run past the pool, a stolen one past stolen memory. */
            DWORD range_end = depth_offset < v9x_hal->fb.vram_bytes
                                  ? v9x_hal->fb.vram_bytes
                                  : v9x_hal->engine.pool_offset +
                                        v9x_hal->engine.pool_bytes;

            if (depth_offset == 0xfffffffful ||
                depth_last_byte > range_end ||
                depth_offset > range_end - depth_last_byte) {
                return v9x_d3d_depth_reject(V9X_D3D_ZREJECT_BOUNDS);
            }
            if (depth_offset >= v9x_hal->fb.vram_bytes) {
                v9x_d3d_ddi7_log("depth-in-pool", depth_offset, depth_pitch,
                                 (DWORD)depth->lpGbl->wWidth,
                                 (DWORD)depth->lpGbl->wHeight);
            }
        }
        if (v9x_hal != 0) {
            ++v9x_hal->d3d_diagnostics.depth_accepted;
            v9x_hal->d3d_diagnostics.depth_reject = V9X_D3D_ZREJECT_ACCEPTED;
        }
        depth_cell = depth_bytes;
    }
    context->target = target;
    context->zbuffer = depth;
    if (depth != 0) {
        v9x_d3d_grab_depth_surface = depth;
        v9x_d3d_grab_depth_pid = context->pid;
    }
    context->target_offset = offset;
    context->target_format = target_format;
    context->pitch = pitch;
    context->width = width;
    context->height = height;
    /* A new target starts with the whole of it as its viewport. */
    context->viewport_set = 0ul;
    context->depth_offset = depth_offset;
    context->depth_pitch = depth_pitch;
    context->depth_bytes = depth_cell;
    context->stencil_bits = depth != 0 && depth_cell == 4ul
                                ? v9x_d3d_depth_cell_stencil(limits, depth)
                                : 0ul;
    /*
     * Attaching a depth surface turns depth testing on; detaching turns it
     * off. That is the DDK's behaviour (D3DCB2.C:57-66), and it is what makes
     * a title that attaches a Z buffer and never sends ZENABLE render with
     * depth rather than without it. The render states own these afterwards.
     */
    context->z_enable = depth != 0 ? 1ul : 0ul;
    context->z_write = depth != 0 ? 1ul : 0ul;
    return 1;
}

static int v9x_d3d_set_target(V9X_D3D_CONTEXT *context, void *surface,
                              void *zbuffer)
{
    return v9x_d3d_set_target_lcl(
        context, v9x_d3d_surface_lcl(surface, V9X_D3D_LCL_SITE_TARGET),
        zbuffer != 0 ? v9x_d3d_surface_lcl(zbuffer, V9X_D3D_LCL_SITE_ZBUFFER)
                     : 0,
        zbuffer != 0);
}

/*
 * The depth "surface" of a raw depth buffer (render interface ABI 5).
 * The engines only test the depth object for null (the survey of
 * 2026-10-14: d3d_mach64_map.c, d3d_soft.c, d3d_virge.c and the others
 * read the offset and pitch), so a raw depth buffer needs a non-null
 * object and nothing more. It is zeroed so that a reader that did
 * dereference it would find no GBL rather than another surface's.
 */
static V9X_DD_SURFACE_LCL v9x_d3d_raw_depth_object;

/*
 * A target, and a depth buffer or none, named by linear address (render
 * interface ABI 5, for ATI3DCIF.DLL; docs\plans\ati-3dcif-wrapper.md,
 * Phase 3). The refusals are the offscreen branch of v9x_d3d_set_target's,
 * taken from the raw values instead of a GBL: the address inside the
 * frame-buffer mapping and the extent inside video memory
 * (r3d_validate.c), the engine's bits per pixel, pitch alignment and
 * maximum, and for depth the 8-byte base, the packed pitch and the
 * exclusion of the visible frame buffer, each for the reason given there.
 * There is no surface to read a format from, so the caller's is taken,
 * one the engine draws on this desktop.
 */
static int v9x_d3d_set_target_raw(V9X_D3D_CONTEXT *context,
                                  const V9X_R3D_ABI_RAW *raw_target,
                                  const V9X_R3D_ABI_RAW *raw_depth)
{
    const V9X_D3D_ENGINE_OPS *ops = v9x_d3d_engine();
    const V9X_D3D_ENGINE_LIMITS *limits;
    V9X_R3D_SURFACE target;
    V9X_R3D_SURFACE depth;
    DWORD base;
    DWORD vram;
    DWORD depth_bytes;
    DWORD depth_expected;
    int has_depth = raw_depth != 0 && raw_depth->address != 0;

    if (ops == 0 || context == 0 || v9x_hal == 0 ||
        (v9x_hal->fb.flags & V9X_DD_FB_VALID) == 0ul) {
        return 0;
    }
    limits = ops->limits;
    base = v9x_hal->fb.linear_base;
    vram = v9x_hal->fb.vram_bytes;
    if (v9x_r3d_validate_raw(raw_target, (DWORD)raw_target->address, base,
                             vram, &target) != V9X_R3D_RESULT_OK ||
        v9x_r3d_validate_surface(&target, vram,
                                 limits->target_dimension_max) !=
            V9X_R3D_RESULT_OK) {
        return 0;
    }
    /* The engine must draw the caller's layout on this desktop. */
    if (!v9x_d3d_engine_renders(limits, target.format) ||
        (target.pitch & (limits->target_pitch_align - 1ul)) != 0ul ||
        target.pitch > v9x_d3d_target_pitch_max(limits, target.format)) {
        return 0;
    }
    if (has_depth) {
        if (v9x_r3d_validate_raw(raw_depth, (DWORD)raw_depth->address, base,
                                 vram, &depth) != V9X_R3D_RESULT_OK ||
            v9x_r3d_validate_depth(&depth, &target, vram,
                                   limits->target_dimension_max) !=
                V9X_R3D_RESULT_OK) {
            return 0;
        }
        depth_bytes = limits->depth_bits_per_pixel >> 3;
        depth_expected = ((depth.width * depth_bytes) + 7ul) & ~7ul;
        if ((depth.offset & 7ul) != 0ul ||
            depth.offset < v9x_hal->fb.visible_bytes ||
            (limits->depth_pitch_own != 0ul
                 ? depth.pitch < depth_expected
                 : depth.pitch != depth_expected) ||
            (depth.pitch & (limits->target_pitch_align - 1ul)) != 0ul ||
            depth.pitch > limits->target_pitch_max) {
            return 0;
        }
    }
    context->target = 0;
    context->zbuffer = has_depth ? &v9x_d3d_raw_depth_object : 0;
    context->target_offset = target.offset;
    context->target_format = target.format;
    context->pitch = target.pitch;
    context->width = target.width;
    context->height = target.height;
    /* A new target starts with the whole of it as its viewport. */
    context->viewport_set = 0ul;
    context->depth_offset = has_depth ? depth.offset : 0ul;
    context->depth_pitch = has_depth ? depth.pitch : 0ul;
    /* A raw depth buffer is the engine's 16-bit one: the interface names
     * no depth format. */
    context->depth_bytes = has_depth ? limits->depth_bits_per_pixel >> 3
                                     : 0ul;
    context->stencil_bits = 0ul;
    context->z_enable = has_depth ? 1ul : 0ul;
    context->z_write = has_depth ? 1ul : 0ul;
    return 1;
}

/*
 * The T&L device's per-context block (hardware T&L step 6): the state the
 * DX7 records and render states set (d3d_tnl.h), and the batch of
 * untransformed vertices being gathered for the engine's draw_tnl - each
 * vertex once, with its normal and stage 1's pair, then the triangles'
 * indices. In the creating process's own memory, as the handle tables are
 * (VirtualAlloc): this DLL's data is shared by every process, and about
 * 34 KB a context would be in its file otherwise.
 *
 * 400 vertices and 1,200 indices: with stage 1's pairs that is 16,000
 * and 2,400 bytes, inside the 18,432 the Haswell slot's vertex area keeps
 * for an indexed T&L draw (d3d_hsw.c), and 4,800 bytes of normals inside
 * its 6,144.
 */
#define V9X_D3D_TNL_BATCH_VERTICES 400ul
#define V9X_D3D_TNL_BATCH_INDICES  1200ul
#define V9X_D3D_TNL_CACHE          64ul
/* The gathered-by-index batch's bounds: its indices, and the bytes of
 * vertices its index range spans, inside the Haswell slot's vertex area
 * less the T&L tail (54 KB) with its indices. */
#define V9X_D3D_TNL_RAW_INDICES    3072ul
#define V9X_D3D_TNL_RAW_BYTES      0xc000ul
#define V9X_D3D_TNL_RAW_SEGS       64ul

typedef struct v9x_d3d_tnl_block {
    V9X_D3D_TNL_STATE state;
    /* The batch's vertex format, and whether it carries stage 1. */
    V9X_D3D_TNL_LAYOUT layout;
    int two;
    const V9X_D3D_ENGINE_OPS *ops;
    V9X_R3D_TNL_KEY key;
    V9X_R3D_TNL_CONSTANTS constants;
    DWORD vertex_count;
    DWORD index_count;
    V9X_R3D_VERTEX vertices[V9X_D3D_TNL_BATCH_VERTICES];
    float normals[V9X_D3D_TNL_BATCH_VERTICES * 3ul];
    float uv1[V9X_D3D_TNL_BATCH_VERTICES * 2ul];
    v9x_u16 indices[V9X_D3D_TNL_BATCH_INDICES];
    /* The pool vertices already in the batch, by address: a strip or an
     * indexed list names each several times, and is converted once. */
    const v9x_u8 *cache_source[V9X_D3D_TNL_CACHE];
    v9x_u16 cache_index[V9X_D3D_TNL_CACHE];
    /* For the context's summary line (V9XD7.LOG): batches and triangles
     * drawn, batches the engine declined, primitives the T&L path does not
     * draw (points and lines). */
    DWORD batches;
    DWORD triangles;
    DWORD declined;
    DWORD undrawn;
    /* For an engine that fetches object-space vertices as they lie
     * (draw_tnl_fvf, 2026-12-18): the batch as indices into the call's
     * own vertices, counted from raw_ref, which may lie below it, and
     * their bounds - no vertex converted. */
    /* The key and constants last built, kept while the T&L state and
     * the format are unchanged (state_serial counts the state's changes);
     * constants_serial names them for the engine. */
    DWORD state_serial;
    DWORD key_serial;
    int key_valid;
    V9X_D3D_TNL_LAYOUT key_layout;
    DWORD constants_serial;
    const v9x_u8 *raw_ref;
    long raw_low;
    long raw_high;
    DWORD raw_count;
    /* The GPU-held vertex buffer the batch's draws all come from
     * (ops->vertex_resident), 0 for a batch the engine copies. */
    DWORD raw_vb;
    long raw_index[V9X_D3D_TNL_RAW_INDICES];
    v9x_u16 raw_list[V9X_D3D_TNL_RAW_INDICES];
    /*
     * A batch of indexed lists kept as the application's own indices
     * (2026-12-19): raw_segs runs of raw_seg_count indices at
     * raw_seg_words, each raw_seg_off vertices from raw_ref, and nothing
     * in raw_index. They were widened into raw_index, rebased into
     * raw_list at the flush and stored in the slot: three passes, which
     * are one now for a batch of one draw (the engine stores and rebases
     * them) and two for more. Any other primitive joining the batch
     * widens them first (v9x_d3d_tnl_raw_unseg). They lie in the call's
     * memory, which the batch outlives only until DrawPrimitives2
     * returns or a BUFFERBLT, both of which draw it first.
     */
    DWORD raw_segs;
    const v9x_u16 *raw_seg_words[V9X_D3D_TNL_RAW_SEGS];
    DWORD raw_seg_count[V9X_D3D_TNL_RAW_SEGS];
    long raw_seg_off[V9X_D3D_TNL_RAW_SEGS];
} V9X_D3D_TNL_BLOCK;

static void v9x_d3d_tnl_raw_unseg(V9X_D3D_TNL_BLOCK *block);

static V9X_D3D_TNL_BLOCK *v9x_d3d_tnl_block_new(void)
{
    V9X_D3D_TNL_BLOCK *block = (V9X_D3D_TNL_BLOCK *)VirtualAlloc(
        0, sizeof(V9X_D3D_TNL_BLOCK), MEM_COMMIT, PAGE_READWRITE);

    if (block != 0) {
        v9x_d3d_tnl_init(&block->state);
    }
    return block;
}

DWORD __stdcall V9xD3dContextCreate(V9X_D3DHAL_CONTEXTCREATEDATA *data)
{
    const V9X_D3D_ENGINE_OPS *ops = v9x_d3d_engine();
    const V9X_ENGINE32_OPS *engine2d;
    DWORD index;
    V9X_D3D_CONTEXT *context;

    v9x_trace_enter(V9X_TRACE_D3D_CTXCREATE,
                    data != 0 ? data->dwPID : 0ul);
    V9X_DP2_RING_EVENT(V9X_DP2R_CONTEXT_CREATE, 0ul, 0ul);
    v9x_dp2_ring_rearm();
    v9x_d3d_dp2_forget_probes();
    engine2d = v9x_engine32();
    if (engine2d != 0 && engine2d->direct3d_used != 0) {
        engine2d->direct3d_used();
    }
    if (ops == 0 || data == 0 || v9x_hal == 0 || data->lpDDS == 0 ||
        (v9x_hal->fb.flags & V9X_DD_FB_VALID) == 0ul ||
        !v9x_d3d_engine_renders_bpp(ops->limits,
                                    v9x_hal->fb.bits_per_pixel)) {
        if (data != 0) {
            data->ddrval = 0x80070057ul;
        }
        if (v9x_hal != 0) {
            ++v9x_hal->d3d_diagnostics.context_rejects;
        }
        v9x_trace_exit(V9X_TRACE_D3D_CTXCREATE, 0x80070057ul);
        return V9X_DDHAL_DRIVER_HANDLED;
    }
    for (index = 0ul; index < V9X_D3D_CONTEXT_COUNT; ++index) {
        context = &v9x_d3d_contexts[index];
        if (context->active == 0ul) {
            /*
             * A DDI 7 driver object is handed the DirectDraw local object
             * and the surfaces' local halves here, not the global object
             * and the interface wrappers: the local object is the one
             * CreateSurfaceEx names, and V9XD32's T1-T11 draw right with
             * the surfaces read as LCLs (the 4570, boots 89-92).
             */
            int level = v9x_d3d_ddi_for_object();
            int ddi7;
            int targeted;

            /* The object's level is the process's that made it, and
             * DirectDraw keeps the object for the next program when the
             * mode does not change: V9XD32 run twice in one boot made its
             * second run's DirectX 7 contexts at the first run's DDI 8
             * (its T17 loads D3D8.DLL), and every DDI 7 path - the
             * stages' own program among them - was skipped (2026-12-19).
             * A process that has loaded neither D3D8.DLL nor D3D9.DLL
             * drives a DDI 8 object through the DirectX 7 runtime. */
            if (level == V9X_D3D_DDI8 &&
                v9x_d3d_dp2_for_process() == V9X_D3D_DDI7) {
                level = V9X_D3D_DDI7;
            }
            ddi7 = level >= V9X_D3D_DDI7;

            if (ddi7) {
                targeted = v9x_d3d_set_target_lcl(
                    context, (V9X_DD_SURFACE_LCL *)data->lpDDS,
                    (V9X_DD_SURFACE_LCL *)data->lpDDSZ, data->lpDDSZ != 0);
            } else {
                targeted = v9x_d3d_set_target(context, data->lpDDS,
                                              data->lpDDSZ);
            }
            context->ddi7 = ddi7 ? 1ul : 0ul;
            context->dd_local = ddi7 ? data->lpDDGbl : 0;
            /* DDI 8: no format, stream or indices until the runtime sets
             * them; a slot another context left must not lend its own. */
            context->ddi8 = level == V9X_D3D_DDI8 ? 1ul : 0ul;
            context->runtime8 =
                context->ddi8 != 0ul || v9x_d3d_runtime8_loaded() ? 1ul : 0ul;
            context->fixed_serial = 1ul;
            context->fixed_seen = 0ul;
            context->fixed_generation = 0ul;
            context->fixed_shader = 0;
            context->ddi8_fvf = 0ul;
            {
                V9X_D3D_VS_STATE *vs = v9x_d3d_vs_state(context);
                DWORD s;

                vs->handle = 0ul;
                vs->decl = 0ul;
                vs->repack = 0ul;
                vs->func9 = 0ul;
                vs->decl9 = 0ul;
                vs->fvf9 = 0ul;
                vs->dirty9 = 0ul;
                vs->c_high = 0ul;
                vs->store9 = 0;     /* an ended process's went with it */
                for (s = 0ul; s < 16ul; ++s) {
                    vs->flow.i[s][0] = 0;
                    vs->flow.i[s][1] = 0;
                    vs->flow.i[s][2] = 0;
                    vs->flow.i[s][3] = 0;
                    vs->flow.b[s] = 0ul;
                }
                for (s = 0ul; s < V9X_VS11_STREAMS; ++s) {
                    vs->stream[s] = 0ul;
                    vs->stride[s] = 0ul;
                    vs->offset[s] = 0ul;
                }
            }
            v9x_d3d_ddi9_layouts_of(context)->valid = 0ul;
            v9x_d3d_ddi9_layouts_of(context)->current =
                V9X_D3D_DDI9_LAYOUT_NONE;
            context->ddi8_stream = 0ul;
            context->ddi8_stream_stride = 0ul;
            context->ddi8_stream_user = 0ul;
            context->ddi8_indices = 0ul;
            context->ddi8_index_stride = 0ul;
            context->ddi8_ps = 0ul;
            context->ddi8_stage_texture[0] = 0ul;
            context->ddi8_stage_texture[1] = 0ul;
            context->ddi8_stage_texture[2] = 0ul;
            context->ddi8_stage_texture[3] = 0ul;
            context->ddi8_ps_dropped = 0ul;
            context->ddi8_ps_triangles = 0ul;
            /* DDI 9: the target and depth as handles, for the records
             * that replace one of them (they are LCLs here, ddi7). */
            context->ddi9 = level == V9X_D3D_DDI8 && v9x_d3d_ddi9_for_object()
                                ? 1ul : 0ul;
            context->ddi9_stream_offset = 0ul;
            context->ddi9_scissor_enable = 0ul;
            {
                DWORD d;

                for (d = 0ul; d < V9X_D3D_DDI9_DECLS; ++d) {
                    context->ddi9_decl_handle[d] = 0ul;
                    context->ddi9_decl_fvf[d] = 0ul;
                }
            }
            context->ddi9_scissor[0] = 0ul;
            context->ddi9_scissor[1] = 0ul;
            context->ddi9_scissor[2] = 0ul;
            context->ddi9_scissor[3] = 0ul;
            context->ddi9_target = context->ddi9 != 0ul
                ? v9x_d3d_surface_handle_of(
                      (V9X_DD_SURFACE_LCL *)data->lpDDS) : 0ul;
            context->ddi9_depth = context->ddi9 != 0ul
                ? v9x_d3d_surface_handle_of(
                      (V9X_DD_SURFACE_LCL *)data->lpDDSZ) : 0ul;
            {
                DWORD s;
                DWORD i;

                for (s = 0ul; s < 8ul; ++s) {
                    for (i = 0ul; i < 4ul; ++i) {
                        context->ddi8_ps_const[s][i] = 0.0f;
                    }
                }
                for (s = 0ul; s < 4ul; ++s) {
                    v9x_d3d_ps_stage_reset(&context->ddi8_ps_stage[s], s);
                }
                /* PS 2.0's 32 constants and 16 samplers (step 4b). */
                {
                    V9X_D3D_PS9_STATE *ps9 = v9x_d3d_ps9_state(context);

                    for (s = 0ul; s < V9X_D3D_PS9_CONSTANTS; ++s) {
                        for (i = 0ul; i < 4ul; ++i) {
                            ps9->constants[s][i] = 0.0f;
                        }
                    }
                    for (s = 0ul; s < V9X_D3D_PS9_INTS; ++s) {
                        for (i = 0ul; i < 4ul; ++i) {
                            ps9->ints[s][i] = 0;
                        }
                        ps9->bools[s] = 0ul;
                    }
                    v9x_d3d_ps9_touch(ps9);
                    for (s = 0ul; s < V9X_D3D_PS9_SAMPLERS; ++s) {
                        v9x_d3d_ps_stage_reset(&ps9->stage[s], s);
                    }
                    ps9->triangles = 0ul;
                    ps9->dropped = 0ul;
                }
            }
            /* The T&L device: DDI 7 on an engine that draws T&L. Made
             * fresh, so a slot another process left holds nothing of its
             * memory. Without it the context draws pre-transformed
             * vertices only, as at DDI 6. */
            context->tnl = 0;
            if (ddi7 && targeted &&
                (ops->draw_tnl != 0 || ops->draw_tnl_fvf != 0) &&
                ops->tnl_available != 0 && ops->tnl_available()) {
                context->tnl = v9x_d3d_tnl_block_new();
            }
            /* State blocks: a DDI 7 runtime sends them to the driver
             * (D3DDP2OP_STATESET), Ballance's about 140 of them (GitHub
             * 53). In the creating process's memory, as the T&L block. */
            context->sblock = 0;
            if (ddi7 && targeted) {
                V9X_D3D_SB_STORE *store = (V9X_D3D_SB_STORE *)VirtualAlloc(
                    0, sizeof(V9X_D3D_SB_STORE), MEM_COMMIT, PAGE_READWRITE);

                if (store != 0) {
                    v9x_d3d_sb_init(store);
                }
                context->sblock = store;
            }
            /* Hardware vertex processing's record state (step 2), for a
             * DDI 8 or 9 context (a DirectX 8 runtime's declarations come
             * in CREATEVERTEXSHADER), in the creating process's memory as
             * the blocks above. */
            context->vp = 0;
            if (context->ddi8 != 0ul && targeted) {
                V9X_VP_STATE *vp = (V9X_VP_STATE *)VirtualAlloc(
                    0, sizeof(V9X_VP_STATE), MEM_COMMIT, PAGE_READWRITE);

                if (vp != 0) {
                    v9x_vp_state_init(vp);
                }
                context->vp = vp;
            }
            if (!targeted) {
                data->ddrval = 0x80070057ul;
                ++v9x_hal->d3d_diagnostics.context_rejects;
                v9x_trace_exit(V9X_TRACE_D3D_CTXCREATE, data->ddrval);
                return V9X_DDHAL_DRIVER_HANDLED;
            }
            context->pid = data->dwPID;
            v9x_d3d_note_client(data->dwPID);
            v9x_d3d_note_process(V9X_DIAG_PROCESS_D3D);
            v9x_soft_rows_context_open();
            if (v9x_hal->d3d_diagnostics.uptime_first_d3d == 0ul) {
                v9x_hal->d3d_diagnostics.uptime_first_d3d = GetTickCount();
            }
            context->specular_enable = 0ul;
            context->texture_factor = 0xfffffffful;
            context->fog_enable = 0ul;
            context->fog_color = 0ul;
            v9x_d3d_fog_table_init(&context->fog_table);
            context->alpha_blend_enable = 0ul;
            context->src_blend = V9X_D3DBLEND_SRCALPHA;
            context->dest_blend = V9X_D3DBLEND_INVSRCALPHA;
            context->texture_handle = 0ul;
            context->texture_min = V9X_D3DFILTER_NEAREST;
            context->texture_mag = V9X_D3DFILTER_NEAREST;
            context->texture_blend = V9X_D3DTBLEND_MODULATE;
            context->texture_alpha_diffuse = 0ul;
            context->texture_wrap = 1ul;
            /* Direct3D's own default for D3DRENDERSTATE_TEXTUREADDRESS, so an
             * application that never sets it tiles rather than stretching. */
            context->texture_address = V9X_D3DTADDRESS_WRAP;
            context->texture_border = 0ul;
            context->wrap_u = 0ul;
            context->wrap_v = 0ul;
            context->shade_mode = V9X_D3DSHADE_GOURAUD;
            /* Direct3D's own default: back faces run counterclockwise. */
            context->cull_mode = V9X_R3D_CULL_CCW;
            /*
             * Only z_func. depth_offset, depth_pitch, z_enable and z_write are
             * owned by v9x_d3d_set_target, which ran above - resetting them
             * here would discard the decision it just made about the attached
             * depth surface. D3DCMP_LESS is the DDK's default (D3DCTXT.C:351).
             */
            context->z_func = V9X_D3DCMP_LESS;
            context->alpha_test_enable = 0ul;
            context->alpha_func = V9X_D3DCMP_ALWAYS;
            context->alpha_ref = 0ul;
            v9x_d3d_context_stencil_defaults(context);
            /* Direct3D's stage-0 defaults (d3dtypes.h): modulate the
             * texture by the diffuse colour, take alpha from the texture,
             * point sampling, no mip-mapping. */
            context->stage_texture = 0ul;
            context->stage_color_op = V9X_D3DTOP_MODULATE;
            context->stage_color_arg1 = V9X_D3DTA_TEXTURE;
            context->stage_color_arg2 = V9X_D3DTA_CURRENT;
            context->stage_alpha_op = V9X_D3DTOP_SELECTARG1;
            context->stage_min = V9X_D3DTFG_POINT;
            context->stage_mip = V9X_D3DTFP_NONE;
            context->stage_texcoord = 0ul;
            context->stage_alpha_arg1 = V9X_D3DTA_TEXTURE;
            context->stage_alpha_arg2 = V9X_D3DTA_CURRENT;
            /* And stage 1's: disabled, on coordinate set 1. */
            context->stage1_texture = 0ul;
            context->stage1_color_op = V9X_D3DTOP_DISABLE;
            context->stage1_color_arg1 = V9X_D3DTA_TEXTURE;
            context->stage1_color_arg2 = V9X_D3DTA_CURRENT;
            context->stage1_alpha_op = V9X_D3DTOP_DISABLE;
            context->stage1_alpha_arg1 = V9X_D3DTA_TEXTURE;
            context->stage1_alpha_arg2 = V9X_D3DTA_CURRENT;
            context->stage1_min = V9X_D3DTFG_POINT;
            context->stage1_mip = V9X_D3DTFP_NONE;
            context->stage1_mag = V9X_D3DFILTER_NEAREST;
            context->stage1_address_u = V9X_D3DTADDRESS_WRAP;
            context->stage1_address_v = V9X_D3DTADDRESS_WRAP;
            context->stage1_texcoord = 1ul;
            context->stage_two = V9X_D3D_STAGES_ONE;
            /* D3DTTFF_DISABLE on both: coordinates as sent. */
            context->stage_ttff = 0ul;
            context->stage1_ttff = 0ul;
            /* Stage 2 disabled, as Direct3D starts every stage past 0. */
            context->stage2_color_op = V9X_D3DTOP_DISABLE;
            context->stage2_color_arg1 = V9X_D3DTA_TEXTURE;
            context->stage2_color_arg2 = V9X_D3DTA_CURRENT;
            context->stage2_alpha_op = V9X_D3DTOP_DISABLE;
            context->stage2_alpha_arg1 = V9X_D3DTA_TEXTURE;
            context->stage2_alpha_arg2 = V9X_D3DTA_CURRENT;
            context->stage3_color_op = V9X_D3DTOP_DISABLE;
            context->stage3_color_arg1 = V9X_D3DTA_TEXTURE;
            context->stage3_color_arg2 = V9X_D3DTA_CURRENT;
            context->stage3_alpha_op = V9X_D3DTOP_DISABLE;
            context->stage3_alpha_arg1 = V9X_D3DTA_TEXTURE;
            context->stage3_alpha_arg2 = V9X_D3DTA_CURRENT;
            {
                v9x_u32 s;

                for (s = 0ul; s < 4ul; ++s) {
                    context->stage_arg0[s][0] = V9X_D3DTA_CURRENT;
                    context->stage_arg0[s][1] = V9X_D3DTA_CURRENT;
                }
            }
            context->active = 1ul;
            {
                const V9X_D3D_PROGRAM *program = v9x_d3d_program_here();

                v9x_d3d_logo_enabled[index] = program != 0 && program->logo;
            }
            if (v9x_d3d_logo_enabled[index]) {
                v9x_d3d_logo_any = 1;
            }
            data->dwhContext = (DWORD)context;
            data->ddrval = V9X_DD_OK;
            ++v9x_hal->d3d_diagnostics.context_creates;
            v9x_trace_exit(V9X_TRACE_D3D_CTXCREATE, data->ddrval);
            return V9X_DDHAL_DRIVER_HANDLED;
        }
    }
    data->ddrval = 0x8007000eul;
    ++v9x_hal->d3d_diagnostics.context_rejects;
    v9x_trace_exit(V9X_TRACE_D3D_CTXCREATE, data->ddrval);
    return V9X_DDHAL_DRIVER_HANDLED;
}

/* DDI 8's pixel shader programs (step 5b; the draws that use them follow
 * v9x_d3d_ddi8_shader_draw). A context's are forgotten as it goes. */
static V9X_D3D_PS_SHADER v9x_d3d_ps_table[V9X_D3D_PS_TABLE_SLOTS];
static v9x_u32 v9x_d3d_ps_serial;

/* DDI 9's pixel shader 2.0 and 3.0 programs (step 4b of docs\plans\
 * directx9c-shader-model-3.md), apart from the 1.x table so each keeps
 * its own parse. The slots hold headers; their instructions share one
 * pool (d3d_ps9.h, which sizes both). A create past slots or pool is
 * logged and its draws counted as dropped. Serials come from the same
 * counter as the 1.x table's, so an engine's kernel cache keyed by serial
 * never confuses the two. */
static V9X_D3D_PS9_SHADER v9x_d3d_ps9_table[V9X_D3D_PS9_TABLE_SLOTS];
static V9X_SM_INST v9x_d3d_ps9_pool[V9X_D3D_PS9_POOL];

/*
 * Everything submitted finished, and the engine left as a 2D caller would
 * find it, before a context goes. The Rage 128's CCE otherwise stays
 * free-running after the program's last batch until the next drain, and
 * the runtime's next step at exit is often a mode set from the 16-bit
 * side, which never drains it: a mode set against a free-running
 * microengine hung A8U4I5 (boot 532), and a second 3D program after the
 * first hung it again (boot 602,
 * docs\issues\2026-10-25-rage128-32mib-map-corrupts.md). A wait that runs
 * out is the drain's own timeout handling; the context goes regardless.
 */
static void v9x_d3d_context_drain(void)
{
    int drained = v9x_render_drain(1);

    while (drained == V9X_RENDER_DRAIN_BUSY) {
        drained = v9x_render_drain(1);
    }
    /* The X1200's CP off, for the same mode set (rs690_cp.c). */
    v9x_rs690_cp_rest();
}

/* The resident buffers' summary at a context's end (defined with the
 * vertex shader draws). */
static void v9x_d3d_vs9_resident_log(void);

DWORD __stdcall V9xD3dContextDestroy(V9X_D3DHAL_CONTEXTDESTROYDATA *data)
{
    V9X_D3D_CONTEXT *context;

    v9x_d3d_dp2_flush_pending();
    v9x_d3d_context_drain();
    v9x_d3d_dp2_forget_probes();
    V9X_DP2_RING_EVENT(V9X_DP2R_CONTEXT_DESTROY,
                       data != 0 ? data->dwhContext : 0ul, 0ul);
    /* Found, not refreshed: the target's surface can be freed memory by now,
     * and a context that goes needs no address. DxDiag faulted here on an
     * HD 4000 (report V9X-0C9YXV's V9XTRACE.INI, 1.14.0). */
    context = data != 0 ? v9x_d3d_context_find(data->dwhContext) : 0;
    v9x_trace_enter(V9X_TRACE_D3D_CTXDESTROY,
                    data != 0 ? data->dwhContext : 0ul);
    if (context == 0) {
        if (data != 0) {
            data->ddrval = 0x80070057ul;
        }
        if (v9x_hal != 0) {
            ++v9x_hal->d3d_diagnostics.context_rejects;
        }
        v9x_trace_exit(V9X_TRACE_D3D_CTXDESTROY, 0x80070057ul);
        return V9X_DDHAL_DRIVER_HANDLED;
    }
    /*
     * The context's textures go with it, and that is right even though the
     * runtime destroys a context to switch render target: it retires its own
     * texture handles at the same moment and re-creates them on the next
     * GetHandle, so a record that outlived the context would be a record no
     * caller can name
     * (docs\issues\2026-09-10-a-target-switch-loses-every-texture.md).
     */
    v9x_d3d_textures_destroy_context(data->dwhContext);
    /* The T&L block's summary, then the block, but only in the process
     * that made it: from another (DDHELP cleaning up after a dead
     * process) the address names nothing, and the block went with the
     * process. */
    if (context->tnl != 0 && context->pid == GetCurrentProcessId()) {
        V9X_D3D_TNL_BLOCK *block = (V9X_D3D_TNL_BLOCK *)context->tnl;

        v9x_d3d_ddi7_log("tnl-summary", block->batches, block->triangles,
                         block->declined,
                         block->undrawn | (block->state.ignored << 16));
        v9x_d3d_ddi7_log("tnl-cpu", v9x_d3d_cpu_draws, v9x_d3d_cpu_in,
                         v9x_d3d_cpu_out, block->state.ignored_reasons);
        (void)VirtualFree(block, 0ul, MEM_RELEASE);
    }
    /* The state blocks' summary and store, on the same rule. */
    if (context->sblock != 0 && context->pid == GetCurrentProcessId()) {
        V9X_D3D_SB_STORE *store = (V9X_D3D_SB_STORE *)context->sblock;

        v9x_d3d_ddi7_log("sb-summary", store->begun, store->executed,
                         store->captured,
                         store->missing | (store->dropped << 16));
        (void)VirtualFree(store, 0ul, MEM_RELEASE);
    }
    context->sblock = 0;
    /* The vertex processing state's summary and memory, on the same rule:
     * what it could not take, declarations that found no slot, those
     * still held, and those deleted. Past the DDI log's shared allowance,
     * which a long run spends before its contexts end: one line each. */
    if (context->vp != 0 && context->pid == GetCurrentProcessId()) {
        V9X_VP_STATE *vp = (V9X_VP_STATE *)context->vp;

        v9x_d3d_ddi7_log_always("vp-summary", vp->refused, vp->full,
                                v9x_vp_decls_parsed(vp), vp->deleted);
        /* Vertex shaders: not kept, kept at the end, and the pool's end
         * and live dwords. */
        v9x_d3d_ddi7_log_always("vp-funcs", vp->func_full, vp->func_kept,
                                vp->func_used, vp->func_live);
        v9x_d3d_vs9_resident_log();
        (void)VirtualFree(vp, 0ul, MEM_RELEASE);
    }
    context->vp = 0;
    if (context->ddi9 != 0ul) {
        v9x_d3d_ddi9_summary(context);
        v9x_d3d_ps_log("ps9-summary", (DWORD)context,
                       v9x_d3d_ps9_state(context)->dropped,
                       v9x_d3d_ps9_state(context)->triangles, 0ul);
        v9x_d3d_ps9_forget(v9x_d3d_ps9_table, V9X_D3D_PS9_TABLE_SLOTS,
                           context);
    }
    if (context->ddi8 != 0ul) {
        v9x_d3d_ps_log("ps-summary", (DWORD)context, context->ddi8_ps_dropped,
                       context->ddi8_ps_triangles, 0ul);
        v9x_d3d_ps_forget(v9x_d3d_ps_table, V9X_D3D_PS_TABLE_SLOTS, context);
        if (v9x_d3d_vs_state(context)->gpu != 0ul ||
            v9x_d3d_vs_state(context)->triangles != 0ul ||
            v9x_d3d_vs_state(context)->dropped != 0ul) {
            v9x_d3d_log_line("C:\\V9XDIAG\\V9XPS.LOG", "vs-summary",
                             (DWORD)context,
                           v9x_d3d_vs_state(context)->gpu,
                           v9x_d3d_vs_state(context)->triangles,
                           v9x_d3d_vs_state(context)->dropped);
        }
        v9x_d3d_vs_why_log();
        v9x_d3d_vs_state(context)->gpu = 0ul;
        v9x_d3d_vs_state(context)->triangles = 0ul;
        v9x_d3d_vs_state(context)->dropped = 0ul;
        v9x_d3d_vs_forget(context);
        if (v9x_d3d_vs_state(context)->store9 != 0 &&
            context->pid == GetCurrentProcessId()) {
            v9x_d3d_vs9_free_store(v9x_d3d_vs_state(context)->store9);
        }
        v9x_d3d_vs_state(context)->store9 = 0;
    }
    context->tnl = 0;
    if (context->pid == GetCurrentProcessId()) {
        v9x_soft_rows_context_close();
    }
    context->active = 0ul;
    context->pid = 0ul;
    context->ddi7 = 0ul;
    context->ddi8 = 0ul;
    context->runtime8 = 0ul;
    context->ddi9 = 0ul;
    context->dd_local = 0;
    context->target = 0;
    context->zbuffer = 0;
    context->target_offset = 0ul;
    context->target_format = V9X_D3D_TARGET_FORMAT_RGB565;
    context->pitch = 0ul;
    context->width = 0ul;
    context->height = 0ul;
    /* A new target starts with the whole of it as its viewport. */
    context->viewport_set = 0ul;
    context->zrange_set = 0ul;
    context->specular_enable = 0ul;
    context->fog_enable = 0ul;
    context->fog_color = 0ul;
    v9x_d3d_fog_table_init(&context->fog_table);
    context->alpha_blend_enable = 0ul;
    context->src_blend = 0ul;
    context->dest_blend = 0ul;
    context->texture_handle = 0ul;
    context->texture_min = 0ul;
    context->texture_mag = 0ul;
    context->texture_blend = 0ul;
    context->texture_alpha_diffuse = 0ul;
    context->texture_wrap = 0ul;
    context->texture_address = V9X_D3DTADDRESS_WRAP;
    context->texture_border = 0ul;
    context->wrap_u = 0ul;
    context->wrap_v = 0ul;
    context->depth_offset = 0ul;
    context->depth_pitch = 0ul;
    context->depth_bytes = 0ul;
    context->stencil_bits = 0ul;
    context->z_enable = 0ul;
    context->z_write = 0ul;
    context->z_func = 0ul;
    context->alpha_test_enable = 0ul;
    context->alpha_func = 0ul;
    context->alpha_ref = 0ul;
    v9x_d3d_context_stencil_defaults(context);
    data->ddrval = V9X_DD_OK;
    ++v9x_hal->d3d_diagnostics.context_destroys;
    /* The capture (d3d_dp2_ring.h) is written when its process has no
     * context left: the same pid, since the table is shared. */
    {
        DWORD index;
        DWORD pid = GetCurrentProcessId();
        int live = 0;

        for (index = 0ul; index < V9X_D3D_CONTEXT_COUNT; ++index) {
            if (v9x_d3d_contexts[index].active != 0ul &&
                v9x_d3d_contexts[index].pid == pid) {
                live = 1;
            }
        }
        if (!live) {
            v9x_dp2_ring_flush();
        }
    }
    v9x_trace_exit(V9X_TRACE_D3D_CTXDESTROY, data->ddrval);
    return V9X_DDHAL_DRIVER_HANDLED;
}

DWORD __stdcall V9xD3dContextDestroyAll(
    V9X_D3DHAL_CONTEXTDESTROYALLDATA *data)
{
    DWORD index;

    v9x_d3d_dp2_flush_pending();
    v9x_d3d_context_drain();
    v9x_d3d_dp2_forget_probes();
    V9X_DP2_RING_EVENT(V9X_DP2R_CONTEXT_DESTROY, 0ul, 1ul);
    v9x_dp2_ring_flush();
    v9x_trace_enter(V9X_TRACE_D3D_CTXDESTROYALL,
                    data != 0 ? data->dwPID : 0ul);
    if (data == 0) {
        return V9X_DDHAL_DRIVER_HANDLED;
    }
    v9x_soft_rows_process_gone(data->dwPID);
    for (index = 0ul; index < V9X_D3D_CONTEXT_COUNT; ++index) {
        if (v9x_d3d_contexts[index].active != 0ul &&
            v9x_d3d_contexts[index].pid == data->dwPID) {
            v9x_d3d_textures_destroy_context(
                (DWORD)&v9x_d3d_contexts[index]);
            v9x_d3d_ps_forget(v9x_d3d_ps_table, V9X_D3D_PS_TABLE_SLOTS,
                              &v9x_d3d_contexts[index]);
            v9x_d3d_contexts[index].active = 0ul;
            v9x_d3d_contexts[index].pid = 0ul;
            /* Its T&L block was in the dead process's memory, gone with
             * it; not freed from here, which may be another process. */
            v9x_d3d_contexts[index].tnl = 0;
            v9x_d3d_contexts[index].target = 0;
            v9x_d3d_contexts[index].zbuffer = 0;
            v9x_d3d_contexts[index].target_offset = 0ul;
            v9x_d3d_contexts[index].pitch = 0ul;
            v9x_d3d_contexts[index].width = 0ul;
            v9x_d3d_contexts[index].height = 0ul;
            v9x_d3d_contexts[index].specular_enable = 0ul;
            v9x_d3d_contexts[index].fog_enable = 0ul;
            v9x_d3d_contexts[index].fog_color = 0ul;
            v9x_d3d_fog_table_init(&v9x_d3d_contexts[index].fog_table);
            v9x_d3d_contexts[index].alpha_blend_enable = 0ul;
            v9x_d3d_contexts[index].src_blend = 0ul;
            v9x_d3d_contexts[index].dest_blend = 0ul;
            v9x_d3d_contexts[index].texture_handle = 0ul;
            v9x_d3d_contexts[index].ddi7 = 0ul;
            v9x_d3d_contexts[index].ddi8 = 0ul;
            v9x_d3d_contexts[index].runtime8 = 0ul;
            v9x_d3d_contexts[index].ddi9 = 0ul;
            v9x_d3d_contexts[index].dd_local = 0;
            v9x_d3d_contexts[index].texture_min = 0ul;
            v9x_d3d_contexts[index].texture_mag = 0ul;
            v9x_d3d_contexts[index].texture_blend = 0ul;
            v9x_d3d_contexts[index].texture_alpha_diffuse = 0ul;
            v9x_d3d_contexts[index].texture_wrap = 0ul;
            v9x_d3d_contexts[index].texture_address = V9X_D3DTADDRESS_WRAP;
            v9x_d3d_contexts[index].texture_border = 0ul;
            v9x_d3d_contexts[index].wrap_u = 0ul;
            v9x_d3d_contexts[index].wrap_v = 0ul;
            v9x_d3d_contexts[index].depth_offset = 0ul;
            v9x_d3d_contexts[index].depth_pitch = 0ul;
            v9x_d3d_contexts[index].z_enable = 0ul;
            v9x_d3d_contexts[index].z_write = 0ul;
            v9x_d3d_contexts[index].z_func = 0ul;
            v9x_d3d_contexts[index].alpha_test_enable = 0ul;
            v9x_d3d_contexts[index].alpha_func = 0ul;
            v9x_d3d_contexts[index].alpha_ref = 0ul;
            v9x_d3d_context_stencil_defaults(&v9x_d3d_contexts[index]);
        }
    }
    data->ddrval = V9X_DD_OK;
    ++v9x_hal->d3d_diagnostics.context_destroy_alls;
    v9x_trace_exit(V9X_TRACE_D3D_CTXDESTROYALL, data->ddrval);
    return V9X_DDHAL_DRIVER_HANDLED;
}

DWORD __stdcall V9xD3dTextureCreate(V9X_D3DHAL_TEXTURECREATEDATA *data)
{
    DWORD index;
    DWORD tried;
    V9X_DD_SURFACE_LCL *lcl;

    V9X_DP2_RING_EVENT(V9X_DP2R_TEXTURE_CREATE, data != 0 ? (DWORD)data->lpDDS : 0ul, 0ul);
    v9x_trace_enter(V9X_TRACE_D3D_TEXTURECREATE,
                    data != 0 ? data->dwhContext : 0ul);
    if (data == 0 || data->lpDDS == 0 ||
        v9x_d3d_context_from_handle(data->dwhContext) == 0) {
        if (data != 0) {
            data->ddrval = 0x80070057ul;
        }
        v9x_trace_exit(V9X_TRACE_D3D_TEXTURECREATE, 0x80070057ul);
        return V9X_DDHAL_DRIVER_HANDLED;
    }
    /* The only read of the wrapper in the texture's lifetime: the runtime is
     * handing it over, so it is certainly alive now. Every later consumer -
     * the sampler lookup, the teardown scan, the swap's colour-key touch -
     * uses this value. A wrapper that resolves to nothing still gets a
     * handle, as it did before: the engine treats a null surface as not
     * sampleable, and the refusal is counted at the site either way. */
    lcl = v9x_d3d_surface_lcl(data->lpDDS, V9X_D3D_LCL_SITE_TEXTURE_CREATE);
    /* Where the runtime put this texture, recorded at the one moment the
     * question has a clean answer. See the diagnostics comment. */
    if (lcl != 0 && v9x_hal != 0) {
        v9x_hal->d3d_diagnostics.texture_create_last_caps = lcl->ddsCaps;
        if ((lcl->ddsCaps & V9X_DDSCAPS_SYSTEMMEMORY) != 0ul) {
            ++v9x_hal->d3d_diagnostics.texture_create_sysmem;
        }
    }
    /* From after the last slot taken: the table is large, and the slots
     * before it are usually still live. */
    for (tried = 0ul; tried < V9X_D3D_TEXTURE_COUNT; ++tried) {
        index = (v9x_d3d_texture_next + tried) % V9X_D3D_TEXTURE_COUNT;
        if (v9x_d3d_textures[index].active == 0ul) {
            v9x_d3d_textures[index].active = 1ul;
            v9x_d3d_textures[index].context = data->dwhContext;
            v9x_d3d_textures[index].surface = data->lpDDS;
            v9x_d3d_textures[index].lcl = lcl;
            v9x_d3d_texture_next = (index + 1ul) % V9X_D3D_TEXTURE_COUNT;
            data->dwHandle = (DWORD)&v9x_d3d_textures[index];
            data->ddrval = V9X_DD_OK;
            ++v9x_hal->d3d_diagnostics.texture_creates;
            v9x_trace_exit(V9X_TRACE_D3D_TEXTURECREATE, data->ddrval);
            return V9X_DDHAL_DRIVER_HANDLED;
        }
    }
    /* Full. The runtime then binds handle 0 for this texture and the
     * application's draws go untextured, so it is counted. */
    if (v9x_hal != 0) {
        ++v9x_hal->d3d_diagnostics.texture_table_full;
    }
    data->ddrval = 0x8007000eul;
    v9x_trace_exit(V9X_TRACE_D3D_TEXTURECREATE, data->ddrval);
    return V9X_DDHAL_DRIVER_HANDLED;
}

DWORD __stdcall V9xD3dTextureDestroy(V9X_D3DHAL_TEXTUREDESTROYDATA *data)
{
    V9X_D3D_TEXTURE *texture;

    v9x_d3d_dp2_flush_pending();
    V9X_DP2_RING_EVENT(V9X_DP2R_TEXTURE_DESTROY, data != 0 ? data->dwHandle : 0ul, 0ul);
    v9x_trace_enter(V9X_TRACE_D3D_TEXTUREDESTROY,
                    data != 0 ? data->dwHandle : 0ul);
    texture = data != 0
        ? v9x_d3d_texture_from_handle(data->dwHandle, data->dwhContext) : 0;
    if (texture == 0) {
        if (data != 0) {
            data->ddrval = 0x80070057ul;
        }
        v9x_trace_exit(V9X_TRACE_D3D_TEXTUREDESTROY, 0x80070057ul);
        return V9X_DDHAL_DRIVER_HANDLED;
    }
    texture->active = 0ul;
    texture->context = 0ul;
    texture->surface = 0;
    texture->lcl = 0;
    data->ddrval = V9X_DD_OK;
    ++v9x_hal->d3d_diagnostics.texture_destroys;
    v9x_trace_exit(V9X_TRACE_D3D_TEXTUREDESTROY, data->ddrval);
    return V9X_DDHAL_DRIVER_HANDLED;
}

DWORD __stdcall V9xD3dTextureSwap(V9X_D3DHAL_TEXTURESWAPDATA *data)
{
    V9X_D3D_TEXTURE *first;
    V9X_D3D_TEXTURE *second;
    void *surface;

    v9x_d3d_dp2_flush_pending();
    V9X_DP2_RING_EVENT(V9X_DP2R_TEXTURE_SWAP, data != 0 ? data->dwHandle1 : 0ul, data != 0 ? data->dwHandle2 : 0ul);
    v9x_trace_enter(V9X_TRACE_D3D_TEXTURESWAP,
                    data != 0 ? data->dwHandle1 : 0ul);
    first = data != 0
        ? v9x_d3d_texture_from_handle(data->dwHandle1, data->dwhContext) : 0;
    second = data != 0
        ? v9x_d3d_texture_from_handle(data->dwHandle2, data->dwhContext) : 0;
    if (first == 0 || second == 0) {
        if (data != 0) {
            data->ddrval = 0x80070057ul;
        }
        v9x_trace_exit(V9X_TRACE_D3D_TEXTURESWAP, 0x80070057ul);
        return V9X_DDHAL_DRIVER_HANDLED;
    }
    surface = first->surface;
    first->surface = second->surface;
    second->surface = surface;
    /* The resolved local half moves with its wrapper. Leaving it behind
     * would pair each slot with the other one's surface, which is a texture
     * sampled from the wrong memory and no error anywhere. */
    {
        V9X_DD_SURFACE_LCL *lcl = first->lcl;

        first->lcl = second->lcl;
        second->lcl = lcl;
    }
    /* A swap is how a texture manager gets new texels into an old slot:
     * whichever keyed surface is involved must be rewritten before use.
     * Both values were resolved at creation, so neither wrapper is read. */
    v9x_d3d_color_key_touch(first->lcl);
    v9x_d3d_color_key_touch(second->lcl);
    v9x_d3d_alpha_mask_touch(first->lcl);
    v9x_d3d_alpha_mask_touch(second->lcl);
    data->ddrval = V9X_DD_OK;
    ++v9x_hal->d3d_diagnostics.texture_swaps;
    v9x_trace_exit(V9X_TRACE_D3D_TEXTURESWAP, data->ddrval);
    return V9X_DDHAL_DRIVER_HANDLED;
}

DWORD __stdcall V9xD3dTextureGetSurf(V9X_D3DHAL_TEXTUREGETSURFDATA *data)
{
    V9X_D3D_TEXTURE *texture;

    V9X_DP2_RING_EVENT(V9X_DP2R_TEXTURE_GETSURF, data != 0 ? data->dwHandle : 0ul, 0ul);
    v9x_trace_enter(V9X_TRACE_D3D_TEXTUREGETSURF,
                    data != 0 ? data->dwHandle : 0ul);
    texture = data != 0
        ? v9x_d3d_texture_from_handle(data->dwHandle, data->dwhContext) : 0;
    if (texture == 0) {
        if (data != 0) {
            data->ddrval = 0x80070057ul;
        }
        v9x_trace_exit(V9X_TRACE_D3D_TEXTUREGETSURF, 0x80070057ul);
        return V9X_DDHAL_DRIVER_HANDLED;
    }
    data->lpDDS = (DWORD)texture->surface;
    data->ddrval = V9X_DD_OK;
    ++v9x_hal->d3d_diagnostics.texture_get_surfs;
    v9x_trace_exit(V9X_TRACE_D3D_TEXTUREGETSURF, data->ddrval);
    return V9X_DDHAL_DRIVER_HANDLED;
}

/*
 * One render state, applied.
 *
 * Lifted out of V9xD3dRenderState on 2026-09-20 because it has a second
 * caller. DrawPrimitives carries its state changes INSIDE the command buffer
 * as (state, value) pairs, and this driver stepped over them with a pointer
 * addition - so an application that sets state only that way set none at
 * all. 3DMark99 is such an application: it ran the whole benchmark on the
 * ViRGE guest with 24,033 primitive calls, zero RenderState calls and every
 * context still holding the NEAREST filter its creation sets, while the caps
 * told it bilinear and trilinear were available.
 *
 * One switch serves both paths so the two cannot drift, which is the whole
 * reason this is a function rather than a copy.
 */
/*
 * The depth and fog census in V9XPS.LOG: each value of ZENABLE,
 * ZWRITEENABLE, ZFUNC, FOGENABLE, FOGTABLEMODE and ZBIAS (47, since
 * 2026-12-20) a program sets, the
 * first time it sets it, so a W-buffer request (ZENABLE 2), an unusual
 * depth function or table fog shows in the log without a capture. For
 * the Dark engine's depth faults: Thief II's floor through the floor on
 * the Rage XL (docs\issues\2026-10-14-thief2-floor-visible-through-floor-
 * rage-xl.md) and System Shock 2's top of screen on the X1300
 * (2026-11-21), where nothing recorded what depth state either asked for.
 * A value of 32 or more is logged every time it is set.
 */
#define V9X_D3D_ZCENSUS_STATES 6u

static v9x_u32 v9x_d3d_zcensus_seen[V9X_D3D_ZCENSUS_STATES];

static void v9x_d3d_zcensus_state(DWORD type, DWORD argument)
{
    static const DWORD states[V9X_D3D_ZCENSUS_STATES] = {
        V9X_D3DRENDERSTATE_ZENABLE, V9X_D3DRENDERSTATE_ZWRITEENABLE,
        V9X_D3DRENDERSTATE_ZFUNC, V9X_D3DRENDERSTATE_FOGENABLE,
        V9X_D3DRENDERSTATE_FOGTABLEMODE, V9X_D3DRS_ZBIAS
    };
    unsigned int index;

    for (index = 0u; index < V9X_D3D_ZCENSUS_STATES; ++index) {
        if (states[index] != type) {
            continue;
        }
        if (argument < 32ul) {
            if ((v9x_d3d_zcensus_seen[index] & (1ul << argument)) != 0ul) {
                return;
            }
            v9x_d3d_zcensus_seen[index] |= 1ul << argument;
        }
        v9x_d3d_ps_log("zstate", type, argument, 0ul, 0ul);
        return;
    }
}

#define V9X_D3D_FLOAT_ONE     0x3f800000ul

#if V9X_D3D_ZRANGE_CENSUS
/*
 * The depths and reciprocal Ws a program's DX5 triangle lists carry:
 * extremes as float bits (positive floats order as their bits; a
 * negative or NaN depth is counted apart) and how many vertices lie
 * outside Direct3D's 0..1 depth range, logged every
 * V9X_D3D_ZCENSUS_EVERY lists.
 */
#define V9X_D3D_ZCENSUS_EVERY 4096ul

static v9x_u32 v9x_d3d_zcensus_lists;
static v9x_u32 v9x_d3d_zcensus_vertices;
static v9x_u32 v9x_d3d_zcensus_sz_max;
static v9x_u32 v9x_d3d_zcensus_sz_min = 0x7f800000ul;
static v9x_u32 v9x_d3d_zcensus_rhw_min = 0x7f800000ul;
static v9x_u32 v9x_d3d_zcensus_outside;

static void v9x_d3d_zcensus_vertices_of(const V9X_D3DTLVERTEX *vertices,
                                        DWORD count)
{
    const v9x_u32 *words = (const v9x_u32 *)vertices;
    DWORD index;

    for (index = 0ul; index < count; ++index) {
        v9x_u32 sz = words[index * 8ul + 2ul];
        v9x_u32 rhw = words[index * 8ul + 3ul];

        if ((sz & 0x80000000ul) != 0ul || sz > V9X_D3D_FLOAT_ONE) {
            ++v9x_d3d_zcensus_outside;
        }
        if ((sz & 0x80000000ul) == 0ul) {
            if (sz > v9x_d3d_zcensus_sz_max) {
                v9x_d3d_zcensus_sz_max = sz;
            }
            if (sz < v9x_d3d_zcensus_sz_min) {
                v9x_d3d_zcensus_sz_min = sz;
            }
        }
        if ((rhw & 0x80000000ul) == 0ul && rhw < v9x_d3d_zcensus_rhw_min) {
            v9x_d3d_zcensus_rhw_min = rhw;
        }
    }
    v9x_d3d_zcensus_vertices += count;
    if (++v9x_d3d_zcensus_lists % V9X_D3D_ZCENSUS_EVERY == 0ul) {
        v9x_d3d_ps_log("zrange", v9x_d3d_zcensus_sz_min,
                       v9x_d3d_zcensus_sz_max, v9x_d3d_zcensus_rhw_min,
                       v9x_d3d_zcensus_outside);
        v9x_d3d_ps_log("zrange-count", v9x_d3d_zcensus_lists,
                       v9x_d3d_zcensus_vertices, 0ul, 0ul);
    }
}
#endif

static void v9x_d3d_apply_state(V9X_D3D_CONTEXT *context, DWORD type,
                                DWORD argument)
{
    v9x_d3d_zcensus_state(type, argument);
    switch (type) {
    case V9X_D3DRENDERSTATE_SHADEMODE:
        context->shade_mode = argument;
        break;
    case V9X_D3DRENDERSTATE_CULLMODE:
        context->cull_mode = argument;
        break;
    case V9X_D3DRENDERSTATE_TEXTUREHANDLE:
        context->texture_handle = argument;
        if (v9x_hal != 0) {
            ++v9x_hal->d3d_diagnostics.texture_handle_sets;
            v9x_hal->d3d_diagnostics.texture_handle_last = argument;
        }
        break;
    case V9X_D3DRENDERSTATE_TEXTUREPERSPECTIVE:
        /* Perspective setup is added after the affine texture gate. */
        break;
    case V9X_D3DRENDERSTATE_WRAPU:
    case V9X_D3DRENDERSTATE_WRAPV:
        context->texture_wrap = argument != 0ul;
        if (type == V9X_D3DRENDERSTATE_WRAPU) {
            context->wrap_u = argument != 0ul;
        } else {
            context->wrap_v = argument != 0ul;
        }
        break;
    case V9X_D3DRENDERSTATE_TEXTUREMAG:
        context->texture_mag = argument;
        /* One bit per value, so the capture says which filters the
         * application asked for rather than how often. The values
         * run 1..7; anything outside that lands in bit 0. */
        if (v9x_hal != 0) {
            v9x_hal->d3d_diagnostics.filter_mag_seen |=
                argument < 32ul ? (1ul << argument) : 1ul;
        }
        break;
    case V9X_D3DRENDERSTATE_TEXTUREMIN:
        context->texture_min = argument;
        if (v9x_hal != 0) {
            v9x_hal->d3d_diagnostics.filter_min_seen |=
                argument < 32ul ? (1ul << argument) : 1ul;
        }
        break;
    case V9X_D3DRENDERSTATE_TEXTUREMAPBLEND:
        context->texture_blend = argument;
        /* A DX5 blend means its own alpha rule; v9x_d3d_dp2_express_stage
         * sets the flag again after it applies the blend it made. */
        context->texture_alpha_diffuse = 0ul;
        break;
    case V9X_D3DRENDERSTATE_TEXTUREADDRESS:
    case V9X_D3DRENDERSTATE_TEXTUREADDRESSU:
    case V9X_D3DRENDERSTATE_TEXTUREADDRESSV:
        /* The combined value as before, for every engine; each axis
         * apart as well (slice 5f3), for one that reads them. */
        context->texture_address = argument;
        if (type != V9X_D3DRENDERSTATE_TEXTUREADDRESSV) {
            context->texture_address_u = argument;
        }
        if (type != V9X_D3DRENDERSTATE_TEXTUREADDRESSU) {
            context->texture_address_v = argument;
        }
        if (v9x_hal != 0) {
            v9x_hal->d3d_diagnostics.address_seen[
                type == V9X_D3DRENDERSTATE_TEXTUREADDRESS ? 0 :
                type == V9X_D3DRENDERSTATE_TEXTUREADDRESSU ? 1 : 2] |=
                argument < 31ul ? (1ul << argument) : 0x80000000ul;
        }
        break;
    case V9X_D3DRENDERSTATE_BORDERCOLOR:
        context->texture_border = argument;
        break;
    case V9X_D3DRENDERSTATE_SRCBLEND:
        context->src_blend = argument;
        break;
    case V9X_D3DRENDERSTATE_DESTBLEND:
        context->dest_blend = argument;
        break;
    case V9X_D3DRENDERSTATE_ALPHABLENDENABLE:
        context->alpha_blend_enable = argument != 0ul;
        break;
    case V9X_D3DRENDERSTATE_COLORKEYENABLE:
        context->color_key_enable = argument != 0ul;
        break;
    case V9X_D3DRENDERSTATE_V9X_ALPHAFORCE:
        /*
         * An instrument riding on a real render state; see the
         * header. Only the magic argument is taken, so a stipple
         * pattern - which is what this state is - leaves the engine's
         * choice alone however it is written.
         */
        if ((argument & V9X_D3D_ALPHAFORCE_MASK) ==
            V9X_D3D_ALPHAFORCE_MAGIC) {
            context->alpha_force =
        argument & ~V9X_D3D_ALPHAFORCE_MASK;
        } else {
            context->alpha_force = V9X_D3D_ALPHAFORCE_ENGINE;
        }
        break;
    case V9X_D3DRENDERSTATE_FOGENABLE:
        context->fog_enable = argument != 0ul;
        break;
    case V9X_D3DRENDERSTATE_SPECULARENABLE:
        context->specular_enable = argument != 0ul;
        break;
    case V9X_D3DRENDERSTATE_TEXTUREFACTOR:
        context->texture_factor = argument;
        break;
    case V9X_D3DRENDERSTATE_FOGCOLOR:
        context->fog_color = argument;
        break;
    /* Table fog, emulated per vertex at dispatch (d3d_fog.h). START, END
     * and DENSITY are floats' bits, kept as they came. */
    case V9X_D3DRENDERSTATE_FOGTABLEMODE:
        context->fog_table.mode = argument;
        break;
    case V9X_D3DRENDERSTATE_FOGTABLESTART:
        context->fog_table.start = argument;
        break;
    case V9X_D3DRENDERSTATE_FOGTABLEEND:
        context->fog_table.end = argument;
        break;
    case V9X_D3DRENDERSTATE_FOGTABLEDENSITY:
        context->fog_table.density = argument;
        break;
    case V9X_D3DRENDERSTATE_ZENABLE:
        /* DirectX 5 allows D3DZB_USEW (2) here: published on Haswell
         * since 2026-12-20 (D3DPRASTERCAPS_WBUFFER), the depth then made
         * from rhw (v9x_d3d_w_depth). */
        context->z_enable = argument != 0ul;
        context->w_buffer = argument == V9X_D3DZB_USEW ? 1ul : 0ul;
        break;
    case V9X_D3DRENDERSTATE_ZWRITEENABLE:
        context->z_write = argument != 0ul;
        break;
    case V9X_D3DRENDERSTATE_ZFUNC:
        /* Not validated here. The engine's mapping table has a
         * default arm, which is where an unknown function is decided
         * - and the safe default is not the one a zeroed field would
         * give. */
        context->z_func = argument;
        break;
    case V9X_D3DRENDERSTATE_ALPHATESTENABLE:
        context->alpha_test_enable = argument != 0ul;
        if (argument != 0ul && v9x_hal != 0) {
            ++v9x_hal->d3d_diagnostics.alpha_test_sets;
        }
        break;
    case V9X_D3DRENDERSTATE_ALPHAFUNC:
        context->alpha_func = argument;
        if (v9x_hal != 0) {
            v9x_hal->d3d_diagnostics.alpha_test_func_seen |=
                argument < 32ul ? (1ul << argument) : 1ul;
        }
        break;
    case V9X_D3DRENDERSTATE_ALPHAREF:
        context->alpha_ref = argument;
        if (v9x_hal != 0) {
            v9x_hal->d3d_diagnostics.alpha_test_ref_last = argument;
        }
        break;
    /* Stencil, raw: the engine's translation refuses what does not map,
     * as for ZFUNC. */
    case V9X_D3DRENDERSTATE_STENCILENABLE:
        context->stencil_enable = argument != 0ul;
        break;
    case V9X_D3DRENDERSTATE_STENCILFAIL:
        context->stencil_fail = argument;
        break;
    case V9X_D3DRENDERSTATE_STENCILZFAIL:
        context->stencil_zfail = argument;
        break;
    case V9X_D3DRENDERSTATE_STENCILPASS:
        context->stencil_pass = argument;
        break;
    case V9X_D3DRENDERSTATE_STENCILFUNC:
        context->stencil_func = argument;
        break;
    case V9X_D3DRENDERSTATE_STENCILREF:
        context->stencil_ref = argument;
        break;
    case V9X_D3DRENDERSTATE_STENCILMASK:
        context->stencil_mask = argument;
        break;
    case V9X_D3DRENDERSTATE_STENCILWRITEMASK:
        context->stencil_write_mask = argument;
        break;
    case V9X_D3DRS_BLENDOP:
        context->blend_op = argument;
        break;
    case V9X_D3DRS_BLENDFACTOR:
        context->blend_factor = argument;
        break;
    case V9X_D3DRS_COLORWRITEENABLE:
        context->color_write = argument;
        break;
    case V9X_D3DRS_SRGBWRITEENABLE:
        context->srgb_write = argument != 0ul ? 1ul : 0ul;
        break;
    case V9X_D3DRS_DEPTHBIAS:
        context->depth_bias = argument;
        break;
    case V9X_D3DRS_ZBIAS:
        /* DirectX 9 has no state 47; 7 and 8 send their ZBIAS there. */
        if (context->ddi9 == 0ul) {
            context->zbias = argument;
        }
        break;
    case V9X_D3DRS_TWOSIDEDSTENCILMODE:
        context->stencil_two_sided = argument != 0ul;
        break;
    case V9X_D3DRS_CCW_STENCILFAIL:
        context->stencil_ccw_fail = argument;
        break;
    case V9X_D3DRS_CCW_STENCILZFAIL:
        context->stencil_ccw_zfail = argument;
        break;
    case V9X_D3DRS_CCW_STENCILPASS:
        context->stencil_ccw_pass = argument;
        break;
    case V9X_D3DRS_CCW_STENCILFUNC:
        context->stencil_ccw_func = argument;
        break;
    case V9X_D3DRS_SLOPESCALEDEPTHBIAS:
        context->slope_bias = argument;
        break;
    case V9X_D3DRS_CLIPPING:
        context->clipping = argument != 0ul;
        break;
    case V9X_D3DRS_POINTSIZE:
        context->point_size = argument;
        break;
    case V9X_D3DRS_POINTSIZE_MIN:
        context->point_size_min = argument;
        break;
    case V9X_D3DRS_POINTSIZE_MAX:
        context->point_size_max = argument;
        break;
    case V9X_D3DRS_POINTSPRITEENABLE:
        context->point_sprite = argument != 0ul;
        break;
    case V9X_D3DRS_POINTSCALEENABLE:
        context->point_scale = argument != 0ul;
        break;
    default:
        break;
    }
}

/* Direct3D's stencil defaults (d3dtypes.h): off, ALWAYS, reference 0,
 * KEEP for every op, all mask bits. */
static void v9x_d3d_context_stencil_defaults(V9X_D3D_CONTEXT *context)
{
    context->stencil_enable = 0ul;
    context->stencil_func = V9X_D3DCMP_ALWAYS;
    context->stencil_ref = 0ul;
    context->stencil_fail = V9X_R3D_STENCILOP_KEEP;
    context->stencil_zfail = V9X_R3D_STENCILOP_KEEP;
    context->stencil_pass = V9X_R3D_STENCILOP_KEEP;
    context->stencil_mask = 0xfffffffful;
    context->stencil_write_mask = 0xfffffffful;
    /* DirectX 9's two-sided stencil (d3d9types.h): off, KEEP, ALWAYS. */
    context->stencil_two_sided = 0ul;
    context->stencil_ccw_func = V9X_D3DCMP_ALWAYS;
    context->stencil_ccw_fail = V9X_R3D_STENCILOP_KEEP;
    context->stencil_ccw_zfail = V9X_R3D_STENCILOP_KEEP;
    context->stencil_ccw_pass = V9X_R3D_STENCILOP_KEEP;
    /* And DirectX 9's blending (d3d9types.h): ADD, a white factor, every
     * channel written. Set here because every context start and reset
     * calls this. */
    context->blend_op = V9X_R3D_BLENDOP_ADD;
    context->blend_factor = 0xfffffffful;
    context->color_write = 0xful;
    context->srgb_write = 0ul;
    /* And slice 5f2's biases, all 0. */
    context->depth_bias = 0ul;
    context->slope_bias = 0ul;
    context->zbias = 0ul;
    context->w_buffer = 0ul;
    context->w_near = 0x3f800000ul;     /* 1.0 */
    context->stage_lod_bias = 0ul;
    context->stage1_lod_bias = 0ul;
    /* And slice 5f3's: no per-axis address yet, 1x, stage 1's border
     * transparent black. */
    context->texture_address_u = 0ul;
    context->texture_address_v = 0ul;
    context->stage_max_aniso = 1ul;
    context->stage1_max_aniso = 1ul;
    context->stage1_border = 0ul;
    /* And slice 5f6's (d3d9types.h): clipping on, points of side 1 from
     * 1 to the claimed most, no sprites. */
    context->clipping = 1ul;
    context->point_size = V9X_D3D_FLOAT_ONE;
    context->point_size_min = V9X_D3D_FLOAT_ONE;
    context->point_size_max = V9X_D3D_CAPS9_MAX_POINT_SIZE_BITS;
    context->point_sprite = 0ul;
    context->point_scale = 0ul;
}

DWORD __stdcall V9xD3dRenderState(V9X_D3DHAL_RENDERSTATEDATA *data)
{
    V9X_D3D_CONTEXT *context;
    V9X_DD_SURFACE_LCL *exe;
    V9X_D3DSTATE *states;
    DWORD index;

    v9x_d3d_dp2_flush_pending();
    V9X_DP2_RING_EVENT(V9X_DP2R_RENDER_STATE, data != 0 ? data->dwCount : 0ul, 0ul);
    v9x_trace_enter(V9X_TRACE_D3D_RENDERSTATE,
                    data != 0 ? data->dwCount : 0ul);
    if (v9x_hal != 0) {
        ++v9x_hal->d3d_diagnostics.render_state_calls;
    }
    context = data != 0
        ? v9x_d3d_context_from_handle(data->dwhContext) : 0;
    exe = data != 0
        ? v9x_d3d_surface_lcl(data->lpExeBuf, V9X_D3D_LCL_SITE_ONEPRIM_EXE)
        : 0;
    /*
     * Everything below applies or nothing does, and until intel94 nothing
     * counted the nothing. A call whose context or execute buffer does not
     * resolve returns handled and applies no state at all, so a texture
     * handle in it is a binding the application believes it made and the
     * driver never saw.
     *
     * The LENGTH used to be one of those cases and is not any more. intel96
     * measured 3DMark99 sending a block of 276 states and Final Reality one
     * of 81, and a cap of 64 threw every state in them away - not the
     * excess, the whole block. The cap was this loop's, not the interface's.
     *
     * What replaces it is a bound that means something. The states must lie
     * inside the execute buffer, whose size DirectDraw reports in
     * dwBlockSizeX for a linear surface; that field's meaning on this path
     * is not established by measurement, so it is used only to make the
     * bound TIGHTER and never to widen it, and the value seen is recorded so
     * a capture can settle what it holds. V9X_D3D_STATE_MAX is the backstop
     * for a zero or absurd report, and is larger than anything measured.
     */
    if (!(context != 0 && exe != 0 && exe->lpGbl != 0 &&
          exe->lpGbl->fpVidMem != 0ul) &&
        v9x_hal != 0) {
        ++v9x_hal->d3d_diagnostics.render_state_dropped;
        /* Preserve the failed precondition and the affected context without
         * dereferencing a rejected state block. The retained handle is not
         * evidence of what the application attempted to bind. */
        v9x_hal->d3d_diagnostics.state_drop_reason = context == 0
            ? V9X_D3D_STATE_DROP_CONTEXT : exe == 0
            ? V9X_D3D_STATE_DROP_SURFACE : exe->lpGbl == 0
            ? V9X_D3D_STATE_DROP_GLOBAL : V9X_D3D_STATE_DROP_MEMORY;
        v9x_hal->d3d_diagnostics.state_drop_context =
            data != 0 ? data->dwhContext : 0ul;
        v9x_hal->d3d_diagnostics.state_drop_count =
            data != 0 ? data->dwCount : 0ul;
        v9x_hal->d3d_diagnostics.state_drop_offset =
            data != 0 ? data->dwOffset : 0ul;
        v9x_hal->d3d_diagnostics.state_drop_handle =
            context != 0 ? context->texture_handle : 0ul;
    }

    if (context != 0 && exe != 0 && exe->lpGbl != 0 &&
        exe->lpGbl->fpVidMem != 0ul) {
        DWORD applied = data->dwCount;
        DWORD room;

        if (v9x_hal != 0) {
            if (data->dwCount > v9x_hal->d3d_diagnostics.state_max_count) {
                v9x_hal->d3d_diagnostics.state_max_count = data->dwCount;
            }
            v9x_hal->d3d_diagnostics.state_exe_bytes_last =
                exe->lpGbl->dwBlockSizeX;
        }

        if (applied > (DWORD)V9X_D3D_STATE_MAX) {
            applied = (DWORD)V9X_D3D_STATE_MAX;
        }

        /*
         * The buffer's own extent, when it reports one. An offset at or past
         * the end leaves nothing to read and applies nothing, which is the
         * one length case that still declines the block entirely.
         */
        if (exe->lpGbl->dwBlockSizeX > data->dwOffset) {
            room = (exe->lpGbl->dwBlockSizeX - data->dwOffset) /
                   (DWORD)sizeof(V9X_D3DSTATE);
            if (applied > room) {
                applied = room;
            }
        } else if (exe->lpGbl->dwBlockSizeX != 0ul) {
            applied = 0ul;
        }

        if (applied != data->dwCount && v9x_hal != 0) {
            ++v9x_hal->d3d_diagnostics.state_clamped;
            v9x_hal->d3d_diagnostics.state_clamped_count = data->dwCount;
        }

        states = (V9X_D3DSTATE *)(exe->lpGbl->fpVidMem + data->dwOffset);
        for (index = 0ul; index < applied; ++index) {
            v9x_d3d_apply_state(context, states[index].type,
                                states[index].argument);
        }
    }
    if (data != 0) {
        data->ddrval = V9X_DD_OK;
    }
    v9x_trace_exit(V9X_TRACE_D3D_RENDERSTATE, V9X_DD_OK);
    return V9X_DDHAL_DRIVER_NOTHANDLED;
}

static BYTE v9x_d3d_saturating_add_byte(BYTE first, BYTE second)
{
    WORD sum = (WORD)first + (WORD)second;

    return sum > 255u ? 255u : (BYTE)sum;
}

static BYTE v9x_d3d_fog_byte(BYTE color, BYTE fog, BYTE factor)
{
    return (BYTE)(((DWORD)color * factor +
                   (DWORD)fog * (255u - factor) + 127ul) / 255ul);
}

/*
 * Flat shading for RenderPrimitive, done here for every engine. The other
 * entry points' triangles take v9x_r3d_flat_triangle and _flat_wide.
 *
 * Direct3D defines D3DSHADE_FLAT as the FIRST vertex's colour across the
 * triangle. Neither engine's flat-shade control is programmed - the Intel
 * provoking-vertex state is unset and unmeasured (docs\issues\2026-09-17-
 * flat-shading-is-claimed-and-the-provoking-vertex-is-not-programmed.md) -
 * and none needs to be: with the colour, alpha and specular copied to all
 * three vertices, a Gouraud interpolator produces the flat result exactly.
 * After apply_vertex_color, so specular and fog are folded into the copied
 * value once rather than three times. Fans and strips reach here as lists
 * one triangle at a time, so "first" is the first of each triangle as the
 * runtime handed it over.
 */
static void v9x_d3d_apply_flat_shading(const V9X_D3D_CONTEXT *context,
                                       V9X_D3DTLVERTEX *source)
{
    if (context->shade_mode != V9X_D3DSHADE_FLAT) {
        return;
    }
    source[1].color = source[0].color;
    source[2].color = source[0].color;
    source[1].specular = source[0].specular;
    source[2].specular = source[0].specular;
}

static void v9x_d3d_apply_vertex_color(const V9X_D3D_ENGINE_OPS *ops,
                                       const V9X_D3D_CONTEXT *context,
                                       V9X_D3DTLVERTEX *vertex)
{
    DWORD color = vertex->color;
    BYTE alpha = (BYTE)(color >> 24);
    BYTE red = (BYTE)(color >> 16);
    BYTE green = (BYTE)(color >> 8);
    BYTE blue = (BYTE)color;

    /* Left to an engine that adds it after the texture, as its fog is. */
    if (context->specular_enable != 0ul &&
        ops->limits->fog_per_pixel == 0ul) {
        red = v9x_d3d_saturating_add_byte(
            red,(BYTE)(vertex->specular >> 16));
        green = v9x_d3d_saturating_add_byte(
            green, (BYTE)(vertex->specular >> 8));
        blue = v9x_d3d_saturating_add_byte(blue, (BYTE)vertex->specular);
    }
    /* Under table fog the specular alpha is not a factor: the table's is
     * written at dispatch, and the engine fogs with that. */
    if (v9x_d3d_state_fog_folds(
            context->fog_enable,
            v9x_d3d_fog_table_active(context->fog_enable,
                                     &context->fog_table) ? 1ul : 0ul,
            ops->limits->fog_per_pixel) != 0ul) {
        BYTE factor = (BYTE)(vertex->specular >> 24);

        red = v9x_d3d_fog_byte(red, (BYTE)(context->fog_color >> 16),
                               factor);
        green = v9x_d3d_fog_byte(green, (BYTE)(context->fog_color >> 8),
                                 factor);
        blue = v9x_d3d_fog_byte(blue, (BYTE)context->fog_color, factor);
    }
    vertex->color = ((DWORD)alpha << 24) | ((DWORD)red << 16) |
                    ((DWORD)green << 8) | (DWORD)blue;
}

#define V9X_D3DOP_TRIANGLE             3u
#define V9X_D3DOP_EXIT                11u
#define V9X_D3DHAL_EXECUTE_OVERRIDE    1ul
#define V9X_D3DHAL_EXECUTE_UNHANDLED   0x00000211ul

DWORD __stdcall V9xD3dExecute(V9X_D3DHAL_EXECUTEDATA *data)
{
    V9X_DD_SURFACE_LCL *exe;
    V9X_D3DINSTRUCTION *instruction;
    BYTE *base;
    DWORD offset;
    DWORD end;
    int one_instruction;

    v9x_d3d_dp2_flush_pending();
    v9x_trace_enter(V9X_TRACE_D3D_EXECUTE,
                    data != 0 ? data->dwFlags : 0ul);
    if (v9x_hal != 0) {
        ++v9x_hal->d3d_diagnostics.execute_calls;
    }
    exe = data != 0
        ? v9x_d3d_surface_lcl(data->lpExeBuf, V9X_D3D_LCL_SITE_PRIMS_EXE)
        : 0;
    if (data == 0 || v9x_d3d_context_from_handle(data->dwhContext) == 0 ||
        exe == 0 || exe->lpGbl == 0 || exe->lpGbl->fpVidMem == 0ul ||
        data->deExData.dwInstructionLength > 0x00100000ul) {
        if (data != 0) {
            data->ddrval = 0x80070057ul;
        }
        v9x_trace_exit(V9X_TRACE_D3D_EXECUTE, 0x80070057ul);
        return V9X_DDHAL_DRIVER_HANDLED;
    }
    base = (BYTE *)exe->lpGbl->fpVidMem;
    one_instruction = (data->dwFlags & V9X_D3DHAL_EXECUTE_OVERRIDE) != 0ul;
    offset = one_instruction ? data->dwOffset
                             : data->deExData.dwInstructionOffset +
                               data->dwOffset;
    end = data->deExData.dwInstructionOffset +
          data->deExData.dwInstructionLength;
    for (;;) {
        DWORD bytes;

        if (!one_instruction && (offset > end ||
            end - offset < sizeof(V9X_D3DINSTRUCTION))) {
            data->ddrval = 0x80070057ul;
            v9x_trace_exit(V9X_TRACE_D3D_EXECUTE, data->ddrval);
            return V9X_DDHAL_DRIVER_HANDLED;
        }
        instruction = one_instruction ? &data->diInstruction
                                      : (V9X_D3DINSTRUCTION *)(base + offset);
        bytes = (DWORD)instruction->bSize * (DWORD)instruction->wCount;
        if (!one_instruction && bytes > end - offset -
            sizeof(V9X_D3DINSTRUCTION)) {
            data->ddrval = 0x80070057ul;
            v9x_trace_exit(V9X_TRACE_D3D_EXECUTE, data->ddrval);
            return V9X_DDHAL_DRIVER_HANDLED;
        }
        if (instruction->bOpcode == V9X_D3DOP_EXIT) {
            data->ddrval = V9X_DD_OK;
            v9x_trace_exit(V9X_TRACE_D3D_EXECUTE, data->ddrval);
            return V9X_DDHAL_DRIVER_HANDLED;
        }
        if (instruction->bOpcode == V9X_D3DOP_TRIANGLE) {
            V9X_D3DHAL_RENDERPRIMITIVEDATA primitive;

            primitive.dwhContext = data->dwhContext;
            primitive.dwOffset = one_instruction ? data->dwOffset
                : offset + sizeof(V9X_D3DINSTRUCTION);
            primitive.dwStatus = data->dwStatus;
            primitive.lpExeBuf = data->lpExeBuf;
            primitive.dwTLOffset = data->lpTLBuf != 0
                ? 0ul : data->deExData.dwVertexOffset;
            primitive.lpTLBuf = data->lpTLBuf != 0
                ? data->lpTLBuf : data->lpExeBuf;
            primitive.diInstruction = *instruction;
            primitive.ddrval = V9X_DD_OK;
            (void)V9xD3dRenderPrimitive(&primitive);
            if (primitive.ddrval != V9X_DD_OK) {
                data->ddrval = primitive.ddrval;
                v9x_trace_exit(V9X_TRACE_D3D_EXECUTE, data->ddrval);
                return V9X_DDHAL_DRIVER_HANDLED;
            }
        } else {
            data->dwOffset = one_instruction ? data->dwOffset
                : offset - data->deExData.dwInstructionOffset;
            data->ddrval = V9X_D3DHAL_EXECUTE_UNHANDLED;
            v9x_trace_exit(V9X_TRACE_D3D_EXECUTE, data->ddrval);
            return one_instruction ? V9X_DDHAL_DRIVER_NOTHANDLED
                                   : V9X_DDHAL_DRIVER_HANDLED;
        }
        if (one_instruction) {
            data->ddrval = V9X_DD_OK;
            v9x_trace_exit(V9X_TRACE_D3D_EXECUTE, data->ddrval);
            return V9X_DDHAL_DRIVER_HANDLED;
        }
        offset += sizeof(V9X_D3DINSTRUCTION) + bytes;
    }
}

DWORD __stdcall V9xD3dExecuteClipped(
    V9X_D3DHAL_EXECUTECLIPPEDDATA *data)
{
    V9X_D3DHAL_EXECUTEDATA execute;
    DWORD handled;

    if (data == 0) {
        return V9X_DDHAL_DRIVER_HANDLED;
    }
    execute.dwhContext = data->dwhContext;
    execute.dwOffset = data->dwOffset;
    execute.dwFlags = data->dwFlags;
    execute.dwStatus = data->dwStatus;
    execute.deExData = data->deExData;
    execute.lpExeBuf = data->lpExeBuf;
    execute.lpTLBuf = data->lpTLBuf;
    execute.diInstruction = data->diInstruction;
    execute.ddrval = data->ddrval;
    handled = V9xD3dExecute(&execute);
    data->dwOffset = execute.dwOffset;
    data->dwStatus = execute.dwStatus;
    data->ddrval = execute.ddrval;
    return handled;
}

static DWORD v9x_d3d_render_primitive_body(
    V9X_D3DHAL_RENDERPRIMITIVEDATA *data);

/* Timed as V9X_TIME_D3D_CALLS; the work is in the body. */
DWORD __stdcall V9xD3dRenderPrimitive(
    V9X_D3DHAL_RENDERPRIMITIVEDATA *data)
{
    DWORD started = V9X_TIME_BEGIN();
    DWORD result;

    v9x_win16_sample(V9X_WIN16_SITE_D3D_RENDERPRIM);
    v9x_d3d_dp2_flush_pending();
    result = v9x_d3d_render_primitive_body(data);

    V9X_TIME_END(V9X_TIME_D3D_CALLS, started);
    return result;
}

static DWORD v9x_d3d_render_primitive_body(
    V9X_D3DHAL_RENDERPRIMITIVEDATA *data)
{
    V9X_FPU_AREA fpu;
    V9X_D3D_CONTEXT *context;
    V9X_DD_SURFACE_LCL *exe;
    V9X_DD_SURFACE_LCL *tl;
    const V9X_D3D_ENGINE_OPS *ops = v9x_d3d_engine();
    const V9X_D3DTRIANGLE *triangles;
    const V9X_D3DTLVERTEX *vertices;
    V9X_D3DTLVERTEX fan_list[V9X_D3D_MAX_FAN_TRIANGLES * 3u];
    DWORD fan_triangles;
    DWORD index;
    int ok = 0;
    int served = 0;

    v9x_trace_enter(V9X_TRACE_D3D_RENDERPRIM,
                    data != 0
                        ? (((DWORD)data->diInstruction.bOpcode << 24) |
                           ((DWORD)data->diInstruction.bSize << 16) |
                           (DWORD)data->diInstruction.wCount)
                        : 0ul);
    v9x_fpu_save(&fpu);
    context = data != 0 ? v9x_d3d_context_from_handle(data->dwhContext) : 0;
    exe = data != 0
        ? v9x_d3d_surface_lcl(data->lpExeBuf, V9X_D3D_LCL_SITE_RENDERPRIM_EXE)
        : 0;
    tl = data != 0
        ? v9x_d3d_surface_lcl(data->lpTLBuf,
                              V9X_D3D_LCL_SITE_RENDERPRIM_TL)
        : 0;
    if (ops != 0 && context != 0 && exe != 0 && exe->lpGbl != 0 && tl != 0 &&
        tl->lpGbl != 0 && ops->ready() &&
        data->diInstruction.bOpcode == 3u &&
        data->diInstruction.bSize >= sizeof(V9X_D3DTRIANGLE) &&
        data->diInstruction.wCount != 0u) {
        ok = 1;
        served = 1;
    } else if (data != 0) {
        /* A refused instruction is a whole mesh not drawn, and until now it
         * left nothing behind but an HRESULT the application ignores. The
         * detail word is the same packing the enter event uses, so the ring
         * shows what was refused. */
        v9x_trace_push(V9X_TRACE_D3D_PRIMREJECT,
                       0x80000000ul |
                       ((DWORD)data->diInstruction.bOpcode << 24) |
                       ((DWORD)data->diInstruction.bSize << 16) |
                       (DWORD)data->diInstruction.wCount);
    }
    if (ok) {
        triangles = (const V9X_D3DTRIANGLE *)
            (exe->lpGbl->fpVidMem + data->dwOffset);
        vertices = (const V9X_D3DTLVERTEX *)
            (tl->lpGbl->fpVidMem + data->dwTLOffset);
        for (index = 0ul; index < data->diInstruction.wCount; ++index) {
            const V9X_D3DTRIANGLE *triangle =
                (const V9X_D3DTRIANGLE *)
                ((const BYTE *)triangles +
                 index * data->diInstruction.bSize);
            V9X_D3DTLVERTEX source[3];
            V9X_D3DTLVERTEX clipped[8];
            int clipped_count;
            int fan;

            source[0] = vertices[triangle->v1];
            source[1] = vertices[triangle->v2];
            source[2] = vertices[triangle->v3];
            /* Onto the engine's pixel centres, in this copy, before the
             * clip (v9x_d3d_centre). */
            v9x_d3d_centre(ops, source, 3ul);
            /* Once per call, after the buffers have been read and before
             * anything is clipped or drawn. intel53-55 show this entry point
             * entered and never left; with this in the ring the next capture
             * says which side of the vertex read it died on. */
            if (index == 0ul) {
                v9x_trace_push(V9X_TRACE_D3D_RENDERLOOP,
                               ((DWORD)triangle->v1 << 16) |
                               (DWORD)data->diInstruction.wCount);
            }
            /* A back face is dropped before any work is spent on it. */
            if (v9x_d3d_triangle_culled(context, source)) {
                continue;
            }
            v9x_d3d_apply_vertex_color(ops, context, &source[0]);
            v9x_d3d_apply_vertex_color(ops, context, &source[1]);
            v9x_d3d_apply_vertex_color(ops, context, &source[2]);
            /* Specular and fog left to the engine: the first vertex's
             * specular, and each vertex keeps its own fog factor. */
            if (ops->limits->fog_per_pixel == 0ul) {
                v9x_d3d_apply_flat_shading(context, source);
            } else if (context->shade_mode == V9X_D3DSHADE_FLAT) {
                v9x_r3d_flat_triangle((V9X_R3D_VERTEX *)source);
            }
            clipped_count = v9x_d3d_clip_triangle(context, source, clipped);
            if (clipped_count < 0) {
                v9x_d3d_note_guard_drop((const V9X_R3D_VERTEX *)source);
                v9x_trace_push(V9X_TRACE_D3D_PRIMREJECT,
                               0x20000000ul | index);
                ok = 0;
                break;
            }
            /* Materialise the fan as a triangle list so the engine sees a
             * run rather than one triangle at a time. The clipper emits at
             * most eight vertices, so the fan is at most six triangles and
             * fan_list is sized to that. */
            fan_triangles = 0ul;
            for (fan = 1; fan + 1 < clipped_count; ++fan) {
                fan_list[fan_triangles * 3ul] = clipped[0];
                fan_list[fan_triangles * 3ul + 1ul] = clipped[fan];
                fan_list[fan_triangles * 3ul + 2ul] = clipped[fan + 1];
                ++fan_triangles;
            }
            if (fan_triangles != 0ul &&
                !v9x_d3d_draw_batch(ops, context, fan_list, fan_triangles)) {
                v9x_trace_push(V9X_TRACE_D3D_PRIMREJECT,
                               0x30000000ul | index);
                ok = 0;
            }
            if (!ok) {
                break;
            }
        }
    }
    if (v9x_hal != 0) {
        ++v9x_hal->d3d_diagnostics.render_primitive_calls;
    }

    /*
     * The same three answers the two single-primitive paths give.
     *
     * An instruction this path does not serve is handed back for the
     * runtime to execute; a batch the engine refused is DD_OK with a count,
     * because it is this driver's problem and not a description of the
     * call. Final Reality quits on DDERR_INVALIDPARAMS from any of them,
     * and this entry point was the last one still returning it.
     */
    if (!served) {
        v9x_fpu_restore(&fpu);
        v9x_trace_exit(V9X_TRACE_D3D_RENDERPRIM, 0ul);
        return V9X_DDHAL_DRIVER_NOTHANDLED;
    }
    if (!ok && v9x_hal != 0) {
        ++v9x_hal->d3d_diagnostics.batches_engine_refused;
    }
    if (data != 0) {
        data->ddrval = V9X_DD_OK;
    }
    v9x_fpu_restore(&fpu);
    v9x_trace_exit(V9X_TRACE_D3D_RENDERPRIM, V9X_DD_OK);
    return V9X_DDHAL_DRIVER_HANDLED;
}

DWORD __stdcall V9xD3dSetRenderTarget(
    V9X_D3DHAL_SETRENDERTARGETDATA *data)
{
    V9X_D3D_CONTEXT *context = data != 0
        ? v9x_d3d_context_from_handle(data->dwhContext) : 0;
    DWORD z_enable = 0ul;
    DWORD z_write = 0ul;
    int set;

    v9x_d3d_dp2_flush_pending();
    V9X_DP2_RING_EVENT(V9X_DP2R_SET_TARGET, 0ul, 0ul);
    v9x_trace_enter(V9X_TRACE_D3D_SETRENDERTARGET,
                    data != 0 ? data->dwhContext : 0ul);
    if (context != 0) {
        z_enable = context->z_enable;
        z_write = context->z_write;
    }
    set = context != 0 &&
          v9x_d3d_set_target(context, data->lpDDS, data->lpDDSZ);
    /* The Direct3D 8 runtime owns the depth states, whichever entry binds
     * the target (v9x_d3d_ddi7_set_target says why). It comes here on an
     * engine without DDI 8: Max Payne on the RTX 3080 switches once a frame
     * with ZWRITEENABLE off, and its sky, drawn before it sends the state
     * again, wrote depth and hid the walls behind it
     * (docs\issues\2026-12-28-rtx3080-first-games-faults.md). */
    if (context != 0) {
        if (context->runtime8 != 0ul) {
            context->z_enable = z_enable;
            context->z_write = z_write;
        }
        v9x_d3d_drawlog_target(context, V9X_D3D_DRAWLOG_TARGET_CALLBACK,
                               z_enable, z_write);
    }
    if (!set) {
        if (data != 0) {
            data->ddrval = 0x80070057ul;
        }
        v9x_trace_exit(V9X_TRACE_D3D_SETRENDERTARGET, 0x80070057ul);
        return V9X_DDHAL_DRIVER_HANDLED;
    }
    data->ddrval = V9X_DD_OK;
    v9x_trace_exit(V9X_TRACE_D3D_SETRENDERTARGET, data->ddrval);
    return V9X_DDHAL_DRIVER_HANDLED;
}

/*
 * One bit per type value, so a capture names what an application asked for
 * rather than how often. D3DPRIMITIVETYPE runs 1..6 and D3DVERTEXTYPE 1..3;
 * anything outside a mask's width lands in bit 0 rather than shifting off
 * the end, which is undefined and would report nothing at all.
 */
static DWORD v9x_d3d_type_bit(DWORD value)
{
    return value < 32ul ? (1ul << value) : 1ul;
}

static int v9x_d3d_records_batch(void *user,
                                 const V9X_R3D_VERTEX *vertices,
                                 v9x_u32 triangles);
static DWORD v9x_d3d_draw_one_primitive_body(
    V9X_D3DHAL_DRAWONEPRIMITIVEDATA *data);

/* Timed as V9X_TIME_D3D_CALLS; the work is in the body. */
DWORD __stdcall V9xD3dDrawOnePrimitive(
    V9X_D3DHAL_DRAWONEPRIMITIVEDATA *data)
{
    DWORD started = V9X_TIME_BEGIN();
    DWORD result;

    v9x_win16_sample(V9X_WIN16_SITE_D3D_DRAWONE);
    V9X_DP2_RING_EVENT(V9X_DP2R_DX5_DRAW, 1ul, 0ul);
    v9x_d3d_dp2_flush_pending();
    result = v9x_d3d_draw_one_primitive_body(data);

    V9X_TIME_END(V9X_TIME_D3D_CALLS, started);
    return result;
}

static DWORD v9x_d3d_draw_one_primitive_body(
    V9X_D3DHAL_DRAWONEPRIMITIVEDATA *data)
{
    V9X_FPU_AREA fpu;
    V9X_D3D_CONTEXT *context;
    const V9X_D3D_ENGINE_OPS *ops = v9x_d3d_engine();
    int ok = 0;
    int served = 0;

    v9x_trace_enter(V9X_TRACE_D3D_DRAWONEPRIM,
                    data != 0
                        ? ((data->PrimitiveType << 16) |
                           (data->dwNumVertices & 0xfffful))
                        : 0ul);
    v9x_fpu_save(&fpu);
    context = data != 0 ? v9x_d3d_context_from_handle(data->dwhContext) : 0;
    /*
     * Counted, which it was not until 2026-09-20. This entry point is
     * advertised in the callbacks table and served exactly one shape - a
     * three-vertex TRIANGLELIST - so everything else set an error and drew
     * nothing with no record that it had happened. Lists of any length,
     * fans and strips since (below).
     */
    if (v9x_hal != 0) {
        ++v9x_hal->d3d_diagnostics.oneprim_calls;
        if (data != 0) {
            v9x_hal->d3d_diagnostics.oneprim_primtype_seen |=
                v9x_d3d_type_bit(data->PrimitiveType);
            v9x_hal->d3d_diagnostics.oneprim_vertextype_seen |=
                v9x_d3d_type_bit(data->VertexType);
        }
    }
    if (ops != 0 && context != 0 && ops->ready() &&
        data->PrimitiveType == V9X_D3DPT_TRIANGLELIST &&
        data->VertexType == V9X_D3DVT_TLVERTEX &&
        data->lpvVertices != 0 && data->dwNumVertices >= 3ul &&
        (data->dwNumVertices % 3ul) == 0ul) {
        /*
         * Any length, not exactly three.
         *
         * This accepted dwNumVertices == 3 and nothing else, and the ViRGE
         * guest measured what that cost: 852 calls, 852 refusals, ZERO
         * served, every one a TRIANGLELIST and the last of them 1,260
         * vertices - 420 triangles thrown away in a single call. A list is a
         * list; the count was never a property of the shape.
         *
         * The vertices are already contiguous, so unlike the indexed path
         * there is nothing to gather - the batches are windows on the
         * caller's array. Chunked at the same bound for the same reason.
         */
        const V9X_D3DTLVERTEX *vertices =
            (const V9X_D3DTLVERTEX *)data->lpvVertices;
        DWORD remaining = data->dwNumVertices / 3ul;

        ok = 1;
        while (remaining != 0ul) {
            DWORD batch = remaining > (DWORD)V9X_D3D_INDEXED_BATCH
                              ? (DWORD)V9X_D3D_INDEXED_BATCH : remaining;

            if (!v9x_d3d_draw_list(ops, context, vertices, batch)) {
                ok = 0;
                break;
            }
            vertices += batch * 3ul;
            remaining -= batch;
        }
        served = 1;
        if (ok && v9x_hal != 0) {
            ++v9x_hal->d3d_diagnostics.oneprim_drawn;
            v9x_hal->d3d_diagnostics.oneprim_triangles +=
                data->dwNumVertices / 3ul;
        }
    } else if (ops != 0 && context != 0 && ops->ready() &&
               (data->PrimitiveType == V9X_D3DPT_TRIANGLEFAN ||
                data->PrimitiveType == V9X_D3DPT_TRIANGLESTRIP) &&
               data->VertexType == V9X_D3DVT_TLVERTEX &&
               data->lpvVertices != 0 && data->dwNumVertices >= 3ul) {
        /*
         * Fans and strips, refused here until 2026-10-07. Deksor's Rage
         * Mobility-M traces for GitHub issue 2 (0.11.0) showed UT99 sending
         * all 25,629 of its DrawOnePrimitive calls as TLVERTEX fans, every
         * one refused and none drawn - the "missing polygons" the issue
         * reported. Both go through the record run DrawPrimitives uses for
         * its fans, so the engines see the same batches; a strip's odd
         * triangles swap their last two vertices, as the indexed strips
         * do, so culling sees one winding and flat shading vertex i.
         */
        const V9X_R3D_VERTEX *vertices =
            (const V9X_R3D_VERTEX *)data->lpvVertices;
        /* Static: its record ends (r3d_records.h) are 2 KiB, past the
         * HAL's frame limit, and the Win16 mutex serializes the
         * callbacks, as for v9x_d3d_gather. */
        static V9X_R3D_RECORDS run;
        V9X_D3D_LIST_SINK sink;
        DWORD triangles = data->dwNumVertices - 2ul;

        sink.ops = ops;
        sink.context = context;
        sink.uv1_base = 0;
        sink.uv1 = 0;
        run.vertices = (V9X_R3D_VERTEX *)v9x_d3d_gather;
        run.capacity = (v9x_u32)V9X_D3D_INDEXED_BATCH;
        run.pending = 0ul;
        run.record_count = 0ul;
        run.batch = v9x_d3d_records_batch;
        run.user = &sink;
        ok = 1;
        if (data->PrimitiveType == V9X_D3DPT_TRIANGLEFAN) {
            ok = v9x_r3d_records_append_fan(&run, vertices,
                                            (v9x_u32)data->dwNumVertices) >
                 0;
        } else {
            DWORD i;

            for (i = 0ul; i < triangles && ok; ++i) {
                V9X_R3D_VERTEX triangle[3];

                triangle[0] = vertices[i];
                triangle[1] = vertices[i + 1ul + (i & 1ul)];
                triangle[2] = vertices[i + 2ul - (i & 1ul)];
                ok = v9x_r3d_records_append_list(&run, triangle, 1ul) > 0;
            }
        }
        if (!v9x_r3d_records_flush(&run)) {
            ok = 0;
        }
        served = 1;
        if (ok && v9x_hal != 0) {
            ++v9x_hal->d3d_diagnostics.oneprim_drawn;
            v9x_hal->d3d_diagnostics.oneprim_triangles += triangles;
        }
    } else if (v9x_hal != 0 && data != 0) {
        if (data->PrimitiveType != V9X_D3DPT_TRIANGLELIST &&
            data->PrimitiveType != V9X_D3DPT_TRIANGLEFAN &&
            data->PrimitiveType != V9X_D3DPT_TRIANGLESTRIP) {
            ++v9x_hal->d3d_diagnostics.oneprim_refused_primtype;
        } else if (data->VertexType != V9X_D3DVT_TLVERTEX) {
            ++v9x_hal->d3d_diagnostics.oneprim_refused_vertextype;
        } else if (data->dwNumVertices != 3ul) {
            /* A TRIANGLELIST of more than one triangle, which this path
             * could serve and does not. The last count says how many. */
            ++v9x_hal->d3d_diagnostics.oneprim_refused_count;
            v9x_hal->d3d_diagnostics.oneprim_count_last =
                data->dwNumVertices;
        }
    }
    if (v9x_hal != 0) {
        ++v9x_hal->d3d_diagnostics.render_primitive_calls;
    }

    /* Declined, not failed - see the note in
     * V9xD3dDrawOneIndexedPrimitive. This path served exactly one shape for
     * most of its life and answered every other with an error. */
    if (!served) {
        v9x_fpu_restore(&fpu);
        v9x_trace_exit(V9X_TRACE_D3D_DRAWONEPRIM, 0ul);
        return V9X_DDHAL_DRIVER_NOTHANDLED;
    }
    /* There is no malformed case on this path - the vertices are the
     * caller's own contiguous array - so a failure here is always the
     * engine's, and always DD_OK with a count. */
    if (!ok && v9x_hal != 0) {
        ++v9x_hal->d3d_diagnostics.batches_engine_refused;
    }
    if (data != 0) {
        data->ddrval = V9X_DD_OK;
    }
    v9x_fpu_restore(&fpu);
    v9x_trace_exit(V9X_TRACE_D3D_DRAWONEPRIM, V9X_DD_OK);
    return V9X_DDHAL_DRIVER_HANDLED;
}

/*
 * A DrawPrimitives2 batch with its second-unit pairs, uv1 two floats a
 * vertex: back faces removed with their pairs, then drawn with the pairs
 * beside the vertices. Not the list builder, which would clip and stage
 * and part a vertex from its pair; this path cuts both units' pairs with
 * each vertex instead (d3d_internal.h, texture_stages). At most the
 * engine's batch
 * bound (v9x_d3d_batch_triangles): the run's capacity. The kept triangles
 * go to the list builder's staging, which this path does not otherwise
 * use.
 */
static float v9x_d3d_two_units_uv1[V9X_D3D_BATCH_MAX * 3u * 2u];

static int v9x_d3d_draw_two_units(const V9X_D3D_ENGINE_OPS *ops,
                                  V9X_D3D_CONTEXT *context,
                                  const V9X_R3D_VERTEX *vertices,
                                  const float *uv1, v9x_u32 triangles)
{
    /* The viewport's cut, both units' coordinates (r3d.h); static, as
     * HAL callbacks run on small stacks. */
    static V9X_R3D_VERTEX clipped[V9X_R3D_CLIP_MAX_VERTICES];
    static V9X_R3D_VERTEX clipped1[V9X_R3D_CLIP_MAX_VERTICES];
    static V9X_R3D_VERTEX moved[3];
    static V9X_R3D_VERTEX moved1[3];
    unsigned long mode = v9x_d3d_cull_mode(context);
    /* Onto the engine's pixel centres, as the list builder moves a
     * one-stage batch in its staging (v9x_d3d_centre_offset). This path
     * moved nothing until 2026-11-14, and a two-stage draw on Gen3 landed
     * half a pixel up and left of every other: V9XD32's FfTwo drew 37
     * pixels outside its triangle (the netbook, boot 342), the number a
     * shader draw had unmoved (boot 303), and none with the move (boot
     * 344). */
    float offset = v9x_d3d_centre_offset(ops);
    int flat = context->shade_mode == V9X_D3DSHADE_FLAT;
    V9X_R3D_RECT viewport;
    const V9X_R3D_RECT *rect = v9x_d3d_viewport_rect(context, &viewport);
    DWORD capacity = (DWORD)v9x_d3d_batch_triangles(ops);
    DWORD kept = 0ul;
    DWORD index;
    DWORD word;
    int count;
    int fan;
    int ok = 1;

    if (triangles > (v9x_u32)capacity) {
        return 0;
    }
    /* An engine the core clips for (clip_in_core) has no guard band, so
     * the run is cut to the target where no viewport rect cuts it, as the
     * list builder cuts a one-stage run: the FX 5200, which draws two
     * stages behind the core's clip (2026-12-07). */
    if (rect == 0 && ops->limits->clip_in_core != 0ul) {
        viewport.left = 0.0f;
        viewport.top = 0.0f;
        viewport.right = (float)context->width;
        viewport.bottom = (float)context->height;
        rect = &viewport;
    }
    if (mode == V9X_R3D_CULL_NONE && offset == 0.0f && rect == 0 && !flat) {
        v9x_d3d_batch_uv1 = uv1;
        ok = v9x_d3d_draw_batch(ops, context,
                                (const V9X_D3DTLVERTEX *)vertices, triangles);
        v9x_d3d_batch_uv1 = 0;
        return ok;
    }
    for (index = 0ul; index < triangles; ++index) {
        const V9X_R3D_VERTEX *triangle = &vertices[index * 3ul];

        if (mode != V9X_R3D_CULL_NONE &&
            v9x_r3d_cull_triangle(mode, triangle[0].sx, triangle[0].sy,
                                  triangle[1].sx, triangle[1].sy,
                                  triangle[2].sx, triangle[2].sy)) {
            continue;
        }
        /* Moved, with the second unit's pairs in a copy's tu tv, so the
         * viewport's cut (the same positions, the same cuts) carries both,
         * as v9x_r3d_clip_triangle_uv1 does at the target. */
        for (word = 0ul; word < 3ul; ++word) {
            moved[word] = triangle[word];
            moved[word].sx += offset;
            moved[word].sy += offset;
            moved1[word] = moved[word];
            moved1[word].tu = uv1[index * 6ul + word * 2ul];
            moved1[word].tv = uv1[index * 6ul + word * 2ul + 1ul];
        }
        /* moved1's colours are not read. */
        if (flat) {
            v9x_r3d_flat_triangle(moved);
        }
        if (rect == 0 || v9x_r3d_triangle_on_rect(moved, rect)) {
            count = 3;
            for (word = 0ul; word < 3ul; ++word) {
                clipped[word] = moved[word];
                clipped1[word] = moved1[word];
            }
        } else {
            count = v9x_r3d_clip_triangle_rect(moved, rect, clipped);
            if (count < 0) {
                v9x_d3d_note_guard_drop(moved);
                ok = 0;
                continue;
            }
            if (v9x_r3d_clip_triangle_rect(moved1, rect, clipped1) !=
                count) {
                ok = 0;
                continue;
            }
        }
        /* A cut can make one triangle several: drawn in batches of the
         * engine's bound rather than refused. */
        for (fan = 1; fan + 1 < count; ++fan) {
            if (kept == capacity) {
                v9x_d3d_batch_uv1 = v9x_d3d_two_units_uv1;
                if (!v9x_d3d_draw_batch(ops, context,
                                        (const V9X_D3DTLVERTEX *)
                                            v9x_d3d_list_staging,
                                        kept)) {
                    ok = 0;
                }
                v9x_d3d_batch_uv1 = 0;
                kept = 0ul;
            }
            v9x_d3d_list_staging[kept * 3ul] = clipped[0];
            v9x_d3d_list_staging[kept * 3ul + 1ul] = clipped[fan];
            v9x_d3d_list_staging[kept * 3ul + 2ul] = clipped[fan + 1];
            v9x_d3d_two_units_uv1[kept * 6ul] = clipped1[0].tu;
            v9x_d3d_two_units_uv1[kept * 6ul + 1ul] = clipped1[0].tv;
            v9x_d3d_two_units_uv1[kept * 6ul + 2ul] = clipped1[fan].tu;
            v9x_d3d_two_units_uv1[kept * 6ul + 3ul] = clipped1[fan].tv;
            v9x_d3d_two_units_uv1[kept * 6ul + 4ul] = clipped1[fan + 1].tu;
            v9x_d3d_two_units_uv1[kept * 6ul + 5ul] = clipped1[fan + 1].tv;
            ++kept;
        }
    }
    if (kept != 0ul) {
        v9x_d3d_batch_uv1 = v9x_d3d_two_units_uv1;
        if (!v9x_d3d_draw_batch(ops, context,
                                (const V9X_D3DTLVERTEX *)v9x_d3d_list_staging,
                                kept)) {
            ok = 0;
        }
        v9x_d3d_batch_uv1 = 0;
    }
    return ok;
}

/* Count refusal once per submitted record run and keep parsing records.
 * uv1: the run's second-unit pairs for these triangles, or null. */
static int v9x_d3d_records_draw(V9X_D3D_LIST_SINK *sink,
                                const V9X_R3D_VERTEX *vertices,
                                const float *uv1, v9x_u32 triangles)
{
    DWORD submitted_before = v9x_hal != 0 ?
        v9x_hal->d3d_diagnostics.i9xx_draws_submitted : 0ul;
    DWORD refused_before = v9x_hal != 0 ?
        v9x_hal->d3d_diagnostics.i9xx_draws_refused : 0ul;
    int accepted = uv1 != 0
        ? v9x_d3d_draw_two_units(sink->ops, sink->context, vertices, uv1,
                                 triangles)
        : v9x_d3d_draw_list(sink->ops, sink->context,
                            (const V9X_D3DTLVERTEX *)vertices, triangles);
    if (!accepted && v9x_hal != 0) {
        ++v9x_hal->d3d_diagnostics.batches_engine_refused;
        /* Gen3 reason 6 rejects the CPU vertex stream before ring submission.
         * With no submitted prefix it is safe to replay original records;
         * an invalid record must not take its valid neighbours with it.
         * Never retry submission/timeout failures or another engine's refusal. */
        if (v9x_hal->engine.engine_type == V9X_DD_ENGINE_TYPE_INTEL_GEN3 &&
            v9x_hal->d3d_diagnostics.i9xx_draws_refused != refused_before &&
            v9x_hal->d3d_diagnostics.i9xx_refuse_last == 6ul &&
            v9x_hal->d3d_diagnostics.i9xx_draws_submitted == submitted_before) {
            return -1;
        }
    }
    return accepted;
}

/*
 * Slice 5f6: a run's triangles cut to 0 <= z <= 1 (v9x_d3d_depth_clipped)
 * before they are drawn, in pieces of V9X_D3D_DEPTH_STAGING triangles.
 * The pairs take the same cuts: the same positions cut the same way
 * (v9x_r3d_clip_triangle_uv1's rule). A sz that is not finite drops its
 * triangle.
 */
#define V9X_D3D_DEPTH_STAGING V9X_D3D_INDEXED_BATCH

static V9X_R3D_VERTEX v9x_d3d_depth_staging[V9X_D3D_DEPTH_STAGING * 3u];
static float v9x_d3d_depth_uv1[V9X_D3D_DEPTH_STAGING * 3u * 2u];

static int v9x_d3d_records_depth(V9X_D3D_LIST_SINK *sink,
                                 const V9X_R3D_VERTEX *vertices,
                                 const float *uv1, v9x_u32 triangles)
{
    V9X_R3D_VERTEX cut[V9X_R3D_CLIP_MAX_VERTICES];
    V9X_R3D_VERTEX cut1[V9X_R3D_CLIP_MAX_VERTICES];
    V9X_R3D_VERTEX second[3];
    V9X_R3D_VERTEX flat[3];
    DWORD kept = 0ul;
    DWORD index;
    DWORD k;
    int corner[3];
    int count;
    int fan;
    int ok = 1;

    for (index = 0ul; index < triangles; ++index) {
        const V9X_R3D_VERTEX *triangle = vertices + index * 3ul;

        /* Flat first: the cut's first corner may be a new one, with a
         * blend of two colours. */
        if (sink->context->shade_mode == V9X_D3DSHADE_FLAT) {
            for (k = 0ul; k < 3ul; ++k) {
                flat[k] = triangle[k];
            }
            v9x_r3d_flat_triangle(flat);
            triangle = flat;
        }
        count = v9x_r3d_clip_depth(triangle, cut);
        if (count > 0 && uv1 != 0) {
            for (k = 0ul; k < 3ul; ++k) {
                second[k] = triangle[k];
                second[k].tu = uv1[index * 6ul + k * 2ul];
                second[k].tv = uv1[index * 6ul + k * 2ul + 1ul];
            }
            if (v9x_r3d_clip_depth(second, cut1) != count) {
                count = -1;
            }
        }
        if (count < 0) {
            ok = 0;
            continue;
        }
        for (fan = 1; fan + 1 < count; ++fan) {
            corner[0] = 0;
            corner[1] = fan;
            corner[2] = fan + 1;
            if (kept == V9X_D3D_DEPTH_STAGING) {
                if (v9x_d3d_records_draw(sink, v9x_d3d_depth_staging,
                                         uv1 != 0 ? v9x_d3d_depth_uv1 : 0,
                                         kept) <= 0) {
                    ok = 0;
                }
                kept = 0ul;
            }
            for (k = 0ul; k < 3ul; ++k) {
                v9x_d3d_depth_staging[kept * 3ul + k] = cut[corner[k]];
                if (uv1 != 0) {
                    v9x_d3d_depth_uv1[kept * 6ul + k * 2ul] =
                        cut1[corner[k]].tu;
                    v9x_d3d_depth_uv1[kept * 6ul + k * 2ul + 1ul] =
                        cut1[corner[k]].tv;
                }
            }
            ++kept;
        }
    }
    if (kept != 0ul &&
        v9x_d3d_records_draw(sink, v9x_d3d_depth_staging,
                             uv1 != 0 ? v9x_d3d_depth_uv1 : 0, kept) <= 0) {
        ok = 0;
    }
    return ok;
}

static int v9x_d3d_records_batch(void *user,
                                 const V9X_R3D_VERTEX *vertices,
                                 v9x_u32 triangles)
{
    V9X_D3D_LIST_SINK *sink = (V9X_D3D_LIST_SINK *)user;
    /* The run carries pairs exactly while its context's stages are two
     * (v9x_d3d_dp2_two), and it is drawn under the context it was
     * recorded with. */
    const float *uv1 = sink->uv1 != 0 &&
                       sink->context->stage_two == V9X_D3D_STAGES_TWO
        ? sink->uv1 + (vertices - sink->uv1_base) * 2ul : 0;

    if (v9x_d3d_depth_clipped(sink->context) &&
        !v9x_r3d_depth_inside(vertices, triangles * 3ul)) {
        return v9x_d3d_records_depth(sink, vertices, uv1, triangles);
    }
    return v9x_d3d_records_draw(sink, vertices, uv1, triangles);
}

static DWORD v9x_d3d_draw_primitives_body(
    V9X_D3DHAL_DRAWPRIMITIVESDATA *data);

/*
 * Whether two copies of a context are identical, DWORD by DWORD. The
 * context holds only DWORDs and 32-bit pointers, so there is no padding to
 * compare. There is no C library in the HAL, hence no memcmp.
 *
 * Used to ask whether a DrawPrimitives record's state pairs changed
 * anything: v9x_d3d_apply_state writes nothing but the context and
 * diagnostic counters, so an unchanged context means the pairs were
 * redundant, and a merge could have carried the record in the previous run.
 */
typedef char v9x_d3d_assert_context_dwords[
    sizeof(V9X_D3D_CONTEXT) % sizeof(DWORD) == 0u ? 1 : -1];

static int v9x_d3d_context_same(const V9X_D3D_CONTEXT *a,
                                const V9X_D3D_CONTEXT *b)
{
    const DWORD *left = (const DWORD *)a;
    const DWORD *right = (const DWORD *)b;
    DWORD index;

    for (index = 0ul; index < sizeof(V9X_D3D_CONTEXT) / sizeof(DWORD);
         ++index) {
        if (left[index] != right[index]) {
            return 0;
        }
    }
    return 1;
}

/* Timed as V9X_TIME_D3D_CALLS; the work is in the body. */
DWORD __stdcall V9xD3dDrawPrimitives(
    V9X_D3DHAL_DRAWPRIMITIVESDATA *data)
{
    DWORD started = V9X_TIME_BEGIN();
    DWORD result;

    v9x_win16_sample(V9X_WIN16_SITE_D3D_DRAWPRIMS);
    V9X_DP2_RING_EVENT(V9X_DP2R_DX5_DRAW, 2ul, 0ul);
    v9x_d3d_dp2_flush_pending();
    result = v9x_d3d_draw_primitives_body(data);

    V9X_TIME_END(V9X_TIME_D3D_CALLS, started);
    return result;
}

static DWORD v9x_d3d_draw_primitives_body(
    V9X_D3DHAL_DRAWPRIMITIVESDATA *data)
{
    V9X_FPU_AREA fpu;
    V9X_D3D_CONTEXT *context;
    const V9X_D3D_ENGINE_OPS *ops = v9x_d3d_engine();
    V9X_D3DHAL_DRAWPRIMCOUNTS *counts;
    BYTE *cursor;
    DWORD record;
    /* Static: its record ends (r3d_records.h) are 2 KiB, past the HAL's
     * frame limit, and the Win16 mutex serializes the callbacks. */
    static V9X_R3D_RECORDS run;
    V9X_D3D_LIST_SINK sink;
    v9x_u32 record_run = 0ul;
    v9x_u32 record_run_noop = 0ul;
    v9x_u32 record_triangles;
    /* Static as run is: a whole context, which DDI 9's declaration table
     * took past the frame limit (2,152 bytes). */
    static V9X_D3D_CONTEXT state_before;
    int record_state_noop;
    int record_texture_changed;
    int ok = 0;

    v9x_trace_enter(V9X_TRACE_D3D_DRAWPRIMS,
                    data != 0 ? (DWORD)data->lpvData : 0ul);
    v9x_fpu_save(&fpu);
    context = data != 0 ? v9x_d3d_context_from_handle(data->dwhContext) : 0;
    if (ops != 0 && context != 0 && ops->ready() &&
        data->lpvData != 0) {
        cursor = (BYTE *)data->lpvData;
        sink.ops = ops;
        sink.context = context;
        sink.uv1_base = 0;
        sink.uv1 = 0;
        run.vertices = (V9X_R3D_VERTEX *)v9x_d3d_gather;
        run.capacity = (v9x_u32)V9X_D3D_INDEXED_BATCH;
        run.pending = 0ul;
        run.record_count = 0ul;
        run.batch = v9x_d3d_records_batch;
        run.user = &sink;
        ok = 1;
        for (record = 0ul; record < 64ul; ++record) {
            counts = (V9X_D3DHAL_DRAWPRIMCOUNTS *)cursor;
            cursor += sizeof(*counts);
            /*
             * The state changes, APPLIED. This used to add the pairs' width
             * to the cursor and walk on, which is why 3DMark99 ran an entire
             * benchmark without ever setting a filter: it sends its states
             * here and nowhere else.
             *
             * The pairs are (state, value), the same shape V9X_D3DSTATE has,
             * so one switch serves this and the RenderState callback.
             *
             * THE COUNT IS BOUNDED, and it has to be here: the DDK's data
             * block carries no length, only the wNumVertices == 0 terminator,
             * so wNumStateChanges is the sole thing saying how far to read.
             * It is a WORD, so an unchecked one walks up to half a megabyte
             * of whatever follows the buffer.
             *
             * The old bound was 64 and rejected the record. That was too
             * small - 3DMark99 sends 101 - so it would have thrown the record
             * away even if the pairs had been read, which is a second defect
             * in the same three lines. V9X_D3D_STATE_MAX is the same backstop
             * the RenderState path uses and is ten times the measured
             * maximum; past it the stream cannot be trusted to be a stream,
             * so parsing stops rather than advancing over a length it does
             * not believe.
             */
            if ((DWORD)counts->wNumStateChanges > (DWORD)V9X_D3D_STATE_MAX) {
                if (v9x_hal != 0) {
                    ++v9x_hal->d3d_diagnostics.state_clamped;
                    v9x_hal->d3d_diagnostics.state_clamped_count =
                        (DWORD)counts->wNumStateChanges;
                }
                ok = 0;
                break;
            }
            {
                DWORD change;
                DWORD *pairs = (DWORD *)cursor;

                if (v9x_hal != 0 &&
                    (DWORD)counts->wNumStateChanges >
                        v9x_hal->d3d_diagnostics.state_max_count) {
                    v9x_hal->d3d_diagnostics.state_max_count =
                        (DWORD)counts->wNumStateChanges;
                }
                if (counts->wNumStateChanges != 0u) {
                    state_before = *context;
                }
                for (change = 0ul;
                     change < (DWORD)counts->wNumStateChanges; ++change) {
                    v9x_d3d_apply_state(context, pairs[change * 2ul],
                                        pairs[change * 2ul + 1ul]);
                }
                record_state_noop = 0;
                record_texture_changed = 0;
                if (counts->wNumStateChanges != 0u) {
                    record_state_noop =
                        v9x_d3d_context_same(&state_before, context);
                    record_texture_changed =
                        state_before.texture_handle !=
                        context->texture_handle;
                    if (!record_state_noop && run.pending != 0ul) {
                        V9X_D3D_CONTEXT state_after = *context;
                        /* The sink reads the live context. Draw the old run
                         * before exposing the new record's state to it. */
                        *context = state_before;
                        (void)v9x_r3d_records_flush(&run);
                        *context = state_after;
                    }
                }
            }
            cursor += (DWORD)counts->wNumStateChanges * 2ul * sizeof(DWORD);
            if (counts->wNumVertices == 0u) {
                break;
            }
            cursor = (BYTE *)(((DWORD)cursor + 31ul) & ~31ul);
            if (v9x_hal != 0) {
                v9x_hal->d3d_diagnostics.dp_primtype_seen |=
                    v9x_d3d_type_bit((DWORD)counts->wPrimitiveType);
                v9x_hal->d3d_diagnostics.dp_verttype_seen |=
                    v9x_d3d_type_bit((DWORD)counts->wVertexType);
            }
            /*
             * A record of another shape - lines, points, or a list whose
             * count is not a whole number of triangles - is skipped on its
             * own and counted, and the walk goes on: its length is known
             * from the TLVERTEX stride. Until 2026-10-07 any such record
             * ended the whole call, so the triangles after it were lost as
             * well, and strips were refused outright (a strip lit no pixel
             * of dp_repro's fan-and-strip check on A8U4I5).
             */
            if (counts->wVertexType == V9X_D3DVT_TLVERTEX &&
                counts->wNumVertices <= 192u &&
                !((counts->wPrimitiveType == V9X_D3DPT_TRIANGLELIST &&
                   (counts->wNumVertices % 3u) == 0u) ||
                  ((counts->wPrimitiveType == V9X_D3DPT_TRIANGLEFAN ||
                    counts->wPrimitiveType == V9X_D3DPT_TRIANGLESTRIP) &&
                   counts->wNumVertices >= 3u))) {
                if (v9x_hal != 0) {
                    if (counts->wPrimitiveType != V9X_D3DPT_TRIANGLELIST) {
                        ++v9x_hal->d3d_diagnostics.dp_refused_primtype;
                    } else {
                        ++v9x_hal->d3d_diagnostics.dp_refused_count;
                    }
                    v9x_hal->d3d_diagnostics.dp_refused_vertices_last =
                        (DWORD)counts->wNumVertices;
                }
                cursor += (DWORD)counts->wNumVertices *
                          sizeof(V9X_D3DTLVERTEX);
                continue;
            }
            if (counts->wVertexType != V9X_D3DVT_TLVERTEX ||
                counts->wNumVertices > 192u) {
                /* Which of the four, and whether this buffer had already
                 * drawn - see the note beside dp_primtype_seen. */
                if (v9x_hal != 0) {
                    if (counts->wPrimitiveType != V9X_D3DPT_TRIANGLELIST) {
                        ++v9x_hal->d3d_diagnostics.dp_refused_primtype;
                    } else if (counts->wVertexType != V9X_D3DVT_TLVERTEX) {
                        ++v9x_hal->d3d_diagnostics.dp_refused_verttype;
                    } else {
                        ++v9x_hal->d3d_diagnostics.dp_refused_count;
                    }
                    v9x_hal->d3d_diagnostics.dp_refused_vertices_last =
                        (DWORD)counts->wNumVertices;
                    if (record != 0ul) {
                        ++v9x_hal->d3d_diagnostics.dp_drawn_before_refusal;
                    }
                }
                ok = 0;
                break;
            }
            /*
             * Keep the original state-free and unchanged-context run
             * predictions for comparison with actual list calls. Half-Life
             * arrives as records of about two triangles; these counters
             * measure the opportunity independently of the accumulator.
             */
            record_triangles = counts->wPrimitiveType ==
                                       V9X_D3DPT_TRIANGLELIST
                                   ? (v9x_u32)counts->wNumVertices / 3ul
                                   : (v9x_u32)counts->wNumVertices - 2ul;
            if (v9x_hal != 0) {
                v9x_u32 previous_run = record_run;

                ++v9x_hal->d3d_diagnostics.dp_records;
                v9x_hal->d3d_diagnostics.dp_record_triangles +=
                    record_triangles;
                if (v9x_r3d_record_run_step(
                        &record_run,
                        (v9x_u32)counts->wNumStateChanges,
                        record_triangles,
                        (v9x_u32)V9X_D3D_INDEXED_BATCH)) {
                    ++v9x_hal->d3d_diagnostics.dp_record_runs;
                    if (previous_run != 0ul &&
                        counts->wNumStateChanges != 0u) {
                        ++v9x_hal->d3d_diagnostics.dp_record_state_breaks;
                    }
                }
                /* The same merge if pairs that changed nothing did not
                 * break a run: what comparing state would add. */
                if (counts->wNumStateChanges != 0u) {
                    ++v9x_hal->d3d_diagnostics.dp_state_records;
                    if (record_state_noop) {
                        ++v9x_hal->d3d_diagnostics.dp_state_records_noop;
                    }
                    if (record_texture_changed) {
                        ++v9x_hal->d3d_diagnostics.dp_state_records_texture;
                    }
                }
                if (v9x_r3d_record_run_step(
                        &record_run_noop,
                        record_state_noop
                            ? 0ul
                            : (v9x_u32)counts->wNumStateChanges,
                        record_triangles,
                        (v9x_u32)V9X_D3D_INDEXED_BATCH)) {
                    ++v9x_hal->d3d_diagnostics.dp_record_runs_noop_joined;
                }
            }
            /* Accumulate only inside this call and under one context. */
            if (counts->wPrimitiveType == V9X_D3DPT_TRIANGLEFAN) {
                (void)v9x_r3d_records_append_fan(
                    &run, (const V9X_R3D_VERTEX *)cursor,
                    (v9x_u32)counts->wNumVertices);
            } else if (counts->wPrimitiveType == V9X_D3DPT_TRIANGLESTRIP) {
                /* Odd triangles swap their last two vertices, as the
                 * indexed strips do: culling sees one winding, and flat
                 * shading vertex t. */
                const V9X_R3D_VERTEX *v = (const V9X_R3D_VERTEX *)cursor;
                v9x_u32 t;

                for (t = 0ul; t < record_triangles; ++t) {
                    V9X_R3D_VERTEX triangle[3];

                    triangle[0] = v[t];
                    triangle[1] = v[t + 1ul + (t & 1ul)];
                    triangle[2] = v[t + 2ul - (t & 1ul)];
                    (void)v9x_r3d_records_append_list(&run, triangle, 1ul);
                }
            } else {
                (void)v9x_r3d_records_append_list(
                    &run, (const V9X_R3D_VERTEX *)cursor, record_triangles);
            }
            cursor += (DWORD)counts->wNumVertices *
                      sizeof(V9X_D3DTLVERTEX);
        }
        /* Terminator, bound, clamped state count, and refused shape all
         * leave through here with the pending run drawn. */
        (void)v9x_r3d_records_flush(&run);
        if (record == 64ul) {
            ok = 0;
        }
    }
    if (v9x_hal != 0) {
        ++v9x_hal->d3d_diagnostics.render_primitive_calls;
    }
    /* A record shape this build cannot parse leaves the rest of the buffer
     * undrawn, which is a hole; saying INVALIDPARAMS makes an application
     * stop altogether, which is worse. Counted, not reported. */
    if (!ok && v9x_hal != 0) {
        ++v9x_hal->d3d_diagnostics.batches_engine_refused;
    }
    if (data != 0) {
        data->ddrval = V9X_DD_OK;
    }
    v9x_fpu_restore(&fpu);
    v9x_trace_exit(V9X_TRACE_D3D_DRAWPRIMS, V9X_DD_OK);
    return V9X_DDHAL_DRIVER_HANDLED;
}

/*
 * One indexed primitive, drawn.
 *
 * This was a stub that returned NOTHANDLED, and the callbacks2 table
 * advertised it anyway. intel97 measured the cost: 64,251 calls on the
 * netbook, more than DrawPrimitives and DrawOnePrimitive together, every one
 * declined by a driver that had told the runtime it served them. That is the
 * advertise-then-ignore pattern the TEXTURESYSTEMMEMORY comment in
 * d3d_i9xx.c exists to warn against, in the path an application uses most.
 *
 * The indices are a WORD array choosing from a vertex pool, so the batch is
 * gathered rather than pointed at: the engines take a contiguous triangle
 * list and nothing here may hand them one the application did not build.
 * V9X_D3D_INDEXED_BATCH bounds the scratch, and a long list is flushed in
 * pieces rather than refused - the same reasoning as the state-block clamp.
 *
 * EVERY index is range-checked against dwNumVertices before it is used. That
 * is not defensive style, it is the memory-safety boundary: an index the
 * driver trusts is an arbitrary read at four-byte granularity out of a
 * pointer the runtime supplied.
 */
static DWORD v9x_d3d_draw_one_indexed_primitive_body(
    V9X_D3DHAL_DRAWONEINDEXEDPRIMITIVEDATA *data);

/* Timed as V9X_TIME_D3D_CALLS; the work is in the body. */
DWORD __stdcall V9xD3dDrawOneIndexedPrimitive(
    V9X_D3DHAL_DRAWONEINDEXEDPRIMITIVEDATA *data)
{
    DWORD started = V9X_TIME_BEGIN();
    DWORD result;

    v9x_win16_sample(V9X_WIN16_SITE_D3D_DRAWINDEX);
    V9X_DP2_RING_EVENT(V9X_DP2R_DX5_DRAW, 3ul, 0ul);
    v9x_d3d_dp2_flush_pending();
    result = v9x_d3d_draw_one_indexed_primitive_body(data);

    V9X_TIME_END(V9X_TIME_D3D_CALLS, started);
    return result;
}

static DWORD v9x_d3d_draw_one_indexed_primitive_body(
    V9X_D3DHAL_DRAWONEINDEXEDPRIMITIVEDATA *data)
{
    V9X_FPU_AREA fpu;
    V9X_D3D_CONTEXT *context;
    const V9X_D3D_ENGINE_OPS *ops = v9x_d3d_engine();
    V9X_D3DTLVERTEX *batch = v9x_d3d_gather;
    const V9X_D3DTLVERTEX *pool;
    DWORD triangles = 0ul;
    DWORD index;
    int ok = 0;
    int served = 0;
    int bad_index = 0;
    /* The engine's answer for the whole call, or -1 to expand it. */
    int whole = -1;

    v9x_trace_enter(V9X_TRACE_D3D_DRAWONEINDEXED,
                    data != 0
                        ? ((data->PrimitiveType << 16) |
                           (data->dwNumIndices & 0xfffful))
                        : 0ul);
    v9x_fpu_save(&fpu);
    context = data != 0 ? v9x_d3d_context_from_handle(data->dwhContext) : 0;
    if (v9x_hal != 0) {
        ++v9x_hal->d3d_diagnostics.indexed_calls;
        if (data != 0) {
            v9x_hal->d3d_diagnostics.indexed_primtype_seen |=
                v9x_d3d_type_bit(data->PrimitiveType);
            v9x_hal->d3d_diagnostics.indexed_vertextype_seen |=
                v9x_d3d_type_bit(data->VertexType);
        }
    }

    if (ops != 0 && context != 0 && ops->ready() && data != 0 &&
        (data->PrimitiveType == V9X_D3DPT_TRIANGLELIST ||
         data->PrimitiveType == V9X_D3DPT_TRIANGLESTRIP) &&
        data->VertexType == V9X_D3DVT_TLVERTEX &&
        data->lpvVertices != 0 && data->lpwIndices != 0 &&
        data->dwNumVertices != 0ul && data->dwNumIndices >= 3ul &&
        (data->PrimitiveType == V9X_D3DPT_TRIANGLESTRIP ||
         (data->dwNumIndices % 3ul) == 0ul)) {
        /*
         * A strip, as well as a list.
         *
         * The ViRGE guest measured every one of 44,952 refusals as the
         * primitive type, with IndexedPrimTypeSeen 0x30 - lists and strips
         * and nothing else. So this one type is the whole of what was being
         * turned away, and the vertex type, the pointers and the index count
         * never refused a single call.
         *
         * A strip of N indices is N-2 triangles sharing edges, and its
         * winding alternates: the odd triangle takes its last two vertices
         * swapped. The swap is what gives the whole strip one winding, which
         * the core's back-face culling depends on (v9x_d3d_triangle_culled),
         * and leaves vertex i first, the one flat shading takes.
         */
        DWORD step = data->PrimitiveType == V9X_D3DPT_TRIANGLESTRIP
                         ? 1ul : 3ul;

        pool = (const V9X_D3DTLVERTEX *)data->lpvVertices;
        ok = 1;
        served = 1;
        /* An engine that takes the indices whole gets the call first; the
         * expansion below is for one that declines it, or has no entry.
         * Table fog rewrites each vertex, so it stays on the expansion. */
        if (v9x_d3d_takes_indexed(ops)) {
            if (v9x_d3d_rewrites_vertices(context)) {
                ++v9x_hal->d3d_diagnostics.indexed_decline[
                    V9X_D3D_INDEXED_DECLINE_FOG];
            } else {
                whole = v9x_d3d_draw_indexed_engine(ops, context, data);
                if (whole >= 0) {
                    ok = whole;
                }
            }
        }
        for (index = 0ul; whole < 0 && index + 2ul < data->dwNumIndices;
             index += step) {
            DWORD swap = step == 1ul ? index & 1ul : 0ul;
            DWORD first = (DWORD)data->lpwIndices[index];
            DWORD second = (DWORD)data->lpwIndices[index + 1ul + swap];
            DWORD third = (DWORD)data->lpwIndices[index + 2ul - swap];

            if (first >= data->dwNumVertices ||
                second >= data->dwNumVertices ||
                third >= data->dwNumVertices) {
                if (v9x_hal != 0) {
                    ++v9x_hal->d3d_diagnostics.indexed_refused_index;
                }
                /* The one failure that IS the call's description. */
                bad_index = 1;
                ok = 0;
                break;
            }
            batch[triangles * 3ul] = pool[first];
            batch[triangles * 3ul + 1ul] = pool[second];
            batch[triangles * 3ul + 2ul] = pool[third];
            ++triangles;

            if (triangles == (DWORD)V9X_D3D_INDEXED_BATCH) {
                if (!v9x_d3d_draw_list(ops, context, batch, triangles)) {
                    ok = 0;
                    break;
                }
                if (v9x_hal != 0) {
                    v9x_hal->d3d_diagnostics.indexed_triangles += triangles;
                }
                triangles = 0ul;
            }
        }
        if (ok && triangles != 0ul) {
            if (!v9x_d3d_draw_list(ops, context, batch, triangles)) {
                ok = 0;
            } else if (v9x_hal != 0) {
                v9x_hal->d3d_diagnostics.indexed_triangles += triangles;
            }
        }
    } else if (v9x_hal != 0) {
        /*
         * A shape this build does not serve, split by WHICH condition failed.
         * The aggregate stays for continuity with the captures that have only
         * it; the four below say what to implement next, which the aggregate
         * could not.
         */
        ++v9x_hal->d3d_diagnostics.indexed_refused_shape;
        if (data != 0) {
            if (data->PrimitiveType != V9X_D3DPT_TRIANGLELIST &&
                data->PrimitiveType != V9X_D3DPT_TRIANGLESTRIP) {
                ++v9x_hal->d3d_diagnostics.indexed_refused_primtype;
            } else if (data->VertexType != V9X_D3DVT_TLVERTEX) {
                ++v9x_hal->d3d_diagnostics.indexed_refused_vertextype;
            } else if (data->lpvVertices == 0 || data->lpwIndices == 0 ||
                       data->dwNumVertices == 0ul) {
                ++v9x_hal->d3d_diagnostics.indexed_refused_null;
            } else if (data->dwNumIndices < 3ul ||
                       (data->dwNumIndices % 3ul) != 0ul) {
                ++v9x_hal->d3d_diagnostics.indexed_refused_count;
            }
        }
    }

    if (ok && v9x_hal != 0) {
        ++v9x_hal->d3d_diagnostics.indexed_drawn;
    }

    /*
     * A SHAPE THIS BUILD DOES NOT SERVE IS DECLINED, NOT FAILED.
     *
     * The stub this replaced returned DRIVER_NOTHANDLED, which tells the
     * runtime to do the work itself. Answering HANDLED with an error instead
     * says the call was mine and it went wrong, and an application that
     * believes that stops: Final Reality put up "DrawPrimitive
     * DDERR_INVALIDPARAMS" and quit on the first fan it sent, against a
     * native S3 driver rendering the same scene beside it.
     *
     * So the distinction is between cannot and failed. A shape outside this
     * path's repertoire is handed back untouched. A supported shape whose
     * draw genuinely failed keeps the error, because that IS this driver's
     * fault and hiding it would make a dropped frame look like a declined
     * one.
     */
    if (!served) {
        v9x_fpu_restore(&fpu);
        v9x_trace_exit(V9X_TRACE_D3D_DRAWONEINDEXED, 0ul);
        return V9X_DDHAL_DRIVER_NOTHANDLED;
    }
    if (!ok && !bad_index && v9x_hal != 0) {
        ++v9x_hal->d3d_diagnostics.batches_engine_refused;
    }
    if (data != 0) {
        data->ddrval = bad_index ? 0x80070057ul : V9X_DD_OK;
    }
    v9x_fpu_restore(&fpu);
    v9x_trace_exit(V9X_TRACE_D3D_DRAWONEINDEXED,
                   bad_index ? 0x80070057ul : V9X_DD_OK);
    return V9X_DDHAL_DRIVER_HANDLED;
}


/*
 * DrawPrimitives2, the DirectX 6 driver interface (DDI 6).
 *
 * Served only when the 16-bit side stamps V9X_DD_ENGINE_CAP_D3D_DP2, from
 * [Velocity9x] Direct3DDdi=6: a runtime that finds this entry sends every
 * Direct3D application through it, so it replaces the DX5 paths above
 * rather than adding to them, and stays off until it has been measured on
 * each family (include\velocity9x\engine_abi.h).
 *
 * It is a front end on the same machinery, not a new draw path. The command
 * stream is walked by d3d_dp2.c, which checks every length and index; render
 * states go through v9x_d3d_apply_state exactly as the DX5 RenderState and
 * DrawPrimitives pairs do; and the triangles go into the same record run,
 * clipper, culling and engine batch as DrawPrimitives. Texture stage 0 is
 * re-expressed as the DX5 fields, because that is what every engine reads.
 *
 * The vertices are D3DTLVERTEX and nothing else: the extended caps report
 * dwFVFCaps zero, which d3dhal.h defines as "TLVERTEX only", so the runtime
 * converts any other format before it gets here. A call that arrives with
 * another format anyway is refused whole and counted rather than read at a
 * stride the engines do not take.
 */
static const V9X_D3D_ENGINE_OPS *v9x_d3d_publish_engine(void);

/* Whether cube maps are claimed: on an engine that runs pixel shaders,
 * which is the one that places cubes whole and samples them (step 5c). */
static int v9x_d3d_cubes_claimed(void)
{
    const V9X_D3D_ENGINE_OPS *ops = v9x_d3d_publish_engine();

    return ops != 0 && ops->draw_shader != 0 &&
           (ops->limits == 0 || ops->limits->cube_textures_off == 0ul ||
            (ops->limits->cube_textures_off == V9X_D3D_CUBES_WITH_DDI8 &&
             (v9x_hal->engine.engine_caps & V9X_DD_ENGINE_CAP_D3D_DDI8) !=
                 0ul));
}

/* The least D3DFORMAT that is a FourCC (DXT1 and the like): the numbered
 * formats all sit below it. */
#define V9X_D3D_FOURCC_FIRST 0x00000100ul

/* Whether volumes are offered (slice 5f5): to a DDI 9 object, on an
 * engine whose dx9_features say it places and samples them. */
static int v9x_d3d_volumes_claimed(void)
{
    const V9X_D3D_ENGINE_OPS *ops = v9x_d3d_publish_engine();

    return ops != 0 && ops->limits != 0 &&
           (ops->limits->dx9_features & V9X_D3D_DX9_VOLUME) != 0ul &&
           v9x_d3d_ddi9_for_object();
}

/* Whether DDI 6 may be offered at all: the 16-bit side's policy bit, a
 * Direct3D engine, and one to publish. Cheap; read on hot paths. */
static int v9x_d3d_dp2_available(void)
{
    return v9x_hal != 0 &&
           (v9x_hal->engine.engine_caps & V9X_DD_ENGINE_CAP_D3D) != 0ul &&
           (v9x_hal->engine.engine_caps & V9X_DD_ENGINE_CAP_D3D_DP2) != 0ul &&
           v9x_d3d_publish_engine() != 0;
}

/*
 * Whether the calling process gets DDI 6 (docs\plans\ddi6-drawprimitives2.md,
 * Part B). Asked only while the runtime negotiates - GetDriverInfo and the
 * publish. The program's name and its INI entry are read once a process
 * (v9x_d3d_program_here), never here: these queries come right after a mode
 * change too, where asking KERNEL32 froze Max Payne. The answer itself
 * cannot be cached in a static: this DLL's data is shared by every
 * DirectDraw process
 * (docs\issues\2026-10-06-hal-statics-shared-across-processes.md).
 *
 * In order: [Velocity9x.Direct3DDdi] <program>.EXE=5, =6 or =7 decides for
 * that program; otherwise every program gets DrawPrimitives2 (DDI 6 or
 * 7), because the Direct3D 8 runtime has no hardware device without it
 * and a program may open DirectDraw before it loads D3D8.DLL. The
 * program is named by its file name alone, as SYSTEM.INI keys are, with no
 * path.
 *
 * On an engine that runs T&L (tnl_available, Haswell) or has DDI 8, every
 * DrawPrimitives2 answer below is DDI 7 (docs\plans\hardware-tnl.md step 5),
 * and =7 is DDI 6 elsewhere. Default since its gate passed, as the plan's decision 1
 * says: V9XD32 T1-T17, 3DMark 2000 and 3DMark 2001 SE at DDI 7 on the 4570
 * (docs\decisions\2026-10-26-haswell-ddi7-step5-first-light.md). A program
 * listed =6 keeps DDI 6.
 *
 * On an engine with DDI 8 (V9X_DD_ENGINE_CAP_D3D_DDI8, Haswell), a program
 * that has loaded D3D8.DLL or D3D9.DLL gets DDI 8; =7 keeps it at DDI 7,
 * and =8 gives DDI 8 to a program that loads neither
 * (docs\plans\haswell-ddi8-pixel-shaders.md step 2). On an engine that
 * serves DDI 9 (V9X_D3D_ENGINE_OPS.ddi9), =8 also keeps a DirectX 9
 * program at DDI 8 (v9x_d3d_ddi9_for_object).
 */
/* This process's entry in [Velocity9x.Direct3DDdi] of SYSTEM.INI, by the
 * file name of its executable; 0 when it has none. */
static UINT v9x_d3d_ddi_listed(void)
{
    const V9X_D3D_PROGRAM *program = v9x_d3d_program_here();

    return program != 0 ? program->listed : 0u;
}

/* Whether this process has loaded a Direct3D 8 or 9 runtime. Once seen it
 * stays so, and KERNEL32 is not asked again. */
static int v9x_d3d_runtime8_loaded(void)
{
    V9X_D3D_PROGRAM *program = v9x_d3d_program_here();
    int loaded;

    if (program != 0 && program->runtime8) {
        return 1;
    }
    loaded = GetModuleHandleA("D3D8.DLL") != 0 ||
             GetModuleHandleA("D3D9.DLL") != 0;
    if (loaded && program != 0) {
        program->runtime8 = 1;
    }
    return loaded;
}

static int v9x_d3d_dp2_for_process(void)
{
    const V9X_D3D_ENGINE_OPS *engine;
    UINT listed;
    int dp2;
    int ddi8;

    if (!v9x_d3d_dp2_available()) {
        return 0;
    }
    engine = v9x_d3d_publish_engine();
    dp2 = engine != 0 && engine->tnl_available != 0 &&
                  engine->tnl_available()
              ? V9X_D3D_DDI7 : V9X_D3D_DDI6;
    /* DDI 8 where the 16-bit side stamped it, which is also where it set
     * DDHALINFO_GETDRIVERINFO2 (dd16.c): over DDI 7 on an engine that runs
     * T&L (Haswell), or over DDI 6 on one that runs pixel shaders and no
     * T&L (Gen3, docs\plans\gen3-ps11-pixel-shaders.md 5f). DDI 8's vertex
     * processing is the runtime's either way (ddi8-on-win9x.md section 4:
     * no HWTRANSFORMANDLIGHT), so a DDI 8 object takes from DDI 7 only
     * DRAWPRIMITIVES2EX and the Misc2 callbacks, which every DrawPrimitives2
     * engine here serves; the T&L device is not offered
     * (V9X_D3D_TNL_DEVICE_OFFERED). Also over DDI 6 on an engine that
     * samples DXT and has neither (the FX 5200, docs\decisions\2026-12-07-
     * nv34-direct3d-hal.md): Direct3D 8 lists DXT only from DDI 8's
     * format list (v9x_d3d_formats8), and answered NOTAVAILABLE at DDI 6
     * (M-28DFMK, boot 42). */
    ddi8 = (dp2 == V9X_D3D_DDI7 ||
            (engine != 0 && engine->draw_shader != 0) ||
            (engine != 0 && engine->limits != 0 &&
             engine->limits->dxt_textures != 0ul)) &&
                   (v9x_hal->engine.engine_caps &
                    V9X_DD_ENGINE_CAP_D3D_DDI8) != 0ul
               ? V9X_D3D_DDI8 : dp2;
    /*
     * Every engine that can be raised to DDI 8 starts at DDI 7, with or
     * without T&L. The DirectDraw object is shared and its level is latched
     * by whichever process makes it (v9x_d3d_ddi_for_object); Misc2, and
     * with it CreateSurfaceEx, is answered only at DDI 7 or above, and only
     * then. At DDI 6 an object made by a program that is not a Direct3D 8
     * one had no CreateSurfaceEx; a Direct3D 8 or 9 program then reused it,
     * GetDriverInfo2 raised it to DDI 8, and its contexts named every
     * texture by a handle never announced. Found by sdz on the HD 4000 with
     * Explorer's HTML desktop holding the object (GitHub PR 70); the same on
     * the GMA 950 with V9XDDHLD holding it (docs\issues\2026-12-17-
     * ddi8-over-a-ddi6-object-untextured.md).
     *
     * DDI 7 adds only DRAWPRIMITIVES2EX and the Misc2 callbacks to DDI 6
     * (v9x_d3d_apply_ddi_level); the T&L device is offered nowhere
     * (V9X_D3D_TNL_DEVICE_OFFERED) and a context gets a T&L block only
     * where tnl_available says so. Answering Misc2 to a DDI 6 object
     * instead is not an option: the runtime then names the target by LCL
     * while the context reads a wrapper (V9XD32 /ddi6 T16, boot 92).
     * =6 still keeps a program at DDI 6.
     */
    if (dp2 == V9X_D3D_DDI6 && ddi8 == V9X_D3D_DDI8) {
        dp2 = V9X_D3D_DDI7;
    }
    listed = v9x_d3d_ddi_listed();
    if (listed == 5u) {
        return V9X_D3D_DDI5;
    }
    if (listed == 6u) {
        return V9X_D3D_DDI6;
    }
    if (listed == 7u) {
        return dp2;
    }
    if (listed == 8u) {
        return ddi8;
    }
    /* A DirectX 8 or 9 program gets DDI 8 where there is one; elsewhere
     * the rules below, unchanged. */
    if (ddi8 == V9X_D3D_DDI8 && v9x_d3d_runtime8_loaded()) {
        return V9X_D3D_DDI8;
    }
    /* Every other program gets DrawPrimitives2, on every engine that
     * serves it. It used to go only to a program that had loaded D3D8.DLL
     * when its object was made (and to every program on an engine with two
     * texture stages, "DDI 6 for all on R128", Michael 2026-10-24). But
     * dxdiag and 3DMark 2001 SE open DirectDraw before they load D3D8.DLL:
     * their object was latched at DDI 5, and Direct3D 8 then had no
     * hardware device ("DDI Version: 5", "Direct3D 8 is not available";
     * the X1300 and GitHub issue 28's Ironlake,
     * docs\issues\2026-12-10-dx8-unavailable-when-ddraw-precedes-d3d8.md).
     * DDI 6 for every program (Michael, 2026-12-10), at the price of the
     * DrawPrimitives2 path's per-triangle cost for DX5-era programs on
     * single-stage engines. A program listed =5 above still gets DDI 5. */
    return dp2;
}

/*
 * The DDI level of the driver object DirectDraw is describing (V9X_D3D_DDI*),
 * -1 until the first object is made. A static on purpose:
 * every section of this DLL is shared, and the object is shared too.
 *
 * Windows 98 SE's DDRAW.DLL (4.07.00.0700) asks for GUID_D3DCallbacks3 only
 * while it makes a driver object (RVA 1B9B5, in the routine called at RVA
 * 1BDAE when there is no object to reset), and stores the answer at
 * DDRAWI_DIRECTDRAW_GBL+638h. It asks for GUID_D3DExtendedCaps again on
 * every reset, from whatever process causes it (RVA 1C316), and if the
 * object holds a DrawPrimitives2 callback (+638h, +14h) refuses an answer
 * shorter than 54h bytes (RVA 1C37B). A refused reset has already freed the
 * object's heaps (RVA 1BF12); DirectDraw then faults freeing them again and
 * leaves a dead program's DirectDraw object on its list for the next
 * program to reuse
 * (docs\issues\2026-10-25-next-program-crashes-after-one-dies-holding-
 * surfaces.md). DDHELP restores the mode after a program dies, and DDHELP
 * gets DDI 5 from v9x_d3d_dp2_for_process, so the level is decided once,
 * by the process the object is made for, and every later answer uses it.
 */
static int v9x_d3d_object_ddi6 = -1;

static int v9x_d3d_ddi_for_object(void)
{
    if (v9x_d3d_object_ddi6 < 0) {
        return v9x_d3d_dp2_for_process();
    }
    return v9x_d3d_dp2_available() ? v9x_d3d_object_ddi6 : V9X_D3D_DDI5;
}

/*
 * Whether the DDI 8 object is answered at DDI 9 (step 1 of
 * docs\plans\directx9c-shader-model-3.md): its runtime announced DirectX
 * 9 in GetDriverInfo2's DXVERSION (902h, docs\decisions\2026-10-29-
 * haswell-ddi8-step2.md), the engine serves DDI 9, and the program is not
 * listed =8. Decided at that DXVERSION, which every runtime sends before
 * it asks for caps, and cleared whenever the object's level is decided
 * again. Shared, as the level is: the object is.
 */
static int v9x_d3d_object_ddi9;

static int v9x_d3d_ddi9_for_object(void)
{
    return v9x_d3d_object_ddi9 != 0 &&
           v9x_d3d_ddi_for_object() == V9X_D3D_DDI8;
}

/* Whether any draw of the object can read a placed buffer where it is:
 * the in-place paths are DDI 8's; an older object's draws are all the
 * CPU's to read (d3d_vbres.c places its buffers by this). */
int v9x_d3d_buffers_in_place(void)
{
    return v9x_d3d_ddi_for_object() == V9X_D3D_DDI8;
}

static int v9x_d3d_ddi9_decide(DWORD dx_version)
{
    const V9X_D3D_ENGINE_OPS *engine = v9x_d3d_publish_engine();

    return engine != 0 && engine->ddi9 != 0ul &&
           dx_version >= V9X_DD_RUNTIME_VERSION_DX9 &&
           v9x_d3d_ddi_listed() != 8u;
}

/* Whether the capture diagnostic is asked for (engine_abi.h). */
static int v9x_d3d_dp2_capture_armed(void)
{
    return v9x_d3d_dp2_available() &&
           (v9x_hal->engine.engine_caps & V9X_DD_ENGINE_CAP_DP2_CAPTURE) !=
               0ul;
}

/*
 * The parts of the published description that follow the DDI level: the
 * DrawPrimitives2 device cap, and the line caps. Applied when the tables
 * are published and again on every GetDriverInfo, because the level is
 * decided per process and the shared block is every process's.
 *
 * Lines and points are drawn only on the DDI 6 path, as triangles
 * (v9x_dp2_line_quad), so a DDI 6 process is told its line caps are its
 * triangle caps and D3DDD_LINECAPS is set; any other process gets the
 * empty line caps every engine publishes, because the DX5 entry points
 * still refuse lines.
 */
/*
 * DDI 7's cube maps and bump formats (2026-12-19), on an engine that runs
 * pixel shaders, where its stages draw them (v9x_d3d_ddi7_fixed): the
 * cube bits in the triangle caps, and the texture list with V8U8 and the
 * engine's luminance bump formats after the engine's own five. Another
 * process is told the engine's list as before. The list is the DLL's, not
 * the shared block's, whose five DDI 8 reads (v9x_d3d_formats8).
 */
#define V9X_D3D_DDPF_BUMPLUMINANCE 0x00040000ul
/* The combines v9x_d3d_ps_fixed writes besides those the caps always
 * claim: MODULATE2X and 4X, ADD, ADDSIGNED and 2X, SUBTRACT, ADDSMOOTH,
 * the four alpha blends and BLENDTEXTUREALPHAPM, and the four
 * MODULATE..ADD mixes (D3DTEXOPCAPS 10h-8000h, 20000h-100000h; not
 * PREMODULATE). */
#define V9X_D3D_TEXOPCAPS_DDI7_PROGRAM 0x001efff0ul
#define V9X_D3D_DDPF_BUMPDUDV      0x00080000ul
#define V9X_D3D_FORMATS7           12ul

static V9X_DDSURFACEDESC v9x_d3d_formats7[V9X_D3D_FORMATS7];

static void v9x_d3d_ddi7_bump_format(DWORD at, DWORD flags, DWORD bits,
                                     DWORD du, DWORD dv, DWORD luminance)
{
    V9X_DDSURFACEDESC *desc = &v9x_d3d_formats7[at];
    BYTE *bytes = (BYTE *)desc;
    DWORD i;

    for (i = 0ul; i < sizeof(*desc); ++i) {
        bytes[i] = 0u;
    }
    *desc = v9x_hal->texture_formats[0];
    desc->ddpfPixelFormat.dwFlags = flags;
    desc->ddpfPixelFormat.dwFourCC = 0ul;
    desc->ddpfPixelFormat.dwRGBBitCount = bits;
    desc->ddpfPixelFormat.dwRBitMask = du;
    desc->ddpfPixelFormat.dwGBitMask = dv;
    desc->ddpfPixelFormat.dwBBitMask = luminance;
    desc->ddpfPixelFormat.dwRGBAlphaBitMask = 0ul;
}

#define V9X_D3D_DDPF_FOURCC        0x00000004ul

static void v9x_d3d_ddi7_dxt_format(DWORD at, DWORD fourcc)
{
    V9X_DDSURFACEDESC *desc = &v9x_d3d_formats7[at];

    *desc = v9x_hal->texture_formats[0];
    desc->ddpfPixelFormat.dwFlags = V9X_D3D_DDPF_FOURCC;
    desc->ddpfPixelFormat.dwFourCC = fourcc;
    desc->ddpfPixelFormat.dwRGBBitCount = 0ul;
    desc->ddpfPixelFormat.dwRBitMask = 0ul;
    desc->ddpfPixelFormat.dwGBitMask = 0ul;
    desc->ddpfPixelFormat.dwBBitMask = 0ul;
    desc->ddpfPixelFormat.dwRGBAlphaBitMask = 0ul;
}

static void v9x_d3d_ddi7_formats(int ddi7)
{
    const V9X_D3D_ENGINE_OPS *ops = v9x_d3d_publish_engine();
    V9X_D3DPRIMCAPS *tri = &v9x_hal->d3d_global.hwCaps.dpcTriCaps;
    DWORD count;
    DWORD i;

    tri->dwTextureCaps &= ~(V9X_D3DPTEXTURECAPS_CUBEMAP |
                            V9X_D3DPTEXTURECAPS_MIPCUBEMAP |
                            V9X_D3DPTEXTURECAPS_CUBEMAP_POW2);
    v9x_hal->d3d_global.lpTextureFormats = (void *)&v9x_hal->texture_formats[0];
    if (v9x_hal->d3d_global.dwNumTextureFormats > 5ul) {
        v9x_hal->d3d_global.dwNumTextureFormats = 5ul;
    }
    if (!ddi7 || ops == 0 || ops->limits == 0) {
        return;
    }
    count = v9x_hal->d3d_global.dwNumTextureFormats;
    for (i = 0ul; i < count; ++i) {
        v9x_d3d_formats7[i] = v9x_hal->texture_formats[i];
    }
    /* DXT1, 3 and 5 where the 16-bit side lists them as FourCC codes
     * (dd16.c, Haswell alone) and the engine places and samples them. */
    if (ops->limits->dxt_textures != 0ul &&
        v9x_hal->engine.engine_type == V9X_DD_ENGINE_TYPE_INTEL_GEN75) {
        v9x_d3d_ddi7_dxt_format(count++, V9X_D3DFMT_DXT1);
        v9x_d3d_ddi7_dxt_format(count++, V9X_D3DFMT_DXT3);
        v9x_d3d_ddi7_dxt_format(count++, V9X_D3DFMT_DXT5);
    }
    if (ops->draw_shader == 0 || ops->limits->texture_stages < 2ul) {
        v9x_hal->d3d_global.lpTextureFormats = (void *)&v9x_d3d_formats7[0];
        v9x_hal->d3d_global.dwNumTextureFormats = count;
        return;
    }
    if (v9x_d3d_cubes_claimed()) {
        tri->dwTextureCaps |= V9X_D3DPTEXTURECAPS_CUBEMAP |
                              V9X_D3DPTEXTURECAPS_MIPCUBEMAP |
                              V9X_D3DPTEXTURECAPS_CUBEMAP_POW2;
    }
    v9x_d3d_ddi7_bump_format(count++, V9X_D3D_DDPF_BUMPDUDV, 16ul,
                             0x000000fful, 0x0000ff00ul, 0ul);
    if ((ops->limits->bump_luminance & V9X_D3D_BUMP_LUM_L6V5U5) != 0ul) {
        v9x_d3d_ddi7_bump_format(count++, V9X_D3D_DDPF_BUMPDUDV |
                                              V9X_D3D_DDPF_BUMPLUMINANCE,
                                 16ul, 0x0000001ful, 0x000003e0ul,
                                 0x0000fc00ul);
    }
    if ((ops->limits->bump_luminance & V9X_D3D_BUMP_LUM_X8L8V8U8) != 0ul) {
        v9x_d3d_ddi7_bump_format(count++, V9X_D3D_DDPF_BUMPDUDV |
                                              V9X_D3D_DDPF_BUMPLUMINANCE,
                                 32ul, 0x000000fful, 0x0000ff00ul,
                                 0x00ff0000ul);
    }
    v9x_hal->d3d_global.lpTextureFormats = (void *)&v9x_d3d_formats7[0];
    v9x_hal->d3d_global.dwNumTextureFormats = count;
}

/*
 * Whether the T&L device is offered: at DDI 7 or above, and only on an
 * engine whose vertex stage runs it (tnl_available). Sandy Bridge and Ivy
 * Bridge are raised to DDI 7 for CreateSurfaceEx alone
 * (v9x_d3d_dp2_for_process); offered there, the HD 4000's T&L device drew
 * every triangle black (V9XD32 T18 and T25, 2026-12-27).
 */
static int v9x_d3d_tnl_offered(int ddi)
{
    const V9X_D3D_ENGINE_OPS *engine = v9x_d3d_publish_engine();

    return V9X_D3D_TNL_DEVICE_OFFERED && ddi >= V9X_D3D_DDI7 &&
           engine != 0 && engine->tnl_available != 0 &&
           engine->tnl_available();
}

static void v9x_d3d_apply_ddi_level(int ddi6)
{
    V9X_D3DPRIMCAPS *lines;
    BYTE *bytes;
    DWORD i;

    if (v9x_hal == 0) {
        return;
    }
    /* DDI 7 adds DRAWPRIMITIVES2EX to DDI 6, and goes with the
     * Miscellaneous2 callbacks (V9xHalGetDriverInfo). It is offered only
     * on an engine that runs T&L (v9x_d3d_dp2_for_process), so it can
     * carry the T&L device too (hardware T&L step 6) - once that device
     * beats the runtime's own transform (V9X_D3D_TNL_DEVICE_OFFERED). */
    v9x_d3d_ddi7_formats(ddi6 >= V9X_D3D_DDI7);
    if (ddi6 >= V9X_D3D_DDI7) {
        v9x_hal->d3d_global.hwCaps.dwDevCaps |=
            V9X_D3DDEVCAPS_DRAWPRIMITIVES2EX;
        if (v9x_d3d_tnl_offered(ddi6)) {
            v9x_hal->d3d_global.hwCaps.dwDevCaps |=
                V9X_D3DDEVCAPS_HWTRANSFORMANDLIGHT;
        } else {
            v9x_hal->d3d_global.hwCaps.dwDevCaps &=
                ~V9X_D3DDEVCAPS_HWTRANSFORMANDLIGHT;
        }
    } else {
        v9x_hal->d3d_global.hwCaps.dwDevCaps &=
            ~(V9X_D3DDEVCAPS_DRAWPRIMITIVES2EX |
              V9X_D3DDEVCAPS_HWTRANSFORMANDLIGHT);
    }
    lines = &v9x_hal->d3d_global.hwCaps.dpcLineCaps;
    if (ddi6) {
        /* The DX6 filter bits beside each engine's DX5 words. A DX6 or DX7
         * program reads MINF, MAGF and MIPF, not the DX5 words: told none,
         * 3DMark 2000 point-sampled every texture on the HD 4600 at DDI 7
         * (FilterMagSeen 0x2, NEAREST alone, the 4570 boot 169) and its sky
         * drew in 16-pixel blocks. The same derivation DDI 8 publishes
         * (v9x_d3d_caps8_filter), so no engine claims a filter it lacks. */
        v9x_hal->d3d_global.hwCaps.dpcTriCaps.dwTextureFilterCaps =
            v9x_d3d_caps8_filter(
                v9x_hal->d3d_global.hwCaps.dpcTriCaps.dwTextureFilterCaps);
        v9x_hal->d3d_global.hwCaps.dwDevCaps |= V9X_D3DDEVCAPS_DRAWPRIMITIVES2;
        *lines = v9x_hal->d3d_global.hwCaps.dpcTriCaps;
        v9x_hal->d3d_global.hwCaps.dwFlags |= V9X_D3DDD_LINECAPS;
    } else {
        /* D3DDEVCAPS_DRAWPRIMITIVES2 is left as it is: the runtime sets it
         * itself for a driver without DDI 6 (it emulates DrawPrimitives2
         * over the DX5 callbacks), and clearing it, as this did from
         * 2026-10-06, changed what DX5 to DX7 programs were told: the
         * ViRGE's V9XDD.INI read D3DDevice2HwDevCaps 0x0651 instead of the
         * 0x2651 every earlier build reported (2026-10-07). */
        bytes = (BYTE *)lines;
        for (i = 0ul; i < sizeof(*lines); ++i) {
            bytes[i] = 0u;
        }
        lines->dwSize = sizeof(*lines);
        v9x_hal->d3d_global.hwCaps.dwFlags &= ~V9X_D3DDD_LINECAPS;
    }
}

/* The pending run's snapshot and its drawing; see v9x_d3d_dp2_run. */
static V9X_D3D_CONTEXT v9x_d3d_dp2_snapshot;
static int v9x_d3d_dp2_snapshot_valid;
static void v9x_d3d_dp2_draw_run(void);

/* What the walker's callbacks need, behind its void pointer. */
typedef struct v9x_d3d_dp2_user {
    V9X_D3D_CONTEXT *context;
    V9X_R3D_RECORDS *run;
    DWORD *rstates;
    /* The call's vertex format, or null when it is D3DTLVERTEX and the
     * pool's vertices are used as they are. */
    const V9X_DP2_FVF *fvf;
    /* The call's vertex format whatever it is, for stage 1's pairs. */
    const V9X_DP2_FVF *layout;
    /* Non-zero when the engine draws two stages (limits->texture_stages):
     * only then are stage 1's states kept and its pairs recorded. */
    int two_stages;
    /* The engine the call draws on. */
    const V9X_D3D_ENGINE_OPS *ops;
    /* Hardware T&L step 6: the call's untransformed vertex format, when
     * its vertices are object-space and the context has a T&L block; null
     * for pre-transformed vertices. */
    const V9X_D3D_TNL_LAYOUT *tnl_layout;
    /* DDI 8: the sink the walk is using, which a stream draw draws
     * through too, and the call's own vertices (SETSTREAMSOURCEUM's
     * stream) with the call's vertex count; null when it has none. */
    const V9X_DP2_SINK *sink;
    const BYTE *call_vertices;
    DWORD call_vertex_count;
} V9X_D3D_DP2_USER;

/* The T&L batch (V9X_D3D_TNL_BLOCK, below): whether a context's holds
 * triangles, and its draw, which v9x_d3d_dp2_draw_run calls. */
static int v9x_d3d_tnl_pending(const V9X_D3D_CONTEXT *context);
static void v9x_d3d_tnl_flush(V9X_D3D_CONTEXT *context);

/* A DDI 7 texture handle as a texture record (the DDI 7 block below). */
static DWORD v9x_d3d_ddi7_texture(V9X_D3D_CONTEXT *context, DWORD handle);

/*
 * After a state change: if the context moved and triangles are pending,
 * draw them under the state they were recorded with. The same rule as the
 * DX5 DrawPrimitives records, and for the same reason - the batch sink reads
 * the live context.
 */
/*
 * A state is about to change. If triangles are pending and no snapshot is
 * held yet, the state they were recorded under is kept, and which state
 * opened the group is noted for the diagnostics.
 */
static void v9x_d3d_dp2_note_state(V9X_D3D_DP2_USER *user, DWORD stage,
                                   DWORD state)
{
    if ((user->run->pending == 0ul &&
         !v9x_d3d_tnl_pending(user->context)) ||
        v9x_d3d_dp2_snapshot_valid) {
        return;
    }
    v9x_d3d_dp2_snapshot = *user->context;
    v9x_d3d_dp2_snapshot_valid = 1;
    if (v9x_hal != 0) {
        V9X_D3D_DIAGNOSTICS *d = &v9x_hal->d3d_diagnostics;

        if (stage == 0xfffffffful && state < 64ul) {
            d->dp2_settle_rs_mask[state >> 5] |= 1ul << (state & 31ul);
        } else if (stage != 0xfffffffful && state < 32ul) {
            d->dp2_settle_tss_mask |= 1ul << state;
        }
    }
}

/*
 * A primitive is about to be appended: if the states since the pending
 * triangles left the context different, those triangles are drawn first,
 * under the snapshot. If it came back the same, they simply keep going.
 */
static void v9x_d3d_dp2_settle(V9X_D3D_DP2_USER *user)
{
    if (!v9x_d3d_dp2_snapshot_valid) {
        return;
    }
    if ((user->run->pending != 0ul || v9x_d3d_tnl_pending(user->context)) &&
        !v9x_d3d_context_same(&v9x_d3d_dp2_snapshot, user->context)) {
        v9x_d3d_dp2_draw_run();
        if (v9x_hal != 0) {
            ++v9x_hal->d3d_diagnostics.dp2_settle_flushes;
        }
    }
    v9x_d3d_dp2_snapshot_valid = 0;
}

static void v9x_d3d_dp2_render_state(void *opaque, v9x_u32 state,
                                     v9x_u32 value)
{
    V9X_D3D_DP2_USER *user = (V9X_D3D_DP2_USER *)opaque;
    DWORD applied = (DWORD)value;

    v9x_d3d_drawlog_state(user->context, (DWORD)state, (DWORD)value);
    v9x_d3d_dp2_note_state(user, 0xfffffffful, (DWORD)state);
#if V9X_D3D_TNL_CENSUS
    v9x_d3d_census_rs((DWORD)state, (DWORD)value);
#endif
    ++user->context->fixed_serial;
    /* The T&L device's own states (lighting, material sources, vertex
     * fog): a change draws the batch gathered under the old value first,
     * since they are not in the context the snapshot compares. */
    if (user->context->tnl != 0) {
        V9X_D3D_TNL_STATE *tnl =
            &((V9X_D3D_TNL_BLOCK *)user->context->tnl)->state;

        if (v9x_d3d_tnl_render_state(tnl, state, value, 0)) {
            ++((V9X_D3D_TNL_BLOCK *)user->context->tnl)->state_serial;
            if (v9x_d3d_tnl_pending(user->context)) {
                v9x_d3d_dp2_draw_run();
            }
        }
        (void)v9x_d3d_tnl_render_state(tnl, state, value, 1);
    }
    /* A DDI 8 or 9 context's fixed-function vertex state (step 6 of
     * docs\plans\ati-gcn-hardware-vertex-processing.md), in the creating
     * process's memory, as v9x_d3d_vp_feed's records. */
    if (user->context->vp != 0 &&
        user->context->pid == GetCurrentProcessId()) {
        v9x_vp_tnl_render_state((V9X_VP_STATE *)user->context->vp, state,
                                value);
    }
    /* At DDI 7 a DX5 program's TEXTUREHANDLE arrives as a CreateSurfaceEx
     * handle too (V9XD32's T6 drew white from handle 8, the 4570 boot
     * 91), and is turned into a texture record as TEXTUREMAP is. */
    if (user->context->ddi7 != 0ul &&
        state == V9X_D3DRENDERSTATE_TEXTUREHANDLE) {
        applied = v9x_d3d_ddi7_texture(user->context, (DWORD)value);
    }
    /* DDI 9's scissor test (v9x_d3d_viewport_rect). */
    if (user->context->ddi9 != 0ul &&
        state == V9X_D3DRS_SCISSORTESTENABLE) {
        v9x_d3d_scissor_record(user->context, value != 0ul ? 1ul : 0ul, 0);
    }
    v9x_d3d_apply_state(user->context, (DWORD)state, applied);
    /* The runtime keeps its copy of the render states in this array and
     * reads GetRenderState answers from it; a DDI 6 driver writes what it
     * was sent. */
    if (user->rstates != 0 && state < V9X_D3DHAL_MAX_RSTATES_DX6) {
        user->rstates[state] = (DWORD)value;
    }
}

/* Stage 0's minification and mip filters as the one DX5 value. */
static DWORD v9x_d3d_dp2_min_filter(const V9X_D3D_CONTEXT *context)
{
    return v9x_d3d_min_filter_fold(context->stage_min, context->stage_mip);
}

/*
 * Stage 0's combine as the DX5 texture blend, and whether it samples the
 * texture at all.
 *
 * DX5 says "no texture" with handle 0, so a stage that is disabled, or that
 * selects or multiplies only non-texture arguments, binds handle 0. The four
 * combines DX5 has names for map exactly: SELECTARG of the texture is DECAL,
 * MODULATE is MODULATE (MODULATEALPHA when alpha modulates too), and
 * BLENDTEXTUREALPHA is DECALALPHA. Anything else is drawn as MODULATE and
 * counted, because the caps claim only those ops and an application that
 * asks for another has not checked them.
 */
#define V9X_D3D_ALPHA_ONLY_LOGGED 16ul
static DWORD v9x_d3d_alpha_only_logged = 0ul;

static void v9x_d3d_dp2_express_stage(V9X_D3D_CONTEXT *context)
{
    DWORD op = context->stage_color_op;
    DWORD arg1 = context->stage_color_arg1 & V9X_D3DTA_SELECTMASK;
    DWORD arg2 = context->stage_color_arg2 & V9X_D3DTA_SELECTMASK;
    DWORD textured;
    DWORD blend = V9X_D3DTBLEND_MODULATE;

    if (op == V9X_D3DTOP_DISABLE) {
        textured = 0ul;
    } else if (op == V9X_D3DTOP_SELECTARG1) {
        textured = arg1 == V9X_D3DTA_TEXTURE;
        blend = V9X_D3DTBLEND_DECAL;
    } else if (op == V9X_D3DTOP_SELECTARG2) {
        textured = arg2 == V9X_D3DTA_TEXTURE;
        blend = V9X_D3DTBLEND_DECAL;
    } else if (op == V9X_D3DTOP_MODULATE) {
        textured = arg1 == V9X_D3DTA_TEXTURE || arg2 == V9X_D3DTA_TEXTURE;
        blend = context->stage_alpha_op == V9X_D3DTOP_MODULATE
                    ? V9X_D3DTBLEND_MODULATEALPHA : V9X_D3DTBLEND_MODULATE;
    } else if (op == V9X_D3DTOP_BLENDTEXTUREALPHA) {
        textured = 1ul;
        blend = V9X_D3DTBLEND_DECALALPHA;
    } else {
        textured = 1ul;
        /* MODULATE2X on an engine that draws it is exact: the blend
         * carries its alpha as MODULATE's would, and describe_draw states
         * the doubling. Elsewhere it is drawn as MODULATE and counted. */
        if (v9x_d3d_context_stage0_modulate2x(v9x_d3d_publish_engine(),
                                              context)) {
            blend = context->stage_alpha_op == V9X_D3DTOP_MODULATE
                        ? V9X_D3DTBLEND_MODULATEALPHA
                        : V9X_D3DTBLEND_MODULATE;
        } else if (v9x_hal != 0) {
            ++v9x_hal->d3d_diagnostics.dp2_stage0_approximated;
        }
    }
    /* A decal stage reads the texture for its alpha alone: bound where the
     * engine draws it (describe_draw states V9X_R3D_COLOROP_INPUT); the
     * DX5 blend beside it is not what is drawn. */
    if (!textured) {
        DWORD decal_alpha;

        if (v9x_d3d_context_stage0_color_input(v9x_d3d_publish_engine(),
                                               context, &decal_alpha)) {
            textured = 1ul;
        }
    }
    v9x_d3d_apply_state(context, V9X_D3DRENDERSTATE_TEXTUREMAPBLEND, blend);
    v9x_d3d_apply_state(context, V9X_D3DRENDERSTATE_TEXTUREHANDLE,
                        textured ? context->stage_texture : 0ul);

    /*
     * Diagnostic (GitHub issue 50, Madagascar's white footprints): a stage
     * whose colour leaves the texture out while its alpha reads it binds
     * no texture above, so the texture's alpha is lost. Logged the first
     * times it is met, with the ops and arguments, to see whether a
     * program draws that way.
     */
    if (!textured && context->stage_texture != 0ul &&
        context->stage_alpha_op != V9X_D3DTOP_DISABLE &&
        ((context->stage_alpha_arg1 & V9X_D3DTA_SELECTMASK) ==
             V9X_D3DTA_TEXTURE ||
         (context->stage_alpha_arg2 & V9X_D3DTA_SELECTMASK) ==
             V9X_D3DTA_TEXTURE) &&
        v9x_d3d_alpha_only_logged < V9X_D3D_ALPHA_ONLY_LOGGED) {
        ++v9x_d3d_alpha_only_logged;
        v9x_d3d_ddi7_log("tex-alpha-only", op,
                         (context->stage_color_arg1 << 16) |
                             (context->stage_color_arg2 & 0xfffful),
                         context->stage_alpha_op,
                         (context->stage_alpha_arg1 << 16) |
                             (context->stage_alpha_arg2 & 0xfffful));
    }

    /* MODULATE and DECAL take the texel's alpha when the texture has one;
     * a stage whose alpha selects the vertex's says so beside the blend.
     * Engines that read texture.alpha_diffuse honour it; the rest draw the
     * DX5 blend as before. */
    {
        V9X_D3D_STATE_STAGE stage0;

        stage0.color_op = context->stage_color_op;
        stage0.color_arg1 = context->stage_color_arg1;
        stage0.color_arg2 = context->stage_color_arg2;
        stage0.alpha_op = context->stage_alpha_op;
        stage0.alpha_arg1 = context->stage_alpha_arg1;
        stage0.alpha_arg2 = context->stage_alpha_arg2;
        context->texture_alpha_diffuse =
            v9x_d3d_state_stage0_alpha_diffuse(&stage0);
    }
}

/* Stage 1's states, raw, for v9x_d3d_stage_pair and describe_unit1. */
static void v9x_d3d_dp2_stage1_state(V9X_D3D_CONTEXT *context,
                                     v9x_u32 state, v9x_u32 value)
{
    switch (state) {
    case V9X_D3DTSS_TEXTUREMAP:
        context->stage1_texture = context->ddi7 != 0ul
            ? v9x_d3d_ddi7_texture(context, (DWORD)value) : (DWORD)value;
        break;
    case V9X_D3DTSS_COLOROP:
        context->stage1_color_op = (DWORD)value;
        break;
    case V9X_D3DTSS_COLORARG1:
        context->stage1_color_arg1 = (DWORD)value;
        break;
    case V9X_D3DTSS_COLORARG2:
        context->stage1_color_arg2 = (DWORD)value;
        break;
    case V9X_D3DTSS_ALPHAOP:
        context->stage1_alpha_op = (DWORD)value;
        break;
    case V9X_D3DTSS_ALPHAARG1:
        context->stage1_alpha_arg1 = (DWORD)value;
        break;
    case V9X_D3DTSS_ALPHAARG2:
        context->stage1_alpha_arg2 = (DWORD)value;
        break;
    case V9X_D3DTSS_ADDRESS:
        context->stage1_address_u = (DWORD)value;
        context->stage1_address_v = (DWORD)value;
        break;
    case V9X_D3DTSS_ADDRESSU:
        context->stage1_address_u = (DWORD)value;
        break;
    case V9X_D3DTSS_ADDRESSV:
        context->stage1_address_v = (DWORD)value;
        break;
    case V9X_D3DTSS_BORDERCOLOR:
        context->stage1_border = (DWORD)value;
        break;
    case V9X_D3DTSS_MAXANISOTROPY:
        context->stage1_max_aniso = (DWORD)value;
        break;
    case V9X_D3DTSS_MAGFILTER:
        context->stage1_mag = value >= V9X_D3DTFG_LINEAR
                                  ? V9X_D3DFILTER_LINEAR
                                  : V9X_D3DFILTER_NEAREST;
        break;
    case V9X_D3DTSS_MINFILTER:
        context->stage1_min = (DWORD)value;
        break;
    case V9X_D3DTSS_MIPFILTER:
        /* A DDI 8 context is handed DirectX 8's numbering; the fold reads
         * DirectX 7's (v9x_d3d_ps_mip_filter_dx7). */
        context->stage1_mip = context->ddi8 != 0ul
                                  ? v9x_d3d_ps_mip_filter_dx7((v9x_u32)value)
                                  : (DWORD)value;
        break;
    case V9X_D3DTSS_TEXCOORDINDEX:
        context->stage1_texcoord = (DWORD)value & 0xfffful;
        break;
    case V9X_D3DTSS_TEXTURETRANSFORMFLAGS:
        context->stage1_ttff = (DWORD)value;
        break;
    case V9X_D3DTSS_MIPMAPLODBIAS:
        context->stage1_lod_bias = (DWORD)value;
        break;
    default:
        break;
    }
}

/*
 * Stage 2's combine on a two-stage engine, for v9x_d3d_state_stage2_fold.
 * Only the six combine states are kept; stage 2 samples nothing a unit
 * could draw. Ignored until 2026-11-12: 3DMark 2001 SE's Dragothic
 * multiplies its vertex-shader lighting in at stage 2, and the dragon,
 * horns brightest, drew unlit (d3d8 proxy, netbook).
 */
static void v9x_d3d_dp2_stage2_state(V9X_D3D_DP2_USER *user, v9x_u32 state,
                                     v9x_u32 value)
{
    V9X_D3D_CONTEXT *context = user->context;
    V9X_R3D_TEXTURE unit0;
    V9X_R3D_TEXTURE unit1;
    DWORD *field;

    switch (state) {
    case V9X_D3DTSS_COLOROP:
        field = &context->stage2_color_op;
        break;
    case V9X_D3DTSS_COLORARG1:
        field = &context->stage2_color_arg1;
        break;
    case V9X_D3DTSS_COLORARG2:
        field = &context->stage2_color_arg2;
        break;
    case V9X_D3DTSS_ALPHAOP:
        field = &context->stage2_alpha_op;
        break;
    case V9X_D3DTSS_ALPHAARG1:
        field = &context->stage2_alpha_arg1;
        break;
    case V9X_D3DTSS_ALPHAARG2:
        field = &context->stage2_alpha_arg2;
        break;
    default:
        return;
    }
    v9x_d3d_dp2_note_state(user, 2ul, (DWORD)state);
    *field = (DWORD)value;
    context->stage_two = v9x_d3d_stage_pair(context, &unit0, &unit1);
}

static void v9x_d3d_dp2_stage_state(void *opaque, v9x_u32 stage,
                                    v9x_u32 state, v9x_u32 value)
{
    V9X_D3D_DP2_USER *user = (V9X_D3D_DP2_USER *)opaque;
    V9X_D3D_CONTEXT *context = user->context;
    V9X_R3D_TEXTURE unit0;
    V9X_R3D_TEXTURE unit1;

    ++context->fixed_serial;
    /* Counting a later stage says whether anyone tried one. Stage 1 is
     * configured only on an engine that draws two stages; any other later
     * stage has nothing to configure. */
    if (stage != 0ul && v9x_hal != 0) {
        ++v9x_hal->d3d_diagnostics.dp2_stage1_states;
    }
#if V9X_D3D_TNL_CENSUS
    v9x_d3d_census_tss((DWORD)stage, (DWORD)state, (DWORD)value);
#endif
    /* The T&L device's stage states (coordinate generation and texture
     * transforms), as its render states are: a change draws the batch
     * gathered under the old value first. */
    if (context->tnl != 0) {
        V9X_D3D_TNL_BLOCK *block = (V9X_D3D_TNL_BLOCK *)context->tnl;

        if (v9x_d3d_tnl_stage_state(&block->state, stage, state, value, 0)) {
            ++block->state_serial;
            if (v9x_d3d_tnl_pending(context)) {
                v9x_d3d_dp2_draw_run();
            }
        }
        (void)v9x_d3d_tnl_stage_state(&block->state, stage, state, value, 1);
    }
    /* And a DDI 8 or 9 context's vertex state, as its render states are. */
    if (context->vp != 0 && context->pid == GetCurrentProcessId()) {
        v9x_vp_tnl_stage_state((V9X_VP_STATE *)context->vp, stage, state,
                               value);
    }
    /* What a state block's CAPTURE reads back (d3d_sblock.h). */
    if (context->sblock != 0) {
        v9x_d3d_sb_note_stage((V9X_D3D_SB_STORE *)context->sblock, stage,
                              state, value);
    }
    /* DDI 8: the four stages a pixel shader may read, by handle. */
    if (context->ddi8 != 0ul && state == V9X_D3DTSS_TEXTUREMAP &&
        stage < 4ul) {
        context->ddi8_stage_texture[stage] = (DWORD)value;
    }
    /* And what a shader reads of the same four stages (step 5b); DDI 7's
     * too, whose bump, DOT3 and cube stages draw through the stages' own
     * program (v9x_d3d_ddi7_fixed). */
    if ((context->ddi8 != 0ul || context->ddi7 != 0ul) && stage < 4ul) {
        (void)v9x_d3d_ps_stage_state(&context->ddi8_ps_stage[stage], state,
                                     value);
    }
    /* DDI 9: the 16 samplers a 2.0 shader may read; the runtime sends a
     * sampler's states as its stage's (step 4b). */
    if (context->ddi9 != 0ul && stage < 16ul) {
        (void)v9x_d3d_ps_stage_state(
            &v9x_d3d_ps9_state(context)->stage[stage], state, value);
    }
    /* The third arguments, which only the stages' program reads. */
    if (state == V9X_D3DTSS_COLORARG0 || state == V9X_D3DTSS_ALPHAARG0) {
        if (stage < 4ul && (stage == 0ul || user->two_stages)) {
            context->stage_arg0[stage][state - V9X_D3DTSS_COLORARG0] =
                (DWORD)value;
        }
        return;
    }
    /* Stage 3's combine, for the stages' own program (2026-12-19). */
    if (stage == 3ul && user->two_stages) {
        DWORD *field = 0;

        switch (state) {
        case V9X_D3DTSS_COLOROP:   field = &context->stage3_color_op;   break;
        case V9X_D3DTSS_COLORARG1: field = &context->stage3_color_arg1; break;
        case V9X_D3DTSS_COLORARG2: field = &context->stage3_color_arg2; break;
        case V9X_D3DTSS_ALPHAOP:   field = &context->stage3_alpha_op;   break;
        case V9X_D3DTSS_ALPHAARG1: field = &context->stage3_alpha_arg1; break;
        case V9X_D3DTSS_ALPHAARG2: field = &context->stage3_alpha_arg2; break;
        default: break;
        }
        if (field != 0) {
            v9x_d3d_dp2_note_state(user, 3ul, (DWORD)state);
            *field = (DWORD)value;
        }
        return;
    }
    if (stage > 2ul || (stage != 0ul && !user->two_stages)) {
        return;
    }
    if (stage == 2ul) {
        v9x_d3d_dp2_stage2_state(user, state, value);
        return;
    }
    v9x_d3d_dp2_note_state(user, (DWORD)stage, (DWORD)state);
    if (stage == 1ul) {
        v9x_d3d_dp2_stage1_state(context, state, value);
        context->stage_two = v9x_d3d_stage_pair(context, &unit0, &unit1);
        return;
    }
    switch (state) {
    case V9X_D3DTSS_TEXTUREMAP:
        /* DDI 7 names the texture by CreateSurfaceEx handle. */
        context->stage_texture = context->ddi7 != 0ul
            ? v9x_d3d_ddi7_texture(context, (DWORD)value) : (DWORD)value;
        v9x_d3d_dp2_express_stage(context);
        break;
    case V9X_D3DTSS_COLOROP:
        context->stage_color_op = (DWORD)value;
        v9x_d3d_dp2_express_stage(context);
        break;
    case V9X_D3DTSS_COLORARG1:
        context->stage_color_arg1 = (DWORD)value;
        v9x_d3d_dp2_express_stage(context);
        break;
    case V9X_D3DTSS_COLORARG2:
        context->stage_color_arg2 = (DWORD)value;
        v9x_d3d_dp2_express_stage(context);
        break;
    case V9X_D3DTSS_ALPHAOP:
        context->stage_alpha_op = (DWORD)value;
        v9x_d3d_dp2_express_stage(context);
        break;
    case V9X_D3DTSS_ADDRESS:
        v9x_d3d_apply_state(context, V9X_D3DRENDERSTATE_TEXTUREADDRESS,
                            (DWORD)value);
        break;
    case V9X_D3DTSS_ADDRESSU:
        v9x_d3d_apply_state(context, V9X_D3DRENDERSTATE_TEXTUREADDRESSU,
                            (DWORD)value);
        break;
    case V9X_D3DTSS_ADDRESSV:
        v9x_d3d_apply_state(context, V9X_D3DRENDERSTATE_TEXTUREADDRESSV,
                            (DWORD)value);
        break;
    case V9X_D3DTSS_BORDERCOLOR:
        v9x_d3d_apply_state(context, V9X_D3DRENDERSTATE_BORDERCOLOR,
                            (DWORD)value);
        break;
    case V9X_D3DTSS_MAGFILTER:
        v9x_d3d_apply_state(context, V9X_D3DRENDERSTATE_TEXTUREMAG,
                            value >= V9X_D3DTFG_LINEAR
                                ? V9X_D3DFILTER_LINEAR
                                : V9X_D3DFILTER_NEAREST);
        break;
    case V9X_D3DTSS_MINFILTER:
        context->stage_min = (DWORD)value;
        v9x_d3d_apply_state(context, V9X_D3DRENDERSTATE_TEXTUREMIN,
                            v9x_d3d_dp2_min_filter(context));
        break;
    case V9X_D3DTSS_MIPFILTER:
        /* DirectX 8's numbering on a DDI 8 context, one below DirectX 7's:
         * read as DirectX 7's, POINT turned mipmapping off and LINEAR gave
         * nearest-level (docs\issues\2026-11-19-ddi8-mip-filter-read-as-
         * dx7.md). */
        context->stage_mip = context->ddi8 != 0ul
                                 ? v9x_d3d_ps_mip_filter_dx7((v9x_u32)value)
                                 : (DWORD)value;
        v9x_d3d_apply_state(context, V9X_D3DRENDERSTATE_TEXTUREMIN,
                            v9x_d3d_dp2_min_filter(context));
        break;
    case V9X_D3DTSS_TEXCOORDINDEX:
        /* Which coordinate set stage 0 samples with. Ignored until
         * 2026-10-20, which drew 3DMark 2001 SE's lightmapped Lobby with
         * the wrong set in one of its passes, a mosaic of the lightmaps.
         * The high word's generation flags (camera-space normal and the
         * like) need transform and lighting, which pre-transformed
         * vertices have already had. */
        context->stage_texcoord = (DWORD)value & 0xfffful;
        break;
    case V9X_D3DTSS_TEXTURETRANSFORMFLAGS:
        /* PROJECTED divides the pair by its last coordinate, which the
         * vertex conversion does (v9x_d3d_dp2_vertex). Dropped until
         * 2026-11-12, when Dragothic was found drawing a reflection map
         * through a COUNT3|PROJECTED transform (d3d8 proxy, netbook). */
        context->stage_ttff = (DWORD)value;
        break;
    case V9X_D3DTSS_ALPHAARG1:
        /* Kept for every engine since 2026-11-07: whether stage 0's alpha
         * is the vertex's (texture.alpha_diffuse) reads them, as the
         * two-stage pairing always did. Until then a one-stage engine
         * dropped them so that contexts would not differ, and runs end,
         * on a state its DX5 blends ignored. */
        context->stage_alpha_arg1 = (DWORD)value;
        v9x_d3d_dp2_express_stage(context);
        break;
    case V9X_D3DTSS_ALPHAARG2:
        context->stage_alpha_arg2 = (DWORD)value;
        v9x_d3d_dp2_express_stage(context);
        break;
    case V9X_D3DTSS_MIPMAPLODBIAS:
        /* Slice 5f2: a float's bits, for the sampler. */
        context->stage_lod_bias = (DWORD)value;
        break;
    case V9X_D3DTSS_MAXANISOTROPY:
        /* Slice 5f3. */
        context->stage_max_aniso = (DWORD)value;
        break;
    default:
        /* The bump-map states: no fixed-function engine here has a use
         * for them. */
        break;
    }
    if (user->two_stages) {
        context->stage_two = v9x_d3d_stage_pair(context, &unit0, &unit1);
    }
}

/* Whether the primitive being recorded carries stage 1's pairs: the
 * engine draws two stages and the context's pair is one pass. */
static int v9x_d3d_dp2_two(const V9X_D3D_DP2_USER *user)
{
    return user->two_stages &&
           user->context->stage_two == V9X_D3D_STAGES_TWO;
}

/* One vertex's stage-1 pair: its TEXCOORDINDEX set, as two floats. */
static void v9x_d3d_dp2_pair(const V9X_D3D_DP2_USER *user,
                             const v9x_u8 *source, float *pair)
{
    v9x_dp2_fvf_texcoords(user->layout, user->context->stage1_texcoord,
                          source, (v9x_u8 *)pair);
    v9x_dp2_fvf_project(user->layout, user->context->stage1_texcoord,
                        user->context->stage1_ttff, source, pair);
}

/* One vertex of the call's format as the engines' vertex, its stage-0 pair
 * divided by its last coordinate when stage 0 is projected. */
static void v9x_d3d_dp2_vertex(const V9X_D3D_DP2_USER *user,
                               const v9x_u8 *source, V9X_R3D_VERTEX *vertex)
{
    if (user->fvf == 0) {
        *vertex = *(const V9X_R3D_VERTEX *)source;
    } else {
        v9x_dp2_fvf_convert_set(user->fvf, user->context->stage_texcoord,
                                source, (v9x_u8 *)vertex);
        /* Only a projected stage divides (v9x_dp2_fvf_project's own
         * first test): no call a vertex for the rest. */
        if ((user->context->stage_ttff & V9X_DP2_TTFF_PROJECTED) != 0ul) {
            v9x_dp2_fvf_project(user->fvf, user->context->stage_texcoord,
                                user->context->stage_ttff, source,
                                &vertex->tu);
        }
    }
}

/* ---- The T&L device's batch (hardware T&L step 6) -------------------- */

/*
 * Whether a context's T&L batch holds triangles. The block is in the
 * process that made the context, so another process cannot even look:
 * DDHELP reaches v9x_d3d_dp2_draw_run through a DirectDraw call's flush
 * and faulted reading V9XD32's block (the 4570, boots 101 and 102). A
 * batch is drawn before each DrawPrimitives2 call returns, so none is
 * left for another process to find.
 */
static int v9x_d3d_tnl_pending(const V9X_D3D_CONTEXT *context)
{
    return context != 0 && context->tnl != 0 &&
           context->pid == GetCurrentProcessId() &&
           (((const V9X_D3D_TNL_BLOCK *)context->tnl)->index_count != 0ul ||
            ((const V9X_D3D_TNL_BLOCK *)context->tnl)->raw_count != 0ul);
}

/*
 * count indices into object-space vertices in `layout` at base, under the
 * context's T&L state now, to the engine's draw_tnl_fvf: the key and
 * constants built, the draw described. low and high the indices' bounds,
 * low V9X_D3D_FVF_NONE when not known. The engine's answer: -1 declined,
 * nothing drawn.
 */
/* The T&L constants' serial (V9X_D3D_FVF_SOURCE): one counter for every
 * context, since contexts share the engine's batches. */
static DWORD v9x_d3d_tnl_constants_serial;
static int v9x_d3d_tnl_same_layout(const V9X_D3D_TNL_LAYOUT *x,
                                   const V9X_D3D_TNL_LAYOUT *y);

/* A point list's key and constants while v9x_d3d_tnl_point_draw sends it
 * (fvf_send draws a point list under them); null otherwise. */
static const V9X_R3D_TNL_KEY *v9x_d3d_point_key;
static const V9X_R3D_TNL_CONSTANTS *v9x_d3d_point_constants;
static DWORD v9x_d3d_point_psize;
static DWORD v9x_d3d_point_sprite;

static int v9x_d3d_tnl_fvf_send(const V9X_D3D_ENGINE_OPS *ops,
                                V9X_D3D_CONTEXT *context,
                                V9X_D3D_TNL_BLOCK *block,
                                const V9X_D3D_TNL_LAYOUT *layout, int two,
                                const v9x_u8 *base, const v9x_u16 *words,
                                DWORD count, DWORD low, DWORD high,
                                const v9x_u16 *gather)
{
    V9X_D3D_FVF_SOURCE source;
    V9X_R3D_DRAW draw;
    V9X_R3D_TNL tnl;
    DWORD unit;

    if (!block->key_valid || block->key_serial != block->state_serial ||
        !v9x_d3d_tnl_same_layout(&block->key_layout, layout)) {
        v9x_d3d_tnl_key(&block->state, layout, &block->key,
                        &block->constants);
        block->key_valid = 1;
        block->key_serial = block->state_serial;
        block->key_layout = *layout;
        if (++v9x_d3d_tnl_constants_serial == 0ul) {
            v9x_d3d_tnl_constants_serial = 1ul;
        }
        block->constants_serial = v9x_d3d_tnl_constants_serial;
    }
    v9x_d3d_describe_draw(ops, context, &draw);
    draw.texcoords1 = 0;
    if (two) {
        if (!v9x_d3d_describe_unit1(ops, context, &draw)) {
            return -1;
        }
        draw.texcoords1 = v9x_d3d_fvf_two_marker;
    } else {
        draw.texture1.object = 0;
    }
    tnl.key = &block->key;
    tnl.constants = &block->constants;
    if (block->state.viewport_set != 0ul) {
        tnl.viewport_x = (float)(long)block->state.viewport[0];
        tnl.viewport_y = (float)(long)block->state.viewport[1];
        tnl.viewport_width = (float)(long)block->state.viewport[2];
        tnl.viewport_height = (float)(long)block->state.viewport[3];
    } else {
        tnl.viewport_x = 0.0f;
        tnl.viewport_y = 0.0f;
        tnl.viewport_width = (float)(long)context->width;
        tnl.viewport_height = (float)(long)context->height;
    }
    tnl.depth_near = block->state.min_z;
    tnl.depth_far = block->state.max_z;
    tnl.cull = context->cull_mode;
    tnl.provoking = 0ul;
    tnl.indices = words;
    tnl.index_count = count;
    tnl.vertex_count = 0ul;
    tnl.segments = 0;
    tnl.segment_count = 0ul;
    tnl.normals = 0;

    source.vertices = base;
    source.stride = layout->stride;
    source.normal = layout->normal != V9X_D3D_TNL_ABSENT &&
                            (block->key.inputs & V9X_R3D_TNL_IN_NORMAL) != 0ul
                        ? layout->normal : V9X_D3D_FVF_NONE;
    source.diffuse = layout->diffuse != V9X_D3D_TNL_ABSENT
                         ? layout->diffuse : V9X_D3D_FVF_NONE;
    source.specular = layout->specular != V9X_D3D_TNL_ABSENT
                          ? layout->specular : V9X_D3D_FVF_NONE;
    for (unit = 0ul; unit < 2ul; ++unit) {
        DWORD set = unit == 0ul ? context->stage_texcoord
                                : context->stage1_texcoord;

        source.tex[unit] = V9X_D3D_FVF_NONE;
        source.tex_floats[unit] = 0ul;
        if (layout->sets == 0ul) {
            continue;
        }
        if (set >= layout->sets) {
            set = 0ul;
        }
        source.tex[unit] = layout->tex[set];
        /* Every float: the VF extends the set for its matrix as Direct3D
         * does (v9x_hsw_fvf_vs_elements). */
        source.tex_floats[unit] = layout->tex_floats[set];
    }
    source.index_low = low;
    source.index_high = high;
    source.constants_serial = block->constants_serial;
    source.project[0] = V9X_D3D_FVF_NONE;
    source.project[1] = V9X_D3D_FVF_NONE;
    source.gather = gather;
    source.tex23[0] = V9X_D3D_FVF_NONE;
    source.tex23[1] = V9X_D3D_FVF_NONE;
    source.tex23_floats[0] = 0ul;
    source.tex23_floats[1] = 0ul;
    source.points = 0ul;
    source.psize = V9X_D3D_FVF_NONE;
    source.sprite = 0ul;
    if (v9x_d3d_point_key != 0) {
        tnl.key = v9x_d3d_point_key;
        tnl.constants = v9x_d3d_point_constants;
        source.points = 1ul;
        source.psize = v9x_d3d_point_psize;
        source.sprite = v9x_d3d_point_sprite;
        source.constants_serial = 0ul;
    }
    return ops->draw_tnl_fvf(&draw, &tnl, &source);
}

static int v9x_d3d_dp2_readable(DWORD slot, const BYTE *start, DWORD bytes);

/* The gathered-by-index batch to the engine (v9x_d3d_tnl_flush). */
static void v9x_d3d_tnl_raw_flush(V9X_D3D_CONTEXT *context,
                                  V9X_D3D_TNL_BLOCK *block)
{
    DWORD index;
    DWORD count = block->raw_count;
    DWORD segs = block->raw_segs;

    const v9x_u8 *base = block->raw_ref +
                         block->raw_low * (long)block->layout.stride;
    DWORD span = (DWORD)(block->raw_high - block->raw_low + 1l) *
                 block->layout.stride;
    const v9x_u8 *send_base = base;
    const v9x_u16 *send = block->raw_list;
    DWORD send_low = 0ul;
    DWORD send_high = (DWORD)(block->raw_high - block->raw_low);

    block->raw_count = 0ul;
    block->raw_segs = 0ul;
    /* Corners from two buffers can put memory that is neither inside the
     * range: copied only where all of it is readable. */
    if (!v9x_d3d_dp2_readable(2ul /* V9X_D3D_PROBE_STREAM */, base, span)) {
        ++block->undrawn;
        return;
    }
    if (segs == 1ul && block->raw_seg_off[0] == 0l) {
        /* One draw's indices as they lie: the engine rebases them by the
         * batch's lowest as it stores them (index_low). */
        send_base = block->raw_ref;
        send = block->raw_seg_words[0];
        send_low = (DWORD)block->raw_low;
        send_high = (DWORD)block->raw_high;
    } else if (segs != 0ul) {
        DWORD s;
        v9x_u16 *out = block->raw_list;

        for (s = 0ul; s < segs; ++s) {
            const v9x_u16 *w = block->raw_seg_words[s];
            const v9x_u16 *end = w + block->raw_seg_count[s];
            long shift = block->raw_seg_off[s] - block->raw_low;

            while (w != end) {
                *out++ = (v9x_u16)((long)*w++ + shift);
            }
        }
    } else {
        for (index = 0ul; index < count; ++index) {
            block->raw_list[index] =
                (v9x_u16)(block->raw_index[index] - block->raw_low);
        }
    }
    if (v9x_d3d_tnl_fvf_send(block->ops, context, block, &block->layout,
                             block->two, send_base, send, count, send_low,
                             send_high, 0) < 0) {
        ++block->declined;
        if (block->declined <= 8ul) {
            v9x_d3d_ddi7_log("tnl-raw-declined", block->key.flags,
                             block->key.light_count, count,
                             block->layout.stride);
        }
        return;
    }
    ++block->batches;
    block->triangles += count / 3ul;
}

/*
 * The batch to the engine's draw_tnl, under the context's state now: the
 * caller draws it before any state it was gathered under changes. The key
 * and constants are built here, once a batch. The viewport is
 * VIEWPORTINFO's, or the whole target before one arrives; the cull is the
 * context's, whose numbers are the core's (r3d_cull.h); Direct3D's flat
 * shading takes the first vertex. A batch the engine declines has emitted
 * nothing and is dropped, logged the first times (V9XD7.LOG): no CPU path
 * transforms object-space vertices yet.
 */
static void v9x_d3d_tnl_flush(V9X_D3D_CONTEXT *context)
{
    V9X_D3D_TNL_BLOCK *block;
    const V9X_D3D_ENGINE_OPS *ops;
    V9X_R3D_DRAW draw;
    V9X_R3D_TNL tnl;
    DWORD index;
    int result;

    if (!v9x_d3d_tnl_pending(context)) {
        return;
    }
    block = (V9X_D3D_TNL_BLOCK *)context->tnl;
    if (block->raw_count != 0ul) {
        v9x_d3d_tnl_raw_flush(context, block);
        return;
    }
    ops = block->ops;
    v9x_d3d_tnl_key(&block->state, &block->layout, &block->key,
                    &block->constants);
    block->key_valid = 0;
    v9x_d3d_describe_draw(ops, context, &draw);
    if (block->two && v9x_d3d_describe_unit1(ops, context, &draw)) {
        draw.texcoords1 = block->uv1;
    } else {
        draw.texcoords1 = 0;
        draw.texture1.object = 0;
    }
    tnl.key = &block->key;
    tnl.constants = &block->constants;
    if (block->state.viewport_set != 0ul) {
        tnl.viewport_x = (float)(long)block->state.viewport[0];
        tnl.viewport_y = (float)(long)block->state.viewport[1];
        tnl.viewport_width = (float)(long)block->state.viewport[2];
        tnl.viewport_height = (float)(long)block->state.viewport[3];
    } else {
        tnl.viewport_x = 0.0f;
        tnl.viewport_y = 0.0f;
        tnl.viewport_width = (float)(long)context->width;
        tnl.viewport_height = (float)(long)context->height;
    }
    tnl.depth_near = block->state.min_z;
    tnl.depth_far = block->state.max_z;
    tnl.cull = context->cull_mode;
    tnl.provoking = 0ul;
    tnl.indices = block->indices;
    tnl.index_count = block->index_count;
    tnl.vertex_count = block->vertex_count;
    tnl.segments = 0;
    tnl.segment_count = 0ul;
    tnl.normals = (block->key.inputs & V9X_R3D_TNL_IN_NORMAL) != 0ul
                      ? block->normals : 0;
    v9x_d3d_flip_guard(ops, draw.target.offset);
    /* An engine with draw_tnl_fvf alone gathers no such batch. */
    result = ops->draw_tnl != 0
                 ? ops->draw_tnl(&draw, block->vertices, 1ul, &tnl) : -1;
    if (result < 0) {
        ++block->declined;
        if (block->declined <= 8ul) {
            v9x_d3d_ddi7_log("tnl-declined", block->key.flags,
                             block->key.light_count, block->vertex_count,
                             block->index_count);
        }
    } else {
        ++block->batches;
        block->triangles += block->index_count / 3ul;
    }
    block->vertex_count = 0ul;
    block->index_count = 0ul;
    for (index = 0ul; index < V9X_D3D_TNL_CACHE; ++index) {
        block->cache_source[index] = 0;
    }
}

/*
 * One triangle of object-space vertices into the batch. A pending run of
 * pre-transformed triangles is drawn first, so the stream's order is kept;
 * a full batch is drawn and a new one begun. Each pool vertex the cache
 * still holds is named again rather than converted again.
 */
/* Whether two object-space layouts read the same fields. */
static int v9x_d3d_tnl_same_layout(const V9X_D3D_TNL_LAYOUT *x,
                                   const V9X_D3D_TNL_LAYOUT *y)
{
    DWORD set;

    if (x->stride != y->stride || x->normal != y->normal ||
        x->diffuse != y->diffuse || x->specular != y->specular ||
        x->sets != y->sets || x->betas != y->betas ||
        x->indices != y->indices || x->psize != y->psize) {
        return 0;
    }
    for (set = 0ul; set < x->sets; ++set) {
        if (x->tex[set] != y->tex[set] ||
            x->tex_floats[set] != y->tex_floats[set]) {
            return 0;
        }
    }
    return 1;
}

/*
 * One triangle of object-space vertices into the batch as indices into
 * the call's own vertices (an engine with draw_tnl_fvf): no vertex
 * converted. The batch is drawn first when the format, the stage pairing
 * or the engine changes, when a corner does not lie a whole number of
 * vertices from the batch's reference, or when the range or the indices
 * would pass the batch's bounds.
 */
static void v9x_d3d_tnl_raw_triangle(V9X_D3D_DP2_USER *user,
                                     const v9x_u8 *a, const v9x_u8 *b,
                                     const v9x_u8 *c)
{
    V9X_D3D_CONTEXT *context = user->context;
    V9X_D3D_TNL_BLOCK *block = (V9X_D3D_TNL_BLOCK *)context->tnl;
    const V9X_D3D_TNL_LAYOUT *layout = user->tnl_layout;
    const v9x_u8 *corner[3];
    long stride = (long)layout->stride;
    long at[3];
    long low;
    long high;
    DWORD k;
    DWORD attempt;
    int two;
    int fits;

    v9x_d3d_dp2_settle(user);
    if (user->run->pending != 0ul) {
        v9x_d3d_dp2_draw_run();
    }
    two = v9x_d3d_dp2_two(user);
    if (block->raw_count != 0ul &&
        (block->two != two || block->ops != user->ops ||
         block->raw_vb != 0ul ||
         !v9x_d3d_tnl_same_layout(&block->layout, layout))) {
        v9x_d3d_tnl_flush(context);
    }
    corner[0] = a;
    corner[1] = b;
    corner[2] = c;
    for (attempt = 0ul; attempt < 2ul; ++attempt) {
        if (block->raw_count == 0ul) {
            block->layout = *layout;
            block->two = two;
            block->ops = user->ops;
            block->raw_ref = a;
            block->raw_vb = 0ul;
            block->raw_low = 0l;
            block->raw_high = 0l;
        }
        low = block->raw_low;
        high = block->raw_high;
        fits = block->raw_count + 3ul <= V9X_D3D_TNL_RAW_INDICES;
        for (k = 0ul; k < 3ul && fits; ++k) {
            long bytes = (long)(corner[k] - block->raw_ref);

            if (bytes % stride != 0l) {
                fits = 0;
                break;
            }
            at[k] = bytes / stride;
            if (at[k] < low) {
                low = at[k];
            }
            if (at[k] > high) {
                high = at[k];
            }
        }
        if (fits && high - low < 65535l &&
            (DWORD)(high - low + 1l) * (DWORD)stride <=
                V9X_D3D_TNL_RAW_BYTES) {
            if (block->raw_segs != 0ul) {
                v9x_d3d_tnl_raw_unseg(block);
            }
            for (k = 0ul; k < 3ul; ++k) {
                block->raw_index[block->raw_count++] = at[k];
            }
            block->raw_low = low;
            block->raw_high = high;
            return;
        }
        if (block->raw_count == 0ul) {
            /* One triangle wider than the batch: not drawn, counted. */
            ++block->undrawn;
            return;
        }
        v9x_d3d_tnl_flush(context);
    }
}

/*
 * A whole DDI 8 draw of object-space vertices - a list, strip or fan,
 * without indices or with 16-bit ones over a base that is not negative -
 * into the gathered batch (2026-12-18): one bounds pass, then each
 * triangle's indices from raw_ref, the batch drawn and started again from
 * this draw's first vertex whenever the next triangle would not fit it.
 * v9x_d3d_tnl_raw_triangle took each triangle through the walker with a
 * divide a corner: 7 % of a T&L 3DMark 2001 SE run's samples, most of
 * them strips longer than a batch. The walker's own checks are made
 * here: a draw that fails them is left to it (0).
 */
/*
 * A draw whose triangles' corners lie further apart than a batch spans
 * (v9x_d3d_tnl_raw_draw) is drawn compacted from the first such triangle
 * on: each vertex it names copied once into v9x_d3d_tnl_compact, found
 * again through a remap table stamped per chunk, and the chunk drawn as a
 * batch of its own when the staging or its indices are full. Until this
 * those triangles were counted and not drawn.
 */
#define V9X_D3D_TNL_COMPACT_BYTES   V9X_D3D_TNL_RAW_BYTES
#define V9X_D3D_TNL_COMPACT_INDICES 3072ul

/* The vertices a chunk names, as indices from the draw's first: the
 * engine gathers them as it copies (V9X_D3D_FVF_SOURCE.gather). */
static v9x_u16 v9x_d3d_tnl_compact_gather[65536];
static v9x_u16 v9x_d3d_tnl_compact_list[V9X_D3D_TNL_COMPACT_INDICES];
static v9x_u16 v9x_d3d_tnl_remap[65536];
static v9x_u16 v9x_d3d_tnl_stamp[65536];
static v9x_u16 v9x_d3d_tnl_generation;

/* Triangle k's corners, as indices into the draw's vertices. */
static void v9x_d3d_tnl_corners(DWORD primitive, const v9x_u16 *words,
                                DWORD k, long *a, long *b, long *c)
{
    DWORD ia;
    DWORD ib;
    DWORD ic;

    if (primitive == V9X_D3DPT_TRIANGLELIST) {
        ia = k * 3ul;
        ib = ia + 1ul;
        ic = ia + 2ul;
    } else if (primitive == V9X_D3DPT_TRIANGLESTRIP) {
        ia = k + (k & 1ul);
        ib = k + 1ul - (k & 1ul);
        ic = k + 2ul;
    } else {
        ia = 0ul;
        ib = k + 1ul;
        ic = k + 2ul;
    }
    if (words != 0) {
        *a = (long)words[ia];
        *b = (long)words[ib];
        *c = (long)words[ic];
    } else {
        *a = (long)ia;
        *b = (long)ib;
        *c = (long)ic;
    }
}

/* The next chunk's stamp; the table cleared when the stamps wrap. */
static void v9x_d3d_tnl_compact_next(void)
{
    if (++v9x_d3d_tnl_generation == 0u) {
        DWORD i;

        for (i = 0ul; i < 65536ul; ++i) {
            v9x_d3d_tnl_stamp[i] = 0u;
        }
        v9x_d3d_tnl_generation = 1u;
    }
}

/*
 * A compacted chunk under a PS 1.x shader (v9x_d3d_ps_tnl_draw sets these
 * while it compacts a draw): drawn by the engine's draw_shader_tnl under
 * the wide key, the stages' sets as the shader's stages name them.
 */
static const V9X_R3D_SHADER *v9x_d3d_compact_shader;
static const V9X_R3D_DRAW *v9x_d3d_compact_draw_state;
static V9X_R3D_TNL_KEY v9x_d3d_compact_key;
static DWORD v9x_d3d_compact_drawn;
static DWORD v9x_d3d_compact_declined;
static DWORD v9x_d3d_ps_tnl_draws;
/* A chunk of a draw from a GPU-held vertex buffer: indices into the
 * vertices as they lie, nothing gathered (v9x_d3d_ps_tnl_draw). */
static int v9x_d3d_ps_tnl_direct;

static void v9x_d3d_ps_tnl_send(V9X_D3D_DP2_USER *user,
                                V9X_D3D_TNL_BLOCK *block,
                                const V9X_D3D_TNL_LAYOUT *layout,
                                const v9x_u8 *p0, DWORD vertices,
                                DWORD count)
{
    V9X_D3D_CONTEXT *context = user->context;
    V9X_D3D_FVF_SOURCE source;
    V9X_R3D_TNL tnl;
    DWORD unit;
    int result;

    tnl.key = &v9x_d3d_compact_key;
    tnl.constants = &block->constants;
    if (block->state.viewport_set != 0ul) {
        tnl.viewport_x = (float)(long)block->state.viewport[0];
        tnl.viewport_y = (float)(long)block->state.viewport[1];
        tnl.viewport_width = (float)(long)block->state.viewport[2];
        tnl.viewport_height = (float)(long)block->state.viewport[3];
    } else {
        tnl.viewport_x = 0.0f;
        tnl.viewport_y = 0.0f;
        tnl.viewport_width = (float)(long)context->width;
        tnl.viewport_height = (float)(long)context->height;
    }
    tnl.depth_near = block->state.min_z;
    tnl.depth_far = block->state.max_z;
    tnl.cull = context->cull_mode;
    tnl.provoking = 0ul;
    tnl.indices = v9x_d3d_tnl_compact_list;
    tnl.index_count = count;
    tnl.vertex_count = 0ul;
    tnl.segments = 0;
    tnl.segment_count = 0ul;
    tnl.normals = 0;

    source.vertices = p0;
    source.stride = layout->stride;
    source.normal = layout->normal != V9X_D3D_TNL_ABSENT &&
                            (v9x_d3d_compact_key.inputs &
                             V9X_R3D_TNL_IN_NORMAL) != 0ul
                        ? layout->normal : V9X_D3D_FVF_NONE;
    source.diffuse = layout->diffuse != V9X_D3D_TNL_ABSENT
                         ? layout->diffuse : V9X_D3D_FVF_NONE;
    source.specular = layout->specular != V9X_D3D_TNL_ABSENT
                          ? layout->specular : V9X_D3D_FVF_NONE;
    for (unit = 0ul; unit < 4ul; ++unit) {
        DWORD set = context->ddi8_ps_stage[unit].texcoord & 0xfffful;
        DWORD at = V9X_D3D_FVF_NONE;
        DWORD floats = 0ul;

        if (layout->sets != 0ul) {
            if (set >= layout->sets) {
                set = 0ul;
            }
            at = layout->tex[set];
            floats = layout->tex_floats[set];
        }
        if (unit < 2ul) {
            source.tex[unit] = at;
            source.tex_floats[unit] = floats;
        } else {
            source.tex23[unit - 2ul] = at;
            source.tex23_floats[unit - 2ul] = floats;
        }
    }
    source.index_low = 0ul;
    source.index_high = vertices - 1ul;
    source.constants_serial = block->constants_serial;
    source.project[0] = V9X_D3D_FVF_NONE;
    source.project[1] = V9X_D3D_FVF_NONE;
    source.gather = v9x_d3d_ps_tnl_direct ? 0 : v9x_d3d_tnl_compact_gather;
    source.points = 0ul;
    source.psize = V9X_D3D_FVF_NONE;
    source.sprite = 0ul;
    result = user->ops->draw_shader_tnl(v9x_d3d_compact_draw_state,
                                        v9x_d3d_compact_shader, &tnl,
                                        &source);
    if (result < 0) {
        ++v9x_d3d_compact_declined;
        return;
    }
    ++v9x_d3d_compact_drawn;
    ++block->batches;
    block->triangles += count / 3ul;
}

static void v9x_d3d_tnl_compact_send(V9X_D3D_DP2_USER *user,
                                     V9X_D3D_TNL_BLOCK *block,
                                     const V9X_D3D_TNL_LAYOUT *layout,
                                     int two, const v9x_u8 *p0,
                                     DWORD vertices, DWORD count)
{
    if (count == 0ul) {
        return;
    }
    if (v9x_d3d_compact_shader != 0) {
        v9x_d3d_ps_tnl_send(user, block, layout, p0, vertices, count);
        return;
    }
    if (v9x_d3d_tnl_fvf_send(user->ops, user->context, block, layout, two,
                             p0, v9x_d3d_tnl_compact_list, count, 0ul,
                             vertices - 1ul,
                             v9x_d3d_tnl_compact_gather) < 0) {
        ++block->declined;
        return;
    }
    ++block->batches;
    block->triangles += count / 3ul;
}

/* Triangles `from` to n - 1 of a draw compacted (above). */
/*
 * Index loops of the T&L draw path as small functions (2026-12-18): inside
 * raw_draw's large frame the compiler kept their counters and bounds on
 * the stack, and the range scan alone was 2 % of a 3DMark 2001 SE run.
 */
static void v9x_d3d_u16_range(const v9x_u16 *w, DWORD n, long *lo, long *hi)
{
    const v9x_u16 *end = w + n;
    long l = 0xffffl;
    long h = 0l;

    /* Without branches: a mesh's indices go up and down at random, and the
     * compares mispredicted - 6.5 cycles an index on 3DMark 2001 SE's
     * Dragothic, warm or cold; 3.5 without (2026-12-18). Two chains, even
     * and odd, were slower: their registers spilled. */
    while (w != end) {
        long x = (long)*w++;
        long dl = x - l;
        long dh = h - x;

        l += dl & (dl >> 31);
        h -= dh & (dh >> 31);
    }
    *lo = l;
    *hi = h;
}

static void v9x_d3d_u16_widen(long *out, const v9x_u16 *w, DWORD n, long off)
{
    const v9x_u16 *end = w + n;

    while (w != end) {
        *out++ = off + (long)*w++;
    }
}

/* A batch kept as the application's indices, widened into raw_index for a
 * primitive that is not an indexed list to join it. */
static void v9x_d3d_tnl_raw_unseg(V9X_D3D_TNL_BLOCK *block)
{
    DWORD s;
    DWORD at = 0ul;

    for (s = 0ul; s < block->raw_segs; ++s) {
        v9x_d3d_u16_widen(&block->raw_index[at], block->raw_seg_words[s],
                          block->raw_seg_count[s], block->raw_seg_off[s]);
        at += block->raw_seg_count[s];
    }
    block->raw_segs = 0ul;
}

static void v9x_d3d_tnl_compact_draw(V9X_D3D_DP2_USER *user,
                                     V9X_D3D_TNL_BLOCK *block,
                                     const V9X_D3D_TNL_LAYOUT *layout,
                                     int two, DWORD primitive,
                                     const v9x_u16 *words,
                                     const v9x_u8 *p0, DWORD from, DWORD n)
{
    DWORD stride = layout->stride;
    DWORD cap = V9X_D3D_TNL_COMPACT_BYTES / stride;
    DWORD vertices = 0ul;
    DWORD count = 0ul;
    DWORD k;

    if (cap > 65535ul) {
        cap = 65535ul;
    }
    if (cap < 3ul) {
        block->undrawn += n - from;
        return;
    }
    v9x_d3d_tnl_compact_next();
    if (primitive == V9X_D3DPT_TRIANGLELIST && words != 0) {
        /* A list's corners are its words, three a triangle. */
        const v9x_u16 *w = words + from * 3ul;
        v9x_u16 generation = (v9x_u16)v9x_d3d_tnl_generation;

        for (k = from; k < n; ++k) {
            DWORD v;

            if (count + 3ul > V9X_D3D_TNL_COMPACT_INDICES ||
                vertices + 3ul > cap) {
                v9x_d3d_tnl_compact_send(user, block, layout, two, p0,
                                         vertices, count);
                v9x_d3d_tnl_compact_next();
                generation = (v9x_u16)v9x_d3d_tnl_generation;
                vertices = 0ul;
                count = 0ul;
            }
            for (v = 0ul; v < 3ul; ++v) {
                DWORD x = (DWORD)*w++;

                if (v9x_d3d_tnl_stamp[x] != generation) {
                    v9x_d3d_tnl_compact_gather[vertices] = (v9x_u16)x;
                    v9x_d3d_tnl_stamp[x] = generation;
                    v9x_d3d_tnl_remap[x] = (v9x_u16)vertices;
                    ++vertices;
                }
                v9x_d3d_tnl_compact_list[count++] = v9x_d3d_tnl_remap[x];
            }
        }
        v9x_d3d_tnl_compact_send(user, block, layout, two, p0, vertices,
                                 count);
        return;
    }
    for (k = from; k < n; ++k) {
        long corner[3];
        DWORD v;

        if (count + 3ul > V9X_D3D_TNL_COMPACT_INDICES ||
            vertices + 3ul > cap) {
            v9x_d3d_tnl_compact_send(user, block, layout, two, p0, vertices,
                                     count);
            v9x_d3d_tnl_compact_next();
            vertices = 0ul;
            count = 0ul;
        }
        v9x_d3d_tnl_corners(primitive, words, k, &corner[0], &corner[1],
                            &corner[2]);
        for (v = 0ul; v < 3ul; ++v) {
            DWORD x = (DWORD)corner[v];

            if (v9x_d3d_tnl_stamp[x] != v9x_d3d_tnl_generation) {
                v9x_d3d_tnl_compact_gather[vertices] = (v9x_u16)x;
                v9x_d3d_tnl_stamp[x] = v9x_d3d_tnl_generation;
                v9x_d3d_tnl_remap[x] = (v9x_u16)vertices;
                ++vertices;
            }
            v9x_d3d_tnl_compact_list[count++] = v9x_d3d_tnl_remap[x];
        }
    }
    v9x_d3d_tnl_compact_send(user, block, layout, two, p0, vertices, count);
}

static int v9x_d3d_tnl_raw_draw(V9X_D3D_DP2_USER *user,
                                const V9X_DP2_DRAW *draw)
{
    V9X_D3D_CONTEXT *context = user->context;
    V9X_D3D_TNL_BLOCK *block;
    const V9X_D3D_TNL_LAYOUT *layout = user->tnl_layout;
    const v9x_u16 *words = 0;
    const v9x_u8 *p0;
    DWORD n = draw->count;
    DWORD span;
    DWORD stride;
    DWORD k;
    DWORD most;
    DWORD vb = 0ul;
    long off = 0l;
    long lmin = 0l;
    long lmax = 0l;
    int two;

    if (user->ops == 0 || user->ops->draw_tnl_fvf == 0 || layout == 0 ||
        context->tnl == 0 || context->pid != GetCurrentProcessId() ||
        n == 0ul || draw->vertex_stride != layout->stride ||
        layout->stride == 0ul || v9x_d3d_tnl_cpu_needed(user)) {
        return 0;
    }
    stride = layout->stride;
    if (draw->primitive == V9X_D3DPT_TRIANGLELIST) {
        span = n * 3ul;
    } else if (draw->primitive == V9X_D3DPT_TRIANGLESTRIP ||
               draw->primitive == V9X_D3DPT_TRIANGLEFAN) {
        span = n + 2ul;
    } else {
        return 0;
    }
    if (draw->indices == 0) {
        if (draw->first > draw->vertex_count ||
            span > draw->vertex_count - draw->first || span > 65536ul) {
            return 0;
        }
        p0 = draw->vertices + draw->first * stride;
    } else {
        if (draw->index_bytes != 2ul || draw->base < 0l ||
            draw->first > draw->index_count ||
            span > draw->index_count - draw->first ||
            (DWORD)draw->base >= draw->vertex_count ||
            ((DWORD)(draw->indices + draw->first * 2ul) & 1ul) != 0ul) {
            return 0;
        }
        words = (const v9x_u16 *)(draw->indices + draw->first * 2ul);
        p0 = draw->vertices + (DWORD)draw->base * stride;
        /* From a buffer the engine holds on the GPU: the range is every
         * vertex a 16-bit index can name there, so the indices need no
         * scan - the vertex fetch bounds what they read. */
        vb = 0ul;
        if (user->ops->vertex_resident != 0) {
            DWORD reach = draw->vertex_count - (DWORD)draw->base;
            DWORD vb_size = 0ul;

            if (reach > 65536ul) {
                reach = 65536ul;
            }
            if (user->ops->vertex_resident((DWORD)p0, reach * stride, &vb,
                                           &vb_size)) {
                lmin = 0l;
                lmax = (long)reach - 1l;
            } else {
                vb = 0ul;
            }
        }
        if (vb == 0ul) {
            v9x_d3d_u16_range(words, span, &lmin, &lmax);
            if ((DWORD)lmax >= draw->vertex_count - (DWORD)draw->base) {
                return 0;
            }
        }
    }
    /* The widest range a batch takes, in vertices. */
    most = V9X_D3D_TNL_RAW_BYTES / stride;
    if (most > 65535ul) {
        most = 65535ul;
    }
    if (vb != 0ul) {
        most = 65536ul;
    }
    /* Vertices in a buffer the engine holds on the GPU: nothing is
     * copied, so a batch spans whatever its 16-bit indices reach, and
     * gathers from that buffer alone. */
    if (vb == 0ul && words == 0 && user->ops->vertex_resident != 0) {
        const v9x_u8 *lo_at = p0 + lmin * (long)stride;
        DWORD reach = words != 0 ? (DWORD)(lmax - lmin + 1l) : span;
        DWORD vb_size = 0ul;

        if (user->ops->vertex_resident((DWORD)lo_at, reach * stride, &vb,
                                       &vb_size)) {
            most = 65536ul;
        } else {
            vb = 0ul;
        }
    }

    block = (V9X_D3D_TNL_BLOCK *)context->tnl;
    v9x_d3d_dp2_settle(user);
    if (user->run->pending != 0ul) {
        v9x_d3d_dp2_draw_run();
    }
    two = v9x_d3d_dp2_two(user);
    if (block->raw_count != 0ul &&
        (block->two != two || block->ops != user->ops ||
         block->raw_vb != vb ||
         !v9x_d3d_tnl_same_layout(&block->layout, layout))) {
        v9x_d3d_tnl_flush(context);
    }
    /* Joining a batch gathered from elsewhere: this draw's first vertex
     * a whole number of vertices from its reference, or it is drawn. */
    if (block->raw_count != 0ul) {
        long bytes = (long)(p0 - block->raw_ref);

        if (bytes % (long)stride != 0l) {
            v9x_d3d_tnl_flush(context);
        } else {
            off = bytes / (long)stride;
        }
    }
    /* Indices spread wider than a batch spans: the draw compacted whole
     * (v9x_d3d_tnl_compact_draw), after what is gathered. */
    if (words != 0 && lmax - lmin >= (long)most) {
        if (block->raw_count != 0ul) {
            v9x_d3d_tnl_flush(context);
        }
        v9x_d3d_tnl_compact_draw(user, block, layout, two, draw->primitive,
                                 words, p0, 0ul, n);
        return 1;
    }
    if (block->raw_count == 0ul) {
        block->layout = *layout;
        block->two = two;
        block->ops = user->ops;
        block->raw_ref = p0;
        block->raw_vb = vb;
        off = 0l;
    }

    /*
     * The common case at speed: an indexed draw whose whole range fits a
     * batch, or a list or strip, appended in chunks with the chunk's bounds
     * known without looking at each triangle. The loop below is the rest:
     * a fan wider than a batch.
     */
    if (words != 0 || draw->primitive != V9X_D3DPT_TRIANGLEFAN ||
        span <= most) {
        k = 0ul;
        while (k < n) {
            DWORD room = (V9X_D3D_TNL_RAW_INDICES - block->raw_count) / 3ul;
            DWORD chunk = n - k;
            long low;
            long high;
            long *out;
            DWORD t;

            if (words == 0) {
                /* Vertices a chunk of a list or strip spans. */
                DWORD most_tris =
                    draw->primitive == V9X_D3DPT_TRIANGLELIST
                        ? most / 3ul : most - 2ul;

                if (chunk > most_tris) {
                    chunk = most_tris;
                }
            }
            if (chunk > room) {
                chunk = room;
            }
            if (chunk == 0ul) {
                v9x_d3d_tnl_flush(context);
                block->layout = *layout;
                block->two = two;
                block->ops = user->ops;
                block->raw_ref = p0;
                block->raw_vb = vb;
                off = 0l;
                continue;
            }
            if (words != 0) {
                low = off + lmin;
                high = off + lmax;
            } else if (draw->primitive == V9X_D3DPT_TRIANGLELIST) {
                low = off + (long)(k * 3ul);
                high = off + (long)((k + chunk) * 3ul) - 1l;
            } else if (draw->primitive == V9X_D3DPT_TRIANGLESTRIP) {
                low = off + (long)k;
                high = off + (long)(k + chunk + 1ul);
            } else {
                low = off;
                high = off + (long)(k + chunk + 1ul);
            }
            if (block->raw_count != 0ul) {
                long merged_low = low < block->raw_low ? low
                                                       : block->raw_low;
                long merged_high = high > block->raw_high ? high
                                                          : block->raw_high;

                if (merged_high - merged_low >= (long)most) {
                    v9x_d3d_tnl_flush(context);
                    block->layout = *layout;
                    block->two = two;
                    block->ops = user->ops;
                    block->raw_ref = p0;
                    block->raw_vb = vb;
                    off = 0l;
                    continue;
                }
                low = merged_low;
                high = merged_high;
            }
            /* An indexed list's chunk kept as its own indices, while the
             * batch is all such chunks (V9X_D3D_TNL_BLOCK, raw_segs). */
            if (words != 0 && draw->primitive == V9X_D3DPT_TRIANGLELIST &&
                (block->raw_count == 0ul || block->raw_segs != 0ul) &&
                block->raw_segs < V9X_D3D_TNL_RAW_SEGS) {
                DWORD s = block->raw_segs++;

                block->raw_seg_words[s] = words + k * 3ul;
                block->raw_seg_count[s] = chunk * 3ul;
                block->raw_seg_off[s] = off;
                block->raw_count += chunk * 3ul;
                block->raw_low = low;
                block->raw_high = high;
                k += chunk;
                continue;
            }
            if (block->raw_segs != 0ul) {
                v9x_d3d_tnl_raw_unseg(block);
            }
            out = &block->raw_index[block->raw_count];
            if (draw->primitive == V9X_D3DPT_TRIANGLELIST) {
                DWORD first_index = k * 3ul;

                if (words != 0) {
                    v9x_d3d_u16_widen(out, words + first_index, chunk * 3ul,
                                      off);
                } else {
                    for (t = 0ul; t < chunk * 3ul; ++t) {
                        out[t] = off + (long)(first_index + t);
                    }
                }
            } else if (draw->primitive == V9X_D3DPT_TRIANGLESTRIP) {
                for (t = 0ul; t < chunk; ++t) {
                    DWORD i = k + t;
                    DWORD swap = i & 1ul;

                    if (words != 0) {
                        out[t * 3ul] = off + (long)words[i + swap];
                        out[t * 3ul + 1ul] = off + (long)words[i + 1ul - swap];
                        out[t * 3ul + 2ul] = off + (long)words[i + 2ul];
                    } else {
                        out[t * 3ul] = off + (long)(i + swap);
                        out[t * 3ul + 1ul] = off + (long)(i + 1ul - swap);
                        out[t * 3ul + 2ul] = off + (long)(i + 2ul);
                    }
                }
            } else {
                for (t = 0ul; t < chunk; ++t) {
                    DWORD i = k + t;

                    if (words != 0) {
                        out[t * 3ul] = off + (long)words[0];
                        out[t * 3ul + 1ul] = off + (long)words[i + 1ul];
                        out[t * 3ul + 2ul] = off + (long)words[i + 2ul];
                    } else {
                        out[t * 3ul] = off;
                        out[t * 3ul + 1ul] = off + (long)(i + 1ul);
                        out[t * 3ul + 2ul] = off + (long)(i + 2ul);
                    }
                }
            }
            block->raw_count += chunk * 3ul;
            block->raw_low = low;
            block->raw_high = high;
            k += chunk;
        }
        return 1;
    }

    for (k = 0ul; k < n; ++k) {
        DWORD ia;
        DWORD ib;
        DWORD ic;
        long a;
        long b;
        long c;
        long tmin;
        long tmax;
        long low;
        long high;

        if (draw->primitive == V9X_D3DPT_TRIANGLELIST) {
            ia = k * 3ul;
            ib = ia + 1ul;
            ic = ia + 2ul;
        } else if (draw->primitive == V9X_D3DPT_TRIANGLESTRIP) {
            ia = k + (k & 1ul);
            ib = k + 1ul - (k & 1ul);
            ic = k + 2ul;
        } else {
            ia = 0ul;
            ib = k + 1ul;
            ic = k + 2ul;
        }
        if (words != 0) {
            a = (long)words[ia];
            b = (long)words[ib];
            c = (long)words[ic];
        } else {
            a = (long)ia;
            b = (long)ib;
            c = (long)ic;
        }
        tmin = a < b ? a : b;
        tmin = c < tmin ? c : tmin;
        tmax = a > b ? a : b;
        tmax = c > tmax ? c : tmax;
        if (tmax - tmin >= (long)most) {
            /* Wider than a batch: the rest of the draw compacted, after
             * what is gathered, to keep the order. */
            if (block->raw_count != 0ul) {
                v9x_d3d_tnl_flush(context);
            }
            v9x_d3d_tnl_compact_draw(user, block, layout, two,
                                     draw->primitive, words, p0, k, n);
            return 1;
        }
        if (block->raw_count == 0ul) {
            /* A batch of this draw's own, from its first vertex. */
            block->layout = *layout;
            block->two = two;
            block->ops = user->ops;
            block->raw_ref = p0;
            block->raw_vb = vb;
            off = 0l;
            low = tmin;
            high = tmax;
        } else {
            low = off + tmin < block->raw_low ? off + tmin : block->raw_low;
            high = off + tmax > block->raw_high ? off + tmax
                                                : block->raw_high;
        }
        if (block->raw_count + 3ul > V9X_D3D_TNL_RAW_INDICES ||
            high - low >= (long)most) {
            v9x_d3d_tnl_flush(context);
            block->layout = *layout;
            block->two = two;
            block->ops = user->ops;
            block->raw_ref = p0;
            block->raw_vb = vb;
            off = 0l;
            low = tmin;
            high = tmax;
        }
        if (block->raw_segs != 0ul) {
            v9x_d3d_tnl_raw_unseg(block);
        }
        block->raw_index[block->raw_count] = off + a;
        block->raw_index[block->raw_count + 1ul] = off + b;
        block->raw_index[block->raw_count + 2ul] = off + c;
        block->raw_count += 3ul;
        block->raw_low = low;
        block->raw_high = high;
    }
    return 1;
}

static void v9x_d3d_tnl_triangle(V9X_D3D_DP2_USER *user, const v9x_u8 *a,
                                 const v9x_u8 *b, const v9x_u8 *c)
{
    V9X_D3D_CONTEXT *context = user->context;
    V9X_D3D_TNL_BLOCK *block = (V9X_D3D_TNL_BLOCK *)context->tnl;
    const v9x_u8 *corner[3];
    DWORD i;

    /* Blended, or clipped to a user plane: the CPU's. */
    if (v9x_d3d_tnl_cpu_needed(user)) {
        v9x_d3d_tnl_cpu_prim(user, a, b, c);
        return;
    }

    if (user->ops != 0 && user->ops->draw_tnl_fvf != 0) {
        v9x_d3d_tnl_raw_triangle(user, a, b, c);
        return;
    }
    v9x_d3d_dp2_settle(user);
    if (user->run->pending != 0ul) {
        v9x_d3d_dp2_draw_run();
    }
    if (block->index_count != 0ul &&
        (block->vertex_count + 3ul > V9X_D3D_TNL_BATCH_VERTICES ||
         block->index_count + 3ul > V9X_D3D_TNL_BATCH_INDICES)) {
        v9x_d3d_tnl_flush(context);
    }
    if (block->index_count == 0ul) {
        block->layout = *user->tnl_layout;
        block->two = v9x_d3d_dp2_two(user);
        block->ops = user->ops;
    }
    corner[0] = a;
    corner[1] = b;
    corner[2] = c;
    for (i = 0ul; i < 3ul; ++i) {
        DWORD slot = ((DWORD)corner[i] >> 2) % V9X_D3D_TNL_CACHE;
        DWORD index;

        if (block->cache_source[slot] == corner[i]) {
            index = block->cache_index[slot];
        } else {
            index = block->vertex_count++;
            v9x_d3d_tnl_vertex(&block->layout, context->stage_texcoord,
                               context->stage1_texcoord, corner[i],
                               (v9x_u8 *)&block->vertices[index],
                               &block->normals[index * 3ul],
                               block->two ? &block->uv1[index * 2ul] : 0);
            block->cache_source[slot] = corner[i];
            block->cache_index[slot] = (v9x_u16)index;
        }
        block->indices[block->index_count++] = (v9x_u16)index;
    }
}

/*
 * DDI 7's bump, DOT3 and cube stages (2026-12-19): drawn through the
 * stages' own ps.1.1 program, as DDI 8's are (v9x_d3d_ps_fixed_shader),
 * on an engine that runs pixel shaders. Before, a DDI 7 process was not
 * told of BUMPENVMAP, DOTPRODUCT3 or cube maps, and a cube stage it set
 * anyway was refused. The program is decided again only after a state
 * changes, or after the program table took a new program (its slots are
 * reused round). Pre-transformed vertices go to the shader batch as they
 * are; object-space ones through the CPU path (v9x_d3d_cpu_draw), which
 * hands its triangles to the same batch. Points and lines draw as before.
 */
static v9x_u32 v9x_d3d_ps_fixed_next;
static const V9X_D3D_PS_SHADER *v9x_d3d_ps_fixed_shader(
    const V9X_D3D_ENGINE_OPS *ops, V9X_D3D_CONTEXT *context);
static v9x_u32 v9x_d3d_cpu_draw(V9X_D3D_DP2_USER *user,
                                const V9X_D3D_ENGINE_OPS *ops,
                                const V9X_D3D_PS_SHADER *shader,
                                const V9X_D3D_PS9_SHADER *shader9,
                                const V9X_DP2_FVF *layout,
                                const V9X_D3D_TNL_LAYOUT *tnl_layout,
                                const V9X_DP2_DRAW *draw,
                                V9X_DP2_RESULT *result);
static void v9x_d3d_ps_begin(const V9X_D3D_ENGINE_OPS *ops,
                             V9X_D3D_CONTEXT *context,
                             const V9X_D3D_PS_SHADER *shader,
                             const V9X_DP2_FVF *layout,
                             const V9X_DP2_SINK *walk, V9X_DP2_SINK *sink);
static void v9x_d3d_ps_flush(void);
static void v9x_d3d_tnl_flush(V9X_D3D_CONTEXT *context);

static const V9X_D3D_PS_SHADER *v9x_d3d_ddi7_fixed(V9X_D3D_DP2_USER *user)
{
    V9X_D3D_CONTEXT *context = user->context;

    if (context->ddi7 == 0ul || context->ddi8 != 0ul || user->ops == 0 ||
        user->ops->draw_shader == 0) {
        return 0;
    }
    if (context->fixed_seen != context->fixed_serial ||
        (context->fixed_shader != 0 &&
         context->fixed_generation != v9x_d3d_ps_fixed_next)) {
        context->fixed_shader = v9x_d3d_ps_fixed_shader(user->ops, context);
        context->fixed_seen = context->fixed_serial;
        context->fixed_generation = v9x_d3d_ps_fixed_next;
    }
    return (const V9X_D3D_PS_SHADER *)context->fixed_shader;
}

/* One primitive run of the walker's under that program, indexed by 16-bit
 * `indices` when they are given; 0 when the stages do not need it, and
 * the caller draws as before. */
static int v9x_d3d_ddi7_fixed_run(V9X_D3D_DP2_USER *user, DWORD primitive,
                                  const v9x_u8 *first, DWORD count,
                                  DWORD vertices, const v9x_u8 *indices,
                                  DWORD index_count)
{
    const V9X_D3D_PS_SHADER *shader = v9x_d3d_ddi7_fixed(user);
    V9X_D3D_CONTEXT *context = user->context;
    V9X_DP2_DRAW draw;
    V9X_DP2_RESULT result;

    if (shader == 0) {
        return 0;
    }
    if (count == 0ul) {
        return 1;
    }
    draw.primitive = primitive;
    draw.count = count;
    draw.vertices = first;
    draw.vertex_count = vertices;
    draw.vertex_stride = user->tnl_layout != 0 ? user->tnl_layout->stride
                                               : user->layout->stride;
    draw.first = 0ul;
    draw.base = 0l;
    draw.indices = indices;
    draw.index_count = index_count;
    draw.index_bytes = indices != 0 ? 2ul : 0ul;
    result.triangles = 0ul;
    result.points = 0ul;
    result.lines = 0ul;
    result.undrawn = 0ul;
    if (user->tnl_layout != 0) {
        V9X_DP2_FVF cpu_layout;

        if (context->tnl == 0 ||
            !v9x_dp2_fvf_layout(V9X_D3D_TNL_CPU_FVF, &cpu_layout)) {
            return 0;
        }
        v9x_d3d_tnl_flush(context);
        (void)v9x_d3d_cpu_draw(user, user->ops, shader, 0, &cpu_layout,
                               user->tnl_layout, &draw, &result);
    } else {
        V9X_DP2_SINK sink;

        v9x_d3d_dp2_draw_run();
        v9x_d3d_ps_begin(user->ops, context, shader, user->layout,
                         user->sink, &sink);
        (void)v9x_dp2_draw(&draw, &sink, &result);
        v9x_d3d_ps_flush();
    }
    return 1;
}

static int v9x_d3d_ddi7_fixed_draw(V9X_D3D_DP2_USER *user, DWORD primitive,
                                   const v9x_u8 *first, DWORD count,
                                   DWORD vertices)
{
    return v9x_d3d_ddi7_fixed_run(user, primitive, first, count, vertices,
                                  0, 0ul);
}

/* An indexed list under the program whole, as the DDI 8 path takes one
 * (the T&L kernels or the CPU path); walked a triangle at a time instead,
 * each a draw of its own, 3DMark 2000's one-pass emboss ran at a quarter
 * of its two-pass rate. */
static int v9x_d3d_ddi7_fixed_indexed(V9X_D3D_DP2_USER *user,
                                      const v9x_u8 *first,
                                      const v9x_u16 *words,
                                      DWORD triangles)
{
    DWORD largest = 0ul;
    DWORD k;

    if (first == 0 || words == 0 || triangles == 0ul ||
        ((DWORD)words & 1ul) != 0ul) {
        return 0;
    }
    for (k = 0ul; k < triangles * 3ul; ++k) {
        if ((DWORD)words[k] > largest) {
            largest = (DWORD)words[k];
        }
    }
    return v9x_d3d_ddi7_fixed_run(user, V9X_D3DPT_TRIANGLELIST, first,
                                  triangles, largest + 1ul,
                                  (const v9x_u8 *)words, triangles * 3ul);
}

/* Converted triangles go to the run this many at a time. */
#define V9X_D3D_DP2_CONVERT 16ul

/* A list, a fan or a quad into the run, with stage 1's pairs when there
 * are any. */
static void v9x_d3d_dp2_append_list(V9X_D3D_DP2_USER *user,
                                    const V9X_R3D_VERTEX *vertices,
                                    const float *pairs, v9x_u32 triangles)
{
    if (pairs != 0) {
        (void)v9x_r3d_records_append_list_uv1(user->run, vertices, pairs,
                                              triangles);
    } else {
        (void)v9x_r3d_records_append_list(user->run, vertices, triangles);
    }
}

static void v9x_d3d_dp2_list(void *opaque, const v9x_u8 *first,
                             v9x_u32 triangles)
{
    V9X_D3D_DP2_USER *user = (V9X_D3D_DP2_USER *)opaque;
    V9X_R3D_VERTEX converted[V9X_D3D_DP2_CONVERT * 3ul];
    float pairs[V9X_D3D_DP2_CONVERT * 3ul * 2ul];
    int two;

    if (v9x_d3d_ddi7_fixed_draw(user, V9X_D3DPT_TRIANGLELIST, first,
                                triangles, triangles * 3ul)) {
        return;
    }
    if (user->tnl_layout != 0) {
        v9x_u32 stride = user->tnl_layout->stride;

        for (; triangles != 0ul; --triangles, first += 3ul * stride) {
            v9x_d3d_tnl_triangle(user, first, first + stride,
                                 first + 2ul * stride);
        }
        return;
    }
    v9x_d3d_dp2_settle(user);
    two = v9x_d3d_dp2_two(user);
    if (user->fvf == 0 && !two) {
        (void)v9x_r3d_records_append_list(user->run,
                                          (const V9X_R3D_VERTEX *)first,
                                          triangles);
        return;
    }
    while (triangles != 0ul) {
        v9x_u32 n = triangles < V9X_D3D_DP2_CONVERT ? triangles
                                                    : V9X_D3D_DP2_CONVERT;
        v9x_u32 i;

        for (i = 0ul; i < n * 3ul; ++i) {
            v9x_d3d_dp2_vertex(user, first, &converted[i]);
            if (two) {
                v9x_d3d_dp2_pair(user, first, &pairs[i * 2ul]);
            }
            first += user->layout->stride;
        }
        v9x_d3d_dp2_append_list(user, converted, two ? pairs : 0, n);
        triangles -= n;
    }
}

static void v9x_d3d_dp2_fan(void *opaque, const v9x_u8 *first,
                            v9x_u32 vertices)
{
    V9X_D3D_DP2_USER *user = (V9X_D3D_DP2_USER *)opaque;
    V9X_R3D_VERTEX converted[V9X_D3D_DP2_CONVERT + 2ul];
    float pairs[(V9X_D3D_DP2_CONVERT + 2ul) * 2ul];
    v9x_u32 done;
    int two;

    if (v9x_d3d_ddi7_fixed_draw(user, V9X_D3DPT_TRIANGLEFAN, first,
                                vertices >= 3ul ? vertices - 2ul : 0ul,
                                vertices)) {
        return;
    }

    if (user->tnl_layout != 0) {
        v9x_u32 stride = user->tnl_layout->stride;

        for (done = 1ul; done + 1ul < vertices; ++done) {
            /* The hub last, as v9x_r3d_records_append_fan. */
            v9x_d3d_tnl_triangle(user, first + done * stride,
                                 first + (done + 1ul) * stride, first);
        }
        return;
    }
    v9x_d3d_dp2_settle(user);
    two = v9x_d3d_dp2_two(user);
    if (user->fvf == 0 && !two) {
        (void)v9x_r3d_records_append_fan(user->run,
                                         (const V9X_R3D_VERTEX *)first,
                                         vertices);
        return;
    }
    if (vertices < 3ul) {
        return;
    }
    /* Pieces of the fan that each restart at its hub and overlap the
     * previous piece by one edge vertex. */
    v9x_d3d_dp2_vertex(user, first, &converted[0]);
    if (two) {
        v9x_d3d_dp2_pair(user, first, &pairs[0]);
    }
    done = 1ul;
    while (done + 1ul < vertices) {
        v9x_u32 n = vertices - done;
        v9x_u32 i;

        if (n > V9X_D3D_DP2_CONVERT + 1ul) {
            n = V9X_D3D_DP2_CONVERT + 1ul;
        }
        for (i = 0ul; i < n; ++i) {
            const v9x_u8 *source = first + (done + i) * user->layout->stride;

            v9x_d3d_dp2_vertex(user, source, &converted[1ul + i]);
            if (two) {
                v9x_d3d_dp2_pair(user, source, &pairs[(1ul + i) * 2ul]);
            }
        }
        if (two) {
            (void)v9x_r3d_records_append_fan_uv1(user->run, converted, pairs,
                                                 n + 1ul);
        } else {
            (void)v9x_r3d_records_append_fan(user->run, converted, n + 1ul);
        }
        done += n - 1ul;
    }
}

static void v9x_d3d_dp2_triangle(void *opaque, const v9x_u8 *a,
                                 const v9x_u8 *b, const v9x_u8 *c)
{
    V9X_D3D_DP2_USER *user = (V9X_D3D_DP2_USER *)opaque;
    V9X_R3D_VERTEX triangle[3];
    float pairs[6];
    int two;

    /* Under DDI 7's stage program: the three corners side by side, as a
     * one-triangle list. */
    if (v9x_d3d_ddi7_fixed(user) != 0) {
        static v9x_u8 corners[3ul * 512ul];
        DWORD stride = user->tnl_layout != 0 ? user->tnl_layout->stride
                                             : user->layout->stride;
        DWORD k;

        if (stride != 0ul && stride <= 512ul) {
            for (k = 0ul; k < stride; ++k) {
                corners[k] = a[k];
                corners[stride + k] = b[k];
                corners[2ul * stride + k] = c[k];
            }
            if (v9x_d3d_ddi7_fixed_draw(user, V9X_D3DPT_TRIANGLELIST,
                                        corners, 1ul, 3ul)) {
                return;
            }
        }
    }

    if (user->tnl_layout != 0) {
        v9x_d3d_tnl_triangle(user, a, b, c);
        return;
    }
    v9x_d3d_dp2_settle(user);
    two = v9x_d3d_dp2_two(user);
    v9x_d3d_dp2_vertex(user, a, &triangle[0]);
    v9x_d3d_dp2_vertex(user, b, &triangle[1]);
    v9x_d3d_dp2_vertex(user, c, &triangle[2]);
    if (two) {
        v9x_d3d_dp2_pair(user, a, &pairs[0]);
        v9x_d3d_dp2_pair(user, b, &pairs[2]);
        v9x_d3d_dp2_pair(user, c, &pairs[4]);
    }
    v9x_d3d_dp2_append_list(user, triangle, two ? pairs : 0, 1ul);
}

/*
 * An INDEXEDTRIANGLELIST2 whole, to an engine that takes indices
 * (ops->draw_indexed): the Rage 128 copies the vertices once into its AGP
 * area and walks the indices in the ring, where the expansion settled,
 * converted and appended each triangle on its own (3DMark 2000 at DDI 6:
 * 1.2M such records carrying 52.6M triangles on A8U4I5, 2026-10-24).
 * The pending run is drawn first, so the order of the stream is kept.
 * Declined, with nothing drawn, for two stages, table fog (which rewrites
 * each vertex), a converted record past the gather's vertices, and
 * whatever the engine declines; the walker then expands it as before.
 *
 * A converted record's vertices go to v9x_d3d_gather, the DX5 paths'
 * scratch: free here, since no DX5 entry runs inside a DrawPrimitives2
 * call and the run being drawn reads its own storage.
 *
 * An engine whose limits name indexed_pool_vertices (the Oland) takes
 * converted pools that large, from v9x_d3d_dp2_pool, and with
 * indexed_two_units two-stage calls too, stage 1's pairs per pool vertex
 * beside it. Only the vertices the indices name are converted, each once,
 * in the order first named, and the indices are rewritten to them
 * (v9x_d3d_dp2_compact). 3DMark 2001 SE sent 463 M triangles in 5.7 M
 * records through the expansion, which converted each shared vertex once
 * for every triangle using it (docs\decisions\
 * 2026-11-18-gcn-batch-cost.md).
 */
#define V9X_D3D_DP2_GATHER_VERTICES (V9X_D3D_INDEXED_BATCH * 3ul)
#define V9X_D3D_DP2_POOL_MAX        8192ul
#define V9X_D3D_DP2_REBASE_MAX      49152ul
/* Every 16-bit index. */
#define V9X_D3D_DP2_INDEX_RANGE     65536ul

static V9X_R3D_VERTEX v9x_d3d_dp2_pool[V9X_D3D_DP2_POOL_MAX];
static float v9x_d3d_dp2_pool_uv1[V9X_D3D_DP2_POOL_MAX * 2ul];
static v9x_u16 v9x_d3d_dp2_rebased[V9X_D3D_DP2_REBASE_MAX];
/* Which call last named each source vertex, and its place in that call's
 * pool: a call is a new generation, so nothing is cleared between calls. */
static DWORD v9x_d3d_dp2_named[V9X_D3D_DP2_INDEX_RANGE];
static v9x_u16 v9x_d3d_dp2_place[V9X_D3D_DP2_INDEX_RANGE];
static DWORD v9x_d3d_dp2_generation;

/*
 * The vertices count indices name, converted once each into
 * v9x_d3d_dp2_pool (and their pairs, two nonzero) in the order first
 * named, and the indices rewritten to them in v9x_d3d_dp2_rebased. The
 * pool's vertex count, or 0 when it would pass pool_max.
 */
static DWORD v9x_d3d_dp2_compact(const V9X_D3D_DP2_USER *user,
                                 const v9x_u8 *first, const v9x_u16 *words,
                                 DWORD count, DWORD pool_max, int two)
{
    DWORD used = 0ul;
    DWORD index;

    if (++v9x_d3d_dp2_generation == 0ul) {
        for (index = 0ul; index < V9X_D3D_DP2_INDEX_RANGE; ++index) {
            v9x_d3d_dp2_named[index] = 0ul;
        }
        v9x_d3d_dp2_generation = 1ul;
    }
    for (index = 0ul; index < count; ++index) {
        DWORD source = (DWORD)words[index];

        if (v9x_d3d_dp2_named[source] != v9x_d3d_dp2_generation) {
            const v9x_u8 *vertex = first + source * user->layout->stride;

            if (used == pool_max) {
                return 0ul;
            }
            v9x_d3d_dp2_named[source] = v9x_d3d_dp2_generation;
            v9x_d3d_dp2_place[source] = (v9x_u16)used;
            v9x_d3d_dp2_vertex(user, vertex, &v9x_d3d_dp2_pool[used]);
            if (two) {
                v9x_d3d_dp2_pair(user, vertex,
                                 &v9x_d3d_dp2_pool_uv1[used * 2ul]);
            }
            ++used;
        }
        v9x_d3d_dp2_rebased[index] = v9x_d3d_dp2_place[source];
    }
    return used;
}

/*
 * An indexed list of object-space vertices to an engine that transforms
 * them as they lie (ops->draw_tnl_fvf, 2026-12-18), under the context's
 * T&L state now: the gathered batch and the pending run drawn first, so
 * the stream's order holds, then the key and constants built for this
 * draw. 1 when drawn; 0 declined, nothing drawn, for the gather.
 */
static int v9x_d3d_tnl_fvf_draw(V9X_D3D_DP2_USER *user, const v9x_u8 *first,
                                const v9x_u16 *words, DWORD count)
{
    const V9X_D3D_ENGINE_OPS *ops = user->ops;
    V9X_D3D_CONTEXT *context = user->context;
    V9X_D3D_TNL_BLOCK *block;
    DWORD low = V9X_D3D_FVF_NONE;
    DWORD high = 0ul;

    if (ops == 0 || ops->draw_tnl_fvf == 0 || user->tnl_layout == 0 ||
        context->tnl == 0 || context->pid != GetCurrentProcessId() ||
        count == 0ul || v9x_d3d_tnl_cpu_needed(user)) {
        return 0;
    }
    block = (V9X_D3D_TNL_BLOCK *)context->tnl;
    v9x_d3d_tnl_flush(context);
    v9x_d3d_dp2_settle(user);
    if (user->run->pending != 0ul) {
        v9x_d3d_dp2_draw_run();
    }
    if ((const v9x_u8 *)words == v9x_dp2_range_of) {
        low = v9x_dp2_range_low;
        high = v9x_dp2_range_high;
    }
    if (v9x_d3d_tnl_fvf_send(ops, context, block, user->tnl_layout,
                             v9x_d3d_dp2_two(user), first, words, count, low,
                             high, 0) < 0) {
        return 0;
    }
    ++block->batches;
    block->triangles += count / 3ul;
    return 1;
}

static int v9x_d3d_dp2_indexed_list(void *opaque, const v9x_u8 *first,
                                    v9x_u32 base, const v9x_u8 *indices,
                                    v9x_u32 triangles)
{
    V9X_D3D_DP2_USER *user = (V9X_D3D_DP2_USER *)opaque;
    const V9X_D3D_ENGINE_OPS *ops = user->ops;
    V9X_D3D_CONTEXT *context = user->context;
    const v9x_u16 *words = (const v9x_u16 *)indices;
    const V9X_R3D_VERTEX *pool;
    DWORD count = triangles * 3ul;
    DWORD pool_max;
    DWORD used;
    DWORD last = 0ul;
    DWORD index;
    int two;

    (void)base;
    /* Under DDI 7's stage program: the list whole, else the walker's
     * triangle calls. */
    if (v9x_d3d_ddi7_fixed(user) != 0) {
        return v9x_d3d_ddi7_fixed_indexed(user, first, words, triangles);
    }
    /* Object-space vertices: as they lie where the engine transforms them
     * so (v9x_d3d_tnl_fvf_draw), else the walker's triangle calls, which
     * the T&L batch takes with its vertex cache. */
    if (first != 0 && user->tnl_layout != 0) {
        return v9x_d3d_tnl_fvf_draw(user, first, words, triangles * 3ul);
    }
    if (first == 0 || ops == 0 || !v9x_d3d_takes_indexed(ops) ||
        user->tnl_layout != 0) {
        return 0;
    }
    v9x_d3d_dp2_settle(user);
    two = v9x_d3d_dp2_two(user);
    if ((two && ops->limits->indexed_two_units == 0ul) ||
        v9x_d3d_rewrites_vertices(context)) {
        return 0;
    }
    if (count == 0ul) {
        return 0;
    }
    /* An engine that fetches the vertices as they lie (2026-12-18), for
     * what needs no change to them but a projected stage's divide, which
     * it does as it copies (source.project): D3DCOLOR colours, no depth
     * cut. Declined, the pool path below converts as before. */
    if (ops->draw_indexed_fvf != 0 && user->layout != 0 &&
        user->layout->diffuse_floats == 0ul &&
        user->layout->specular_floats == 0ul &&
        !v9x_d3d_depth_clipped(context)) {
        const V9X_DP2_FVF *layout = user->layout;
        V9X_D3D_FVF_SOURCE source;
        DWORD unit;

        source.vertices = first;
        source.stride = layout->stride;
        source.normal = V9X_D3D_FVF_NONE;
        source.constants_serial = 0ul;
        source.gather = 0;
        source.points = 0ul;
        source.psize = V9X_D3D_FVF_NONE;
        source.sprite = 0ul;
        source.tex23[0] = V9X_D3D_FVF_NONE;
        source.tex23[1] = V9X_D3D_FVF_NONE;
        source.tex23_floats[0] = 0ul;
        source.tex23_floats[1] = 0ul;
        /* The walker's own pass found the list's bounds. */
        source.index_low = V9X_D3D_FVF_NONE;
        source.index_high = 0ul;
        if ((const v9x_u8 *)words == v9x_dp2_range_of) {
            source.index_low = v9x_dp2_range_low;
            source.index_high = v9x_dp2_range_high;
        }
        source.diffuse = layout->diffuse != V9X_DP2_FVF_ABSENT
                             ? layout->diffuse : V9X_D3D_FVF_NONE;
        source.specular = layout->specular != V9X_DP2_FVF_ABSENT
                              ? layout->specular : V9X_D3D_FVF_NONE;
        /* Each stage's set as v9x_dp2_fvf_convert_set and
         * v9x_dp2_fvf_texcoords read it: the stage's own if the vertex has
         * it, else set 0. The TL vertex itself (user->fvf null) is copied
         * whole, its one pair for stage 0 whatever TEXCOORDINDEX says. */
        for (unit = 0ul; unit < 2ul; ++unit) {
            DWORD set = unit == 0ul ? context->stage_texcoord
                                    : context->stage1_texcoord;

            DWORD ttff = unit == 0ul ? context->stage_ttff
                                     : context->stage1_ttff;
            DWORD count = ttff & V9X_DP2_TTFF_COUNT_MASK;

            source.tex[unit] = V9X_D3D_FVF_NONE;
            source.tex_floats[unit] = 0ul;
            source.project[unit] = V9X_D3D_FVF_NONE;
            if (unit == 0ul && user->fvf == 0) {
                set = 0ul;
            }
            if (set >= layout->tex_sets) {
                set = 0ul;
            }
            if (layout->tex_sets != 0ul &&
                layout->tex[set] != V9X_DP2_FVF_ABSENT &&
                layout->tex_floats[set] != 0ul) {
                source.tex[unit] = layout->tex[set];
                source.tex_floats[unit] =
                    layout->tex_floats[set] >= 2ul ? 2ul : 1ul;
                /* v9x_dp2_fvf_project's rule: a count of 2 to 4 that the
                 * set has floats for. */
                if ((ttff & V9X_DP2_TTFF_PROJECTED) != 0ul &&
                    count >= 2ul && count <= 4ul &&
                    layout->tex_floats[set] >= count) {
                    source.project[unit] =
                        layout->tex[set] + (count - 1ul) * 4ul;
                }
            }
        }
        if (user->run->pending != 0ul) {
            v9x_d3d_dp2_draw_run();
        }
        if (v9x_d3d_draw_indexed_fvf_whole(ops, context, &source, words,
                                           count, two) >= 0) {
            return 1;
        }
    }
    pool_max = ops->limits->indexed_pool_vertices;
    if (pool_max != 0ul) {
        /* The opted-in engines: only the named vertices, compacted. */
        if (pool_max > V9X_D3D_DP2_POOL_MAX) {
            pool_max = V9X_D3D_DP2_POOL_MAX;
        }
        if (count > V9X_D3D_DP2_REBASE_MAX) {
            return 0;
        }
        used = v9x_d3d_dp2_compact(user, first, words, count, pool_max, two);
        if (used == 0ul) {
            ++v9x_hal->d3d_diagnostics.indexed_decline[
                V9X_D3D_INDEXED_DECLINE_RANGE];
            return 0;
        }
        /* A vertex outside 0 <= z <= 1 under the depth cut (slice 5f6):
         * the walker's triangles, which the run cuts. */
        if (v9x_d3d_depth_clipped(context) &&
            !v9x_r3d_depth_inside(v9x_d3d_dp2_pool, used)) {
            return 0;
        }
        if (user->run->pending != 0ul) {
            v9x_d3d_dp2_draw_run();
        }
        return v9x_d3d_draw_indexed_whole(ops, context, v9x_d3d_dp2_pool,
                                          used, v9x_d3d_dp2_rebased, count,
                                          0, two ? v9x_d3d_dp2_pool_uv1
                                                 : 0) >= 0;
    }

    /* The engines as they were: the shared gather, from vertex 0. */
    for (index = 0ul; index < count; ++index) {
        if ((DWORD)words[index] > last) {
            last = (DWORD)words[index];
        }
    }
    if (user->fvf == 0) {
        pool = (const V9X_R3D_VERTEX *)first;
    } else {
        if (last >= V9X_D3D_DP2_GATHER_VERTICES) {
            ++v9x_hal->d3d_diagnostics.indexed_decline[
                V9X_D3D_INDEXED_DECLINE_RANGE];
            return 0;
        }
        for (index = 0ul; index <= last; ++index) {
            v9x_d3d_dp2_vertex(user, first + index * user->layout->stride,
                               (V9X_R3D_VERTEX *)&v9x_d3d_gather[index]);
        }
        pool = (const V9X_R3D_VERTEX *)v9x_d3d_gather;
    }
    if (v9x_d3d_depth_clipped(context) &&
        !v9x_r3d_depth_inside(pool, last + 1ul)) {
        return 0;
    }
    if (user->run->pending != 0ul) {
        v9x_d3d_dp2_draw_run();
    }
    return v9x_d3d_draw_indexed_whole(ops, context, pool, last + 1ul, words,
                                      count, 0, 0) >= 0;
}

/*
 * Points and lines, as one-pixel quads (v9x_dp2_line_quad says how): no
 * engine here has a line primitive, and DrawPrimitives2 is the first path
 * that is sent them. A line has no back, so a quad triangle the context's
 * cull mode would remove is turned round instead: two of its vertices
 * swap, and the first, the one flat shading reads, stays where it is.
 * pairs, when there are any, are the quad's stage-1 pairs and swap with
 * their vertices.
 */
static void v9x_d3d_dp2_quad(V9X_D3D_DP2_USER *user, V9X_R3D_VERTEX *quad,
                             float *pairs, v9x_u32 triangles)
{
    v9x_u32 t;

    for (t = 0ul; t < triangles; ++t) {
        V9X_R3D_VERTEX *tri = quad + t * 3ul;

        if (v9x_d3d_triangle_culled(user->context,
                                    (const V9X_D3DTLVERTEX *)tri)) {
            V9X_R3D_VERTEX swap = tri[1];

            tri[1] = tri[2];
            tri[2] = swap;
            if (pairs != 0) {
                float *pair = pairs + t * 6ul;
                float u = pair[2];
                float v = pair[3];

                pair[2] = pair[4];
                pair[3] = pair[5];
                pair[4] = u;
                pair[5] = v;
            }
        }
    }
    if (triangles != 0ul) {
        v9x_d3d_dp2_append_list(user, quad, pairs, triangles);
    }
}

/* v9x_dp2_line_quad's corners come from the ends as A A B A B B. */
static const v9x_u8 v9x_d3d_dp2_line_corner[6] = { 0u, 0u, 1u, 0u, 1u, 1u };

static void v9x_d3d_dp2_line(void *opaque, const v9x_u8 *a, const v9x_u8 *b);
static void v9x_d3d_dp2_point(void *opaque, const v9x_u8 *v);
static void v9x_d3d_dp2_triangle(void *opaque, const v9x_u8 *a,
                                 const v9x_u8 *b, const v9x_u8 *c);

/* Whether an object-space draw under the T&L device needs the CPU: it
 * blends, or it clips to a user plane. */
static int v9x_d3d_tnl_cpu_needed(const V9X_D3D_DP2_USER *user)
{
    const V9X_D3D_TNL_BLOCK *block =
        (const V9X_D3D_TNL_BLOCK *)user->context->tnl;

    return block != 0 && user->tnl_layout != 0 &&
           (v9x_d3d_tnl_blends(&block->state, user->tnl_layout) ||
            v9x_d3d_tnl_clips(&block->state));
}

/*
 * An object-space point (b null), line (c null) or triangle under the T&L
 * device, through the walker - DDI 7's DrawPrimitives2, or a DDI 8 draw
 * the CPU path did not take: transformed on the CPU (d3d_tnl_cpu.h),
 * clipped to the depth and user planes, and drawn as the pre-transformed
 * primitive it becomes, its stages reading set s as the CPU path writes
 * them. The setup is kept while the T&L state, the format and the
 * viewport are the same. Points and lines were counted undrawn until
 * 2026-12-18; triangles that blend or clip to a user plane go this way
 * since then.
 */
static void v9x_d3d_tnl_cpu_prim(V9X_D3D_DP2_USER *user, const v9x_u8 *a,
                                 const v9x_u8 *b, const v9x_u8 *c)
{
    static V9X_D3D_TNL_CPU cpu;
    static const V9X_D3D_TNL_BLOCK *cpu_block;
    static DWORD cpu_serial;
    static V9X_D3D_TNL_LAYOUT cpu_layout;
    static DWORD cpu_size;
    static v9x_u8 out[3ul * V9X_D3D_TNL_CPU_STRIDE];
    V9X_D3D_CONTEXT *context = user->context;
    V9X_D3D_TNL_BLOCK *block = (V9X_D3D_TNL_BLOCK *)context->tnl;
    const V9X_D3D_TNL_LAYOUT *tnl_layout = user->tnl_layout;
    const V9X_DP2_FVF *saved_fvf = user->fvf;
    const V9X_DP2_FVF *saved_layout = user->layout;
    DWORD saved_set0 = context->stage_texcoord;
    DWORD saved_set1 = context->stage1_texcoord;
    V9X_D3D_TNL_CPU_VERTEX corner[3];
    static V9X_D3D_TNL_CPU_VERTEX polygon[V9X_D3D_TNL_CPU_CLIP_MAX];
    V9X_DP2_FVF layout;
    DWORD size = (context->width << 16) ^ context->height;
    DWORD count;
    DWORD i;

    if (block == 0 || context->pid != GetCurrentProcessId() ||
        !v9x_dp2_fvf_layout(V9X_D3D_TNL_CPU_FVF, &layout)) {
        return;
    }
    v9x_d3d_dp2_draw_run();
    if (cpu_block != block || cpu_serial != block->state_serial ||
        cpu_size != size ||
        !v9x_d3d_tnl_same_layout(&cpu_layout, tnl_layout)) {
        if (block->state.viewport_set != 0ul) {
            v9x_d3d_tnl_cpu_setup(&cpu, &block->state, tnl_layout,
                                  (float)(long)block->state.viewport[0],
                                  (float)(long)block->state.viewport[1],
                                  (float)(long)block->state.viewport[2],
                                  (float)(long)block->state.viewport[3]);
        } else {
            v9x_d3d_tnl_cpu_setup(&cpu, &block->state, tnl_layout, 0.0f,
                                  0.0f, (float)(long)context->width,
                                  (float)(long)context->height);
        }
        cpu_block = block;
        cpu_serial = block->state_serial;
        cpu_layout = *tnl_layout;
        cpu_size = size;
    }
    v9x_d3d_tnl_cpu_vertex(&cpu, a, &corner[0]);
    if (b != 0) {
        v9x_d3d_tnl_cpu_vertex(&cpu, b, &corner[1]);
    }
    if (c != 0) {
        v9x_d3d_tnl_cpu_vertex(&cpu, c, &corner[2]);
        count = v9x_d3d_tnl_cpu_clip(&cpu, &corner[0], &corner[1],
                                     &corner[2], polygon);
        if (count < 3ul) {
            return;
        }
    } else if (b != 0) {
        if (!v9x_d3d_tnl_cpu_clip_line(&cpu, &corner[0], &corner[1],
                                       polygon)) {
            return;
        }
        count = 2ul;
    } else {
        if (!v9x_d3d_tnl_cpu_point_in(&cpu, &corner[0])) {
            return;
        }
        polygon[0] = corner[0];
        count = 1ul;
    }
    context->stage_texcoord = 0ul;
    context->stage1_texcoord = 1ul;
    user->fvf = &layout;
    user->layout = &layout;
    user->tnl_layout = 0;
    if (count == 1ul) {
        v9x_d3d_tnl_cpu_emit(&cpu, &polygon[0], out);
        v9x_d3d_dp2_point(user, out);
    } else if (count == 2ul) {
        v9x_d3d_tnl_cpu_emit(&cpu, &polygon[0], out);
        v9x_d3d_tnl_cpu_emit(&cpu, &polygon[1], out + V9X_D3D_TNL_CPU_STRIDE);
        v9x_d3d_dp2_line(user, out, out + V9X_D3D_TNL_CPU_STRIDE);
    } else {
        v9x_d3d_tnl_cpu_emit(&cpu, &polygon[0], out);
        for (i = 1ul; i + 1ul < count; ++i) {
            v9x_d3d_tnl_cpu_emit(&cpu, &polygon[i],
                                 out + V9X_D3D_TNL_CPU_STRIDE);
            v9x_d3d_tnl_cpu_emit(&cpu, &polygon[i + 1ul],
                                 out + 2ul * V9X_D3D_TNL_CPU_STRIDE);
            v9x_d3d_dp2_triangle(user, out, out + V9X_D3D_TNL_CPU_STRIDE,
                                 out + 2ul * V9X_D3D_TNL_CPU_STRIDE);
        }
    }
    v9x_d3d_dp2_draw_run();
    user->fvf = saved_fvf;
    user->layout = saved_layout;
    user->tnl_layout = tnl_layout;
    context->stage_texcoord = saved_set0;
    context->stage1_texcoord = saved_set1;
}

static void v9x_d3d_dp2_line(void *opaque, const v9x_u8 *a, const v9x_u8 *b)
{
    V9X_D3D_DP2_USER *user = (V9X_D3D_DP2_USER *)opaque;
    V9X_R3D_VERTEX ends[2];
    V9X_R3D_VERTEX quad[6];
    float end_pairs[4];
    float pairs[12];
    DWORD corner;
    int two;

    /* Object-space lines: transformed on the CPU first. */
    if (user->tnl_layout != 0) {
        v9x_d3d_tnl_cpu_prim(user, a, b, 0);
        return;
    }
    v9x_d3d_dp2_settle(user);
    two = v9x_d3d_dp2_two(user);
    v9x_d3d_dp2_vertex(user, a, &ends[0]);
    v9x_d3d_dp2_vertex(user, b, &ends[1]);
    if (two) {
        v9x_d3d_dp2_pair(user, a, &end_pairs[0]);
        v9x_d3d_dp2_pair(user, b, &end_pairs[2]);
        for (corner = 0ul; corner < 6ul; ++corner) {
            pairs[corner * 2ul] =
                end_pairs[v9x_d3d_dp2_line_corner[corner] * 2u];
            pairs[corner * 2ul + 1ul] =
                end_pairs[v9x_d3d_dp2_line_corner[corner] * 2u + 1u];
        }
    }
    v9x_d3d_dp2_quad(user, quad, two ? pairs : 0,
                     v9x_dp2_line_quad((const v9x_u8 *)&ends[0],
                                       (const v9x_u8 *)&ends[1],
                                       (v9x_u8 *)quad));
}

static void v9x_d3d_dp2_point(void *opaque, const v9x_u8 *v)
{
    V9X_D3D_DP2_USER *user = (V9X_D3D_DP2_USER *)opaque;
    V9X_R3D_VERTEX centre;
    V9X_R3D_VERTEX quad[6];
    float pairs[12];
    DWORD corner;
    float side = 1.0f;
    int sprite = 0;
    int two;

    /* Object-space points, as lines are: transformed on the CPU. */
    if (user->tnl_layout != 0) {
        v9x_d3d_tnl_cpu_prim(user, v, 0, 0);
        return;
    }
    v9x_d3d_dp2_settle(user);
    two = v9x_d3d_dp2_two(user);
    v9x_d3d_dp2_vertex(user, v, &centre);
    /* Slice 5f6: its size and sprite, and under the depth cut a point
     * outside 0 <= z <= 1 goes whole, as a point is clipped by its
     * centre. */
    if (v9x_d3d_depth_clipped(user->context) &&
        !v9x_r3d_depth_inside(&centre, 1ul)) {
        return;
    }
    if (v9x_d3d_points_sized(user->context)) {
        side = v9x_d3d_point_side(user->context, user->layout, v);
        sprite = user->context->point_sprite != 0ul;
    }
    if (two) {
        v9x_d3d_dp2_pair(user, v, &pairs[0]);
        for (corner = 0ul; corner < 6ul; ++corner) {
            if (sprite) {
                v9x_dp2_point_corner(corner, &pairs[corner * 2ul],
                                     &pairs[corner * 2ul + 1ul]);
            } else {
                pairs[corner * 2ul] = pairs[0];
                pairs[corner * 2ul + 1ul] = pairs[1];
            }
        }
    }
    v9x_d3d_dp2_quad(user, quad, two ? pairs : 0,
                     v9x_dp2_sized_point_quad((const v9x_u8 *)&centre, side,
                                              sprite, (v9x_u8 *)quad));
}

/*
 * A pre-transformed point list of sized points, whole (2026-12-18): each
 * point's square as v9x_d3d_dp2_point builds it, appended to the run
 * V9X_D3D_DP2_POINTS_STAGED triangles at a time rather than two at a
 * time. Claimed sized points at DDI 8, the runtime handed 3DMark 2001
 * SE's Point Sprites test over as points, at 1.1 MSprites/s a point at
 * a time against 13.8 when it drew the squares itself.
 */
#define V9X_D3D_DP2_POINTS_STAGED 96ul

static void v9x_d3d_dp2_points(V9X_D3D_DP2_USER *user, const v9x_u8 *first,
                               DWORD stride, DWORD count)
{
    static V9X_R3D_VERTEX staged[V9X_D3D_DP2_POINTS_STAGED * 3ul];
    static float staged_pairs[V9X_D3D_DP2_POINTS_STAGED * 6ul];
    V9X_D3D_CONTEXT *context = user->context;
    V9X_R3D_VERTEX centre;
    V9X_R3D_VERTEX quad[6];
    float pairs[12];
    DWORD triangles = 0ul;
    DWORD i;
    DWORD corner;
    int sprite = context->point_sprite != 0ul;
    int clipped = v9x_d3d_depth_clipped(context);
    int two;

    v9x_d3d_dp2_settle(user);
    two = v9x_d3d_dp2_two(user);
    for (i = 0ul; i < count; ++i, first += stride) {
        v9x_u32 made;
        v9x_u32 t;

        v9x_d3d_dp2_vertex(user, first, &centre);
        if (clipped && !v9x_r3d_depth_inside(&centre, 1ul)) {
            continue;
        }
        if (two) {
            v9x_d3d_dp2_pair(user, first, &pairs[0]);
            for (corner = 0ul; corner < 6ul; ++corner) {
                if (sprite) {
                    v9x_dp2_point_corner(corner, &pairs[corner * 2ul],
                                         &pairs[corner * 2ul + 1ul]);
                } else {
                    pairs[corner * 2ul] = pairs[0];
                    pairs[corner * 2ul + 1ul] = pairs[1];
                }
            }
        }
        made = v9x_dp2_sized_point_quad(
            (const v9x_u8 *)&centre,
            v9x_d3d_point_side(context, user->layout, first), sprite,
            (v9x_u8 *)quad);
        if (triangles + made > V9X_D3D_DP2_POINTS_STAGED) {
            v9x_d3d_dp2_append_list(user, staged, two ? staged_pairs : 0,
                                    triangles);
            triangles = 0ul;
        }
        for (t = 0ul; t < made; ++t) {
            V9X_R3D_VERTEX *tri = &staged[(triangles + t) * 3ul];
            float *pair = &staged_pairs[(triangles + t) * 6ul];
            DWORD k;

            for (k = 0ul; k < 3ul; ++k) {
                tri[k] = quad[t * 3ul + k];
                if (two) {
                    pair[k * 2ul] = pairs[(t * 3ul + k) * 2ul];
                    pair[k * 2ul + 1ul] = pairs[(t * 3ul + k) * 2ul + 1ul];
                }
            }
            if (v9x_d3d_triangle_culled(context,
                                        (const V9X_D3DTLVERTEX *)tri)) {
                V9X_R3D_VERTEX swap = tri[1];

                tri[1] = tri[2];
                tri[2] = swap;
                if (two) {
                    float u = pair[2];
                    float v = pair[3];

                    pair[2] = pair[4];
                    pair[3] = pair[5];
                    pair[4] = u;
                    pair[5] = v;
                }
            }
        }
        triangles += made;
    }
    if (triangles != 0ul) {
        v9x_d3d_dp2_append_list(user, staged, two ? staged_pairs : 0,
                                triangles);
    }
}

/*
 * The memory behind a DrawPrimitives2 surface: the LOCAL object the runtime
 * passed (not an interface wrapper, unlike the DX5 callbacks), its GLOBAL
 * half, and fpVidMem. Every pointer is the runtime's and is tested before
 * it is read, for the reason v9x_d3d_surface_lcl gives.
 */
/*
 * What has already been probed, so it is not probed again.
 *
 * IsBadReadPtr and IsBadWritePtr are each a trip into the Windows 98
 * kernel, and a DrawPrimitives2 call made seven of them: both halves of two
 * surfaces, both data ranges and the render-state array. On the netbook
 * (2026-10-06) that was ~81,000 cycles a call outside the engine against a
 * DX5 path that probes once or twice, and Half-Life sends a thousand calls a
 * frame through buffers the runtime reuses call after call.
 *
 * So each pointer is probed once and remembered, and the memory is the
 * same so long as the pointer is: the runtime hands over the same surface
 * objects and the same render-state array until it destroys them. The
 * remembered values are dropped whenever a surface or a context is
 * destroyed (v9x_d3d_dp2_forget_probes), which is when a remembered pointer
 * could go stale, and a range outside what was probed is probed afresh.
 */
typedef struct v9x_d3d_dp2_probed {
    const void *surface;    /* the LCL handed over                   */
    const void *global;     /* its lpGbl when probed                 */
    BYTE *base;             /* fpVidMem when probed                  */
    const BYTE *range;      /* start of the last range probed        */
    DWORD range_bytes;      /* and its length                        */
} V9X_D3D_DP2_PROBED;

/* Commands, vertices, and DDI 8's stream 0 and index buffers. */
#define V9X_D3D_PROBE_COMMANDS 0ul
#define V9X_D3D_PROBE_VERTICES 1ul
#define V9X_D3D_PROBE_STREAM   2ul
#define V9X_D3D_PROBE_INDICES  3ul
#define V9X_D3D_PROBE_SLOTS    4ul
/*
 * Ways per slot: the surfaces most recently handed over, each with its
 * probed range. One way per slot probed a whole buffer again whenever an
 * application went back to a buffer it had used two draws before, which
 * 3DMark03's shader tests do draw after draw: IsBadReadPtr was 3.7 % of
 * one on the t630 (docs\decisions\2026-12-21-gcn-3dmark03-where-the-
 * frame-goes.md). current is the way the slot's last surface is in, whose
 * range a probe of its memory sets; next the way a new surface takes.
 */
#define V9X_D3D_PROBE_WAYS     8ul
static V9X_D3D_DP2_PROBED v9x_d3d_dp2_probed[V9X_D3D_PROBE_SLOTS]
                                            [V9X_D3D_PROBE_WAYS];
static DWORD v9x_d3d_dp2_probe_current[V9X_D3D_PROBE_SLOTS];
static DWORD v9x_d3d_dp2_probe_next[V9X_D3D_PROBE_SLOTS];
static DWORD *v9x_d3d_dp2_probed_rstates;

void v9x_d3d_dp2_forget_probes(void)
{
    BYTE *bytes = (BYTE *)v9x_d3d_dp2_probed;
    DWORD index;

    for (index = 0ul; index < sizeof(v9x_d3d_dp2_probed); ++index) {
        bytes[index] = 0u;
    }
    for (index = 0ul; index < V9X_D3D_PROBE_SLOTS; ++index) {
        v9x_d3d_dp2_probe_current[index] = 0ul;
        v9x_d3d_dp2_probe_next[index] = 0ul;
    }
    v9x_d3d_dp2_probed_rstates = 0;
}

static BYTE *v9x_d3d_dp2_memory(void *surface, DWORD slot)
{
    V9X_DD_SURFACE_LCL *lcl = (V9X_DD_SURFACE_LCL *)surface;
    V9X_D3D_DP2_PROBED *probed;
    DWORD way;

    if (lcl == 0) {
        return 0;
    }
    /* The way already holding this surface, else the next in turn. */
    for (way = 0ul; way < V9X_D3D_PROBE_WAYS; ++way) {
        if (v9x_d3d_dp2_probed[slot][way].surface == lcl) {
            break;
        }
    }
    if (way == V9X_D3D_PROBE_WAYS) {
        way = v9x_d3d_dp2_probe_next[slot];
        v9x_d3d_dp2_probe_next[slot] = (way + 1ul) % V9X_D3D_PROBE_WAYS;
    }
    v9x_d3d_dp2_probe_current[slot] = way;
    probed = &v9x_d3d_dp2_probed[slot][way];
    if (lcl != probed->surface) {
        if (IsBadReadPtr(lcl, sizeof(*lcl)) || lcl->lpGbl == 0 ||
            IsBadReadPtr(lcl->lpGbl, sizeof(*lcl->lpGbl))) {
            probed->surface = 0;
            return 0;
        }
        probed->surface = lcl;
        probed->global = 0;
    }
    if (lcl->lpGbl != probed->global) {
        if (lcl->lpGbl == 0 ||
            IsBadReadPtr(lcl->lpGbl, sizeof(*lcl->lpGbl))) {
            probed->surface = 0;
            return 0;
        }
        probed->global = lcl->lpGbl;
        probed->range = 0;
        probed->range_bytes = 0ul;
    }
    if (lcl->lpGbl->fpVidMem == 0ul) {
        return 0;
    }
    if ((BYTE *)lcl->lpGbl->fpVidMem != probed->base) {
        probed->base = (BYTE *)lcl->lpGbl->fpVidMem;
        probed->range = 0;
        probed->range_bytes = 0ul;
    }
    return probed->base;
}

/* Whether [start, start + bytes) is readable, probing only what the last
 * probe of this slot did not already cover. */
static int v9x_d3d_dp2_readable(DWORD slot, const BYTE *start, DWORD bytes)
{
    V9X_D3D_DP2_PROBED *probed;
    DWORD way;

    if (bytes == 0ul) {
        return 1;
    }
    /* Any way's range covers it: each was probed whole, and is dropped
     * with the surface it lies in. */
    for (way = 0ul; way < V9X_D3D_PROBE_WAYS; ++way) {
        probed = &v9x_d3d_dp2_probed[slot][way];
        if (probed->range != 0 && start >= probed->range &&
            bytes <= probed->range_bytes &&
            (DWORD)(start - probed->range) <= probed->range_bytes - bytes) {
            return 1;
        }
    }
    if (IsBadReadPtr(start, bytes)) {
        return 0;
    }
    probed = &v9x_d3d_dp2_probed[slot][v9x_d3d_dp2_probe_current[slot]];
    probed->range = start;
    probed->range_bytes = bytes;
    return 1;
}

/*
 * The DrawPrimitives2 run, kept ACROSS calls.
 *
 * The runtime sends a DX5-era game as about a thousand DrawPrimitives2 calls
 * a frame of about five triangles each, and an engine batch costs the same
 * whatever it carries: the Gen3 draw measured ~45,000 cycles a batch on the
 * netbook (2026-10-06), and Half-Life lost 44 % there and 32 % on the Rage
 * XL against DDI 5 when every call ended in its own batch
 * (docs\probe\a8u4i5-rage-xl-pci-2026-10-06\README.md). So the triangles
 * stay pending until the state they were recorded under changes
 * (v9x_d3d_dp2_settle), the run fills, another context draws, or anything
 * else is about to touch the engine, the surfaces or the textures: every
 * such entry point calls v9x_d3d_dp2_flush_pending first. A pending
 * triangle is a copy, so nothing ties it to the runtime's buffers.
 *
 * Its own storage, not v9x_d3d_gather: the DX5 paths use that as scratch
 * within one call and would overwrite triangles held between calls.
 */
static V9X_R3D_VERTEX v9x_d3d_dp2_storage[V9X_D3D_BATCH_MAX * 3u];
/* Stage 1's pairs beside it, for an engine that draws two stages. */
static float v9x_d3d_dp2_storage_uv1[V9X_D3D_BATCH_MAX * 3u * 2u];
static V9X_D3D_LIST_SINK v9x_d3d_dp2_batch_sink;
static V9X_R3D_RECORDS v9x_d3d_dp2_run;

/*
 * The state the pending triangles were recorded under, once a state change
 * has arrived after them.
 *
 * Compared when the next primitive arrives, not after every state. The
 * DX5 DrawPrimitives path compares once per record, after all its pairs;
 * comparing after each DrawPrimitives2 state flushed on any state that
 * changed and changed back within one group, or that the stage-0
 * translation passed through on the way to the same answer. On the
 * netbook (2026-10-06) that was a flush per call, 3.2M engine batches for
 * Half-Life against 0.92M at DDI 5.
 */
/* Draw the pending run under the state it was recorded with. */
static void v9x_d3d_dp2_draw_run(void)
{
    V9X_D3D_CONTEXT *context = v9x_d3d_dp2_batch_sink.context;

    /* The T&L batch too (step 6), under the same snapshot: only one of
     * the two is ever pending, since each draws the other first. */
    if ((v9x_d3d_dp2_run.pending != 0ul || v9x_d3d_tnl_pending(context)) &&
        context != 0 && v9x_d3d_dp2_snapshot_valid &&
        !v9x_d3d_context_same(&v9x_d3d_dp2_snapshot, context)) {
        V9X_D3D_CONTEXT live = *context;

        *context = v9x_d3d_dp2_snapshot;
        (void)v9x_r3d_records_flush(&v9x_d3d_dp2_run);
        v9x_d3d_tnl_flush(context);
        *context = live;
    } else {
        (void)v9x_r3d_records_flush(&v9x_d3d_dp2_run);
        v9x_d3d_tnl_flush(context);
    }
    v9x_d3d_dp2_snapshot_valid = 0;
}

void v9x_d3d_dp2_flush_pending(void)
{
    V9X_FPU_AREA fpu;
    const V9X_D3D_CONTEXT *owner = v9x_d3d_dp2_batch_sink.context;

    if (v9x_d3d_dp2_run.pending == 0ul) {
        v9x_d3d_dp2_snapshot_valid = 0;
        return;
    }
    /*
     * Only the process that queued the run draws it. The triangles are
     * copies, but the state they draw under - the context and its snapshot
     * - names that process's surfaces, texture objects among them, and
     * those are in its private arena. DDHELP cleaning up after a process
     * calls DestroySurface, which flushes here; drawing then read a texture
     * pointer DDHELP cannot see and faulted in v9x_d3d_vi_resolve_texture
     * (the Oland, UT2004 beside the release probes, 2026-11-23,
     * docs\issues\2026-11-23-ddhelp-destroysurface-runs-another-process-
     * draw.md), as the T&L batch did before v9x_d3d_tnl_pending checked
     * its pid. A DrawPrimitives2 call from another process drops it too.
     * The owner loses those triangles; nothing else can draw them.
     */
    if (owner == 0 || owner->pid != GetCurrentProcessId()) {
        v9x_d3d_dp2_run.pending = 0ul;
        v9x_d3d_dp2_run.record_count = 0ul;
        v9x_d3d_dp2_snapshot_valid = 0;
        if (v9x_hal != 0) {
            ++v9x_hal->d3d_diagnostics.dp2_foreign_dropped;
        }
        return;
    }
    /* Callers include Flip, Lock and Blt, which do not save the
     * application's FPU state; the clipper and the engines use it. */
    v9x_fpu_save(&fpu);
    v9x_d3d_dp2_draw_run();
    v9x_fpu_restore(&fpu);
    if (v9x_hal != 0) {
        ++v9x_hal->d3d_diagnostics.dp2_flushes_external;
    }
}

/* ---- DDI 7 (docs\plans\hardware-tnl.md, step 5) ---------------------- */

/*
 * What goes wrong at DDI 7, line by line: handles that resolve to
 * nothing, a full handle table, refused targets and TEXBLTs, records
 * handed back, GetDriverState queries, and each DX7 record's first
 * sighting. Every surface and query was logged while step 5 was measured
 * (docs\decisions\2026-10-26-haswell-ddi7-step5-first-light.md); a
 * 3DMark 2001 SE run wrote 2,764 lines of surfaces alone. The HAL may
 * import from KERNEL32 alone, so no wsprintf: a tag and four hex words.
 * Capped per boot, since the count is shared by every process.
 */
#define V9X_D3D_DDI7_LOG       "C:\\V9XDIAG\\V9XD7.LOG"
#define V9X_D3D_DDI7_LOG_LINES 1000ul

static DWORD v9x_d3d_ddi7_log_lines;
static DWORD v9x_d3d_ddi7_ops_logged[4];   /* opcodes below 128 */

/* DDI 9's records counted by opcode from 71, for the summary each DDI 9
 * context logs when it is destroyed (step 1 of docs\plans\directx9c-
 * shader-model-3.md: which records a DirectX 9 runtime sends). Shared by
 * every process, as the log is. */
#define V9X_D3D_DDI9_OP_FIRST 71ul
#define V9X_D3D_DDI9_OP_SLOTS 26ul
static DWORD v9x_d3d_ddi9_op_counts[V9X_D3D_DDI9_OP_SLOTS];
/* DDI 9 DrawPrimitives2 calls logged whole so far (v9x_d3d_draw_
 * primitives2_body's dx9-dp2 lines); per boot, as the log's cap is. */
static DWORD v9x_d3d_ddi9_calls_logged;

/*
 * DDI 8's pixel shaders, as the runtime sends them, in a log of their own
 * (docs\plans\haswell-ddi8-pixel-shaders.md, step 3): each shader's tokens,
 * and at the first draw under each, the vertex format and the four
 * stages' textures. Same line format, its own cap: one 3DMark 2001 SE run
 * would fill V9XD7.LOG's alone.
 */
#define V9X_D3D_PS_LOG       "C:\\V9XDIAG\\V9XPS.LOG"
#define V9X_D3D_PS_LOG_LINES 6000ul

static DWORD v9x_d3d_ps_log_lines;

/* One line, a tag and four hex words, appended to path. The line caps
 * count per boot, so across boots the file rolls over to .OLD at
 * V9X_DIAG_LOG_LIMIT (diag_log.h). */
static void v9x_d3d_log_line(const char *path, const char *tag, DWORD a,
                             DWORD b, DWORD c, DWORD d)
{
    static const char digits[] = "0123456789ABCDEF";
    char line[96];
    char old_path[MAX_PATH];
    DWORD words[4];
    DWORD length = 0ul;
    DWORD written;
    DWORD w;
    HANDLE file;
    int shift;

    words[0] = a;
    words[1] = b;
    words[2] = c;
    words[3] = d;
    while (*tag != '\0' && length < 24ul) {
        line[length++] = *tag++;
    }
    for (w = 0ul; w < 4ul; ++w) {
        line[length++] = ' ';
        for (shift = 28; shift >= 0; shift -= 4) {
            line[length++] = digits[(words[w] >> shift) & 0xful];
        }
    }
    line[length++] = '\r';
    line[length++] = '\n';
    file = v9x_debug_file(path, FILE_SHARE_READ, OPEN_ALWAYS,
                          FILE_ATTRIBUTE_NORMAL);
    if (file == INVALID_HANDLE_VALUE) {
        return;
    }
    if (v9x_diag_log_must_roll(GetFileSize(file, 0), length,
                               V9X_DIAG_LOG_LIMIT)) {
        /* Renamed aside, or emptied when the rename fails, so the file
         * stays bounded either way. */
        CloseHandle(file);
        if (v9x_diag_log_old_path(path, old_path, sizeof(old_path))) {
            DeleteFileA(old_path);
            MoveFileA(path, old_path);
        }
        file = v9x_debug_file(path, FILE_SHARE_READ, CREATE_ALWAYS,
                              FILE_ATTRIBUTE_NORMAL);
        if (file == INVALID_HANDLE_VALUE) {
            return;
        }
    }
    SetFilePointer(file, 0l, 0, FILE_END);
    WriteFile(file, line, length, &written, 0);
    CloseHandle(file);
}

#if V9X_D3D_TNL_CENSUS
#define V9X_D3D_CENSUS_LOG "C:\\V9XDIAG\\V9XTNL.LOG"
#define V9X_D3D_CENSUS_SIGS 160ul
static DWORD v9x_d3d_census_xf[16];
static DWORD v9x_d3d_census_stage[4][2];
static DWORD v9x_d3d_census_seen[64][2];
static DWORD v9x_d3d_census_seen_n;
static DWORD v9x_d3d_census_sig[V9X_D3D_CENSUS_SIGS][5];
static DWORD v9x_d3d_census_sig_n;
static DWORD v9x_d3d_census_lines;

static void v9x_d3d_census_line(const char *tag, DWORD a, DWORD b, DWORD c,
                                DWORD d)
{
    if (v9x_d3d_census_lines >= 30000ul) {
        return;
    }
    ++v9x_d3d_census_lines;
    v9x_d3d_log_line(V9X_D3D_CENSUS_LOG, tag, a, b, c, d);
}

/* A (what, value) pair logged the first time only. */
static void v9x_d3d_census_once(const char *tag, DWORD what, DWORD value)
{
    DWORD i;

    for (i = 0ul; i < v9x_d3d_census_seen_n; ++i) {
        if (v9x_d3d_census_seen[i][0] == what &&
            v9x_d3d_census_seen[i][1] == value) {
            return;
        }
    }
    if (v9x_d3d_census_seen_n < 64ul) {
        v9x_d3d_census_seen[v9x_d3d_census_seen_n][0] = what;
        v9x_d3d_census_seen[v9x_d3d_census_seen_n][1] = value;
        ++v9x_d3d_census_seen_n;
    }
    v9x_d3d_census_line(tag, what, value, 0ul, 0ul);
}

static void v9x_d3d_census_transform(DWORD type)
{
    if (type < 512ul &&
        (v9x_d3d_census_xf[type >> 5] & (1ul << (type & 31ul))) == 0ul) {
        v9x_d3d_census_xf[type >> 5] |= 1ul << (type & 31ul);
        v9x_d3d_census_line("xf", type, 0ul, 0ul, 0ul);
    }
}

static void v9x_d3d_census_rs(DWORD rs, DWORD value)
{
    if (rs == 151ul || rs == 167ul) {
        v9x_d3d_census_once("rs", rs, value);
    }
}

static void v9x_d3d_census_tss(DWORD stage, DWORD state, DWORD value)
{
    if (stage < 4ul && (state == 11ul || state == 24ul)) {
        v9x_d3d_census_stage[stage][state == 24ul ? 1 : 0] = value;
        v9x_d3d_census_once(state == 24ul ? "ttf" : "tci",
                            stage, value);
    }
}

/* A stage's coordinate index and transform flags, a byte: the TCI's
 * generation mode (high word) in bits 7:4 and its set in 3:0; the flags'
 * count in 2:0 and PROJECTED in 3. */
static DWORD v9x_d3d_census_pack(DWORD stage)
{
    DWORD tci = v9x_d3d_census_stage[stage][0];
    DWORD ttf = v9x_d3d_census_stage[stage][1];

    return ((((tci >> 16) & 0xful) << 4) | (tci & 0xful)) |
           ((((ttf & 7ul) | ((ttf >> 5) & 8ul))) << 8);
}

static void v9x_d3d_census_draw(DWORD fvf, DWORD kind, DWORD blend,
                                DWORD cubes)
{
    DWORD w[4];
    DWORD i;
    DWORD n;

    w[0] = fvf;
    w[1] = kind | (blend << 8) | (cubes << 16);
    w[2] = v9x_d3d_census_pack(0ul) | (v9x_d3d_census_pack(1ul) << 16);
    w[3] = v9x_d3d_census_pack(2ul) | (v9x_d3d_census_pack(3ul) << 16);
    for (i = 0ul; i < v9x_d3d_census_sig_n; ++i) {
        if (v9x_d3d_census_sig[i][0] == w[0] &&
            v9x_d3d_census_sig[i][1] == w[1] &&
            v9x_d3d_census_sig[i][2] == w[2] &&
            v9x_d3d_census_sig[i][3] == w[3]) {
            break;
        }
    }
    if (i == v9x_d3d_census_sig_n) {
        if (i == V9X_D3D_CENSUS_SIGS) {
            return;
        }
        ++v9x_d3d_census_sig_n;
        v9x_d3d_census_sig[i][0] = w[0];
        v9x_d3d_census_sig[i][1] = w[1];
        v9x_d3d_census_sig[i][2] = w[2];
        v9x_d3d_census_sig[i][3] = w[3];
        v9x_d3d_census_sig[i][4] = 0ul;
        v9x_d3d_census_line("sig", w[0], w[1], w[2], w[3]);
    }
    n = ++v9x_d3d_census_sig[i][4];
    if (n == 64ul || n == 1024ul || n == 16384ul || n == 262144ul) {
        v9x_d3d_census_line("n", i, n, w[0], w[1]);
    }
    {
        extern DWORD v9x_d3d_hsw_drains[8];
        static DWORD draws;

        if ((++draws & 0x3fffful) == 0ul) {
            v9x_d3d_census_line("drn", draws, v9x_d3d_hsw_drains[0],
                                v9x_d3d_hsw_drains[1],
                                v9x_d3d_hsw_drains[2]);
            v9x_d3d_census_line("drn2", draws, v9x_d3d_hsw_drains[3],
                                v9x_d3d_hsw_drains[4],
                                v9x_d3d_hsw_drains[5]);
            v9x_d3d_census_line("bnc", v9x_d3d_hsw_drains[6],
                                v9x_d3d_hsw_drains[7], 0ul, 0ul);
            {
                extern DWORD v9x_d3d_hsw_vb_stats[4];

                v9x_d3d_census_line("vbs", v9x_d3d_hsw_vb_stats[0],
                                    v9x_d3d_hsw_vb_stats[1],
                                    v9x_d3d_hsw_vb_stats[2],
                                    v9x_d3d_hsw_vb_stats[3]);
            }
            {
                extern DWORD v9x_d3d_hsw_cbench[16][4];
                static int dumped;
                DWORD i;

                if (!dumped && draws >= 0x100000ul) {
                    dumped = 1;
                    for (i = 0ul; i < 16ul; ++i) {
                        v9x_d3d_census_line("cbn", v9x_d3d_hsw_cbench[i][0],
                                            v9x_d3d_hsw_cbench[i][1],
                                            v9x_d3d_hsw_cbench[i][2],
                                            v9x_d3d_hsw_cbench[i][3]);
                    }
                }
            }
            {
                extern DWORD v9x_d3d_hsw_vreuse[2];

                v9x_d3d_census_line("vre", draws, v9x_d3d_hsw_vreuse[0],
                                    v9x_d3d_hsw_vreuse[1], 0ul);
            }
            {
                extern DWORD v9x_d3d_hsw_joins[12];

                v9x_d3d_census_line("jn0", v9x_d3d_hsw_joins[0],
                                    v9x_d3d_hsw_joins[1],
                                    v9x_d3d_hsw_joins[2],
                                    v9x_d3d_hsw_joins[3]);
                v9x_d3d_census_line("jn4", v9x_d3d_hsw_joins[4],
                                    v9x_d3d_hsw_joins[5],
                                    v9x_d3d_hsw_joins[6],
                                    v9x_d3d_hsw_joins[7]);
                v9x_d3d_census_line("jn8", v9x_d3d_hsw_joins[8],
                                    v9x_d3d_hsw_joins[9],
                                    v9x_d3d_hsw_joins[10],
                                    v9x_d3d_hsw_joins[11]);
            }
        }
    }
}
#endif

static void v9x_d3d_ddi7_log(const char *tag, DWORD a, DWORD b, DWORD c,
                             DWORD d)
{
    if (v9x_d3d_ddi7_log_lines >= V9X_D3D_DDI7_LOG_LINES) {
        return;
    }
    ++v9x_d3d_ddi7_log_lines;
    v9x_d3d_log_line(V9X_D3D_DDI7_LOG, tag, a, b, c, d);
}

/* A V9XD7.LOG line outside the shared allowance, for one a context writes
 * once (its end), which a long run would otherwise never show. */
static void v9x_d3d_ddi7_log_always(const char *tag, DWORD a, DWORD b,
                                    DWORD c, DWORD d)
{
    v9x_d3d_log_line(V9X_D3D_DDI7_LOG, tag, a, b, c, d);
}

static void v9x_d3d_ps_log(const char *tag, DWORD a, DWORD b, DWORD c,
                           DWORD d)
{
    if (v9x_d3d_ps_log_lines >= V9X_D3D_PS_LOG_LINES) {
        return;
    }
    ++v9x_d3d_ps_log_lines;
    v9x_d3d_log_line(V9X_D3D_PS_LOG, tag, a, b, c, d);
}

/*
 * Volume CreateSurface lines, to the DDI log under an allowance of their
 * own: the shared 1,000 lines a boot are gone by the time a benchmark
 * creates its later volumes (3DMark03 on the R7 250, about 8 minutes in).
 */
#define V9X_D3D_VOL_LOG_LINES 300ul
static DWORD v9x_d3d_vol_log_lines;

static void v9x_d3d_vol_log(const char *tag, DWORD a, DWORD b, DWORD c,
                            DWORD d)
{
    if (v9x_d3d_vol_log_lines >= V9X_D3D_VOL_LOG_LINES) {
        return;
    }
    ++v9x_d3d_vol_log_lines;
    v9x_d3d_log_line(V9X_D3D_DDI7_LOG, tag, a, b, c, d);
}

/*
 * Step 3's in-place draw counts, to the DDI log under an allowance of
 * their own: V9XD9 alone fills the shared 1,000 lines a boot, and the
 * counts that matter are the ones a benchmark leaves after it.
 */
#define V9X_D3D_FETCH_LOG_LINES 192ul
static DWORD v9x_d3d_fetch_log_lines;

static void v9x_d3d_fetch_log(const char *tag, DWORD a, DWORD b, DWORD c,
                              DWORD d)
{
    if (v9x_d3d_fetch_log_lines >= V9X_D3D_FETCH_LOG_LINES) {
        return;
    }
    ++v9x_d3d_fetch_log_lines;
    v9x_d3d_log_line(V9X_D3D_DDI7_LOG, tag, a, b, c, d);
}

/* count DWORDs at words, four to a line under tag; a short last line is
 * padded with zeros. */
static void v9x_d3d_ps_log_words(const char *tag, const DWORD *words,
                                 DWORD count)
{
    DWORD at;

    for (at = 0ul; at < count; at += 4ul) {
        v9x_d3d_ps_log(tag, words[at],
                       at + 1ul < count ? words[at + 1ul] : 0ul,
                       at + 2ul < count ? words[at + 2ul] : 0ul,
                       at + 3ul < count ? words[at + 3ul] : 0ul);
    }
}

/* A surface's CreateSurfaceEx handle, from its DDRAWI_DDRAWSURFACE_MORE
 * (V9X_DD_SURFACE_MORE_HANDLE); zero when that is not readable. */
static DWORD v9x_d3d_surface_handle_of(const V9X_DD_SURFACE_LCL *lcl)
{
    const BYTE *more;

    if (lcl == 0 || IsBadReadPtr(lcl, sizeof(*lcl)) ||
        lcl->lpSurfMore == 0ul) {
        return 0ul;
    }
    more = (const BYTE *)lcl->lpSurfMore;
    if (IsBadReadPtr(more, V9X_DD_SURFACE_MORE_HANDLE + 4ul)) {
        return 0ul;
    }
    return *(const DWORD *)(more + V9X_DD_SURFACE_MORE_HANDLE);
}

/*
 * DDI 8's held surfaces.
 *
 * At DDI 8 the surfaces the Direct3D 8 runtime makes - textures, vertex
 * and index buffers - reach CreateSurfaceEx with local and global halves
 * that are the runtime's only for that call. Measured on the 4570, boot
 * 115, logging at each handle's later use: for 3DMark 2001 SE's textures
 * and buffers the local half then held garbage where lpGbl was (00004025,
 * 00000052) and the global half CreateSurfaceEx had seen held no memory;
 * a texture's handle 98 named another surface's global half. The flip
 * chain and its Z buffer (handles 1 to 3) kept both halves, with live
 * memory. Reading the stale halves faulted 3DMark in
 * v9x_d3d_hsw_texture_unit (boot 114).
 *
 * So for those surfaces the table holds a copy: each mip level's local
 * and global halves, the levels linked by attachment nodes of the copy's
 * own, made while CreateSurfaceEx runs and refreshed in place when the
 * handle is announced again, so a texture record made from it stays
 * valid. Everything downstream reads the copy as it read the runtime's.
 * Its memory is the surface's own, so writes through a Lock land where
 * the copy points. The flip chain and Z buffers are not copied: their
 * halves are DirectDraw's and a flip swaps their memory, which a copy
 * would miss.
 *
 * A copy lives in the creating process's heap, as its handle table does,
 * and is freed when CreateSurfaceEx retires the handle. Entries dropped
 * with their local object (DestroyDDLocal) leave theirs to the process's
 * end.
 */
#define V9X_D3D_HELD_LEVELS 16u

/* The DDSCAPS2 cube face bits: +X first, each next face the next bit. */
#define V9X_D3D_CUBE_FACE_FIRST 0x00000400ul
#define V9X_D3D_CUBE_FACES      6u

/*
 * A copy has no attachments but its own levels, so a cube's +X top also
 * keeps, as CreateSurfaceEx saw them, the handles of the six face tops
 * (+X's own first): TEXBLT names the +X top alone and copies every face
 * (3DMark03 GT1's reflection cubes, docs\issues\2026-12-08-r7-250-
 * 3dmark03-gt1-garbled-textures.md). Zero for any other surface.
 */
typedef struct v9x_d3d_held {
    V9X_DD_SURFACE_LCL lcl[V9X_D3D_HELD_LEVELS];
    V9X_DD_SURFACE_GBL gbl[V9X_D3D_HELD_LEVELS];
    V9X_DD_ATTACH_NODE node[V9X_D3D_HELD_LEVELS];
    DWORD face_handles[V9X_D3D_CUBE_FACES];
    /* The surface the copy was made from, for a key set on it later
     * (v9x_d3d_held_key). */
    const V9X_DD_SURFACE_LCL *source;
} V9X_D3D_HELD;

/* Whether a DDI 8 surface's halves are copied: anything but a flip
 * chain's surfaces and Z buffers. */
static int v9x_d3d_held_wanted(const V9X_DD_SURFACE_LCL *lcl)
{
    return (lcl->ddsCaps &
            (V9X_DDSCAPS_PRIMARYSURFACE | V9X_DDSCAPS_FLIP |
             V9X_DDSCAPS_BACKBUFFER | V9X_DDSCAPS_ZBUFFER)) == 0ul;
}

/*
 * The next mip level below level: the attached surface that is itself a
 * mip level with half its edge. A cube's other faces are attached to its
 * +X top too, each a mip level of the same size, and ahead of +X's own
 * level 1: without the size rule the walk took -Z as level 1 (the 4570,
 * boots 130-131, V9XPS.LOG cube-next).
 */
static const V9X_DD_SURFACE_LCL *v9x_d3d_held_next_level(
    const V9X_DD_SURFACE_LCL *level)
{
    const V9X_DD_ATTACH_NODE *node;
    DWORD links;
    DWORD width;

    if ((level->ddsCaps & V9X_DDSCAPS_MIPMAP) == 0ul ||
        level->lpGbl == 0 || IsBadReadPtr(level->lpGbl, sizeof(*level->lpGbl))) {
        return 0;
    }
    width = (DWORD)level->lpGbl->wWidth >> 1;
    if (width == 0ul) {
        width = 1ul;
    }
    node = (const V9X_DD_ATTACH_NODE *)level->lpAttachList;
    for (links = 0ul; node != 0 && links < V9X_D3D_HELD_LEVELS;
         node = node->next, ++links) {
        if (IsBadReadPtr(node, sizeof(*node))) {
            return 0;
        }
        if (node->object != 0 && node->object != level &&
            !IsBadReadPtr(node->object, sizeof(*node->object)) &&
            (node->object->ddsCaps & V9X_DDSCAPS_MIPMAP) != 0ul &&
            node->object->lpGbl != 0 &&
            !IsBadReadPtr(node->object->lpGbl,
                          sizeof(*node->object->lpGbl)) &&
            (DWORD)node->object->lpGbl->wWidth == width) {
            return node->object;
        }
    }
    return 0;
}

/* For a cube's +X top, each face top's handle into held->face_handles:
 * the attached surfaces whose DDSCAPS2 name one face and are not a level
 * below their face's top. */
static void v9x_d3d_held_cube_faces(V9X_D3D_HELD *held,
                                    const V9X_DD_SURFACE_LCL *top)
{
    const V9X_DD_ATTACH_NODE *node;
    DWORD caps2 = v9x_d3d_surface_caps2_of(top);
    DWORD links;
    DWORD face;

    if ((caps2 & V9X_DDSCAPS2_CUBEMAP_ALLFACES) != V9X_D3D_CUBE_FACE_FIRST ||
        (caps2 & V9X_DDSCAPS2_MIPMAPSUBLEVEL) != 0ul) {
        return;
    }
    held->face_handles[0] = v9x_d3d_surface_handle_of(top);
    node = (const V9X_DD_ATTACH_NODE *)top->lpAttachList;
    for (links = 0ul; node != 0 && links < V9X_D3D_HELD_LEVELS;
         node = node->next, ++links) {
        if (IsBadReadPtr(node, sizeof(*node))) {
            return;
        }
        if (node->object == 0 || node->object == top) {
            continue;
        }
        caps2 = v9x_d3d_surface_caps2_of(node->object);
        if ((caps2 & V9X_DDSCAPS2_MIPMAPSUBLEVEL) != 0ul) {
            continue;
        }
        for (face = 1ul; face < V9X_D3D_CUBE_FACES; ++face) {
            if ((caps2 & V9X_DDSCAPS2_CUBEMAP_ALLFACES) ==
                (V9X_D3D_CUBE_FACE_FIRST << face)) {
                held->face_handles[face] =
                    v9x_d3d_surface_handle_of(node->object);
            }
        }
    }
}

/* Copy top and its mip levels into held, in place. */
static void v9x_d3d_held_fill(V9X_D3D_HELD *held,
                              const V9X_DD_SURFACE_LCL *top)
{
    BYTE *bytes = (BYTE *)held;
    const V9X_DD_SURFACE_LCL *level = top;
    DWORD index;
    DWORD n;

    for (index = 0ul; index < sizeof(*held); ++index) {
        bytes[index] = 0u;
    }
    for (n = 0ul; n < V9X_D3D_HELD_LEVELS && level != 0; ++n) {
        held->lcl[n] = *level;
        if (level->lpGbl != 0 &&
            !IsBadReadPtr(level->lpGbl, sizeof(*level->lpGbl))) {
            held->gbl[n] = *level->lpGbl;
        }
        held->lcl[n].lpGbl = &held->gbl[n];
        held->lcl[n].lpSurfMore = 0ul;
        held->lcl[n].lpAttachList = 0ul;
        held->lcl[n].lpAttachListFrom = 0ul;
        if (n != 0ul) {
            held->node[n - 1ul].object = &held->lcl[n];
            held->lcl[n - 1ul].lpAttachList = (DWORD)&held->node[n - 1ul];
        }
        level = v9x_d3d_held_next_level(level);
    }
    v9x_d3d_held_cube_faces(held, top);
    held->source = top;
}

/*
 * A source colour key set on a surface after its copy was made. The copy
 * is taken at CreateSurfaceEx, and a DirectX 7 or earlier program sets its
 * key after that: the copy kept no key, and an engine that reads the key
 * from the surface it draws (Haswell's, d3d_hsw.c) drew the keyed texels.
 * A DDI 8 object's level outlives the program that latched it, so after
 * any DirectX 8 or 9 program every DirectDraw texture is entered so: V9XD32
 * T20's key passed on a fresh boot and failed on its second run (the
 * M4800, 2026-12-28). The copy must still name the same memory, as a
 * DirectX 8 runtime's surface may since name another.
 */
static void v9x_d3d_held_key(const V9X_DD_SURFACE_LCL *surface, DWORD low,
                             DWORD high)
{
    V9X_D3D_HANDLES *table = v9x_d3d_handles_here(0);
    DWORD i;

    if (table == 0 || surface == 0 || surface->lpGbl == 0) {
        return;
    }
    for (i = 0ul; i < V9X_D3D_SURFACE_HANDLES; ++i) {
        V9X_D3D_SURFACE_HANDLE *entry = &table->entry[i];
        V9X_D3D_HELD *held;

        if (entry->handle == 0ul || entry->held == 0ul ||
            entry->surface == 0) {
            continue;
        }
        held = (V9X_D3D_HELD *)entry->surface;
        if (held->source != surface ||
            held->gbl[0].fpVidMem != surface->lpGbl->fpVidMem) {
            continue;
        }
        held->lcl[0].dwFlags |= V9X_DDRAWISURF_HASCKEYSRCBLT;
        held->lcl[0].ddckCKSrcBltLow = low;
        held->lcl[0].ddckCKSrcBltHigh = high;
    }
}

/*
 * The entry for a DDI 8 surface whose halves are copied: the copy the
 * entry already holds, refreshed, or a new one. Null when the heap or the
 * table is full.
 */
static V9X_D3D_SURFACE_HANDLE *v9x_d3d_held_set(V9X_D3D_HANDLES *table,
                                                const void *local,
                                                DWORD handle,
                                                const V9X_DD_SURFACE_LCL *lcl)
{
    V9X_D3D_SURFACE_HANDLE *entry = v9x_d3d_handles_find(table, local,
                                                         handle);
    V9X_D3D_HELD *held;

    if (entry != 0 && entry->held != 0ul) {
        held = (V9X_D3D_HELD *)entry->surface;
        v9x_d3d_held_fill(held, lcl);
        return entry;
    }
    held = (V9X_D3D_HELD *)HeapAlloc(GetProcessHeap(), 0ul, sizeof(*held));
    if (held == 0) {
        return 0;
    }
    v9x_d3d_held_fill(held, lcl);
    entry = v9x_d3d_handles_set(table, local, handle, &held->lcl[0]);
    if (entry == 0) {
        (void)HeapFree(GetProcessHeap(), 0ul, held);
        return 0;
    }
    entry->held = 1ul;
    return entry;
}

/* Retire a handle; a copy goes with it, and no texture record may still
 * name the copy. */
static void v9x_d3d_held_drop(V9X_D3D_HANDLES *table, const void *local,
                              DWORD handle)
{
    V9X_D3D_SURFACE_HANDLE *entry = v9x_d3d_handles_find(table, local,
                                                         handle);
    void *held;

    if (entry == 0 || entry->held == 0ul) {
        (void)v9x_d3d_handles_drop(table, local, handle);
        return;
    }
    held = entry->surface;
    v9x_d3d_textures_forget_surface((const V9X_DD_SURFACE_LCL *)held);
    (void)v9x_d3d_handles_drop(table, local, handle);
    (void)HeapFree(GetProcessHeap(), 0ul, held);
}

/*
 * CreateSurfaceEx: the runtime has given lpDDSLcl a handle (in its MORE
 * structure) within the local object lpDDLcl. A surface whose memory is
 * gone - fpVidMem zero - is the runtime retiring the handle (recalled from
 * the DX7 DDK samples; the log records what arrives).
 *
 * The surface's attachments carry handles of their own and are announced
 * only through it: a flip chain's back buffer was handle 2 to the
 * runtime's SETRENDERTARGET while CreateSurfaceEx named only the primary
 * (the 4570, boot 89). So everything attached is entered, breadth first,
 * each surface once, except the levels below a mip chain's top, which
 * TEXTUREMAP, TEXBLT and SETRENDERTARGET never name.
 */
#define V9X_D3D_CSEX_SURFACES 16u

/* Step 5c's record of cube handles, so a TEXBLT naming one is logged. */
#define V9X_D3D_CUBE_HANDLES 8u

static DWORD v9x_d3d_cube_handles[V9X_D3D_CUBE_HANDLES];
static DWORD v9x_d3d_cube_handle_next;

static void v9x_d3d_cube_handle_note(DWORD handle)
{
    DWORD n;

    for (n = 0ul; n < V9X_D3D_CUBE_HANDLES; ++n) {
        if (v9x_d3d_cube_handles[n] == handle) {
            return;
        }
    }
    v9x_d3d_cube_handles[v9x_d3d_cube_handle_next % V9X_D3D_CUBE_HANDLES] =
        handle;
    ++v9x_d3d_cube_handle_next;
}

static int v9x_d3d_cube_handle_seen(DWORD handle)
{
    DWORD n;

    for (n = 0ul; handle != 0ul && n < V9X_D3D_CUBE_HANDLES; ++n) {
        if (v9x_d3d_cube_handles[n] == handle) {
            return 1;
        }
    }
    return 0;
}

/* A cube face's top: a surface whose DDSCAPS2 names a cube face and is
 * not a level below its face's top (MIPMAPSUBLEVEL). */
static int v9x_d3d_cube_face_top(const V9X_DD_SURFACE_LCL *lcl)
{
    DWORD caps2 = v9x_d3d_surface_caps2_of(lcl);

    return (caps2 & V9X_DDSCAPS2_CUBEMAP_ALLFACES) != 0ul &&
           (caps2 & V9X_DDSCAPS2_MIPMAPSUBLEVEL) == 0ul;
}

/*
 * A census of the handle table the first times CreateSurfaceEx finds it
 * full: is it a leak, or more live surfaces than entries? GTA San Andreas
 * filled the 4,096 on M-VEYK4N (boots 261-262, csex-full), and 8172bc03's
 * guess that destroyed held copies were never freed broke its radar
 * (reverted, b0670e4c). Two "csex-census" lines in V9XD7.LOG: entries
 * used, held, of the asking local, buffers (EXECUTEBUFFER), textures,
 * system memory; then handles entered and retired (fpVidMem 0) since
 * boot, and the lowest and highest handle held.
 */
#define V9X_D3D_CSEX_CENSUS_LOGS 2ul

static DWORD v9x_d3d_csex_entered;
static DWORD v9x_d3d_csex_retired;
static DWORD v9x_d3d_csex_census_logged;

static void v9x_d3d_csex_census(const V9X_D3D_HANDLES *table,
                                const void *local)
{
    DWORD used = 0ul;
    DWORD held = 0ul;
    DWORD mine = 0ul;
    DWORD buffers = 0ul;
    DWORD textures = 0ul;
    DWORD sysmem = 0ul;
    DWORD low = 0xfffffffful;
    DWORD high = 0ul;
    unsigned int i;

    if (v9x_d3d_csex_census_logged >= V9X_D3D_CSEX_CENSUS_LOGS) {
        return;
    }
    ++v9x_d3d_csex_census_logged;
    for (i = 0u; i < V9X_D3D_SURFACE_HANDLES; ++i) {
        const V9X_D3D_SURFACE_HANDLE *entry = &table->entry[i];
        const V9X_DD_SURFACE_LCL *lcl =
            (const V9X_DD_SURFACE_LCL *)entry->surface;

        if (entry->handle == 0ul) {
            continue;
        }
        ++used;
        if (entry->held != 0ul) {
            ++held;
        }
        if (entry->local == local) {
            ++mine;
        }
        if (entry->handle < low) {
            low = entry->handle;
        }
        if (entry->handle > high) {
            high = entry->handle;
        }
        /* A held entry's copy is ours; another's halves may be stale. */
        if (lcl == 0 || (entry->held == 0ul &&
                         IsBadReadPtr(lcl, sizeof(*lcl)))) {
            continue;
        }
        if ((lcl->ddsCaps & V9X_DDSCAPS_EXECUTEBUFFER) != 0ul) {
            ++buffers;
        }
        if ((lcl->ddsCaps & V9X_DDSCAPS_TEXTURE) != 0ul) {
            ++textures;
        }
        if ((lcl->ddsCaps & V9X_DDSCAPS_SYSTEMMEMORY) != 0ul) {
            ++sysmem;
        }
    }
    v9x_d3d_ddi7_log("csex-census", (used << 16) | held, mine,
                     (buffers << 16) | textures, sysmem);
    v9x_d3d_ddi7_log("csex-census-b", v9x_d3d_csex_entered,
                     v9x_d3d_csex_retired, low, high);
}

static DWORD __stdcall V9xDdCreateSurfaceEx(
    V9X_DDHAL_CREATESURFACEEXDATA *data)
{
    V9X_DD_SURFACE_LCL *queue[V9X_D3D_CSEX_SURFACES];
    V9X_D3D_HANDLES *table;
    unsigned int queued = 0u;
    unsigned int links;
    unsigned int at;

    if (data == 0) {
        return V9X_DDHAL_DRIVER_HANDLED;
    }
    data->ddRVal = V9X_DD_OK;
    table = v9x_d3d_handles_here(1);
    if (table == 0) {
        v9x_d3d_ddi7_log("csex-no-table", 0ul, 0ul, 0ul, 0ul);
    }
    if (data->lpDDSLcl != 0) {
        queue[queued++] = data->lpDDSLcl;
    }
    for (at = 0u; at < queued; ++at) {
        V9X_DD_SURFACE_LCL *lcl = queue[at];
        DWORD handle = v9x_d3d_surface_handle_of(lcl);
        DWORD caps2 = v9x_d3d_surface_caps2_of(lcl);
        DWORD memory;
        const V9X_DD_ATTACH_NODE *node;

        /* Step 5c: a cube as CreateSurfaceEx sees it, and the surface the
         * mip walks would take as its next level. */
        if ((caps2 & V9X_DDSCAPS2_CUBEMAP) != 0ul) {
            const V9X_DD_SURFACE_LCL *next = v9x_d3d_held_next_level(lcl);

            v9x_d3d_ps_log("cube-csex", handle, lcl->ddsCaps, caps2,
                           lcl->lpGbl != 0 &&
                                   !IsBadReadPtr(lcl->lpGbl, 8ul)
                               ? lcl->lpGbl->fpVidMem : 0ul);
            v9x_d3d_ps_log("cube-next", handle,
                           next != 0 ? next->ddsCaps : 0ul,
                           v9x_d3d_surface_caps2_of(next),
                           v9x_d3d_surface_size_of(next));
            if (handle != 0ul) {
                v9x_d3d_cube_handle_note(handle);
            }
        }
        if (handle == 0ul && at != 0u) {
            continue;
        }
        /* Vertex, index and command buffers have handles too, and below
         * DDI 8 no record names them by it: DP2 passes their LCLs.
         * 3DMark 2001 SE filled the 512 entries with them and lost
         * textures after (226 refused, boot 93), so there they are not
         * entered. DDI 8's stream and index records do name them, and the
         * table is 16,384 a process now (d3d_handles.h). */
        if ((lcl->ddsCaps & V9X_DDSCAPS_EXECUTEBUFFER) != 0ul &&
            v9x_d3d_ddi_for_object() < V9X_D3D_DDI8) {
            continue;
        }
        memory = lcl->lpGbl != 0 && !IsBadReadPtr(lcl->lpGbl, 8ul)
                     ? lcl->lpGbl->fpVidMem : 0ul;
        if (handle != 0ul && table != 0) {
            V9X_D3D_SURFACE_HANDLE *entry = 0;
            int held = v9x_d3d_ddi_for_object() == V9X_D3D_DDI8 &&
                       v9x_d3d_held_wanted(lcl);

            if (memory == 0ul) {
                ++v9x_d3d_csex_retired;
                v9x_d3d_held_drop(table, data->lpDDLcl, handle);
            } else {
                ++v9x_d3d_csex_entered;
                entry = held ? v9x_d3d_held_set(table, data->lpDDLcl, handle,
                                                lcl)
                             : v9x_d3d_handles_set(table, data->lpDDLcl,
                                                   handle, lcl);
                if (entry == 0) {
                    v9x_d3d_ddi7_log("csex-full", handle, 0ul, 0ul, 0ul);
                    v9x_d3d_csex_census(table, data->lpDDLcl);
                } else {
                    /* Readable now and never again (d3d_handles.h). */
                    entry->caps2 = caps2;
                }
            }
            /* A DDI 8 vertex or index buffer: its memory and size now,
             * while the local half is the runtime's (d3d_handles.h). The
             * size is where the pitch is (dwLinearSize). */
            if (entry != 0 &&
                (lcl->ddsCaps & V9X_DDSCAPS_EXECUTEBUFFER) != 0ul &&
                !IsBadReadPtr(lcl->lpGbl, sizeof(*lcl->lpGbl))) {
                entry->memory = (const void *)lcl->lpGbl->fpVidMem;
                entry->bytes = (DWORD)lcl->lpGbl->lPitch;
                entry->pool = v9x_d3d_vbres_id(lcl);
            }
        }
        node = IsBadReadPtr((const void *)lcl->lpAttachList,
                            sizeof(V9X_DD_ATTACH_NODE))
                   ? 0 : (const V9X_DD_ATTACH_NODE *)lcl->lpAttachList;
        /* A flip chain's list may come round to its start: bounded. */
        for (links = 0u; node != 0 && queued < V9X_D3D_CSEX_SURFACES &&
                         links < V9X_D3D_CSEX_SURFACES;
             node = node->next, ++links) {
            V9X_DD_SURFACE_LCL *next;
            unsigned int seen;

            if (IsBadReadPtr(node, sizeof(*node))) {
                break;
            }
            next = node->object;
            if ((caps2 & V9X_DDSCAPS2_CUBEMAP) != 0ul && next != 0 &&
                !IsBadReadPtr(next, sizeof(*next))) {
                v9x_d3d_ps_log("cube-attach", (handle << 8) | links,
                               next->ddsCaps, v9x_d3d_surface_caps2_of(next),
                               v9x_d3d_surface_size_of(next));
            }
            /*
             * A mip chain's lower levels are left out; a cube's other face
             * tops are not, though they are mip-mapped surfaces attached
             * to a mip-mapped one, because TEXBLT finds them by handle.
             * Left out until 2026-12-09, so a mip-mapped cube's TEXBLT
             * filled +X alone and five faces kept whatever video memory
             * held: 3DMark03 GT1's rainbow aircraft on the R7 250
             * (V9XPS.LOG cube-attach: faces caps2 8200h..0A00h, no
             * MIPMAPSUBLEVEL; docs\issues\2026-12-08-r7-250-3dmark03-
             * gt1-garbled-textures.md).
             */
            if (next == 0 || IsBadReadPtr(next, sizeof(*next)) ||
                ((next->ddsCaps & V9X_DDSCAPS_MIPMAP) != 0ul &&
                 (lcl->ddsCaps & V9X_DDSCAPS_MIPMAP) != 0ul &&
                 !v9x_d3d_cube_face_top(next))) {
                continue;
            }
            for (seen = 0u; seen < queued; ++seen) {
                if (queue[seen] == next) {
                    break;
                }
            }
            if (seen == queued) {
                queue[queued++] = next;
            }
        }
    }
    return V9X_DDHAL_DRIVER_HANDLED;
}

/* GetDriverState: the runtime's GetInfo queries (texture manager and
 * texturing statistics). None is kept, which the runtime is told. */
static DWORD __stdcall V9xDdGetDriverState(
    V9X_DDHAL_GETDRIVERSTATEDATA *data)
{
    if (data != 0) {
        v9x_d3d_ddi7_log("gds", data->dwFlags, data->dwhContext,
                         data->dwLength, 0ul);
        data->ddRVal = 0x80004001ul;
    }
    return V9X_DDHAL_DRIVER_HANDLED;
}

/* DestroyDDLocal: the local object is going, and every handle in it. */
static DWORD __stdcall V9xDdDestroyDDLocal(
    V9X_DDHAL_DESTROYDDLOCALDATA *data)
{
    V9X_D3D_HANDLES *table = v9x_d3d_handles_here(0);

    /* Its pages too: an engine's copies of them are forgotten. */
    if (v9x_d3d_engine_gen7()) {
        v9x_d3d_hsw_shadow_forget_process();
    }
    if (data != 0) {
        if (table != 0) {
            (void)v9x_d3d_handles_drop_local(table, data->pDDLcl);
        }
        data->ddRVal = V9X_DD_OK;
    }
    return V9X_DDHAL_DRIVER_HANDLED;
}

static V9X_DDHAL_DDMISCELLANEOUS2CALLBACKS v9x_dd_misc2 = {
    sizeof(V9X_DDHAL_DDMISCELLANEOUS2CALLBACKS),
    V9X_DDHAL_MISC2CB32_CREATESURFACEEX | V9X_DDHAL_MISC2CB32_GETDRIVERSTATE |
        V9X_DDHAL_MISC2CB32_DESTROYDDLOCAL,
    0ul,
    (V9X_DD_CODE_PTR)V9xDdCreateSurfaceEx,
    (V9X_DD_CODE_PTR)V9xDdGetDriverState,
    (V9X_DD_CODE_PTR)V9xDdDestroyDDLocal
};

/* The surface a DDI 7 context names by handle, or null. */
static V9X_D3D_SURFACE_HANDLE *v9x_d3d_ddi7_surface(
    const V9X_D3D_CONTEXT *context, DWORD handle)
{
    V9X_D3D_SURFACE_HANDLE *entry;

    if (handle == 0ul) {
        return 0;
    }
    entry = v9x_d3d_handles_here(0) != 0
        ? v9x_d3d_handles_find(v9x_d3d_handles_here(0), context->dd_local,
                               handle)
        : 0;
    if (entry == 0) {
        v9x_d3d_ddi7_log("unknown-handle", (DWORD)context->dd_local, handle,
                         0ul, 0ul);
    }
    return entry;
}

/* Flip-chain targets whose handle had moved to another surface, logged up
 * to this many times a boot. */
#define V9X_D3D_SETRT_MOVED_LOGGED 8ul
/* A flip chain's surfaces: front and two back buffers is three; the walk
 * stops at this many links whatever the list says. */
#define V9X_D3D_FLIP_CHAIN_LINKS 8u

static DWORD v9x_d3d_setrt_moved_logged = 0ul;

/*
 * The flip-chain surface that holds handle now, starting from surface, the
 * one the handle table recorded at CreateSurfaceEx.
 *
 * A flip rotates the chain's memory among its local objects, and moves the
 * CreateSurfaceEx handles with it, so one handle keeps naming one page
 * while the object the table recorded points at another after every flip.
 * Read through that object, SETRENDERTARGET's handle drew into a page that
 * turns the other way round the chain: on the 4570 (boot 169, 3DMark 2000
 * Game 1, triple buffered) the first draw after each flip went to the page
 * just put on screen one flip in three, and 21,358 draws went to the page
 * being shown (docs\issues\2026-11-01-haswell-3dmark2000-flicker-and-
 * blocky-sky.md). DDI 6 names the target by the application's own surface
 * and never had this. A surface outside a flip chain, or a chain where no
 * object holds the handle, is returned as it is.
 */
static V9X_DD_SURFACE_LCL *v9x_d3d_ddi7_chain_holder(
    V9X_DD_SURFACE_LCL *surface, DWORD handle)
{
    const V9X_DD_ATTACH_NODE *node;
    V9X_DD_SURFACE_LCL *at = surface;
    unsigned int links;

    if (surface == 0 || IsBadReadPtr(surface, sizeof(*surface)) ||
        (surface->ddsCaps & V9X_DDSCAPS_FLIP) == 0ul ||
        v9x_d3d_surface_handle_of(surface) == handle) {
        return surface;
    }

    /* Each surface of the chain is attached to the one before it, and the
     * last to the front: follow the attachment that is itself a flip
     * surface. */
    for (links = 0u; links < V9X_D3D_FLIP_CHAIN_LINKS; ++links) {
        V9X_DD_SURFACE_LCL *next = 0;

        node = IsBadReadPtr((const void *)at->lpAttachList,
                            sizeof(V9X_DD_ATTACH_NODE))
                   ? 0 : (const V9X_DD_ATTACH_NODE *)at->lpAttachList;
        while (node != 0 && !IsBadReadPtr(node, sizeof(*node))) {
            if (node->object != 0 && node->object != at &&
                !IsBadReadPtr(node->object, sizeof(*node->object)) &&
                (node->object->ddsCaps & V9X_DDSCAPS_FLIP) != 0ul) {
                next = node->object;
                break;
            }
            node = node->next;
        }
        if (next == 0 || next == surface) {
            break;
        }
        if (v9x_d3d_surface_handle_of(next) == handle) {
            if (v9x_d3d_setrt_moved_logged < V9X_D3D_SETRT_MOVED_LOGGED) {
                ++v9x_d3d_setrt_moved_logged;
                v9x_d3d_ddi7_log("setrt-moved", handle, (DWORD)surface,
                                 (DWORD)next, links);
            }
            return next;
        }
        at = next;
    }
    return surface;
}

/*
 * The back buffer of the flip chain whose front is front: the attachment
 * of front that carries BACKBUFFER, the surface the next flip puts on
 * screen. 0 when front heads no flip chain or none is found.
 */
static V9X_DD_SURFACE_LCL *v9x_d3d_ddi8_chain_back(V9X_DD_SURFACE_LCL *front)
{
    const V9X_DD_ATTACH_NODE *node;
    unsigned int links;

    if (front == 0 || IsBadReadPtr(front, sizeof(*front)) ||
        (front->ddsCaps & V9X_DDSCAPS_FLIP) == 0ul ||
        IsBadReadPtr((const void *)front->lpAttachList,
                     sizeof(V9X_DD_ATTACH_NODE))) {
        return 0;
    }
    node = (const V9X_DD_ATTACH_NODE *)front->lpAttachList;
    for (links = 0u; node != 0 && links < V9X_D3D_FLIP_CHAIN_LINKS;
         ++links) {
        if (IsBadReadPtr(node, sizeof(*node))) {
            return 0;
        }
        if (node->object != 0 && node->object != front &&
            !IsBadReadPtr(node->object, sizeof(*node->object)) &&
            (node->object->ddsCaps &
             (V9X_DDSCAPS_FLIP | V9X_DDSCAPS_BACKBUFFER)) ==
                (V9X_DDSCAPS_FLIP | V9X_DDSCAPS_BACKBUFFER)) {
            return node->object;
        }
        node = node->next;
    }
    return 0;
}

/*
 * The surface of surface's flip chain whose memory is now at offset (as
 * v9x_surface_offset gives it), surface itself included; 0 when none is.
 */
static V9X_DD_SURFACE_LCL *v9x_d3d_ddi8_chain_page(V9X_DD_SURFACE_LCL *surface,
                                                  DWORD offset)
{
    V9X_DD_SURFACE_LCL *at = surface;
    unsigned int links;

    for (links = 0u; at != 0 && links < V9X_D3D_FLIP_CHAIN_LINKS; ++links) {
        const V9X_DD_ATTACH_NODE *node;
        V9X_DD_SURFACE_LCL *next = 0;

        if (IsBadReadPtr(at, sizeof(*at)) ||
            (at->ddsCaps & V9X_DDSCAPS_FLIP) == 0ul) {
            return 0;
        }
        if (v9x_surface_offset(at) == offset) {
            return at;
        }
        node = IsBadReadPtr((const void *)at->lpAttachList,
                            sizeof(V9X_DD_ATTACH_NODE))
                   ? 0 : (const V9X_DD_ATTACH_NODE *)at->lpAttachList;
        while (node != 0 && !IsBadReadPtr(node, sizeof(*node))) {
            if (node->object != 0 && node->object != at &&
                !IsBadReadPtr(node->object, sizeof(*node->object)) &&
                (node->object->ddsCaps & V9X_DDSCAPS_FLIP) != 0ul) {
                next = node->object;
                break;
            }
            node = node->next;
        }
        if (next == surface) {
            return 0;
        }
        at = next;
    }
    return 0;
}

/*
 * D3DTSS_TEXTUREMAP at DDI 7 names a surface by handle. The DDI 6 code
 * draws from a texture record (V9X_D3D_TEXTURE), so the handle is turned
 * into one: made the first time this context uses the surface, kept in the
 * handle's entry after that. Released with the context, or with the
 * surface (v9x_d3d_textures_forget_surface). A held entry's copy is not the
 * surface DestroySurface names, so its record stays until the handle is
 * used again: the table must have a record for every handle.
 */
typedef char v9x_d3d_a_record_for_every_handle[
    V9X_D3D_TEXTURE_COUNT >= V9X_D3D_SURFACE_HANDLES ? 1 : -1];

static DWORD v9x_d3d_ddi7_texture(V9X_D3D_CONTEXT *context, DWORD handle)
{
    V9X_D3D_SURFACE_HANDLE *entry = v9x_d3d_ddi7_surface(context, handle);
    V9X_D3D_TEXTURE *texture;
    DWORD tried;

    if (entry == 0) {
        return 0ul;
    }
    texture = (V9X_D3D_TEXTURE *)entry->user;
    if (texture != 0 && texture->active != 0ul &&
        texture->context == (DWORD)context &&
        texture->lcl == (V9X_DD_SURFACE_LCL *)entry->surface) {
        return entry->user;
    }
    for (tried = 0ul; tried < V9X_D3D_TEXTURE_COUNT; ++tried) {
        DWORD index = (v9x_d3d_texture_next + tried) % V9X_D3D_TEXTURE_COUNT;

        if (v9x_d3d_textures[index].active == 0ul) {
            v9x_d3d_textures[index].active = 1ul;
            v9x_d3d_textures[index].context = (DWORD)context;
            v9x_d3d_textures[index].surface = 0;
            v9x_d3d_textures[index].lcl =
                (V9X_DD_SURFACE_LCL *)entry->surface;
            v9x_d3d_texture_next = (index + 1ul) % V9X_D3D_TEXTURE_COUNT;
            entry->user = (v9x_u32)&v9x_d3d_textures[index];
            return entry->user;
        }
    }
    if (v9x_hal != 0) {
        ++v9x_hal->d3d_diagnostics.texture_table_full;
    }
    return 0ul;
}

/* Bytes per pixel of a surface: its own format, or the display's. */
static DWORD v9x_d3d_surface_pixel_bytes(const V9X_DD_SURFACE_LCL *lcl)
{
    DWORD bits = v9x_hal->fb.bits_per_pixel;

    if ((lcl->dwFlags & V9X_DDRAWISURF_HASPIXELFORMAT) != 0ul) {
        bits = lcl->lpGbl->ddpfSurface.dwRGBBitCount;
    }
    return (bits + 7ul) / 8ul;
}

/*
 * A surface's copy cell: a pixel of v9x_d3d_surface_pixel_bytes, or for a
 * DXT FourCC its 4 x 4 block, 8 bytes for DXT1 and 16 for DXT2-5. A DXT
 * surface has no bit count, so a copy by pixel bytes moves nothing.
 */
#define V9X_D3D_DXT_BLOCK 4ul

static void v9x_d3d_surface_cell(const V9X_DD_SURFACE_LCL *lcl, DWORD *edge,
                                 DWORD *bytes)
{
    const V9X_DDPIXELFORMAT *pf = &lcl->lpGbl->ddpfSurface;

    *edge = 1ul;
    *bytes = v9x_d3d_surface_pixel_bytes(lcl);
    if ((lcl->dwFlags & V9X_DDRAWISURF_HASPIXELFORMAT) == 0ul ||
        (pf->dwFlags & (V9X_DDPF_FOURCC | V9X_DDPF_D3DFORMAT)) == 0ul) {
        return;
    }
    if (pf->dwFourCC == V9X_D3DFMT_DXT1) {
        *edge = V9X_D3D_DXT_BLOCK;
        *bytes = 8ul;
    } else if (pf->dwFourCC >= 0x32545844ul &&
               pf->dwFourCC <= V9X_D3DFMT_DXT5) {
        *edge = V9X_D3D_DXT_BLOCK;
        *bytes = 16ul;
    } else if (pf->dwFourCC == V9X_D3DFMT_L16) {
        /* By its code alone, with no bit count (3DMark03's volumes;
         * V9XD9 Volume9L16 read them black). */
        *bytes = 2ul;
    } else if (pf->dwFourCC >= V9X_D3DFMT_R16F &&
               pf->dwFourCC <= V9X_D3DFMT_A32B32G32R32F) {
        /* The float formats, likewise by code: 2, 4, 8, 4, 8, 16. */
        static const BYTE float_bytes[6] = { 2u, 4u, 8u, 4u, 8u, 16u };

        *bytes = (DWORD)float_bytes[pf->dwFourCC - V9X_D3DFMT_R16F];
    }
}

DWORD v9x_d3d_lock_address(const V9X_DD_SURFACE_LCL *surface,
                           const LONG *rect)
{
    const V9X_DDPIXELFORMAT *format;
    DWORD edge;
    DWORD bytes;
    DWORD row;

    if (surface == 0 || surface->lpGbl == 0 ||
        surface->lpGbl->fpVidMem == 0ul ||
        (surface->dwFlags & V9X_DDRAWISURF_HASPIXELFORMAT) == 0ul ||
        (surface->ddsCaps & V9X_DDSCAPS_SYSTEMMEMORY) != 0ul) {
        return 0ul;
    }
    format = &surface->lpGbl->ddpfSurface;
    if ((format->dwFlags & (V9X_DDPF_FOURCC | V9X_DDPF_D3DFORMAT)) == 0ul) {
        return 0ul;
    }
    v9x_d3d_surface_cell(surface, &edge, &bytes);
    row = (DWORD)surface->lpGbl->lPitch;
    if (edge != 1ul) {
        /* DXT: its rows of blocks lie one after another where the CPU has
         * it, and lPitch is all of them. */
        if (rect == 0) {
            return 0ul;
        }
        row = ((DWORD)surface->lpGbl->wWidth + edge - 1ul) / edge * bytes;
    } else if (format->dwFourCC != V9X_D3DFMT_L16 &&
               (format->dwFourCC < V9X_D3DFMT_R16F ||
                format->dwFourCC > V9X_D3DFMT_A32B32G32R32F)) {
        return 0ul;
    }
    if (rect == 0) {
        return surface->lpGbl->fpVidMem;
    }
    return surface->lpGbl->fpVidMem + (DWORD)rect[1] / edge * row +
           (DWORD)rect[0] / edge * bytes;
}

/* The next mip level attached to `level`, or null. */
static const V9X_DD_SURFACE_LCL *v9x_d3d_mip_next(
    const V9X_DD_SURFACE_LCL *level)
{
    const V9X_DD_ATTACH_NODE *node;

    if ((level->ddsCaps & V9X_DDSCAPS_MIPMAP) == 0ul) {
        return 0;
    }
    node = (const V9X_DD_ATTACH_NODE *)level->lpAttachList;
    while (node != 0) {
        if (node->object != 0 && node->object != level &&
            (node->object->ddsCaps & V9X_DDSCAPS_MIPMAP) != 0ul) {
            return node->object;
        }
        node = node->next;
    }
    return 0;
}

/* The first TEXBLTs an engine wrote cell by cell, with both pitches, so a
 * run shows what the source's lPitch is (texblt-cells in V9XD7.LOG). */
#define V9X_D3D_TEXBLT_CELLS_LOGS 8ul

static DWORD v9x_d3d_texblt_cells_logged;

/* The first cube faces TEXBLT copied, or found missing (cube-texblt-face
 * in V9XPS.LOG): whether the faces are attached where looked for. */
#define V9X_D3D_CUBE_TEXBLT_LOGS 24ul

static DWORD v9x_d3d_cube_texblt_faces_logged;

/*
 * TEXBLT (D3DHAL_DP2TEXBLT: destination and source handles, the point in
 * the destination, the source rectangle, flags): the DX7 texture manager's
 * upload. A whole mip chain is copied level by level, the rectangle and
 * point halved each level, while both chains have a level of the same
 * pixel size. A destination handle of zero asks only that the source be
 * made resident, which a texture already in video memory is. Done by the
 * CPU after the engine has finished with every surface. A DirectX 9
 * lightweight destination has a surface for its top only; its lower
 * levels are where the engine placed them (texture_level). A level the
 * engine keeps in another order than rows it writes itself
 * (texture_write_cells). A cube names its +X top and is copied whole,
 * every face's chain (the DDK's TexBlt), the other faces by the handles
 * their held copy kept (V9X_D3D_HELD.face_handles); before, only +X's
 * chain was copied (3DMark03 GT1's cubes on the R7 250, docs\issues\
 * 2026-12-08-r7-250-3dmark03-gt1-garbled-textures.md).
 *
 * v9x_d3d_texblt_chain copies one chain: destination and source tops.
 */
static void v9x_d3d_texblt_chain(const DWORD *words,
                                 const V9X_DD_SURFACE_LCL *destination,
                                 const V9X_DD_SURFACE_LCL *source)
{
    const V9X_D3D_ENGINE_OPS *engine = v9x_d3d_engine();
    const V9X_DD_SURFACE_LCL *dest_top = destination;
    long dest_x = (long)words[2];
    long dest_y = (long)words[3];
    long left = (long)words[4];
    long top = (long)words[5];
    long right = (long)words[6];
    long bottom = (long)words[7];
    DWORD level;

    for (level = 0ul; source != 0 && level < 16ul; ++level) {
        const V9X_DD_SURFACE_GBL *sg = source->lpGbl;
        DWORD dest_memory;
        LONG dest_pitch;
        DWORD dest_width;
        DWORD dest_height;
        DWORD edge;
        DWORD bytes;
        DWORD dest_edge;
        DWORD dest_bytes;
        long x0 = left >> level;
        long y0 = top >> level;
        long x1 = right >> level;
        long y1 = bottom >> level;
        long dx = dest_x >> level;
        long dy = dest_y >> level;
        long cells_w;
        long cells_h;
        long row;
        int written = 0;

        /* The destination's level: its own surface, or below the top of a
         * DirectX 9 lightweight chain, which has none, where the engine
         * placed it (V9X_D3D_ENGINE_OPS.texture_level). */
        if (destination != 0 && destination->lpGbl != 0) {
            dest_memory = destination->lpGbl->fpVidMem;
            dest_pitch = destination->lpGbl->lPitch;
            dest_width = (DWORD)destination->lpGbl->wWidth;
            dest_height = (DWORD)destination->lpGbl->wHeight;
        } else if (destination != 0 || engine == 0 ||
                   engine->texture_level == 0 ||
                   !engine->texture_level(dest_top, level, &dest_memory,
                                          &dest_pitch, &dest_width,
                                          &dest_height)) {
            if (destination != 0) {
                v9x_d3d_ddi7_log("texblt-refused", words[0], words[1], level,
                                 0ul);
            }
            break;
        }
        if (sg == 0) {
            v9x_d3d_ddi7_log("texblt-refused", words[0], words[1], level, 0ul);
            break;
        }
        v9x_d3d_surface_cell(source, &edge, &bytes);
        v9x_d3d_surface_cell(dest_top, &dest_edge, &dest_bytes);
        if (dest_memory == 0ul || sg->fpVidMem == 0ul || bytes == 0ul ||
            bytes != dest_bytes || edge != dest_edge) {
            v9x_d3d_ddi7_log("texblt-refused", words[0], words[1], level,
                             bytes);
            break;
        }
        if (x1 <= x0) {
            x1 = x0 + 1l;
        }
        if (y1 <= y0) {
            y1 = y0 + 1l;
        }
        /* In cells: pixels, or DXT blocks, a part block counting whole. */
        x0 /= (long)edge;
        y0 /= (long)edge;
        x1 = (x1 + (long)edge - 1l) / (long)edge;
        y1 = (y1 + (long)edge - 1l) / (long)edge;
        dx /= (long)edge;
        dy /= (long)edge;
        /* Clipped to both surfaces. */
        cells_w = ((long)sg->wWidth + (long)edge - 1l) / (long)edge;
        cells_h = ((long)sg->wHeight + (long)edge - 1l) / (long)edge;
        if (x1 > cells_w) {
            x1 = cells_w;
        }
        if (y1 > cells_h) {
            y1 = cells_h;
        }
        cells_w = ((long)dest_width + (long)edge - 1l) / (long)edge;
        cells_h = ((long)dest_height + (long)edge - 1l) / (long)edge;
        if (dx + (x1 - x0) > cells_w) {
            x1 = x0 + cells_w - dx;
        }
        if (dy + (y1 - y0) > cells_h) {
            y1 = y0 + cells_h - dy;
        }
        /* A level the engine keeps in another order (the Oland's DXT
         * tiles) is written by the engine, cell by cell. */
        if (destination != 0 && engine != 0 &&
            engine->texture_write_cells != 0 && x1 > x0 && y1 > y0 &&
            dx >= 0l && dy >= 0l &&
            engine->texture_write_cells(destination, (DWORD)dx, (DWORD)dy,
                                        (const BYTE *)sg->fpVidMem +
                                            y0 * sg->lPitch +
                                            x0 * (long)bytes,
                                        sg->lPitch, bytes,
                                        (DWORD)(x1 - x0),
                                        (DWORD)(y1 - y0))) {
            if (v9x_d3d_texblt_cells_logged < V9X_D3D_TEXBLT_CELLS_LOGS) {
                ++v9x_d3d_texblt_cells_logged;
                v9x_d3d_ddi7_log("texblt-cells",
                                 ((DWORD)sg->wWidth << 16) |
                                     (DWORD)sg->wHeight,
                                 (DWORD)sg->lPitch,
                                 (DWORD)destination->lpGbl->lPitch,
                                 (level << 16) | bytes);
            }
            written = 1;
        }
        for (row = y0; !written && row < y1 && x1 > x0; ++row) {
            const BYTE *from = (const BYTE *)sg->fpVidMem +
                               row * sg->lPitch + x0 * (long)bytes;
            BYTE *to = (BYTE *)dest_memory +
                       (dy + row - y0) * dest_pitch + dx * (long)bytes;
            DWORD count = (DWORD)(x1 - x0) * bytes;
            DWORD i;

            for (i = 0ul; i < count; ++i) {
                to[i] = from[i];
            }
        }
        destination = destination != 0 ? v9x_d3d_mip_next(destination) : 0;
        source = v9x_d3d_mip_next(source);
    }
}

/* A held cube's face handles (V9X_D3D_HELD.face_handles), or null for an
 * entry that is not a held cube's +X top. */
static const DWORD *v9x_d3d_held_faces(const V9X_D3D_SURFACE_HANDLE *entry)
{
    const V9X_D3D_HELD *held;

    if (entry == 0 || entry->held == 0ul || entry->surface == 0) {
        return 0;
    }
    held = (const V9X_D3D_HELD *)entry->surface;
    return held->face_handles[0] != 0ul ? held->face_handles : 0;
}

static int v9x_d3d_ddi7_texblt(V9X_D3D_CONTEXT *context,
                               const v9x_u8 *entry)
{
    const DWORD *words = (const DWORD *)entry;
    V9X_D3D_SURFACE_HANDLE *destination_entry;
    V9X_D3D_SURFACE_HANDLE *source_entry;
    const V9X_DD_SURFACE_LCL *destination;
    const V9X_DD_SURFACE_LCL *source;
    const DWORD *dest_faces;
    const DWORD *source_faces;
    DWORD face;

    /* Step 5c: a TEXBLT that names a cube, as it arrives. */
    if (v9x_d3d_cube_handle_seen(words[0]) ||
        v9x_d3d_cube_handle_seen(words[1])) {
        v9x_d3d_ps_log("cube-texblt", words[0], words[1],
                       (words[6] << 16) | (words[7] & 0xfffful), words[8]);
    }
    if (words[0] == 0ul) {
        return 1;
    }
    destination_entry = v9x_d3d_ddi7_surface(context, words[0]);
    source_entry = v9x_d3d_ddi7_surface(context, words[1]);
    if (destination_entry == 0 || source_entry == 0) {
        return 1;
    }
    destination = (const V9X_DD_SURFACE_LCL *)destination_entry->surface;
    source = (const V9X_DD_SURFACE_LCL *)source_entry->surface;
    (void)v9x_render_drain(1);
    /* A source drawn as a target is read here by the CPU. */
    v9x_d3d_surface_access(source, 0);
    v9x_d3d_surface_access(destination, 1);
    /* As a Blt: an engine that keeps a copy of the texture must not sample
     * the old one. */
    v9x_d3d_surface_written(destination);
    v9x_d3d_cpu_access(destination);
    v9x_d3d_cpu_access(source);
    v9x_d3d_texblt_chain(words, destination, source);
    dest_faces = v9x_d3d_held_faces(destination_entry);
    source_faces = v9x_d3d_held_faces(source_entry);
    if (dest_faces == 0 || source_faces == 0) {
        return 1;
    }
    /* A cube: +X above, the other five faces by their own handles. */
    for (face = 1ul; face < V9X_D3D_CUBE_FACES; ++face) {
        V9X_D3D_SURFACE_HANDLE *d =
            dest_faces[face] != 0ul
                ? v9x_d3d_ddi7_surface(context, dest_faces[face]) : 0;
        V9X_D3D_SURFACE_HANDLE *s =
            source_faces[face] != 0ul
                ? v9x_d3d_ddi7_surface(context, source_faces[face]) : 0;
        DWORD copied = 0ul;

        if (d != 0 && s != 0) {
            v9x_d3d_texblt_chain(words,
                                 (const V9X_DD_SURFACE_LCL *)d->surface,
                                 (const V9X_DD_SURFACE_LCL *)s->surface);
            copied = 1ul;
        }
        if (v9x_d3d_cube_texblt_faces_logged < V9X_D3D_CUBE_TEXBLT_LOGS) {
            ++v9x_d3d_cube_texblt_faces_logged;
            v9x_d3d_ps_log("cube-texblt-face", words[0], face,
                           (dest_faces[face] << 16) |
                               (source_faces[face] & 0xfffful),
                           copied);
        }
    }
    return 1;
}

/*
 * A surface's slice bytes: its lSlicePitch (dwBlockSizeY), which an
 * engine that places volumes sets (d3d_vi.c), else its rows end to end,
 * a system-memory volume's packing.
 */
static DWORD v9x_d3d_slice_pitch(const V9X_DD_SURFACE_GBL *g)
{
    if (g->dwBlockSizeY != 0ul) {
        return g->dwBlockSizeY;
    }
    return (DWORD)g->lPitch * (DWORD)g->wHeight;
}

/* The first VOLUMEBLTs as they arrive, with each surface's pitches. */
#define V9X_D3D_VOLUME_BLT_LOGS 4ul

static DWORD v9x_d3d_volume_blts_logged;

/*
 * VOLUMEBLT (D3DHAL_DP2VOLUMEBLT: destination and source handles, the
 * point in the destination, the source box (left, top, right, bottom,
 * front, back), flags), slice 5f5 of docs\plans\directx9c-shader-model-
 * 3.md: the texture manager's upload of a volume, the whole chain level
 * by level as TEXBLT copies a texture's, the box and point halved each
 * level, each slice's rows at its surface's slice pitch. Done by the CPU
 * after the engine has finished. Measured on the 4570: one per texture,
 * the box its level 0 whole, the source the system-memory copy.
 */
static int v9x_d3d_ddi9_volume_blt(V9X_D3D_CONTEXT *context,
                                   const DWORD *words)
{
    const V9X_D3D_ENGINE_OPS *ops = v9x_d3d_engine();
    V9X_D3D_SURFACE_HANDLE *destination_entry;
    V9X_D3D_SURFACE_HANDLE *source_entry;
    const V9X_DD_SURFACE_LCL *destination;
    const V9X_DD_SURFACE_LCL *source;
    DWORD level;

    if (words[0] == 0ul) {
        return 1;
    }
    destination_entry = v9x_d3d_ddi7_surface(context, words[0]);
    source_entry = v9x_d3d_ddi7_surface(context, words[1]);
    if (destination_entry == 0 || source_entry == 0) {
        return 1;
    }
    destination = (const V9X_DD_SURFACE_LCL *)destination_entry->surface;
    source = (const V9X_DD_SURFACE_LCL *)source_entry->surface;
    if (destination != 0 && source != 0 && destination->lpGbl != 0 &&
        source->lpGbl != 0 &&
        v9x_d3d_volume_blts_logged < V9X_D3D_VOLUME_BLT_LOGS) {
        ++v9x_d3d_volume_blts_logged;
        v9x_d3d_ddi7_log("volume-blt", words[0], words[1],
                         (DWORD)destination->lpGbl->lPitch |
                             (destination->lpGbl->dwBlockSizeY << 16),
                         (DWORD)source->lpGbl->lPitch |
                             (source->lpGbl->dwBlockSizeY << 16));
    }
    (void)v9x_render_drain(1);
    v9x_d3d_surface_written(destination);
    v9x_d3d_cpu_access(destination);
    v9x_d3d_cpu_access(source);
    for (level = 0ul; destination != 0 && source != 0 && level < 16ul;
         ++level) {
        const V9X_DD_SURFACE_GBL *dg = destination->lpGbl;
        const V9X_DD_SURFACE_GBL *sg = source->lpGbl;
        DWORD edge;
        DWORD bytes;
        DWORD dest_edge;
        DWORD dest_bytes;
        long x0 = (long)words[5] >> level;
        long y0 = (long)words[6] >> level;
        long x1 = (long)words[7] >> level;
        long y1 = (long)words[8] >> level;
        long z0 = (long)words[9] >> level;
        long z1 = (long)words[10] >> level;
        long dx = (long)words[2] >> level;
        long dy = (long)words[3] >> level;
        long dz = (long)words[4] >> level;
        long z;
        long row;

        if (dg == 0 || sg == 0 || dg->fpVidMem == 0ul || sg->fpVidMem == 0ul) {
            break;
        }
        v9x_d3d_surface_cell(source, &edge, &bytes);
        v9x_d3d_surface_cell(destination, &dest_edge, &dest_bytes);
        if (edge != 1ul || dest_edge != 1ul || bytes == 0ul ||
            bytes != dest_bytes) {
            v9x_d3d_ddi7_log("volume-blt-refused", words[0], words[1], level,
                             bytes);
            break;
        }
        if (x1 <= x0) {
            x1 = x0 + 1l;
        }
        if (y1 <= y0) {
            y1 = y0 + 1l;
        }
        if (z1 <= z0) {
            z1 = z0 + 1l;
        }
        /* Rows and columns clipped to both surfaces; slices are trusted to
         * the box, as the runtime validated it against the volume. */
        if (x1 > (long)sg->wWidth) {
            x1 = (long)sg->wWidth;
        }
        if (y1 > (long)sg->wHeight) {
            y1 = (long)sg->wHeight;
        }
        if (dx + (x1 - x0) > (long)dg->wWidth) {
            x1 = x0 + (long)dg->wWidth - dx;
        }
        if (dy + (y1 - y0) > (long)dg->wHeight) {
            y1 = y0 + (long)dg->wHeight - dy;
        }
        for (z = z0; z < z1; ++z) {
            /* The destination slice where the engine says, when it keeps
             * its slices unevenly (H5f5), else at the slice pitch. */
            DWORD slice = 0ul;
            BYTE *slice_base;

            if (ops == 0 || ops->volume_slice == 0 ||
                !ops->volume_slice(destination, (DWORD)(dz + z - z0),
                                   &slice)) {
                slice = dg->fpVidMem +
                        (DWORD)((dz + z - z0) *
                                (long)v9x_d3d_slice_pitch(dg));
            }
            slice_base = (BYTE *)slice;
            for (row = y0; row < y1 && x1 > x0; ++row) {
                const BYTE *from = (const BYTE *)sg->fpVidMem +
                                   z * (long)v9x_d3d_slice_pitch(sg) +
                                   row * sg->lPitch + x0 * (long)bytes;
                BYTE *to = slice_base +
                           (dy + row - y0) * dg->lPitch + dx * (long)bytes;
                DWORD count = (DWORD)(x1 - x0) * bytes;
                DWORD i;

                for (i = 0ul; i < count; ++i) {
                    to[i] = from[i];
                }
            }
        }
        destination = v9x_d3d_mip_next(destination);
        source = v9x_d3d_mip_next(source);
    }
    return 1;
}

static void v9x_d3d_ps_flush(void);

/*
 * A VIEWPORTINFO entry (x, y, width, height): the rectangle every later
 * draw the core clips is cut to (v9x_d3d_viewport_rect). What was gathered
 * under the old one is drawn first.
 */
static void v9x_d3d_viewport_record(V9X_D3D_CONTEXT *context,
                                    const DWORD *entry)
{
    if (context->viewport_set != 0ul && context->viewport_x == entry[0] &&
        context->viewport_y == entry[1] &&
        context->viewport_width == entry[2] &&
        context->viewport_height == entry[3]) {
        return;
    }
    v9x_d3d_dp2_draw_run();
    v9x_d3d_ps_flush();
    context->viewport_x = entry[0];
    context->viewport_y = entry[1];
    context->viewport_width = entry[2];
    context->viewport_height = entry[3];
    context->viewport_set = 1ul;
}

/*
 * The page of holder's flip chain a DDI 8 program draws into, whichever of
 * them a handle named (v9x_d3d_ddi7_set_target has why): the one the next
 * flip shows, or the front's back buffer until flips have told. holder itself
 * when it is that one, or in no chain.
 */
static V9X_DD_SURFACE_LCL *v9x_d3d_ddi8_drawn_page(
    V9X_DD_SURFACE_LCL *holder)
{
    V9X_DD_SURFACE_LCL *page = 0;
    DWORD next;

    if ((holder->ddsCaps & V9X_DDSCAPS_FLIP) == 0ul) {
        return holder;
    }
    if (v9x_present_next_page(&next)) {
        page = v9x_d3d_ddi8_chain_page(holder, next);
    }
    if (page == 0 &&
        (holder->ddsCaps & V9X_DDSCAPS_PRIMARYSURFACE) != 0ul) {
        page = v9x_d3d_ddi8_chain_back(holder);
    }
    return page != 0 ? page : holder;
}

/*
 * The DirectX 7 records (the walker's dx7 sink), and VIEWPORTINFO and
 * ZRANGE, which it is shown too. Material, light, transform and viewport
 * records go to the context's T&L state (step 6) when it has one; clip
 * planes are consumed unused, none being claimed. STATESET goes back to
 * the runtime's parser until the log says what it sends.
 */
/*
 * A DDI 7 context's target and depth from CreateSurfaceEx handles, depth
 * 0 for none: SETRENDERTARGET's entry, and at DDI 9 SETRENDERTARGET2 and
 * SETDEPTHSTENCIL, which each change one of the two and keep the other.
 * Every frame of a flip chain sets one, so it is logged only when it
 * fails (3DMark 2000 filled the log with 2,800 that did).
 */
#define V9X_D3D_SETRT_DETAIL_LOGS 12ul

static DWORD v9x_d3d_setrt_detail_logged;

static void v9x_d3d_ddi7_set_target(V9X_D3D_CONTEXT *context,
                                    DWORD target_handle, DWORD depth_handle)
{
    V9X_D3D_SURFACE_HANDLE *target =
        v9x_d3d_ddi7_surface(context, target_handle);
    V9X_D3D_SURFACE_HANDLE *depth =
        v9x_d3d_ddi7_surface(context, depth_handle);
    V9X_DD_SURFACE_LCL *holder = 0;
    DWORD traced = target_handle;
    DWORD z_enable;
    DWORD z_write;
    int set;

    v9x_d3d_dp2_draw_run();
    if (target != 0) {
        holder = v9x_d3d_ddi7_chain_holder(
            (V9X_DD_SURFACE_LCL *)target->surface, target_handle);
    }
    if (holder != 0 && holder != (V9X_DD_SURFACE_LCL *)target->surface) {
        traced |= V9X_PRESENT_SETRT_MOVED;
    }
    if (holder != 0 &&
        (holder->ddsCaps & V9X_DDSCAPS_PRIMARYSURFACE) != 0ul) {
        traced |= V9X_PRESENT_SETRT_PRIMARY;
    }

    /*
     * Direct3D 8 and 9 have no way to render into the front buffer of a
     * flip chain: only back buffers can be a swap chain's target. So at
     * DDI 8 a target that resolves to the chain's front is the runtime's
     * handle naming the page the last flip put on screen, and the back
     * buffer is what was meant. Madagascar (RenderWare, Direct3D 9) on
     * the HD 2500 sent SETRENDERTARGET right after every flip with the
     * handle the front surface held, alternating handles 3 and 2, so 98%
     * of its draws went into the page on the monitor - a torn picture -
     * while V9XD9's RTFlip9, the same calls in the same order, got the
     * back surface's handle every frame (M-KCC008, 2026-12-14). What puts
     * the runtime one flip out of step with DirectDraw is not found.
     * At DDI 7 a primary target can be meant, and is left as it is.
     */
    /*
     * Nor can it draw into any page but the next one the chain shows: a
     * swap chain's back buffer is the page the next Present puts on screen,
     * and the handle only names which. Max Payne (triple buffered, the
     * M4800, 2026-12-21) once named the pages one in the wrong order for a
     * whole run after making its device a second time: one handle named the
     * front, one the page two flips away, and the third page was never
     * drawn, so the loading screen it held came back every third frame. So
     * at DDI 8 a target in a flipping chain is the page the next flip will
     * show, as the chain's last flips give it (v9x_present_next_page), when
     * they give it; until then, a front is its back buffer, as above.
     */
    if (context->ddi8 != 0ul && holder != 0) {
        V9X_DD_SURFACE_LCL *page = v9x_d3d_ddi8_drawn_page(holder);

        if (page != holder) {
            holder = page;
            traced |= V9X_PRESENT_SETRT_REBOUND;
        }
    }
    /*
     * At DDI 8 the runtime owns ZENABLE and ZWRITEENABLE: a target switch
     * changes neither, and the runtime sends neither again while its own
     * copy is unchanged. v9x_d3d_set_target_lcl's DDK rule (attaching a
     * depth surface turns both on) is the DX5 SetRenderTarget callback's.
     * Applied here it turned them on for GTA San Andreas's sky after a
     * render-to-texture pass that had them off: the sky wrote its 0.990
     * over the screen and hid everything farther (M-VEYK4N boot 277,
     * records 35-40: no ZENABLE or ZWRITEENABLE between the texture draws
     * at 0/0 and the sky at 1/1). It is the runtime and not the DDI that
     * decides (runtime8); a DirectX 7 or older program keeps the rule.
     */
    z_enable = context->z_enable;
    z_write = context->z_write;
    set = holder != 0 &&
          v9x_d3d_set_target_lcl(
              context, holder,
              depth != 0 ? (V9X_DD_SURFACE_LCL *)depth->surface : 0,
              depth_handle != 0ul);
    if (context->runtime8 != 0ul) {
        context->z_enable = z_enable;
        context->z_write = z_write;
    }
    v9x_d3d_drawlog_target(context, V9X_D3D_DRAWLOG_TARGET_DP2, z_enable,
                           z_write);
    /* Where the binding landed, in order with the flips and the first
     * draw after each. */
    v9x_present_trace(V9X_PRESENT_TRACE_SETRT, traced,
                      set ? context->target_offset : 0xfffffffful);
    /*
     * The handles are what the application asked for, kept whether or not
     * this pair binds. At DDI 9 SETDEPTHSTENCIL and SETRENDERTARGET2 each
     * change one: an application that switches to a smaller texture target
     * sets its smaller depth first, which with the back buffer still the
     * target is a pair that cannot bind. Dropped, the new depth was lost
     * and the texture target was then paired with the old one (3DMark03
     * on the R7 250: 268 setrt-refused, every one the back buffer with a
     * new depth). The context keeps drawing to the last pair that bound
     * until one does.
     */
    context->ddi9_target = target_handle;
    context->ddi9_depth = depth_handle;
    if (!set) {
        v9x_d3d_ddi7_log("setrt-refused", target_handle, depth_handle, 0ul,
                         0ul);
        /*
         * What the refused pair is, the first few times: GTA San Andreas
         * binds texture 724h with its main depth and is refused (M-VEYK4N
         * boot 264, 45 times, reason not logged), and a fixed white band
         * stands where the horizon's effect would draw. The target's size,
         * caps, format flags and bits or FourCC; the depth's size and caps.
         */
        if (v9x_d3d_setrt_detail_logged < V9X_D3D_SETRT_DETAIL_LOGS) {
            const V9X_DD_SURFACE_LCL *t =
                target != 0 ? (const V9X_DD_SURFACE_LCL *)target->surface : 0;
            const V9X_DD_SURFACE_LCL *z =
                depth != 0 ? (const V9X_DD_SURFACE_LCL *)depth->surface : 0;

            ++v9x_d3d_setrt_detail_logged;
            if (t != 0 && t->lpGbl != 0) {
                const V9X_DDPIXELFORMAT *pf = &t->lpGbl->ddpfSurface;

                v9x_d3d_ddi7_log("setrt-refused-t",
                                 ((DWORD)t->lpGbl->wWidth << 16) |
                                     (DWORD)t->lpGbl->wHeight,
                                 t->ddsCaps, pf->dwFlags,
                                 pf->dwFourCC != 0ul ? pf->dwFourCC
                                                     : pf->dwRGBBitCount);
            }
            if (z != 0 && z->lpGbl != 0) {
                v9x_d3d_ddi7_log("setrt-refused-z",
                                 ((DWORD)z->lpGbl->wWidth << 16) |
                                     (DWORD)z->lpGbl->wHeight,
                                 z->ddsCaps,
                                 z->lpGbl->ddpfSurface.dwFlags,
                                 (DWORD)z->lpGbl->lPitch);
            }
        }
    }
}

/* The walker's hold callback: while a state block is being recorded, its
 * state records are kept in the block instead of applied
 * (d3d_sblock.h). */
static int v9x_d3d_dp2_hold(void *opaque, v9x_u32 op, const v9x_u8 *record,
                            v9x_u32 bytes)
{
    V9X_D3D_DP2_USER *user = (V9X_D3D_DP2_USER *)opaque;
    V9X_D3D_SB_STORE *store = (V9X_D3D_SB_STORE *)user->context->sblock;

    if (store == 0 || !store->recording || !v9x_d3d_sb_recordable(op)) {
        return 0;
    }
    return v9x_d3d_sb_append(store, record, bytes);
}

/* STATESETEXECUTE: walk the block's records through the sink of the call
 * that named it, as if they had arrived in its command buffer. They are
 * states only, so the walk reads no vertices. */
static void v9x_d3d_sb_execute(V9X_D3D_DP2_USER *user,
                               V9X_D3D_SB_STORE *store, DWORD handle)
{
    v9x_u32 block_bytes;
    v9x_u32 at = 0ul;
    v9x_u32 record_bytes;
    v9x_u8 *block = v9x_d3d_sb_find(store, handle, &block_bytes);
    v9x_u8 *record;

    if (block == 0 || user->sink == 0) {
        ++store->missing;
        return;
    }
    ++store->executed;
    while ((record = v9x_d3d_sb_next(block, block_bytes, &at,
                                     &record_bytes)) != 0) {
        V9X_DP2_STREAM rest;
        V9X_DP2_RESULT walked;

        rest.commands = record;
        rest.command_bytes = record_bytes;
        rest.vertices = 0;
        rest.vertex_count = 0ul;
        rest.vertex_stride = 0ul;
        v9x_dp2_walk(&rest, user->sink, &walked);
    }
}

/* D3DDP2OP_STATESET: D3DHAL_DP2STATESET entries of operation, handle and
 * block type (d3dhal.h). Zero, and the runtime gets the record back as
 * before, for a context without a store or an operation not known here
 * (DirectX 8's STATESETCREATE among them). */
static int v9x_d3d_dp2_stateset(V9X_D3D_DP2_USER *user, v9x_u32 count,
                                const DWORD *words)
{
    V9X_D3D_SB_STORE *store = (V9X_D3D_SB_STORE *)user->context->sblock;
    v9x_u32 i;
    v9x_u32 found_bytes;

    if (store == 0) {
        return 0;
    }
    for (i = 0ul; i < count; ++i) {
        if (words[i * 3ul] > V9X_D3D_SB_CAPTURE) {
            v9x_d3d_ddi7_log("stateset-unknown", words[i * 3ul],
                             words[i * 3ul + 1ul], words[i * 3ul + 2ul],
                             count);
            return 0;
        }
    }
    for (i = 0ul; i < count; ++i) {
        DWORD operation = words[i * 3ul];
        DWORD handle = words[i * 3ul + 1ul];

        switch (operation) {
        case V9X_D3D_SB_BEGIN:
            v9x_d3d_sb_begin(store, handle);
            break;
        case V9X_D3D_SB_END:
            (void)v9x_d3d_sb_end(store);
            break;
        case V9X_D3D_SB_DELETE:
            v9x_d3d_sb_delete(store, handle);
            break;
        case V9X_D3D_SB_EXECUTE:
            v9x_d3d_sb_execute(user, store, handle);
            break;
        default:
            /* CAPTURE: render states from the runtime's mirror, which
             * v9x_d3d_dp2_render_state keeps; stage states from the
             * store's own. Other records keep their recorded values. */
            if (v9x_d3d_sb_find(store, handle, &found_bytes) == 0) {
                ++store->missing;
            }
            (void)v9x_d3d_sb_capture(store, handle, (const v9x_u32 *)
                                     user->rstates,
                                     user->rstates != 0
                                         ? V9X_D3DHAL_MAX_RSTATES_DX6
                                         : 0ul);
            break;
        }
    }
    return 1;
}

static int v9x_d3d_dp2_dx7(void *opaque, v9x_u32 op, v9x_u32 count,
                           const v9x_u8 *payload, v9x_u32 bytes)
{
    V9X_D3D_DP2_USER *user = (V9X_D3D_DP2_USER *)opaque;
    V9X_D3D_CONTEXT *context = user->context;
    const DWORD *words = (const DWORD *)payload;
    v9x_u32 i;

    /* The viewport, for every context at every DDI: the last entry is the
     * one that stands. */
    if (op == V9X_DP2OP_VIEWPORTINFO && count != 0ul &&
        bytes >= count * 16ul) {
        v9x_d3d_viewport_record(context, words + (count - 1ul) * 4ul);
    }
    if (op == V9X_DP2OP_ZRANGE && count != 0ul && bytes >= count * 8ul) {
        context->zrange_min = words[(count - 1ul) * 2ul];
        context->zrange_max = words[(count - 1ul) * 2ul + 1ul];
        context->zrange_set = 1ul;
    }
    /* WINFO's near w, for the W-buffer (v9x_d3d_w_depth); a near w that
     * is not positive and finite leaves 1.0. */
    if (op == V9X_DP2OP_WINFO && count != 0ul && bytes >= count * 8ul) {
        DWORD near_bits = words[(count - 1ul) * 2ul];

        if ((near_bits & 0x80000000ul) == 0ul && near_bits != 0ul &&
            (near_bits & 0x7f800000ul) != 0x7f800000ul) {
            context->w_near = near_bits;
        }
    }
    /* Outside DDI 7 the other records go back to the runtime's parser, as
     * they did when such a context had no dx7 sink; VIEWPORTINFO and ZRANGE
     * are consumed by the walker whatever this answers. */
    if (context->ddi7 == 0ul) {
        return 0;
    }
    if (op < 64ul &&
        (v9x_d3d_ddi7_ops_logged[op >> 5] & (1ul << (op & 31ul))) == 0ul) {
        v9x_d3d_ddi7_ops_logged[op >> 5] |= 1ul << (op & 31ul);
        v9x_d3d_ddi7_log("dx7-op", op, count, bytes,
                         bytes >= 4ul ? words[0] : 0ul);
    }
    switch (op) {
    case V9X_DP2OP_STATESET:
        return v9x_d3d_dp2_stateset(user, count, words);

    case V9X_DP2OP_SETRENDERTARGET:
        /* The last of the entries is the one that stands. */
        for (i = 0ul; i < count; ++i) {
            v9x_d3d_ddi7_set_target(context, words[i * 2ul],
                                    words[i * 2ul + 1ul]);
        }
        return 1;

    case V9X_DP2OP_CLEAR:
    {
        /* D3DHAL_DP2CLEAR: flags, colour, depth, stencil, then `count`
         * rectangles - Clear2's fields. */
        V9X_D3DHAL_CLEAR2DATA clear;

        v9x_d3d_dp2_draw_run();
        clear.dwhContext = (DWORD)context;
        clear.dwFlags = words[0];
        clear.dwFillColor = words[1];
        clear.dvFillDepth = *(const float *)&words[2];
        clear.dwFillStencil = words[3];
        clear.lpRects = (V9X_D3DRECT *)(payload + 16);
        clear.dwNumRects = count;
        clear.ddrval = V9X_DD_OK;
        (void)V9xD3dClear2(&clear);
        return 1;
    }

    case V9X_DP2OP_TEXBLT:
        v9x_d3d_dp2_draw_run();
        for (i = 0ul; i < count; ++i) {
            (void)v9x_d3d_ddi7_texblt(context, payload + i * 36ul);
        }
        return 1;

    /* The T&L device's records (step 6): what was gathered under the old
     * transform, light, material or viewport is drawn first. */
    case V9X_DP2OP_SETTRANSFORM:
    case V9X_DP2OP_SETLIGHT:
    case V9X_DP2OP_CREATELIGHT:
    case V9X_DP2OP_SETMATERIAL:
    case V9X_DP2OP_VIEWPORTINFO:
    case V9X_DP2OP_ZRANGE:
    case V9X_DP2OP_SETCLIPPLANE:
#if V9X_D3D_TNL_CENSUS
        if (op == V9X_DP2OP_SETTRANSFORM) {
            DWORD k;

            for (k = 0ul; k < count && (k + 1ul) * 68ul <= bytes; ++k) {
                v9x_d3d_census_transform(
                    *(const DWORD *)(payload + k * 68ul));
            }
        }
#endif
        if (op != V9X_DP2OP_SETTRANSFORM && op != V9X_DP2OP_SETLIGHT &&
            op != V9X_DP2OP_CREATELIGHT && op != V9X_DP2OP_SETMATERIAL &&
            op != V9X_DP2OP_SETCLIPPLANE) {
            v9x_d3d_drawlog_view(context, op, words, count);
        }
        if (context->tnl != 0) {
            if (v9x_d3d_tnl_pending(context)) {
                v9x_d3d_dp2_draw_run();
            }
            (void)v9x_d3d_tnl_record(
                &((V9X_D3D_TNL_BLOCK *)context->tnl)->state, op, count,
                payload, bytes);
            ++((V9X_D3D_TNL_BLOCK *)context->tnl)->state_serial;
        }
        /* And a DDI 8/9 context's own fixed-function state, which the
         * GPU vertex path builds its programs and constants from. These
         * records come here, not through the DX8/9 sink that feeds the
         * rest of that state: without this the GPU's fixed function drew
         * with identity transforms and default lights, and 3DMark03's
         * loading screens and HUD (pixel coordinates through an
         * orthographic projection) fell off screen (V9XD9 /hwvs's
         * HwvsFfOrtho, the t630, 2026-12-22). */
        v9x_d3d_vp_feed(context, op, count, payload, bytes);
        return 1;

    default:
        return 1;
    }
}

/*
 * A DDI 8 surface handle's memory and size, for a stream or index buffer:
 * what its CreateSurfaceEx entry recorded when the buffer was announced,
 * never the local half, which by a draw names another surface (boot 113:
 * 3DMark 2001 SE's stream handle 5 read caps 00010000, memory 0). Null
 * when the entry has none or it is unreadable; the first refusals are
 * logged with what the entry holds.
 */
#define V9X_D3D_DDI8_BUFFER_LOGS 16ul

static DWORD v9x_d3d_ddi8_buffer_logged;

/* Why draws lost their buffer: a handle with no entry, an entry with no
 * memory or size, and memory that cannot be read. */
#define V9X_D3D_LOST_NO_ENTRY   0u
#define V9X_D3D_LOST_NO_MEMORY  1u
#define V9X_D3D_LOST_UNREADABLE 2u

static DWORD v9x_d3d_ddi8_lost[3];

/*
 * Counted, and written at every power of two past the log's shared
 * allowance, which Need for Speed Most Wanted had spent before it lost
 * 45,977 draws (report V9X-DECTJA): "dx8-lost" the three counts and the
 * handle, "dx8-lost-at" what its entry held and the handles entered and
 * retired since the start.
 */
static void v9x_d3d_ddi8_buffer_lost(unsigned int why, DWORD handle,
                                     DWORD memory, DWORD bytes)
{
    DWORD total;

    ++v9x_d3d_ddi8_lost[why];
    total = v9x_d3d_ddi8_lost[V9X_D3D_LOST_NO_ENTRY] +
            v9x_d3d_ddi8_lost[V9X_D3D_LOST_NO_MEMORY] +
            v9x_d3d_ddi8_lost[V9X_D3D_LOST_UNREADABLE];
    if ((total & (total - 1ul)) != 0ul) {
        return;
    }
    v9x_d3d_ddi7_log_always("dx8-lost",
                            v9x_d3d_ddi8_lost[V9X_D3D_LOST_NO_ENTRY],
                            v9x_d3d_ddi8_lost[V9X_D3D_LOST_NO_MEMORY],
                            v9x_d3d_ddi8_lost[V9X_D3D_LOST_UNREADABLE],
                            handle);
    v9x_d3d_ddi7_log_always("dx8-lost-at", memory, bytes,
                            v9x_d3d_csex_entered, v9x_d3d_csex_retired);
}

static const BYTE *v9x_d3d_ddi8_buffer(const V9X_D3D_CONTEXT *context,
                                       DWORD handle, DWORD slot,
                                       DWORD *bytes)
{
    V9X_D3D_SURFACE_HANDLE *entry = v9x_d3d_ddi7_surface(context, handle);
    const BYTE *memory;

    if (entry == 0) {
        v9x_d3d_ddi8_buffer_lost(V9X_D3D_LOST_NO_ENTRY, handle, 0ul, 0ul);
        return 0;
    }
    /* A buffer the driver placed is where its last lock left it. */
    if (entry->pool != 0ul) {
        memory = v9x_d3d_vbres_read(entry->pool, bytes);
        if (memory != 0) {
            return memory;
        }
    }
    memory = (const BYTE *)entry->memory;
    if (memory == 0 || entry->bytes == 0ul ||
        !v9x_d3d_dp2_readable(slot, memory, entry->bytes)) {
        if (v9x_d3d_ddi8_buffer_logged < V9X_D3D_DDI8_BUFFER_LOGS) {
            ++v9x_d3d_ddi8_buffer_logged;
            v9x_d3d_ddi7_log("dx8-buffer", handle, (DWORD)memory,
                             entry->bytes, slot);
        }
        v9x_d3d_ddi8_buffer_lost(memory == 0 || entry->bytes == 0ul
                                     ? V9X_D3D_LOST_NO_MEMORY
                                     : V9X_D3D_LOST_UNREADABLE,
                                 handle, (DWORD)memory, entry->bytes);
        return 0;
    }
    *bytes = entry->bytes;
    return memory;
}

/* A DDI 8 buffer handle's resident pool id (d3d_vbres.c), 0 when the
 * driver did not place it. */
static DWORD v9x_d3d_ddi8_pool(const V9X_D3D_CONTEXT *context,
                               DWORD handle)
{
    V9X_D3D_SURFACE_HANDLE *entry = v9x_d3d_ddi7_surface(context, handle);

    return entry != 0 ? entry->pool : 0ul;
}

/*
 * Step 3's record of what a program makes of pixel shader 1.1 (V9XPS.LOG):
 * every shader's tokens, the first constants, and at the first draw under
 * each pixel shader what it draws with. The walker has checked each
 * entry's length.
 */
#define V9X_D3D_PS_CONST_LOGS 64ul
#define V9X_D3D_PS_SEEN       64ul

static DWORD v9x_d3d_ps_const_logged;
static DWORD v9x_d3d_ps_seen[V9X_D3D_PS_SEEN];
static DWORD v9x_d3d_ps_seen_count;

/* CREATEPIXELSHADER (handle, code bytes, code) or CREATEVERTEXSHADER
 * (handle, declaration bytes, code bytes, declaration, code) entries. */
#if V9X_D3D_VS_CENSUS
#define V9X_D3D_VS_LOG       "C:\\V9XDIAG\\V9XVS.LOG"
#define V9X_D3D_VS_LOG_LINES 40000ul
static DWORD v9x_d3d_vs_log_lines;

static void v9x_d3d_vs_log(const char *tag, DWORD a, DWORD b, DWORD c,
                           DWORD d)
{
    if (v9x_d3d_vs_log_lines >= V9X_D3D_VS_LOG_LINES) {
        return;
    }
    ++v9x_d3d_vs_log_lines;
    v9x_d3d_log_line(V9X_D3D_VS_LOG, tag, a, b, c, d);
}

static void v9x_d3d_vs_log_words(const char *tag, const DWORD *words,
                                 DWORD count)
{
    DWORD at;

    for (at = 0ul; at < count; at += 4ul) {
        v9x_d3d_vs_log(tag, words[at],
                       at + 1ul < count ? words[at + 1ul] : 0ul,
                       at + 2ul < count ? words[at + 2ul] : 0ul,
                       at + 3ul < count ? words[at + 3ul] : 0ul);
    }
}

/* The handle last set, and what has been logged once. */
static DWORD v9x_d3d_vs_census_current;
static DWORD v9x_d3d_vs_seen[256][2];
static DWORD v9x_d3d_vs_seen_n;

/* Logged the first time (a, b) is seen. */
static void v9x_d3d_vs_once(const char *tag, DWORD a, DWORD b, DWORD c,
                            DWORD d)
{
    DWORD i;

    for (i = 0ul; i < v9x_d3d_vs_seen_n; ++i) {
        if (v9x_d3d_vs_seen[i][0] == a && v9x_d3d_vs_seen[i][1] == b) {
            return;
        }
    }
    if (v9x_d3d_vs_seen_n < 256ul) {
        v9x_d3d_vs_seen[v9x_d3d_vs_seen_n][0] = a;
        v9x_d3d_vs_seen[v9x_d3d_vs_seen_n][1] = b;
        ++v9x_d3d_vs_seen_n;
    }
    v9x_d3d_vs_log(tag, a, b, c, d);
}
#endif

/* CREATEVERTEXSHADER's records (handle, declaration bytes, code bytes,
 * then both), each parsed into the table. */
static void v9x_d3d_vs_create(const V9X_D3D_CONTEXT *context,
                              v9x_u32 count, const v9x_u8 *payload)
{
    DWORD at = 0ul;
    v9x_u32 i;

    for (i = 0ul; i < count; ++i) {
        const DWORD *entry = (const DWORD *)(payload + at);
        V9X_D3D_VS_SHADER *e = v9x_d3d_vs_slot(context, entry[0], 0ul);
        v9x_status parsed;

        e->context = context;
        e->handle = entry[0];
        e->decl = 0ul;
        e->age = ++v9x_d3d_vs_age;
        parsed = v9x_vs11_parse((const v9x_u32 *)(entry + 3),
                                entry[1] / 4ul,
                                (const v9x_u32 *)(entry + 3 + entry[1] / 4ul),
                                entry[2] / 4ul, &e->program);
        e->parsed = (DWORD)parsed;
        if (parsed != V9X_STATUS_OK) {
            v9x_d3d_ps_log("vs-refused", entry[0], (DWORD)parsed, entry[1],
                           entry[2]);
        }
        at += 12ul + entry[1] + entry[2];
    }
}

/*
 * A declaration without a function (fixed-function vertex processing)
 * as the FVF code that lays out stream 0 the same way, or 0 when none
 * does: one stream, the registers in D3DVSDE order (position, weights,
 * indices, normal, point size, diffuse, specular, sets 0-7) at the
 * offsets an FVF gives them.
 */
static DWORD v9x_d3d_vs_decl_fvf(const V9X_VS11_PROGRAM *p)
{
    DWORD fvf = 0ul;
    DWORD at = 0ul;
    DWORD seen = 0ul;
    DWORD weights = 0ul;
    DWORD sets = 0ul;
    DWORD i;

    if (p->streams != 1ul || p->elements == 0ul) {
        return 0ul;
    }
    for (i = 0ul; i < p->elements; ++i) {
        const V9X_VS11_ELEMENT *e = &p->element[i];
        DWORD bytes = v9x_vs11_type_bytes(e->type);

        if (e->offset != at || e->reg < seen) {
            return 0ul;
        }
        seen = e->reg + 1ul;
        switch (e->reg) {
        case 0ul:   /* position */
            if (e->type != V9X_VS11_FLOAT3) {
                return 0ul;
            }
            fvf = 0x002ul;
            break;
        case 1ul:   /* weights */
            if (e->type > V9X_VS11_FLOAT4 || fvf != 0x002ul) {
                return 0ul;
            }
            weights = e->type + 1ul;
            fvf = 0x004ul + 2ul * weights;
            break;
        case 2ul:   /* indices, the last beta */
            if ((e->type != V9X_VS11_UBYTE4 &&
                 e->type != V9X_VS11_D3DCOLOR) || fvf == 0ul) {
                return 0ul;
            }
            fvf = (0x004ul + 2ul * (weights + 1ul)) | 0x1000ul;
            break;
        case 3ul:
            if (e->type != V9X_VS11_FLOAT3) {
                return 0ul;
            }
            fvf |= 0x010ul;
            break;
        case 4ul:
            if (e->type != V9X_VS11_FLOAT1) {
                return 0ul;
            }
            fvf |= 0x020ul;
            break;
        case 5ul:
        case 6ul:
            if (e->type != V9X_VS11_D3DCOLOR) {
                return 0ul;
            }
            fvf |= e->reg == 5ul ? 0x040ul : 0x080ul;
            break;
        default: {  /* set reg - 7, in order */
            DWORD set = e->reg - 7ul;
            static const DWORD size_code[4] = { 3ul, 0ul, 1ul, 2ul };

            if (set != sets || e->type > V9X_VS11_FLOAT4) {
                return 0ul;
            }
            fvf |= size_code[e->type] << (16ul + 2ul * set);
            ++sets;
            break;
        }
        }
        at += bytes;
    }
    if ((fvf & 0x00eul) == 0ul) {
        return 0ul;
    }
    return fvf | (sets << 8);
}

/*
 * A declaration alone that v9x_d3d_vs_decl_fvf does not take - over
 * several streams, or its elements out of the FVF's order - as the FVF
 * of the vertex its elements are gathered into, in register order
 * (2026-12-20): to[i] element i's offset there, *stride its size. The
 * registers' meanings and types as v9x_d3d_vs_decl_fvf's; 0 for one
 * that has no FVF.
 */
static DWORD v9x_d3d_vs_decl_repack(const V9X_VS11_PROGRAM *p, DWORD *to,
                                    DWORD *stride)
{
    DWORD fvf = 0ul;
    DWORD at = 0ul;
    DWORD weights = 0ul;
    DWORD sets = 0ul;
    DWORD reg;
    DWORD i;

    if (p->elements == 0ul || p->elements > V9X_VS11_INPUTS) {
        return 0ul;
    }
    /* v15 up are tweening's second position and normal, which no FVF
     * has. */
    for (i = 0ul; i < p->elements; ++i) {
        if (p->element[i].reg >= 15ul) {
            return 0ul;
        }
    }
    for (reg = 0ul; reg < V9X_VS11_INPUTS; ++reg) {
        const V9X_VS11_ELEMENT *e = 0;
        DWORD found = 0ul;

        for (i = 0ul; i < p->elements; ++i) {
            if (p->element[i].reg == reg) {
                e = &p->element[i];
                found = i;
            }
        }
        if (e == 0) {
            continue;
        }
        for (i = 0ul; i < p->elements; ++i) {
            if (i != found && p->element[i].reg == reg) {
                return 0ul;
            }
        }
        if (e->stream >= V9X_VS11_STREAMS) {
            return 0ul;
        }
        switch (reg) {
        case 0ul:
            if (e->type != V9X_VS11_FLOAT3) {
                return 0ul;
            }
            fvf = 0x002ul;
            break;
        case 1ul:
            if (e->type > V9X_VS11_FLOAT4 || fvf != 0x002ul) {
                return 0ul;
            }
            weights = e->type + 1ul;
            fvf = 0x004ul + 2ul * weights;
            break;
        case 2ul:
            if ((e->type != V9X_VS11_UBYTE4 &&
                 e->type != V9X_VS11_D3DCOLOR) || fvf == 0ul) {
                return 0ul;
            }
            fvf = (0x004ul + 2ul * (weights + 1ul)) | 0x1000ul;
            break;
        case 3ul:
            if (e->type != V9X_VS11_FLOAT3) {
                return 0ul;
            }
            fvf |= 0x010ul;
            break;
        case 4ul:
            if (e->type != V9X_VS11_FLOAT1) {
                return 0ul;
            }
            fvf |= 0x020ul;
            break;
        case 5ul:
        case 6ul:
            if (e->type != V9X_VS11_D3DCOLOR) {
                return 0ul;
            }
            fvf |= reg == 5ul ? 0x040ul : 0x080ul;
            break;
        default: {
            DWORD set = reg - 7ul;
            static const DWORD size_code[4] = { 3ul, 0ul, 1ul, 2ul };

            if (set != sets || e->type > V9X_VS11_FLOAT4) {
                return 0ul;
            }
            fvf |= size_code[e->type] << (16ul + 2ul * set);
            ++sets;
            break;
        }
        }
        to[found] = at;
        at += v9x_vs11_type_bytes(e->type);
    }
    if ((fvf & 0x00eul) == 0ul) {
        return 0ul;
    }
    *stride = at;
    return fvf | (sets << 8);
}

/* SETVERTEXSHADER with a shader's handle: the shader current, its
 * declaration's constants loaded; a declaration alone, its FVF. */
static void v9x_d3d_vs_set(V9X_D3D_CONTEXT *context, DWORD handle)
{
    V9X_D3D_VS_STATE *vs = v9x_d3d_vs_state(context);
    const V9X_D3D_VS_SHADER *e = v9x_d3d_vs_find(context, handle, 0ul);
    DWORD r;
    DWORD k;

    vs->handle = handle;
    vs->decl = 0ul;
    vs->repack = 0ul;
    ++vs->serial;
    if (e == 0) {
        return;
    }
    if (e->parsed == (DWORD)V9X_STATUS_OK && e->program.version == 0ul) {
        DWORD fvf = v9x_d3d_vs_decl_fvf(&e->program);

        if (fvf != 0ul) {
            context->ddi8_fvf = fvf;
            vs->handle = 0ul;
            return;
        }
        /* Over several streams: gathered into one FVF vertex at each
         * draw (v9x_d3d_vs_repack_draw). */
        fvf = v9x_d3d_vs_decl_repack(&e->program, vs->repack_to,
                                     &vs->repack_stride);
        if (fvf != 0ul) {
            context->ddi8_fvf = fvf;
            vs->handle = 0ul;
            vs->repack = handle;
            return;
        }
        v9x_d3d_ps_log("vs-decl-fvf", handle, e->program.elements,
                       e->program.streams, 0ul);
    }
    for (r = 0ul; r < V9X_VS11_CONSTANTS; ++r) {
        if ((e->program.defined[r >> 5] >> (r & 31ul)) & 1ul) {
            for (k = 0ul; k < 4ul; ++k) {
                vs->c[r][k] = e->program.value[r][k];
            }
        }
    }
}

/*
 * DirectX 9's vertex shaders (2026-12-21; r3d_vs11.h, v9x_vs11_parse9).
 * DDI 9 sends a shader in two halves, a declaration and a function, set
 * apart and paired in any way; a program needs both, so the halves are
 * kept as they came, in the creating process's memory as the T&L block is,
 * and a pair is parsed into v9x_d3d_vs_table at the first draw that uses
 * it (v9x_d3d_vs9_select). Functions are in d3d_vs9_funcs.c's blocks.
 *
 * Declarations are kept by what they say, not by handle: 3DMark03 makes one
 * a mesh, hundreds of handles over a few layouts, and paired by handle they
 * turned the table over at every draw (Game Tests 2 and 3 at 1 to 2 fps,
 * 2026-12-21). A layout's id is odd, 2 i + 1, as a declaration's handle is,
 * so it stands beside an FVF; layouts are never freed, only handles.
 */
#define V9X_D3D_VS9_LAYOUTS  128u
#define V9X_D3D_VS9_HANDLES  16384u     /* by handle / 2: the runtime counts
                                         * them up from 1 */
#define V9X_D3D_VS9_ELEMENTS 24u
/* DWORDs of one function, and instructions of one as parsed: vs_3_0's
 * 512 slots, its dcls, labels and as many defs as fit beside them. */
#define V9X_D3D_VS9_CODE_MAX V9X_VS9_FUNC_MAX
#define V9X_D3D_VS9_WORK     1024u
/* V9X_D3D_VS_SHADER.decl of a declaration alone, its layout in handle. */
#define V9X_D3D_VS9_ALONE    0xfffffffful

typedef struct v9x_d3d_vs9_decl {
    DWORD fvf;                          /* the FVF it describes, or 0 */
    DWORD count;
    v9x_u8 element[V9X_D3D_VS9_ELEMENTS * 8u];
} V9X_D3D_VS9_KEPT;

typedef struct v9x_d3d_vs9_store {
    v9x_u16 layout_of[V9X_D3D_VS9_HANDLES];     /* its layout + 1 */
    V9X_D3D_VS9_KEPT layout[V9X_D3D_VS9_LAYOUTS];
    DWORD layouts;
    V9X_VS9_FUNCS funcs;
} V9X_D3D_VS9_STORE;

static v9x_u32 v9x_d3d_vs9_scratch[V9X_D3D_VS9_CODE_MAX];

/* The context's store, made on first use with `make`; null without one,
 * and for a caller in another process than its context's. */
static V9X_D3D_VS9_STORE *v9x_d3d_vs9_store(const V9X_D3D_CONTEXT *context,
                                            int make)
{
    V9X_D3D_VS_STATE *vs = v9x_d3d_vs_state(context);

    if (context->pid != GetCurrentProcessId()) {
        return 0;
    }
    if (vs->store9 == 0 && make) {
        vs->store9 = VirtualAlloc(0, sizeof(V9X_D3D_VS9_STORE), MEM_COMMIT,
                                  PAGE_READWRITE);
    }
    return (V9X_D3D_VS9_STORE *)vs->store9;
}

/* A layout by its id (odd); null for an FVF or none. */
static const V9X_D3D_VS9_KEPT *v9x_d3d_vs9_layout(
    const V9X_D3D_CONTEXT *context, DWORD id)
{
    V9X_D3D_VS9_STORE *store = v9x_d3d_vs9_store(context, 0);

    return store != 0 && (id & 1ul) != 0ul && (id >> 1) < store->layouts
               ? &store->layout[id >> 1] : 0;
}

/* The layout id of a declaration's handle; 0 for one not kept. */
static DWORD v9x_d3d_vs9_layout_id(const V9X_D3D_CONTEXT *context,
                                   DWORD handle)
{
    V9X_D3D_VS9_STORE *store = v9x_d3d_vs9_store(context, 0);
    DWORD at = handle >> 1;

    if (store == 0 || at >= V9X_D3D_VS9_HANDLES ||
        store->layout_of[at] == 0u) {
        return 0ul;
    }
    return ((DWORD)store->layout_of[at] - 1ul) * 2ul + 1ul;
}

static void v9x_d3d_vs9_forget_decl(V9X_D3D_CONTEXT *context, DWORD handle)
{
    V9X_D3D_VS9_STORE *store = v9x_d3d_vs9_store(context, 0);

    if (store != 0 && (handle >> 1) < V9X_D3D_VS9_HANDLES) {
        store->layout_of[handle >> 1] = 0u;
    }
}

static void v9x_d3d_vs9_keep_decl(V9X_D3D_CONTEXT *context, DWORD handle,
                                  DWORD count, const v9x_u8 *elements,
                                  DWORD fvf)
{
    V9X_D3D_VS9_STORE *store = v9x_d3d_vs9_store(context, 1);
    DWORD i;
    DWORD b;

    v9x_d3d_vs9_forget_decl(context, handle);
    if (store == 0) {
        return;
    }
    for (i = 0ul; i < store->layouts; ++i) {
        if (store->layout[i].count != count) {
            continue;
        }
        for (b = 0ul; b < count * 8ul &&
                      store->layout[i].element[b] == elements[b]; ++b) {
        }
        if (b == count * 8ul) {
            break;
        }
    }
    if ((handle >> 1) >= V9X_D3D_VS9_HANDLES ||
        i == V9X_D3D_VS9_LAYOUTS || count > V9X_D3D_VS9_ELEMENTS) {
        v9x_d3d_ps_log("vs9-decl-lost", handle, count, i, 0ul);
        return;
    }
    if (i == store->layouts) {
        store->layout[i].fvf = fvf;
        store->layout[i].count = count;
        for (b = 0ul; b < count * 8ul; ++b) {
            store->layout[i].element[b] = elements[b];
        }
        ++store->layouts;
    }
    store->layout_of[handle >> 1] = (v9x_u16)(i + 1ul);
}

/* Every pair made with this function. */
static void v9x_d3d_vs9_drop_pairs(V9X_D3D_CONTEXT *context, DWORD handle)
{
    DWORD i;

    for (i = 0ul; i < V9X_D3D_VS_TABLE_SLOTS; ++i) {
        V9X_D3D_VS_SHADER *e = &v9x_d3d_vs_table[i];

        if (e->context == context && e->decl != V9X_D3D_VS9_ALONE &&
            e->handle == handle) {
            e->context = 0;
            e->handle = 0ul;
        }
    }
    v9x_d3d_vs_state(context)->dirty9 = 1ul;
}

static void v9x_d3d_vs9_forget_func(V9X_D3D_CONTEXT *context, DWORD handle)
{
    V9X_D3D_VS9_STORE *store = v9x_d3d_vs9_store(context, 0);

    if (store != 0 && v9x_vs9_funcs_forget(&store->funcs, handle)) {
        v9x_d3d_vs9_drop_pairs(context, handle);
    }
}

/* The store and its blocks, in the process that made them. */
static void v9x_d3d_vs9_free_store(void *memory)
{
    V9X_D3D_VS9_STORE *store = (V9X_D3D_VS9_STORE *)memory;
    DWORD b;

    for (b = 0ul; b < store->funcs.blocks; ++b) {
        (void)VirtualFree(store->funcs.block[b].words, 0ul, MEM_RELEASE);
    }
    (void)VirtualFree(store, 0ul, MEM_RELEASE);
}

static void v9x_d3d_vs9_keep_func(V9X_D3D_CONTEXT *context, DWORD handle,
                                  const DWORD *code, DWORD dwords)
{
    V9X_D3D_VS9_STORE *store = v9x_d3d_vs9_store(context, 1);
    DWORD status;

    v9x_d3d_vs9_forget_func(context, handle);
    if (store == 0 || handle == 0ul) {
        return;
    }
    status = v9x_vs9_funcs_keep(&store->funcs, handle, code, dwords);
    if (status == V9X_VS9_WANT_BLOCK &&
        v9x_vs9_funcs_give(&store->funcs,
                           (v9x_u32 *)VirtualAlloc(
                               0, V9X_VS9_BLOCK_DWORDS * 4ul, MEM_COMMIT,
                               PAGE_READWRITE))) {
        status = v9x_vs9_funcs_keep(&store->funcs, handle, code, dwords);
    }
    if (status != V9X_VS9_KEPT) {
        v9x_d3d_ps_log("vs9-func-lost", handle, dwords, store->funcs.count,
                       store->funcs.blocks);
    }
}

/* One D3DVERTEXELEMENT9 of stream 0 after those before it. */
static void v9x_d3d_vs9_element(v9x_u8 *element, DWORD *count, DWORD *offset,
                                DWORD type, DWORD usage, DWORD index)
{
    v9x_u8 *e = element + *count * 8ul;

    e[0] = 0u;
    e[1] = 0u;
    e[2] = (v9x_u8)*offset;
    e[3] = (v9x_u8)(*offset >> 8);
    e[4] = (v9x_u8)type;
    e[5] = 0u;
    e[6] = (v9x_u8)usage;
    e[7] = (v9x_u8)index;
    ++*count;
    *offset += v9x_vs11_type_bytes(type);
}

/* SetFVF under a vertex shader: the declaration the FVF stands for, for
 * object-space positions without weights. Its elements; 0 for another. */
static DWORD v9x_d3d_vs9_fvf_elements(DWORD fvf, v9x_u8 *element)
{
    static const v9x_u8 floats[4] = {
        V9X_VS11_FLOAT2, V9X_VS11_FLOAT3, V9X_VS11_FLOAT4, V9X_VS11_FLOAT1
    };
    DWORD count = 0ul;
    DWORD offset = 0ul;
    DWORD sets = (fvf >> 8) & 0xful;
    DWORD s;

    if ((fvf & 0x400eul) != 0x002ul || sets > 8ul) {
        return 0ul;
    }
    v9x_d3d_vs9_element(element, &count, &offset, V9X_VS11_FLOAT3, 0ul, 0ul);
    if ((fvf & 0x010ul) != 0ul) {
        v9x_d3d_vs9_element(element, &count, &offset, V9X_VS11_FLOAT3, 3ul,
                            0ul);
    }
    if ((fvf & 0x020ul) != 0ul) {
        v9x_d3d_vs9_element(element, &count, &offset, V9X_VS11_FLOAT1, 4ul,
                            0ul);
    }
    if ((fvf & 0x040ul) != 0ul) {
        v9x_d3d_vs9_element(element, &count, &offset, V9X_VS11_D3DCOLOR,
                            10ul, 0ul);
    }
    if ((fvf & 0x080ul) != 0ul) {
        v9x_d3d_vs9_element(element, &count, &offset, V9X_VS11_D3DCOLOR,
                            10ul, 1ul);
    }
    for (s = 0ul; s < sets; ++s) {
        v9x_d3d_vs9_element(element, &count, &offset,
                            floats[(fvf >> (16ul + 2ul * s)) & 3ul], 5ul, s);
    }
    return count;
}

/* The pair (function, layout or FVF), parsed into the table. */
static void v9x_d3d_vs9_pair(V9X_D3D_CONTEXT *context, DWORD func,
                             DWORD decl)
{
    static v9x_u8 made[V9X_D3D_VS9_ELEMENTS * 8u];
    V9X_D3D_VS9_STORE *store = v9x_d3d_vs9_store(context, 0);
    V9X_D3D_VS_SHADER *e = v9x_d3d_vs_slot(context, func, decl);
    const v9x_u8 *element = made;
    const v9x_u32 *code = 0;
    DWORD count = 0ul;
    DWORD dwords = 0ul;

    if ((decl & 1ul) == 0ul) {
        count = v9x_d3d_vs9_fvf_elements(decl, made);
    } else {
        const V9X_D3D_VS9_KEPT *kept = v9x_d3d_vs9_layout(context, decl);

        if (kept != 0) {
            element = kept->element;
            count = kept->count;
        }
    }
    if (store != 0) {
        code = v9x_vs9_funcs_find(&store->funcs, func, &dwords);
    }
    ++v9x_d3d_vs_pairs;
    e->context = context;
    e->handle = func;
    e->decl = decl;
    e->age = ++v9x_d3d_vs_age;
    e->program.version = 0ul;
    e->program.bools_used = 0ul;
    e->program.ints_used = 0ul;
    e->flow = v9x_d3d_vs_state(context)->flow;
    e->parsed = (DWORD)V9X_STATUS_INVALID_ARGUMENT;
    if (count != 0ul && code != 0 && dwords != 0ul &&
        code[0] >= 0xfffe0200ul) {
        static V9X_SM_INST work[V9X_D3D_VS9_WORK];

        e->parsed = (DWORD)v9x_vs20_parse9(
            element, count, code, dwords, &e->flow, work, V9X_D3D_VS9_WORK,
            &e->program);
    } else if (count != 0ul && code != 0) {
        e->parsed = (DWORD)v9x_vs11_parse9(
            element, count, code, dwords, v9x_d3d_vs9_scratch,
            V9X_D3D_VS9_CODE_MAX, &e->program);
    }
    if (e->parsed != (DWORD)V9X_STATUS_OK) {
        v9x_d3d_ps_log("vs9-refused", func, decl, e->parsed,
                       code != 0 ? code[0] : 0ul);
    }
}

/*
 * A declaration alone as the program a DirectX 8 one parses to: each
 * usage the register D3DVSDE gives it (position 0, weights 1, indices 2,
 * normal 3, point size 4, colours 5 and 6, coordinate sets 7 up). Its
 * entry, or null for a usage, method or type fixed function does not have.
 */
static V9X_D3D_VS_SHADER *v9x_d3d_vs9_alone(V9X_D3D_CONTEXT *context,
                                            DWORD handle)
{
    const V9X_D3D_VS9_KEPT *decl = v9x_d3d_vs9_layout(context, handle);
    V9X_D3D_VS_SHADER *e = v9x_d3d_vs_find(context, handle,
                                           V9X_D3D_VS9_ALONE);
    V9X_VS11_PROGRAM *p;
    DWORD k;

    if (e != 0) {
        return e->parsed == (DWORD)V9X_STATUS_OK ? e : 0;
    }
    if (decl == 0) {
        return 0;
    }
    e = v9x_d3d_vs_slot(context, handle, V9X_D3D_VS9_ALONE);
    p = &e->program;
    e->context = context;
    e->handle = handle;
    e->decl = V9X_D3D_VS9_ALONE;
    e->age = ++v9x_d3d_vs_age;
    e->parsed = (DWORD)V9X_STATUS_UNSUPPORTED;
    p->version = 0ul;
    p->bools_used = 0ul;
    p->ints_used = 0ul;
    p->elements = 0ul;
    p->streams = 0ul;
    for (k = 0ul; k < V9X_VS11_STREAMS; ++k) {
        p->stream_bytes[k] = 0ul;
    }
    for (k = 0ul; k < decl->count; ++k) {
        const v9x_u8 *from = decl->element + k * 8ul;
        DWORD stream = (DWORD)from[0] | ((DWORD)from[1] << 8);
        DWORD offset = (DWORD)from[2] | ((DWORD)from[3] << 8);
        DWORD bytes = v9x_vs11_type_bytes(from[4]);
        DWORD usage = from[6];
        DWORD index = from[7];
        DWORD reg;

        if (stream == 0xfful) {
            break;
        }
        if (usage <= 4ul && index == 0ul) {
            reg = usage;                /* POSITION to PSIZE, in order */
        } else if (usage == 5ul && index < 8ul) {
            reg = 7ul + index;
        } else if (usage == 10ul && index < 2ul) {
            reg = 5ul + index;
        } else {
            return 0;
        }
        if (stream >= V9X_VS11_STREAMS || bytes == 0ul || from[5] != 0u ||
            p->elements >= V9X_VS11_INPUTS) {
            return 0;
        }
        p->element[p->elements].stream = stream;
        p->element[p->elements].offset = offset;
        p->element[p->elements].type = from[4];
        p->element[p->elements].reg = reg;
        ++p->elements;
        p->streams |= 1ul << stream;
        if (offset + bytes > p->stream_bytes[stream]) {
            p->stream_bytes[stream] = offset + bytes;
        }
    }
    e->parsed = (DWORD)V9X_STATUS_OK;
    return e;
}

/*
 * What the next draw runs, after SETVERTEXSHADERFUNC or ...DECL: the pair's
 * program, or with no function a declaration no FVF describes gathered
 * into one that does (v9x_d3d_vs_repack_draw).
 */
static void v9x_d3d_vs9_select(V9X_D3D_CONTEXT *context)
{
    V9X_D3D_VS_STATE *vs = v9x_d3d_vs_state(context);
    V9X_D3D_VS_SHADER *e;
    DWORD fvf;

    ++v9x_d3d_vs_selects;
    vs->dirty9 = 0ul;
    vs->handle = 0ul;
    vs->decl = 0ul;
    vs->repack = 0ul;
    ++vs->serial;
    /* What SETVERTEXSHADERDECL found, which a gathered declaration below
     * replaced. */
    context->ddi8_fvf = vs->fvf9;
    if (vs->func9 != 0ul) {
        if (v9x_d3d_vs_find(context, vs->func9, vs->decl9) == 0) {
            v9x_d3d_vs9_pair(context, vs->func9, vs->decl9);
        }
        vs->handle = vs->func9;
        vs->decl = vs->decl9;
        return;
    }
    if ((vs->decl9 & 1ul) == 0ul || vs->fvf9 != 0ul ||
        v9x_d3d_ddi9_layouts_of(context)->current !=
            V9X_D3D_DDI9_LAYOUT_NONE) {
        return;
    }
    e = v9x_d3d_vs9_alone(context, vs->decl9);
    if (e == 0) {
        return;
    }
    fvf = v9x_d3d_vs_decl_fvf(&e->program);
    if (fvf == 0ul) {
        fvf = v9x_d3d_vs_decl_repack(&e->program, vs->repack_to,
                                     &vs->repack_stride);
        if (fvf != 0ul) {
            vs->repack = vs->decl9;
            vs->decl = V9X_D3D_VS9_ALONE;
        }
    }
    context->ddi8_fvf = fvf;
}

/*
 * The constants a program reads: the context's, or under a DirectX 9
 * function with defs a copy with them in place - DirectX 9's def holds
 * while its shader is set and leaves the application's registers alone,
 * where DirectX 8's declaration loads them (v9x_d3d_vs_set).
 */
static V9X_D3D_VS_CONSTANTS v9x_d3d_vs_constants(
    const V9X_D3D_CONTEXT *context, const V9X_D3D_VS_SHADER *e)
{
    static float with[V9X_VS_CONSTANTS_MAX][4];
    const V9X_D3D_VS_STATE *vs = v9x_d3d_vs_state(context);
    DWORD any = 0ul;
    DWORD r;
    DWORD k;

    for (r = 0ul; r < V9X_VS_CONSTANTS_MAX / 32ul; ++r) {
        any |= e->program.defined[r];
    }
    if (context->ddi9 == 0ul || any == 0ul) {
        return (V9X_D3D_VS_CONSTANTS)vs->c;
    }
    for (r = 0ul; r < e->program.constants; ++r) {
        const float *from =
            ((e->program.defined[r >> 5] >> (r & 31ul)) & 1ul) != 0ul
                ? e->program.value[r] : vs->c[r];

        for (k = 0ul; k < 4ul; ++k) {
            with[r][k] = from[k];
        }
    }
    return (V9X_D3D_VS_CONSTANTS)with;
}

static void v9x_d3d_ddi8_log_shaders(v9x_u32 op, v9x_u32 count,
                                     const v9x_u8 *payload)
{
    DWORD at = 0ul;
    v9x_u32 i;

    for (i = 0ul; i < count; ++i) {
        const DWORD *entry = (const DWORD *)(payload + at);

#if V9X_D3D_VS_CENSUS
        if (op != V9X_DP2OP_CREATEPIXELSHADER) {
            v9x_d3d_vs_log("vs-create", entry[0], entry[1], entry[2], 0ul);
            v9x_d3d_vs_log_words("vs-decl", entry + 3, entry[1] / 4ul);
            v9x_d3d_vs_log_words("vs-code", entry + 3 + entry[1] / 4ul,
                                 entry[2] / 4ul);
        }
#endif

        if (op == V9X_DP2OP_CREATEPIXELSHADER) {
            v9x_d3d_ps_log("ps-create", entry[0], entry[1], 0ul, 0ul);
            v9x_d3d_ps_log_words("ps-code", entry + 2, entry[1] / 4ul);
            at += 8ul + entry[1];
        } else {
            v9x_d3d_ps_log("vs-create", entry[0], entry[1], entry[2], 0ul);
            v9x_d3d_ps_log_words("vs-decl", entry + 3, entry[1] / 4ul);
            v9x_d3d_ps_log_words("vs-code", entry + 3 + entry[1] / 4ul,
                                 entry[2] / 4ul);
            at += 12ul + entry[1] + entry[2];
        }
    }
}

/* SETPIXELSHADERCONST (register, count, count four-float registers). */
static void v9x_d3d_ddi8_log_constants(v9x_u32 count, const v9x_u8 *payload)
{
    DWORD at = 0ul;
    v9x_u32 i;

    for (i = 0ul; i < count; ++i) {
        const DWORD *entry = (const DWORD *)(payload + at);

        if (v9x_d3d_ps_const_logged < V9X_D3D_PS_CONST_LOGS) {
            ++v9x_d3d_ps_const_logged;
            v9x_d3d_ps_log("ps-const", entry[0], entry[1], 0ul, 0ul);
            v9x_d3d_ps_log_words("ps-const-v", entry + 2, entry[1] * 4ul);
        }
        at += 8ul + entry[1] * 16ul;
    }
}

/*
 * A draw under a pixel shader, which no engine here runs: counted and
 * not drawn. The first under each shader is described: the shader, the
 * vertex format, stride and primitive; the fog, blend and specular states
 * it was drawn under; and each stage's texture handle with its surface's
 * caps, pixel format flags, bit count or FourCC, and size.
 */
static void v9x_d3d_ddi8_shader_draw(V9X_D3D_CONTEXT *context, v9x_u32 op,
                                     const DWORD *words)
{
    DWORD seen;
    DWORD stage;

    ++context->ddi8_ps_dropped;
    for (seen = 0ul; seen < v9x_d3d_ps_seen_count; ++seen) {
        if (v9x_d3d_ps_seen[seen] == context->ddi8_ps) {
            return;
        }
    }
    if (v9x_d3d_ps_seen_count >= V9X_D3D_PS_SEEN) {
        return;
    }
    v9x_d3d_ps_seen[v9x_d3d_ps_seen_count++] = context->ddi8_ps;
    v9x_d3d_ps_log("ps-draw", context->ddi8_ps, op, words[0],
                   context->ddi8_fvf);
    v9x_d3d_ps_log("ps-draw-stream", context->ddi8_stream,
                   context->ddi8_stream_stride, context->ddi8_stream_user,
                   context->ddi8_index_stride);
    v9x_d3d_ps_log("ps-draw-state", context->fog_enable,
                   context->alpha_blend_enable,
                   (context->src_blend << 16) | context->dest_blend,
                   context->specular_enable);
    for (stage = 0ul; stage < 4ul; ++stage) {
        DWORD handle = context->ddi8_stage_texture[stage];
        V9X_D3D_SURFACE_HANDLE *entry =
            handle != 0ul ? v9x_d3d_ddi7_surface(context, handle) : 0;
        const V9X_DD_SURFACE_LCL *lcl =
            entry != 0 ? (const V9X_DD_SURFACE_LCL *)entry->surface : 0;
        const V9X_DD_SURFACE_GBL *gbl =
            lcl != 0 && !IsBadReadPtr(lcl, sizeof(*lcl)) ? lcl->lpGbl : 0;

        if (gbl == 0 || IsBadReadPtr(gbl, sizeof(*gbl))) {
            v9x_d3d_ps_log("ps-draw-tex", (stage << 24) | handle, 0ul, 0ul,
                           0ul);
            continue;
        }
        v9x_d3d_ps_log("ps-draw-tex", (stage << 24) | handle, lcl->ddsCaps,
                       gbl->ddpfSurface.dwFlags,
                       (gbl->ddpfSurface.dwFourCC != 0ul
                            ? gbl->ddpfSurface.dwFourCC
                            : gbl->ddpfSurface.dwRGBBitCount));
        v9x_d3d_ps_log("ps-draw-size", (stage << 24) | handle,
                       ((DWORD)gbl->wWidth << 16) | gbl->wHeight,
                       lcl->dwFlags, entry->held);
    }
}

/*
 * Step 5b: draws under a pixel shader, on an engine with draw_shader.
 *
 * CREATEPIXELSHADER's programs live in one table for the HAL, keyed by
 * context and handle (d3d_ps.h); HAL statics are shared by every process,
 * so the context's address is what keeps two applications' handles apart.
 * 32 programs: 3DMark 2001 SE makes nine.
 *
 * A draw's triangles are gathered as wide vertices, V9X_D3D_PS_TRIANGLES
 * at a time, and handed to the engine with the shader record. The Win16 lock
 * serialises every DrawPrimitives2 call, as it does for the gather and the
 * fog scratch, so one batch is enough. (The table itself is declared with
 * the context teardown that empties it.)
 *
 * Fog after the shader is the engine's, from the specular alpha. Table fog
 * puts its factor there per vertex, as v9x_d3d_dispatch_draw does for a
 * fixed-function draw (d3d_fog.h).
 */
#define V9X_D3D_PS_TRIANGLES   96u

/* The wide vertex's depth, rhw and specular alpha (d3d_ps.h). */
#define V9X_D3D_PS_WIDE_SZ     2u
#define V9X_D3D_PS_WIDE_RHW    3u
#define V9X_D3D_PS_WIDE_FOG    11u

typedef struct v9x_d3d_ps_batch {
    const V9X_D3D_ENGINE_OPS *ops;
    V9X_D3D_CONTEXT *context;
    const V9X_DP2_FVF *layout;
    V9X_R3D_DRAW draw;
    V9X_R3D_SHADER shader;
    DWORD triangles;
    int table_fog;
    unsigned long cull;     /* V9X_R3D_CULL_*, for the draw's triangles */
} V9X_D3D_PS_BATCH;

static V9X_D3D_PS_BATCH v9x_d3d_ps_batch;
static float v9x_d3d_ps_vertices[V9X_D3D_PS_TRIANGLES * 3u *
                                 V9X_R3D_SHADER_FLOATS];

/* How many 2.0-table programs have their tokens logged, and how many of
 * each: the version, then a ps_3_0's defs, which come before its dcls
 * (40 words missed sm3_vs_outputs' dcls, 2026-12-06). */
#define V9X_D3D_PS9_CODE_LOGS  12ul
#define V9X_D3D_PS9_CODE_WORDS 96ul

static DWORD v9x_d3d_ps9_code_logged = 0ul;

/* CREATEPIXELSHADER entries (handle, code bytes, code): each parsed into
 * the table. A program this cannot run is logged and left out, and draws
 * under it are counted as dropped. */
static void v9x_d3d_ddi8_create_shaders(V9X_D3D_CONTEXT *context,
                                        v9x_u32 count,
                                        const v9x_u8 *payload)
{
    DWORD at = 0ul;
    v9x_u32 i;
    v9x_u32 status;

    for (i = 0ul; i < count; ++i) {
        const DWORD *entry = (const DWORD *)(payload + at);

        /* DDI 9, version 2.0 or later, or 1.2-1.4: the 2.0 table (steps
         * 4b and 4e). The version token is ps 0xFFFF0000 | major << 8 |
         * minor. 1.1 stays on the 1.1 table, which the engines' 1.1
         * kernels (and 3DMark 2001 SE) were measured on, except at DDI 9
         * on an engine that draws the 2.0 table's draws from the runtime's
         * vertices in place (GCN, step 3 of docs\plans\ati-gcn-hardware-
         * vertex-processing.md; the HD 4600, docs\plans\haswell-dx9-
         * vertices-in-place.md; Gen3, step 6 of docs\plans\gen3-vertex-
         * buffers.md): there the 1.1 path would rebuild every vertex on
         * the CPU, the bulk of 3DMark03's game tests on the t630
         * (2026-12-21 profile). vi_ps20.c, hsw_ps20.c and i9xx_ps20.c run
         * 1.1 (tests\host\test_vi_ps20.c's, test_intel_hsw_ps20.c's and
         * test_i9xx_ps11.c's cases); all refuse 1.0, which stays. And on
         * one that runs vertex shaders (ts_ps20.c's Evergreen), whose
         * draws under one look in the 2.0 table alone. */
        if (context->ddi9 != 0ul && entry[1] >= 4ul &&
            (entry[2] >= V9X_D3D_PS9_VERSION_MIN ||
             (entry[2] >= V9X_D3D_PS9_VERSION_12 &&
              entry[2] <= V9X_D3D_PS9_VERSION_14) ||
             (entry[2] == V9X_D3D_PS9_VERSION_11 &&
              v9x_d3d_engine() != 0 &&
              (v9x_d3d_engine()->draw_shader9_fetch != 0 ||
               v9x_d3d_engine()->draw_shader9_vs != 0)))) {
            status = v9x_d3d_ps9_create(v9x_d3d_ps9_table,
                                        V9X_D3D_PS9_TABLE_SLOTS,
                                        v9x_d3d_ps9_pool, V9X_D3D_PS9_POOL,
                                        &v9x_d3d_ps_serial, context,
                                        entry[0],
                                        (const v9x_u32 *)(entry + 2),
                                        entry[1] / 4ul);
            /* The first few programs' opening tokens (version, defs, dcls),
             * for the PS 3.0 measurement: which input semantics a ps_3_0
             * declares against what the vertex declarations carry. */
            if (v9x_d3d_ps9_code_logged < V9X_D3D_PS9_CODE_LOGS) {
                ++v9x_d3d_ps9_code_logged;
                v9x_d3d_ps_log("ps9-create", entry[0], status, entry[1],
                               entry[2]);
                v9x_d3d_ps_log_words("ps9-code", entry + 2,
                                     entry[1] / 4ul < V9X_D3D_PS9_CODE_WORDS
                                         ? entry[1] / 4ul
                                         : V9X_D3D_PS9_CODE_WORDS);
            }
            if (status != V9X_SM_OK) {
                v9x_d3d_ps_log("ps9-refused", entry[0], status, entry[1],
                               entry[2]);
            }
            /* A 1.1 program on the 1.1 table as well, where the engine's
             * vertex stage draws untransformed vertices under the 1.1
             * kernels (Haswell's draw_vs11): those draws take it from
             * there (v9x_d3d_ddi8_draw), and the runtime's
             * transformed vertices keep the 2.0 table's in-place path.
             * 3DMark03's vertex shader test fell from 20.0 to 15.8 fps
             * with every 1.1 draw on the 2.0 builder (2026-12-27). And
             * where the engine runs vertex shaders but draws nothing in
             * place, for the runtime's transformed vertices, whose wide
             * vertex is twice the 1.1 path's: 3DMark03's second processor
             * test ran at 1.5 fps on the HD 5450 with those on the 2.0
             * table and 1.9 here (2026-12-29). */
            if (entry[2] != V9X_D3D_PS9_VERSION_11 ||
                v9x_d3d_engine() == 0 ||
                (v9x_d3d_engine()->draw_vs11 == 0 &&
                 (v9x_d3d_engine()->draw_shader9_vs == 0 ||
                  v9x_d3d_engine()->draw_shader9_fetch != 0))) {
                at += 8ul + entry[1];
                continue;
            }
        }
        status = v9x_d3d_ps_create(v9x_d3d_ps_table, V9X_D3D_PS_TABLE_SLOTS,
                                   &v9x_d3d_ps_serial, context, entry[0],
                                   (const v9x_u32 *)(entry + 2),
                                   entry[1] / 4ul);
        /* 1.2's and 1.3's instructions, and the texreg2 and texm3x2 ones
         * of 1.1, only on an engine whose kernels run them
         * (ps11_extended); elsewhere the program is dropped, as one that
         * did not parse. */
        if (status == V9X_PS11_OK) {
            const V9X_D3D_ENGINE_OPS *engine = v9x_d3d_engine();
            const V9X_D3D_PS_SHADER *made = v9x_d3d_ps_find(
                v9x_d3d_ps_table, V9X_D3D_PS_TABLE_SLOTS, context, entry[0]);

            if (made != 0 && made->program.extended != 0ul &&
                (engine == 0 || engine->ps11_extended == 0ul)) {
                v9x_d3d_ps_delete(v9x_d3d_ps_table, V9X_D3D_PS_TABLE_SLOTS,
                                  context, entry[0]);
                status = V9X_PS11_UNSUPPORTED;
            }
        }
        if (status != V9X_PS11_OK) {
            v9x_d3d_ps_log("ps-refused", entry[0], status, entry[1], 0ul);
        }
        at += 8ul + entry[1];
    }
}

/* One stage's texture for the shader record, as describe_unit1 describes
 * stage 1's; object null when the handle names no texture. */
static void v9x_d3d_ps_texture(V9X_D3D_CONTEXT *context,
                               const V9X_D3D_PS_STAGE *stage,
                               V9X_R3D_TEXTURE *out)
{
    V9X_D3D_TEXTURE *texture = 0;
    DWORD address = stage->address_u;

    if (stage->texture != 0ul) {
        texture = v9x_d3d_texture_from_handle(
            v9x_d3d_ddi7_texture(context, stage->texture), (DWORD)context);
    }
    out->object = texture != 0 ? texture->lcl : 0;
    /* The shader stage keeps DirectX 8's mip filter as written. */
    out->min_filter = v9x_d3d_min_filter_fold(
        stage->min_filter, v9x_d3d_ps_mip_filter_dx7(stage->mip_filter));
    out->mag_filter = v9x_d3d_ps_mag_filter(stage->mag_filter);
    out->op = 0ul;
    out->alpha_diffuse = 0ul;
    out->address = address >= V9X_R3D_ADDRESS_WRAP &&
                   address <= V9X_R3D_ADDRESS_BORDER
                       ? address : V9X_R3D_ADDRESS_CLAMP;
    /* The stage's own border colour (slice 5f3; it was the context's
     * shared one before), each axis's address, and the anisotropy when
     * the minification filter asks for it. */
    out->border = stage->border;
    out->wrap_u = 0ul;
    out->wrap_v = 0ul;
    out->wrap_either = 0ul;
    out->levels = 0;
    out->level_count = 0ul;
    out->format = 0ul;
    out->mip = 0ul;
    out->color_op = 0ul;
    out->alpha_op = 0ul;
    out->env_color = 0ul;
    out->lod_bias = stage->lod_bias;
    out->srgb = stage->srgb;
    out->address_u = v9x_d3d_axis_address(stage->address_u);
    out->address_v = v9x_d3d_axis_address(stage->address_v);
    out->anisotropy = stage->min_filter == V9X_D3DTFN_ANISOTROPIC
                          ? stage->max_aniso : 0ul;
}

/* The first refused shader batches (V9XPS.LOG): the shader, the stages it
 * samples, its triangles and the engine's reason; then each sampled stage's
 * texture as the engine was handed it - handle, object, caps and pixel
 * format flags, then size, pitch, FourCC or bit count, and address. This is
 * what showed Nature's water sampling an empty stage 3 (boot 136). */
#define V9X_D3D_PS_REFUSED_LOGS 24ul

static DWORD v9x_d3d_ps_refused_logged;

static void v9x_d3d_ps_log_refused(const V9X_D3D_PS_BATCH *batch)
{
    DWORD s;

    if (v9x_d3d_ps_refused_logged >= V9X_D3D_PS_REFUSED_LOGS) {
        return;
    }
    ++v9x_d3d_ps_refused_logged;
    v9x_d3d_ps_log("ps-refused-draw", batch->shader.serial,
                   batch->shader.program->samples, batch->triangles,
                   v9x_hal->d3d_diagnostics.m64_policy_last);
    for (s = 0ul; s < V9X_R3D_SHADER_STAGES; ++s) {
        const V9X_DD_SURFACE_LCL *lcl =
            (const V9X_DD_SURFACE_LCL *)batch->shader.texture[s].object;
        const V9X_DD_SURFACE_GBL *gbl;
        DWORD stage = (s << 24) | batch->context->ddi8_ps_stage[s].texture;

        if ((batch->shader.program->samples & (1ul << s)) == 0ul) {
            continue;
        }
        if (lcl == 0 || IsBadReadPtr(lcl, sizeof(*lcl)) || lcl->lpGbl == 0 ||
            IsBadReadPtr(lcl->lpGbl, sizeof(*lcl->lpGbl))) {
            v9x_d3d_ps_log("ps-refused-tex", stage, (DWORD)lcl, 0ul, 0ul);
            continue;
        }
        gbl = lcl->lpGbl;
        v9x_d3d_ps_log("ps-refused-tex", stage, (DWORD)lcl, lcl->ddsCaps,
                       gbl->ddpfSurface.dwFlags);
        v9x_d3d_ps_log("ps-refused-tex2",
                       ((DWORD)gbl->wWidth << 16) | gbl->wHeight,
                       (DWORD)gbl->lPitch,
                       gbl->ddpfSurface.dwFourCC != 0ul
                           ? gbl->ddpfSurface.dwFourCC
                           : gbl->ddpfSurface.dwRGBBitCount,
                       gbl->fpVidMem);
    }
}

static void v9x_d3d_ps_flush(void)
{
    V9X_D3D_PS_BATCH *batch = &v9x_d3d_ps_batch;

    if (batch->triangles == 0ul) {
        return;
    }
    v9x_d3d_flip_guard(batch->ops, batch->draw.target.offset);
    if (batch->ops->draw_shader(&batch->draw, &batch->shader,
                                v9x_d3d_ps_vertices, batch->triangles)) {
        batch->context->ddi8_ps_triangles += batch->triangles;
    } else {
        ++batch->context->ddi8_ps_dropped;
        v9x_d3d_ps_log_refused(batch);
    }
    batch->triangles = 0ul;
}

/* Table fog into a wide vertex, where the context's fog is the table's. */
static void v9x_d3d_ps_fog(const V9X_D3D_PS_BATCH *batch, float *vertex)
{
    const V9X_D3D_FOG_TABLE *table = &batch->context->fog_table;

    if (batch->table_fog) {
        vertex[V9X_D3D_PS_WIDE_FOG] =
            (float)v9x_d3d_fog_table_factor(
                table, v9x_d3d_fog_table_depth(
                           table, vertex[V9X_D3D_PS_WIDE_SZ],
                           vertex[V9X_D3D_PS_WIDE_RHW])) / 255.0f;
    }
    /* The W-buffer's depth (v9x_d3d_w_depth), after fog read sz. */
    if (batch->context->w_buffer != 0ul && !v9x_d3d_cpu_emitting) {
        vertex[V9X_D3D_PS_WIDE_SZ] =
            v9x_d3d_w_depth(batch->context, vertex[V9X_D3D_PS_WIDE_RHW]);
    }
}

/*
 * The triangle at out, the batch's next place, taken into the batch: cut
 * to a viewport smaller than the target first, as the list builder cuts a
 * fixed-function draw (v9x_d3d_viewport_rect), the fan's triangles taking
 * the batch's next places.
 */
static void v9x_d3d_ps_take(V9X_D3D_PS_BATCH *batch, float *out)
{
    static float tri[3u * V9X_R3D_SHADER_FLOATS];
    static float cut[V9X_R3D_CLIP_MAX_VERTICES * V9X_R3D_SHADER_FLOATS];
    static float scratch[2u * V9X_R3D_CLIP_MAX_VERTICES *
                         V9X_R3D_SHADER_FLOATS];
    V9X_R3D_RECT viewport;
    const V9X_R3D_RECT *rect =
        v9x_d3d_viewport_rect(batch->context, &viewport);
    float *vertex;
    DWORD index;
    int inside = 1;
    int count;
    int fan;

    if (rect != 0) {
        for (index = 0ul; index < 3ul && inside; ++index) {
            vertex = out + index * V9X_R3D_SHADER_FLOATS;
            inside = vertex[0] >= rect->left && vertex[0] <= rect->right &&
                     vertex[1] >= rect->top && vertex[1] <= rect->bottom;
        }
    }
    if (!inside) {
        for (index = 0ul; index < 3ul * V9X_R3D_SHADER_FLOATS; ++index) {
            tri[index] = out[index];
        }
        count = v9x_r3d_clip_wide_rect(tri, rect, scratch, cut);
        if (count < 0) {
            ++batch->context->ddi8_ps_dropped;
            return;
        }
        for (fan = 1; fan + 1 < count; ++fan) {
            out = v9x_d3d_ps_vertices +
                  batch->triangles * 3ul * V9X_R3D_SHADER_FLOATS;
            for (index = 0ul; index < V9X_R3D_SHADER_FLOATS; ++index) {
                out[index] = cut[index];
                out[V9X_R3D_SHADER_FLOATS + index] =
                    cut[(DWORD)fan * V9X_R3D_SHADER_FLOATS + index];
                out[2ul * V9X_R3D_SHADER_FLOATS + index] =
                    cut[(DWORD)(fan + 1) * V9X_R3D_SHADER_FLOATS + index];
            }
            if (++batch->triangles == V9X_D3D_PS_TRIANGLES) {
                v9x_d3d_ps_flush();
            }
        }
        return;
    }
    if (++batch->triangles == V9X_D3D_PS_TRIANGLES) {
        v9x_d3d_ps_flush();
    }
}

/* The same, flat shaded first, then cut to 0 <= z <= 1 under the depth
 * cut (slice 5f6), each of the cut's triangles then taken at the batch's
 * next place. */
static void v9x_d3d_ps_add(V9X_D3D_PS_BATCH *batch, float *out)
{
    static float tri[3u * V9X_R3D_SHADER_FLOATS];
    static float cut[V9X_R3D_CLIP_MAX_VERTICES * V9X_R3D_SHADER_FLOATS];
    static float scratch[2u * V9X_R3D_CLIP_MAX_VERTICES *
                         V9X_R3D_SHADER_FLOATS];
    DWORD index;
    int count;
    int fan;

    if (batch->context->shade_mode == V9X_D3DSHADE_FLAT) {
        v9x_r3d_flat_wide(out, V9X_R3D_SHADER_FLOATS);
    }
    if (!v9x_d3d_depth_clipped(batch->context) ||
        v9x_r3d_depth_inside_wide(out, 3ul, V9X_R3D_SHADER_FLOATS)) {
        v9x_d3d_ps_take(batch, out);
        return;
    }
    for (index = 0ul; index < 3ul * V9X_R3D_SHADER_FLOATS; ++index) {
        tri[index] = out[index];
    }
    count = v9x_r3d_clip_depth_wide(tri, V9X_R3D_SHADER_FLOATS, scratch,
                                    cut);
    if (count < 0) {
        ++batch->context->ddi8_ps_dropped;
        return;
    }
    for (fan = 1; fan + 1 < count; ++fan) {
        out = v9x_d3d_ps_vertices +
              batch->triangles * 3ul * V9X_R3D_SHADER_FLOATS;
        for (index = 0ul; index < V9X_R3D_SHADER_FLOATS; ++index) {
            out[index] = cut[index];
            out[V9X_R3D_SHADER_FLOATS + index] =
                cut[(DWORD)fan * V9X_R3D_SHADER_FLOATS + index];
            out[2ul * V9X_R3D_SHADER_FLOATS + index] =
                cut[(DWORD)(fan + 1) * V9X_R3D_SHADER_FLOATS + index];
        }
        v9x_d3d_ps_take(batch, out);
    }
}

/*
 * Whether the draw's cull mode removes the triangle at three corners as the
 * runtime left them: XYZRHW leads every layout v9x_dp2_fvf_layout accepts,
 * so the screen position is each corner's first two floats. The walker
 * hands every strip's triangles over with one winding. Asked before the
 * wide vertices are built, which a back face then does not cost.
 */
static int v9x_d3d_corners_culled(unsigned long mode, const v9x_u8 *a,
                                  const v9x_u8 *b, const v9x_u8 *c)
{
    const float *p = (const float *)a;
    const float *q = (const float *)b;
    const float *r = (const float *)c;

    return mode != V9X_R3D_CULL_NONE &&
           v9x_r3d_cull_triangle(mode, p[0], p[1], q[0], q[1], r[0], r[1]);
}

static void v9x_d3d_ps_triangle(void *opaque, const v9x_u8 *a,
                                const v9x_u8 *b, const v9x_u8 *c)
{
    V9X_D3D_PS_BATCH *batch = (V9X_D3D_PS_BATCH *)opaque;
    float *out = v9x_d3d_ps_vertices +
                 batch->triangles * 3ul * V9X_R3D_SHADER_FLOATS;
    DWORD index;

    if (v9x_d3d_corners_culled(batch->cull, a, b, c)) {
        return;
    }
    v9x_d3d_ps_wide_vertex(batch->layout, batch->context->ddi8_ps_stage, a,
                           out);
    v9x_d3d_ps_wide_vertex(batch->layout, batch->context->ddi8_ps_stage, b,
                           out + V9X_R3D_SHADER_FLOATS);
    v9x_d3d_ps_wide_vertex(batch->layout, batch->context->ddi8_ps_stage, c,
                           out + 2ul * V9X_R3D_SHADER_FLOATS);
    for (index = 0ul; index < 3ul; ++index) {
        v9x_d3d_ps_fog(batch, out + index * V9X_R3D_SHADER_FLOATS);
    }
    v9x_d3d_ps_add(batch, out);
}

/*
 * Points and lines under a pixel shader, as the fixed-function path draws
 * them (v9x_d3d_dp2_line, v9x_d3d_dp2_point): one-pixel quads from
 * v9x_dp2_line_quad and v9x_dp2_point_quad, each corner the wide vertex
 * of the end it was copied from (A A B A B B for a line) with the quad's
 * position, and a triangle the context's cull mode would remove turned
 * round. They were not drawn at all until 2026-12-03 (no sink; counted
 * undrawn; V9XD32 T19 Lines). ends holds count wide vertices, corner
 * which end each of a quad's six corners takes.
 */
static void v9x_d3d_ps_quad(V9X_D3D_PS_BATCH *batch, const float *ends,
                            const V9X_R3D_VERTEX *quad, v9x_u32 triangles,
                            const v9x_u8 *corner)
{
    v9x_u32 t;
    DWORD c;
    DWORD index;

    for (t = 0ul; t < triangles; ++t) {
        const V9X_R3D_VERTEX *tri = quad + t * 3ul;
        float *out = v9x_d3d_ps_vertices +
                     batch->triangles * 3ul * V9X_R3D_SHADER_FLOATS;
        int turned = v9x_d3d_triangle_culled(
            batch->context, (const V9X_D3DTLVERTEX *)tri);

        for (c = 0ul; c < 3ul; ++c) {
            /* Corners 1 and 2 swap for a turned triangle; the first, the
             * one flat shading reads, stays. */
            DWORD from = turned && c != 0ul ? 3ul - c : c;
            const float *end = ends + (DWORD)corner[t * 3ul + from] *
                                          V9X_R3D_SHADER_FLOATS;
            float *vertex = out + c * V9X_R3D_SHADER_FLOATS;

            for (index = 0ul; index < V9X_R3D_SHADER_FLOATS; ++index) {
                vertex[index] = end[index];
            }
            vertex[0] = tri[from].sx;
            vertex[1] = tri[from].sy;
        }
        v9x_d3d_ps_add(batch, out);
    }
}

/* A wide vertex's position as a TL vertex, for the quad builders. */
static void v9x_d3d_ps_position(const float *wide, V9X_R3D_VERTEX *out)
{
    BYTE *bytes = (BYTE *)out;
    DWORD index;

    for (index = 0ul; index < sizeof(*out); ++index) {
        bytes[index] = 0u;
    }
    out->sx = wide[0];
    out->sy = wide[1];
    out->sz = wide[2];
    out->rhw = wide[3];
}

static void v9x_d3d_ps_line(void *opaque, const v9x_u8 *a, const v9x_u8 *b)
{
    static float ends[2u * V9X_R3D_SHADER_FLOATS];
    V9X_D3D_PS_BATCH *batch = (V9X_D3D_PS_BATCH *)opaque;
    V9X_R3D_VERTEX tl[2];
    V9X_R3D_VERTEX quad[6];

    v9x_d3d_ps_wide_vertex(batch->layout, batch->context->ddi8_ps_stage, a,
                           ends);
    v9x_d3d_ps_wide_vertex(batch->layout, batch->context->ddi8_ps_stage, b,
                           ends + V9X_R3D_SHADER_FLOATS);
    v9x_d3d_ps_fog(batch, ends);
    v9x_d3d_ps_fog(batch, ends + V9X_R3D_SHADER_FLOATS);
    v9x_d3d_ps_position(ends, &tl[0]);
    v9x_d3d_ps_position(ends + V9X_R3D_SHADER_FLOATS, &tl[1]);
    v9x_d3d_ps_quad(batch, ends, quad,
                    v9x_dp2_line_quad((const v9x_u8 *)&tl[0],
                                      (const v9x_u8 *)&tl[1],
                                      (v9x_u8 *)quad),
                    v9x_d3d_dp2_line_corner);
}

static void v9x_d3d_ps_point(void *opaque, const v9x_u8 *v)
{
    static const v9x_u8 one[6] = { 0u, 0u, 0u, 0u, 0u, 0u };
    static const v9x_u8 each[6] = { 0u, 1u, 2u, 3u, 4u, 5u };
    static float centre[V9X_R3D_SHADER_FLOATS];
    static float corners[6u * V9X_R3D_SHADER_FLOATS];
    V9X_D3D_PS_BATCH *batch = (V9X_D3D_PS_BATCH *)opaque;
    V9X_R3D_VERTEX tl;
    V9X_R3D_VERTEX quad[6];
    float side = 1.0f;
    DWORD corner;
    DWORD index;

    v9x_d3d_ps_wide_vertex(batch->layout, batch->context->ddi8_ps_stage, v,
                           centre);
    v9x_d3d_ps_fog(batch, centre);
    v9x_d3d_ps_position(centre, &tl);
    /* Slice 5f6: its size, and a sprite's coordinates in every stage's
     * set, each corner its own end. */
    if (v9x_d3d_points_sized(batch->context)) {
        side = v9x_d3d_point_side(batch->context, batch->layout, v);
        if (batch->context->point_sprite != 0ul) {
            for (corner = 0ul; corner < 6ul; ++corner) {
                float *end = corners + corner * V9X_R3D_SHADER_FLOATS;

                for (index = 0ul; index < V9X_R3D_SHADER_FLOATS; ++index) {
                    end[index] = centre[index];
                }
                v9x_d3d_sprite_sets(end, V9X_R3D_SHADER_STAGES, corner);
            }
            v9x_d3d_ps_quad(batch, corners, quad,
                            v9x_dp2_sized_point_quad((const v9x_u8 *)&tl,
                                                     side, 1,
                                                     (v9x_u8 *)quad),
                            each);
            return;
        }
    }
    v9x_d3d_ps_quad(batch, centre, quad,
                    v9x_dp2_sized_point_quad((const v9x_u8 *)&tl, side, 0,
                                             (v9x_u8 *)quad),
                    one);
}

static void v9x_d3d_ps_list(void *opaque, const v9x_u8 *first,
                            v9x_u32 triangles)
{
    V9X_D3D_PS_BATCH *batch = (V9X_D3D_PS_BATCH *)opaque;
    DWORD stride = batch->layout->stride;
    v9x_u32 i;

    for (i = 0ul; i < triangles; ++i) {
        v9x_d3d_ps_triangle(opaque, first, first + stride,
                            first + 2ul * stride);
        first += 3ul * stride;
    }
}

static void v9x_d3d_ps_fan(void *opaque, const v9x_u8 *first,
                           v9x_u32 vertices)
{
    V9X_D3D_PS_BATCH *batch = (V9X_D3D_PS_BATCH *)opaque;
    DWORD stride = batch->layout->stride;
    v9x_u32 i;

    for (i = 1ul; i + 1ul < vertices; ++i) {
        v9x_d3d_ps_triangle(opaque, first + i * stride,
                            first + (i + 1ul) * stride, first);
    }
}

/*
 * The shader record and draw state for a draw under `shader`, and the
 * sink that gathers its triangles: the walk's own, with every drawing
 * callback replaced. Points and lines under a shader are not drawn (the
 * walker counts them undrawn); nothing 3DMark 2001 SE draws needs them.
 */
#define V9X_D3D_CUBE_DRAW_LOGS 32ul

static DWORD v9x_d3d_cube_draws_logged;
/* The owner of the stages' own programs (v9x_d3d_ps_fixed_table, below):
 * its address, which no context can be. */
static v9x_u32 v9x_d3d_ps_fixed_owner;

static void v9x_d3d_ps_begin(const V9X_D3D_ENGINE_OPS *ops,
                             V9X_D3D_CONTEXT *context,
                             const V9X_D3D_PS_SHADER *shader,
                             const V9X_DP2_FVF *layout,
                             const V9X_DP2_SINK *walk, V9X_DP2_SINK *sink)
{
    V9X_D3D_PS_BATCH *batch = &v9x_d3d_ps_batch;
    DWORD s;

    batch->ops = ops;
    batch->context = context;
    batch->layout = layout;
    batch->triangles = 0ul;
    batch->table_fog = v9x_d3d_fog_table_active(context->fog_enable,
                                                &context->fog_table);
    batch->cull = v9x_d3d_cull_mode(context);
    v9x_d3d_describe_draw(ops, context, &batch->draw);
    batch->shader.program = &shader->program;
    batch->shader.serial = shader->serial;
    /* No stage is marked a cube here: the engine knows a cube by where it
     * placed it, and samples that stage as one (step 5c). */
    v9x_d3d_ps_env(context->ddi8_ps_const, context->ddi8_ps_stage, 0ul,
                   &batch->shader.env);
    /* The stages' own program reads the texture factor where an
     * application's reads its constants, and a bump matrix from the bump
     * map's stage. */
    if (shader->owner == (const void *)&v9x_d3d_ps_fixed_owner) {
        v9x_d3d_ps_fixed_env(&shader->program, context->ddi8_ps_stage,
                             context->texture_factor, &batch->shader.env);
    }
    for (s = 0ul; s < V9X_R3D_SHADER_STAGES; ++s) {
        v9x_d3d_ps_texture(context, &context->ddi8_ps_stage[s],
                           &batch->shader.texture[s]);
        /* Step 5c: a stage that samples a cube, as the draw sees it - the
         * first V9X_D3D_CUBE_DRAW_LOGS only: a line every draw filled the
         * log's 6,000 lines inside one Pixel Shader test (boot 142). */
        if (v9x_d3d_cube_draws_logged < V9X_D3D_CUBE_DRAW_LOGS &&
            v9x_d3d_cube_handle_seen(context->ddi8_ps_stage[s].texture)) {
            const V9X_DD_SURFACE_LCL *lcl =
                (const V9X_DD_SURFACE_LCL *)batch->shader.texture[s].object;

            ++v9x_d3d_cube_draws_logged;
            v9x_d3d_ps_log("cube-draw", s, context->ddi8_ps_stage[s].texture,
                           v9x_d3d_surface_size_of(lcl),
                           lcl != 0 && lcl->lpGbl != 0 ? lcl->lpGbl->fpVidMem
                                                       : 0ul);
        }
    }
    *sink = *walk;
    sink->user = batch;
    sink->list = v9x_d3d_ps_list;
    sink->fan = v9x_d3d_ps_fan;
    sink->triangle = v9x_d3d_ps_triangle;
    sink->point = v9x_d3d_ps_point;
    sink->line = v9x_d3d_ps_line;
    sink->record = 0;
    sink->indexed_list = 0;
}

/*
 * Fixed-function stages that sample a cube map, drawn as a pixel shader.
 * Engines that run shaders sample a cube there (step 5c) but not in their
 * fixed-function kernels, which refuse the draw: UT2004's environment maps,
 * 11,577 batches a botmatch on the 4570, every one a single DXT5 cube stage
 * (boot 237, a measurement HAL). So a DDI 8 draw with no shader bound whose
 * stage 0, or stage 1 on a two-stage engine, binds a cube is drawn under
 * the program v9x_d3d_ps_fixed writes for its stages; one that does not
 * translate goes on to the fixed-function path as before. The programs
 * are kept by their tokens in a table of their own, so an application's
 * handles never meet them; a full table reuses the oldest slot.
 */
#define V9X_D3D_PS_FIXED_SLOTS 8u

static V9X_D3D_PS_SHADER v9x_d3d_ps_fixed_table[V9X_D3D_PS_FIXED_SLOTS];
static v9x_u32 v9x_d3d_ps_fixed_words[V9X_D3D_PS_FIXED_SLOTS]
                                     [V9X_D3D_PS_FIXED_DWORDS];
static v9x_u32 v9x_d3d_ps_fixed_count[V9X_D3D_PS_FIXED_SLOTS];
static v9x_u32 v9x_d3d_ps_fixed_next;

/* Whether a stage's texture handle names a cube map, by the DDSCAPS2 its
 * CreateSurfaceEx recorded: a held copy's own reads zero, which every one
 * of UT2004's 178 stage textures did at a draw, cubes included (the 4570,
 * boot 240, a measurement HAL). */
static int v9x_d3d_stage_is_cube(V9X_D3D_CONTEXT *context, DWORD handle)
{
    const V9X_D3D_SURFACE_HANDLE *entry;

    if (handle == 0ul) {
        return 0;
    }
    entry = v9x_d3d_ddi7_surface(context, handle);
    return entry != 0 && (entry->caps2 & V9X_DDSCAPS2_CUBEMAP) != 0ul;
}

/* Whether a fixed-function stage's texture is one only the stages' own
 * program samples: a cube, or a volume on an engine that says so
 * (V9X_D3D_DX9_VOLUME_STAGES). */
static int v9x_d3d_stage_is_solid(const V9X_D3D_ENGINE_OPS *ops,
                                  V9X_D3D_CONTEXT *context, DWORD handle)
{
    const V9X_D3D_SURFACE_HANDLE *entry;

    if (v9x_d3d_stage_is_cube(context, handle)) {
        return 1;
    }
    if (handle == 0ul ||
        (ops->limits->dx9_features & V9X_D3D_DX9_VOLUME_STAGES) == 0ul) {
        return 0;
    }
    entry = v9x_d3d_ddi7_surface(context, handle);
    return entry != 0 && (entry->caps2 & V9X_DDSCAPS2_VOLUME) != 0ul;
}

/* The four stages' combine as the context keeps them, for
 * v9x_d3d_ps_fixed. */
static void v9x_d3d_stage_list(const V9X_D3D_CONTEXT *context,
                               V9X_D3D_STATE_STAGE
                                   stages[V9X_D3D_PS_FIXED_STAGES])
{
    stages[0].color_op = context->stage_color_op;
    stages[0].color_arg1 = context->stage_color_arg1;
    stages[0].color_arg2 = context->stage_color_arg2;
    stages[0].alpha_op = context->stage_alpha_op;
    stages[0].alpha_arg1 = context->stage_alpha_arg1;
    stages[0].alpha_arg2 = context->stage_alpha_arg2;
    stages[1].color_op = context->stage1_color_op;
    stages[1].color_arg1 = context->stage1_color_arg1;
    stages[1].color_arg2 = context->stage1_color_arg2;
    stages[1].alpha_op = context->stage1_alpha_op;
    stages[1].alpha_arg1 = context->stage1_alpha_arg1;
    stages[1].alpha_arg2 = context->stage1_alpha_arg2;
    stages[2].color_op = context->stage2_color_op;
    stages[2].color_arg1 = context->stage2_color_arg1;
    stages[2].color_arg2 = context->stage2_color_arg2;
    stages[2].alpha_op = context->stage2_alpha_op;
    stages[2].alpha_arg1 = context->stage2_alpha_arg1;
    stages[2].alpha_arg2 = context->stage2_alpha_arg2;
    stages[3].color_op = context->stage3_color_op;
    stages[3].color_arg1 = context->stage3_color_arg1;
    stages[3].color_arg2 = context->stage3_color_arg2;
    stages[3].alpha_op = context->stage3_alpha_op;
    stages[3].alpha_arg1 = context->stage3_alpha_arg1;
    stages[3].alpha_arg2 = context->stage3_alpha_arg2;
    {
        v9x_u32 s;

        for (s = 0ul; s < V9X_D3D_PS_FIXED_STAGES; ++s) {
            stages[s].color_arg0 = context->stage_arg0[s][0];
            stages[s].alpha_arg0 = context->stage_arg0[s][1];
        }
    }
}

/* Whether stage 0 alone is a combine the fixed-function path draws
 * exactly, as ValidateTextureStageState answers it one pass. */
static int v9x_d3d_stage0_one_unit(const V9X_D3D_ENGINE_OPS *ops,
                                   V9X_D3D_CONTEXT *context)
{
    DWORD op = context->stage_color_op;

    return op == V9X_D3DTOP_DISABLE || op == V9X_D3DTOP_SELECTARG1 ||
           op == V9X_D3DTOP_SELECTARG2 || op == V9X_D3DTOP_MODULATE ||
           op == V9X_D3DTOP_BLENDTEXTUREALPHA ||
           v9x_d3d_context_stage0_modulate2x(ops, context);
}

/*
 * The program for a DDI 8 context's stages as they stand, where the engine
 * runs shaders and the stages want one: a cube or volume bound, or an op
 * only the program draws - DOTPRODUCT3, BUMPENVMAP (v9x_d3d_ps_fixed_needs). The
 * token count, 0 for stages the fixed-function path keeps. A draw and
 * ValidateTextureStageState both ask, the latter with `whole`: only a
 * program that is every stage the application set is one pass.
 */
static v9x_u32 v9x_d3d_ps_fixed_tokens(
    const V9X_D3D_ENGINE_OPS *ops, V9X_D3D_CONTEXT *context, int whole,
    v9x_u32 tokens[V9X_D3D_PS_FIXED_DWORDS])
{
    V9X_D3D_STATE_STAGE stages[V9X_D3D_PS_FIXED_STAGES];
    int specular = context->specular_enable != 0ul;
    int two;

    if (ops == 0 || ops->draw_shader == 0 || ops->limits == 0 ||
        (context->ddi8 == 0ul && context->ddi7 == 0ul)) {
        return 0ul;
    }
    /* Stages 1 and 2 are kept only on an engine that draws two stages
     * (v9x_d3d_dp2_stage_state); elsewhere stage 0 is all there is. */
    two = ops->limits->texture_stages >= 2ul;
    v9x_d3d_stage_list(context, stages);

    /* DOTPRODUCT3 or a bump stage: all four stages, or nothing. */
    if (v9x_d3d_ps_fixed_needs(stages, two ? 4ul : 1ul)) {
        return v9x_d3d_ps_fixed(stages, two ? 4ul : 1ul, specular, tokens);
    }
    /* DDI 7 (2026-12-19): a setup the two units do not draw exactly - a
     * third stage, a pair they refuse, a stage-0 combine they lack - is
     * the program's when it translates, so the op caps can claim every
     * combine v9x_d3d_ps_fixed writes. 3DMark 2000's environment bump
     * test is a base, BUMPENVMAP and an ADDSIGNED environment. DDI 8's
     * fixed-function stages likewise: its caps are DDI 7's extended ones
     * (TextureOpCaps 0x00FEFFFF, V9XD32 T19), so they claimed the same
     * combines while their draws took the two units' nearest. A stage 2
     * the units fold stays theirs (v9x_d3d_stage2_unfolded). */
    if (two &&
        (v9x_d3d_stage2_unfolded(context) ||
         v9x_d3d_stage3_on(context) ||
         context->stage_two == V9X_D3D_STAGES_REFUSE ||
         (context->stage_two != V9X_D3D_STAGES_TWO &&
          !v9x_d3d_stage0_one_unit(ops, context)))) {
        return v9x_d3d_ps_fixed(stages, 4ul, specular, tokens);
    }
    /* Stage 0 alone with an alpha its DX5 blend does not give, where a
     * blend or the alpha test reads it. Max Payne's hidden health figure
     * showed, and its comic strips were covered (the RTX 3080, boot 61,
     * docs\issues\2026-12-28-rtx3080-first-games-faults.md). With no
     * texture the program would read black for it, and it knows no colour
     * key: those draws stay as they were. */
    if (context->stage_two != V9X_D3D_STAGES_TWO &&
        context->ddi8_ps_stage[0].texture != 0ul &&
        context->color_key_enable == 0ul &&
        (context->alpha_blend_enable != 0ul ||
         context->alpha_test_enable != 0ul) &&
        v9x_d3d_state_stage0_alpha_lost(&stages[0])) {
        return v9x_d3d_ps_fixed(stages, two ? 4ul : 1ul, specular, tokens);
    }
    if (specular && context->fog_enable != 0ul &&
        ops->limits->specular_fog_program != 0ul &&
        context->ddi8_ps_stage[0].texture != 0ul &&
        (!two || stages[1].color_op == V9X_D3DTOP_DISABLE ||
         context->ddi8_ps_stage[1].texture != 0ul)) {
        return v9x_d3d_ps_fixed(stages, two ? 3ul : 1ul, specular, tokens);
    }
    if (!v9x_d3d_stage_is_solid(ops, context,
                                context->ddi8_ps_stage[0].texture) &&
        !(two && v9x_d3d_stage_is_solid(ops, context,
                                        context->ddi8_ps_stage[1].texture))) {
        return 0ul;
    }
    /* A cube, or a volume: stages 0 and 1 as UT2004's were measured, stage 2 not
     * drawn; so not the whole setup when stage 2 does anything. */
    if (whole && two && stages[1].color_op != V9X_D3DTOP_DISABLE &&
        stages[2].color_op != V9X_D3DTOP_DISABLE) {
        return 0ul;
    }
    return v9x_d3d_ps_fixed(stages, two ? 2ul : 1ul, specular, tokens);
}

/* The table's program for `tokens`, parsed into the next slot round when
 * no slot holds them yet; null when they do not parse. Shared by DDI 8's
 * cube stages and the render interface's shader draw (ABI 11). */
static const V9X_D3D_PS_SHADER *v9x_d3d_ps_fixed_program(
    const v9x_u32 *tokens, v9x_u32 dwords)
{
    v9x_u32 slot;
    v9x_u32 i;

    for (slot = 0ul; slot < V9X_D3D_PS_FIXED_SLOTS; ++slot) {
        if (v9x_d3d_ps_fixed_count[slot] != dwords) {
            continue;
        }
        for (i = 0ul; i < dwords; ++i) {
            if (v9x_d3d_ps_fixed_words[slot][i] != tokens[i]) {
                break;
            }
        }
        if (i == dwords) {
            return v9x_d3d_ps_find(v9x_d3d_ps_fixed_table,
                                   V9X_D3D_PS_FIXED_SLOTS,
                                   &v9x_d3d_ps_fixed_owner, slot + 1ul);
        }
    }

    /* A new program, in the next slot round; the slot's number is its
     * handle, so re-creating it replaces whatever was there. */
    slot = v9x_d3d_ps_fixed_next++ % V9X_D3D_PS_FIXED_SLOTS;
    v9x_d3d_ps_fixed_count[slot] = 0ul;
    if (v9x_d3d_ps_create(v9x_d3d_ps_fixed_table, V9X_D3D_PS_FIXED_SLOTS,
                          &v9x_d3d_ps_serial, &v9x_d3d_ps_fixed_owner,
                          slot + 1ul, tokens, dwords) != V9X_PS11_OK) {
        return 0;
    }
    for (i = 0ul; i < dwords; ++i) {
        v9x_d3d_ps_fixed_words[slot][i] = tokens[i];
    }
    v9x_d3d_ps_fixed_count[slot] = dwords;
    return v9x_d3d_ps_find(v9x_d3d_ps_fixed_table, V9X_D3D_PS_FIXED_SLOTS,
                           &v9x_d3d_ps_fixed_owner, slot + 1ul);
}

static const V9X_D3D_PS_SHADER *v9x_d3d_ps_fixed_shader(
    const V9X_D3D_ENGINE_OPS *ops, V9X_D3D_CONTEXT *context)
{
    v9x_u32 tokens[V9X_D3D_PS_FIXED_DWORDS];
    v9x_u32 dwords;

    dwords = v9x_d3d_ps_fixed_tokens(ops, context, 0, tokens);
    if (dwords == 0ul) {
        return 0;
    }
    return v9x_d3d_ps_fixed_program(tokens, dwords);
}

/*
 * Step 4b of docs\plans\directx9c-shader-model-3.md: draws under a pixel
 * shader 2.0, on an engine with draw_shader9. As the 1.1 batch above,
 * with d3d_ps9.h's 45-float vertex: t N reads the set stage N's
 * TEXCOORDINDEX names (its low word; the high word is texture-coordinate
 * generation, which pre-transformed vertices do not take), and a viewport
 * smaller than the target cuts with v9x_r3d_clip_wide_floats; the engine
 * clips to the target, as it does a 1.1 draw. Fog after the shader is the
 * engine's, from the vertex's fog factor; table fog puts its factor
 * there. Points are drawn as squares (v9x_d3d_ps9_point, slice 5f6) and
 * lines as one-pixel quads (v9x_d3d_ps9_line), as under a 1.x shader.
 */
#define V9X_D3D_PS9_TRIANGLES   96u
#define V9X_D3D_PS9_SET_MASK    0x0000fffful
#define V9X_D3D_PS9_REFUSED_LOGS 24ul

typedef struct v9x_d3d_ps9_batch {
    const V9X_D3D_ENGINE_OPS *ops;
    V9X_D3D_CONTEXT *context;
    const V9X_DP2_FVF *layout;
    V9X_R3D_DRAW draw;
    V9X_R3D_SHADER9 shader;
    v9x_u32 sets[V9X_D3D_PS9_TEXCOORDS];
    DWORD triangles;
    int table_fog;
    unsigned long cull;     /* V9X_R3D_CULL_*, for the draw's triangles */
} V9X_D3D_PS9_BATCH;

static V9X_D3D_PS9_BATCH v9x_d3d_ps9_batch;
/* The draw's wide vertices, by address; reset by v9x_d3d_ps9_begin. A HAL
 * static like the batch: the Win16 lock keeps it to one draw at a time. */
static V9X_D3D_PS9_CACHE v9x_d3d_ps9_cache;
static float v9x_d3d_ps9_vertices[V9X_D3D_PS9_TRIANGLES * 3u *
                                  V9X_R3D_SHADER9_FLOATS];
static DWORD v9x_d3d_ps9_refused_logged;

static void v9x_d3d_ps9_flush(void)
{
    V9X_D3D_PS9_BATCH *batch = &v9x_d3d_ps9_batch;

    if (batch->triangles == 0ul) {
        return;
    }
    v9x_d3d_flip_guard(batch->ops, batch->draw.target.offset);
    if (batch->ops->draw_shader9(&batch->draw, &batch->shader,
                                 v9x_d3d_ps9_vertices, batch->triangles)) {
        v9x_d3d_ps9_state(batch->context)->triangles += batch->triangles;
    } else {
        ++v9x_d3d_ps9_state(batch->context)->dropped;
        if (v9x_d3d_ps9_refused_logged < V9X_D3D_PS9_REFUSED_LOGS) {
            ++v9x_d3d_ps9_refused_logged;
            v9x_d3d_ps_log("ps9-refused-draw", batch->shader.serial,
                           batch->triangles, 0ul, 0ul);
        }
    }
    batch->triangles = 0ul;
}

/* The triangle at out, the batch's next place, taken into the batch: cut
 * to a viewport smaller than the target first (v9x_d3d_ps_take's rule). */
static void v9x_d3d_ps9_take(V9X_D3D_PS9_BATCH *batch, float *out)
{
    static float tri[3u * V9X_R3D_SHADER9_FLOATS];
    static float cut[V9X_R3D_CLIP_MAX_VERTICES * V9X_R3D_SHADER9_FLOATS];
    static float scratch[2u * V9X_R3D_CLIP_MAX_VERTICES *
                         V9X_R3D_SHADER9_FLOATS];
    V9X_R3D_RECT viewport;
    const V9X_R3D_RECT *rect =
        v9x_d3d_viewport_rect(batch->context, &viewport);
    float *vertex;
    DWORD index;
    int inside = 1;
    int count;
    int fan;

    if (rect != 0) {
        for (index = 0ul; index < 3ul && inside; ++index) {
            vertex = out + index * V9X_R3D_SHADER9_FLOATS;
            inside = vertex[0] >= rect->left && vertex[0] <= rect->right &&
                     vertex[1] >= rect->top && vertex[1] <= rect->bottom;
        }
    }
    if (inside) {
        if (++batch->triangles == V9X_D3D_PS9_TRIANGLES) {
            v9x_d3d_ps9_flush();
        }
        return;
    }
    for (index = 0ul; index < 3ul * V9X_R3D_SHADER9_FLOATS; ++index) {
        tri[index] = out[index];
    }
    count = v9x_r3d_clip_wide_floats(tri, V9X_R3D_SHADER9_FLOATS, rect,
                                     scratch, cut);
    if (count < 0) {
        ++v9x_d3d_ps9_state(batch->context)->dropped;
        return;
    }
    for (fan = 1; fan + 1 < count; ++fan) {
        out = v9x_d3d_ps9_vertices +
              batch->triangles * 3ul * V9X_R3D_SHADER9_FLOATS;
        for (index = 0ul; index < V9X_R3D_SHADER9_FLOATS; ++index) {
            out[index] = cut[index];
            out[V9X_R3D_SHADER9_FLOATS + index] =
                cut[(DWORD)fan * V9X_R3D_SHADER9_FLOATS + index];
            out[2ul * V9X_R3D_SHADER9_FLOATS + index] =
                cut[(DWORD)(fan + 1) * V9X_R3D_SHADER9_FLOATS + index];
        }
        if (++batch->triangles == V9X_D3D_PS9_TRIANGLES) {
            v9x_d3d_ps9_flush();
        }
    }
}

/* The same, flat shaded first, then cut to 0 <= z <= 1 under the depth
 * cut (slice 5f6; v9x_d3d_ps_add). */
static void v9x_d3d_ps9_add(V9X_D3D_PS9_BATCH *batch, float *out)
{
    static float tri[3u * V9X_R3D_SHADER9_FLOATS];
    static float cut[V9X_R3D_CLIP_MAX_VERTICES * V9X_R3D_SHADER9_FLOATS];
    static float scratch[2u * V9X_R3D_CLIP_MAX_VERTICES *
                         V9X_R3D_SHADER9_FLOATS];
    DWORD index;
    int count;
    int fan;

    if (batch->context->shade_mode == V9X_D3DSHADE_FLAT) {
        v9x_r3d_flat_wide(out, V9X_R3D_SHADER9_FLOATS);
    }
    if (!v9x_d3d_depth_clipped(batch->context) ||
        v9x_r3d_depth_inside_wide(out, 3ul, V9X_R3D_SHADER9_FLOATS)) {
        v9x_d3d_ps9_take(batch, out);
        return;
    }
    for (index = 0ul; index < 3ul * V9X_R3D_SHADER9_FLOATS; ++index) {
        tri[index] = out[index];
    }
    count = v9x_r3d_clip_depth_wide(tri, V9X_R3D_SHADER9_FLOATS, scratch,
                                    cut);
    if (count < 0) {
        ++v9x_d3d_ps9_state(batch->context)->dropped;
        return;
    }
    for (fan = 1; fan + 1 < count; ++fan) {
        out = v9x_d3d_ps9_vertices +
              batch->triangles * 3ul * V9X_R3D_SHADER9_FLOATS;
        for (index = 0ul; index < V9X_R3D_SHADER9_FLOATS; ++index) {
            out[index] = cut[index];
            out[V9X_R3D_SHADER9_FLOATS + index] =
                cut[(DWORD)fan * V9X_R3D_SHADER9_FLOATS + index];
            out[2ul * V9X_R3D_SHADER9_FLOATS + index] =
                cut[(DWORD)(fan + 1) * V9X_R3D_SHADER9_FLOATS + index];
        }
        v9x_d3d_ps9_take(batch, out);
    }
}

/* One corner's wide vertex, table fog applied, into out. */
static void v9x_d3d_ps9_build_corner(const V9X_D3D_PS9_BATCH *batch,
                                     const v9x_u8 *source, float *out)
{
    const V9X_D3D_FOG_TABLE *table = &batch->context->fog_table;

    v9x_d3d_ps9_wide_vertex(batch->layout, batch->sets, source, out);
    if (batch->table_fog) {
        out[V9X_D3D_PS9_WIDE_FOG] =
            (float)v9x_d3d_fog_table_factor(
                table, v9x_d3d_fog_table_depth(table, out[2], out[3])) /
            255.0f;
    }
    /* The W-buffer's depth (v9x_d3d_w_depth), after fog read sz. */
    if (batch->context->w_buffer != 0ul && !v9x_d3d_cpu_emitting) {
        out[2] = v9x_d3d_w_depth(batch->context, out[3]);
    }
}

/*
 * A corner from the draw's cache, built into it first when it is not
 * there (d3d_ps9.h). The batch gets a copy: its vertices are its own,
 * and the cached one must stay as built for the next triangle.
 */
static void v9x_d3d_ps9_corner(const V9X_D3D_PS9_BATCH *batch,
                               const v9x_u8 *source, float *out)
{
    int hit;
    float *slot = v9x_d3d_ps9_cache_find(&v9x_d3d_ps9_cache, source, &hit);
    DWORD index;

    if (slot == 0) {
        v9x_d3d_ps9_build_corner(batch, source, out);
        return;
    }
    if (!hit) {
        v9x_d3d_ps9_build_corner(batch, source, slot);
    }
    for (index = 0ul; index < V9X_R3D_SHADER9_FLOATS; ++index) {
        out[index] = slot[index];
    }
}

static void v9x_d3d_ps9_triangle(void *opaque, const v9x_u8 *a,
                                 const v9x_u8 *b, const v9x_u8 *c)
{
    V9X_D3D_PS9_BATCH *batch = (V9X_D3D_PS9_BATCH *)opaque;
    float *out = v9x_d3d_ps9_vertices +
                 batch->triangles * 3ul * V9X_R3D_SHADER9_FLOATS;

    if (v9x_d3d_corners_culled(batch->cull, a, b, c)) {
        return;
    }
    v9x_d3d_ps9_corner(batch, a, out);
    v9x_d3d_ps9_corner(batch, b, out + V9X_R3D_SHADER9_FLOATS);
    v9x_d3d_ps9_corner(batch, c, out + 2ul * V9X_R3D_SHADER9_FLOATS);
    v9x_d3d_ps9_add(batch, out);
}

/*
 * Slice 5f6: a point under a 2.0-3.0 shader, which was counted undrawn:
 * the square of its side (one pixel unless the context sizes points) as
 * two triangles of its wide vertex, a triangle the cull mode would remove
 * turned round as v9x_d3d_ps_quad turns one, and as a sprite each
 * corner's coordinates in every set.
 */
static void v9x_d3d_ps9_point(void *opaque, const v9x_u8 *v)
{
    static float centre[V9X_R3D_SHADER9_FLOATS];
    V9X_D3D_PS9_BATCH *batch = (V9X_D3D_PS9_BATCH *)opaque;
    const V9X_D3D_FOG_TABLE *table = &batch->context->fog_table;
    V9X_R3D_VERTEX tl;
    V9X_R3D_VERTEX quad[6];
    float side = 1.0f;
    int sprite = 0;
    DWORD t;
    DWORD c;
    DWORD index;

    v9x_d3d_ps9_wide_vertex(batch->layout, batch->sets, v, centre);
    if (batch->table_fog) {
        centre[V9X_D3D_PS9_WIDE_FOG] =
            (float)v9x_d3d_fog_table_factor(
                table, v9x_d3d_fog_table_depth(table, centre[2],
                                               centre[3])) / 255.0f;
    }
    if (v9x_d3d_points_sized(batch->context)) {
        side = v9x_d3d_point_side(batch->context, batch->layout, v);
        sprite = batch->context->point_sprite != 0ul;
    }
    v9x_d3d_ps_position(centre, &tl);
    (void)v9x_dp2_sized_point_quad((const v9x_u8 *)&tl, side, 0,
                                   (v9x_u8 *)quad);
    for (t = 0ul; t < 2ul; ++t) {
        float *out = v9x_d3d_ps9_vertices +
                     batch->triangles * 3ul * V9X_R3D_SHADER9_FLOATS;
        int turned = v9x_d3d_triangle_culled(
            batch->context, (const V9X_D3DTLVERTEX *)(quad + t * 3ul));

        for (c = 0ul; c < 3ul; ++c) {
            /* Corners 1 and 2 swap for a turned triangle. */
            DWORD corner = t * 3ul + (turned && c != 0ul ? 3ul - c : c);
            float *vertex = out + c * V9X_R3D_SHADER9_FLOATS;

            for (index = 0ul; index < V9X_R3D_SHADER9_FLOATS; ++index) {
                vertex[index] = centre[index];
            }
            vertex[0] = quad[corner].sx;
            vertex[1] = quad[corner].sy;
            if (sprite) {
                v9x_d3d_sprite_sets(vertex, V9X_D3D_PS9_TEXCOORDS, corner);
            }
        }
        v9x_d3d_ps9_add(batch, out);
    }
}

/*
 * A line under a 2.0-3.0 shader, which was counted undrawn until
 * 2026-12-07 (V9XD9 Line9): v9x_dp2_line_quad's one-pixel-wide quad,
 * each corner the wide vertex of the end it was copied from (A A B A B
 * B, v9x_d3d_dp2_line_corner) with the quad's position, a triangle the
 * cull mode would remove turned round, as v9x_d3d_ps_line draws one.
 */
static void v9x_d3d_ps9_line(void *opaque, const v9x_u8 *a, const v9x_u8 *b)
{
    static float ends[2u * V9X_R3D_SHADER9_FLOATS];
    V9X_D3D_PS9_BATCH *batch = (V9X_D3D_PS9_BATCH *)opaque;
    const V9X_D3D_FOG_TABLE *table = &batch->context->fog_table;
    V9X_R3D_VERTEX tl[2];
    V9X_R3D_VERTEX quad[6];
    v9x_u32 triangles;
    DWORD t;
    DWORD c;
    DWORD e;
    DWORD index;

    v9x_d3d_ps9_wide_vertex(batch->layout, batch->sets, a, ends);
    v9x_d3d_ps9_wide_vertex(batch->layout, batch->sets, b,
                            ends + V9X_R3D_SHADER9_FLOATS);
    for (e = 0ul; e < 2ul; ++e) {
        float *end = ends + e * V9X_R3D_SHADER9_FLOATS;

        if (batch->table_fog) {
            end[V9X_D3D_PS9_WIDE_FOG] =
                (float)v9x_d3d_fog_table_factor(
                    table, v9x_d3d_fog_table_depth(table, end[2],
                                                   end[3])) / 255.0f;
        }
        v9x_d3d_ps_position(end, &tl[e]);
    }
    triangles = v9x_dp2_line_quad((const v9x_u8 *)&tl[0],
                                  (const v9x_u8 *)&tl[1], (v9x_u8 *)quad);
    for (t = 0ul; t < triangles; ++t) {
        float *out = v9x_d3d_ps9_vertices +
                     batch->triangles * 3ul * V9X_R3D_SHADER9_FLOATS;
        int turned = v9x_d3d_triangle_culled(
            batch->context, (const V9X_D3DTLVERTEX *)(quad + t * 3ul));

        for (c = 0ul; c < 3ul; ++c) {
            /* Corners 1 and 2 swap for a turned triangle. */
            DWORD corner = t * 3ul + (turned && c != 0ul ? 3ul - c : c);
            const float *end = ends + (DWORD)v9x_d3d_dp2_line_corner[corner] *
                                          V9X_R3D_SHADER9_FLOATS;
            float *vertex = out + c * V9X_R3D_SHADER9_FLOATS;

            for (index = 0ul; index < V9X_R3D_SHADER9_FLOATS; ++index) {
                vertex[index] = end[index];
            }
            vertex[0] = quad[corner].sx;
            vertex[1] = quad[corner].sy;
        }
        v9x_d3d_ps9_add(batch, out);
    }
}

static void v9x_d3d_ps9_list(void *opaque, const v9x_u8 *first,
                             v9x_u32 triangles)
{
    V9X_D3D_PS9_BATCH *batch = (V9X_D3D_PS9_BATCH *)opaque;
    DWORD stride = batch->layout->stride;
    v9x_u32 i;

    for (i = 0ul; i < triangles; ++i) {
        v9x_d3d_ps9_triangle(opaque, first, first + stride,
                             first + 2ul * stride);
        first += 3ul * stride;
    }
}

static void v9x_d3d_ps9_fan(void *opaque, const v9x_u8 *first,
                            v9x_u32 vertices)
{
    V9X_D3D_PS9_BATCH *batch = (V9X_D3D_PS9_BATCH *)opaque;
    DWORD stride = batch->layout->stride;
    v9x_u32 i;

    for (i = 1ul; i + 1ul < vertices; ++i) {
        v9x_d3d_ps9_triangle(opaque, first + i * stride,
                             first + (i + 1ul) * stride, first);
    }
}

/* The shader record and draw state for a draw under a 2.0 shader, and
 * the sink that gathers its triangles. */
static void v9x_d3d_ps9_begin(const V9X_D3D_ENGINE_OPS *ops,
                              V9X_D3D_CONTEXT *context,
                              const V9X_D3D_PS9_SHADER *shader,
                              const V9X_DP2_FVF *layout,
                              const V9X_DP2_SINK *walk, V9X_DP2_SINK *sink)
{
    V9X_D3D_PS9_BATCH *batch = &v9x_d3d_ps9_batch;
    DWORD s;

    batch->ops = ops;
    batch->context = context;
    batch->layout = layout;
    batch->triangles = 0ul;
    batch->table_fog = v9x_d3d_fog_table_active(context->fog_enable,
                                                &context->fog_table);
    batch->cull = v9x_d3d_cull_mode(context);
    v9x_d3d_describe_draw(ops, context, &batch->draw);
    batch->shader.program = &shader->program;
    batch->shader.serial = shader->serial;
    batch->shader.constants =
        (const float (*)[4])v9x_d3d_ps9_state(context)->constants;
    batch->shader.ints =
        (const v9x_s32 (*)[4])v9x_d3d_ps9_state(context)->ints;
    batch->shader.bools = v9x_d3d_ps9_state(context)->bools;
    batch->shader.constants_version = v9x_d3d_ps9_state(context)->version;
    /* t N reads the set stage N's TEXCOORDINDEX names, except under a
     * ps_3_0, whose inputs are matched by semantic: TEXCOORDk is set k,
     * whatever the stages say (the wide vertex's slot k, which the
     * lowering maps a TEXCOORDk input to). */
    for (s = 0ul; s < V9X_D3D_PS9_TEXCOORDS; ++s) {
        batch->sets[s] = shader->program.major == 3ul
                             ? s
                             : v9x_d3d_ps9_state(context)->stage[s].texcoord &
                                   V9X_D3D_PS9_SET_MASK;
    }
    for (s = 0ul; s < V9X_R3D_SHADER9_SAMPLERS; ++s) {
        v9x_d3d_ps_texture(context, &v9x_d3d_ps9_state(context)->stage[s],
                           &batch->shader.texture[s]);
    }
    batch->shader.projected = 0ul;
    for (s = 0ul; s < V9X_R3D_SHADER9_BUMP; ++s) {
        const V9X_D3D_PS_STAGE *stage = &v9x_d3d_ps9_state(context)->stage[s];
        DWORD k;

        for (k = 0ul; k < 4ul; ++k) {
            batch->shader.bump[s][k] = stage->bump[k];
        }
        batch->shader.luminance[s][0] = stage->lscale;
        batch->shader.luminance[s][1] = stage->loffset;
        if ((stage->transform & V9X_D3D_PS_TTFF_PROJECTED) != 0ul) {
            batch->shader.projected |= 1ul << s;
        }
    }
    *sink = *walk;
    sink->user = batch;
    sink->list = v9x_d3d_ps9_list;
    sink->fan = v9x_d3d_ps9_fan;
    sink->triangle = v9x_d3d_ps9_triangle;
    sink->point = v9x_d3d_ps9_point;
    sink->line = v9x_d3d_ps9_line;
    sink->record = 0;
    sink->indexed_list = 0;
    /* One draw: the layout, the sets and the fog are fixed until the next
     * begin, which is what the cache needs. */
    v9x_d3d_ps9_cache_reset(&v9x_d3d_ps9_cache, layout->stride);
}

/*
 * Step 3 of docs\plans\ati-gcn-hardware-vertex-processing.md: a draw under
 * a 2.0/3.0 shader handed to the engine with its vertices as the runtime
 * left them, instead of one wide vertex built per corner. Taken only where
 * the CPU path would draw the draw's triangles unchanged: no table fog
 * (the CPU writes its factor per vertex), no viewport smaller than the
 * target (the CPU clips to it), and, under the depth cut, every vertex
 * the draw reads already on 0 <= z <= 1 (checked here: one compare a
 * vertex, not a conversion). The rest, and anything the engine declines,
 * go the CPU way. Counted for the dx9 summary.
 */
#define V9X_D3D_FETCH_INDICES 49152ul
static v9x_u16 v9x_d3d_fetch_indices[V9X_D3D_FETCH_INDICES];
static DWORD v9x_d3d_fetch_drawn;
static DWORD v9x_d3d_fetch_declined;
static DWORD v9x_d3d_fetch_depth;
/* Why draws went the CPU way instead, since boot: table fog, a viewport
 * smaller than the target, a layout the fetch cannot plan, a draw it
 * cannot take (points, lines, a span or index count past its limits),
 * and the engine's refusal. Logged with the summary. */
#define V9X_D3D_FETCH_WHY_FOG      0u
#define V9X_D3D_FETCH_WHY_VIEWPORT 1u
#define V9X_D3D_FETCH_WHY_PLAN     2u
#define V9X_D3D_FETCH_WHY_SPLIT    3u
#define V9X_D3D_FETCH_WHY_ENGINE   4u
#define V9X_D3D_FETCH_WHYS         5u
static DWORD v9x_d3d_fetch_why[V9X_D3D_FETCH_WHYS];
/* The engine's refusals by the reason it returns (-1 at index 0). */
static DWORD v9x_d3d_fetch_engine_why[V9X_D3D_FETCH_ENGINE_WHYS];
/* Copied vertices, in bytes: the most one draw took in place, and the
 * fewest an engine called too large (0: none). They say how much room the
 * engine really had. */
static DWORD v9x_d3d_fetch_most_bytes;
static DWORD v9x_d3d_fetch_too_large_bytes;

/* v9x_d3d_ps9_fetch's answer for a draw too large to take in one go,
 * which v9x_d3d_ps9_pieces splits. */
#define V9X_D3D_PS9_FETCH_TOO_LARGE 2

/* Resident fetch draws (steps 3 and 4 of docs\plans\
 * ati-gcn-resident-vertex-buffers.md): drawn, and the pool ids of the one
 * drawn last, marked used after it. */
static DWORD v9x_d3d_fetch_resident;
static DWORD v9x_d3d_fetch_resident_ids[2];
static DWORD v9x_d3d_fetch_resident_id_count;
/* Why a fetch draw was not: 0 a user stream, a line or a stride; 1 its
 * vertices not placed; 2 its indices not placed; 3 past a buffer's end. */
static DWORD v9x_d3d_fetch_resident_why[4];

/* The draw's vertices (and indices) are read by the CPU: their buffers are
 * better out of write-combined memory (v9x_vbpool_move). */
static void v9x_d3d_ddi8_cpu_reads(const V9X_D3D_CONTEXT *context,
                                   const V9X_DP2_DRAW *draw)
{
    if (!v9x_d3d_vbres_claimed()) {
        return;
    }
    if (context->ddi8_stream_user == 0ul) {
        v9x_d3d_vbres_cpu_read(
            v9x_d3d_ddi8_pool(context, context->ddi8_stream));
    }
    if (draw->indices != 0) {
        v9x_d3d_vbres_cpu_read(
            v9x_d3d_ddi8_pool(context, context->ddi8_indices));
    }
}

static DWORD v9x_d3d_vs9_vertices(DWORD primitive, DWORD count);

/*
 * The fetch's resident half, when the draw's vertices (and its indices)
 * lie in buffers the driver placed: found by where the draw's pointers
 * fall in the context's stream and index buffers' blocks. The vertices
 * from the first (or base) vertex, records what the buffer holds from
 * there; the indices where they are, not rebased. 1 when filled.
 */
static int v9x_d3d_ps9_fetch_resident(const V9X_D3D_CONTEXT *context,
                                      const V9X_DP2_DRAW *draw,
                                      V9X_D3D_FETCH9 *fetch)
{
    DWORD stride = draw->vertex_stride;
    DWORD vertices = v9x_d3d_vs9_vertices(draw->primitive, draw->count);
    DWORD id;
    DWORD offset = 0ul;
    DWORD bytes = 0ul;
    DWORD start;
    DWORD back = 0ul;
    const BYTE *memory;

    fetch->resident = 0ul;
    v9x_d3d_fetch_resident_id_count = 0ul;
    if (vertices == 0ul || stride == 0ul || (stride & 3ul) != 0ul ||
        context->ddi8_stream_user != 0ul ||
        draw->primitive == V9X_D3DPT_LINELIST ||
        draw->primitive == V9X_D3DPT_LINESTRIP) {
        ++v9x_d3d_fetch_resident_why[0];
        return 0;
    }
    id = v9x_d3d_ddi8_pool(context, context->ddi8_stream);
    memory = id != 0ul ? v9x_d3d_vbres_memory(id, &offset, &bytes) : 0;
    if (memory == 0 || draw->vertices < memory ||
        (DWORD)(draw->vertices - memory) >= bytes) {
        ++v9x_d3d_fetch_resident_why[1];
        return 0;
    }
    start = (DWORD)(draw->vertices - memory);
    if (draw->indices == 0) {
        if (draw->first > (bytes - start) / stride) {
            ++v9x_d3d_fetch_resident_why[3];
            return 0;
        }
        start += draw->first * stride;
        if ((bytes - start) / stride < vertices) {
            ++v9x_d3d_fetch_resident_why[3];
            return 0;
        }
        fetch->index_count = 0ul;
        fetch->vertex_count = vertices;
    } else {
        DWORD index_id = v9x_d3d_ddi8_pool(context, context->ddi8_indices);
        DWORD index_offset = 0ul;
        DWORD index_bytes = 0ul;
        DWORD size = draw->index_bytes;
        DWORD at;
        const BYTE *indices =
            index_id != 0ul
                ? v9x_d3d_vbres_memory(index_id, &index_offset, &index_bytes)
                : 0;

        if (indices == 0 || (size != 2ul && size != 4ul) ||
            (const BYTE *)draw->indices < indices ||
            (DWORD)((const BYTE *)draw->indices - indices) >= index_bytes) {
            ++v9x_d3d_fetch_resident_why[2];
            return 0;
        }
        at = (DWORD)((const BYTE *)draw->indices - indices);
        if (draw->first > (index_bytes - at) / size ||
            vertices > (index_bytes - at) / size - draw->first ||
            (draw->base >= 0l &&
             (DWORD)draw->base > (bytes - start) / stride)) {
            ++v9x_d3d_fetch_resident_why[3];
            return 0;
        }
        if (draw->base >= 0l) {
            start += (DWORD)draw->base * stride;
        } else {
            /* A negative base: index 0 names a vertex before the draw's
             * own, which its indices do not reach. The fetch starts there,
             * inside the span but maybe before this buffer. */
            back = (DWORD)(-(draw->base + 1l)) + 1ul;
            if (back > (offset + start) / stride) {
                ++v9x_d3d_fetch_resident_why[3];
                return 0;
            }
        }
        fetch->index_offset = index_offset + at + draw->first * size;
        fetch->index_32 = size == 4ul ? 1ul : 0ul;
        fetch->index_count = vertices;
        fetch->vertex_count = 1ul;
        v9x_d3d_fetch_resident_ids[v9x_d3d_fetch_resident_id_count++] =
            index_id;
    }
    if (bytes - start < stride) {
        ++v9x_d3d_fetch_resident_why[3];
        return 0;
    }
    fetch->vertex_offset = offset + start - back * stride;
    fetch->records = (bytes - start) / stride + back;
    fetch->vertices = 0;
    fetch->vertex_bytes = 0ul;
    fetch->indices = 0;
    fetch->primitive = draw->primitive;
    fetch->resident = 1ul;
    v9x_d3d_fetch_resident_ids[v9x_d3d_fetch_resident_id_count++] = id;
    return 1;
}

/* 1 drawn in place, 0 to be drawn the CPU way, or
 * V9X_D3D_PS9_FETCH_TOO_LARGE. */
static int v9x_d3d_ps9_fetch(const V9X_D3D_ENGINE_OPS *ops,
                             V9X_D3D_CONTEXT *context,
                             const V9X_DP2_DRAW *draw)
{
    V9X_D3D_PS9_BATCH *batch = &v9x_d3d_ps9_batch;
    V9X_R3D_RECT viewport;
    V9X_VP_FETCH_DRAW split;
    V9X_D3D_FETCH9 fetch;
    DWORD stride = draw->vertex_stride;
    v9x_u32 status;
    int drawn;

    /* Flat shading copies a colour per triangle, which vertices read where
     * they are cannot carry: the CPU way (v9x_d3d_ps9_add). */
    if (ops->draw_shader9_fetch == 0 ||
        context->shade_mode == V9X_D3DSHADE_FLAT) {
        return 0;
    }
    if (batch->table_fog) {
        ++v9x_d3d_fetch_why[V9X_D3D_FETCH_WHY_FOG];
        return 0;
    }
    if (v9x_d3d_viewport_rect(context, &viewport) != 0) {
        ++v9x_d3d_fetch_why[V9X_D3D_FETCH_WHY_VIEWPORT];
        return 0;
    }
    if (v9x_vp_wide9_plan(batch->layout, batch->sets, &fetch.plan) !=
        V9X_VP_OK) {
        ++v9x_d3d_fetch_why[V9X_D3D_FETCH_WHY_PLAN];
        ++v9x_d3d_fetch_declined;
        return 0;
    }
    /* Vertices and indices in buffers the driver placed: read where they
     * are, with no range, rebase or copy (v9x_d3d_ps9_fetch_resident). */
    if (v9x_d3d_ps9_fetch_resident(context, draw, &fetch)) {
        split.triangles = draw->count;
    } else {
        v9x_d3d_ddi8_cpu_reads(context, draw);
        status = v9x_vp_fetch_draw(draw, v9x_d3d_fetch_indices,
                                   V9X_D3D_FETCH_INDICES, &split);
        if (status != V9X_VP_OK) {
            ++v9x_d3d_fetch_why[V9X_D3D_FETCH_WHY_SPLIT];
            /* A triangle draw past the index room or a 16-bit span:
             * smaller pieces may fit. */
            if (status == V9X_VP_UNSUPPORTED &&
                (draw->primitive == V9X_D3DPT_TRIANGLELIST ||
                 draw->primitive == V9X_D3DPT_TRIANGLESTRIP)) {
                return V9X_D3D_PS9_FETCH_TOO_LARGE;
            }
            ++v9x_d3d_fetch_declined;
            return 0;
        }
        fetch.vertices = draw->vertices + split.first * stride;
        fetch.vertex_count = split.vertices;
        fetch.vertex_bytes = split.vertices * stride;
        fetch.indices = split.index_count != 0ul ? v9x_d3d_fetch_indices
                                                 : 0;
        fetch.index_count = split.index_count;
        fetch.primitive = split.primitive;
    }
    fetch.plan.stride = stride;
    /* The depth cut on the GPU: the CPU used to read every vertex's z
     * here, and draw a draw that left [0, 1] itself (docs\decisions\
     * 2026-12-21-gcn-3dmark03-where-the-frame-goes.md). */
    fetch.z_clip = v9x_d3d_depth_clipped(context) ? 1ul : 0ul;
    fetch.cull = batch->cull;

    v9x_d3d_flip_guard(ops, batch->draw.target.offset);
    drawn = ops->draw_shader9_fetch(&batch->draw, &batch->shader, &fetch);
    if (drawn < 0) {
        ++v9x_d3d_fetch_why[V9X_D3D_FETCH_WHY_ENGINE];
        if ((DWORD)(-drawn) <= V9X_D3D_FETCH_ENGINE_WHYS) {
            ++v9x_d3d_fetch_engine_why[(DWORD)(-drawn) - 1ul];
        }
        if (drawn == V9X_D3D_FETCH_TOO_LARGE) {
            if (v9x_d3d_fetch_too_large_bytes == 0ul ||
                fetch.vertex_bytes < v9x_d3d_fetch_too_large_bytes) {
                v9x_d3d_fetch_too_large_bytes = fetch.vertex_bytes;
            }
            return V9X_D3D_PS9_FETCH_TOO_LARGE;
        }
        ++v9x_d3d_fetch_declined;
        return 0;
    }
    if (drawn != 0) {
        ++v9x_d3d_fetch_drawn;
        if (fetch.vertex_bytes > v9x_d3d_fetch_most_bytes) {
            v9x_d3d_fetch_most_bytes = fetch.vertex_bytes;
        }
        v9x_d3d_ps9_state(context)->triangles += split.triangles;
        /* Its buffers are read until the stamp asked now passes. */
        if (fetch.resident != 0ul) {
            DWORD stamp = v9x_d3d_vbres_stamp();
            DWORD n;

            for (n = 0ul; n < v9x_d3d_fetch_resident_id_count; ++n) {
                v9x_d3d_vbres_used(v9x_d3d_fetch_resident_ids[n], stamp);
            }
            ++v9x_d3d_fetch_resident;
        }
    } else {
        ++v9x_d3d_ps9_state(context)->dropped;
    }
    return 1;
}

/* Halvings of a draw too large for one go: 64 pieces at most. */
#define V9X_D3D_PS9_PIECE_DEPTH 6u

/*
 * A shader draw: in place where the engine takes it, else each corner on
 * the CPU through sink, as before; result counts it. A list or strip too
 * large for one go (more vertex bytes than the arena's largest allocation,
 * more indices than the fetch's room, a span past 16-bit indices) is
 * halved, and each half offered again, so a large mesh goes in place in
 * pieces instead of every vertex being converted on the CPU: 30,319 such
 * draws in one 3DMark03 run on the t630, all past the 256 KiB copy, were
 * about 12 % of a shader test (docs\decisions\2026-12-21-gcn-3dmark03-
 * where-the-frame-goes.md). Each piece's indices give its own vertex range,
 * which in a mesh is a small part of the whole. A strip is cut at an even
 * triangle, so each piece's first triangle keeps its winding; a fan is
 * not cut. Pieces go in draw order; one the engine declines for another
 * reason is drawn the CPU way and flushed before the next.
 */
static v9x_u32 v9x_d3d_ps9_pieces(const V9X_D3D_ENGINE_OPS *ops,
                                  V9X_D3D_CONTEXT *context,
                                  const V9X_DP2_DRAW *draw,
                                  const V9X_DP2_SINK *sink,
                                  V9X_DP2_RESULT *result, v9x_u32 depth)
{
    V9X_DP2_DRAW half;
    v9x_u32 first;
    v9x_u32 status;
    int fetched = v9x_d3d_ps9_fetch(ops, context, draw);

    if (fetched == 1) {
        result->triangles += draw->count;
        return V9X_DP2_OK;
    }
    if (fetched == V9X_D3D_PS9_FETCH_TOO_LARGE &&
        depth < V9X_D3D_PS9_PIECE_DEPTH && draw->count >= 2ul) {
        first = draw->count / 2ul;
        if (draw->primitive == V9X_D3DPT_TRIANGLESTRIP) {
            first &= ~1ul;
        }
        if (first != 0ul) {
            half = *draw;
            half.count = first;
            status = v9x_d3d_ps9_pieces(ops, context, &half, sink, result,
                                        depth + 1u);
            if (status != V9X_DP2_OK) {
                return status;
            }
            half = *draw;
            half.first = draw->first +
                         (draw->primitive == V9X_D3DPT_TRIANGLELIST
                              ? 3ul * first : first);
            half.count = draw->count - first;
            return v9x_d3d_ps9_pieces(ops, context, &half, sink, result,
                                      depth + 1u);
        }
    }
    if (fetched == V9X_D3D_PS9_FETCH_TOO_LARGE) {
        ++v9x_d3d_fetch_declined;
    }
    v9x_d3d_ddi8_cpu_reads(context, draw);
    status = v9x_dp2_draw(draw, sink, result);
    v9x_d3d_ps9_flush();
    return status;
}

/*
 * The CPU path's draw (d3d_tnl_cpu.h, 2026-12-18): object-space triangles
 * as the walker hands them, each corner transformed once while it stays in
 * a small cache keyed by its address, clipped, and handed on as the
 * runtime's own pre-transformed vertices would be - to the pixel shader
 * batch, or to the fixed-function sink - V9X_D3D_CPU_TRIANGLES at a time.
 * Static, like the list builder's staging: no HAL callback re-enters.
 */
#define V9X_D3D_CPU_TRIANGLES 64ul
#define V9X_D3D_CPU_CACHE     64ul

typedef struct v9x_d3d_cpu_run {
    V9X_D3D_TNL_CPU cpu;
    const V9X_DP2_SINK *target;
    const V9X_D3D_CONTEXT *context;
    int sized;          /* points take their size (v9x_d3d_points_sized) */
    DWORD stride;
    DWORD emit;         /* a written vertex's bytes: V9X_D3D_TNL_CPU_STRIDE,
                         * _STRIDE9 under a DirectX 9 pixel shader */
    DWORD triangles;
    const v9x_u8 *cache_source[V9X_D3D_CPU_CACHE];
    V9X_D3D_TNL_CPU_VERTEX cache[V9X_D3D_CPU_CACHE];
} V9X_D3D_CPU_RUN;

static V9X_D3D_CPU_RUN v9x_d3d_cpu_run;
/* The vertex shader a CPU-path draw runs (v9x_d3d_ddi8_draw), null for
 * fixed function, and stream 0's memory as the walker steps it. */
static const V9X_VS11_PROGRAM *v9x_d3d_vs_draw_program;
static const v9x_u8 *v9x_d3d_vs_draw_base;
static V9X_D3D_VS_CONSTANTS v9x_d3d_vs_draw_constants;
static v9x_u8 v9x_d3d_cpu_staging[V9X_D3D_CPU_TRIANGLES * 3ul *
                                  V9X_D3D_TNL_CPU_STRIDE9];
static void v9x_d3d_cpu_flush(V9X_D3D_CPU_RUN *run)
{
    if (run->triangles != 0ul) {
        v9x_d3d_cpu_emitting = 1;
        run->target->list(run->target->user, v9x_d3d_cpu_staging,
                          run->triangles);
        v9x_d3d_cpu_emitting = 0;
        v9x_d3d_cpu_out += run->triangles;
        run->triangles = 0ul;
    }
}

static void v9x_d3d_cpu_corner(V9X_D3D_CPU_RUN *run, const v9x_u8 *source,
                               V9X_D3D_TNL_CPU_VERTEX *out)
{
    DWORD slot = ((DWORD)source / run->stride) % V9X_D3D_CPU_CACHE;

    if (run->cache_source[slot] != source) {
        v9x_d3d_tnl_cpu_vertex(&run->cpu, source, &run->cache[slot]);
        run->cache_source[slot] = source;
    }
    *out = run->cache[slot];
}

static void v9x_d3d_cpu_triangle(void *opaque, const v9x_u8 *a,
                                 const v9x_u8 *b, const v9x_u8 *c)
{
    V9X_D3D_CPU_RUN *run = (V9X_D3D_CPU_RUN *)opaque;
    V9X_D3D_TNL_CPU_VERTEX corner[3];
    static V9X_D3D_TNL_CPU_VERTEX polygon[V9X_D3D_TNL_CPU_CLIP_MAX];
    DWORD count;
    DWORD i;

    ++v9x_d3d_cpu_in;
    v9x_d3d_cpu_corner(run, a, &corner[0]);
    v9x_d3d_cpu_corner(run, b, &corner[1]);
    v9x_d3d_cpu_corner(run, c, &corner[2]);
    count = v9x_d3d_tnl_cpu_clip(&run->cpu, &corner[0], &corner[1], &corner[2],
                                 polygon);
    /* The polygon as a fan from its first corner, which keeps the
     * winding the cull reads. */
    for (i = 1ul; i + 1ul < count; ++i) {
        v9x_u8 *out;

        if (run->triangles == V9X_D3D_CPU_TRIANGLES) {
            v9x_d3d_cpu_flush(run);
        }
        out = v9x_d3d_cpu_staging +
              run->triangles * 3ul * run->emit;
        v9x_d3d_tnl_cpu_emit(&run->cpu, &polygon[0], out);
        v9x_d3d_tnl_cpu_emit(&run->cpu, &polygon[i], out + run->emit);
        v9x_d3d_tnl_cpu_emit(&run->cpu, &polygon[i + 1ul],
                             out + 2ul * run->emit);
        ++run->triangles;
    }
}

/* A point or a line, after the triangles staged before it. */
static void v9x_d3d_cpu_point(void *opaque, const v9x_u8 *v)
{
    V9X_D3D_CPU_RUN *run = (V9X_D3D_CPU_RUN *)opaque;
    V9X_D3D_TNL_CPU_VERTEX corner;
    static v9x_u8 out[V9X_D3D_TNL_CPU_STRIDE9];

    if (!run->sized) {
        v9x_d3d_cpu_flush(run);
    }
    v9x_d3d_cpu_corner(run, v, &corner);
    if (!v9x_d3d_tnl_cpu_point_in(&run->cpu, &corner)) {
        return;
    }
    v9x_d3d_tnl_cpu_emit(&run->cpu, &corner, out);
    if (run->sized) {
        /*
         * A sized point straight into the staged triangles, two a point:
         * its square around the centre, the sprite's coordinates (0, 0) to
         * (1, 1) in every set under POINTSPRITEENABLE, turned round where
         * the cull would remove it. Through the draw path's own point
         * callback a point at a time, 3DMark 2001 SE's Point Sprites test
         * fell from 13.8 to 1.2 MSprites/s (2026-12-18).
         */
        /*
         * The corners a dword at a time, and the cull asked once a point:
         * both triangles wind alike (2026-12-18; byte copies and a cull
         * test per triangle were a quarter of the Point Sprites test).
         */
        static const float du[4] = { -0.5f, 0.5f, -0.5f, 0.5f };
        static const float dv[4] = { -0.5f, -0.5f, 0.5f, 0.5f };
        static const v9x_u8 order[2][2][3] = {
            { { 0u, 1u, 2u }, { 1u, 3u, 2u } },
            { { 0u, 2u, 1u }, { 1u, 2u, 3u } }
        };
        const v9x_u32 *from = (const v9x_u32 *)out;
        float side = corner.psize;
        float cx = ((const float *)out)[0];
        float cy = ((const float *)out)[1];
        int sprite = run->context->point_sprite != 0ul;
        int flip;
        DWORD t;

        if (side > V9X_D3D_CAPS9_MAX_POINT_SIZE) {
            side = V9X_D3D_CAPS9_MAX_POINT_SIZE;
        }
        if (!(side > 0.0f)) {
            side = 1.0f;
        }
        if (run->triangles + 2ul > V9X_D3D_CPU_TRIANGLES) {
            v9x_d3d_cpu_flush(run);
        }
        flip = 0;
        t = 0ul;
        while (t < 2ul) {
            v9x_u8 *tri = v9x_d3d_cpu_staging +
                          run->triangles * 3ul * run->emit;
            DWORD c;

            for (c = 0ul; c < 3ul; ++c) {
                v9x_u32 *vtx = (v9x_u32 *)(tri + c * run->emit);
                float *f = (float *)vtx;
                DWORD k = order[flip][t][c];
                DWORD w;

                for (w = 0ul; w < run->emit / 4ul; ++w) {
                    vtx[w] = from[w];
                }
                f[0] = cx + du[k] * side;
                f[1] = cy + dv[k] * side;
                if (sprite) {
                    DWORD set;

                    for (set = 0ul; set < run->cpu.sets; ++set) {
                        f[7ul + set * 4ul] = du[k] + 0.5f;
                        f[8ul + set * 4ul] = dv[k] + 0.5f;
                    }
                }
            }
            if (t == 0ul && !flip &&
                v9x_d3d_triangle_culled(run->context,
                                        (const V9X_D3DTLVERTEX *)tri)) {
                /* Turned round: this triangle again the other way. */
                flip = 1;
                continue;
            }
            ++run->triangles;
            ++t;
        }
        return;
    }
    run->target->point(run->target->user, out);
}

static void v9x_d3d_cpu_line(void *opaque, const v9x_u8 *a, const v9x_u8 *b)
{
    V9X_D3D_CPU_RUN *run = (V9X_D3D_CPU_RUN *)opaque;
    V9X_D3D_TNL_CPU_VERTEX corner[2];
    V9X_D3D_TNL_CPU_VERTEX ends[2];
    static v9x_u8 out[2ul * V9X_D3D_TNL_CPU_STRIDE9];

    v9x_d3d_cpu_flush(run);
    v9x_d3d_cpu_corner(run, a, &corner[0]);
    v9x_d3d_cpu_corner(run, b, &corner[1]);
    if (!v9x_d3d_tnl_cpu_clip_line(&run->cpu, &corner[0], &corner[1], ends)) {
        return;
    }
    v9x_d3d_tnl_cpu_emit(&run->cpu, &ends[0], out);
    v9x_d3d_tnl_cpu_emit(&run->cpu, &ends[1], out + run->emit);
    run->target->line(run->target->user, out, out + run->emit);
}

static void v9x_d3d_cpu_list(void *opaque, const v9x_u8 *first,
                             v9x_u32 triangles)
{
    V9X_D3D_CPU_RUN *run = (V9X_D3D_CPU_RUN *)opaque;
    DWORD stride = run->stride;

    for (; triangles != 0ul; --triangles, first += 3ul * stride) {
        v9x_d3d_cpu_triangle(opaque, first, first + stride,
                             first + 2ul * stride);
    }
}

static void v9x_d3d_cpu_fan(void *opaque, const v9x_u8 *first,
                            v9x_u32 vertices)
{
    V9X_D3D_CPU_RUN *run = (V9X_D3D_CPU_RUN *)opaque;
    DWORD stride = run->stride;
    v9x_u32 i;

    for (i = 1ul; i + 1ul < vertices; ++i) {
        v9x_d3d_cpu_triangle(opaque, first, first + i * stride,
                             first + (i + 1ul) * stride);
    }
}

/*
 * A DDI 8 triangle draw of object-space vertices under a PS 1.x shader on
 * the vertex stage (ops->draw_shader_tnl, 2026-12-18): compacted chunks
 * (v9x_d3d_tnl_compact_draw) under the T&L key made wide - sets 2 and 3
 * passed as they lie, no divide, the shader's kernel dividing a projected
 * stage. 0, nothing drawn, for what the vertex stage does not do here:
 * blending, user clip planes, sets 2 or 3 generated or transformed, a
 * draw the walker would refuse; the CPU path takes those.
 */
static int v9x_d3d_ps_tnl_draw(V9X_D3D_DP2_USER *user,
                               const V9X_D3D_ENGINE_OPS *ops,
                               const V9X_D3D_PS_SHADER *shader,
                               const V9X_DP2_FVF *layout,
                               const V9X_D3D_TNL_LAYOUT *tnl_layout,
                               const V9X_DP2_DRAW *draw)
{
    V9X_D3D_CONTEXT *context = user->context;
    V9X_D3D_TNL_BLOCK *block = (V9X_D3D_TNL_BLOCK *)context->tnl;
    const V9X_D3D_TNL_STATE *state;
    const v9x_u16 *words = 0;
    const v9x_u8 *p0;
    V9X_DP2_SINK unused;
    DWORD n = draw->count;
    DWORD span;
    DWORD stride = tnl_layout->stride;
    DWORD k;
    long range_lo = 0l;
    long range_hi = 0l;

    if (ops == 0 || ops->draw_shader_tnl == 0 || block == 0 || n == 0ul ||
        draw->vertex_stride != stride) {
        V9X_D3D_PST_NO(1);
    }
    state = &block->state;
    if (v9x_d3d_tnl_blends(state, tnl_layout) ||
        v9x_d3d_tnl_clips(state)) {
        V9X_D3D_PST_NO(2);
    }
    for (k = 2ul; k < 4ul; ++k) {
        if ((state->texcoord_index[k] >> 16) > V9X_R3D_TNL_GEN_REFLECTION) {
            V9X_D3D_PST_NO(3);
        }
    }
    if (draw->primitive == V9X_D3DPT_TRIANGLELIST) {
        span = n * 3ul;
    } else if (draw->primitive == V9X_D3DPT_TRIANGLESTRIP ||
               draw->primitive == V9X_D3DPT_TRIANGLEFAN) {
        span = n + 2ul;
    } else {
        V9X_D3D_PST_NO(4);
    }
    if (draw->indices == 0) {
        if (draw->first > draw->vertex_count ||
            span > draw->vertex_count - draw->first || span > 65536ul) {
            V9X_D3D_PST_NO(5);
        }
        p0 = draw->vertices + draw->first * stride;
    } else {
        if (draw->index_bytes != 2ul || draw->base < 0l ||
            draw->first > draw->index_count ||
            span > draw->index_count - draw->first ||
            (DWORD)draw->base >= draw->vertex_count ||
            ((DWORD)(draw->indices + draw->first * 2ul) & 1ul) != 0ul) {
            V9X_D3D_PST_NO(6);
        }
        words = (const v9x_u16 *)(draw->indices + draw->first * 2ul);
        /* One pass for the range, kept for the chunks below (it was two:
         * the largest here, then the range). */
        v9x_d3d_u16_range(words, span, &range_lo, &range_hi);
        if ((DWORD)range_hi >= draw->vertex_count - (DWORD)draw->base) {
            V9X_D3D_PST_NO(7);
        }
        p0 = draw->vertices + (DWORD)draw->base * stride;
    }

    v9x_d3d_dp2_draw_run();
    /* The key and constants as fvf_send keeps them; the wide key from
     * the key. */
    if (!block->key_valid || block->key_serial != block->state_serial ||
        !v9x_d3d_tnl_same_layout(&block->key_layout, tnl_layout)) {
        v9x_d3d_tnl_key(&block->state, tnl_layout, &block->key,
                        &block->constants);
        block->key_valid = 1;
        block->key_serial = block->state_serial;
        block->key_layout = *tnl_layout;
        if (++v9x_d3d_tnl_constants_serial == 0ul) {
            v9x_d3d_tnl_constants_serial = 1ul;
        }
        block->constants_serial = v9x_d3d_tnl_constants_serial;
    }
    v9x_d3d_compact_key = block->key;
    (void)v9x_d3d_tnl_wide(state, &v9x_d3d_compact_key);

    v9x_d3d_ps_begin(ops, context, shader, layout, user->sink, &unused);
    v9x_d3d_compact_draw_state = &v9x_d3d_ps_batch.draw;
    v9x_d3d_compact_shader = &v9x_d3d_ps_batch.shader;
    v9x_d3d_compact_drawn = 0ul;
    v9x_d3d_compact_declined = 0ul;
    {
        long lo = 0l;
        long hi = (long)span - 1l;
        DWORD vb_base;
        DWORD vb_size;

        if (words != 0) {
            lo = range_lo;
            hi = range_hi;
        }
        if (ops->vertex_resident != 0 && hi - lo < 65535l &&
            ops->vertex_resident((DWORD)(p0 + lo * (long)stride),
                                 (DWORD)(hi - lo + 1l) * stride, &vb_base,
                                 &vb_size)) {
            /* Vertices in a buffer the GPU holds: the draw's own indices,
             * rebased, in chunks; nothing gathered or copied. */
            const v9x_u8 *base = p0 + lo * (long)stride;
            DWORD vertices = (DWORD)(hi - lo + 1l);
            DWORD count = 0ul;

            v9x_d3d_ps_tnl_direct = 1;
            /* A list's indices rebased in one loop, chunk by chunk. */
            for (k = 0ul; words != 0 &&
                          draw->primitive == V9X_D3DPT_TRIANGLELIST &&
                          k < n * 3ul;) {
                DWORD take = n * 3ul - k;
                DWORD i;

                if (take > V9X_D3D_TNL_COMPACT_INDICES) {
                    take = V9X_D3D_TNL_COMPACT_INDICES -
                           V9X_D3D_TNL_COMPACT_INDICES % 3ul;
                }
                for (i = 0ul; i < take; ++i) {
                    v9x_d3d_tnl_compact_list[i] =
                        (v9x_u16)((long)words[k + i] - lo);
                }
                v9x_d3d_ps_tnl_send(user, block, tnl_layout, base, vertices,
                                    take);
                k += take;
            }
            for (k = 0ul; (words == 0 ||
                           draw->primitive != V9X_D3DPT_TRIANGLELIST) &&
                          k < n; ++k) {
                long corner[3];

                if (count + 3ul > V9X_D3D_TNL_COMPACT_INDICES) {
                    v9x_d3d_ps_tnl_send(user, block, tnl_layout, base,
                                        vertices, count);
                    count = 0ul;
                }
                v9x_d3d_tnl_corners(draw->primitive, words, k, &corner[0],
                                    &corner[1], &corner[2]);
                v9x_d3d_tnl_compact_list[count++] = (v9x_u16)(corner[0] - lo);
                v9x_d3d_tnl_compact_list[count++] = (v9x_u16)(corner[1] - lo);
                v9x_d3d_tnl_compact_list[count++] = (v9x_u16)(corner[2] - lo);
            }
            if (count != 0ul) {
                v9x_d3d_ps_tnl_send(user, block, tnl_layout, base, vertices,
                                    count);
            }
            v9x_d3d_ps_tnl_direct = 0;
        } else {
            v9x_d3d_tnl_compact_draw(user, block, tnl_layout, 0,
                                     draw->primitive, words, p0, 0ul, n);
        }
    }
    v9x_d3d_compact_shader = 0;
    v9x_d3d_compact_draw_state = 0;
    V9X_D3D_PST_SEEN(v9x_d3d_compact_declined != 0ul ? 30ul : 31ul,
                     draw->primitive);
    return v9x_d3d_compact_drawn != 0ul || v9x_d3d_compact_declined == 0ul;
}

/*
 * A DDI 8 draw of object-space vertices (`tnl_layout`, the stream's
 * stride) on the CPU, under the context's T&L state now. `layout` is
 * V9X_D3D_TNL_CPU_FVF's; `shader` the program the stages or the
 * application bound, or null for the fixed-function stages; `shader9` a
 * DirectX 9 pixel shader instead, `layout` then V9X_D3D_TNL_CPU_FVF9's. Each stage
 * samples set s of what is written, so the stages' coordinate indices are
 * s while it draws; what was gathered before is drawn first, and what this
 * draw gathered before they are put back.
 */
static v9x_u32 v9x_d3d_cpu_draw(V9X_D3D_DP2_USER *user,
                                const V9X_D3D_ENGINE_OPS *ops,
                                const V9X_D3D_PS_SHADER *shader,
                                const V9X_D3D_PS9_SHADER *shader9,
                                const V9X_DP2_FVF *layout,
                                const V9X_D3D_TNL_LAYOUT *tnl_layout,
                                const V9X_DP2_DRAW *draw,
                                V9X_DP2_RESULT *result)
{
    V9X_D3D_CONTEXT *context = user->context;
    V9X_D3D_TNL_BLOCK *block = (V9X_D3D_TNL_BLOCK *)context->tnl;
    V9X_D3D_CPU_RUN *run = &v9x_d3d_cpu_run;
    const V9X_DP2_FVF *saved_fvf;
    const V9X_DP2_FVF *saved_layout = user->layout;
    const V9X_D3D_TNL_LAYOUT *saved_tnl = user->tnl_layout;
    DWORD saved_set0 = context->stage_texcoord;
    DWORD saved_set1 = context->stage1_texcoord;
    DWORD saved_ps[V9X_D3D_TNL_CPU_SETS];
    V9X_DP2_SINK target;
    V9X_DP2_SINK sink;
    v9x_u32 status;
    DWORD s;

    V9X_D3D_PST_SEEN(40ul + (shader != 0 ? 1ul : 0ul), draw->primitive);
    if (shader != 0 && v9x_d3d_vs_draw_program == 0 &&
        v9x_d3d_ps_tnl_draw(user, ops, shader, layout, tnl_layout, draw)) {
        ++v9x_d3d_ps_tnl_draws;
        result->triangles += draw->count;
        return V9X_DP2_OK;
    }
    saved_fvf = user->fvf;
    v9x_d3d_dp2_draw_run();
    if (v9x_d3d_vs_draw_program != 0) {
        const V9X_D3D_VS_STATE *vs = v9x_d3d_vs_state(context);
        const v9x_u8 *bases[V9X_VS11_STREAMS];
        v9x_u32 strides[V9X_VS11_STREAMS];
        DWORD bytes;

        for (s = 0ul; s < V9X_VS11_STREAMS; ++s) {
            bases[s] = 0;
            strides[s] = vs->stride[s];
            if (s != 0ul && vs->stream[s] != 0ul &&
                (v9x_d3d_vs_draw_program->streams >> s) & 1ul) {
                bases[s] = v9x_d3d_ddi8_buffer(context, vs->stream[s],
                                               V9X_D3D_PROBE_STREAM, &bytes);
                if (bases[s] != 0) {
                    bases[s] = vs->offset[s] < bytes
                                   ? bases[s] + vs->offset[s] : 0;
                }
            }
        }
        bases[0] = v9x_d3d_vs_draw_base;
        strides[0] = tnl_layout->stride;
        if (block->state.viewport_set != 0ul) {
            v9x_d3d_tnl_cpu_setup_vs(
                &run->cpu, &block->state, v9x_d3d_vs_draw_program,
                v9x_d3d_vs_draw_constants, bases, strides,
                (float)(long)block->state.viewport[0],
                (float)(long)block->state.viewport[1],
                (float)(long)block->state.viewport[2],
                (float)(long)block->state.viewport[3]);
        } else {
            v9x_d3d_tnl_cpu_setup_vs(
                &run->cpu, &block->state, v9x_d3d_vs_draw_program,
                v9x_d3d_vs_draw_constants, bases, strides, 0.0f, 0.0f,
                (float)(long)context->width, (float)(long)context->height);
        }
    } else if (block->state.viewport_set != 0ul) {
        v9x_d3d_tnl_cpu_setup(&run->cpu, &block->state, tnl_layout,
                              (float)(long)block->state.viewport[0],
                              (float)(long)block->state.viewport[1],
                              (float)(long)block->state.viewport[2],
                              (float)(long)block->state.viewport[3]);
    } else {
        v9x_d3d_tnl_cpu_setup(&run->cpu, &block->state, tnl_layout, 0.0f,
                              0.0f, (float)(long)context->width,
                              (float)(long)context->height);
    }
    run->emit = V9X_D3D_TNL_CPU_STRIDE;
    if (shader9 != 0) {
        run->cpu.sets = V9X_D3D_TNL_CPU_SETS9;
        run->emit = V9X_D3D_TNL_CPU_STRIDE9;
    }
    run->stride = tnl_layout->stride;
    run->triangles = 0ul;
    run->context = context;
    run->sized = v9x_d3d_points_sized(context);
    for (s = 0ul; s < V9X_D3D_CPU_CACHE; ++s) {
        run->cache_source[s] = 0;
    }
    ++v9x_d3d_cpu_draws;

    context->stage_texcoord = 0ul;
    context->stage1_texcoord = 1ul;
    for (s = 0ul; s < V9X_D3D_TNL_CPU_SETS; ++s) {
        saved_ps[s] = context->ddi8_ps_stage[s].texcoord;
        context->ddi8_ps_stage[s].texcoord = s;
    }
    if (shader9 != 0) {
        v9x_d3d_ps9_begin(ops, context, shader9, layout, user->sink,
                          &target);
        /* Set s is stage s's already. */
        for (s = 0ul; s < V9X_D3D_PS9_TEXCOORDS; ++s) {
            v9x_d3d_ps9_batch.sets[s] = s;
        }
    } else if (shader != 0) {
        v9x_d3d_ps_begin(ops, context, shader, layout, user->sink, &target);
    } else {
        user->fvf = layout;
        user->layout = layout;
        user->tnl_layout = 0;
        target = *user->sink;
    }
    run->target = &target;
    sink = target;
    sink.user = run;
    sink.list = v9x_d3d_cpu_list;
    sink.fan = v9x_d3d_cpu_fan;
    sink.triangle = v9x_d3d_cpu_triangle;
    /* Points and lines where the draw path has them. */
    sink.point = target.point != 0 ? v9x_d3d_cpu_point : 0;
    sink.line = target.line != 0 ? v9x_d3d_cpu_line : 0;
    sink.record = 0;
    sink.indexed_list = 0;
    status = v9x_dp2_draw(draw, &sink, result);
    v9x_d3d_cpu_flush(run);
    if (shader9 != 0) {
        v9x_d3d_ps9_flush();
    } else if (shader != 0) {
        v9x_d3d_ps_flush();
    } else {
        v9x_d3d_dp2_draw_run();
    }

    user->fvf = saved_fvf;
    user->layout = saved_layout;
    user->tnl_layout = saved_tnl;
    context->stage_texcoord = saved_set0;
    context->stage1_texcoord = saved_set1;
    for (s = 0ul; s < V9X_D3D_TNL_CPU_SETS; ++s) {
        context->ddi8_ps_stage[s].texcoord = saved_ps[s];
    }
    return status;
}

/*
 * Object-space point lists on the vertex stage (2026-12-18): each point's
 * width from the kernel (V9X_R3D_TNL_POINT_SIZE: the vertex's PSIZE or
 * POINTSIZE, scaled under POINTSCALEENABLE, clamped), drawn as the
 * hardware's square points with POINTSPRITEENABLE's coordinates. Through
 * the CPU path every point was transformed, made two triangles and
 * clipped there: 1.1 MSprites/s on 3DMark 2001 SE's Point Sprites test.
 * Chunks of consecutive points, or of indexed points whose range fits; 0
 * for a draw it leaves to the CPU path, which nothing of has been drawn.
 */
#define V9X_D3D_POINT_CHUNK 4096ul

static v9x_u16 v9x_d3d_point_indices[V9X_D3D_POINT_CHUNK];

static int v9x_d3d_tnl_point_draw(V9X_D3D_DP2_USER *user,
                                  const V9X_DP2_DRAW *draw,
                                  const V9X_D3D_TNL_LAYOUT *layout)
{
    static V9X_R3D_TNL_KEY key;
    static V9X_R3D_TNL_CONSTANTS constants;
    V9X_D3D_CONTEXT *context = user->context;
    V9X_D3D_TNL_BLOCK *block = (V9X_D3D_TNL_BLOCK *)context->tnl;
    const V9X_D3D_ENGINE_OPS *ops = user->ops;
    DWORD stride = layout->stride;
    DWORD n = draw->count;
    DWORD cap;
    DWORD k;
    float height;
    int sized = v9x_d3d_points_sized(context);
    int two;

    if (ops == 0 || ops->draw_tnl_fvf == 0 || block == 0 || n == 0ul ||
        context->pid != GetCurrentProcessId() ||
        draw->vertex_stride != stride || stride == 0ul ||
        v9x_d3d_tnl_cpu_needed(user)) {
        return 0;
    }
    if (draw->indices == 0) {
        if (draw->first > draw->vertex_count ||
            n > draw->vertex_count - draw->first) {
            return 0;
        }
    } else if (draw->index_bytes != 2ul || draw->base < 0l ||
               draw->first > draw->index_count ||
               n > draw->index_count - draw->first ||
               ((DWORD)(draw->indices + draw->first * 2ul) & 1ul) != 0ul) {
        return 0;
    }
    cap = V9X_D3D_TNL_RAW_BYTES / stride;
    if (cap > V9X_D3D_POINT_CHUNK) {
        cap = V9X_D3D_POINT_CHUNK;
    }
    if (cap == 0ul) {
        return 0;
    }

    v9x_d3d_dp2_settle(user);
    if (user->run->pending != 0ul) {
        v9x_d3d_dp2_draw_run();
    }
    v9x_d3d_tnl_flush(context);
    two = v9x_d3d_dp2_two(user);
    if (!block->key_valid || block->key_serial != block->state_serial ||
        !v9x_d3d_tnl_same_layout(&block->key_layout, layout)) {
        v9x_d3d_tnl_key(&block->state, layout, &block->key,
                        &block->constants);
        block->key_valid = 1;
        block->key_serial = block->state_serial;
        block->key_layout = *layout;
        if (++v9x_d3d_tnl_constants_serial == 0ul) {
            v9x_d3d_tnl_constants_serial = 1ul;
        }
        block->constants_serial = v9x_d3d_tnl_constants_serial;
    }
    key = block->key;
    constants = block->constants;
    key.flags |= V9X_R3D_TNL_POINT_SIZE;
    height = block->state.viewport_set != 0ul
                 ? (float)(long)block->state.viewport[3]
                 : (float)(long)context->height;
    if (sized) {
        float most = block->state.point_max;

        if (most > V9X_D3D_CAPS9_MAX_POINT_SIZE) {
            most = V9X_D3D_CAPS9_MAX_POINT_SIZE;
        }
        constants.point[0] = block->state.point_size;
        constants.point[1] = block->state.point_min;
        constants.point[2] = most;
        if (block->state.point_scale != 0ul) {
            key.flags |= V9X_R3D_TNL_POINT_SCALE;
        }
        if (layout->psize != V9X_D3D_TNL_ABSENT) {
            key.inputs |= V9X_R3D_TNL_IN_PSIZE;
        }
    } else {
        /* One pixel, as before sizes. */
        constants.point[0] = 1.0f;
        constants.point[1] = 1.0f;
        constants.point[2] = 1.0f;
    }
    constants.point[3] = height;
    constants.point_scale[0] = block->state.point_a;
    constants.point_scale[1] = block->state.point_b;
    constants.point_scale[2] = block->state.point_c;
    constants.point_scale[3] = 0.0f;
    v9x_d3d_point_psize = (key.inputs & V9X_R3D_TNL_IN_PSIZE) != 0ul
                              ? layout->psize : V9X_D3D_FVF_NONE;
    v9x_d3d_point_sprite = sized && context->point_sprite != 0ul ? 1ul : 0ul;
    v9x_d3d_point_key = &key;
    v9x_d3d_point_constants = &constants;

    for (k = 0ul; k < n;) {
        DWORD c = n - k < cap ? n - k : cap;
        const v9x_u8 *p0;
        DWORD high = c - 1ul;
        DWORD i;

        if (draw->indices == 0) {
            p0 = draw->vertices + (draw->first + k) * stride;
            for (i = 0ul; i < c; ++i) {
                v9x_d3d_point_indices[i] = (v9x_u16)i;
            }
        } else {
            const v9x_u16 *w = (const v9x_u16 *)(draw->indices +
                                                 (draw->first + k) * 2ul);
            long lo;
            long hi;

            v9x_d3d_u16_range(w, c, &lo, &hi);
            if ((DWORD)(hi - lo) >= cap ||
                (DWORD)hi >= draw->vertex_count - (DWORD)draw->base) {
                /* Too spread for a chunk: the rest on the CPU path. */
                break;
            }
            p0 = draw->vertices + ((DWORD)draw->base + (DWORD)lo) * stride;
            high = (DWORD)(hi - lo);
            for (i = 0ul; i < c; ++i) {
                v9x_d3d_point_indices[i] = (v9x_u16)((long)w[i] - lo);
            }
        }
        if (v9x_d3d_tnl_fvf_send(ops, context, block, layout, two, p0,
                                 v9x_d3d_point_indices, c, 0ul, high,
                                 0) < 0) {
            break;
        }
        k += c;
    }
    v9x_d3d_point_key = 0;
    v9x_d3d_point_constants = 0;
    if (k == 0ul) {
        return 0;
    }
    if (k < n) {
        ++block->undrawn;
    }
    return 1;
}

/*
 * A DDI 8 triangle draw under a vertex shader on the vertex stage
 * (ops->draw_vs11, 2026-12-19): the draw's triangles as a list of stream
 * 0's vertex numbers, V9X_D3D_VS_GPU_TRIANGLES at a time. The triangles
 * drawn; the rest (all of them when the engine declines the first) go to
 * the CPU path. A strip's odd triangles keep their winding as (k + 1, k,
 * k + 2). A point list without a pixel shader too (2026-12-20): one
 * vertex number a point, each the width the program's oPts or the
 * state's size gives, clamped as the CPU path's, a sprite under
 * POINTSPRITEENABLE.
 */
#define V9X_D3D_VS_GPU_TRIANGLES 2048ul

static v9x_u16 v9x_d3d_vs_gpu_indices[V9X_D3D_VS_GPU_TRIANGLES * 3ul];

/*
 * Why triangles under a vertex shader went to the CPU path (2026-12-21),
 * by where v9x_d3d_vs_gpu_draw stopped; in V9XPS.LOG at the context's end
 * (vs-why). 0 the engine or primitive, 1 a projected stage, 2 a stream
 * past 1, 3 stream 1's buffer, 4 table fog or a W-buffer, 5 the second
 * unit, 6 an index out of range, 7 one triangle too large, 8 on the
 * engine declined with v9x_d3d_vs_decline (d3d_internal.h; 10 up, 18
 * up, the T&L and vertex shader draws' own returns in turn); 16 a
 * point list under a pixel shader, 17 lines, 18 points with clip planes.
 * Written past V9XPS.LOG's line allowance: a run's last are the ones
 * that matter.
 */
#define V9X_D3D_VS_WHYS 128u

static DWORD v9x_d3d_vs_why[V9X_D3D_VS_WHYS];
DWORD v9x_d3d_vs_decline;

static void v9x_d3d_vs_why_log(void)
{
    extern DWORD v9x_d3d_hsw_joins[12];
    extern DWORD v9x_d3d_hsw_sends[24];
    DWORD i;

    /* The engine's batches since the last context's end, by where they
     * were sent, and why shared ones closed (d3d_hsw.c). */
    for (i = 0ul; i < 24ul; ++i) {
        if (v9x_d3d_hsw_sends[i] != 0ul) {
            v9x_d3d_log_line(V9X_D3D_PS_LOG, "hsw-sends", i, v9x_d3d_hsw_sends[i], 0ul, 0ul);
            v9x_d3d_hsw_sends[i] = 0ul;
        }
    }
    for (i = 0ul; i < 12ul; i += 4ul) {
        v9x_d3d_log_line(V9X_D3D_PS_LOG, "hsw-joins", v9x_d3d_hsw_joins[i],
                       v9x_d3d_hsw_joins[i + 1ul], v9x_d3d_hsw_joins[i + 2ul],
                       v9x_d3d_hsw_joins[i + 3ul]);
    }
    for (i = 0ul; i < 12ul; ++i) {
        v9x_d3d_hsw_joins[i] = 0ul;
    }
    {
        extern DWORD v9x_d3d_hsw_vs11_failed[5];

        if (v9x_d3d_hsw_vs11_failed[4] != 0ul) {
            v9x_d3d_log_line(V9X_D3D_PS_LOG, "vs-kernel-fail",
                             v9x_d3d_hsw_vs11_failed[0],
                             v9x_d3d_hsw_vs11_failed[1],
                             v9x_d3d_hsw_vs11_failed[2],
                             v9x_d3d_hsw_vs11_failed[3]);
            v9x_d3d_log_line(V9X_D3D_PS_LOG, "vs-kernel-fails",
                             v9x_d3d_hsw_vs11_failed[4], 0ul, 0ul, 0ul);
            v9x_d3d_hsw_vs11_failed[4] = 0ul;
        }
    }
    {
        extern DWORD v9x_d3d_hsw_stride_note[4];

        if (v9x_d3d_hsw_stride_note[3] != 0ul) {
            v9x_d3d_log_line(V9X_D3D_PS_LOG, "vs-stride",
                             v9x_d3d_hsw_stride_note[0],
                             v9x_d3d_hsw_stride_note[1],
                             v9x_d3d_hsw_stride_note[2],
                             v9x_d3d_hsw_stride_note[3]);
            v9x_d3d_hsw_stride_note[3] = 0ul;
        }
    }
    {
        extern DWORD v9x_d3d_hsw_state3_note[4];

        if (v9x_d3d_hsw_state3_note[3] != 0ul) {
            v9x_d3d_log_line(V9X_D3D_PS_LOG, "vs-state3",
                             v9x_d3d_hsw_state3_note[0],
                             v9x_d3d_hsw_state3_note[1],
                             v9x_d3d_hsw_state3_note[2],
                             v9x_d3d_hsw_state3_note[3]);
            v9x_d3d_hsw_state3_note[3] = 0ul;
        }
    }
    v9x_d3d_log_line(V9X_D3D_PS_LOG, "vs-table", v9x_d3d_vs_pairs,
                     v9x_d3d_vs_evictions, v9x_d3d_vs_selects, 0ul);
    v9x_d3d_vs_pairs = 0ul;
    v9x_d3d_vs_evictions = 0ul;
    v9x_d3d_vs_selects = 0ul;

    for (i = 0ul; i < V9X_D3D_VS_WHYS; ++i) {
        if (v9x_d3d_vs_why[i] != 0ul) {
            v9x_d3d_log_line(V9X_D3D_PS_LOG, "vs-why", i, v9x_d3d_vs_why[i], 0ul, 0ul);
            v9x_d3d_vs_why[i] = 0ul;
        }
    }
}

/* What a chunk's vertices and indices may take of an engine slot
 * (V9X_HSW_PIPE_VERTEX_BYTES less the draw's tail, and cache lines). */
#define V9X_D3D_VS_GPU_ROOM 55000ul

typedef struct v9x_d3d_vs_gpu_run {
    const V9X_D3D_ENGINE_OPS *ops;
    const V9X_R3D_DRAW *draw;
    const V9X_R3D_SHADER *shader;       /* PS 1.x, or null */
    const V9X_R3D_SHADER9 *shader9;     /* DirectX 9's instead, or null */
    V9X_R3D_TNL *tnl;
    V9X_D3D_FVF_SOURCE *source;
    V9X_D3D_VS11_DRAW *vs;
    const v9x_u8 *base;                 /* streams 0 and 1 at vertex 0 */
    const v9x_u8 *base1;
    DWORD per;                          /* corners a primitive: 3, 2 lines */
} V9X_D3D_VS_GPU_RUN;

static long v9x_d3d_vs_gpu_vertex[V9X_D3D_VS_GPU_TRIANGLES * 3ul];

/* The indices written, count of them, over `vertices` vertices from `low`
 * on: their range given, so the engine does not scan them again. */
static int v9x_d3d_vs_gpu_send(V9X_D3D_VS_GPU_RUN *run, long low,
                               DWORD vertices, DWORD count,
                               const v9x_u16 *gather)
{
    int drawn;

    run->source->vertices = run->base + low * (long)run->source->stride;
    run->source->gather = gather;
    run->source->index_low = 0ul;
    run->source->index_high = vertices - 1ul;
    if (run->base1 != 0) {
        run->vs->stream1 = run->base1 + low * (long)run->vs->stride1;
    }
    run->tnl->indices = v9x_d3d_vs_gpu_indices;
    run->tnl->index_count = count;
    v9x_d3d_vs_decline = 0ul;
    drawn = run->shader9 != 0
        ? run->ops->draw_vs11_shader9(run->draw, run->tnl, run->source,
                                      run->vs, run->shader9)
        : run->ops->draw_vs11(run->draw, run->tnl, run->source, run->vs,
                              run->shader);
    run->source->gather = 0;
    run->source->index_low = V9X_D3D_FVF_NONE;
    run->source->index_high = V9X_D3D_FVF_NONE;
    if (drawn <= 0) {
        DWORD why = v9x_d3d_vs_decline;

        v9x_d3d_vs_why[why < 8ul ? 8ul + why : why < 120ul ? why + 8ul : 127ul] +=
            count / run->per;
        return 0;
    }
    return 1;
}

/*
 * `triangles` triangles of v9x_d3d_vs_gpu_vertex from triangle `at` on:
 * their vertices as they lie where they fit an engine slot or are in a
 * buffer the GPU holds, else the ones they name gathered, as many
 * triangles at a time as fit. Numbered from their lowest vertex, so a
 * mesh deep in a shared buffer needs no more than sixteen bits. The
 * triangles drawn.
 */
static DWORD v9x_d3d_vs_gpu_chunk(V9X_D3D_VS_GPU_RUN *run, DWORD at,
                                  DWORD triangles)
{
    const long *vertex = v9x_d3d_vs_gpu_vertex + at * run->per;
    DWORD stride = run->source->stride;
    DWORD stride1 = run->base1 != 0 ? run->vs->stride1 : 0ul;
    DWORD corners = triangles * run->per;
    DWORD room = V9X_D3D_VS_GPU_ROOM;
    DWORD unused;
    DWORD span;
    DWORD sent = 0ul;
    DWORD count = 0ul;
    DWORD vertices = 0ul;
    DWORD i;
    DWORD c;
    long low = vertex[0];
    long high = vertex[0];

    for (i = 1ul; i < corners; ++i) {
        if (vertex[i] < low) {
            low = vertex[i];
        }
        if (vertex[i] > high) {
            high = vertex[i];
        }
    }
    span = (DWORD)(high - low) + 1ul;
    if (span > 65536ul) {
        /* Halves until each is near itself; an even count first. */
        DWORD half = (triangles / 2ul) & ~1ul;

        if (half == 0ul) {
            v9x_d3d_vs_why[7] += triangles;
            return 0ul;
        }
        sent = v9x_d3d_vs_gpu_chunk(run, at, half);
        return sent < half ? sent
                           : half + v9x_d3d_vs_gpu_chunk(run, at + half,
                                                         triangles - half);
    }
    if (span < 65536ul &&
        span * stride1 + corners * 2ul <= room &&
        (span * (stride + stride1) + corners * 2ul <= room ||
         (run->ops->vertex_resident != 0 &&
          run->ops->vertex_resident(
              (DWORD)(run->base + low * (long)stride), span * stride,
              &unused, &unused)))) {
        for (i = 0ul; i < corners; ++i) {
            v9x_d3d_vs_gpu_indices[i] = (v9x_u16)(vertex[i] - low);
        }
        return v9x_d3d_vs_gpu_send(run, low, span, corners, 0) ? triangles
                                                                : 0ul;
    }
    v9x_d3d_tnl_compact_next();
    for (i = 0ul; i < triangles; ++i) {
        /* Two triangles' room before each pair, so a strip's part ends
         * between pairs and the rest keeps its winding. */
        if ((i & 1ul) == 0ul && count != 0ul &&
            (vertices + 2ul * run->per) * (stride + stride1) +
                    (count + 2ul * run->per) * 2ul >
                room) {
            if (!v9x_d3d_vs_gpu_send(run, low, vertices, count,
                                     v9x_d3d_tnl_compact_gather)) {
                return sent;
            }
            sent = i;
            count = 0ul;
            vertices = 0ul;
            v9x_d3d_tnl_compact_next();
        }
        for (c = 0ul; c < run->per; ++c) {
            DWORD x = (DWORD)(vertex[i * run->per + c] - low);

            if (v9x_d3d_tnl_stamp[x] != v9x_d3d_tnl_generation) {
                v9x_d3d_tnl_stamp[x] = v9x_d3d_tnl_generation;
                v9x_d3d_tnl_remap[x] = (v9x_u16)vertices;
                v9x_d3d_tnl_compact_gather[vertices++] = (v9x_u16)x;
            }
            v9x_d3d_vs_gpu_indices[count++] = v9x_d3d_tnl_remap[x];
        }
    }
    return v9x_d3d_vs_gpu_send(run, low, vertices, count,
                               v9x_d3d_tnl_compact_gather)
               ? triangles : sent;
}

static DWORD v9x_d3d_vs_gpu_draw(V9X_D3D_DP2_USER *user,
                                 const V9X_D3D_ENGINE_OPS *ops,
                                 const V9X_VS11_PROGRAM *program,
                                 const V9X_D3D_PS_SHADER *shader,
                                 const V9X_D3D_PS9_SHADER *shader9,
                                 const V9X_DP2_FVF *layout,
                                 const V9X_DP2_DRAW *draw)
{
    V9X_D3D_CONTEXT *context = user->context;
    V9X_D3D_TNL_BLOCK *block = (V9X_D3D_TNL_BLOCK *)context->tnl;
    const V9X_D3D_VS_STATE *vs = v9x_d3d_vs_state(context);
    const V9X_D3D_VS_SHADER *e = v9x_d3d_vs_find(context, vs->handle,
                                                 vs->decl);
    V9X_D3D_VS11_DRAW vd;
    V9X_D3D_FVF_SOURCE source;
    V9X_R3D_DRAW rdraw;
    const V9X_R3D_DRAW *rd = &rdraw;
    const V9X_R3D_SHADER *rs = 0;
    V9X_R3D_TNL tnl;
    DWORD done = 0ul;
    DWORD total = draw->count;
    DWORD unit;
    DWORD count1 = 0xfffffffful;
    int points = draw->primitive == V9X_D3DPT_POINTLIST;
    /* Lines on the vertex stage (2026-12-22): 3DMark03's Mother Nature
     * draws its grass so, 8.4 million of them a run, every one through the
     * interpreter. */
    int lines = draw->primitive == V9X_D3DPT_LINELIST ||
                draw->primitive == V9X_D3DPT_LINESTRIP;
    V9X_D3D_VS_GPU_RUN run;

    if (ops == 0 || ops->draw_vs11 == 0 || e == 0 || block == 0 ||
        (shader != 0 && ops->draw_shader_tnl == 0) ||
        (shader9 != 0 && ops->draw_vs11_shader9 == 0) ||
        (points ? shader != 0 || shader9 != 0 ||
                      v9x_d3d_tnl_clips(&block->state)
                : !lines && (draw->primitive < V9X_D3DPT_TRIANGLELIST ||
                             draw->primitive > V9X_D3DPT_TRIANGLEFAN))) {
        v9x_d3d_vs_why[points && (shader != 0 || shader9 != 0) ? 16
                       : points ? 18
                       : draw->primitive < V9X_D3DPT_TRIANGLELIST ? 17 : 0] +=
            total;
        return 0ul;
    }
    /* A projected stage divides its coordinates: the CPU path's draw does
     * (v9x_d3d_cpu_draw), the kernel's VUE does not. A DirectX 9 pixel
     * shader's kernel divides its own. */
    for (unit = 0ul; shader9 == 0 && unit < 4ul; ++unit) {
        if ((block->state.transform_flags[unit] &
             V9X_D3D_TNL_TTFF_PROJECTED) != 0ul) {
            v9x_d3d_vs_why[1] += total;
            return 0ul;
        }
    }
    vd.program = program;
    vd.id = e->age;
    vd.constants = v9x_d3d_vs_constants(context, e);
    for (unit = 0ul; unit < 8ul; ++unit) {
        vd.texture_from[unit] =
            (v9x_u8)(block->state.texcoord_index[unit] & 7ul);
    }
    vd.fog = (v9x_u8)(block->state.fog_enable != 0ul &&
                      block->state.fog_table_mode == 0ul);
    vd.points = (v9x_u8)(points ? 1u : 0u);
    vd.lines = (v9x_u8)(lines ? 1u : 0u);
    /* What c[a0 + n] can reach: the constants set, and the program's own
     * defs (a vs_2_0's 256 are more than a kernel is pushed). */
    vd.reach = (v9x_u16)vs->c_high;
    for (unit = vs->c_high; unit < program->constants; ++unit) {
        if (((program->defined[unit >> 5] >> (unit & 31ul)) & 1ul) != 0ul) {
            vd.reach = (v9x_u16)(unit + 1ul);
        }
    }
    /* User clip planes (2026-12-20): in clip space under a vertex shader,
     * as the CPU path takes them (v9x_d3d_tnl_cpu_setup_vs); the kernel
     * writes oPos . plane for the clipper. */
    vd.clip = 0u;
    for (unit = 0ul; unit < 6ul; ++unit) {
        DWORD c;

        for (c = 0ul; c < 4ul; ++c) {
            vd.plane[unit][c] = 0ul;
        }
        if (unit < V9X_D3D_TNL_CLIP_PLANES &&
            (block->state.clip_enable & (1ul << unit)) != 0ul) {
            vd.clip = (v9x_u8)(vd.clip | (1u << unit));
            for (c = 0ul; c < 4ul; ++c) {
                vd.plane[unit][c] =
                    v9x_d3d_float_bits(block->state.clip_plane[unit][c]);
            }
        }
    }
    if (points) {
        float most = block->state.point_max;

        if (most > V9X_D3D_CAPS9_MAX_POINT_SIZE) {
            most = V9X_D3D_CAPS9_MAX_POINT_SIZE;
        }
        vd.point[0] = v9x_d3d_float_bits(block->state.point_size);
        vd.point[1] = v9x_d3d_float_bits(block->state.point_min);
        vd.point[2] = v9x_d3d_float_bits(most);
    } else {
        vd.point[0] = 0ul;
        vd.point[1] = 0ul;
        vd.point[2] = 0ul;
    }
    /* Stream 1 where the declaration reads it (2026-12-20): every vertex
     * number must lie inside it too. Streams past 1 stay on the CPU. */
    vd.stream1 = 0;
    vd.stride1 = 0ul;
    if ((program->streams & ~3ul) != 0ul) {
        v9x_d3d_vs_why[2] += total;
        return 0ul;
    }
    if ((program->streams & 2ul) != 0ul) {
        DWORD bytes = 0ul;

        vd.stride1 = vs->stride[1];
        if (vs->stream[1] == 0ul || vd.stride1 == 0ul) {
            v9x_d3d_vs_why[3] += total;
            return 0ul;
        }
        vd.stream1 = (const v9x_u8 *)v9x_d3d_ddi8_buffer(
            context, vs->stream[1], V9X_D3D_PROBE_STREAM, &bytes);
        if (vd.stream1 == 0 || vs->offset[1] >= bytes ||
            bytes - vs->offset[1] < vd.stride1) {
            v9x_d3d_vs_why[3] += total;
            return 0ul;
        }
        vd.stream1 += vs->offset[1];
        bytes -= vs->offset[1];
        count1 = bytes / vd.stride1;
    }

    if (shader9 != 0) {
        V9X_DP2_SINK unused;

        v9x_d3d_ps9_begin(ops, context, shader9, layout, user->sink,
                          &unused);
        /* Table fog and the W-buffer's depth are the CPU path's, from
         * each transformed vertex. */
        if (v9x_d3d_ps9_batch.table_fog || context->w_buffer != 0ul) {
            v9x_d3d_vs_why[4] += total;
            return 0ul;
        }
        rd = &v9x_d3d_ps9_batch.draw;
    } else if (shader != 0) {
        V9X_DP2_SINK unused;
        DWORD saved_ps[V9X_D3D_TNL_CPU_SETS];
        DWORD saved_set0 = context->stage_texcoord;
        DWORD saved_set1 = context->stage1_texcoord;

        /* Stage s reads the kernel's texture slot s, which already holds
         * oT of its TEXCOORDINDEX (texture_from): the program's stages
         * read set s, as v9x_d3d_cpu_draw has them. */
        context->stage_texcoord = 0ul;
        context->stage1_texcoord = 1ul;
        for (unit = 0ul; unit < V9X_D3D_TNL_CPU_SETS; ++unit) {
            saved_ps[unit] = context->ddi8_ps_stage[unit].texcoord;
            context->ddi8_ps_stage[unit].texcoord = unit;
        }
        v9x_d3d_ps_begin(ops, context, shader, layout, user->sink, &unused);
        for (unit = 0ul; unit < V9X_D3D_TNL_CPU_SETS; ++unit) {
            context->ddi8_ps_stage[unit].texcoord = saved_ps[unit];
        }
        context->stage_texcoord = saved_set0;
        context->stage1_texcoord = saved_set1;
        rd = &v9x_d3d_ps_batch.draw;
        rs = &v9x_d3d_ps_batch.shader;
    } else {
        v9x_d3d_describe_draw(ops, context, &rdraw);
        rdraw.texcoords1 = 0;
        if (v9x_d3d_dp2_two(user)) {
            if (!v9x_d3d_describe_unit1(ops, context, &rdraw)) {
                v9x_d3d_vs_why[5] += total;
                return 0ul;
            }
            rdraw.texcoords1 = v9x_d3d_fvf_two_marker;
        } else {
            rdraw.texture1.object = 0;
        }
    }
    tnl.key = 0;
    tnl.constants = 0;
    if (block->state.viewport_set != 0ul) {
        tnl.viewport_x = (float)(long)block->state.viewport[0];
        tnl.viewport_y = (float)(long)block->state.viewport[1];
        tnl.viewport_width = (float)(long)block->state.viewport[2];
        tnl.viewport_height = (float)(long)block->state.viewport[3];
    } else {
        tnl.viewport_x = 0.0f;
        tnl.viewport_y = 0.0f;
        tnl.viewport_width = (float)(long)context->width;
        tnl.viewport_height = (float)(long)context->height;
    }
    tnl.depth_near = block->state.min_z;
    tnl.depth_far = block->state.max_z;
    tnl.cull = context->cull_mode;
    tnl.provoking = 0ul;
    tnl.vertex_count = 0ul;
    tnl.segments = 0;
    tnl.segment_count = 0ul;
    tnl.normals = 0;

    source.vertices = draw->vertices;
    source.stride = draw->vertex_stride;
    source.diffuse = V9X_D3D_FVF_NONE;
    source.specular = V9X_D3D_FVF_NONE;
    source.normal = V9X_D3D_FVF_NONE;
    for (unit = 0ul; unit < 2ul; ++unit) {
        source.tex[unit] = V9X_D3D_FVF_NONE;
        source.tex_floats[unit] = 0ul;
        source.project[unit] = V9X_D3D_FVF_NONE;
        source.tex23[unit] = V9X_D3D_FVF_NONE;
        source.tex23_floats[unit] = 0ul;
    }
    source.index_low = V9X_D3D_FVF_NONE;
    source.index_high = V9X_D3D_FVF_NONE;
    source.constants_serial = 0ul;
    source.gather = 0;
    source.points = points ? 1ul : 0ul;
    source.psize = V9X_D3D_FVF_NONE;
    source.sprite = points && context->point_sprite != 0ul ? 1ul : 0ul;

    run.ops = ops;
    run.draw = rd;
    run.shader = rs;
    run.shader9 = shader9 != 0 ? &v9x_d3d_ps9_batch.shader : 0;
    run.tnl = &tnl;
    run.source = &source;
    run.vs = &vd;
    run.base = draw->vertices;
    run.base1 = vd.stream1;
    run.per = lines ? 2ul : 3ul;

    while (points && done < total) {
        /* A point list: one vertex number a point. */
        DWORD chunk = total - done < 3ul * V9X_D3D_VS_GPU_TRIANGLES
                          ? total - done : 3ul * V9X_D3D_VS_GPU_TRIANGLES;
        DWORD t;
        int drawn;

        for (t = 0ul; t < chunk; ++t) {
            long vertex;

            if (draw->indices != 0) {
                DWORD i = draw->first + done + t;

                if (i >= draw->index_count) {
                    return done;
                }
                vertex = draw->index_bytes == 4ul
                    ? (long)((const DWORD *)draw->indices)[i]
                    : (long)((const v9x_u16 *)draw->indices)[i];
                vertex += (long)draw->base;
            } else {
                vertex = (long)(draw->first + done + t);
            }
            if (vertex < 0l || vertex > 0xffffl ||
                (DWORD)vertex >= draw->vertex_count ||
                (DWORD)vertex >= count1) {
                return done;
            }
            v9x_d3d_vs_gpu_indices[t] = (v9x_u16)vertex;
        }
        tnl.indices = v9x_d3d_vs_gpu_indices;
        tnl.index_count = chunk;
        drawn = ops->draw_vs11(rd, &tnl, &source, &vd, rs);
        if (drawn <= 0) {
            return done;
        }
        done += chunk;
    }
    while (!points && done < total) {
        DWORD chunk = total - done < V9X_D3D_VS_GPU_TRIANGLES
                          ? total - done : V9X_D3D_VS_GPU_TRIANGLES;
        DWORD t;
        DWORD drawn;

        for (t = 0ul; t < chunk; ++t) {
            DWORD k = done + t;
            DWORD at[3];
            DWORD c;

            if (draw->primitive == V9X_D3DPT_LINELIST) {
                at[0] = 2ul * k;
                at[1] = 2ul * k + 1ul;
            } else if (draw->primitive == V9X_D3DPT_LINESTRIP) {
                at[0] = k;
                at[1] = k + 1ul;
            } else if (draw->primitive == V9X_D3DPT_TRIANGLELIST) {
                at[0] = 3ul * k;
                at[1] = 3ul * k + 1ul;
                at[2] = 3ul * k + 2ul;
            } else if (draw->primitive == V9X_D3DPT_TRIANGLESTRIP) {
                at[0] = (k & 1ul) != 0ul ? k + 1ul : k;
                at[1] = (k & 1ul) != 0ul ? k : k + 1ul;
                at[2] = k + 2ul;
            } else {
                at[0] = 0ul;
                at[1] = k + 1ul;
                at[2] = k + 2ul;
            }
            for (c = 0ul; c < run.per; ++c) {
                long vertex;

                if (draw->indices != 0) {
                    DWORD i = draw->first + at[c];

                    if (i >= draw->index_count) {
                        v9x_d3d_vs_why[6] += total - done;
                        return done;
                    }
                    vertex = draw->index_bytes == 4ul
                        ? (long)((const DWORD *)draw->indices)[i]
                        : (long)((const v9x_u16 *)draw->indices)[i];
                    vertex += (long)draw->base;
                } else {
                    vertex = (long)(draw->first + at[c]);
                }
                if (vertex < 0l || (DWORD)vertex >= draw->vertex_count ||
                    (DWORD)vertex >= count1) {
                    v9x_d3d_vs_why[6] += total - done;
                    return done;
                }
                v9x_d3d_vs_gpu_vertex[t * run.per + c] = vertex;
            }
        }
        drawn = v9x_d3d_vs_gpu_chunk(&run, 0ul, chunk);
        if (drawn < chunk) {
            return done + drawn;
        }
        done += chunk;
    }
    return done;
}

/*
 * A draw under a declaration over several streams (V9X_D3D_VS_STATE.
 * repack, 2026-12-20): the vertices it reaches, lowest to highest, each
 * gathered from its streams into one FVF vertex in v9x_d3d_repack_buf,
 * and the draw pointed at them, its first vertex or base moved down by
 * the lowest. 0, nothing changed, for a draw this does not take: a
 * stream unset or short, or more vertices than the buffer holds.
 */
#define V9X_D3D_REPACK_BYTES 0x40000ul

static v9x_u8 v9x_d3d_repack_buf[V9X_D3D_REPACK_BYTES];

static DWORD v9x_d3d_prim_vertices(DWORD primitive, DWORD count)
{
    switch (primitive) {
    case V9X_D3DPT_POINTLIST:    return count;
    case V9X_D3DPT_LINELIST:     return 2ul * count;
    case V9X_D3DPT_LINESTRIP:    return count + 1ul;
    case V9X_D3DPT_TRIANGLELIST: return 3ul * count;
    default:                     return count + 2ul;
    }
}

static int v9x_d3d_vs_repack_draw(V9X_D3D_CONTEXT *context,
                                  V9X_DP2_DRAW *draw, const BYTE *stream0,
                                  DWORD stream0_bytes)
{
    const V9X_D3D_VS_STATE *vs = v9x_d3d_vs_state(context);
    const V9X_D3D_VS_SHADER *e = v9x_d3d_vs_find(context, vs->repack,
                                                 vs->decl);
    const V9X_VS11_PROGRAM *p;
    const BYTE *base[V9X_VS11_STREAMS];
    DWORD vcount[V9X_VS11_STREAMS];
    DWORD step[V9X_VS11_STREAMS];
    DWORD out = vs->repack_stride;
    DWORD needed;
    DWORD lo = 0xfffffffful;
    DWORD hi = 0ul;
    DWORD s;
    DWORD k;
    DWORD v;

    if (e == 0 || out == 0ul || draw->count == 0ul) {
        return 0;
    }
    p = &e->program;
    for (s = 0ul; s < V9X_VS11_STREAMS; ++s) {
        DWORD bytes = 0ul;

        base[s] = 0;
        vcount[s] = 0ul;
        step[s] = 0ul;
        if (((p->streams >> s) & 1ul) == 0ul) {
            continue;
        }
        if (s == 0ul) {
            base[0] = stream0;
            bytes = stream0_bytes;
            step[0] = context->ddi8_stream_stride;
        } else {
            if (vs->stream[s] == 0ul) {
                return 0;
            }
            base[s] = v9x_d3d_ddi8_buffer(context, vs->stream[s],
                                          V9X_D3D_PROBE_STREAM, &bytes);
            if (base[s] == 0 || vs->offset[s] >= bytes) {
                return 0;
            }
            base[s] += vs->offset[s];
            bytes -= vs->offset[s];
            step[s] = vs->stride[s];
        }
        if (base[s] == 0 || step[s] == 0ul) {
            return 0;
        }
        vcount[s] = bytes / step[s];
    }
    needed = v9x_d3d_prim_vertices(draw->primitive, draw->count);
    if (draw->indices == 0) {
        lo = draw->first;
        hi = draw->first + needed - 1ul;
    } else {
        for (k = 0ul; k < needed; ++k) {
            DWORD i = draw->first + k;
            long vertex;

            if (i >= draw->index_count) {
                return 0;
            }
            vertex = draw->index_bytes == 4ul
                ? (long)((const DWORD *)draw->indices)[i]
                : (long)((const v9x_u16 *)draw->indices)[i];
            vertex += (long)draw->base;
            if (vertex < 0l) {
                return 0;
            }
            if ((DWORD)vertex < lo) {
                lo = (DWORD)vertex;
            }
            if ((DWORD)vertex > hi) {
                hi = (DWORD)vertex;
            }
        }
    }
    if (hi < lo || hi - lo >= V9X_D3D_REPACK_BYTES / out) {
        v9x_d3d_ddi7_log("dx8-repack-span", lo, hi, out, 0ul);
        return 0;
    }
    for (k = 0ul; k < p->elements; ++k) {
        const V9X_VS11_ELEMENT *el = &p->element[k];

        if (hi >= vcount[el->stream] ||
            el->offset + v9x_vs11_type_bytes(el->type) > step[el->stream]) {
            return 0;
        }
    }
    /* The buffer is the last repacked draw's vertices: what is pending
     * from it is drawn before they are overwritten, and a copy the open
     * batch kept of them (v9x_d3d_hsw_vcopy_find, which knows a source
     * by its address within one DrawPrimitives2 call) is made stale by
     * a new serial. Without both, UT2003's multi-stream meshes drew one
     * another's vertices (2026-12-20). */
    v9x_d3d_dp2_draw_run();
    ++v9x_d3d_dp2_serial;
    for (v = lo; v <= hi; ++v) {
        v9x_u8 *to = v9x_d3d_repack_buf + (v - lo) * out;

        for (k = 0ul; k < p->elements; ++k) {
            const V9X_VS11_ELEMENT *el = &p->element[k];
            const BYTE *from = base[el->stream] + v * step[el->stream] +
                               el->offset;
            DWORD bytes = v9x_vs11_type_bytes(el->type);
            DWORD b;

            for (b = 0ul; b < bytes; ++b) {
                to[vs->repack_to[k] + b] = from[b];
            }
        }
    }
    draw->vertices = v9x_d3d_repack_buf;
    draw->vertex_count = hi - lo + 1ul;
    draw->vertex_stride = out;
    if (draw->indices != 0) {
        draw->base -= (v9x_s32)lo;
    } else {
        draw->first -= lo;
    }
    return 1;
}

/*
 * One DDI 8 draw: stream 0 and the indices resolved to memory, the draw
 * record turned into a V9X_DP2_DRAW, and drawn by v9x_dp2_draw through
 * the walk's own sink, under SETVERTEXSHADER's vertex format. Offsets in
 * the "2" records and CLIPPEDTRIANGLEFAN are bytes into the stream and
 * the index buffer (vmhal9x, mesa3d_draw6.c 1695-1755; the DDK says the
 * "2" records carry runtime-transformed vertices in stream 0). A draw that
 * cannot be resolved or that names memory outside its buffers draws
 * nothing and is counted; the rest of the call goes on.
 */
/*
 * A probe: where the runtime puts D3DFVF_FOG's separate fog value, which
 * no document states (v9x_dp2_fvf_layout refuses such a vertex). GTA San
 * Andreas's fogged draws arrive so on the Cezanne (FVF 21C4h, boot 253;
 * docs\issues\2026-12-19-cezanne-gta-sa-quits-before-menu.md). For the
 * first V9X_D3D_FOG_PROBE_DRAWS refused draws with the bit: one "fog"
 * line (FVF, stride, op, the byte offset read from), then two vertices'
 * dwords, three to a "fog-v" line led by vertex << 8 | first dword. The
 * draw stays refused. Its own file, so the busy V9XD7.LOG's cap cannot
 * leave it out.
 */
#define V9X_D3D_FOG_PROBE_LOG   "C:\\V9XDIAG\\V9XFOG.LOG"
#define V9X_D3D_FOG_PROBE_DRAWS 8ul
#define V9X_D3D_FOG_PROBE_FVF   0x2000ul
#define V9X_D3D_FOG_PROBE_MAX_DWORDS 16ul

static DWORD v9x_d3d_fog_probe_draws;

static void v9x_d3d_fog_probe(V9X_D3D_DP2_USER *user, v9x_u32 op,
                              const DWORD *words)
{
    V9X_D3D_CONTEXT *context = user->context;
    const BYTE *stream;
    DWORD stream_bytes = 0ul;
    DWORD stride = context->ddi8_stream_stride;
    DWORD offset = 0ul;
    DWORD dwords;
    DWORD v;
    DWORD i;

    if ((context->ddi8_fvf & V9X_D3D_FOG_PROBE_FVF) == 0ul ||
        v9x_d3d_fog_probe_draws >= V9X_D3D_FOG_PROBE_DRAWS) {
        return;
    }
    ++v9x_d3d_fog_probe_draws;

    /* The "2" records and CLIPPEDTRIANGLEFAN carry a byte offset into the
     * stream (v9x_d3d_ddi8_draw); the rest are read from its start. */
    if (op == V9X_DP2OP_CLIPPEDTRIANGLEFAN) {
        offset = words[0];
    } else if (op == V9X_DP2OP_DRAWPRIMITIVE2 ||
               op == V9X_DP2OP_DRAWINDEXEDPRIMITIVE2) {
        offset = words[1];
    }
    v9x_d3d_log_line(V9X_D3D_FOG_PROBE_LOG, "fog", context->ddi8_fvf,
                     stride, op, offset);

    if (context->ddi8_stream_user != 0ul) {
        stream = user->call_vertices;
        stream_bytes = user->call_vertex_count * stride;
    } else {
        stream = v9x_d3d_ddi8_buffer(context, context->ddi8_stream,
                                     V9X_D3D_PROBE_STREAM, &stream_bytes);
        if (stream != 0 && context->ddi9_stream_offset < stream_bytes) {
            stream += context->ddi9_stream_offset;
            stream_bytes -= context->ddi9_stream_offset;
        } else {
            stream = 0;
        }
    }
    if (stream == 0 || stride == 0ul || (stride & 3ul) != 0ul ||
        offset > stream_bytes || stream_bytes - offset < 2ul * stride ||
        !v9x_d3d_dp2_readable(V9X_D3D_PROBE_VERTICES, stream + offset,
                              2ul * stride)) {
        v9x_d3d_log_line(V9X_D3D_FOG_PROBE_LOG, "fog-unread",
                         stream_bytes, offset, stride,
                         context->ddi8_stream_user);
        return;
    }

    dwords = stride / 4ul;
    if (dwords > V9X_D3D_FOG_PROBE_MAX_DWORDS) {
        dwords = V9X_D3D_FOG_PROBE_MAX_DWORDS;
    }
    for (v = 0ul; v < 2ul; ++v) {
        const DWORD *vertex = (const DWORD *)(stream + offset + v * stride);

        for (i = 0ul; i < dwords; i += 3ul) {
            v9x_d3d_log_line(V9X_D3D_FOG_PROBE_LOG, "fog-v", (v << 8) | i,
                             vertex[i],
                             i + 1ul < dwords ? vertex[i + 1ul] : 0ul,
                             i + 2ul < dwords ? vertex[i + 2ul] : 0ul);
        }
    }
}

/*
 * Step 4's wiring: a draw while a DX9 vertex shader function is set
 * (SETVERTEXSHADERFUNC), and step 6's: one under no function whose
 * declaration has untransformed positions (fixed function under hardware
 * vertex processing), run as the program d3d_ffvs.c makes. Either has
 * untransformed vertices, which nothing on the CPU path draws, so it is
 * the engine's (draw_shader9_vs) or it is not drawn; either way it is
 * counted, and 1 says it was taken. 0 otherwise: the draw is the CPU
 * path's, as before.
 *
 * The function is parsed once per identity (the context's VP state and
 * the serial it gave the function) into one of a few kept programs. The
 * pixel half is the PS 2.0 batch's (v9x_d3d_ps9_begin): only a draw
 * under a pixel shader the engine runs is taken this slice; fixed-
 * function pixels with a vertex shader are counted and not drawn.
 * DRAWPRIMITIVE and DRAWINDEXEDPRIMITIVE only, as the runtime sends under
 * hardware vertex processing (Phase 0).
 */
#define V9X_D3D_VS9_PROGRAMS 32ul
/* A vs_2_0 has 256 instruction slots, and its dcl and def besides. */
#define V9X_D3D_VS9_INSTS    512ul
/* vs_2_0 programs unrolled for the engine (v9x_sm_vs_flatten), each for
 * the integer and boolean constants it was made under, and the
 * instructions one may come to (vi_vs.h's V9X_VI_VS_WORDS_MAX is sized
 * for it). Each gets a serial no function's or fixed-function program's
 * has, so the engine's translation and constant block are its own. */
#define V9X_D3D_VS9_FLATS       2ul
#define V9X_D3D_VS9_FLAT_INSTS  512ul
#define V9X_D3D_VS9_FLAT_SERIAL 0xc0000000ul
/* The parse status logged for an unroll that failed: its own status
 * with this added, so dx9-vs-why tells the two apart. */
#define V9X_D3D_VS9_FLAT_WHY    0x100ul
/* What became of the draws: drawn; no engine op or pixel shader; the
 * function would not parse or map to the declaration; the draw's shape;
 * the engine declined; a submission failed. Logged with the summary. */
#define V9X_D3D_VS9_DRAWN    0u
#define V9X_D3D_VS9_NO_PATH  1u
#define V9X_D3D_VS9_PROGRAM  2u
#define V9X_D3D_VS9_SHAPE    3u
#define V9X_D3D_VS9_ENGINE   4u
#define V9X_D3D_VS9_FAILED   5u
/* Split out of PROGRAM after 3DMark03 (docs\decisions\2026-12-21-gcn-
 * hwvp-claim-first-3dmark03.md): no declaration, and inputs the
 * declaration does not give. PROGRAM is then the parse (or build). */
#define V9X_D3D_VS9_DECL     6u
#define V9X_D3D_VS9_INPUTS   7u
#define V9X_D3D_VS9_FATES    8u
/* SHAPE and ENGINE split, after 3DMark03 left 61,510 and 29,984 of them
 * unexplained (docs\decisions\2026-12-21-gcn-hwvp-claim-first-
 * 3dmark03.md). Shape: no input fetched; a draw op other than
 * DRAWPRIMITIVE / DRAWINDEXEDPRIMITIVE; a stream with nothing bound or
 * readable; no index buffer; points; lines; another range the fetch
 * refused; a stream shorter than the vertices. Engine: the op's answer,
 * -1 to -9 (V9X_D3D_FETCH_TOO_LARGE), any other in the last. */
#define V9X_D3D_VS9_SHAPE_NO_INPUT 0u
#define V9X_D3D_VS9_SHAPE_OP       1u
#define V9X_D3D_VS9_SHAPE_STREAM   2u
#define V9X_D3D_VS9_SHAPE_INDICES  3u
#define V9X_D3D_VS9_SHAPE_POINTS   4u
#define V9X_D3D_VS9_SHAPE_LINES    5u
#define V9X_D3D_VS9_SHAPE_RANGE    6u
#define V9X_D3D_VS9_SHAPE_SHORT    7u
#define V9X_D3D_VS9_SHAPE_WHYS     8u
#define V9X_D3D_VS9_ENGINE_WHYS    10u

static V9X_SM_INST v9x_d3d_vs9_room[V9X_D3D_VS9_PROGRAMS]
                                   [V9X_D3D_VS9_INSTS];
static V9X_SM_PROGRAM v9x_d3d_vs9_program[V9X_D3D_VS9_PROGRAMS];
static const void *v9x_d3d_vs9_owner[V9X_D3D_VS9_PROGRAMS];
static DWORD v9x_d3d_vs9_serial[V9X_D3D_VS9_PROGRAMS];
static DWORD v9x_d3d_vs9_next;
/* [0] draws under a function, [1] fixed-function draws (step 6). */
static DWORD v9x_d3d_vs9_fate[2][V9X_D3D_VS9_FATES];
static DWORD v9x_d3d_vs9_shape_why[2][V9X_D3D_VS9_SHAPE_WHYS];
static DWORD v9x_d3d_vs9_engine_why[2][V9X_D3D_VS9_ENGINE_WHYS];
#define V9X_D3D_VS9_SHAPE_IS(fate, why)                                   \
    do {                                                                  \
        ++(fate)[V9X_D3D_VS9_SHAPE];                                      \
        ++v9x_d3d_vs9_shape_why[(fate) == v9x_d3d_vs9_fate[0] ? 0 : 1]   \
                               [why];                                     \
    } while (0)
static V9X_D3D_VS9 v9x_d3d_vs9_draw_desc;
/* The last parse's status and token position, and how many failures of
 * the program, declaration and input kinds were logged (V9XD7.LOG
 * dx9-vs-why: kind, then three words of detail). */
#define V9X_D3D_VS9_WHY_LOGGED 6ul
static v9x_u32 v9x_d3d_vs9_parse_status;
static v9x_u32 v9x_d3d_vs9_parse_where;
static DWORD v9x_d3d_vs9_why_logged[3];

/* The function's parsed program, or 0 for one that does not parse. */
static const V9X_SM_PROGRAM *v9x_d3d_vs9_parse(const void *owner,
                                               DWORD serial,
                                               const v9x_u32 *tokens,
                                               DWORD dwords)
{
    V9X_SM_PROGRAM *program;
    DWORD slot;
    v9x_u32 where = 0ul;

    for (slot = 0ul; slot < V9X_D3D_VS9_PROGRAMS; ++slot) {
        if (v9x_d3d_vs9_owner[slot] == owner &&
            v9x_d3d_vs9_serial[slot] == serial && owner != 0) {
            return &v9x_d3d_vs9_program[slot];
        }
    }
    slot = v9x_d3d_vs9_next;
    v9x_d3d_vs9_next = (slot + 1ul) % V9X_D3D_VS9_PROGRAMS;
    program = &v9x_d3d_vs9_program[slot];
    v9x_d3d_vs9_owner[slot] = 0;
    program->inst = v9x_d3d_vs9_room[slot];
    program->room = V9X_D3D_VS9_INSTS;
    program->count = 0ul;
    v9x_d3d_vs9_parse_status = v9x_sm_parse(tokens, dwords, program,
                                            &where);
    v9x_d3d_vs9_parse_where = where;
    if (v9x_d3d_vs9_parse_status != V9X_SM_OK) {
        return 0;
    }
    v9x_d3d_vs9_owner[slot] = owner;
    v9x_d3d_vs9_serial[slot] = serial;
    return program;
}

typedef struct v9x_d3d_vs9_flat {
    const void *owner;
    DWORD serial;           /* the function's */
    DWORD flat_serial;      /* this unrolling's, for the engine */
    v9x_s32 ints[V9X_VP_VS_INTS][4];
    v9x_u32 bools[V9X_VP_VS_INTS];
    V9X_SM_PROGRAM program;
    V9X_SM_INST room[V9X_D3D_VS9_FLAT_INSTS];
} V9X_D3D_VS9_FLAT;

static V9X_D3D_VS9_FLAT v9x_d3d_vs9_flat[V9X_D3D_VS9_FLATS];
static DWORD v9x_d3d_vs9_flat_next;
static DWORD v9x_d3d_vs9_flat_serials;

/* Whether slot was unrolled under vp's integer and boolean constants. */
static int v9x_d3d_vs9_flat_same(const V9X_D3D_VS9_FLAT *slot,
                                 const V9X_VP_STATE *vp)
{
    DWORD n;
    DWORD k;

    for (n = 0ul; n < V9X_VP_VS_INTS; ++n) {
        if (slot->bools[n] != vp->vs_bool[n]) {
            return 0;
        }
        for (k = 0ul; k < 4ul; ++k) {
            if (slot->ints[n][k] != vp->vs_int[n][k]) {
                return 0;
            }
        }
    }
    return 1;
}

/*
 * A vs_2_0's program as the engine takes it: its static flow control
 * unrolled under the context's integer and boolean constants, kept while
 * the function and those constants stay; *flat_serial its identity for
 * the engine. 0 when it does not unroll (v9x_d3d_vs9_parse_status then
 * the unroller's status plus V9X_D3D_VS9_FLAT_WHY).
 */
static const V9X_SM_PROGRAM *v9x_d3d_vs9_unroll(const V9X_VP_STATE *vp,
                                                DWORD serial,
                                                const V9X_SM_PROGRAM *program,
                                                DWORD *flat_serial)
{
    static V9X_SM_CONSTANTS k;
    V9X_D3D_VS9_FLAT *slot;
    DWORD n;
    DWORD c;
    v9x_u32 status;

    for (n = 0ul; n < V9X_D3D_VS9_FLATS; ++n) {
        slot = &v9x_d3d_vs9_flat[n];
        if (slot->owner == vp && slot->serial == serial &&
            v9x_d3d_vs9_flat_same(slot, vp)) {
            *flat_serial = slot->flat_serial;
            return &slot->program;
        }
    }
    slot = &v9x_d3d_vs9_flat[v9x_d3d_vs9_flat_next];
    v9x_d3d_vs9_flat_next = (v9x_d3d_vs9_flat_next + 1ul) %
                            V9X_D3D_VS9_FLATS;
    slot->owner = 0;
    for (n = 0ul; n < V9X_VP_VS_INTS; ++n) {
        for (c = 0ul; c < 4ul; ++c) {
            k.i[n][c] = vp->vs_int[n][c];
            slot->ints[n][c] = vp->vs_int[n][c];
        }
        k.b[n] = vp->vs_bool[n];
        slot->bools[n] = vp->vs_bool[n];
    }
    slot->program.inst = slot->room;
    slot->program.room = V9X_D3D_VS9_FLAT_INSTS;
    status = v9x_sm_vs_flatten(program, &k, &slot->program);
    if (status != V9X_SM_OK) {
        v9x_d3d_vs9_parse_status = status + V9X_D3D_VS9_FLAT_WHY;
        v9x_d3d_vs9_parse_where = 0ul;
        return 0;
    }
    slot->owner = vp;
    slot->serial = serial;
    slot->flat_serial = V9X_D3D_VS9_FLAT_SERIAL |
                        (v9x_d3d_vs9_flat_serials++ & 0x3ffffffful);
    *flat_serial = slot->flat_serial;
    return &slot->program;
}

/*
 * Step 6: a fixed-function draw's program (d3d_ffvs.c) and constant
 * block (the T&L block, d3d_tnl.c's), from the context's T&L state and
 * the declaration's layout. The block is made again only when the state's
 * version, its owner or the layout changes; programs are kept by key, a
 * few at a time, each with a serial no function's has (those stay below
 * V9X_D3D_FF9_SERIAL_FIRST), so the engine's caches by owner and serial tell them
 * apart.
 */
#define V9X_D3D_FF9_PROGRAMS     4ul
#define V9X_D3D_FF9_SERIAL_FIRST 0x80000000ul

static V9X_SM_INST v9x_d3d_ff9_room[V9X_D3D_FF9_PROGRAMS]
                                   [V9X_D3D_FFVS_INSTS];
static V9X_SM_PROGRAM v9x_d3d_ff9_program[V9X_D3D_FF9_PROGRAMS];
static V9X_R3D_TNL_KEY v9x_d3d_ff9_keys[V9X_D3D_FF9_PROGRAMS];
static V9X_D3D_FFVS_SETS v9x_d3d_ff9_key_sets[V9X_D3D_FF9_PROGRAMS];
static DWORD v9x_d3d_ff9_serial[V9X_D3D_FF9_PROGRAMS];
static DWORD v9x_d3d_ff9_next;
static DWORD v9x_d3d_ff9_serials = V9X_D3D_FF9_SERIAL_FIRST;
static V9X_R3D_TNL_KEY v9x_d3d_ff9_key;
static V9X_D3D_FFVS_SETS v9x_d3d_ff9_sets;
static V9X_R3D_TNL_CONSTANTS v9x_d3d_ff9_tnl;
static v9x_u32 v9x_d3d_ff9_block[V9X_VP_VS_CONSTANTS][4];
static const void *v9x_d3d_ff9_block_owner;
static DWORD v9x_d3d_ff9_block_state;
/* The statics are shared by every process (DGROUP), and two processes'
 * states can sit at one address with one version. */
static DWORD v9x_d3d_ff9_block_pid;
static V9X_D3D_TNL_LAYOUT v9x_d3d_ff9_block_layout;
static DWORD v9x_d3d_ff9_block_version;

/* The set each unit's stage names, into v9x_d3d_ff9_sets, and a unit that
 * reads one of the vertex's counted in the key: a second stage often reads
 * set 0 too, of a vertex with no other. */
static void v9x_d3d_ff9_choose_sets(const V9X_VP_STATE *vp,
                                    const V9X_D3D_TNL_LAYOUT *layout)
{
    DWORD unit;
    DWORD set;

    for (unit = 0ul; unit < V9X_R3D_TNL_MAX_TEXTURES; ++unit) {
        set = vp->tnl.texcoord_index[unit] & 0xfffful;
        v9x_d3d_ff9_sets.set[unit] = set;
        v9x_d3d_ff9_sets.floats[unit] = 0ul;
        if (set < 8ul && layout->tex[set] != V9X_D3D_TNL_ABSENT) {
            v9x_d3d_ff9_sets.floats[unit] = layout->tex_floats[set];
            if (v9x_d3d_ff9_key.texture_count < unit + 1ul) {
                v9x_d3d_ff9_key.texture_count = unit + 1ul;
            }
        }
    }
}

static const V9X_SM_PROGRAM *v9x_d3d_ff9_prepare(V9X_VP_STATE *vp,
                                                 const V9X_D3D_TNL_LAYOUT *
                                                     layout,
                                                 V9X_D3D_VS9 *vs)
{
    V9X_SM_PROGRAM *program;
    DWORD slot;

    if (vp->tnl.vertex_blend != 0ul) {
        return 0;
    }
    if (v9x_d3d_ff9_block_owner != vp ||
        v9x_d3d_ff9_block_pid != GetCurrentProcessId() ||
        v9x_d3d_ff9_block_state != vp->tnl_version ||
        memcmp(&v9x_d3d_ff9_block_layout, layout, sizeof(*layout)) != 0) {
        v9x_d3d_tnl_key(&vp->tnl, layout, &v9x_d3d_ff9_key,
                        &v9x_d3d_ff9_tnl);
        v9x_d3d_ff9_choose_sets(vp, layout);
        /* c0-c89; the rest of the block stays zero. */
        memcpy(v9x_d3d_ff9_block, &v9x_d3d_ff9_tnl,
               sizeof(v9x_d3d_ff9_tnl));
        v9x_d3d_ff9_block_owner = vp;
        v9x_d3d_ff9_block_pid = GetCurrentProcessId();
        v9x_d3d_ff9_block_state = vp->tnl_version;
        v9x_d3d_ff9_block_layout = *layout;
        ++v9x_d3d_ff9_block_version;
        if (v9x_d3d_ff9_block_version == 0ul) {
            v9x_d3d_ff9_block_version = 1ul;
        }
    }
    vs->constants = (const v9x_u32 (*)[4])v9x_d3d_ff9_block;
    vs->constants_version = v9x_d3d_ff9_block_version;

    for (slot = 0ul; slot < V9X_D3D_FF9_PROGRAMS; ++slot) {
        if (v9x_d3d_ff9_serial[slot] != 0ul &&
            memcmp(&v9x_d3d_ff9_keys[slot], &v9x_d3d_ff9_key,
                   sizeof(v9x_d3d_ff9_key)) == 0 &&
            memcmp(&v9x_d3d_ff9_key_sets[slot], &v9x_d3d_ff9_sets,
                   sizeof(v9x_d3d_ff9_sets)) == 0) {
            vs->serial = v9x_d3d_ff9_serial[slot];
            return &v9x_d3d_ff9_program[slot];
        }
    }
    slot = v9x_d3d_ff9_next;
    v9x_d3d_ff9_next = (slot + 1ul) % V9X_D3D_FF9_PROGRAMS;
    program = &v9x_d3d_ff9_program[slot];
    v9x_d3d_ff9_serial[slot] = 0ul;
    program->inst = v9x_d3d_ff9_room[slot];
    program->room = V9X_D3D_FFVS_INSTS;
    program->count = 0ul;
    if (v9x_d3d_ffvs_build(&v9x_d3d_ff9_key, &v9x_d3d_ff9_sets, program) !=
        V9X_STATUS_OK) {
        return 0;
    }
    v9x_d3d_ff9_keys[slot] = v9x_d3d_ff9_key;
    v9x_d3d_ff9_key_sets[slot] = v9x_d3d_ff9_sets;
    ++v9x_d3d_ff9_serials;
    if (v9x_d3d_ff9_serials == 0ul) {
        v9x_d3d_ff9_serials = V9X_D3D_FF9_SERIAL_FIRST;
    }
    v9x_d3d_ff9_serial[slot] = v9x_d3d_ff9_serials;
    vs->serial = v9x_d3d_ff9_serials;
    return program;
}

/*
 * Step 6's pixel half: fixed-function pixels behind a GPU vertex program
 * (a generated one, or an application's under no pixel shader). Stages 0
 * to 2 (1 on a one-stage engine) as v9x_d3d_ps_fixed's ps.1.1 program,
 * which the engine's 2.0 lowering runs as it runs an application's 1.1
 * (vi_ps20.c): t N is stage N's sampler at oT N, v0 and v1 the vertex
 * colours. Parsed once per token stream into a few slots of their own,
 * with serials from the 2.0 table's counter so no engine cache takes one
 * for another. A bump stage is refused for now: texbem reads its matrix
 * from the sampled stage, where Direct3D keeps it on the bump map's
 * (v9x_d3d_ps_fixed_env), and the batch gives each stage its own. The
 * texture factor goes in c0 and, signed, c1 (v9x_d3d_ps_fixed).
 */
#define V9X_D3D_FF9_PIXELS      4ul
#define V9X_D3D_FF9_PIXEL_INSTS 64ul
/* D3DTOP_BUMPENVMAP and BUMPENVMAPLUMINANCE (d3d8types.h). */
#define V9X_D3D_FF9_TOP_BUMPENVMAP          22ul
#define V9X_D3D_FF9_TOP_BUMPENVMAPLUMINANCE 23ul

static V9X_SM_INST v9x_d3d_ff9_pixel_room[V9X_D3D_FF9_PIXELS]
                                         [V9X_D3D_FF9_PIXEL_INSTS];
static V9X_D3D_PS9_SHADER v9x_d3d_ff9_pixel[V9X_D3D_FF9_PIXELS];
static v9x_u32 v9x_d3d_ff9_pixel_tokens[V9X_D3D_FF9_PIXELS]
                                       [V9X_D3D_PS_FIXED_DWORDS];
static DWORD v9x_d3d_ff9_pixel_dwords[V9X_D3D_FF9_PIXELS];
static DWORD v9x_d3d_ff9_pixel_next;
static float v9x_d3d_ff9_pixel_c[V9X_D3D_PS9_CONSTANTS][4];

static const V9X_D3D_PS9_SHADER *v9x_d3d_ff9_pixel_shader(
    const V9X_D3D_ENGINE_OPS *ops, const V9X_D3D_CONTEXT *context)
{
    V9X_D3D_STATE_STAGE stages[V9X_D3D_PS_FIXED_STAGES];
    v9x_u32 tokens[V9X_D3D_PS_FIXED_DWORDS];
    V9X_D3D_PS9_SHADER *shader;
    v9x_u32 where = 0ul;
    DWORD count;
    DWORD dwords;
    DWORD slot;
    v9x_u32 white = 0ul;

    count = ops->limits != 0 && ops->limits->texture_stages >= 2ul
                ? V9X_D3D_PS_FIXED_STAGES : 1ul;
    v9x_d3d_stage_list(context, stages);
    for (slot = 0ul; slot < count; ++slot) {
        if (stages[slot].color_op == V9X_D3DTOP_DISABLE) {
            break;
        }
        if (stages[slot].color_op == V9X_D3D_FF9_TOP_BUMPENVMAP ||
            stages[slot].color_op == V9X_D3D_FF9_TOP_BUMPENVMAPLUMINANCE) {
            return 0;
        }
    }
    /* A stage with no texture reads white, as fixed function does; the
     * engine's unbound sampler would read (0, 0, 0, 1). */
    for (slot = 0ul; slot < count; ++slot) {
        if (context->ddi8_stage_texture[slot] == 0ul) {
            white |= 1ul << slot;
        }
    }
    dwords = v9x_d3d_ps_fixed_white(stages, count,
                                    context->specular_enable != 0ul, white,
                                    tokens);
    if (dwords == 0ul) {
        return 0;
    }

    for (slot = 0ul; slot < V9X_D3D_FF9_PIXELS; ++slot) {
        if (v9x_d3d_ff9_pixel_dwords[slot] == dwords &&
            memcmp(v9x_d3d_ff9_pixel_tokens[slot], tokens,
                   dwords * sizeof(tokens[0])) == 0) {
            return &v9x_d3d_ff9_pixel[slot];
        }
    }
    slot = v9x_d3d_ff9_pixel_next;
    v9x_d3d_ff9_pixel_next = (slot + 1ul) % V9X_D3D_FF9_PIXELS;
    shader = &v9x_d3d_ff9_pixel[slot];
    v9x_d3d_ff9_pixel_dwords[slot] = 0ul;
    shader->program.inst = v9x_d3d_ff9_pixel_room[slot];
    shader->program.room = V9X_D3D_FF9_PIXEL_INSTS;
    shader->program.count = 0ul;
    if (v9x_sm_parse(tokens, dwords, &shader->program, &where) !=
        V9X_SM_OK) {
        return 0;
    }
    memcpy(v9x_d3d_ff9_pixel_tokens[slot], tokens,
           dwords * sizeof(tokens[0]));
    v9x_d3d_ff9_pixel_dwords[slot] = dwords;
    shader->owner = v9x_d3d_ff9_pixel;
    shader->handle = 0ul;
    if (++v9x_d3d_ps_serial == 0ul) {
        ++v9x_d3d_ps_serial;
    }
    shader->serial = v9x_d3d_ps_serial;
    return shader;
}

/* c0 the texture factor (D3DCOLOR, alpha on top) as r g b a in [0, 1],
 * c1 the same signed, 2x - 1 (v9x_d3d_ps_fixed_env's meaning). */
static void v9x_d3d_ff9_pixel_constants(DWORD factor)
{
    static const DWORD shift[4] = { 16ul, 8ul, 0ul, 24ul };
    DWORD k;

    for (k = 0ul; k < 4ul; ++k) {
        float value = (float)(long)((factor >> shift[k]) & 0xfful) / 255.0f;

        v9x_d3d_ff9_pixel_c[0][k] = value;
        v9x_d3d_ff9_pixel_c[1][k] = 2.0f * value - 1.0f;
    }
}

static void v9x_d3d_vs9_pieces(V9X_D3D_CONTEXT *context,
                               const V9X_D3D_ENGINE_OPS *ops,
                               const V9X_D3D_PS9_SHADER *shader9,
                               const V9X_VP_DECL *decl,
                               const V9X_DP2_DRAW *draw,
                               const BYTE *const *base_data,
                               const DWORD *base_bytes, DWORD at,
                               v9x_u32 depth);

/*
 * Resident draws (steps 3 and 4 of docs\plans\
 * ati-gcn-resident-vertex-buffers.md): the pool ids a resident draw read,
 * marked used with the stamp asked after it (v9x_d3d_vs9_piece), and how
 * many draws went each way, for the vp summary. Why a draw was not
 * resident: 0 the engine places no buffers, 1 the primitive (points),
 * 2 a stream not placed (DrawPrimitiveUP's among them), 3 a stride of
 * 0 or a stream not dword-aligned, 4 a stream shorter than the draw,
 * 5 the indices not placed, a negative base vertex or too short.
 */
#define V9X_D3D_VS9_RESIDENT_WHYS 6ul

static int v9x_d3d_vs9_piece(V9X_D3D_CONTEXT *context,
                             const V9X_D3D_ENGINE_OPS *ops,
                             const V9X_D3D_PS9_SHADER *shader9,
                             const V9X_VP_DECL *decl,
                             const V9X_DP2_DRAW *draw,
                             const BYTE *const *base_data,
                             const DWORD *base_bytes, DWORD at);

static DWORD v9x_d3d_vs9_resident_ids[V9X_D3D_VS9_STREAMS + 1ul];
static DWORD v9x_d3d_vs9_resident_id_count;
static DWORD v9x_d3d_vs9_resident_drawn;
static DWORD v9x_d3d_vs9_resident_why[V9X_D3D_VS9_RESIDENT_WHYS];

/* Three lines, past the DDI log's allowance: the pool's creates, refusals,
 * moves and waits; resident draws, locks, and draws not resident for a
 * stream or for indices; the other reasons (no claim, primitive, stride
 * or alignment, a short stream). Counts since the HAL loaded. */
static void v9x_d3d_vs9_resident_log(void)
{
    DWORD created;
    DWORD refused;
    DWORD renamed;
    DWORD waited;
    DWORD locked;

    v9x_d3d_vbres_counts(&created, &refused, &renamed, &waited, &locked);
    v9x_d3d_ddi7_log_always("vb-pool", created, refused, renamed, waited);
    v9x_d3d_ddi7_log_always("vb-draws", v9x_d3d_vs9_resident_drawn, locked,
                            v9x_d3d_vs9_resident_why[2],
                            v9x_d3d_vs9_resident_why[5]);
    v9x_d3d_ddi7_log_always("vb-why", v9x_d3d_vs9_resident_why[0],
                            v9x_d3d_vs9_resident_why[1],
                            v9x_d3d_vs9_resident_why[3],
                            v9x_d3d_vs9_resident_why[4]);
    /* The in-place fetch path's draws read where they are. */
    v9x_d3d_ddi7_log_always("vb-fetch", v9x_d3d_fetch_resident,
                            v9x_d3d_fetch_drawn, 0ul, 0ul);
    v9x_d3d_ddi7_log_always("vb-fwhy", v9x_d3d_fetch_resident_why[0],
                            v9x_d3d_fetch_resident_why[1],
                            v9x_d3d_fetch_resident_why[2],
                            v9x_d3d_fetch_resident_why[3]);
    /* Buffers moved to cached memory, back, made there, and refused it. */
    v9x_d3d_vbres_moves(&created, &refused, &renamed, &waited);
    v9x_d3d_ddi7_log_always("vb-cached", created, refused, renamed, waited);
}

/* The vertices a primitive count draws, 0 for a primitive this path does
 * not draw. */
static DWORD v9x_d3d_vs9_vertices(DWORD primitive, DWORD count)
{
    if (count == 0ul) {
        return 0ul;
    }
    switch (primitive) {
    case V9X_D3DPT_TRIANGLELIST:
        return count * 3ul;
    case V9X_D3DPT_TRIANGLESTRIP:
    case V9X_D3DPT_TRIANGLEFAN:
        return count + 2ul;
    case V9X_D3DPT_LINELIST:
        return count * 2ul;
    case V9X_D3DPT_LINESTRIP:
        return count + 1ul;
    default:
        return 0ul;
    }
}

/*
 * The draw description's resident half, when every stream the inputs read
 * and the indices (if any) are buffers the driver placed: each stream from
 * its block, the stream offset and the first (or base) vertex, with the
 * vertices its buffer holds from there; the indices from their block. 1
 * when filled (vs->resident set), else 0 and the copy path draws it, the
 * reason counted.
 */
static int v9x_d3d_vs9_resident(const V9X_D3D_CONTEXT *context,
                                const V9X_VP_STATE *vp,
                                const V9X_VP_DECL *decl, v9x_u32 op,
                                const DWORD *words, DWORD ff)
{
    V9X_D3D_VS9 *vs = &v9x_d3d_vs9_draw_desc;
    DWORD primitive = words[0];
    DWORD indexed = op == V9X_DP2OP_DRAWINDEXEDPRIMITIVE ? 1ul : 0ul;
    DWORD count = indexed != 0ul ? words[5] : words[2];
    DWORD vertices = v9x_d3d_vs9_vertices(primitive, count);
    DWORD first = 0ul;
    DWORD s;
    DWORD n;

    vs->resident = 0ul;
    v9x_d3d_vs9_resident_id_count = 0ul;
    if (!v9x_d3d_vbres_claimed()) {
        ++v9x_d3d_vs9_resident_why[0];
        return 0;
    }
    /* A point list, not indexed: its vertices read in place, its corners'
     * indices made on the CPU as the copy path makes them, in pieces
     * (v9x_d3d_vs9_resident_points). Fixed function's scaled points stay
     * refused, as there. */
    if (primitive == V9X_D3DPT_POINTLIST && indexed == 0ul && count != 0ul &&
        (ff == 0ul || context->point_scale == 0ul)) {
        vertices = count;
    }
    if (vertices == 0ul) {
        ++v9x_d3d_vs9_resident_why[1];
        return 0;
    }
    if (indexed != 0ul) {
        DWORD id = v9x_d3d_ddi8_pool(context, context->ddi8_indices);
        DWORD size = context->ddi8_index_stride;
        DWORD offset = 0ul;
        DWORD bytes = 0ul;

        v9x_d3d_vbres_shader_read(id);
        /* A negative base vertex would put a stream's start before its
         * buffer; the copy path rebases it. */
        if (id == 0ul || (size != 2ul && size != 4ul) ||
            (long)words[1] < 0l ||
            v9x_d3d_vbres_memory(id, &offset, &bytes) == 0 ||
            words[4] > bytes / size || vertices > bytes / size - words[4]) {
            ++v9x_d3d_vs9_resident_why[5];
            return 0;
        }
        vs->index_offset = offset + words[4] * size;
        vs->index_32 = size == 4ul ? 1ul : 0ul;
        vs->index_count = vertices;
        v9x_d3d_vs9_resident_ids[v9x_d3d_vs9_resident_id_count++] = id;
        first = words[1];
    } else {
        vs->index_count = 0ul;
        vs->index_32 = 0ul;
        first = words[1];
    }

    for (s = 0ul; s < V9X_D3D_VS9_STREAMS; ++s) {
        vs->stream_offset[s] = 0ul;
        vs->stream_records[s] = 0ul;
        vs->stream_stride[s] = 0ul;
        vs->stream_data[s] = 0;
        vs->stream_bytes[s] = 0ul;
    }
    for (n = 0ul; n < V9X_VP_VS_INPUT_REGS; ++n) {
        DWORD id;
        DWORD offset = 0ul;
        DWORD bytes = 0ul;
        DWORD stride;
        DWORD start;
        DWORD extent;

        if ((vs->inputs.inputs & (1ul << n)) == 0ul) {
            continue;
        }
        s = vs->inputs.stream[n];
        if (s >= V9X_VP_STREAMS || vp->streams[s].bound == 0u) {
            ++v9x_d3d_vs9_resident_why[2];
            return 0;
        }
        if (vs->stream_records[s] != 0ul) {
            continue;
        }
        id = (vp->stream_user & (1ul << s)) != 0ul
                 ? 0ul
                 : v9x_d3d_ddi8_pool(context, vp->stream_handle[s]);
        v9x_d3d_vbres_shader_read(id);
        if (id == 0ul || v9x_d3d_vbres_memory(id, &offset, &bytes) == 0) {
            ++v9x_d3d_vs9_resident_why[2];
            return 0;
        }
        stride = vp->streams[s].stride;
        extent = decl->extent[s] < stride ? decl->extent[s] : stride;
        if (stride == 0ul || extent == 0ul ||
            ((offset + vp->streams[s].offset) & 3ul) != 0ul ||
            (stride & 3ul) != 0ul) {
            ++v9x_d3d_vs9_resident_why[3];
            return 0;
        }
        /* From the first (or base) vertex: its records are the vertices
         * whose extent fits in what is left; a non-indexed draw needs all
         * of its own. */
        if (vp->streams[s].offset > bytes ||
            first > (bytes - vp->streams[s].offset) / stride) {
            ++v9x_d3d_vs9_resident_why[4];
            return 0;
        }
        start = vp->streams[s].offset + first * stride;
        if (bytes - start < extent) {
            ++v9x_d3d_vs9_resident_why[4];
            return 0;
        }
        vs->stream_records[s] = (bytes - start - extent) / stride + 1ul;
        if (indexed == 0ul && vs->stream_records[s] < vertices) {
            ++v9x_d3d_vs9_resident_why[4];
            return 0;
        }
        vs->stream_offset[s] = offset + start;
        vs->stream_stride[s] = stride;
        v9x_d3d_vs9_resident_ids[v9x_d3d_vs9_resident_id_count++] = id;
    }

    vs->indices = 0;
    vs->vertex_count = indexed != 0ul ? 1ul : vertices;
    vs->resident = 1ul;
    return 1;
}

/*
 * A resident point list, in pieces as long as the corners' 16-bit indices
 * reach (v9x_vp_point_piece): each from its own first vertex in every
 * stream's buffer. A list past one piece went to the copy path before,
 * which reads the vertices back on the CPU, from write-combined memory:
 * 3DMark03 sent 1,239 of them (docs\decisions\2026-12-26-gcn-long-point-
 * lists-in-place.md).
 */
static void v9x_d3d_vs9_resident_points(V9X_D3D_CONTEXT *context,
                                        const V9X_D3D_ENGINE_OPS *ops,
                                        const V9X_D3D_PS9_SHADER *shader9,
                                        const V9X_VP_DECL *decl,
                                        const V9X_DP2_DRAW *draw, DWORD at)
{
    V9X_D3D_VS9 *vs = &v9x_d3d_vs9_draw_desc;
    V9X_DP2_DRAW piece = *draw;
    DWORD left = draw->count;
    DWORD s;

    while (left != 0ul) {
        piece.count = v9x_vp_point_piece(left, V9X_D3D_FETCH_INDICES);
        piece.vertex_count = piece.count;
        vs->vertex_count = piece.count;
        (void)v9x_d3d_vs9_piece(context, ops, shader9, decl, &piece, 0, 0,
                                at);
        left -= piece.count;
        for (s = 0ul; left != 0ul && s < V9X_D3D_VS9_STREAMS; ++s) {
            if (vs->stream_records[s] != 0ul) {
                vs->stream_offset[s] += piece.count * vs->stream_stride[s];
                vs->stream_records[s] -= piece.count;
            }
        }
    }
}

/*
 * The frame grab's vertex shader half (diagnostic, docs\issues\2026-12-23-
 * cezanne-gta-sa-characters-untextured.md): with hardware vertex processing
 * the draw log above sees no transformed vertices, and the program is the
 * application's. While a grab is armed, the first draw under each of its
 * programs is appended to V9X_DIAG_VSLOG_BIN: the header below, then the
 * tokens, the declaration's elements, c0-c255, i0-i15, b0-b15, the
 * fixed-function state (the fog states among it) and the first bytes of
 * each stream. tools\diag\vslog.py reads it.
 */
#define V9X_D3D_VSLOG_MAGIC        0x474f4c56ul  /* "VLOG" */
#define V9X_D3D_VSLOG_HEADER_WORDS 40u
#define V9X_D3D_VSLOG_PROGRAMS     64u
#define V9X_D3D_VSLOG_STREAM_BYTES 512ul

static DWORD v9x_d3d_vslog_serials[V9X_D3D_VSLOG_PROGRAMS];
static DWORD v9x_d3d_vslog_count;

static void v9x_d3d_vslog_draw(const V9X_D3D_CONTEXT *context,
                               const V9X_VP_STATE *vp,
                               const V9X_VP_DECL *decl,
                               const v9x_u32 *tokens, DWORD dwords,
                               DWORD serial, v9x_u32 op, const DWORD *words)
{
    DWORD header[V9X_D3D_VSLOG_HEADER_WORDS];
    const BYTE *data[2];
    DWORD bytes[2];
    DWORD written = 0ul;
    DWORD n;
    HANDLE file;

    if (v9x_hal == 0 || v9x_hal->d3d_diagnostics.frame_grab_remaining == 0ul) {
        v9x_d3d_vslog_count = 0ul;
        return;
    }
    for (n = 0ul; n < v9x_d3d_vslog_count; ++n) {
        if (v9x_d3d_vslog_serials[n] == serial) {
            return;
        }
    }
    if (v9x_d3d_vslog_count >= V9X_D3D_VSLOG_PROGRAMS) {
        return;
    }
    file = v9x_debug_file(V9X_DIAG_VSLOG_BIN, FILE_SHARE_READ,
                          v9x_d3d_vslog_count == 0ul ? CREATE_ALWAYS
                                                     : OPEN_ALWAYS,
                          FILE_ATTRIBUTE_NORMAL);
    v9x_d3d_vslog_serials[v9x_d3d_vslog_count++] = serial;
    if (file == INVALID_HANDLE_VALUE || file == 0) {
        return;
    }
    SetFilePointer(file, 0l, 0, FILE_END);

    for (n = 0ul; n < V9X_D3D_VSLOG_HEADER_WORDS; ++n) {
        header[n] = 0ul;
    }
    /* The streams as the CPU path reads them; a user one is the call's
     * own and is left out. */
    for (n = 0ul; n < 2ul; ++n) {
        data[n] = 0;
        bytes[n] = 0ul;
        if (vp->streams[n].bound != 0u &&
            (vp->stream_user & (1ul << n)) == 0ul) {
            data[n] = v9x_d3d_ddi8_buffer(context, vp->stream_handle[n],
                                          V9X_D3D_PROBE_STREAM, &bytes[n]);
        }
        header[28ul + 4ul * n] = vp->streams[n].offset;
        header[29ul + 4ul * n] = vp->streams[n].stride;
        header[30ul + 4ul * n] = bytes[n];
        if (data[n] == 0 || vp->streams[n].offset >= bytes[n]) {
            bytes[n] = 0ul;
        } else {
            data[n] += vp->streams[n].offset;
            bytes[n] -= vp->streams[n].offset;
            if (bytes[n] > V9X_D3D_VSLOG_STREAM_BYTES) {
                bytes[n] = V9X_D3D_VSLOG_STREAM_BYTES;
            }
        }
        header[31ul + 4ul * n] = bytes[n];
    }
    header[0] = V9X_D3D_VSLOG_MAGIC;
    header[1] = V9X_D3D_VSLOG_HEADER_WORDS;
    header[2] = serial;
    header[3] = dwords;
    header[4] = decl->count;
    header[5] = sizeof(vp->tnl);
    header[6] = op;
    for (n = 0ul; n < (op == V9X_DP2OP_DRAWPRIMITIVE ? 3ul : 6ul); ++n) {
        header[7ul + n] = words[n];
    }
    header[13] = context->fog_enable;
    header[14] = context->fog_color;
    header[15] = context->fog_table.mode;
    header[16] = context->fog_table.start;
    header[17] = context->fog_table.end;
    header[18] = context->fog_table.density;
    header[19] = context->ddi8_ps;
    header[20] = context->viewport_width;
    header[21] = context->viewport_height;
    header[22] = context->texture_factor;
    (void)WriteFile(file, header, sizeof(header), &written, 0);
    (void)WriteFile(file, tokens, dwords * 4ul, &written, 0);
    (void)WriteFile(file, decl->elements,
                    decl->count * sizeof(decl->elements[0]), &written, 0);
    (void)WriteFile(file, vp->vs_const, sizeof(vp->vs_const), &written, 0);
    (void)WriteFile(file, vp->vs_int, sizeof(vp->vs_int), &written, 0);
    (void)WriteFile(file, vp->vs_bool, sizeof(vp->vs_bool), &written, 0);
    (void)WriteFile(file, &vp->tnl, sizeof(vp->tnl), &written, 0);
    for (n = 0ul; n < 2ul; ++n) {
        if (bytes[n] != 0ul) {
            (void)WriteFile(file, data[n], bytes[n], &written, 0);
        }
    }
    (void)CloseHandle(file);
}

/*
 * Why a draw found no pixel program, each distinct state once: the shader
 * handle (0: the stages', which v9x_d3d_ff9_pixel_shader could not
 * express), whether under a vertex shader, and for the stages it reads
 * the ops, the arguments and which have a texture. AquaMark 3 lost 2.8
 * million draws a run here with nothing to say which (docs\issues\
 * 2026-12-24-t630-aquamark3-scenes-wrong.md).
 */
#define V9X_D3D_VS9_LOST_STATES 24u
#define V9X_D3D_VS9_LOST_WORDS  8u

static DWORD v9x_d3d_vs9_lost[V9X_D3D_VS9_LOST_STATES]
                             [V9X_D3D_VS9_LOST_WORDS];
static DWORD v9x_d3d_vs9_lost_count;

static void v9x_d3d_vs9_log_lost(const V9X_D3D_CONTEXT *context,
                                 DWORD under_vs)
{
    V9X_D3D_STATE_STAGE stages[V9X_D3D_PS_FIXED_STAGES];
    DWORD state[V9X_D3D_VS9_LOST_WORDS];
    DWORD n;

    if (v9x_d3d_vs9_lost_count >= V9X_D3D_VS9_LOST_STATES) {
        return;
    }
    for (n = 0ul; n < V9X_D3D_VS9_LOST_WORDS; ++n) {
        state[n] = 0ul;
    }
    state[0] = context->ddi8_ps;
    state[1] = under_vs;
    if (context->ddi8_ps == 0ul) {
        v9x_d3d_stage_list(context, stages);
        for (n = 0ul; n < V9X_D3D_PS_FIXED_STAGES && n < 3ul; ++n) {
            state[1] |= context->ddi8_stage_texture[n] != 0ul
                            ? 0x10ul << n : 0ul;
            state[2] |= (stages[n].color_op & 0xfful) << (8ul * n);
            state[3] |= (stages[n].alpha_op & 0xfful) << (8ul * n);
            state[4ul + n] = (stages[n].color_arg1 & 0xfful) |
                             ((stages[n].color_arg2 & 0xfful) << 8) |
                             ((stages[n].alpha_arg1 & 0xfful) << 16) |
                             ((stages[n].alpha_arg2 & 0xfful) << 24);
            state[7] |= ((stages[n].color_arg0 & 0xful) |
                         ((stages[n].alpha_arg0 & 0xful) << 4)) << (8ul * n);
        }
    }
    for (n = 0ul; n < v9x_d3d_vs9_lost_count; ++n) {
        if (memcmp(v9x_d3d_vs9_lost[n], state, sizeof(state)) == 0) {
            return;
        }
    }
    memcpy(v9x_d3d_vs9_lost[v9x_d3d_vs9_lost_count++], state, sizeof(state));
    v9x_d3d_log_line(V9X_D3D_DDI7_LOG, "dx9-lost", state[0], state[1],
                     state[2], state[3]);
    v9x_d3d_log_line(V9X_D3D_DDI7_LOG, "dx9-lost-arg", state[4], state[5],
                     state[6], state[7]);
}

/* Vertex `vertex`'s position (the declaration's first element) for the
 * draw log: projected by the MVP rows as x/w, y/w, w under fixed-function
 * vertices, as the stream holds it under a vertex shader. */
static void v9x_d3d_vs9_drawlog_corner(const BYTE *data, DWORD bytes,
                                       DWORD stride, DWORD offset,
                                       DWORD vertex, DWORD under_vs,
                                       DWORD out[3])
{
    const float (*rows)[4] = (const float (*)[4])v9x_d3d_ff9_block;
    union {
        DWORD bits;
        float value;
    } cell;
    float clip[4];
    float position[3];
    DWORD at = vertex * stride + offset;
    DWORD k;

    if (at + 12ul > bytes || at + 12ul < at) {
        return;
    }
    memcpy(position, data + at, sizeof(position));
    if (under_vs != 0ul) {
        memcpy(out, position, sizeof(position));
        return;
    }
    for (k = 0ul; k < 4ul; ++k) {
        const float *row = rows[V9X_R3D_TNL_VEC4_MVP + k];

        clip[k] = row[0] * position[0] + row[1] * position[1] +
                  row[2] * position[2] + row[3];
    }
    for (k = 0ul; k < 3ul; ++k) {
        cell.value = k == 2ul ? clip[3]
                              : (clip[3] != 0.0f ? clip[k] / clip[3] : 0.0f);
        out[k] = cell.bits;
    }
}

/*
 * The draw log's record of a draw whose vertices the GPU transforms, which
 * v9x_d3d_drawlog_record never sees (kind FBh, tools\diag\drawlog.py):
 * lost non-zero when no pixel program was found. Word 1: the kind, flags
 * (1 under a vertex shader, 2 lost), the primitive. Then the count, the
 * vertex shader's serial, the stages' colour ops, the pixel shader; 8 the
 * alpha ops, 9-13 stage 0's and 1's texture handles and sizes and their
 * address modes, 16-27 four corners, 28-31 the factor, viewport, alpha
 * test and fog.
 */
static void v9x_d3d_vs9_drawlog(const V9X_D3D_DP2_USER *user, v9x_u32 op,
                                const DWORD *words, const V9X_VP_DECL *decl,
                                DWORD serial, DWORD under_vs, DWORD lost)
{
    const V9X_D3D_CONTEXT *context = user->context;
    const V9X_VP_STATE *vp = (const V9X_VP_STATE *)context->vp;
    DWORD *record = v9x_d3d_drawlog_slot(context);
    V9X_D3D_STATE_STAGE stages[V9X_D3D_PS_FIXED_STAGES];
    const BYTE *data;
    const BYTE *indices = 0;
    DWORD bytes = 0ul;
    DWORD index_bytes = 0ul;
    DWORD stream;
    DWORD n;

    if (record == 0) {
        return;
    }
    record[1] = 0xfbul | (((under_vs != 0ul ? 1ul : 0ul) |
                           (lost != 0ul ? 2ul : 0ul)) << 8) |
                ((words[0] & 0xfful) << 16);
    record[2] = op == V9X_DP2OP_DRAWPRIMITIVE ? words[2] : words[5];
    record[3] = serial;
    record[5] = context->ddi8_ps;
    v9x_d3d_stage_list(context, stages);
    record[8] = 0ul;
    for (n = 0ul; n < 3ul; ++n) {
        record[4] |= (stages[n].color_op & 0xfful) << (8ul * n);
        record[8] |= (stages[n].alpha_op & 0xfful) << (8ul * n);
    }
    for (n = 9ul; n < 14ul; ++n) {
        record[n] = 0ul;
    }
    for (n = 0ul; n < 2ul; ++n) {
        const V9X_D3D_SURFACE_HANDLE *entry =
            v9x_d3d_ddi7_surface(context, context->ddi8_stage_texture[n]);

        record[9ul + 2ul * n] = context->ddi8_stage_texture[n];
        if (entry != 0 && entry->surface != 0) {
            const V9X_DD_SURFACE_LCL *surface =
                (const V9X_DD_SURFACE_LCL *)entry->surface;

            record[10ul + 2ul * n] = (DWORD)surface->lpGbl->wWidth |
                                     ((DWORD)surface->lpGbl->wHeight << 16);
        }
        record[13] |= ((context->ddi8_ps_stage[n].address_u & 0xful) |
                       ((context->ddi8_ps_stage[n].address_v & 0xful) << 4) |
                       ((context->ddi8_ps_stage[n].texcoord & 0xful) << 8) |
                       ((context->ddi8_ps_stage[n].transform & 0xful) << 12))
                      << (16ul * n);
    }
    record[28] = context->texture_factor;
    record[29] = context->viewport_width;
    record[30] = context->alpha_test_enable;
    record[31] = context->fog_enable;

    if (decl == 0 || decl->count == 0ul) {
        return;
    }
    stream = decl->elements[0].stream;
    if (stream >= V9X_VP_STREAMS || vp->streams[stream].bound == 0u) {
        return;
    }
    if ((vp->stream_user & (1ul << stream)) != 0ul) {
        data = user->call_vertices;
        bytes = user->call_vertex_count * vp->streams[stream].stride;
    } else {
        data = v9x_d3d_ddi8_buffer((V9X_D3D_CONTEXT *)context,
                                   vp->stream_handle[stream],
                                   V9X_D3D_PROBE_STREAM, &bytes);
    }
    if (data == 0 || vp->streams[stream].offset >= bytes) {
        return;
    }
    if (op != V9X_DP2OP_DRAWPRIMITIVE) {
        indices = v9x_d3d_ddi8_buffer((V9X_D3D_CONTEXT *)context,
                                      context->ddi8_indices,
                                      V9X_D3D_PROBE_INDICES, &index_bytes);
        if (indices == 0) {
            return;
        }
    }
    for (n = 0ul; n < 4ul; ++n) {
        DWORD vertex = words[1] + n;

        if (indices != 0) {
            DWORD at = words[4] + n;

            if ((at + 1ul) * context->ddi8_index_stride > index_bytes) {
                return;
            }
            vertex = words[1] +
                     (context->ddi8_index_stride == 4ul
                          ? ((const v9x_u32 *)indices)[at]
                          : (DWORD)((const v9x_u16 *)indices)[at]);
        }
        v9x_d3d_vs9_drawlog_corner(data + vp->streams[stream].offset,
                                   bytes - vp->streams[stream].offset,
                                   vp->streams[stream].stride,
                                   decl->elements[0].offset, vertex,
                                   under_vs, &record[16ul + 3ul * n]);
    }
}

static int v9x_d3d_vs9_draw(V9X_D3D_DP2_USER *user, v9x_u32 op,
                            const DWORD *words)
{
    V9X_D3D_CONTEXT *context = user->context;
    V9X_VP_STATE *vp = (V9X_VP_STATE *)context->vp;
    V9X_D3D_VS9 *vs = &v9x_d3d_vs9_draw_desc;
    const V9X_D3D_ENGINE_OPS *ops;
    const V9X_D3D_PS9_SHADER *shader9;
    const V9X_VP_DECL *decl;
    const v9x_u32 *tokens = 0;
    const BYTE *base_data[V9X_D3D_VS9_STREAMS];
    DWORD base_bytes[V9X_D3D_VS9_STREAMS];
    V9X_DP2_DRAW draw;
    DWORD dwords = 0ul;
    DWORD serial = 0ul;
    DWORD s;
    DWORD n;
    DWORD *fate;
    V9X_D3D_TNL_LAYOUT ff_layout;
    v9x_u32 ff = V9X_VP_EMPTY;

    if (context->ddi9 == 0ul || vp == 0 ||
        context->pid != GetCurrentProcessId()) {
        return 0;
    }
    /* An engine without draw_shader9_vs draws hardware vertex processing
     * its own way, if at all: Haswell's vertex stage (v9x_d3d_vs_gpu_draw,
     * the T&L device), which the draw is left to. */
    ops = v9x_d3d_engine();
    if (ops == 0 || ops->draw_shader9_vs == 0) {
        return 0;
    }
    /* Under no function: fixed-function vertex work when the declaration
     * has untransformed positions (step 6). Transformed ones, which is
     * what software vertex processing sends, stay the CPU path's. */
    if (!v9x_vp_current_func(vp, &tokens, &dwords, &serial)) {
        decl = v9x_vp_current_decl(vp);
        ff = v9x_vp_ff_layout(vp, decl, &ff_layout);
        if (ff == V9X_VP_EMPTY) {
            return 0;
        }
        /* Under a function that was set but never kept: its vertices mean
         * nothing to fixed function. AquaMark 3's panels, drawn so in
         * pixel units under an identity matrix, covered the screen. */
        if (v9x_vp_func_unkept(vp)) {
            ++v9x_d3d_vs9_fate[0][V9X_D3D_VS9_PROGRAM];
            v9x_d3d_vs9_drawlog(user, op, words, 0, 0ul, 1ul, 1ul);
            return 1;
        }
    }
    fate = v9x_d3d_vs9_fate[tokens == 0 ? 1 : 0];
    v9x_d3d_dp2_draw_run();
    ops = v9x_d3d_engine();
    shader9 = context->ddi8_ps != 0ul
                  ? v9x_d3d_ps9_find(v9x_d3d_ps9_table,
                                     V9X_D3D_PS9_TABLE_SLOTS, context,
                                     context->ddi8_ps)
                  : 0;
    /* No pixel shader: the stages', as a program (step 6). */
    if (context->ddi8_ps == 0ul && ops != 0 && ops->draw_shader9_vs != 0 &&
        ops->draw_shader9 != 0) {
        shader9 = v9x_d3d_ff9_pixel_shader(ops, context);
    }
    if (ops == 0 || ops->draw_shader9_vs == 0 || ops->draw_shader9 == 0 ||
        shader9 == 0) {
        ++fate[V9X_D3D_VS9_NO_PATH];
        v9x_d3d_vs9_log_lost(context, tokens != 0 ? 1ul : 0ul);
        v9x_d3d_vs9_drawlog(user, op, words, 0, serial,
                            tokens != 0 ? 1ul : 0ul, 1ul);
        return 1;
    }
    if (tokens != 0) {
        vs->program = v9x_d3d_vs9_parse(vp, serial, tokens, dwords);
        vs->serial = serial;
        /* A vs_2_0: the engine takes it unrolled for this draw's
         * integer and boolean constants. */
        if (vs->program != 0 && vs->program->major == 2ul) {
            vs->program = v9x_d3d_vs9_unroll(vp, serial, vs->program,
                                             &vs->serial);
        }
        vs->constants = (const v9x_u32 (*)[4])vp->vs_const;
        vs->constants_version = vp->vs_const_version;
        decl = v9x_vp_current_decl(vp);
    } else {
        vs->program = ff == V9X_VP_OK ? v9x_d3d_ff9_prepare(vp, &ff_layout,
                                                            vs)
                                      : 0;
    }
    if (vs->program == 0 || decl == 0 ||
        v9x_vp_vs_inputs(vs->program, decl, &vs->inputs) != V9X_VP_OK) {
        DWORD kind = vs->program == 0 ? 0ul : decl == 0 ? 1ul : 2ul;

        ++fate[kind == 0ul ? V9X_D3D_VS9_PROGRAM
               : kind == 1ul ? V9X_D3D_VS9_DECL : V9X_D3D_VS9_INPUTS];
        if (v9x_d3d_vs9_why_logged[kind] < V9X_D3D_VS9_WHY_LOGGED) {
            ++v9x_d3d_vs9_why_logged[kind];
            /* Under an allowance of their own, past the DDI log's shared
             * 1,000 lines, which 3DMark03 has used before its first game
             * test. Program: the parse status, its token position, the
             * version (0 for a fixed-function build). Declaration: the
             * slot, FVF, parsed count and declarations with no slot.
             * Inputs: the input, the element count, the first two
             * elements' usage and index. */
            if (kind == 0ul) {
                v9x_d3d_log_line(
                    V9X_D3D_DDI7_LOG, "dx9-vs-why",
                    tokens != 0 ? v9x_d3d_vs9_parse_status : 0xfffffffful,
                    tokens != 0 ? v9x_d3d_vs9_parse_where : 0ul,
                    tokens != 0 ? tokens[0] : 0ul, 0ul);
            } else if (kind == 1ul) {
                v9x_d3d_log_line(V9X_D3D_DDI7_LOG, "dx9-vs-decl",
                                 vp->current,
                                 vp->fvf, v9x_vp_decls_parsed(vp),
                                 vp->full);
            } else {
                v9x_d3d_log_line(
                    V9X_D3D_DDI7_LOG, "dx9-vs-why", vs->inputs.missing,
                    decl->count,
                    ((DWORD)decl->elements[0].usage << 24) |
                        ((DWORD)decl->elements[0].usage_index << 16) |
                        ((DWORD)decl->elements[1].usage << 8) |
                        (DWORD)decl->elements[1].usage_index,
                    0ul);
            }
        }
        return 1;
    }
    vs->owner = vp;
    v9x_d3d_vs9_drawlog(user, op, words, decl, vs->serial,
                        tokens != 0 ? 1ul : 0ul, 0ul);
    if (tokens != 0) {
        v9x_d3d_vslog_draw(context, vp, decl, tokens, dwords, serial, op,
                           words);
    }

    /* The draw's range from its first input's stream; every stream the
     * inputs read is then cut to the same vertices. */
    for (n = 0ul; n < V9X_VP_VS_INPUT_REGS &&
                  (vs->inputs.inputs & (1ul << n)) == 0ul; ++n) {
    }
    if (n == V9X_VP_VS_INPUT_REGS ||
        (op != V9X_DP2OP_DRAWPRIMITIVE &&
         op != V9X_DP2OP_DRAWINDEXEDPRIMITIVE)) {
        V9X_D3D_VS9_SHAPE_IS(fate, n == V9X_VP_VS_INPUT_REGS
                                         ? V9X_D3D_VS9_SHAPE_NO_INPUT
                                         : V9X_D3D_VS9_SHAPE_OP);
        return 1;
    }
    /* Every buffer it reads placed by the driver: drawn where they are,
     * in one piece (steps 3 and 4 of docs\plans\
     * ati-gcn-resident-vertex-buffers.md). */
    if (v9x_d3d_vs9_resident(context, vp, decl, op, words,
                             tokens == 0 ? 1ul : 0ul)) {
        /* What the point splitter reads of a resident point list: its
         * vertices from 0, the base already in each stream's offset. */
        draw.primitive = words[0];
        draw.count = op == V9X_DP2OP_DRAWPRIMITIVE ? words[2] : words[5];
        draw.first = 0ul;
        draw.base = 0l;
        draw.indices = 0;
        draw.vertex_count = draw.count;
        draw.vertex_stride = 1ul;
        if (draw.primitive == V9X_D3DPT_POINTLIST) {
            v9x_d3d_vs9_resident_points(context, ops, shader9, decl, &draw,
                                        tokens == 0 ? 1ul : 0ul);
            return 1;
        }
        (void)v9x_d3d_vs9_piece(context, ops, shader9, decl, &draw, 0, 0,
                                tokens == 0 ? 1ul : 0ul);
        return 1;
    }
    for (s = 0ul; s < V9X_D3D_VS9_STREAMS; ++s) {
        vs->stream_data[s] = 0;
        vs->stream_bytes[s] = 0ul;
        vs->stream_stride[s] = 0ul;
    }
    for (n = 0ul; n < V9X_VP_VS_INPUT_REGS; ++n) {
        DWORD bytes = 0ul;
        const BYTE *data;

        if ((vs->inputs.inputs & (1ul << n)) == 0ul) {
            continue;
        }
        s = vs->inputs.stream[n];
        if (s >= V9X_VP_STREAMS || vp->streams[s].bound == 0u ||
            vs->stream_data[s] != 0) {
            if (s >= V9X_VP_STREAMS || vp->streams[s].bound == 0u) {
                V9X_D3D_VS9_SHAPE_IS(fate, V9X_D3D_VS9_SHAPE_STREAM);
                return 1;
            }
            continue;
        }
        /* SETSTREAMSOURCEUM's stream: the call's own vertices
         * (DrawPrimitiveUP), its stride apart, as the CPU path reads
         * them (v9x_d3d_ddi8_draw). */
        if ((vp->stream_user & (1ul << s)) != 0ul) {
            data = user->call_vertices;
            bytes = user->call_vertex_count * vp->streams[s].stride;
            if (data != 0 &&
                !v9x_d3d_dp2_readable(V9X_D3D_PROBE_VERTICES, data, bytes)) {
                data = 0;
            }
        } else {
            data = v9x_d3d_ddi8_buffer(context, vp->stream_handle[s],
                                       V9X_D3D_PROBE_STREAM, &bytes);
        }
        if (data == 0 || vp->streams[s].offset >= bytes) {
            V9X_D3D_VS9_SHAPE_IS(fate, V9X_D3D_VS9_SHAPE_STREAM);
            return 1;
        }
        vs->stream_data[s] = data + vp->streams[s].offset;
        vs->stream_bytes[s] = bytes - vp->streams[s].offset;
        vs->stream_stride[s] = vp->streams[s].stride;
    }

    /* The range and indices: the first input's stream bounds the vertex
     * numbers (each stream's own bound is checked below). */
    for (n = 0ul; (vs->inputs.inputs & (1ul << n)) == 0ul; ++n) {
    }
    s = vs->inputs.stream[n];
    draw.primitive = words[0];
    draw.vertices = vs->stream_data[s];
    draw.vertex_stride = vs->stream_stride[s] != 0ul
                             ? vs->stream_stride[s] : 1ul;
    draw.vertex_count = vs->stream_stride[s] != 0ul
                            ? vs->stream_bytes[s] / vs->stream_stride[s]
                            : 0xfffffffful;
    draw.base = 0l;
    draw.indices = 0;
    draw.index_count = 0ul;
    draw.index_bytes = 2ul;
    if (op == V9X_DP2OP_DRAWPRIMITIVE) {
        draw.first = words[1];
        draw.count = words[2];
    } else {
        DWORD index_bytes = 0ul;
        const BYTE *indices = v9x_d3d_ddi8_buffer(
            context, context->ddi8_indices, V9X_D3D_PROBE_INDICES,
            &index_bytes);

        if (indices == 0 || (context->ddi8_index_stride != 2ul &&
                             context->ddi8_index_stride != 4ul)) {
            V9X_D3D_VS9_SHAPE_IS(fate, V9X_D3D_VS9_SHAPE_INDICES);
            return 1;
        }
        draw.base = (v9x_s32)words[1];
        draw.first = words[4];
        draw.count = words[5];
        draw.indices = indices;
        draw.index_bytes = context->ddi8_index_stride;
        draw.index_count = index_bytes / context->ddi8_index_stride;
    }
    for (s = 0ul; s < V9X_D3D_VS9_STREAMS; ++s) {
        base_data[s] = vs->stream_data[s];
        base_bytes[s] = vs->stream_bytes[s];
    }
    v9x_d3d_vs9_pieces(context, ops, shader9, decl, &draw, base_data,
                       base_bytes, tokens == 0 ? 1ul : 0ul, 0u);
    return 1;
}

/* v9x_d3d_vs9_piece's answer for a draw too large for one go. */
#define V9X_D3D_VS9_TOO_LARGE 2

/*
 * Compaction (v9x_vp_compact): a piece's vertices gathered, stream by
 * stream, into one scratch area of V9X_D3D_VS9_COMPACT_BYTES, at their
 * own strides, at most V9X_D3D_VS9_COMPACT_VERTICES (a point's index,
 * vertex * 8 + corner, must stay 16 bits). The map covers every 16-bit
 * index.
 */
#define V9X_D3D_VS9_COMPACT_BYTES    (256ul * 1024ul)
#define V9X_D3D_VS9_COMPACT_VERTICES 8192ul
#define V9X_D3D_VS9_COMPACT_MAP      0x10000ul

static BYTE v9x_d3d_vs9_compact_bytes[V9X_D3D_VS9_COMPACT_BYTES];
static v9x_u16 v9x_d3d_vs9_compact_order[V9X_D3D_VS9_COMPACT_VERTICES];
static v9x_u32 v9x_d3d_vs9_compact_map[V9X_D3D_VS9_COMPACT_MAP];
static v9x_u32 v9x_d3d_vs9_compact_generation;

/*
 * The draw description's streams (each from the piece's first vertex)
 * replaced by the vertices v9x_d3d_fetch_indices names, in the order
 * they first appear, the indices renumbered to them. Each vertex's
 * extent bytes are copied (the declaration's reach into it); a stride of
 * 0 reads one vertex for all and is left as it is. 0 when they do not
 * fit.
 */
static int v9x_d3d_vs9_compact(const V9X_VP_DECL *decl,
                               const V9X_VP_FETCH_DRAW *split)
{
    V9X_D3D_VS9 *vs = &v9x_d3d_vs9_draw_desc;
    DWORD strides = 0ul;
    DWORD most;
    DWORD at = 0ul;
    DWORD s;
    v9x_u32 unique = 0ul;
    v9x_u32 k;

    for (s = 0ul; s < V9X_D3D_VS9_STREAMS; ++s) {
        if (vs->stream_data[s] != 0 && vs->stream_stride[s] != 0ul) {
            strides += vs->stream_stride[s];
        }
    }
    if (strides == 0ul) {
        return 0;
    }
    most = V9X_D3D_VS9_COMPACT_BYTES / strides;
    if (most > V9X_D3D_VS9_COMPACT_VERTICES) {
        most = V9X_D3D_VS9_COMPACT_VERTICES;
    }
    if (v9x_vp_compact(v9x_d3d_fetch_indices, split->index_count,
                       split->point_corners != 0ul ? 3ul : 0ul,
                       v9x_d3d_vs9_compact_map, V9X_D3D_VS9_COMPACT_MAP,
                       &v9x_d3d_vs9_compact_generation,
                       v9x_d3d_vs9_compact_order, most, &unique) !=
            V9X_VP_OK ||
        unique == 0ul) {
        return 0;
    }
    for (s = 0ul; s < V9X_D3D_VS9_STREAMS; ++s) {
        DWORD stride = vs->stream_stride[s];
        DWORD extent = decl->extent[s] < stride ? decl->extent[s] : stride;
        BYTE *to = v9x_d3d_vs9_compact_bytes + at;

        if (vs->stream_data[s] == 0 || stride == 0ul) {
            continue;
        }
        /* Whole dwords where the stride and extent allow (every
         * declaration type is a multiple of 4 bytes but UBYTE4 and the
         * 16-bit pairs, which still make whole dwords in a vertex), else
         * bytes: a byte loop was 7.6 % of 3DMark03 (the t630). */
        if ((stride & 3ul) == 0ul && (extent & 3ul) == 0ul) {
            for (k = 0ul; k < unique; ++k) {
                const DWORD *from = (const DWORD *)(
                    vs->stream_data[s] +
                    (DWORD)v9x_d3d_vs9_compact_order[k] * stride);
                DWORD *into = (DWORD *)(to + k * stride);
                DWORD b;

                for (b = 0ul; b < extent / 4ul; ++b) {
                    into[b] = from[b];
                }
            }
        } else {
            for (k = 0ul; k < unique; ++k) {
                const BYTE *from = vs->stream_data[s] +
                                   (DWORD)v9x_d3d_vs9_compact_order[k] *
                                       stride;
                DWORD b;

                for (b = 0ul; b < extent; ++b) {
                    to[k * stride + b] = from[b];
                }
            }
        }
        vs->stream_data[s] = to;
        vs->stream_bytes[s] = (unique - 1ul) * stride + extent;
        at += unique * stride;
    }
    vs->vertex_count = unique;
    return 1;
}

/*
 * One piece of a vertex shader draw: its range and indices (the fetch's),
 * each stream from base cut to the vertices it needs, the viewport, the
 * pixel half, and the engine's draw; counted in fate[at]. 1 counted,
 * V9X_D3D_VS9_TOO_LARGE for one too large in one go (more indices than
 * the fetch's room or a 16-bit span, or more bytes than the engine's
 * largest copy), which v9x_d3d_vs9_pieces halves.
 */
static int v9x_d3d_vs9_piece(V9X_D3D_CONTEXT *context,
                             const V9X_D3D_ENGINE_OPS *ops,
                             const V9X_D3D_PS9_SHADER *shader9,
                             const V9X_VP_DECL *decl,
                             const V9X_DP2_DRAW *draw,
                             const BYTE *const *base_data,
                             const DWORD *base_bytes, DWORD at)
{
    V9X_D3D_VS9 *vs = &v9x_d3d_vs9_draw_desc;
    DWORD *fate = v9x_d3d_vs9_fate[at];
    V9X_VP_FETCH_DRAW split;
    V9X_DP2_SINK walk;
    V9X_DP2_SINK sink;
    V9X_DP2_FVF layout;
    v9x_u32 status;
    DWORD s;
    DWORD n;
    int drawn;
    int compacted;

    /* A resident draw (v9x_d3d_vs9_resident) needs no range, rebase or
     * copy: the engine reads its buffers and indices where they are. */
    if (vs->resident != 0ul && draw->primitive == V9X_D3DPT_POINTLIST) {
        /* Resident points: the corners' indices made here, 16-bit, into
         * vertices read in place (vs->indices names them). */
        status = v9x_vp_fetch_points_lines(draw, v9x_d3d_fetch_indices,
                                           V9X_D3D_FETCH_INDICES, &split);
        vs->indices = v9x_d3d_fetch_indices;
        vs->index_count = split.index_count;
        vs->index_32 = 0ul;
    } else if (vs->resident != 0ul) {
        split.primitive = draw->primitive;
        split.point_corners = 0ul;
        split.index_count = vs->index_count;
        split.vertices = 0ul;
        split.first = 0ul;
        split.triangles = draw->primitive == V9X_D3DPT_TRIANGLELIST ||
                                  draw->primitive == V9X_D3DPT_TRIANGLESTRIP ||
                                  draw->primitive == V9X_D3DPT_TRIANGLEFAN
                              ? draw->count
                              : 0ul;
        status = V9X_VP_OK;
    } else {
        status = v9x_vp_fetch_draw(draw, v9x_d3d_fetch_indices,
                                   V9X_D3D_FETCH_INDICES, &split);
    }
    /* Points and lines: as two triangles a point (vi_vs.h's point mode)
     * and as lines. Fixed function's points with POINTSCALEENABLE are
     * not: its programs do not scale by distance. */
    if (status == V9X_VP_UNSUPPORTED &&
        (draw->primitive == V9X_D3DPT_POINTLIST ||
         draw->primitive == V9X_D3DPT_LINELIST ||
         draw->primitive == V9X_D3DPT_LINESTRIP)) {
        if (draw->primitive == V9X_D3DPT_POINTLIST && at != 0ul &&
            context->point_scale != 0ul) {
            V9X_D3D_VS9_SHAPE_IS(fate, V9X_D3D_VS9_SHAPE_POINTS);
            return 1;
        }
        status = v9x_vp_fetch_points_lines(draw, v9x_d3d_fetch_indices,
                                           V9X_D3D_FETCH_INDICES, &split);
    }
    if (status != V9X_VP_OK) {
        if (status == V9X_VP_UNSUPPORTED &&
            draw->primitive != V9X_D3DPT_TRIANGLEFAN) {
            return V9X_D3D_VS9_TOO_LARGE;
        }
        V9X_D3D_VS9_SHAPE_IS(
            fate, draw->primitive == V9X_D3DPT_POINTLIST
                      ? V9X_D3D_VS9_SHAPE_POINTS
                      : draw->primitive == V9X_D3DPT_LINELIST ||
                                draw->primitive == V9X_D3DPT_LINESTRIP
                            ? V9X_D3D_VS9_SHAPE_LINES
                            : V9X_D3D_VS9_SHAPE_RANGE);
        return 1;
    }
    /* Each stream from the first vertex, as much as the vertices need. */
    for (s = 0ul; vs->resident == 0ul && s < V9X_D3D_VS9_STREAMS; ++s) {
        DWORD stride = vs->stream_stride[s];
        DWORD need;

        vs->stream_data[s] = base_data[s];
        vs->stream_bytes[s] = base_bytes[s];
        if (vs->stream_data[s] == 0) {
            continue;
        }
        need = (split.vertices - 1ul) * stride + decl->extent[s];
        if (need > vs->stream_bytes[s] ||
            (split.first > 0ul && stride != 0ul &&
             split.first > (vs->stream_bytes[s] - need) / stride)) {
            V9X_D3D_VS9_SHAPE_IS(fate, V9X_D3D_VS9_SHAPE_SHORT);
            return 1;
        }
        vs->stream_data[s] += split.first * stride;
        vs->stream_bytes[s] = need;
    }
    if (vs->resident == 0ul) {
        vs->vertex_count = split.vertices;
        vs->indices = split.index_count != 0ul ? v9x_d3d_fetch_indices : 0;
        vs->index_count = split.index_count;
    }
    vs->primitive = split.primitive;
    if (context->viewport_set != 0ul) {
        vs->viewport[0] = (float)(long)context->viewport_x;
        vs->viewport[1] = (float)(long)context->viewport_y;
        vs->viewport[2] = (float)(long)context->viewport_width;
        vs->viewport[3] = (float)(long)context->viewport_height;
        vs->vport_rect[0] = context->viewport_x;
        vs->vport_rect[1] = context->viewport_y;
        vs->vport_rect[2] = context->viewport_x + context->viewport_width;
        vs->vport_rect[3] = context->viewport_y + context->viewport_height;
    } else {
        vs->viewport[0] = 0.0f;
        vs->viewport[1] = 0.0f;
        vs->viewport[2] = (float)(long)context->width;
        vs->viewport[3] = (float)(long)context->height;
        vs->vport_rect[0] = 0ul;
        vs->vport_rect[1] = 0ul;
        vs->vport_rect[2] = context->width;
        vs->vport_rect[3] = context->height;
    }
    vs->viewport[4] = context->zrange_set != 0ul
                          ? v9x_d3d_bits_float(context->zrange_min) : 0.0f;
    vs->viewport[5] = context->zrange_set != 0ul
                          ? v9x_d3d_bits_float(context->zrange_max) : 1.0f;
    /* A fog table replaces vertex fog: under one, Direct3D ignores the
     * factor the program writes. Without this a program writing 0 drew
     * solid fog colour (V9XD9's HwvsFogSkin, 2026-12-23). */
    vs->fog = 0ul;
    if (v9x_d3d_fog_table_active(context->fog_enable,
                                 &context->fog_table)) {
        vs->fog = v9x_d3d_fog_table_program(
            &context->fog_table, vs->viewport[5] - vs->viewport[4],
            vs->viewport[4], vs->fog_fig);
    }
    vs->cull = context->cull_mode;
    vs->z_clip = context->clipping;
    /* Points: each two triangles, placed by the VS. Their size is
     * POINTSIZE (or oPts), held to POINTSIZE_MIN and to POINTSIZE_MAX no
     * larger than the caps' MaxPointSize (v9x_dp2_point_size's rule);
     * a point and a line are not culled. */
    vs->points = 0ul;
    if (split.point_corners != 0ul) {
        float largest = v9x_d3d_bits_float(context->point_size_max);

        if (largest > V9X_D3D_CAPS9_MAX_POINT_SIZE) {
            largest = V9X_D3D_CAPS9_MAX_POINT_SIZE;
        }
        vs->points = V9X_D3D_VS9_POINTS |
                     (context->point_sprite != 0ul ? V9X_D3D_VS9_SPRITE
                                                   : 0ul);
        vs->point_fig[0] = vs->viewport[2] > 0.0f ? 1.0f / vs->viewport[2]
                                                  : 0.0f;
        vs->point_fig[1] = vs->viewport[3] > 0.0f ? 1.0f / vs->viewport[3]
                                                  : 0.0f;
        vs->point_fig[2] = v9x_d3d_bits_float(context->point_size_min);
        vs->point_fig[3] = largest;
        vs->point_fig[4] = v9x_d3d_bits_float(context->point_size);
    }
    if (split.point_corners != 0ul ||
        split.primitive == V9X_D3DPT_LINELIST ||
        split.primitive == V9X_D3DPT_LINESTRIP) {
        vs->cull = V9X_D3D_VS9_CULL_NONE;
    }

    /* The pixel half: the PS 2.0 batch's draw and shader. */
    for (n = 0ul; n < sizeof(walk); ++n) {
        ((BYTE *)&walk)[n] = 0u;
    }
    for (n = 0ul; n < sizeof(layout); ++n) {
        ((BYTE *)&layout)[n] = 0u;
    }
    v9x_d3d_ps9_begin(ops, context, shader9, &layout, &walk, &sink);
    /* The stages' program reads its own constants, not the application's
     * pixel shader constants; made every draw (version 0), being two. */
    if (context->ddi8_ps == 0ul) {
        v9x_d3d_ff9_pixel_constants(context->texture_factor);
        v9x_d3d_ps9_batch.shader.constants =
            (const float (*)[4])v9x_d3d_ff9_pixel_c;
        v9x_d3d_ps9_batch.shader.constants_version = 0ul;
    }
    /* An indexed piece whose vertex span is more than twice its indices
     * names at least half vertices it does not use: compacted first, so
     * the engine copies only the used ones (each draw copies its
     * vertices; v9x_d3d_vi_arena_bytes was 7.4 % of 3DMark03 on the
     * t630, with these spans among them). */
    compacted = vs->resident == 0ul && split.index_count != 0ul &&
                split.vertices / 2ul > split.index_count &&
                v9x_d3d_vs9_compact(decl, &split);
    v9x_d3d_flip_guard(ops, v9x_d3d_ps9_batch.draw.target.offset);
    drawn = ops->draw_shader9_vs(&v9x_d3d_ps9_batch.draw,
                                 &v9x_d3d_ps9_batch.shader, vs);
    /* Too many vertex bytes in one go: an indexed piece's vertices
     * compacted to those its indices name, and offered again; one still
     * too large is halved by v9x_d3d_vs9_pieces. */
    if (drawn == V9X_D3D_FETCH_TOO_LARGE && vs->resident == 0ul &&
        split.index_count != 0ul && !compacted &&
        v9x_d3d_vs9_compact(decl, &split)) {
        drawn = ops->draw_shader9_vs(&v9x_d3d_ps9_batch.draw,
                                     &v9x_d3d_ps9_batch.shader, vs);
    }
    if (drawn == V9X_D3D_FETCH_TOO_LARGE && vs->resident == 0ul) {
        return V9X_D3D_VS9_TOO_LARGE;
    }
    /* A resident draw submitted: its buffers are read until the stamp
     * asked now passes (vi_cp.c says why after). */
    if (drawn > 0 && vs->resident != 0ul) {
        DWORD stamp = v9x_d3d_vbres_stamp();

        for (n = 0ul; n < v9x_d3d_vs9_resident_id_count; ++n) {
            v9x_d3d_vbres_used(v9x_d3d_vs9_resident_ids[n], stamp);
        }
        ++v9x_d3d_vs9_resident_drawn;
    }
    if (drawn < 0) {
        ++fate[V9X_D3D_VS9_ENGINE];
        ++v9x_d3d_vs9_engine_why[at]
                                [-drawn < (int)V9X_D3D_VS9_ENGINE_WHYS
                                     ? -drawn - 1
                                     : V9X_D3D_VS9_ENGINE_WHYS - 1ul];
    } else if (drawn == 0) {
        ++fate[V9X_D3D_VS9_FAILED];
    } else {
        ++fate[V9X_D3D_VS9_DRAWN];
        v9x_d3d_ps9_state(context)->triangles += split.triangles;
    }
    return 1;
}

static int v9x_d3d_vs9_halves(V9X_D3D_CONTEXT *context,
                              const V9X_D3D_ENGINE_OPS *ops,
                              const V9X_D3D_PS9_SHADER *shader9,
                              const V9X_VP_DECL *decl,
                              const V9X_DP2_DRAW *draw,
                              const BYTE *const *base_data,
                              const DWORD *base_bytes, DWORD at,
                              v9x_u32 depth);

/*
 * A vertex shader draw in pieces, as v9x_d3d_ps9_pieces cuts a shader
 * draw: a list or strip too large for one go halved (a strip at an even
 * triangle, so each piece keeps its winding; a fan not cut), each half
 * offered again, to V9X_D3D_PS9_PIECE_DEPTH halvings. The fates count
 * pieces as the engine was offered them; a draw with any piece still too
 * large counts once, as the engine's V9X_D3D_FETCH_TOO_LARGE (3DMark03's
 * first run of this counted every such piece: 436,036).
 */
static void v9x_d3d_vs9_pieces(V9X_D3D_CONTEXT *context,
                               const V9X_D3D_ENGINE_OPS *ops,
                               const V9X_D3D_PS9_SHADER *shader9,
                               const V9X_VP_DECL *decl,
                               const V9X_DP2_DRAW *draw,
                               const BYTE *const *base_data,
                               const DWORD *base_bytes, DWORD at,
                               v9x_u32 depth)
{
    if (v9x_d3d_vs9_halves(context, ops, shader9, decl, draw, base_data,
                           base_bytes, at, depth)) {
        ++v9x_d3d_vs9_fate[at][V9X_D3D_VS9_ENGINE];
        ++v9x_d3d_vs9_engine_why[at][(DWORD)(-V9X_D3D_FETCH_TOO_LARGE) - 1ul];
    }
}

/* v9x_d3d_vs9_pieces' halving: nonzero when some piece stayed too
 * large. */
static int v9x_d3d_vs9_halves(V9X_D3D_CONTEXT *context,
                              const V9X_D3D_ENGINE_OPS *ops,
                              const V9X_D3D_PS9_SHADER *shader9,
                              const V9X_VP_DECL *decl,
                              const V9X_DP2_DRAW *draw,
                              const BYTE *const *base_data,
                              const DWORD *base_bytes, DWORD at,
                              v9x_u32 depth)
{
    V9X_DP2_DRAW half;
    v9x_u32 first;
    int left;

    if (v9x_d3d_vs9_piece(context, ops, shader9, decl, draw, base_data,
                          base_bytes, at) != V9X_D3D_VS9_TOO_LARGE) {
        return 0;
    }
    first = draw->count / 2ul;
    if (draw->primitive == V9X_D3DPT_TRIANGLESTRIP) {
        first &= ~1ul;
    }
    if (depth >= V9X_D3D_PS9_PIECE_DEPTH || first == 0ul ||
        draw->primitive == V9X_D3DPT_TRIANGLEFAN) {
        return 1;
    }
    half = *draw;
    half.count = first;
    left = v9x_d3d_vs9_halves(context, ops, shader9, decl, &half, base_data,
                              base_bytes, at, depth + 1u);
    /* The second half starts past the first's vertices (or indices): 3 a
     * listed triangle, 2 a listed line, 1 a point or a strip's step. */
    half = *draw;
    half.first = draw->first +
                 (draw->primitive == V9X_D3DPT_TRIANGLELIST ? 3ul * first
                  : draw->primitive == V9X_D3DPT_LINELIST   ? 2ul * first
                                                            : first);
    half.count = draw->count - first;
    if (v9x_d3d_vs9_halves(context, ops, shader9, decl, &half, base_data,
                           base_bytes, at, depth + 1u)) {
        left = 1;
    }
    return left;
}

/* 1 when the engine translates DirectX 9's vertex functions itself: the GCN
 * chips' draw_shader9_vs, which v9x_d3d_vs9_draw feeds from the functions
 * and declarations d3d_vp.c keeps. */
static int v9x_d3d_vs9_engine_translates(void)
{
    const V9X_D3D_ENGINE_OPS *ops = v9x_d3d_engine();

    return ops != 0 && ops->draw_shader9_vs != 0;
}

static void v9x_d3d_ddi8_draw(V9X_D3D_DP2_USER *user, v9x_u32 op,
                              const DWORD *words)
{
    V9X_D3D_CONTEXT *context = user->context;
    V9X_D3D_DIAGNOSTICS *d = &v9x_hal->d3d_diagnostics;
    const V9X_DP2_FVF *saved_fvf = user->fvf;
    const V9X_DP2_FVF *saved_layout = user->layout;
    const V9X_D3D_TNL_LAYOUT *saved_tnl = user->tnl_layout;
    V9X_D3D_TNL_LAYOUT tnl_layout;
    int tnl = 0;
    int cpu = 0;
    V9X_DP2_FVF layout;
    V9X_DP2_DRAW draw;
    V9X_DP2_RESULT result;
    const BYTE *stream;
    DWORD stream_bytes = 0ul;
    DWORD stride;
    DWORD offset = 0ul;
    v9x_u32 status;
    const V9X_D3D_ENGINE_OPS *ops = 0;
    const V9X_D3D_PS_SHADER *shader = 0;
    const V9X_D3D_PS9_SHADER *shader9 = 0;
    V9X_DP2_SINK shader_sink;
    const V9X_VS11_PROGRAM *vs_program;
    int vs_dropped;

    /* DirectX 9's function and declaration, paired at the draw. Not on an
     * engine that translates them itself: this parser's refusal is no
     * reason to drop a draw there, and it dropped every one (GTA San
     * Andreas on M-VEYK4N lost all its people, 2026-12-28). With none
     * paired, the state names no shader and the test below passes. */
    if (context->ddi9 != 0ul && !v9x_d3d_vs9_engine_translates()) {
        const V9X_D3D_VS_STATE *vs = v9x_d3d_vs_state(context);

        if (vs->dirty9 != 0ul ||
            (vs->handle != 0ul &&
             v9x_d3d_vs_find(context, vs->handle, vs->decl) == 0)) {
            v9x_d3d_vs9_select(context);
        }
    }
    /* Under a vertex shader whose program did not parse: not drawn. */
    vs_program = v9x_d3d_vs_current(context, &vs_dropped);
    if (vs_dropped || (vs_program != 0 &&
                       (context->tnl == 0 ||
                        context->pid != GetCurrentProcessId()))) {
        ++v9x_d3d_vs_state(context)->dropped;
        return;
    }

    /* Under a vertex shader function (hardware vertex processing): the
     * engine's, or not drawn. */
    if (v9x_d3d_vs9_draw(user, op, words)) {
        return;
    }

    /* Under a 2.0 shader (DDI 9, step 4b): drawn when the engine runs
     * them, else counted and not drawn. */
    if (context->ddi9 != 0ul && context->ddi8_ps != 0ul) {
        shader9 = v9x_d3d_ps9_find(v9x_d3d_ps9_table,
                                   V9X_D3D_PS9_TABLE_SLOTS, context,
                                   context->ddi8_ps);
        if (shader9 != 0) {
            ops = v9x_d3d_engine();
            if (ops == 0 || ops->draw_shader9 == 0 || ops->limits == 0) {
                ++v9x_d3d_ps9_state(context)->dropped;
                return;
            }
        }
    }

    /* A 1.1 program kept on both tables (v9x_d3d_ddi8_create_shaders):
     * untransformed vertices, a vertex shader's or the fixed function's,
     * take it from the 1.1 table, whose kernels the vertex stage draws
     * them under; transformed ones stay on the 2.0 table's path, if
     * that draws them in place. */
    if (shader9 != 0 && shader9->program.major == 1ul &&
        shader9->program.minor == 1ul &&
        (vs_program != 0 || ops->draw_shader9_fetch == 0 ||
         (context->ddi8_fvf != 0ul &&
          (context->ddi8_fvf & 0x00eul) != 0x004ul /* XYZRHW */))) {
        shader = v9x_d3d_ps_find(v9x_d3d_ps_table, V9X_D3D_PS_TABLE_SLOTS,
                                 context, context->ddi8_ps);
        if (shader != 0) {
            shader9 = 0;
        }
    }
    /* Under a shader: drawn when the engine runs shaders and the table
     * holds this one, else counted and described. */
    if (shader9 != 0) {
        /* Drawn below, through v9x_d3d_ps9_begin. */
    } else if (context->ddi8_ps != 0ul) {
        ops = v9x_d3d_engine();
        if (ops != 0 && ops->draw_shader != 0) {
            shader = v9x_d3d_ps_find(v9x_d3d_ps_table,
                                     V9X_D3D_PS_TABLE_SLOTS, context,
                                     context->ddi8_ps);
        }
        if (shader == 0) {
            v9x_d3d_ddi8_shader_draw(context, op, words);
            return;
        }
    } else {
        /* A fixed-function stage on a cube: the stages' own program,
         * where the engine runs shaders and they translate. */
        ops = v9x_d3d_engine();
        shader = v9x_d3d_ps_fixed_shader(ops, context);
    }
    /* Under a vertex shader: its program on the CPU, the vertices it
     * writes drawn as the runtime's own (v9x_d3d_cpu_draw). */
    if (vs_program != 0 &&
        v9x_dp2_fvf_layout(shader9 != 0 ? V9X_D3D_TNL_CPU_FVF9
                                        : V9X_D3D_TNL_CPU_FVF, &layout)) {
        cpu = 1;
        tnl_layout.stride = context->ddi8_stream_stride;
    } else if (vs_program != 0) {
        ++v9x_d3d_vs_state(context)->dropped;
        return;
    } else if (v9x_d3d_ddi9_layouts_of(context)->current !=
        V9X_D3D_DDI9_LAYOUT_NONE) {
        layout = v9x_d3d_ddi9_layouts_of(context)->layout[
            v9x_d3d_ddi9_layouts_of(context)->current];
    } else if (context->ddi8_fvf != 0ul && context->tnl != 0 &&
               context->pid == GetCurrentProcessId() &&
               !v9x_dp2_fvf_layout(context->ddi8_fvf, &layout) &&
               v9x_d3d_tnl_layout(context->ddi8_fvf, &tnl_layout) &&
               (shader != 0 || shader9 != 0 || V9X_D3D_TNL_ALL_CPU ||
                v9x_d3d_tnl_blends(
                    &((V9X_D3D_TNL_BLOCK *)context->tnl)->state,
                    &tnl_layout) ||
                v9x_d3d_tnl_clips(
                    &((V9X_D3D_TNL_BLOCK *)context->tnl)->state)) &&
               v9x_dp2_fvf_layout(shader9 != 0 ? V9X_D3D_TNL_CPU_FVF9
                                               : V9X_D3D_TNL_CPU_FVF,
                                  &layout)) {
        /* Object-space vertices under a shader, blended, or clipped to a
         * user plane: transformed on the CPU (v9x_d3d_cpu_draw); `layout`
         * is what that writes. */
        cpu = 1;
    } else if (context->ddi8_fvf != 0ul && shader == 0 && shader9 == 0 &&
               context->tnl != 0 &&
               !v9x_dp2_fvf_layout(context->ddi8_fvf, &layout) &&
               v9x_d3d_tnl_layout(context->ddi8_fvf, &tnl_layout)) {
        /* Object-space vertices on the T&L device, as the DDI 7 call's
         * (V9X_D3D_TNL_DEVICE_OFFERED): the layout empty but for its
         * stride, the callbacks taking the T&L path. */
        tnl = 1;
        layout.stride = tnl_layout.stride;
        layout.diffuse = V9X_DP2_FVF_ABSENT;
        layout.specular = V9X_DP2_FVF_ABSENT;
        layout.tex0 = V9X_DP2_FVF_ABSENT;
        layout.tex0_floats = 0ul;
        layout.tex_sets = 0ul;
        layout.psize = V9X_DP2_FVF_ABSENT;
        layout.diffuse_floats = 0ul;
        layout.specular_floats = 0ul;
    } else if (context->ddi8_fvf == 0ul ||
               !v9x_dp2_fvf_layout(context->ddi8_fvf, &layout)) {
        ++d->dp2_refused_fvf;
        d->dp2_fvf_last = context->ddi8_fvf;
        v9x_d3d_ddi7_log("dx8-fvf", context->ddi8_fvf, op, 0ul, 0ul);
        v9x_d3d_fog_probe(user, op, words);
#if V9X_D3D_TNL_CENSUS
        v9x_d3d_census_draw(context->ddi8_fvf,
                            shader != 0 ? (context->ddi8_ps != 0ul ? 0x13ul
                                                                    : 0x12ul)
                                        : 0x10ul,
                            context->tnl != 0
                                ? ((V9X_D3D_TNL_BLOCK *)context->tnl)
                                      ->state.vertex_blend
                                : 0xfful,
                            (DWORD)v9x_d3d_stage_is_cube(
                                context, context->ddi8_ps_stage[0].texture) |
                                ((DWORD)v9x_d3d_stage_is_cube(
                                     context,
                                     context->ddi8_ps_stage[1].texture)
                                 << 1));
#endif
        return;
    }
#if V9X_D3D_TNL_CENSUS
    v9x_d3d_census_draw(context->ddi8_fvf,
                        shader9 != 0 ? 4ul
                        : shader != 0 ? (context->ddi8_ps != 0ul ? 3ul : 2ul)
                        : tnl ? 1ul : 0ul,
                        context->tnl != 0
                            ? ((V9X_D3D_TNL_BLOCK *)context->tnl)
                                  ->state.vertex_blend
                            : 0xfful,
                        (DWORD)v9x_d3d_stage_is_cube(
                            context, context->ddi8_ps_stage[0].texture) |
                            ((DWORD)v9x_d3d_stage_is_cube(
                                 context, context->ddi8_ps_stage[1].texture)
                             << 1));
#endif
    /* Under a declaration over several streams, the gathered vertex's
     * stride (v9x_d3d_vs_repack_draw); stream 0's for finding it. */
    stride = v9x_d3d_vs_state(context)->repack != 0ul
                 ? v9x_d3d_vs_state(context)->repack_stride
                 : context->ddi8_stream_stride;
    if (stride < (cpu ? tnl_layout.stride : layout.stride)) {
        v9x_d3d_ddi7_log("dx8-stride", stride, layout.stride, op, 0ul);
        return;
    }
    /* The stream's stride steps the vertices; the format places the
     * fields inside each. The CPU path's own vertices keep theirs. */
    if (!cpu) {
        layout.stride = stride;
    }
    if (tnl || cpu) {
        tnl_layout.stride = stride;
    }
    stride = context->ddi8_stream_stride;
    if (stride == 0ul) {
        v9x_d3d_ddi7_log("dx8-stride", stride, layout.stride, op, 1ul);
        return;
    }

    if (context->ddi8_stream_user != 0ul) {
        stream = user->call_vertices;
        stream_bytes = user->call_vertex_count * stride;
        if (stream == 0 ||
            !v9x_d3d_dp2_readable(V9X_D3D_PROBE_VERTICES, stream,
                                  stream_bytes)) {
            v9x_d3d_ddi7_log("dx8-user-stream", user->call_vertex_count,
                             stride, op, 0ul);
            return;
        }
    } else {
        stream = v9x_d3d_ddi8_buffer(context, context->ddi8_stream,
                                     V9X_D3D_PROBE_STREAM, &stream_bytes);
        if (stream == 0) {
            ++d->dp2_refused_buffers;
            return;
        }
        /* DDI 9's SETSTREAMSOURCE2: the stream starts this many bytes
         * into the buffer; 0 for every other context. */
        if (context->ddi9_stream_offset != 0ul) {
            if (context->ddi9_stream_offset >= stream_bytes) {
                ++d->dp2_refused_buffers;
                v9x_d3d_ddi7_log("dx9-offset-past", context->ddi8_stream,
                                 context->ddi9_stream_offset, stream_bytes,
                                 op);
                return;
            }
            stream += context->ddi9_stream_offset;
            stream_bytes -= context->ddi9_stream_offset;
        }
    }

    draw.primitive = words[0];
    draw.count = words[2];
    draw.vertices = stream;
    draw.vertex_count = stream_bytes / stride;
    draw.vertex_stride = stride;
    draw.first = 0ul;
    draw.base = 0l;
    draw.indices = 0;
    draw.index_count = 0ul;
    draw.index_bytes = 2ul;

    switch (op) {
    case V9X_DP2OP_DRAWPRIMITIVE:
        draw.first = words[1];
        break;

    case V9X_DP2OP_CLIPPEDTRIANGLEFAN:
        /* FirstVertexOffset, edge flags, primitives; the edge flags only
         * say which edges a wireframe would draw. */
        draw.primitive = V9X_D3DPT_TRIANGLEFAN;
        offset = words[0];
        break;

    case V9X_DP2OP_DRAWPRIMITIVE2:
        offset = words[1];
        break;

    default:
    {
        /* The indexed pair: type, base vertex, MinIndex, NumVertices,
         * start, primitives. MinIndex and NumVertices are hints. */
        DWORD index_bytes = 0ul;
        const BYTE *indices = v9x_d3d_ddi8_buffer(
            context, context->ddi8_indices, V9X_D3D_PROBE_INDICES,
            &index_bytes);
        DWORD size = context->ddi8_index_stride;

        draw.count = words[5];
        if (indices == 0 || (size != 2ul && size != 4ul)) {
            ++d->dp2_refused_buffers;
            return;
        }
        draw.indices = indices;
        draw.index_bytes = size;
        draw.index_count = index_bytes / size;
        if (op == V9X_DP2OP_DRAWINDEXEDPRIMITIVE) {
            draw.base = (v9x_s32)words[1];
            draw.first = words[4];
            break;
        }
        /* DRAWINDEXEDPRIMITIVE2: both offsets in bytes. A negative base
         * need not be whole vertices: UT2004 sends ones that are not (935
         * draws in one botmatch on the 4570, boot 235), and they still
         * name exact addresses (v9x_dp2_negative_base). */
        if ((words[4] % size) != 0ul) {
            v9x_d3d_ddi7_log("dx8-index-offset", words[4], size, 0ul, 0ul);
            return;
        }
        draw.first = words[4] / size;
        if ((v9x_s32)words[1] >= 0l) {
            offset = words[1];
        } else if (!v9x_dp2_negative_base(&draw, stream, stream_bytes,
                                          (v9x_s32)words[1])) {
            v9x_d3d_ddi7_log("dx8-base-offset", words[1], stride, 0ul, 0ul);
            return;
        }
        break;
    }
    }

    if (offset != 0ul) {
        if (offset > stream_bytes) {
            ++d->dp2_malformed;
            d->dp2_malformed_op_last = op;
            return;
        }
        draw.vertices = stream + offset;
        draw.vertex_count = (stream_bytes - offset) / stride;
    }
    /* Several streams: gathered into one vertex each (2026-12-20). The
     * byte-offset records are the runtime's own transformed vertices,
     * which never come under a declaration. */
    if (v9x_d3d_vs_state(context)->repack != 0ul &&
        (offset != 0ul ||
         !v9x_d3d_vs_repack_draw(context, &draw, stream, stream_bytes))) {
        ++v9x_d3d_vs_state(context)->dropped;
        return;
    }

    v9x_d3d_drawlog_record(context, op,
                           shader9 != 0 ? 2ul : (shader != 0 ? 1ul : 0ul),
                           &draw);
    result.triangles = 0ul;
    result.points = 0ul;
    result.lines = 0ul;
    result.undrawn = 0ul;
    /* Object-space point lists on the vertex stage, sized and sprites
     * (v9x_d3d_tnl_point_draw). */
    if (tnl && draw.primitive == V9X_D3DPT_POINTLIST) {
        user->fvf = &layout;
        user->layout = &layout;
        user->tnl_layout = &tnl_layout;
        if (v9x_d3d_tnl_point_draw(user, &draw, &tnl_layout)) {
            user->fvf = saved_fvf;
            user->layout = saved_layout;
            user->tnl_layout = saved_tnl;
            return;
        }
        user->fvf = saved_fvf;
        user->layout = saved_layout;
        user->tnl_layout = saved_tnl;
    }
    /* Object-space points and lines, which the vertex kernels' path does
     * not draw: transformed on the CPU (v9x_d3d_cpu_draw), as the
     * fixed-function stages' own. */
    if (tnl && draw.primitive < V9X_D3DPT_TRIANGLELIST &&
        v9x_dp2_fvf_layout(V9X_D3D_TNL_CPU_FVF, &layout)) {
        tnl = 0;
        cpu = 1;
    }
    if (cpu && vs_program != 0 && !V9X_D3D_VS11_ALL_CPU) {
        DWORD gpu;

        v9x_d3d_dp2_draw_run();
        gpu = v9x_d3d_vs_gpu_draw(user, ops != 0 ? ops : v9x_d3d_engine(),
                                  vs_program, shader, shader9, &layout,
                                  &draw);
        v9x_d3d_vs_state(context)->gpu += gpu;
        if (gpu != 0ul) {
            /* The rest on the CPU, from the first triangle not drawn. */
            if (gpu >= draw.count) {
                return;
            }
            /* gpu is whole chunks, an even count: a strip resumes with
             * its winding. A fan cannot resume past its centre. */
            if (draw.primitive == V9X_D3DPT_TRIANGLELIST) {
                draw.first += 3ul * gpu;
            } else if (draw.primitive == V9X_D3DPT_LINELIST) {
                draw.first += 2ul * gpu;
            } else if (draw.primitive == V9X_D3DPT_TRIANGLESTRIP ||
                       draw.primitive == V9X_D3DPT_LINESTRIP ||
                       draw.primitive == V9X_D3DPT_POINTLIST) {
                draw.first += gpu;
            } else {
                ++v9x_d3d_vs_state(context)->dropped;
                return;
            }
            draw.count -= gpu;
        }
    }
    if (cpu) {
        v9x_d3d_vs_draw_program = vs_program;
        v9x_d3d_vs_draw_base = draw.vertices;
        if (vs_program != 0) {
            v9x_d3d_vs_draw_constants = v9x_d3d_vs_constants(
                context, v9x_d3d_vs_find(context,
                                         v9x_d3d_vs_state(context)->handle,
                                         v9x_d3d_vs_state(context)->decl));
        }
        status = v9x_d3d_cpu_draw(user, ops, shader, shader9, &layout,
                                  &tnl_layout, &draw, &result);
        v9x_d3d_vs_draw_program = 0;
        if (vs_program != 0) {
            v9x_d3d_vs_state(context)->triangles += result.triangles;
        }
    } else if (shader9 != 0) {
        v9x_d3d_dp2_draw_run();
        v9x_d3d_ps9_begin(ops, context, shader9, &layout, user->sink,
                          &shader_sink);
        /* In place where the engine takes it (step 3); otherwise each
         * corner built on the CPU, as before. */
        status = v9x_d3d_ps9_pieces(ops, context, &draw, &shader_sink,
                                    &result, 0u);
    } else if (shader != 0) {
        /* The fixed-function runs before it first, so order holds. */
        v9x_d3d_dp2_draw_run();
        v9x_d3d_ps_begin(ops, context, shader, &layout, user->sink,
                         &shader_sink);
        v9x_d3d_ddi8_cpu_reads(context, &draw);
        status = v9x_dp2_draw(&draw, &shader_sink, &result);
        v9x_d3d_ps_flush();
    } else {
        user->fvf = !tnl && v9x_dp2_fvf_is_tlvertex(&layout) ? 0 : &layout;
        user->layout = &layout;
        user->tnl_layout = tnl ? &tnl_layout : 0;
        v9x_d3d_ddi8_cpu_reads(context, &draw);
        /* Object-space triangles: the whole draw into the gathered batch
         * where it fits (v9x_d3d_tnl_raw_draw), else through the walker. */
        if (tnl && v9x_d3d_tnl_raw_draw(user, &draw)) {
            status = V9X_DP2_OK;
            result.triangles = draw.count;
        } else if (!tnl && draw.primitive == V9X_D3DPT_POINTLIST &&
                   draw.indices == 0 && v9x_d3d_points_sized(context) &&
                   draw.first <= draw.vertex_count &&
                   draw.count <= draw.vertex_count - draw.first) {
            /* Sized pre-transformed points, the list whole. */
            v9x_d3d_dp2_points(user,
                               draw.vertices + draw.first * draw.vertex_stride,
                               draw.vertex_stride, draw.count);
            status = V9X_DP2_OK;
            result.points = draw.count;
        } else {
            status = v9x_dp2_draw(&draw, user->sink, &result);
        }
        user->fvf = saved_fvf;
        user->layout = saved_layout;
        user->tnl_layout = saved_tnl;
    }

    d->dp2_triangles += result.triangles;
    d->dp2_undrawn += result.undrawn;
    if (status != V9X_DP2_OK) {
        ++d->dp2_malformed;
        d->dp2_malformed_op_last = op;
        v9x_d3d_ddi7_log("dx8-malformed", op, words[0], draw.count,
                         draw.vertex_count);
    }
}

/*
 * BUFFERBLT: a copy between two vertex or index buffers, by CPU -
 * destination handle, source handle, destination offset, then the source
 * range and flags. Both ends checked inside their buffers.
 */
static void v9x_d3d_ddi8_buffer_blt(const V9X_D3D_CONTEXT *context,
                                    const DWORD *words)
{
    DWORD destination_bytes = 0ul;
    DWORD source_bytes = 0ul;
    BYTE *destination;
    const BYTE *source;
    DWORD at = words[2];
    DWORD from = words[3];
    DWORD size = words[4];
    DWORD pool = v9x_d3d_ddi8_pool(context, words[0]);
    DWORD index;

    /* A buffer the driver placed is written after the GPU's last read of
     * it, as a lock without flags would be (d3d_vbres.c). */
    destination = pool != 0ul
                      ? v9x_d3d_vbres_write(pool, &destination_bytes)
                      : 0;
    if (destination == 0) {
        destination = (BYTE *)v9x_d3d_ddi8_buffer(
            context, words[0], V9X_D3D_PROBE_STREAM, &destination_bytes);
    }
    source = v9x_d3d_ddi8_buffer(context, words[1], V9X_D3D_PROBE_INDICES,
                                 &source_bytes);
    if (destination == 0 || source == 0 || from > source_bytes ||
        size > source_bytes - from || at > destination_bytes ||
        size > destination_bytes - at ||
        IsBadWritePtr(destination + at, size)) {
        v9x_d3d_ddi7_log("dx8-bufferblt", words[0], words[1], at, size);
        return;
    }
    for (index = 0ul; index < size; ++index) {
        destination[at + index] = source[from + index];
    }
}

/*
 * DDI 8's records (docs\specifications\ddi8-on-win9x.md section 5), for a
 * context made for a DDI 8 driver object, whose lengths the walker has
 * checked. With software vertex processing the runtime sends
 * pre-transformed vertices in stream 0, names their format by an FVF code
 * in SETVERTEXSHADER, and draws with the DRAWPRIMITIVE records. With
 * hardware vertex processing and vertex shaders claimed
 * (V9X_D3D_VS11_CLAIMED), SETVERTEXSHADER names a shader's handle (odd),
 * CREATEVERTEXSHADER, SETVERTEXSHADERCONST and the streams past 0 come
 * too (v9x_d3d_vs_state). Each record's first sighting is logged, as the
 * DX7 records' are.
 */
static int v9x_d3d_dp2_dx8(void *opaque, v9x_u32 op, v9x_u32 count,
                           const v9x_u8 *payload, v9x_u32 bytes)
{
    V9X_D3D_DP2_USER *user = (V9X_D3D_DP2_USER *)opaque;
    V9X_D3D_CONTEXT *context = user->context;
    const DWORD *words = (const DWORD *)payload;
    v9x_u32 i;

    v9x_d3d_vp_feed(context, op, count, payload, bytes);
    if ((v9x_d3d_ddi7_ops_logged[op >> 5] & (1ul << (op & 31ul))) == 0ul) {
        v9x_d3d_ddi7_ops_logged[op >> 5] |= 1ul << (op & 31ul);
        v9x_d3d_ddi7_log("dx8-op", op, count, bytes,
                         bytes >= 4ul ? words[0] : 0ul);
    }
    switch (op) {
    case V9X_DP2OP_SETVERTEXSHADER:
        /* Bit 0 (D3DFVF_RESERVED0) set is a shader's handle, which only a
         * device with vertex shaders is sent; clear, an FVF code
         * (vmhal9x mesa3d.h 763, quoting the 2003 DDK). */
        for (i = 0ul; i < count; ++i) {
            if ((words[i] & 1ul) != 0ul) {
                v9x_d3d_ddi7_log("dx8-vs-handle", words[i], 0ul, 0ul, 0ul);
#if V9X_D3D_VS_CENSUS
                v9x_d3d_vs_census_current = words[i];
#endif
                context->ddi8_fvf = 0ul;
                v9x_d3d_vs_set(context, words[i]);
            } else {
                context->ddi8_fvf = words[i];
                v9x_d3d_vs_state(context)->handle = 0ul;
                v9x_d3d_vs_state(context)->repack = 0ul;
#if V9X_D3D_VS_CENSUS
                v9x_d3d_vs_census_current = 0ul;
#endif
            }
            v9x_d3d_ddi9_layouts_of(context)->current =
                V9X_D3D_DDI9_LAYOUT_NONE;
        }
        return 1;

    case V9X_DP2OP_SETSTREAMSOURCE:
        for (i = 0ul; i < count; ++i) {
            if (words[i * 3ul] != 0ul) {
                if (words[i * 3ul] < V9X_VS11_STREAMS) {
                    v9x_d3d_vs_state(context)->stream[words[i * 3ul]] =
                        words[i * 3ul + 1ul];
                    v9x_d3d_vs_state(context)->stride[words[i * 3ul]] =
                        words[i * 3ul + 2ul];
                    v9x_d3d_vs_state(context)->offset[words[i * 3ul]] = 0ul;
                }
                v9x_d3d_ddi7_log("dx8-stream-n", words[i * 3ul],
                                 words[i * 3ul + 1ul], 0ul, 0ul);
#if V9X_D3D_VS_CENSUS
                v9x_d3d_vs_once("vs-stream", words[i * 3ul] | 0x80000000ul,
                                words[i * 3ul + 2ul], v9x_d3d_vs_census_current,
                                0ul);
#endif
                continue;
            }
            context->ddi8_stream = words[i * 3ul + 1ul];
            context->ddi8_stream_stride = words[i * 3ul + 2ul];
            context->ddi8_stream_user = 0ul;
            context->ddi9_stream_offset = 0ul;
        }
        return 1;

    case V9X_DP2OP_SETSTREAMSOURCEUM:
        for (i = 0ul; i < count; ++i) {
            if (words[i * 2ul] != 0ul) {
                continue;
            }
            context->ddi8_stream = 0ul;
            context->ddi8_stream_stride = words[i * 2ul + 1ul];
            context->ddi8_stream_user = 1ul;
            context->ddi9_stream_offset = 0ul;
        }
        return 1;

    case V9X_DP2OP_SETINDICES:
        for (i = 0ul; i < count; ++i) {
            context->ddi8_indices = words[i * 2ul];
            context->ddi8_index_stride = words[i * 2ul + 1ul];
        }
        return 1;

    case V9X_DP2OP_DRAWPRIMITIVE:
    case V9X_DP2OP_CLIPPEDTRIANGLEFAN:
    case V9X_DP2OP_DRAWPRIMITIVE2:
#if V9X_D3D_VS_CENSUS
        if (v9x_d3d_vs_census_current != 0ul && count != 0ul) {
            v9x_d3d_vs_once("vs-draw", v9x_d3d_vs_census_current, op,
                            words[0], words[2]);
        }
#endif
        for (i = 0ul; i < count; ++i) {
            v9x_d3d_ddi8_draw(user, op, words + i * 3ul);
        }
        return 1;

    case V9X_DP2OP_DRAWINDEXEDPRIMITIVE:
    case V9X_DP2OP_DRAWINDEXEDPRIMITIVE2:
#if V9X_D3D_VS_CENSUS
        if (v9x_d3d_vs_census_current != 0ul && count != 0ul) {
            v9x_d3d_vs_once("vs-draw", v9x_d3d_vs_census_current, op,
                            words[0], words[5]);
        }
#endif
        for (i = 0ul; i < count; ++i) {
            v9x_d3d_ddi8_draw(user, op, words + i * 6ul);
        }
        return 1;

    case V9X_DP2OP_SETPIXELSHADER:
        for (i = 0ul; i < count; ++i) {
            context->ddi8_ps = words[i];
        }
        return 1;

    case V9X_DP2OP_CREATEPIXELSHADER:
        v9x_d3d_ddi8_log_shaders(op, count, payload);
        v9x_d3d_ddi8_create_shaders(context, count, payload);
        return 1;

    case V9X_DP2OP_CREATEVERTEXSHADER:
        v9x_d3d_ddi8_log_shaders(op, count, payload);
        v9x_d3d_vs_create(context, count, payload);
        return 1;

    case V9X_DP2OP_DELETEVERTEXSHADER:
        for (i = 0ul; i < count; ++i) {
            V9X_D3D_VS_SHADER *e = v9x_d3d_vs_find(context, words[i], 0ul);

            if (e != 0) {
                e->context = 0;
                e->handle = 0ul;
            }
        }
        return 1;

    case V9X_DP2OP_SETVERTEXSHADERCONST:
    {
        DWORD at = 0ul;
        V9X_D3D_VS_STATE *vs = v9x_d3d_vs_state(context);

        for (i = 0ul; i < count; ++i) {
            const DWORD *entry = (const DWORD *)(payload + at);
            DWORD k;

            if (entry[0] + entry[1] > vs->c_high &&
                entry[0] + entry[1] <= V9X_VS_CONSTANTS_MAX) {
                vs->c_high = entry[0] + entry[1];
            }
            for (k = 0ul; k < entry[1] * 4ul; ++k) {
                DWORD r = entry[0] + k / 4ul;

                if (r < V9X_VS_CONSTANTS_MAX) {
                    vs->c[r][k % 4ul] = *(const float *)(entry + 2ul + k);
                }
            }
            at += 8ul + entry[1] * 16ul;
        }
        ++vs->serial;
        return 1;
    }

    case V9X_DP2OP_DELETEPIXELSHADER:
        for (i = 0ul; i < count; ++i) {
            v9x_d3d_ps_log("ps-delete", words[i], 0ul, 0ul, 0ul);
            v9x_d3d_ps_delete(v9x_d3d_ps_table, V9X_D3D_PS_TABLE_SLOTS,
                              context, words[i]);
            v9x_d3d_ps9_delete(v9x_d3d_ps9_table, V9X_D3D_PS9_TABLE_SLOTS,
                               context, words[i]);
        }
        return 1;

    case V9X_DP2OP_SETPIXELSHADERCONST:
    {
        DWORD at = 0ul;

        v9x_d3d_ddi8_log_constants(count, payload);
        for (i = 0ul; i < count; ++i) {
            const DWORD *entry = (const DWORD *)(payload + at);

            v9x_d3d_ps_set_constants(context->ddi8_ps_const, entry[0],
                                     entry[1],
                                     (const v9x_u32 *)(entry + 2));
            /* DDI 9: all 32 for a 2.0 shader (step 4b). */
            if (context->ddi9 != 0ul) {
                (void)v9x_d3d_ps9_set_constants(
                    v9x_d3d_ps9_state(context)->constants, entry[0], entry[1],
                    (const v9x_u32 *)(entry + 2));
                v9x_d3d_ps9_touch(v9x_d3d_ps9_state(context));
            }
            at += 8ul + entry[1] * 16ul;
        }
        return 1;
    }

    case V9X_DP2OP_BUFFERBLT:
        v9x_d3d_dp2_draw_run();
        for (i = 0ul; i < count; ++i) {
            v9x_d3d_ddi8_buffer_blt(context, words + i * 6ul);
        }
        return 1;

    case V9X_DP2OP_VOLUMEBLT:
        /* Slice 5f5: the volume format an engine with V9X_D3D_DX9_VOLUME
         * offers; anything else names no surface it placed and copies
         * nothing. */
        v9x_d3d_dp2_draw_run();
        for (i = 0ul; i < count; ++i) {
            (void)v9x_d3d_ddi9_volume_blt(context, words + i * 12ul);
        }
        return 1;

    default:
        /* The other shader records, MULTIPLYTRANSFORM and the dirty
         * rectangles: nothing to do without shaders or a T&L device. */
        return 1;
    }
}

/*
 * The first DECL_LOGS vertex declarations to V9XD7.LOG, for the PS 3.0
 * step's measurement of what software vertex processing hands a driver
 * (premises 3 and 4 of docs\plans\directx9c-shader-model-3.md):
 * "dx9-decl" handle, element count, the FVF the core made of it (0 for
 * none), then a "dx9-decl-el" line an element, its two D3DVERTEXELEMENT9
 * DWORDs as they lie (stream | offset << 16; type | method << 8 | usage
 * << 16 | index << 24; um\d3d9types.h).
 */
#define V9X_D3D_DDI9_DECL_LOGS     24ul
#define V9X_D3D_DDI9_DECL_ELEMENTS 18ul

static DWORD v9x_d3d_ddi9_decls_logged = 0ul;

static void v9x_d3d_ddi9_log_decl(const DWORD *entry, DWORD fvf)
{
    const DWORD *elements = entry + 2;
    DWORD k;

    if (v9x_d3d_ddi9_decls_logged >= V9X_D3D_DDI9_DECL_LOGS) {
        return;
    }
    ++v9x_d3d_ddi9_decls_logged;
    v9x_d3d_ddi7_log("dx9-decl", entry[0], entry[1], fvf, 0ul);
    for (k = 0ul; k < entry[1] && k < V9X_D3D_DDI9_DECL_ELEMENTS; ++k) {
        v9x_d3d_ddi7_log("dx9-decl-el", k, elements[2ul * k],
                         elements[2ul * k + 1ul], 0ul);
    }
}

/*
 * A DDI 9 context's DirectX 9 records (docs\specifications\
 * ddi9-on-win9x.md section 5), at step 1 of docs\plans\directx9c-shader-
 * model-3.md: the caps claim PS 1.1, VS 0, one target, no queries and no
 * DirectX 9 extras, so each record does what DDI 8 did or nothing. Every
 * record is counted, and each opcode's first sighting and anything the
 * caps say should not come are logged: what the runtime sends is what
 * this step is for.
 */
/* count SETPIXELSHADERCONSTI (ints) or SETPIXELSHADERCONSTB entries at
 * payload into ps9: registers past i15/b15 are dropped, as
 * v9x_d3d_ps9_set_constants drops those past c31. */
static void v9x_d3d_ps9_set_ints_bools(V9X_D3D_PS9_STATE *ps9, int ints,
                                       v9x_u32 count, const v9x_u8 *payload)
{
    DWORD at = 0ul;
    v9x_u32 i;
    v9x_u32 r;
    v9x_u32 k;

    v9x_d3d_ps9_touch(ps9);
    for (i = 0ul; i < count; ++i) {
        const DWORD *entry = (const DWORD *)(payload + at);
        const DWORD *values = entry + 2;

        for (r = 0ul; r < entry[1]; ++r) {
            if (entry[0] + r >= V9X_D3D_PS9_INTS || entry[0] + r < entry[0]) {
                break;
            }
            if (ints) {
                for (k = 0ul; k < 4ul; ++k) {
                    ps9->ints[entry[0] + r][k] = (v9x_s32)values[4ul * r + k];
                }
            } else {
                ps9->bools[entry[0] + r] = values[r];
            }
        }
        at += 8ul + entry[1] * (ints ? 16ul : 4ul);
    }
}

/*
 * DDI 9's BLT (D3DHAL_DP2BLT, 52 bytes: source handle, RECTL, mip level;
 * destination handle, RECTL, mip level; flags): StretchRect. Handed back
 * to the runtime it cost the device: GTA San Andreas's colour filter
 * copies its back buffer each frame, and every unparsed BLT was followed
 * by a reset (contexts 21/259/1525 against BLTs 14/257/1522 on M-VEYK4N
 * boots 253, 256, 257; docs\issues\2026-12-19-cezanne-gta-sa-quits-
 * before-menu.md), the picture frozen between resets.
 *
 * Copied by the CPU once the engine has finished, as TEXBLT is: rows of
 * plain pixels (no DXT, no depth, no cube), into a held texture as into
 * any other (boot 258: GTA's destination is one, its source the back
 * buffer, 800x600 each side, flags 0), the same
 * pixel size on both sides; where the rectangles differ, by the filter
 * asked for, a linear one in the layouts d3d_stretch.h blends.
 * Anything else is 0, back to the runtime as before, before any entry is
 * copied. The first V9X_D3D_DDI9_BLT_LOGS records are logged (dx9-blt).
 */
#define V9X_D3D_DDI9_BLT_DWORDS 13ul
#define V9X_D3D_DDI9_BLT_LOGS   8ul
#define V9X_D3D_DDI9_BLT_LINEAR 2ul     /* flags' DP2BLT_LINEAR, d3dhal.h */

static DWORD v9x_d3d_ddi9_blt_logged;

typedef struct v9x_d3d_ddi9_blt_side {
    const V9X_DD_SURFACE_LCL *surface;
    long left;
    long top;
    long right;
    long bottom;
} V9X_D3D_DDI9_BLT_SIDE;

/* One side of a BLT entry, resolved to its level's surface and checked;
 * 0 with the reason logged when it cannot be copied by rows. */
static DWORD v9x_d3d_ddi9_blt_rebound;

static int v9x_d3d_ddi9_blt_side(V9X_D3D_CONTEXT *context,
                                 const DWORD *side, int is_source,
                                 V9X_D3D_DDI9_BLT_SIDE *out, DWORD *bytes)
{
    V9X_D3D_SURFACE_HANDLE *entry = v9x_d3d_ddi7_surface(context, side[0]);
    const V9X_DD_SURFACE_LCL *surface;
    DWORD level;
    DWORD edge;

    /* A held entry's surface is the first level of its own copy, as
     * TEXBLT reads it; a held cube's other faces are under handles of
     * their own, so a cube is not taken. */
    if (entry == 0 || entry->surface == 0 ||
        v9x_d3d_held_faces(entry) != 0) {
        v9x_d3d_ddi7_log("dx9-blt-no", 1ul, side[0], entry != 0, 0ul);
        return 0;
    }
    surface = (const V9X_DD_SURFACE_LCL *)entry->surface;
    /*
     * A source in the flip chain is the frame being drawn: the context's
     * bound target, which v9x_d3d_ddi7_set_target has already moved off
     * the page on screen. The runtime's handles run a flip out of step
     * with DirectDraw (that function's note), so the handle alone could
     * name the page last shown. GTA's colour filter then blended the
     * previous, already filtered frame, and the grading alternated frame
     * by frame (M-VEYK4N boot 260, the owner's FLICKER4.MP4).
     * With another target bound already, the page is found as that function
     * finds it (V9XD9's FlipCopy9, black on the HD 4600 before).
     */
    if (is_source && entry->held == 0ul &&
        (surface->ddsCaps & V9X_DDSCAPS_FLIP) != 0ul) {
        const V9X_DD_SURFACE_LCL *page =
            context->target != 0 &&
            (context->target->ddsCaps & V9X_DDSCAPS_FLIP) != 0ul
                ? context->target
                : v9x_d3d_ddi8_drawn_page((V9X_DD_SURFACE_LCL *)surface);

        if (surface != page &&
            v9x_d3d_ddi9_blt_rebound < V9X_D3D_DDI9_BLT_LOGS) {
            ++v9x_d3d_ddi9_blt_rebound;
            v9x_d3d_ddi7_log("dx9-blt-rebound", side[0], (DWORD)surface,
                             (DWORD)page, 0ul);
        }
        surface = page;
    }
    for (level = 0ul; level < side[5] && surface != 0; ++level) {
        surface = v9x_d3d_mip_next(surface);
    }
    if (surface == 0 || surface->lpGbl == 0 ||
        surface->lpGbl->fpVidMem == 0ul ||
        (surface->ddsCaps & V9X_DDSCAPS_ZBUFFER) != 0ul) {
        v9x_d3d_ddi7_log("dx9-blt-no", 2ul, side[0], side[5], 0ul);
        return 0;
    }
    v9x_d3d_surface_cell(surface, &edge, bytes);
    out->surface = surface;
    out->left = (long)side[1];
    out->top = (long)side[2];
    out->right = (long)side[3];
    out->bottom = (long)side[4];
    if (edge != 1ul || *bytes == 0ul || out->left < 0l || out->top < 0l ||
        out->right <= out->left || out->bottom <= out->top ||
        out->right > (long)surface->lpGbl->wWidth ||
        out->bottom > (long)surface->lpGbl->wHeight) {
        v9x_d3d_ddi7_log("dx9-blt-no", 3ul, side[0],
                         ((DWORD)out->right << 16) | (DWORD)out->bottom,
                         (edge << 16) | *bytes);
        return 0;
    }
    return 1;
}

/* How a surface's pixels are blended; NONE for a layout that is not. */
static DWORD v9x_d3d_ddi9_blt_layout(const V9X_DD_SURFACE_LCL *surface,
                                     DWORD bytes)
{
    /* A surface of the mode's format has none of its own. */
    const V9X_DDPIXELFORMAT *pf =
        (surface->dwFlags & V9X_DDRAWISURF_HASPIXELFORMAT) != 0ul
            ? &surface->lpGbl->ddpfSurface
            : &v9x_hal->info.vmiData.ddpfDisplay;

    if ((pf->dwFlags & V9X_DDPF_RGB) == 0ul) {
        return V9X_D3D_STRETCH_NONE;
    }
    if (bytes == 4ul && pf->dwRBitMask == 0x00ff0000ul) {
        return V9X_D3D_STRETCH_8888;
    }
    return bytes == 2ul && pf->dwGBitMask == 0x07e0ul ? V9X_D3D_STRETCH_565
                                                      : V9X_D3D_STRETCH_NONE;
}

/* One checked entry: rows, by the filter when the sizes differ. */
static void v9x_d3d_ddi9_blt_copy(const V9X_D3D_DDI9_BLT_SIDE *from,
                                  const V9X_D3D_DDI9_BLT_SIDE *to,
                                  DWORD bytes, DWORD flags)
{
    const V9X_DD_SURFACE_GBL *fg = from->surface->lpGbl;
    const V9X_DD_SURFACE_GBL *tg = to->surface->lpGbl;
    long from_w = from->right - from->left;
    long from_h = from->bottom - from->top;
    long to_w = to->right - to->left;
    long to_h = to->bottom - to->top;
    DWORD layout = v9x_d3d_ddi9_blt_layout(from->surface, bytes);
    long y;

    if ((flags & V9X_D3D_DDI9_BLT_LINEAR) != 0ul &&
        (from_w != to_w || from_h != to_h) &&
        layout != V9X_D3D_STRETCH_NONE) {
        v9x_d3d_stretch_linear(
            (const v9x_u8 *)fg->fpVidMem + from->top * fg->lPitch +
                from->left * (long)bytes,
            fg->lPitch, (DWORD)from_w, (DWORD)from_h,
            (v9x_u8 *)tg->fpVidMem + to->top * tg->lPitch +
                to->left * (long)bytes,
            tg->lPitch, (DWORD)to_w, (DWORD)to_h, layout);
        return;
    }
    for (y = 0l; y < to_h; ++y) {
        long sy = from->top + (y * from_h) / to_h;
        const BYTE *src = (const BYTE *)fg->fpVidMem + sy * fg->lPitch +
                          from->left * (long)bytes;
        BYTE *dst = (BYTE *)tg->fpVidMem + (to->top + y) * tg->lPitch +
                    to->left * (long)bytes;
        long x;
        DWORD k;

        if (from_w == to_w && bytes == 4ul) {
            const DWORD *s = (const DWORD *)src;
            DWORD *d = (DWORD *)dst;

            for (x = 0l; x < to_w; ++x) {
                d[x] = s[x];
            }
            continue;
        }
        for (x = 0l; x < to_w; ++x) {
            const BYTE *p = src + ((x * from_w) / to_w) * (long)bytes;

            for (k = 0ul; k < bytes; ++k) {
                dst[x * (long)bytes + (long)k] = p[k];
            }
        }
    }
}

/*
 * One checked entry on the engine's copy, as a DirectDraw Blt between
 * video surfaces is (ops->copy, SDMA0 on the Cezanne): same size on both
 * sides only. The engine orders it against the 3D queue itself
 * (eng_soc15.c drains the CP before a copy and settles SDMA before the
 * next CP batch). Non-zero when the engine took it. On the CPU, GTA San
 * Andreas spent 92.7% of a profile reading its 800x600 back buffer out of
 * video memory each frame (M-VEYK4N, 931d4b0a).
 */
static int v9x_d3d_ddi9_blt_engine(const V9X_D3D_DDI9_BLT_SIDE *from,
                                   const V9X_D3D_DDI9_BLT_SIDE *to,
                                   DWORD bytes)
{
    const V9X_ENGINE32_OPS *ops = v9x_engine32();
    V9X_DDHAL_BLTDATA data;
    DWORD from_offset;
    DWORD to_offset;
    DWORD i;

    if (ops == 0 || ops->copy == 0 || !ops->validate_status() ||
        from->right - from->left != to->right - to->left ||
        from->bottom - from->top != to->bottom - to->top) {
        return 0;
    }
    from_offset = v9x_surface_offset(from->surface);
    to_offset = v9x_surface_offset(to->surface);
    if (from_offset == 0xfffffffful || to_offset == 0xfffffffful) {
        return 0;
    }
    for (i = 0ul; i < sizeof(data); ++i) {
        ((BYTE *)&data)[i] = 0u;
    }
    data.lpDDSrcSurface = (V9X_DD_SURFACE_LCL *)from->surface;
    data.lpDDDestSurface = (V9X_DD_SURFACE_LCL *)to->surface;
    data.rSrc[0] = from->left;
    data.rSrc[1] = from->top;
    data.rSrc[2] = from->right;
    data.rSrc[3] = from->bottom;
    data.rDest[0] = to->left;
    data.rDest[1] = to->top;
    data.rDest[2] = to->right;
    data.rDest[3] = to->bottom;
    return ops->copy(&data, from_offset, to_offset, bytes, 1) ==
           V9X_BLT_DONE;
}

static int v9x_d3d_ddi9_blt(V9X_D3D_CONTEXT *context, const DWORD *words,
                            v9x_u32 count)
{
    V9X_D3D_DDI9_BLT_SIDE from;
    V9X_D3D_DDI9_BLT_SIDE to;
    DWORD from_bytes;
    DWORD to_bytes;
    v9x_u32 i;

    /* Every entry checked first, so a refusal hands back none copied. */
    for (i = 0ul; i < count; ++i) {
        const DWORD *e = words + i * V9X_D3D_DDI9_BLT_DWORDS;

        if (v9x_d3d_ddi9_blt_logged < V9X_D3D_DDI9_BLT_LOGS) {
            ++v9x_d3d_ddi9_blt_logged;
            v9x_d3d_ddi7_log("dx9-blt", e[0], (e[3] << 16) | (e[4] & 0xfffful),
                             e[6], (e[9] << 16) | (e[10] & 0xfffful));
            v9x_d3d_ddi7_log("dx9-blt-b", (e[1] << 16) | (e[2] & 0xfffful),
                             (e[7] << 16) | (e[8] & 0xfffful),
                             (e[5] << 16) | (e[11] & 0xfffful), e[12]);
        }
        if (!v9x_d3d_ddi9_blt_side(context, e, 1, &from, &from_bytes) ||
            !v9x_d3d_ddi9_blt_side(context, e + 6, 0, &to, &to_bytes)) {
            return 0;
        }
        if (from_bytes != to_bytes) {
            v9x_d3d_ddi7_log("dx9-blt-no", 4ul, from_bytes, to_bytes, 0ul);
            return 0;
        }
    }

    v9x_d3d_dp2_draw_run();
    for (i = 0ul; i < count; ++i) {
        const DWORD *e = words + i * V9X_D3D_DDI9_BLT_DWORDS;

        (void)v9x_d3d_ddi9_blt_side(context, e, 1, &from, &from_bytes);
        (void)v9x_d3d_ddi9_blt_side(context, e + 6, 0, &to, &to_bytes);
        /* As V9xHalBlt: an engine that draws into a copy of its own layout
         * has its pixels put back before either copy below reads them. */
        v9x_d3d_surface_access(from.surface, 0);
        v9x_d3d_surface_access(to.surface, 1);
        v9x_d3d_surface_written(to.surface);
        if (v9x_d3d_ddi9_blt_engine(&from, &to, from_bytes)) {
            continue;
        }
        (void)v9x_render_drain(1);
        v9x_d3d_cpu_access(to.surface);
        v9x_d3d_cpu_access(from.surface);
        v9x_d3d_ddi9_blt_copy(&from, &to, from_bytes, e[12]);
    }
    return 1;
}

static int v9x_d3d_dp2_dx9(void *opaque, v9x_u32 op, v9x_u32 count,
                           const v9x_u8 *payload, v9x_u32 bytes)
{
    V9X_D3D_DP2_USER *user = (V9X_D3D_DP2_USER *)opaque;
    V9X_D3D_CONTEXT *context = user->context;
    const DWORD *words = (const DWORD *)payload;
    v9x_u32 i;

    if (op - V9X_D3D_DDI9_OP_FIRST < V9X_D3D_DDI9_OP_SLOTS) {
        v9x_d3d_ddi9_op_counts[op - V9X_D3D_DDI9_OP_FIRST] += count;
    }
    v9x_d3d_vp_feed(context, op, count, payload, bytes);
    if ((v9x_d3d_ddi7_ops_logged[op >> 5] & (1ul << (op & 31ul))) == 0ul) {
        v9x_d3d_ddi7_ops_logged[op >> 5] |= 1ul << (op & 31ul);
        v9x_d3d_ddi7_log("dx9-op", op, count, bytes,
                         bytes >= 4ul ? words[0] : 0ul);
    }
    switch (op) {
    case V9X_DP2OP_CREATEVERTEXSHADERDECL:
    {
        /* Each declaration kept as the FVF it describes: with software
         * vertex processing the runtime sends SetFVF as one (boot 350). */
        DWORD at = 0ul;

        for (i = 0ul; i < count; ++i) {
            const DWORD *entry = (const DWORD *)(payload + at);
            DWORD fvf = 0ul;
            DWORD slot;

            if (!v9x_dp2_decl_fvf(payload + at + 8ul, entry[1], &fvf)) {
                v9x_d3d_ddi7_log("dx9-decl-no-fvf", entry[0], entry[1], 0ul,
                                 0ul);
                fvf = 0ul;
            }
            v9x_d3d_ddi9_log_decl(entry, fvf);
            v9x_d3d_vs9_keep_decl(context, entry[0], entry[1],
                                  payload + at + 8ul, fvf);
            for (slot = 0ul; slot < V9X_D3D_DDI9_DECLS; ++slot) {
                if (context->ddi9_decl_handle[slot] == entry[0] ||
                    context->ddi9_decl_handle[slot] == 0ul) {
                    break;
                }
            }
            if (slot < V9X_D3D_DDI9_DECLS) {
                V9X_D3D_DDI9_LAYOUTS *layouts =
                    v9x_d3d_ddi9_layouts_of(context);

                context->ddi9_decl_handle[slot] = entry[0];
                context->ddi9_decl_fvf[slot] = fvf;
                /* One no FVF describes is kept as a layout, if the core
                 * can draw it (logged as dx9-decl-no-layout if not). */
                layouts->valid &= ~(1ul << slot);
                if (fvf == 0ul) {
                    if (v9x_dp2_decl_layout(payload + at + 8ul, entry[1],
                                            &layouts->layout[slot])) {
                        layouts->valid |= 1ul << slot;
                    } else {
                        v9x_d3d_ddi7_log("dx9-decl-no-layout", entry[0],
                                         entry[1], 0ul, 0ul);
                    }
                }
            } else {
                v9x_d3d_ddi7_log("dx9-decl-full", entry[0], 0ul, 0ul, 0ul);
            }
            at += 8ul + entry[1] * 8ul;
        }
        return 1;
    }

    case V9X_DP2OP_DELETEVERTEXSHADERDECL:
    {
        DWORD slot;

        for (i = 0ul; i < count; ++i) {
            v9x_d3d_vs9_forget_decl(context, words[i]);
            for (slot = 0ul; slot < V9X_D3D_DDI9_DECLS; ++slot) {
                if (context->ddi9_decl_handle[slot] == words[i]) {
                    V9X_D3D_DDI9_LAYOUTS *layouts =
                        v9x_d3d_ddi9_layouts_of(context);

                    context->ddi9_decl_handle[slot] = 0ul;
                    context->ddi9_decl_fvf[slot] = 0ul;
                    layouts->valid &= ~(1ul << slot);
                    if (layouts->current == slot) {
                        layouts->current = V9X_D3D_DDI9_LAYOUT_NONE;
                    }
                }
            }
        }
        return 1;
    }

    case V9X_DP2OP_SETVERTEXSHADERDECL:
        /* "A legacy FVF handle or a DX9 declaration handle. Bit 0 is set
         * for DX9 declaration" (um\d3dhal.h 1267-1269). A declaration
         * draws as the FVF it was made from; one that describes none
         * draws nothing, and is logged. */
        for (i = 0ul; i < count; ++i) {
            V9X_D3D_DDI9_LAYOUTS *layouts = v9x_d3d_ddi9_layouts_of(context);

            layouts->current = V9X_D3D_DDI9_LAYOUT_NONE;
            if ((words[i] & 1ul) != 0ul) {
                DWORD slot;
                DWORD fvf = 0ul;

                for (slot = 0ul; slot < V9X_D3D_DDI9_DECLS; ++slot) {
                    if (context->ddi9_decl_handle[slot] == words[i]) {
                        fvf = context->ddi9_decl_fvf[slot];
                        break;
                    }
                }
                /* One past the context's slots. */
                if (slot == V9X_D3D_DDI9_DECLS) {
                    const V9X_D3D_VS9_KEPT *kept = v9x_d3d_vs9_layout(
                        context, v9x_d3d_vs9_layout_id(context, words[i]));

                    fvf = kept != 0 ? kept->fvf : 0ul;
                }
                if (fvf == 0ul && slot < V9X_D3D_DDI9_DECLS &&
                    (layouts->valid & (1ul << slot)) != 0ul) {
                    layouts->current = slot;
                } else if (fvf == 0ul) {
                    v9x_d3d_ddi7_log("dx9-decl-handle", words[i], 0ul, 0ul,
                                     0ul);
                }
                context->ddi8_fvf = fvf;
            } else {
                context->ddi8_fvf = words[i];
            }
            v9x_d3d_vs_state(context)->decl9 =
                (words[i] & 1ul) != 0ul
                    ? v9x_d3d_vs9_layout_id(context, words[i]) : words[i];
            v9x_d3d_vs_state(context)->fvf9 = context->ddi8_fvf;
            v9x_d3d_vs_state(context)->dirty9 = 1ul;
        }
        return 1;

    case V9X_DP2OP_SETVERTEXSHADERFUNC:
        /* 0 "means fixed function pipeline" (um\d3dhal.h 1270-1271);
         * anything else is a vertex shader (v9x_d3d_vs9_select). */
        for (i = 0ul; i < count; ++i) {
            v9x_d3d_vs_state(context)->func9 = words[i];
            v9x_d3d_vs_state(context)->dirty9 = 1ul;
            if (words[i] != 0ul) {
                v9x_d3d_ddi7_log("dx9-vs-func", words[i], 0ul, 0ul, 0ul);
            }
        }
        return 1;

    case V9X_DP2OP_CREATEVERTEXSHADERFUNC:
    {
        /* Handle, bytes, then the code. */
        DWORD at = 0ul;

        for (i = 0ul; i < count; ++i) {
            const DWORD *entry = (const DWORD *)(payload + at);

            v9x_d3d_ps_log("vs9-create", entry[0], entry[1],
                           entry[1] >= 4ul ? entry[2] : 0ul, 0ul);
            v9x_d3d_vs9_keep_func(context, entry[0], entry + 2,
                                  entry[1] / 4ul);
            at += 8ul + entry[1];
        }
        return 1;
    }

    case V9X_DP2OP_DELETEVERTEXSHADERFUNC:
        for (i = 0ul; i < count; ++i) {
            v9x_d3d_vs9_forget_func(context, words[i]);
        }
        return 1;

    case V9X_DP2OP_SETSTREAMSOURCE2:
        /* Stream 0 as SETSTREAMSOURCE, with a byte offset into it. */
        for (i = 0ul; i < count; ++i) {
            const DWORD *entry = words + i * 4ul;

            if (entry[0] != 0ul) {
                if (entry[0] < V9X_VS11_STREAMS) {
                    V9X_D3D_VS_STATE *vs = v9x_d3d_vs_state(context);

                    vs->stream[entry[0]] = entry[1];
                    vs->offset[entry[0]] = entry[2];
                    vs->stride[entry[0]] = entry[3];
                }
                v9x_d3d_ddi7_log("dx9-stream-n", entry[0], entry[1],
                                 entry[2], 0ul);
                continue;
            }
            if (entry[2] != 0ul) {
                v9x_d3d_ddi7_log("dx9-stream-offset", entry[1], entry[2],
                                 entry[3], 0ul);
            }
            context->ddi8_stream = entry[1];
            context->ddi9_stream_offset = entry[2];
            context->ddi8_stream_stride = entry[3];
            context->ddi8_stream_user = 0ul;
        }
        return 1;

    case V9X_DP2OP_SETRENDERTARGET2:
        /* One target: index 0 replaces it and keeps the depth. */
        for (i = 0ul; i < count; ++i) {
            if (words[i * 2ul] != 0ul) {
                v9x_d3d_ddi7_log("dx9-rt-index", words[i * 2ul],
                                 words[i * 2ul + 1ul], 0ul, 0ul);
                continue;
            }
            v9x_d3d_ddi7_set_target(context, words[i * 2ul + 1ul],
                                    context->ddi9_depth);
        }
        return 1;

    case V9X_DP2OP_SETDEPTHSTENCIL:
        for (i = 0ul; i < count; ++i) {
            v9x_d3d_ddi7_set_target(context, context->ddi9_target,
                                    words[i]);
        }
        return 1;

    case V9X_DP2OP_SETSCISSORRECT:
        /* A RECT, the last entry standing; edges left of or above the
         * target are taken as 0. */
        if (count != 0ul) {
            const DWORD *r = words + (count - 1ul) * 4ul;
            DWORD rect[4];

            for (i = 0ul; i < 4ul; ++i) {
                rect[i] = (long)r[i] < 0l ? 0ul : r[i];
            }
            v9x_d3d_scissor_record(context, context->ddi9_scissor_enable,
                                   rect);
        }
        return 1;

    case V9X_DP2OP_SETSTREAMSOURCEFREQ:
        /* Instancing is not claimed; a divider other than 1 says
         * otherwise. */
        for (i = 0ul; i < count; ++i) {
            if (words[i * 2ul + 1ul] != 1ul) {
                v9x_d3d_ddi7_log("dx9-stream-freq", words[i * 2ul],
                                 words[i * 2ul + 1ul], 0ul, 0ul);
            }
        }
        return 1;

    case V9X_DP2OP_CREATEQUERY:
    case V9X_DP2OP_ISSUEQUERY:
    case V9X_DP2OP_DELETEQUERY:
        /* No query is claimed (GETD3DQUERYCOUNT 0), so none should come;
         * one that does is logged with its ID and type or flags. */
        v9x_d3d_ddi7_log("dx9-query", op, count, bytes >= 4ul ? words[0]
                                                              : 0ul,
                         bytes >= 8ul ? words[1] : 0ul);
        return 1;

    case V9X_DP2OP_BLT:
        /* StretchRect: arrives, and refused it lost the device
         * (v9x_d3d_ddi9_blt). */
        if (bytes == count * V9X_D3D_DDI9_BLT_DWORDS * 4ul &&
            v9x_d3d_ddi9_blt(context, words, count)) {
            return 1;
        }
        v9x_d3d_dp2_draw_run();
        return 0;

    case V9X_DP2OP_SURFACEBLT:
    case V9X_DP2OP_COLORFILL:
    case V9X_DP2OP_GENERATEMIPSUBLEVELS:
        /* UpdateSurface, ColorFill and mip generation are not claimed
         * (spec question 4): back to the runtime's parser, as DDI 8's
         * VOLUMEBLT is. */
        v9x_d3d_dp2_draw_run();
        return 0;

    case V9X_DP2OP_SETPIXELSHADERCONSTI:
    case V9X_DP2OP_SETPIXELSHADERCONSTB:
        /* Each entry dwRegister, dwCount, then dwCount registers: four
         * INT32s each for I, one BOOL DWORD for B (d3dhal.h 1390-1397,
         * 1291-1298); the walker has checked the lengths. */
        v9x_d3d_dp2_draw_run();
        v9x_d3d_ps9_set_ints_bools(v9x_d3d_ps9_state(context),
                                   op == V9X_DP2OP_SETPIXELSHADERCONSTI,
                                   count, payload);
        return 1;

    case V9X_DP2OP_SETVERTEXSHADERCONSTI:
    case V9X_DP2OP_SETVERTEXSHADERCONSTB:
    {
        /* As the pixel shader's: they choose a vs_2_0's program
         * (v9x_d3d_vs_flows). */
        V9X_D3D_VS_STATE *vs = v9x_d3d_vs_state(context);
        int four = op == V9X_DP2OP_SETVERTEXSHADERCONSTI;
        DWORD at = 0ul;

        for (i = 0ul; i < count; ++i) {
            const DWORD *entry = (const DWORD *)(payload + at);
            DWORD r;
            DWORD k;

            for (r = 0ul; r < entry[1] && entry[0] < 16ul &&
                          entry[0] + r < 16ul; ++r) {
                if (!four) {
                    vs->flow.b[entry[0] + r] = entry[2ul + r];
                    continue;
                }
                for (k = 0ul; k < 4ul; ++k) {
                    vs->flow.i[entry[0] + r][k] =
                        (v9x_s32)entry[2ul + 4ul * r + k];
                }
            }
            at += 8ul + entry[1] * (four ? 16ul : 4ul);
        }
        vs->dirty9 = 1ul;
        return 1;
    }

    default:
        return 1;
    }
}

/*
 * A DX8 or DX9 record run into the context's vertex processing state
 * (step 2 of docs\plans\ati-gcn-hardware-vertex-processing.md), beside
 * the software path's handling, which it does not change. Only in the
 * process that made the context: the state is that process's memory, and
 * a flush from another (DDHELP) must not touch it (docs\decisions\
 * 2026-10-27-haswell-tnl-step6-d3d-device.md). The first refusals are
 * logged; the rest are counted in the state and summed at destroy.
 */
#define V9X_D3D_VP_REFUSALS_LOGGED 8ul
static DWORD v9x_d3d_vp_refusals_logged;

static void v9x_d3d_vp_feed(const V9X_D3D_CONTEXT *context, v9x_u32 op,
                            v9x_u32 count, const v9x_u8 *payload,
                            v9x_u32 bytes)
{
    if (context->vp == 0 || context->pid != GetCurrentProcessId()) {
        return;
    }
    if (v9x_vp_record((V9X_VP_STATE *)context->vp, op, count, payload,
                      bytes) != V9X_VP_OK &&
        v9x_d3d_vp_refusals_logged < V9X_D3D_VP_REFUSALS_LOGGED) {
        ++v9x_d3d_vp_refusals_logged;
        v9x_d3d_ddi7_log("vp-refused", op, count, bytes,
                         bytes >= 4ul ? *(const DWORD *)payload : 0ul);
    }
}

/* What a DDI 9 context was sent, as V9XD7.LOG lines at its destroy: one
 * per opcode with a count, the running totals since boot (the counts are
 * shared, as the log is). */
static void v9x_d3d_ddi9_summary(const V9X_D3D_CONTEXT *context)
{
    DWORD at;

    v9x_d3d_ddi7_log("dx9-summary", (DWORD)context, context->ddi9_target,
                     context->ddi9_depth, 0ul);
    /* Step 3's in-place draws since boot: drawn, declined (plan, split or
     * engine), and left to the CPU for a z off [0, 1]. */
    v9x_d3d_fetch_log("dx9-fetch", v9x_d3d_fetch_drawn,
                      v9x_d3d_fetch_declined, v9x_d3d_fetch_depth,
                      v9x_d3d_ps9_state(context)->triangles);
    v9x_d3d_fetch_log("dx9-fetch-why", v9x_d3d_fetch_why[0],
                      v9x_d3d_fetch_why[1], v9x_d3d_fetch_why[2],
                      v9x_d3d_fetch_why[3]);
    v9x_d3d_fetch_log("dx9-fetch-eng", v9x_d3d_fetch_why[4],
                      v9x_d3d_fetch_engine_why[0], v9x_d3d_fetch_engine_why[1],
                      v9x_d3d_fetch_engine_why[2]);
    v9x_d3d_fetch_log("dx9-fetch-en4", v9x_d3d_fetch_engine_why[3],
                      v9x_d3d_fetch_engine_why[4], v9x_d3d_fetch_engine_why[5],
                      v9x_d3d_fetch_engine_why[6]);
    v9x_d3d_fetch_log("dx9-fetch-en8", v9x_d3d_fetch_engine_why[7],
                      v9x_d3d_fetch_engine_why[8], v9x_d3d_fetch_most_bytes,
                      v9x_d3d_fetch_too_large_bytes);
    /* Vertex shader draws (step 4's wiring): drawn, no path, program,
     * shape; engine declined, submission failed, no declaration, inputs
     * the declaration lacks. */
    for (at = 0ul; at < 2ul; ++at) {
        const DWORD *fate = v9x_d3d_vs9_fate[at];

        v9x_d3d_fetch_log(at == 0ul ? "dx9-vs" : "dx9-ff", fate[0],
                          fate[1], fate[2], fate[3]);
        v9x_d3d_fetch_log(at == 0ul ? "dx9-vs2" : "dx9-ff2", fate[4],
                          fate[5], fate[6], fate[7]);
        v9x_d3d_fetch_log(at == 0ul ? "dx9-vs-shp" : "dx9-ff-shp",
                          v9x_d3d_vs9_shape_why[at][0],
                          v9x_d3d_vs9_shape_why[at][1],
                          v9x_d3d_vs9_shape_why[at][2],
                          v9x_d3d_vs9_shape_why[at][3]);
        v9x_d3d_fetch_log(at == 0ul ? "dx9-vs-sh4" : "dx9-ff-sh4",
                          v9x_d3d_vs9_shape_why[at][4],
                          v9x_d3d_vs9_shape_why[at][5],
                          v9x_d3d_vs9_shape_why[at][6],
                          v9x_d3d_vs9_shape_why[at][7]);
        v9x_d3d_fetch_log(at == 0ul ? "dx9-vs-eng" : "dx9-ff-eng",
                          v9x_d3d_vs9_engine_why[at][0],
                          v9x_d3d_vs9_engine_why[at][1],
                          v9x_d3d_vs9_engine_why[at][2],
                          v9x_d3d_vs9_engine_why[at][3]);
        v9x_d3d_fetch_log(at == 0ul ? "dx9-vs-en5" : "dx9-ff-en5",
                          v9x_d3d_vs9_engine_why[at][4],
                          v9x_d3d_vs9_engine_why[at][5],
                          v9x_d3d_vs9_engine_why[at][6],
                          v9x_d3d_vs9_engine_why[at][7]);
        v9x_d3d_fetch_log(at == 0ul ? "dx9-vs-en9" : "dx9-ff-en9",
                          v9x_d3d_vs9_engine_why[at][8],
                          v9x_d3d_vs9_engine_why[at][9], 0ul, 0ul);
    }
    for (at = 0ul; at < V9X_D3D_DDI9_OP_SLOTS; ++at) {
        if (v9x_d3d_ddi9_op_counts[at] != 0ul) {
            v9x_d3d_ddi7_log("dx9-count", V9X_D3D_DDI9_OP_FIRST + at,
                             v9x_d3d_ddi9_op_counts[at], 0ul, 0ul);
        }
    }
}

static DWORD v9x_d3d_draw_primitives2_body(
    V9X_D3DHAL_DRAWPRIMITIVES2DATA *data);

/* The capture entry of the call in progress (d3d_dp2_ring.h), or null. */
static V9X_DP2R_ENTRY *v9x_d3d_dp2_ring_entry;

static void v9x_d3d_dp2_ring_record(void *opaque, v9x_u32 op, v9x_u32 count,
                                    const v9x_u8 *payload, v9x_u32 bytes)
{
    (void)opaque;
    v9x_dp2_ring_record(v9x_d3d_dp2_ring_entry, op, count, payload, bytes);
}

/* Timed as V9X_TIME_D3D_CALLS; the work is in the body. */
DWORD v9x_d3d_dp2_serial;

DWORD __stdcall V9xD3dDrawPrimitives2(V9X_D3DHAL_DRAWPRIMITIVES2DATA *data)
{
    DWORD started = V9X_TIME_BEGIN();
    DWORD result;
    V9X_DP2R_ENTRY *ring = 0;
    DWORD records_before = 0ul;
    DWORD triangles_before = 0ul;

    ++v9x_d3d_dp2_serial;
    if (data != 0 && v9x_hal != 0) {
        ring = v9x_dp2_ring_call(v9x_d3d_dp2_capture_armed());
    }
    if (ring != 0) {
        ring->flags = data->dwFlags;
        ring->command_offset = data->dwCommandOffset;
        ring->command_length = data->dwCommandLength;
        ring->vertex_offset = data->dwVertexOffset;
        ring->vertex_length = data->dwVertexLength;
        ring->command_surface = (v9x_u32)data->lpDDCommands;
        ring->vertex_surface = (v9x_u32)data->lpVertices;
        ring->vertex_type = data->dwVertexType;
        ring->req_vertex = data->dwReqVertexBufSize;
        ring->req_command = data->dwReqCommandBufSize;
        records_before = v9x_hal->d3d_diagnostics.dp2_records;
        triangles_before = v9x_hal->d3d_diagnostics.dp2_triangles;
    }
    v9x_d3d_dp2_ring_entry = ring;
    v9x_d3d_vbres_call();
    v9x_d3d_soft_census_call_begin();
    result = v9x_d3d_draw_primitives2_body(data);
    v9x_d3d_soft_census_call_end();
    v9x_d3d_dp2_ring_entry = 0;
    if (ring != 0) {
        ring->records = v9x_hal->d3d_diagnostics.dp2_records - records_before;
        ring->triangles =
            v9x_hal->d3d_diagnostics.dp2_triangles - triangles_before;
        v9x_dp2_ring_done(ring);
    }

    V9X_TIME_END(V9X_TIME_D3D_CALLS, started);
    return result;
}

static DWORD v9x_d3d_draw_primitives2_body(
    V9X_D3DHAL_DRAWPRIMITIVES2DATA *data)
{
    V9X_FPU_AREA fpu;
    const V9X_D3D_ENGINE_OPS *ops = v9x_d3d_engine();
    V9X_D3D_CONTEXT *context;
    BYTE *commands;
    BYTE *vertices;
    V9X_DP2_STREAM stream;
    V9X_DP2_SINK sink;
    V9X_DP2_RESULT walked;
    V9X_D3D_DP2_USER user;
    V9X_DP2_FVF fvf;
    V9X_D3D_TNL_LAYOUT tnl_layout;
    int tnl = 0;
    int pool_by_draw = 0;
    V9X_R3D_RECORDS *run = &v9x_d3d_dp2_run;

    if (data == 0) {
        return V9X_DDHAL_DRIVER_HANDLED;
    }
    if (v9x_hal != 0) {
        ++v9x_hal->d3d_diagnostics.dp2_calls;
        v9x_hal->d3d_diagnostics.dp2_flags_seen |= data->dwFlags;
    }
    v9x_fpu_save(&fpu);
    context = v9x_d3d_context_from_handle(data->dwhContext);

    /*
     * Object-space vertices, for a context with the T&L device (step 6):
     * the pre-transformed layout is left empty but for its stride, and
     * the callbacks take the T&L path before they read it.
     */
    if (!v9x_dp2_fvf_layout(data->dwVertexType, &fvf) && context != 0 &&
        context->tnl != 0 &&
        v9x_d3d_tnl_layout(data->dwVertexType, &tnl_layout)) {
        tnl = 1;
        fvf.stride = tnl_layout.stride;
        fvf.diffuse = V9X_DP2_FVF_ABSENT;
        fvf.specular = V9X_DP2_FVF_ABSENT;
        fvf.tex0 = V9X_DP2_FVF_ABSENT;
        fvf.tex0_floats = 0ul;
        fvf.tex_sets = 0ul;
        fvf.psize = V9X_DP2_FVF_ABSENT;
    }

    /*
     * DDI 8 names the vertex format in the command stream
     * (SETVERTEXSHADER) and draws from stream 0, so a call whose
     * dwVertexType this driver cannot read still has work in it. Its own
     * vertices are then read only by a draw that names them
     * (SETSTREAMSOURCEUM), under the stream's format and stride, and
     * checked there; the DDI 6 records see an empty pool.
     */
    if (!tnl && context != 0 && context->ddi8 != 0ul &&
        !v9x_dp2_fvf_layout(data->dwVertexType, &fvf)) {
        (void)v9x_dp2_fvf_layout(V9X_D3DFVF_TLVERTEX, &fvf);
        pool_by_draw = 1;
    }

    /*
     * Nothing to draw with, or nothing to draw from. Answered DD_OK with
     * nothing drawn, which is what the DX5 entry points do for the same
     * conditions; an error here would stop an application over a frame.
     */
    if (!tnl && !pool_by_draw &&
        !v9x_dp2_fvf_layout(data->dwVertexType, &fvf)) {
        if (v9x_hal != 0) {
            ++v9x_hal->d3d_diagnostics.dp2_refused_fvf;
            v9x_hal->d3d_diagnostics.dp2_fvf_last = data->dwVertexType;
        }
        data->dwErrorOffset = 0ul;
        data->ddrval = V9X_DD_OK;
        v9x_fpu_restore(&fpu);
        return V9X_DDHAL_DRIVER_HANDLED;
    }
    commands = v9x_d3d_dp2_memory(data->lpDDCommands, 0ul);
    vertices = (data->dwFlags & V9X_D3DHALDP2_USERMEMVERTICES) != 0ul
                   ? (BYTE *)data->lpVertices
                   : v9x_d3d_dp2_memory(data->lpVertices, 1ul);
    if (ops == 0 || context == 0 || !ops->ready() || commands == 0 ||
        (data->dwVertexLength != 0ul && !pool_by_draw &&
         (vertices == 0 ||
          !v9x_d3d_dp2_readable(1ul, vertices + data->dwVertexOffset,
                                data->dwVertexLength * fvf.stride))) ||
        !v9x_d3d_dp2_readable(0ul, commands + data->dwCommandOffset,
                              data->dwCommandLength)) {
        if (v9x_hal != 0) {
            ++v9x_hal->d3d_diagnostics.dp2_refused_buffers;
        }
        data->dwErrorOffset = 0ul;
        data->ddrval = V9X_DD_OK;
        v9x_fpu_restore(&fpu);
        return V9X_DDHAL_DRIVER_HANDLED;
    }

    stream.commands = commands + data->dwCommandOffset;
    stream.command_bytes = data->dwCommandLength;
    stream.vertices = vertices != 0 ? vertices + data->dwVertexOffset : 0;
    stream.vertex_count =
        vertices != 0 && !pool_by_draw ? data->dwVertexLength : 0ul;
    stream.vertex_stride = fvf.stride;

    /* Triangles another context left pending are drawn on it first: the
     * batch sink draws on whichever context it names. */
    if (run->pending != 0ul &&
        (v9x_d3d_dp2_batch_sink.context != context ||
         v9x_d3d_dp2_batch_sink.ops != ops)) {
        v9x_d3d_dp2_flush_pending();
    }
    v9x_d3d_dp2_batch_sink.ops = ops;
    v9x_d3d_dp2_batch_sink.context = context;
    v9x_d3d_dp2_batch_sink.uv1_base = v9x_d3d_dp2_storage;
    v9x_d3d_dp2_batch_sink.uv1 = v9x_d3d_dp2_storage_uv1;
    run->vertices = v9x_d3d_dp2_storage;
    run->texcoords1 = v9x_d3d_dp2_storage_uv1;
    run->capacity = (v9x_u32)v9x_d3d_batch_triangles(ops);
    run->batch = v9x_d3d_records_batch;
    run->user = &v9x_d3d_dp2_batch_sink;
    if (run->pending == 0ul) {
        run->record_count = 0ul;
    }

    user.context = context;
    user.run = run;
    user.rstates = data->lpdwRStates;
    user.fvf = v9x_dp2_fvf_is_tlvertex(&fvf) ? 0 : &fvf;
    user.layout = &fvf;
    user.two_stages = ops->limits->texture_stages >= 2ul;
    user.ops = ops;
    user.tnl_layout = tnl ? &tnl_layout : 0;
    user.sink = &sink;
    user.call_vertices = stream.vertices;
    user.call_vertex_count = vertices != 0 ? data->dwVertexLength : 0ul;
    if (!tnl && !v9x_dp2_fvf_is_tlvertex(&fvf) && v9x_hal != 0) {
        ++v9x_hal->d3d_diagnostics.dp2_converted_calls;
        v9x_hal->d3d_diagnostics.dp2_fvf_last = data->dwVertexType;
    }
    if (user.rstates != 0 && user.rstates != v9x_d3d_dp2_probed_rstates) {
        if (IsBadWritePtr(user.rstates,
                          V9X_D3DHAL_MAX_RSTATES_DX6 * sizeof(DWORD))) {
            user.rstates = 0;
        } else {
            v9x_d3d_dp2_probed_rstates = user.rstates;
        }
    }

    sink.user = &user;
    sink.render_state = v9x_d3d_dp2_render_state;
    sink.stage_state = v9x_d3d_dp2_stage_state;
    sink.list = v9x_d3d_dp2_list;
    sink.fan = v9x_d3d_dp2_fan;
    sink.triangle = v9x_d3d_dp2_triangle;
    sink.point = v9x_d3d_dp2_point;
    sink.line = v9x_d3d_dp2_line;
    sink.indexed_list = v9x_d3d_dp2_indexed_list;
    sink.record = v9x_d3d_dp2_ring_entry != 0 ? v9x_d3d_dp2_ring_record : 0;
    /* Every context, for VIEWPORTINFO; the sink refuses the other DirectX 7
     * records outside DDI 7, as having no sink did. */
    sink.dx7 = v9x_d3d_dp2_dx7;
    sink.dx8 = user.context->ddi8 != 0ul ? v9x_d3d_dp2_dx8 : 0;
    sink.dx9 = user.context->ddi9 != 0ul ? v9x_d3d_dp2_dx9 : 0;
    sink.hold = user.context->sblock != 0 ? v9x_d3d_dp2_hold : 0;

    v9x_dp2_walk(&stream, &sink, &walked);
    /*
     * A record this walker does not parse goes to the runtime's own parser
     * when it gave us one, and the walk resumes after it. The pending run
     * is drawn first so the order of the stream is kept. Bounded, so a
     * parser that keeps answering with the same record cannot hold the
     * Win16 lock forever; what is left over is handed back with
     * D3DERR_COMMAND_UNPARSED as before.
     */
    {
        DWORD rounds = 0ul;
        V9X_DP2_RESULT next;

        while (walked.status == V9X_DP2_UNPARSED &&
               v9x_d3d_parse_unknown != 0 && rounds < 64ul) {
            const v9x_u8 *at = stream.commands + walked.stop_offset;
            void *after = 0;
            DWORD parsed;
            DWORD resumed;

            ++rounds;
            v9x_d3d_dp2_draw_run();
            parsed = v9x_d3d_parse_unknown((void *)at, &after);
            if (parsed != V9X_DD_OK || after == 0 ||
                (const v9x_u8 *)after <= at ||
                (const v9x_u8 *)after > stream.commands +
                                            stream.command_bytes) {
                break;
            }
            if (v9x_hal != 0) {
                ++v9x_hal->d3d_diagnostics.dp2_parsed_by_runtime;
            }
            resumed = (DWORD)((const v9x_u8 *)after - stream.commands);
            {
                V9X_DP2_STREAM rest = stream;

                rest.commands = stream.commands + resumed;
                rest.command_bytes = stream.command_bytes - resumed;
                v9x_dp2_walk(&rest, &sink, &next);
            }
            walked.records += next.records + 1ul;
            walked.triangles += next.triangles;
            walked.states += next.states;
            walked.stage_states += next.stage_states;
            walked.undrawn += next.undrawn;
            walked.ops_seen[0] |= next.ops_seen[0];
            walked.ops_seen[1] |= next.ops_seen[1];
            walked.status = next.status;
            walked.stop_op = next.stop_op;
            walked.stop_offset = resumed + next.stop_offset;
        }
    }
    /* No flush here: what is pending waits for the next call, a state
     * change or v9x_d3d_dp2_flush_pending (see v9x_d3d_dp2_run). A T&L
     * batch is the exception: it is drawn before the call returns, since
     * nothing outside DrawPrimitives2 knows to draw it. */
    if (v9x_d3d_tnl_pending(context)) {
        v9x_d3d_dp2_draw_run();
    }

    if (v9x_hal != 0) {
        V9X_D3D_DIAGNOSTICS *d = &v9x_hal->d3d_diagnostics;

        d->dp2_records += walked.records;
        d->dp2_triangles += walked.triangles;
        d->dp2_states += walked.states;
        d->dp2_stage_states += walked.stage_states;
        d->dp2_undrawn += walked.undrawn;
        d->dp2_ops_seen[0] |= walked.ops_seen[0];
        d->dp2_ops_seen[1] |= walked.ops_seen[1];
        ++d->render_primitive_calls;
        if (walked.status == V9X_DP2_UNPARSED) {
            ++d->dp2_unparsed;
            d->dp2_unparsed_op_last = walked.stop_op;
            if (user.context->ddi7 != 0ul) {
                v9x_d3d_ddi7_log("unparsed", walked.stop_op,
                                 walked.stop_offset, 0ul, 0ul);
            }
        } else if (walked.status == V9X_DP2_MALFORMED) {
            ++d->dp2_malformed;
            d->dp2_malformed_op_last = walked.stop_op;
            if (user.context->ddi9 != 0ul) {
                v9x_d3d_ddi7_log("dx9-malformed", walked.stop_op,
                                 walked.stop_offset, 0ul, 0ul);
            }
        }
    }

    /*
     * An opcode the walker does not parse goes back to the runtime with its
     * offset, which is the interface's contract for an execute buffer's own
     * instructions: the runtime parses that record and calls again with the
     * rest. A malformed record is this call's own description - an index or
     * a count outside the buffers - and is answered as the DX5 indexed path
     * answers a bad index.
     */
    data->dwErrorOffset = data->dwCommandOffset + walked.stop_offset;
    if (walked.status == V9X_DP2_UNPARSED) {
        data->ddrval = V9X_D3DERR_COMMAND_UNPARSED;
    } else if (walked.status == V9X_DP2_MALFORMED) {
        data->ddrval = 0x80070057ul;
    } else {
        data->ddrval = V9X_DD_OK;
        /* At DDI 9 the runtime reads [dwCommandOffset, dwErrorOffset)
         * back as D3DHAL_DP2RESPONSE records: given the end of the
         * commands, its debug build read them as responses and asserted
         * "pCmd->dwTotalSize >= sizeof( D3DHAL_DP2RESPONSE )" without end
         * (the 4570, boots 350-351); given an empty span, V9XD9 drew and
         * the runtime said nothing (boot 352). No header states it; it is
         * where a driver would write RESPONSEQUERY (the spec's question
         * 7). A call that leaves no response says so. */
        if (user.context->ddi9 != 0ul) {
            data->dwErrorOffset = data->dwCommandOffset;
        }
    }
    /* DDI 9: what the first calls were given and answered, while how the
     * runtime reads responses back is measured (the spec's question 7;
     * its debug build asserted on a response after a call answered
     * DD_OK, the 4570 boot 350). */
    if (user.context->ddi9 != 0ul && v9x_d3d_ddi9_calls_logged < 48ul) {
        ++v9x_d3d_ddi9_calls_logged;
        v9x_d3d_ddi7_log("dx9-dp2", data->dwCommandOffset,
                         data->dwCommandLength, data->dwErrorOffset,
                         data->ddrval);
        v9x_d3d_ddi7_log("dx9-dp2b", data->dwFlags, data->dwVertexOffset,
                         data->dwVertexLength, walked.records);
    }
    v9x_fpu_restore(&fpu);
    return V9X_DDHAL_DRIVER_HANDLED;
}

/*
 * ValidateTextureStageState: whether the current stage setup draws in one
 * pass. Required by this runtime before it keeps the DDI 6 table at all
 * (see v9x_guid_d3d_parse_unknown). One pass for the stage-0 combines the
 * DX5 blends express exactly - the ones the extended caps claim - and
 * D3DERR_UNSUPPORTEDCOLOROPERATION for the rest, which v9x_d3d_dp2_express_
 * stage would draw as MODULATE: an application that asks deserves the truth
 * rather than the approximation.
 */
DWORD __stdcall V9xD3dValidateTextureStageState(
    V9X_D3DHAL_VALIDATETEXTURESTAGESTATEDATA *data)
{
    V9X_D3D_CONTEXT *context;
    DWORD op;

    if (data == 0) {
        return V9X_DDHAL_DRIVER_HANDLED;
    }
    V9X_DP2_RING_EVENT(V9X_DP2R_VALIDATE_TSS, data->dwhContext, 0ul);
    context = v9x_d3d_context_from_handle(data->dwhContext);
    if (context == 0) {
        data->dwNumPasses = 0ul;
        data->ddrval = 0x80070057ul;
        return V9X_DDHAL_DRIVER_HANDLED;
    }
#if V9X_D3D_VTSS_ONE_PASS
    /* Step 3's measurement: 3DMark 2001 SE stopped with "failed to
     * validate material" before making a shader (boot 118). Every question
     * is recorded and answered one pass, so the program goes on to make
     * its shaders; draws under them are not drawn anyway. */
    if (context->ddi8 != 0ul) {
        v9x_d3d_ps_log("vtss", context->ddi8_ps,
                       (context->stage_two << 16) | context->stage_color_op,
                       context->ddi8_stage_texture[2],
                       context->ddi8_stage_texture[3]);
        data->dwNumPasses = 1ul;
        data->ddrval = V9X_DD_OK;
        return V9X_DDHAL_DRIVER_HANDLED;
    }
#endif
    /* Stages a DDI 8 draw takes through their own pixel shader - a cube,
     * DOTPRODUCT3, BUMPENVMAP - are one pass when that program exists,
     * whatever the two units would have said of them; only when the
     * program is the whole setup (v9x_d3d_ps_fixed_tokens). */
    {
        v9x_u32 tokens[V9X_D3D_PS_FIXED_DWORDS];
        V9X_PS11_PROGRAM parsed;
        v9x_u32 where;
        v9x_u32 dwords = v9x_d3d_ps_fixed_tokens(v9x_d3d_engine(), context,
                                                 1, tokens);

        /* Only a program PS 1.1 takes: four stages can pass its eight
         * arithmetic instructions (2026-12-19). */
        if (dwords != 0ul &&
            v9x_ps11_parse(tokens, dwords, &parsed, &where) ==
                V9X_PS11_OK) {
            data->dwNumPasses = 1ul;
            data->ddrval = V9X_DD_OK;
            return V9X_DDHAL_DRIVER_HANDLED;
        }
    }
    /* A third stage the program did not take is not drawn: refused, so
     * the application draws it as a pass of its own (DDI 7's three
     * stages, 2026-12-19; DDI 8's too). One the units fold is theirs, and
     * answered with the pair below. */
    if (v9x_d3d_stage2_unfolded(context) || v9x_d3d_stage3_on(context)) {
        data->dwNumPasses = 0ul;
        data->ddrval = 0x88760819ul;
        return V9X_DDHAL_DRIVER_HANDLED;
    }
    /* With two stages the pair is answered whole: one pass when the
     * engine's two units draw it exactly, refused otherwise; and when
     * stage 1 changes nothing, stage 0 is answered as before. stage_two
     * is kept only on an engine that draws two stages. */
    if (context->stage_two == V9X_D3D_STAGES_TWO) {
        data->dwNumPasses = 1ul;
        data->ddrval = V9X_DD_OK;
        return V9X_DDHAL_DRIVER_HANDLED;
    }
    if (context->stage_two == V9X_D3D_STAGES_REFUSE) {
        if (v9x_hal != 0) {
            ++v9x_hal->d3d_diagnostics.two_unit_validate_refused;
        }
        data->dwNumPasses = 0ul;
        data->ddrval = 0x88760819ul;
        return V9X_DDHAL_DRIVER_HANDLED;
    }
    op = context->stage_color_op;
    if (v9x_d3d_stage0_one_unit(v9x_d3d_publish_engine(), context)) {
        data->dwNumPasses = 1ul;
        data->ddrval = V9X_DD_OK;
    } else {
        data->dwNumPasses = 0ul;
        data->ddrval = 0x88760819ul;
    }
    return V9X_DDHAL_DRIVER_HANDLED;
}

/*
 * The DX6 extended caps: the engine's nine DX5 fields, then what one texture
 * unit with the DX5 blends and no transform engine can say. Built per call
 * rather than kept in the shared block, so the block does not grow for an
 * answer that is a function of the nine.
 *
 * The guard band is the engine's coordinate range (see below). dwFVFCaps
 * is one texture coordinate set: zero ("TLVERTEX only") is what made
 * d3d8.dll refuse the HAL, see v9x_dp2_fvf_layout, and DrawPrimitives2
 * converts the other pre-transformed layouts it is then sent.
 * dwMaxTextureRepeat and dvMaxVertexW are not limits measured on any card:
 * the first is the DDK samples' customary 2048, the second large enough
 * that no W-based depth is refused.
 */
static void v9x_d3d_extended_caps7(V9X_D3DHAL_D3DEXTENDEDCAPS7 *caps)
{
    BYTE *bytes = (BYTE *)caps;
    DWORD index;

    for (index = 0ul; index < sizeof(*caps); ++index) {
        bytes[index] = 0u;
    }
    caps->dx5 = v9x_hal->d3d_extended_caps;
    caps->dx5.dwSize = sizeof(*caps);
    caps->dwMaxTextureRepeat = 2048ul;
    caps->dwMaxTextureAspectRatio =
        (v9x_hal->d3d_global.hwCaps.dpcTriCaps.dwTextureCaps &
         V9X_D3DPTEXTURECAPS_SQUAREONLY) != 0ul ? 1ul : 0ul;
    /* 16 where the engine claims anisotropy (the Haswell tri caps,
     * 2026-12-19), as DirectX 9's caps; 1 elsewhere. */
    caps->dwMaxAnisotropy =
        (v9x_hal->d3d_global.hwCaps.dpcTriCaps.dwRasterCaps &
         V9X_D3DPRASTERCAPS_ANISOTROPY) != 0ul
            ? V9X_D3D_CAPS9_MAX_ANISOTROPY : 1ul;
    /*
     * The guard band: the engine's own coordinate range, one pixel inside
     * it. Zero told the runtime that nothing off the target may reach the
     * driver, so it clipped and culled every triangle on the CPU before
     * calling DrawPrimitives2 - and Half-Life ran 32 % slower on the Rage
     * XL than at DDI 5 while the driver did less work (2026-10-06). The
     * core already clips to the target for an engine that needs it
     * (clip_in_core), so the runtime need not.
     */
    /*
     * For an engine the core clips for, and for one that draws inside its
     * own guard band (clip_in_core 0) where that was measured at DDI 6
     * (guard_band_ddi6: the HD 4600). Gen3 on 2026-10-06 showed what a
     * band published for an engine with neither does: Half-Life's
     * off-screen vertices reached builders that refused them, 298,000
     * batches a run. The Rage 128 draws its own band at DDI 5, but told of
     * it at DDI 6, 3DMark 2001 SE corrupted its data or hung A8U4I5 in
     * four runs of four, where the same build without it completed three
     * of three (2026-10-25); it is not told, and the runtime clips for it.
     */
    {
        const V9X_D3D_ENGINE_OPS *ops = v9x_d3d_publish_engine();
        float band = ops != 0 && ops->limits != 0 &&
                             (ops->limits->clip_in_core != 0ul ||
                              ops->limits->guard_band_ddi6 != 0ul) &&
                             ops->limits->coordinate_limit > 1.0f
                         ? ops->limits->coordinate_limit - 1.0f
                         : 0.0f;

        caps->dvGuardBandLeft = -band;
        caps->dvGuardBandTop = -band;
        caps->dvGuardBandRight = band;
        caps->dvGuardBandBottom = band;
    }
    caps->dwFVFCaps = 1ul;
    caps->dwTextureOpCaps = V9X_D3DTEXOPCAPS_DISABLE |
                            V9X_D3DTEXOPCAPS_SELECTARG1 |
                            V9X_D3DTEXOPCAPS_SELECTARG2 |
                            V9X_D3DTEXOPCAPS_MODULATE |
                            V9X_D3DTEXOPCAPS_BLENDTEXTUREALPHA;
    caps->wMaxTextureBlendStages = 1u;
    caps->wMaxSimultaneousTextures = 1u;
    /*
     * Two stages, two textures and two coordinate sets on an engine that
     * draws them in one pass (limits->texture_stages), with ADD, which a
     * second stage takes (v9x_d3d_state_stages). What one pass cannot draw
     * exactly, ValidateTextureStageState refuses, and an application then
     * draws its own passes as it did when told one stage.
     */
    {
        const V9X_D3D_ENGINE_OPS *ops = v9x_d3d_publish_engine();

        if (ops != 0 && ops->limits != 0 &&
            ops->limits->texture_stages >= 2ul) {
            caps->dwFVFCaps = 2ul;
            caps->dwTextureOpCaps |= V9X_D3DTEXOPCAPS_ADD;
            caps->wMaxTextureBlendStages = 2u;
            caps->wMaxSimultaneousTextures = 2u;
        }
    }
    caps->dvMaxVertexW = 1.0e10f;
    /* Every stencil operation, on an engine with a stencil in its depth
     * cell (limits->stencil_bits): Gen3's S5 encodes all eight. */
    {
        const V9X_D3D_ENGINE_OPS *ops = v9x_d3d_publish_engine();

        if (ops != 0 && ops->limits != 0 && ops->limits->stencil_bits != 0ul) {
            caps->dwStencilCaps = V9X_D3DSTENCILCAPS_ALL8;
        }
    }
    /* BUMPENVMAP, DOTPRODUCT3 and (where the engine has the format)
     * BUMPENVMAPLUMINANCE for a DDI 7 process on an engine that runs pixel
     * shaders, drawn through the stages' own program
     * (v9x_d3d_ddi7_fixed); three stages, the third an environment-mapped
     * bump's base, which ValidateTextureStageState refuses when the
     * program does not draw it (2026-12-19). */
    if (v9x_d3d_dp2_for_process() >= V9X_D3D_DDI7) {
        const V9X_D3D_ENGINE_OPS *ops = v9x_d3d_publish_engine();

        if (ops != 0 && ops->draw_shader != 0 && ops->limits != 0 &&
            ops->limits->texture_stages >= 2ul) {
            caps->dwTextureOpCaps |= V9X_D3DTEXOPCAPS_BUMPENVMAP |
                                     V9X_D3DTEXOPCAPS_DOTPRODUCT3 |
                                     V9X_D3D_TEXOPCAPS_DDI7_PROGRAM;
            if (ops->limits->bump_luminance != 0ul) {
                caps->dwTextureOpCaps |=
                    V9X_D3DTEXOPCAPS_BUMPENVMAPLUMINANCE;
            }
            caps->wMaxTextureBlendStages = 3u;
            caps->wMaxSimultaneousTextures = 3u;
            /* And four coordinate sets, which the program reads by each
             * stage's TEXCOORDINDEX (dwFVFCaps' low word). */
            caps->dwFVFCaps = (caps->dwFVFCaps & ~0x0000fffful) | 4ul;
        }
    }
    /* The T&L device's lights and vertex processing, for a DDI 7 process
     * (hardware T&L step 6): no clip planes and no blend matrices (a DDI 7
     * draw has no CPU path to blend on); texture generation since
     * 2026-12-18. */
#if V9X_D3D_TNL_DEVICE_OFFERED
    if (v9x_d3d_tnl_offered(v9x_d3d_dp2_for_process())) {
        caps->dwMaxActiveLights = V9X_D3D_TNL_MAX_ACTIVE_LIGHTS;
        /* Blending and user clip planes on the CPU (v9x_d3d_tnl_cpu_prim,
         * v9x_d3d_cpu_draw). */
        caps->wMaxVertexBlendMatrices = 4u;
        caps->wMaxUserClipPlanes = (WORD)V9X_D3D_TNL_CLIP_PLANES;
        caps->dwVertexProcessingCaps = V9X_D3DVTXPCAPS_TEXGEN |
                                       V9X_D3DVTXPCAPS_MATERIALSOURCE7 |
                                       V9X_D3DVTXPCAPS_VERTEXFOG |
                                       V9X_D3DVTXPCAPS_DIRECTIONALLIGHTS |
                                       V9X_D3DVTXPCAPS_POSITIONALLIGHTS |
                                       V9X_D3DVTXPCAPS_LOCALVIEWER;
    }
#endif
}

/*
 * GUID_ZPixelFormats: a DWORD count, then that many DDPIXELFORMATs. The
 * engine's 16-bit depth format, its 32-bit one where it has one, and that
 * cell with a stencil where it has that - widths from the engine limits
 * the core already sizes Z surfaces by. The Z fields share the RGB slots:
 * bit depth, stencil depth, Z mask, stencil mask.
 */
static DWORD v9x_d3d_z_pixel_formats(BYTE *out, DWORD room)
{
    const V9X_D3D_ENGINE_OPS *ops = v9x_d3d_publish_engine();
    DWORD bits = ops != 0 && ops->limits != 0
                     ? ops->limits->depth_bits_per_pixel : 0ul;
    /* And a 32-bit cell holding depth32_bits of depth, no stencil, for an
     * engine that takes one: D24X8 to Direct3D 8. */
    DWORD bits32 = ops != 0 && ops->limits != 0
                       ? ops->limits->depth32_bits : 0ul;
    /* And that cell with stencil_bits of stencil above the depth: D24S8,
     * DDPF_STENCILBUFFER with the stencil's depth in the R slot and its
     * mask in the B slot. */
    DWORD stencil = bits32 != 0ul && ops->limits->stencil_bits != 0ul &&
                            bits32 + ops->limits->stencil_bits <= 32ul
                        ? ops->limits->stencil_bits : 0ul;
    DWORD answer[1 + 3ul * (sizeof(V9X_DDPIXELFORMAT) / sizeof(DWORD))];
    V9X_DDPIXELFORMAT *format = (V9X_DDPIXELFORMAT *)&answer[1];
    DWORD bytes;
    DWORD index;

    answer[0] = bits != 0ul
                    ? (bits32 != 0ul ? (stencil != 0ul ? 3ul : 2ul) : 1ul)
                    : 0ul;
    format->dwSize = sizeof(V9X_DDPIXELFORMAT);
    format->dwFlags = V9X_DDPF_ZBUFFER;
    format->dwFourCC = 0ul;
    format->dwRGBBitCount = bits;
    format->dwRBitMask = 0ul;
    format->dwGBitMask = bits >= 32ul ? 0xfffffffful : (1ul << bits) - 1ul;
    format->dwBBitMask = 0ul;
    format->dwRGBAlphaBitMask = 0ul;
    format[1] = format[0];
    format[1].dwRGBBitCount = 32ul;
    format[1].dwGBitMask = bits32 >= 32ul ? 0xfffffffful
                                          : ((1ul << bits32) - 1ul)
                                                << ops->limits->depth32_shift;
    format[2] = format[1];
    format[2].dwFlags = V9X_DDPF_ZBUFFER | V9X_DDPF_STENCILBUFFER;
    format[2].dwRBitMask = stencil;
    /* Above the depth where it sits low (Gen3), below it where it sits
     * high (the FX 5200's Z24S8, depth32_shift). */
    format[2].dwBBitMask =
        stencil != 0ul
            ? ((1ul << stencil) - 1ul)
                  << (ops->limits->depth32_shift == 0ul ? bits32 : 0ul)
            : 0ul;
    bytes = sizeof(DWORD) +
            answer[0] * (DWORD)sizeof(V9X_DDPIXELFORMAT);
    for (index = 0ul; out != 0 && index < bytes && index < room; ++index) {
        out[index] = ((const BYTE *)answer)[index];
    }
    return bytes;
}

/*
 * Sixteen bytes, compared. The callbacks2 path below walks its own GUID
 * inline and is left as it is; this exists because a second GUID makes the
 * comparison worth naming.
 */
static int v9x_d3d_guid_matches(const BYTE *asked, const BYTE *known)
{
    DWORD index;

    for (index = 0ul; index < 16ul; ++index) {
        if (asked[index] != known[index]) {
            return 0;
        }
    }

    return 1;
}

/*
 * Every distinct GUID the runtime asks for, by Data1.
 *
 * driver_info_last held only the most recent and the trace ring is bounded,
 * so the 2026-09-20 run could name three of eighteen calls. The table is not
 * a set of results - whether each was served is a separate question - only
 * of what was asked.
 */
static void v9x_d3d_note_driver_info_guid(DWORD data1)
{
    DWORD index;
    DWORD count = v9x_hal->d3d_diagnostics.driver_info_guid_count;

    for (index = 0ul; index < count && index < 16ul; ++index) {
        if (v9x_hal->d3d_diagnostics.driver_info_guids[index] == data1) {
            return;
        }
    }
    if (count < 16ul) {
        v9x_hal->d3d_diagnostics.driver_info_guids[count] = data1;
    }
    ++v9x_hal->d3d_diagnostics.driver_info_guid_count;
}

/*
 * DDI 8's D3DCAPS8, from what a DDI 7 runtime is told: the shared block's
 * device caps and v9x_d3d_extended_caps7's, with the DX8 forms of the
 * words that changed (d3d_caps8.h) - docs\specifications\ddi8-on-win9x.md
 * section 3. No transform engine and no shaders: vertex processing stays
 * the runtime's, and both shader versions are 0.0.
 *
 * Where nothing here argues otherwise, a field is what the runtime builds
 * for itself from a DDI 7 driver's answers on this machine (V9XD32 T17,
 * all 53 fields, boot 111): MaxPrimitiveCount and MaxVertexIndex FFFFh,
 * MaxStreamStride 255, MaxPixelShaderValue 1.0. The exception is
 * MaxStreams, 0 there and 1 here, since a DDI 8 driver is sent stream 0.
 * MaxVertexIndex is 16 bits anyway: the indexed path that batches takes
 * WORD indices (v9x_d3d_dp2_indexed_list).
 */
#define V9X_D3D_CAPS8_MAX_VERTEX_INDEX    0x0000fffful
#define V9X_D3D_CAPS8_MAX_PRIMITIVE_COUNT 0x0000fffful
#define V9X_D3D_CAPS8_MAX_STREAM_STRIDE   255ul

/* D3DFVFCAPS_TEXCOORDCOUNTMASK (DDK d3d8caps.h), and the coordinate sets a
 * PS 1.1 draw's wide vertex carries. */
#define V9X_D3DFVFCAPS_TEXCOORDCOUNTMASK  0x0000fffful
#define V9X_D3D_PS_TEXCOORD_SETS          4ul

static void v9x_d3d_caps8(V9X_D3DCAPS8 *caps)
{
    const V9X_D3DDEVICEDESC_V1 *hw = &v9x_hal->d3d_global.hwCaps;
    const V9X_D3DPRIMCAPS *tri = &hw->dpcTriCaps;
    V9X_D3DHAL_D3DEXTENDEDCAPS7 ext;
    BYTE *bytes = (BYTE *)caps;
    DWORD index;

    v9x_d3d_extended_caps7(&ext);
    for (index = 0ul; index < sizeof(*caps); ++index) {
        bytes[index] = 0u;
    }
    caps->DeviceType = V9X_D3DDEVTYPE_HAL;
    caps->Caps2 = V9X_D3DCAPS2_CANRENDERWINDOWED;
    caps->PresentationIntervals = V9X_D3DPRESENT_INTERVAL_ONE |
                                  V9X_D3DPRESENT_INTERVAL_IMMEDIATE;
    caps->DevCaps = hw->dwDevCaps;
    caps->PrimitiveMiscCaps = v9x_d3d_caps8_misc(tri->dwMiscCaps);
    caps->RasterCaps = v9x_d3d_caps8_raster(tri->dwRasterCaps);
    caps->ZCmpCaps = tri->dwZCmpCaps;
    caps->SrcBlendCaps = tri->dwSrcBlendCaps;
    caps->DestBlendCaps = tri->dwDestBlendCaps;
    caps->AlphaCmpCaps = tri->dwAlphaCmpCaps;
    caps->ShadeCaps = tri->dwShadeCaps;
    caps->TextureCaps = v9x_d3d_caps8_texture(tri->dwTextureCaps,
                                              tri->dwTextureFilterCaps);
    caps->TextureFilterCaps = v9x_d3d_caps8_filter(tri->dwTextureFilterCaps);
    caps->TextureAddressCaps = tri->dwTextureAddressCaps;
    caps->LineCaps =
        v9x_d3d_caps8_lines((hw->dwFlags & V9X_D3DDD_LINECAPS) != 0ul);
    caps->MaxTextureWidth = ext.dx5.dwMaxTextureWidth;
    caps->MaxTextureHeight = ext.dx5.dwMaxTextureHeight;
    caps->MaxTextureRepeat = ext.dwMaxTextureRepeat;
    caps->MaxTextureAspectRatio = ext.dwMaxTextureAspectRatio;
    caps->MaxAnisotropy = ext.dwMaxAnisotropy;
    caps->MaxVertexW = ext.dvMaxVertexW;
    caps->GuardBandLeft = ext.dvGuardBandLeft;
    caps->GuardBandTop = ext.dvGuardBandTop;
    caps->GuardBandRight = ext.dvGuardBandRight;
    caps->GuardBandBottom = ext.dvGuardBandBottom;
    caps->ExtentsAdjust = ext.dvExtentsAdjust;
    caps->StencilCaps = ext.dwStencilCaps;
    caps->FVFCaps = ext.dwFVFCaps;
    caps->TextureOpCaps = ext.dwTextureOpCaps;
    caps->MaxTextureBlendStages = (DWORD)ext.wMaxTextureBlendStages;
    caps->MaxSimultaneousTextures = (DWORD)ext.wMaxSimultaneousTextures;
    /* One-pixel points: v9x_dp2_point_quad. */
    caps->MaxPointSize = 1.0f;
    caps->MaxPrimitiveCount = V9X_D3D_CAPS8_MAX_PRIMITIVE_COUNT;
    caps->MaxVertexIndex = V9X_D3D_CAPS8_MAX_VERTEX_INDEX;
    caps->MaxStreams = 1ul;
    caps->MaxStreamStride = V9X_D3D_CAPS8_MAX_STREAM_STRIDE;
    caps->VertexShaderVersion = V9X_D3DVS_VERSION(0, 0);
#if V9X_D3D_VS_CENSUS
    caps->MaxStreams = 16ul;
    caps->VertexShaderVersion = V9X_D3DVS_VERSION(1, 1);
    caps->MaxVertexShaderConst = 96ul;
#endif
#if V9X_D3D_TNL_DEVICE_OFFERED
    /* The T&L device's lights and vertex processing, as DDI 7's
     * (v9x_d3d_extended_caps7), DirectX 8's VERTEXFOG bit left out; and
     * four blend matrices, which the CPU path blends (v9x_d3d_cpu_draw);
     * by index among all 256 world matrices only where claimed
     * (V9X_D3D_TNL_INDEXED_CLAIMED). */
    if ((caps->DevCaps & V9X_D3DDEVCAPS_HWTRANSFORMANDLIGHT) != 0ul) {
        caps->MaxActiveLights = V9X_D3D_TNL_MAX_ACTIVE_LIGHTS;
        caps->MaxVertexBlendMatrices = 4ul;
        caps->MaxVertexBlendMatrixIndex =
            V9X_D3D_TNL_INDEXED_CLAIMED
                ? (DWORD)V9X_D3D_TNL_WORLD_MATRICES - 1ul : 0ul;
        caps->MaxUserClipPlanes = (DWORD)V9X_D3D_TNL_CLIP_PLANES;
#if V9X_D3D_VS11_CLAIMED
        caps->VertexShaderVersion = V9X_D3DVS_VERSION(1, 1);
        caps->MaxVertexShaderConst = V9X_VS11_CONSTANTS;
        /* Sixteen streams (2026-12-20): a vertex shader's on the CPU path
         * (v9x_d3d_tnl_cpu_setup_vs), streams 0 and 1 on the vertex stage
         * (draw_vs11); a declaration alone over several gathered into one
         * FVF vertex (v9x_d3d_vs_repack_draw). DirectX 9 keeps one. */
        caps->MaxStreams = V9X_VS11_STREAMS;
#endif
        /* Sized points and sprites, as a DDI 9 context has them on an
         * engine that draws them (v9x_d3d_points_sized): the CPU path
         * gives each transformed point its size. */
        {
            const V9X_D3D_ENGINE_OPS *point_ops = v9x_d3d_publish_engine();

            if (point_ops != 0 && point_ops->limits != 0 &&
                (point_ops->limits->dx9_features & V9X_D3D_DX9_POINT) !=
                    0ul) {
                caps->MaxPointSize = V9X_D3D_CAPS9_MAX_POINT_SIZE;
                caps->FVFCaps |= V9X_D3DFVFCAPS_PSIZE;
                caps->PrimitiveMiscCaps |= V9X_D3DPMISCCAPS_CLIPTLVERTS;
            }
            /* Driver-allocated vertex buffers (DDI 8's HWVERTEXBUFFER,
             * through the execute-buffer callbacks dd16.c gives Haswell
             * alone, the engine that keeps them). */
            if (point_ops != 0 && point_ops->vertex_buffer != 0) {
                caps->DevCaps |= V9X_D3DDEVCAPS_HWVERTEXBUFFER;
                /* And index buffers (2026-12-20): the engine keeps the
                 * static ones on the GPU and draws from them in place
                 * (ops->vertex_buffer). */
                if (V9X_D3D_HW_INDEX_BUFFERS) {
                    caps->DevCaps |= V9X_D3DDEVCAPS_HWINDEXBUFFER;
                }
            }
        }
        /* Projected coordinates: under hardware vertex processing the
         * runtime sends D3DTTFF_PROJECTED only to a driver that claims
         * it, and otherwise drops it, so the T&L device drew projected
         * maps undivided (V9XTNLP Projected, 2026-12-18). The kernels
         * and the CPU path divide per vertex, as the pre-transformed
         * path does. */
        caps->TextureCaps |= V9X_D3DPTEXTURECAPS_PROJECTED;
        caps->VertexProcessingCaps = V9X_D3DVTXPCAPS_TEXGEN |
                                     V9X_D3DVTXPCAPS_MATERIALSOURCE7 |
                                     V9X_D3DVTXPCAPS_DIRECTIONALLIGHTS |
                                     V9X_D3DVTXPCAPS_POSITIONALLIGHTS |
                                     V9X_D3DVTXPCAPS_LOCALVIEWER;
    }
#endif
    caps->PixelShaderVersion = V9X_D3DPS_VERSION(0, 0);
    caps->MaxPixelShaderValue = 1.0f;
    /* An engine that runs PS 1.1 kernels (step 5b); a 1.1 shader may read
     * t0-t3, so four textures with it, and four coordinate sets, which the
     * wide vertex carries (V9X_R3D_SHADER_FLOATS). Told two, 3DMark 2001
     * SE bound Nature's water cube to stage 1 and left stage 3, which its
     * texm3x3vspec samples, empty, and every water draw was refused; told
     * four, it binds stage 3 (the 4570, boots 137-138). */
    {
        const V9X_D3D_ENGINE_OPS *ops = v9x_d3d_publish_engine();

        if (ops != 0 && ops->draw_shader != 0) {
            /* 1.3 where the kernels run its instructions (ps11_extended,
             * 2026-12-20), texm3x2depth among them since the same day;
             * Sandy Bridge's kernel refuses that one at the draw. */
            caps->PixelShaderVersion = ops->ps11_extended != 0ul
                                           ? V9X_D3DPS_VERSION(1, 3)
                                           : V9X_D3DPS_VERSION(1, 1);
            caps->MaxTextureBlendStages = 4ul;
            caps->MaxSimultaneousTextures = 4ul;
            caps->FVFCaps = (caps->FVFCaps & ~V9X_D3DFVFCAPS_TEXCOORDCOUNTMASK) |
                            V9X_D3D_PS_TEXCOORD_SETS;
            /* BUMPENVMAP and DOTPRODUCT3 as fixed-function stage ops, drawn
             * through the stages' own ps.1.1 program (v9x_d3d_ps_fixed),
             * so only where shaders run and only told to DDI 8.
             * BUMPENVMAPLUMINANCE with them, as texbeml, where the engine
             * has a format that carries a luminance (v9x_d3d_formats8).
             * 3DMark 2001 SE runs both of its bump tests on them (the
             * 4570, boot 258). Its DOT3 test faulted through boots 247 to
             * 256 only while a d3d8 logging proxy of ours sat in its
             * folder: docs\issues\2026-11-14-haswell-3dmark2001se-dot3-
             * renderer-fault.md. */
            caps->TextureOpCaps |= V9X_D3DTEXOPCAPS_BUMPENVMAP |
                                   V9X_D3DTEXOPCAPS_DOTPRODUCT3;
            /* BLENDFACTORALPHA (drawn so since 2026-12-01, never claimed)
             * and MULTIPLYADD, both through the same program. GTA San
             * Andreas quits after its title without the pair: its car
             * renderer's caps test (docs\issues\2026-12-19-cezanne-gta-
             * sa-quits-before-menu.md). */
            caps->TextureOpCaps |= V9X_D3DTEXOPCAPS_BLENDFACTORALPHA |
                                   V9X_D3DTEXOPCAPS_MULTIPLYADD;
            if (ops->limits != 0 && ops->limits->bump_luminance != 0ul) {
                caps->TextureOpCaps |= V9X_D3DTEXOPCAPS_BUMPENVMAPLUMINANCE;
            }
        }
    }
    /* Cube maps, with mips, of power-of-two sides: 3DMark 2001 SE calls
     * Nature unsupported without them (boot 117; its engine records
     * cube-map support per display mode, e2mfc.dll P_DisplayMode::
     * setCubeMapSupport). A pixel shader samples them; the fixed-function
     * draw refuses a cube (step 5c). */
    if (v9x_d3d_cubes_claimed()) {
        caps->TextureCaps |= V9X_D3DPTEXTURECAPS_CUBEMAP |
                             V9X_D3DPTEXTURECAPS_MIPCUBEMAP |
                             V9X_D3DPTEXTURECAPS_CUBEMAP_POW2;
        caps->CubeTextureFilterCaps = caps->TextureFilterCaps;
    }
}

/* DDI 8's format list (d3d_caps8.h): the published texture formats, the
 * render depths and the engine's depth formats. */
#define V9X_D3D_FORMATS8_ROOM 29ul

static DWORD v9x_d3d_formats8(V9X_D3D_FORMAT8 *list)
{
    const V9X_D3D_ENGINE_OPS *ops = v9x_d3d_publish_engine();
    DWORD textures[19];
    DWORD count = v9x_hal->d3d_global.dwNumTextureFormats;
    DWORD depths = v9x_hal->d3d_global.hwCaps.dwDeviceRenderBitDepth;
    DWORD renders = 0ul;
    DWORD index;

    if (count > 5ul) {
        count = 5ul;
    }
    for (index = 0ul; index < count; ++index) {
        const V9X_DDPIXELFORMAT *format =
            &v9x_hal->texture_formats[index].ddpfPixelFormat;

        textures[index] = v9x_d3d_caps8_format_of(
            format->dwFlags, format->dwRGBBitCount, format->dwRBitMask,
            format->dwGBitMask, format->dwBBitMask,
            format->dwRGBAlphaBitMask);
    }
    /* Signed formats a pixel shader reads, where pixel shaders run (step
     * 5d): Q8W8V8U8 is 3DMark 2001 SE's "bump normal map" (its renderer
     * also takes W11V11U10), V8U8 its environment bump map (or V16U16). */
    if (ops != 0 && ops->draw_shader != 0) {
        textures[count++] = V9X_D3DFMT_Q8W8V8U8;
        textures[count++] = V9X_D3DFMT_V8U8;
        /* And those with a luminance, which BUMPENVMAPLUMINANCE's texbeml
         * reads third, where the engine's sampler was measured reading
         * them so (limits->bump_luminance). */
        if (ops->limits != 0 &&
            (ops->limits->bump_luminance & V9X_D3D_BUMP_LUM_X8L8V8U8) !=
                0ul) {
            textures[count++] = V9X_D3DFMT_X8L8V8U8;
        }
        if (ops->limits != 0 &&
            (ops->limits->bump_luminance & V9X_D3D_BUMP_LUM_L6V5U5) != 0ul) {
            textures[count++] = V9X_D3DFMT_L6V5U5;
        }
    }
    /* DXT where the engine places and samples it: 3DMark 2001 SE's Nature
     * has its distant terrain and mountains only so (boot 154). */
    if (ops != 0 && ops->limits != 0 && ops->limits->dxt_textures != 0ul) {
        textures[count++] = V9X_D3DFMT_DXT1;
        textures[count++] = V9X_D3DFMT_DXT3;
        textures[count++] = V9X_D3DFMT_DXT5;
    }
    /* L16 where the engine samples it: 3DMark03's 128^3 volumes are L16,
     * and it stops at "Unable to create volume texture" without it. */
    if (ops != 0 && ops->limits != 0 && ops->limits->luminance16 != 0ul) {
        textures[count++] = V9X_D3DFMT_L16;
    }
    /* Direct3D 9's float textures where the engine samples them
     * (limits->float_textures): HDR and shadow-map paths of DirectX 9
     * applications (3DMark05's among them) look for them. Textures only:
     * no float render target is published. */
    if (ops != 0 && ops->limits != 0 && ops->limits->float_textures != 0ul) {
        int all = ops->limits->float_four_channel == 0ul;

        if (all) {
            textures[count++] = V9X_D3DFMT_R16F;
            textures[count++] = V9X_D3DFMT_G16R16F;
        }
        textures[count++] = V9X_D3DFMT_A16B16G16R16F;
        if (all) {
            textures[count++] = V9X_D3DFMT_R32F;
            textures[count++] = V9X_D3DFMT_G32R32F;
        }
        textures[count++] = V9X_D3DFMT_A32B32G32R32F;
    }
    if ((depths & V9X_DDBD_16) != 0ul) {
        renders |= V9X_D3D_RENDERS_16;
    }
    if ((depths & V9X_DDBD_32) != 0ul) {
        renders |= V9X_D3D_RENDERS_32;
    }
    /* Framebuffer alpha where the engine keeps it (limits.alpha_targets):
     * 3DMark03 refuses every test without it. */
    if (ops != 0 && ops->limits != 0 && ops->limits->alpha_targets != 0ul) {
        renders |= V9X_D3D_RENDERS_32_ALPHA;
    }
    count = v9x_d3d_caps8_formats(
        textures, count, renders,
        ops != 0 && ops->limits != 0 ? ops->limits->depth_bits_per_pixel
                                     : 0ul,
        ops != 0 && ops->limits != 0 ? ops->limits->depth32_bits : 0ul,
        ops != 0 && ops->limits != 0 ? ops->limits->stencil_bits : 0ul,
        list, V9X_D3D_FORMATS8_ROOM);
    /* The float textures as offscreen targets too, where the engine draws
     * them (limits.float_targets): render-target textures and surfaces of
     * those formats. */
    if (ops != 0 && ops->limits != 0 && ops->limits->float_targets != 0ul) {
        for (index = 0ul; index < count && index < V9X_D3D_FORMATS8_ROOM;
             ++index) {
            if (list[index].format >= V9X_D3DFMT_R16F &&
                list[index].format <= V9X_D3DFMT_A32B32G32R32F) {
                list[index].operations |=
                    V9X_D3DFORMAT_OP_OFFSCREEN_RENDERTARGET;
            }
        }
    }
    if (ops != 0 && ops->limits != 0 && ops->limits->srgb != 0ul) {
        v9x_d3d_caps8_srgb(list, count < V9X_D3D_FORMATS8_ROOM
                                     ? count : V9X_D3D_FORMATS8_ROOM);
    }
    return count;
}

/* E_INVALIDARG, which DDERR_INVALIDPARAMS is. */
#define V9X_D3D_INVALIDPARAMS 0x80070057ul

/*
 * DirectX 9's caps start as DirectX 8's, which on Haswell claim the T&L
 * device and vertex shaders 1.1. A DirectX 9 runtime then sends vertex
 * shaders and object-space vertices through its own records
 * (CREATEVERTEXSHADERFUNC, SETVERTEXSHADERFUNC, declarations), which
 * v9x_d3d_dp2_dx9 does not draw from: 3DMark03 drew nothing sensible and
 * stopped partway (the M4800, 2026-12-20). Told of neither, the runtime
 * transforms on the CPU and sends pre-transformed vertices, as it did when
 * 3DMark03 last completed (2026-12-11).
 */
static void v9x_d3d_caps9_software_vertices(V9X_D3DCAPS8 *caps)
{
    caps->DevCaps &= ~(V9X_D3DDEVCAPS_HWTRANSFORMANDLIGHT |
                       V9X_D3DDEVCAPS_HWVERTEXBUFFER |
                       V9X_D3DDEVCAPS_HWINDEXBUFFER);
    caps->VertexShaderVersion = V9X_D3DVS_VERSION(0, 0);
    caps->MaxVertexShaderConst = 0ul;
    caps->VertexProcessingCaps = 0ul;
    caps->MaxActiveLights = 0ul;
    caps->MaxUserClipPlanes = 0ul;
    caps->MaxVertexBlendMatrices = 0ul;
    caps->MaxVertexBlendMatrixIndex = 0ul;
    caps->MaxStreams = 1ul;
}

/*
 * GetDriverInfo2 (docs\specifications\ddi8-on-win9x.md section 2): a
 * GetDriverInfo for GUID_DDStereoMode whose data has D3DGDI2_MAGIC.
 * Answered only to a DDI 8 driver object; anything else, a stereo-mode
 * query included, gets DDERR_CURRENTLYNOTAVAIL, which is the DDK's answer
 * for a type a driver does not serve.
 *
 * Which object it belongs to is the question Misc2 and Callbacks3 had
 * (see there): a process that is DDI 8 latches the object's level here
 * too. Any other asker - DDHELP on a reset - is answered under the level
 * already latched. When it is asked, and in what order against the other
 * GUIDs, is not yet measured: every call is logged.
 */
static DWORD v9x_d3d_get_driver_info2(V9X_DDHAL_GETDRIVERINFODATA *data)
{
    V9X_DD_GETDRIVERINFO2DATA *gdi2 =
        (V9X_DD_GETDRIVERINFO2DATA *)data->lpvData;
    V9X_D3D_FORMAT8 formats[V9X_D3D_FORMATS8_ROOM];
    int process = v9x_d3d_dp2_for_process();
    int level;
    DWORD expected;
    DWORD count;

    data->dwActualSize = 0ul;
    data->ddRVal = V9X_DDERR_CURRENTLYNOTAVAIL;
    if (gdi2 == 0 || IsBadReadPtr(gdi2, sizeof(*gdi2)) ||
        gdi2->dwMagic != V9X_D3DGDI2_MAGIC) {
        v9x_d3d_ddi7_log("gdi2-stereo", 0ul, 0ul, 0ul, 0ul);
        goto done;
    }
    if (process == V9X_D3D_DDI8) {
        v9x_d3d_object_ddi6 = V9X_D3D_DDI8;
        v9x_d3d_program_prepare();
    }
    level = v9x_d3d_ddi_for_object();
    v9x_d3d_apply_ddi_level(level);
    expected = gdi2->dwExpectedSize;
    v9x_d3d_ddi7_log("gdi2", gdi2->dwType, expected, (DWORD)level,
                     (DWORD)process);
    if (level != V9X_D3D_DDI8 || IsBadWritePtr(gdi2, expected)) {
        goto done;
    }

    switch (gdi2->dwType) {
    case V9X_D3DGDI2_TYPE_DXVERSION:
        if (expected >= sizeof(V9X_DD_DXVERSION)) {
            DWORD version = ((V9X_DD_DXVERSION *)gdi2)->dwDXVersion;

            /* DDI 9 for a DirectX 9 runtime where the engine serves it;
             * a DirectX 8 runtime clears it, so a DX8 program after a
             * DX9 one keeps DDI 8. */
            v9x_d3d_object_ddi9 = v9x_d3d_ddi9_decide(version);
            v9x_d3d_ddi7_log("gdi2-dxversion", version,
                             (DWORD)v9x_d3d_object_ddi9, 0ul, 0ul);
            data->dwActualSize = sizeof(V9X_DD_DXVERSION);
            data->ddRVal = V9X_DD_OK;
        }
        break;

    /*
     * DDI 9 (docs\specifications\ddi9-on-win9x.md section 2), answered
     * only for an object v9x_d3d_ddi9_for_object made DDI 9; for any other
     * the types stay declined and a DirectX 9 runtime builds its device
     * from D3DCAPS8, as boot 111 measured.
     */
    case V9X_D3DGDI2_TYPE_GETD3DCAPS9:
    {
        V9X_D3DCAPS9 caps;
        int vs20 = 0;
        DWORD copy = sizeof(caps) < expected ? sizeof(caps) : expected;
        DWORD at;

        v9x_d3d_ddi7_log("gdi2-caps9", expected, sizeof(caps),
                         (DWORD)v9x_d3d_ddi9_for_object(), 0ul);
        if (!v9x_d3d_ddi9_for_object()) {
            break;
        }
        v9x_d3d_caps8(&caps.dx8);
        if (!V9X_D3D_VS9_CLAIMED || v9x_d3d_publish_engine() == 0 ||
            v9x_d3d_publish_engine()->draw_vs11_shader9 == 0) {
            v9x_d3d_caps9_software_vertices(&caps.dx8);
        } else {
            /* vs_2_0 (r3d_vs20.c): 256 constants, one level of static
             * flow control claimed; vs_3_0 its flow as predication
             * (2026-12-22), the 3.0 pixel shaders' partner. */
            caps.dx8.VertexShaderVersion = V9X_D3D_VS30_CLAIMED
                                               ? V9X_D3DVS_VERSION(3, 0)
                                               : V9X_D3DVS_VERSION(2, 0);
            caps.dx8.MaxVertexShaderConst = V9X_VS_CONSTANTS_MAX;
            vs20 = 1;
        }
        caps.dx8.Caps2 = v9x_d3d_caps9_caps2(caps.dx8.Caps2);
        caps.dx8.RasterCaps = v9x_d3d_caps9_raster(caps.dx8.RasterCaps);
        v9x_d3d_caps9_tail((V9X_D3D_CAPS9_TAIL *)&caps.DevCaps2,
                           caps.dx8.AdapterOrdinal);
        if (vs20 && V9X_D3D_VS30_CLAIMED) {
            v9x_d3d_caps9_vs30((V9X_D3D_CAPS9_TAIL *)&caps.DevCaps2);
            /* The same list's: vertex fog, and an 8K guard band where the
             * engine's coordinate limit is 8K (the band is told one
             * short of it). */
            caps.dx8.RasterCaps |= V9X_D3DPRASTERCAPS_FOGVERTEX;
            if (caps.dx8.GuardBandRight >= 8191.0f) {
                caps.dx8.GuardBandLeft = -8192.0f;
                caps.dx8.GuardBandTop = -8192.0f;
                caps.dx8.GuardBandRight = 8192.0f;
                caps.dx8.GuardBandBottom = 8192.0f;
            }
        } else if (vs20) {
            v9x_d3d_caps9_vs20((V9X_D3D_CAPS9_TAIL *)&caps.DevCaps2);
        }
        /* DirectX 9's states where the engine draws them (step 5f of
         * docs\plans\directx9c-shader-model-3.md). Blending's destination
         * factors stop short of SRCALPHASAT and BOTH*, as the PS 3.0
         * list does. */
        {
            const V9X_D3D_ENGINE_OPS *ops = v9x_d3d_publish_engine();
            DWORD features = ops != 0 && ops->limits != 0
                                 ? ops->limits->dx9_features : 0ul;

            if ((features & V9X_D3D_DX9_BIAS) != 0ul) {
                caps.dx8.RasterCaps |=
                    V9X_D3DPRASTERCAPS_DEPTHBIAS |
                    V9X_D3DPRASTERCAPS_SLOPESCALEDEPTHBIAS |
                    V9X_D3DPRASTERCAPS_MIPMAPLODBIAS |
                    V9X_D3DPRASTERCAPS_COLORPERSPECTIVE;
            }
            if ((features & V9X_D3D_DX9_SAMPLER) != 0ul) {
                caps.dx8.RasterCaps |= V9X_D3DPRASTERCAPS_ANISOTROPY;
                caps.dx8.TextureFilterCaps |=
                    V9X_D3DPTFILTERCAPS_MINFANISOTROPIC;
                caps.dx8.MaxAnisotropy =
                    ops->limits->max_anisotropy != 0ul
                        ? ops->limits->max_anisotropy
                        : V9X_D3D_CAPS9_MAX_ANISOTROPY;
                caps.dx8.TextureAddressCaps |=
                    V9X_D3DPTADDRESSCAPS_BORDER |
                    V9X_D3DPTADDRESSCAPS_INDEPENDENTUV |
                    V9X_D3DPTADDRESSCAPS_MIRRORONCE;
            }
            if ((features & V9X_D3D_DX9_STENCIL) != 0ul &&
                caps.dx8.StencilCaps != 0ul) {
                caps.dx8.StencilCaps |= V9X_D3DSTENCILCAPS_TWOSIDED;
            }
            /* Slice 5f6. Not D3DPMISCCAPS_CLIPPLANESCALEDPOINTS: under
             * software vertex processing the runtime drops a point whose
             * centre a user plane clips before the driver sees it,
             * claimed or not (measured), so a sprite across a plane is
             * never cut as a square. */
            if ((features & V9X_D3D_DX9_POINT) != 0ul) {
                caps.dx8.FVFCaps |= V9X_D3DFVFCAPS_PSIZE;
                caps.dx8.MaxPointSize = V9X_D3D_CAPS9_MAX_POINT_SIZE;
                caps.dx8.PrimitiveMiscCaps |= V9X_D3DPMISCCAPS_CLIPTLVERTS;
            }
            if ((features & V9X_D3D_DX9_VOLUME) != 0ul) {
                caps.dx8.TextureCaps |=
                    V9X_D3DPTEXTURECAPS_VOLUMEMAP |
                    V9X_D3DPTEXTURECAPS_MIPVOLUMEMAP |
                    V9X_D3DPTEXTURECAPS_VOLUMEMAP_POW2;
                caps.dx8.MaxVolumeExtent = V9X_D3D_CAPS9_MAX_VOLUME_EXTENT;
                /* The 2D filters less anisotropy; W addressed as U, so
                 * not INDEPENDENTUV. */
                caps.dx8.VolumeTextureFilterCaps =
                    caps.dx8.TextureFilterCaps &
                    ~V9X_D3DPTFILTERCAPS_MINFANISOTROPIC;
                caps.dx8.VolumeTextureAddressCaps =
                    caps.dx8.TextureAddressCaps &
                    ~V9X_D3DPTADDRESSCAPS_INDEPENDENTUV;
            }
            if ((features & V9X_D3D_DX9_SIZE) != 0ul) {
                caps.dx8.MaxTextureRepeat = V9X_D3D_CAPS9_MAX_TEXTURE_REPEAT;
                caps.dx8.TextureCaps |=
                    V9X_D3DPTEXTURECAPS_TEXREPEATNOTSCALEDBYSIZE |
                    V9X_D3DPTEXTURECAPS_PROJECTED;
            }
            if ((features & V9X_D3D_DX9_BLEND) != 0ul) {
                caps.dx8.PrimitiveMiscCaps |=
                    V9X_D3DPMISCCAPS_COLORWRITEENABLE |
                    V9X_D3DPMISCCAPS_BLENDOP;
                caps.dx8.SrcBlendCaps |=
                    V9X_D3DPBLENDCAPS_DESTALPHA |
                    V9X_D3DPBLENDCAPS_INVDESTALPHA |
                    V9X_D3DPBLENDCAPS_SRCALPHASAT |
                    V9X_D3DPBLENDCAPS_BOTHSRCALPHA |
                    V9X_D3DPBLENDCAPS_BOTHINVSRCALPHA |
                    V9X_D3DPBLENDCAPS_BLENDFACTOR;
                caps.dx8.DestBlendCaps |=
                    V9X_D3DPBLENDCAPS_DESTALPHA |
                    V9X_D3DPBLENDCAPS_INVDESTALPHA |
                    V9X_D3DPBLENDCAPS_BLENDFACTOR;
            }
        }
        /* PS 2.0 where the engine draws it (step 4d of docs\plans\
         * directx9c-shader-model-3.md): the version, its caps, and eight
         * coordinate sets, which the 2.0 vertex carries (d3d_ps9.h).
         * D3DCAPS8 stays 1.1. Claimed before PS 1.2-1.3 go through the
         * new core (Michael, 2026-12-06), so the card can be measured;
         * 1.4 goes through it (step 4e), so 1.x's range is 1.4's. */
        {
            const V9X_D3D_ENGINE_OPS *ops = v9x_d3d_publish_engine();

            if (ops != 0 && ops->draw_shader9 != 0) {
                caps.dx8.PixelShaderVersion = V9X_D3DPS_VERSION(2, 0);
                caps.dx8.MaxPixelShaderValue = V9X_D3D_CAPS9_PS1X_MAX;
                caps.dx8.PrimitiveMiscCaps =
                    v9x_d3d_caps9_misc_ps20(caps.dx8.PrimitiveMiscCaps);
                caps.dx8.FVFCaps =
                    (caps.dx8.FVFCaps & ~V9X_D3DFVFCAPS_TEXCOORDCOUNTMASK) |
                    V9X_D3D_PS9_TEXCOORDS;
                v9x_d3d_caps9_ps20((V9X_D3D_CAPS9_TAIL *)&caps.DevCaps2);
                /* PS 3.0 (slice 5f7) where the engine lowers ps_3_0 and
                 * draws the whole PS 3.0 list. VertexShaderVersion stays
                 * 0: vs_3_0 runs on the runtime's software vertex
                 * processing, which hands over its outputs by semantic
                 * (docs\decisions\2026-12-06-sm3-swvp-measurement.md). */
                if (ops->limits != 0 &&
                    (ops->limits->dx9_features & V9X_D3D_DX9_PS30_LIST) ==
                        V9X_D3D_DX9_PS30_LIST) {
                    caps.dx8.PixelShaderVersion = V9X_D3DPS_VERSION(3, 0);
                    v9x_d3d_caps9_ps30(
                        (V9X_D3D_CAPS9_TAIL *)&caps.DevCaps2);
                }
            }
            /* Hardware vertex processing and vs_2_0 where the engine
             * runs vertex programs (draw_shader9_vs; steps 4-6 of
             * docs\plans\ati-gcn-hardware-vertex-processing.md): shaders
             * through vi_vs.c, a 2.0's static flow control unrolled per
             * draw (v9x_d3d_vs9_unroll), fixed function as d3d_ffvs.c's
             * programs with the stages' pixel program. vs_2_0, not 1.1:
             * 3DMark03's game test 4 will not create its shaders under
             * 1.1 (docs\decisions\2026-12-21-gcn-hwvp-claim-first-
             * 3dmark03.md). DirectX 9 only: a DDI 8 context has no such
             * path, so D3DCAPS8 (GETD3DCAPS8 and DX8's own query) keeps
             * software processing. Lights: directional and positional
             * with material sources and a local viewer
             * (VertexProcessingCaps 3Ah); no TEXGEN, which the route
             * refuses. Point sizes are not claimed: points are not drawn
             * on this path yet. */
            if (ops != 0 && ops->draw_shader9_vs != 0) {
                V9X_D3D_CAPS9_TAIL *tail =
                    (V9X_D3D_CAPS9_TAIL *)&caps.DevCaps2;

                caps.dx8.DevCaps |= V9X_D3DDEVCAPS_HWTRANSFORMANDLIGHT;
                /* The driver-only HWVERTEXBUFFER and HWINDEXBUFFER (DDK8
                 * d3d8caps.h), where the engine places the buffers
                 * (d3d_vbres.c): without them the DX9 runtime keeps its
                 * default-pool buffers in system memory whatever
                 * DirectDraw allows (boot 65, docs\decisions\
                 * 2026-12-22-gcn-resident-vb-route-a-works.md). */
                if (v9x_d3d_vbres_claimed()) {
                    caps.dx8.DevCaps |= V9X_D3DDEVCAPS_HWVERTEXBUFFER |
                                        V9X_D3DDEVCAPS_HWINDEXBUFFER;
                }
                caps.dx8.VertexShaderVersion = V9X_D3DVS_VERSION(2, 0);
                caps.dx8.MaxVertexShaderConst = V9X_D3D_CAPS9_VS_CONSTANTS;
                caps.dx8.MaxStreams = V9X_D3D_CAPS9_VS_STREAMS;
                caps.dx8.MaxActiveLights = V9X_D3D_CAPS9_VS_LIGHTS;
                caps.dx8.VertexProcessingCaps = V9X_D3D_CAPS9_VS_PROCESSING;
                tail->VS20Caps = 0ul;
                tail->VS20DynamicFlowControlDepth = 0ul;
                tail->VS20NumTemps = V9X_D3D_CAPS9_VS20_TEMPS;
                tail->VS20StaticFlowControlDepth = V9X_D3D_CAPS9_VS20_STATIC;
                tail->MaxVShaderInstructionsExecuted =
                    V9X_D3D_CAPS9_VS20_EXECUTED;
            }
        }
        for (at = 0ul; at < copy; ++at) {
            ((BYTE *)gdi2)[at] = ((const BYTE *)&caps)[at];
        }
        data->dwActualSize = copy;
        data->ddRVal = V9X_DD_OK;
        break;
    }

    case V9X_D3DGDI2_TYPE_GETDDIVERSION:
        /* 4, DX9_DDI_VERSION (V9X_D3D_DDI9_VERSION_CLAIMED). Declined,
         * the runtime falls back to DDI 8: it sends DXVERSION 802 and asks
         * D3DCAPS8, as it does for any DX8 driver (boot 345). */
        v9x_d3d_ddi7_log("gdi2-ddiversion",
                         expected >= sizeof(V9X_DD_GETDDIVERSIONDATA)
                             ? ((V9X_DD_GETDDIVERSIONDATA *)gdi2)->dwDXVersion
                             : 0ul,
                         (DWORD)V9X_D3D_DDI9_VERSION_CLAIMED, 0ul, 0ul);
#if V9X_D3D_DDI9_VERSION_CLAIMED
        if (v9x_d3d_ddi9_for_object() &&
            expected >= sizeof(V9X_DD_GETDDIVERSIONDATA)) {
            V9X_DD_GETDDIVERSIONDATA *answer =
                (V9X_DD_GETDDIVERSIONDATA *)gdi2;

            answer->dwDDIVersion = V9X_DX9_DDI_VERSION;
            data->dwActualSize = sizeof(*answer);
            data->ddRVal = V9X_DD_OK;
        }
#endif
        break;

    case V9X_D3DGDI2_TYPE_GETEXTENDEDMODECOUNT:
        /* None: the modes are DirectDraw's. */
        if (v9x_d3d_ddi9_for_object() &&
            expected >= sizeof(V9X_DD_GETEXTENDEDMODECOUNTDATA)) {
            ((V9X_DD_GETEXTENDEDMODECOUNTDATA *)gdi2)->dwModeCount = 0ul;
            data->dwActualSize = sizeof(V9X_DD_GETEXTENDEDMODECOUNTDATA);
            data->ddRVal = V9X_DD_OK;
        }
        break;

    case V9X_D3DGDI2_TYPE_GETADAPTERGROUP:
        /* An adapter alone in its group: an identity no other adapter
         * has, the shared block's address. Reserved words "must be 0". */
        if (v9x_d3d_ddi9_for_object() &&
            expected >= sizeof(V9X_DD_GETADAPTERGROUPDATA)) {
            V9X_DD_GETADAPTERGROUPDATA *answer =
                (V9X_DD_GETADAPTERGROUPDATA *)gdi2;

            answer->ulUniqueAdapterGroupId = (DWORD)v9x_hal;
            answer->dwReserved1 = 0ul;
            answer->dwReserved2 = 0ul;
            data->dwActualSize = sizeof(*answer);
            data->ddRVal = V9X_DD_OK;
        }
        break;

    case V9X_D3DGDI2_TYPE_GETD3DQUERYCOUNT:
        /* No queries. EVENT needs an answer to ISSUEQUERY, and where a
         * driver writes D3DDP2OP_RESPONSEQUERY is in no local header (the
         * spec's question 7); claiming it unanswered could leave a
         * program waiting on it. Claimed anyway on boot 343, it did not
         * bring back the HAL that GETDDIVERSION's answer took away
         * (V9X_D3D_DDI9_VERSION_CLAIMED). */
        if (v9x_d3d_ddi9_for_object() &&
            expected >= sizeof(V9X_DD_GETD3DQUERYCOUNTDATA)) {
            ((V9X_DD_GETD3DQUERYCOUNTDATA *)gdi2)->dwNumQueries = 0ul;
            data->dwActualSize = sizeof(V9X_DD_GETD3DQUERYCOUNTDATA);
            data->ddRVal = V9X_DD_OK;
        }
        break;

    case V9X_D3DGDI2_TYPE_GETD3DCAPS8:
    {
        V9X_D3DCAPS8 caps;
        DWORD copy = sizeof(caps) < expected ? sizeof(caps) : expected;
        DWORD at;

        v9x_d3d_caps8(&caps);
        for (at = 0ul; at < copy; ++at) {
            ((BYTE *)gdi2)[at] = ((const BYTE *)&caps)[at];
        }
        data->dwActualSize = copy;
        data->ddRVal = V9X_DD_OK;
        break;
    }

    case V9X_D3DGDI2_TYPE_GETFORMATCOUNT:
        if (expected >= sizeof(V9X_DD_GETFORMATCOUNTDATA)) {
            ((V9X_DD_GETFORMATCOUNTDATA *)gdi2)->dwFormatCount =
                v9x_d3d_formats8(formats);
            data->dwActualSize = sizeof(V9X_DD_GETFORMATCOUNTDATA);
            data->ddRVal = V9X_DD_OK;
        }
        break;

    case V9X_D3DGDI2_TYPE_GETFORMAT:
    {
        V9X_DD_GETFORMATDATA *answer = (V9X_DD_GETFORMATDATA *)gdi2;
        V9X_DDPIXELFORMAT *format = &answer->format;

        if (expected < sizeof(V9X_DD_GETFORMATDATA)) {
            break;
        }
        count = v9x_d3d_formats8(formats);
        if (answer->dwFormatIndex >= count ||
            answer->dwFormatIndex >= V9X_D3D_FORMATS8_ROOM) {
            data->ddRVal = V9X_D3D_INVALIDPARAMS;
            break;
        }
        /* DDPF_D3DFORMAT, the D3DFORMAT where the FourCC is, the
         * operations where the red mask is and no multisampling where the
         * green mask is (spec section 4). */
        format->dwSize = sizeof(V9X_DDPIXELFORMAT);
        format->dwFlags = V9X_DDPF_D3DFORMAT;
        format->dwFourCC = formats[answer->dwFormatIndex].format;
        format->dwRGBBitCount = 0ul;
        format->dwRBitMask = formats[answer->dwFormatIndex].operations;
        /* Every texture format a cube as well where cubes are claimed:
         * the engine places any format it samples as a cube. DXT too:
         * without it the runtime answers a DXT cube's creation
         * D3DERR_INVALIDCALL, and UT2004 stops at its first frame there
         * (docs\issues\2026-11-13-haswell-ut2004-demo-dxt5-cube-create-
         * refused.md). */
        if (v9x_d3d_cubes_claimed() &&
            (format->dwRBitMask & V9X_D3DFORMAT_OP_TEXTURE) != 0ul) {
            format->dwRBitMask |= V9X_D3DFORMAT_OP_CUBETEXTURE;
        }
        /* A volume of every uncompressed texture format where volumes
         * are drawn (slice 5f5); a D3DFORMAT below 100h is no FourCC.
         * The DDK names this op as how a driver says which formats a
         * volume may take; the caps without it were not tried. */
        if (v9x_d3d_volumes_claimed() &&
            (format->dwRBitMask & V9X_D3DFORMAT_OP_TEXTURE) != 0ul &&
            format->dwFourCC < V9X_D3D_FOURCC_FIRST) {
            format->dwRBitMask |= V9X_D3DFORMAT_OP_VOLUMETEXTURE;
        }
        format->dwGBitMask = 0ul;
        format->dwBBitMask = 0ul;
        format->dwRGBAlphaBitMask = 0ul;
        data->dwActualSize = sizeof(V9X_DD_GETFORMATDATA);
        data->ddRVal = V9X_DD_OK;
        break;
    }

    default:
        break;
    }

done:
    if (v9x_hal != 0 && data->ddRVal != V9X_DD_OK) {
        ++v9x_hal->d3d_diagnostics.driver_info_declined;
    }
    v9x_trace_exit(V9X_TRACE_GETDRIVERINFO, data->ddRVal);
    return V9X_DDHAL_DRIVER_HANDLED;
}

DWORD __stdcall V9xHalGetDriverInfo(V9X_DDHAL_GETDRIVERINFODATA *data)
{
    int ddi6;
#if V9X_C3_SERVE_D3D_CALLBACKS2
    DWORD index;
    DWORD bytes;
    BYTE *destination;
    const BYTE *source;
#endif

    if (data == 0) {
        return V9X_DDHAL_DRIVER_HANDLED;
    }
    v9x_trace_enter(V9X_TRACE_GETDRIVERINFO,
                    ((DWORD)data->guidInfo[3] << 24) |
                    ((DWORD)data->guidInfo[2] << 16) |
                    ((DWORD)data->guidInfo[1] << 8) |
                    (DWORD)data->guidInfo[0]);
    data->dwActualSize = 0ul;
    data->ddRVal = 0x88760028ul;
    /*
     * What was asked for, and whether it was declined. This entry point
     * answers GUID_D3DCallbacks2 alone; intel95 raised the question of
     * whether an application's capability report depends on one of the
     * GUIDs it turns away, and nothing recorded which arrived.
     */
    if (v9x_hal != 0) {
        DWORD data1 = ((DWORD)data->guidInfo[3] << 24) |
                      ((DWORD)data->guidInfo[2] << 16) |
                      ((DWORD)data->guidInfo[1] << 8) |
                      (DWORD)data->guidInfo[0];

        ++v9x_hal->d3d_diagnostics.driver_info_calls;
        v9x_hal->d3d_diagnostics.driver_info_last = data1;
        v9x_d3d_note_driver_info_guid(data1);
    }

    /*
     * The DDI 6 answers, when the driver object gets them
     * (v9x_d3d_ddi_for_object). The device caps' DrawPrimitives2 bit moves
     * with the same decision on every call, so a runtime never sees the bit
     * without the callbacks or the reverse: the setting is read per driver
     * object on the 16-bit side, and the runtime asks for these after that.
     */
    if (v9x_d3d_guid_matches(data->guidInfo, v9x_guid_d3d_callbacks3)) {
        v9x_d3d_object_ddi6 = v9x_d3d_dp2_for_process();
        /* DDI 9 waits for this object's DXVERSION. That it comes after
         * Callbacks3 is inferred; were it before, GETD3DCAPS9 is declined
         * and V9XD7.LOG shows it. */
        v9x_d3d_object_ddi9 = 0;
    }
    ddi6 = v9x_d3d_ddi_for_object();
    v9x_d3d_apply_ddi_level(ddi6);
    if (ddi6 &&
        v9x_d3d_guid_matches(data->guidInfo, v9x_guid_d3d_callbacks3)) {
        DWORD copy = sizeof(v9x_d3d_callbacks3);
        DWORD at;
        V9X_D3DHAL_CALLBACKS3 answer = v9x_d3d_callbacks3;

        if (data->dwExpectedSize < copy) {
            copy = data->dwExpectedSize;
        }
        data->dwActualSize = sizeof(v9x_d3d_callbacks3);
        if (data->lpvData != 0 && copy != 0ul) {
            for (at = 0ul; at < copy; ++at) {
                ((BYTE *)data->lpvData)[at] = ((const BYTE *)&answer)[at];
            }
            data->ddRVal = V9X_DD_OK;
            ++v9x_hal->d3d_diagnostics.dp2_callbacks3_served;
        }
        v9x_trace_exit(V9X_TRACE_GETDRIVERINFO, data->ddRVal);
        return V9X_DDHAL_DRIVER_HANDLED;
    }
    if (ddi6 &&
        v9x_d3d_guid_matches(data->guidInfo, v9x_guid_d3d_parse_unknown)) {
        /* Here lpvData is not a buffer to fill but the parser itself. */
        data->dwActualSize = 0ul;
        if (data->lpvData != 0 &&
            !IsBadCodePtr((FARPROC)data->lpvData)) {
            v9x_d3d_parse_unknown = (V9X_D3D_PARSE_UNKNOWN_FN)data->lpvData;
        }
        data->ddRVal = V9X_DD_OK;
        v9x_trace_exit(V9X_TRACE_GETDRIVERINFO, data->ddRVal);
        return V9X_DDHAL_DRIVER_HANDLED;
    }
    /*
     * DDRAW.DLL asks for the Miscellaneous2 callbacks before
     * GUID_D3DCallbacks3 while it makes a driver object (the 4570, boot
     * 89: refused there under the previous process's level, the object
     * then had no CreateSurfaceEx and named every surface by a handle the
     * driver was never told). So this answer latches the object's level
     * too, whatever it is, as Callbacks3 does: like Callbacks3 it is asked
     * only while an object is made, never on a reset (boots 89-92). An
     * answer under the last object's level instead gave a DDI 6 process
     * after a DDI 7 one the DX7 callbacks with DDI 6's caps, and its DX7
     * device failed (V9XD32 /ddi6 T16, boot 92).
     */
    if (v9x_d3d_guid_matches(data->guidInfo, v9x_guid_misc2_callbacks)) {
        v9x_d3d_object_ddi6 = v9x_d3d_dp2_for_process();
        v9x_d3d_object_ddi9 = 0;
        ddi6 = v9x_d3d_ddi_for_object();
        v9x_d3d_apply_ddi_level(ddi6);
    }
    if (ddi6 >= V9X_D3D_DDI7 &&
        v9x_d3d_guid_matches(data->guidInfo, v9x_guid_misc2_callbacks)) {
        DWORD copy = sizeof(v9x_dd_misc2);
        DWORD at;

        if (data->dwExpectedSize < copy) {
            copy = data->dwExpectedSize;
        }
        data->dwActualSize = sizeof(v9x_dd_misc2);
        if (data->lpvData != 0 && copy != 0ul) {
            for (at = 0ul; at < copy; ++at) {
                ((BYTE *)data->lpvData)[at] =
                    ((const BYTE *)&v9x_dd_misc2)[at];
            }
            data->ddRVal = V9X_DD_OK;
        }
        v9x_trace_exit(V9X_TRACE_GETDRIVERINFO, data->ddRVal);
        return V9X_DDHAL_DRIVER_HANDLED;
    }
    if (v9x_d3d_guid_matches(data->guidInfo, v9x_guid_get_driver_info2)) {
        return v9x_d3d_get_driver_info2(data);
    }
    /* Cube maps in video memory, where they are claimed; no heap is
     * restricted. Declined elsewhere, as every GUID not answered is. */
    if (v9x_d3d_guid_matches(data->guidInfo, v9x_guid_more_surface_caps) &&
        v9x_d3d_cubes_claimed()) {
        {
            DWORD answer[V9X_DD_MORE_SURFACE_CAPS_BYTES / 4ul];
            DWORD size = 16ul + 24ul * (v9x_hal->engine.pool_bytes != 0ul
                                            ? 2ul : 1ul);
            DWORD copy = size;
            DWORD at;

            for (at = 0ul; at < V9X_DD_MORE_SURFACE_CAPS_BYTES / 4ul; ++at) {
                answer[at] = 0ul;
            }
            answer[0] = size;
            answer[1] = V9X_DDSCAPS2_CUBEMAP |
                        (v9x_d3d_volumes_claimed() ? V9X_DDSCAPS2_VOLUME
                                                   : 0ul);
            if (data->dwExpectedSize < copy) {
                copy = data->dwExpectedSize;
            }
            data->dwActualSize = size;
            if (data->lpvData != 0 && copy != 0ul) {
                for (at = 0ul; at < copy; ++at) {
                    ((BYTE *)data->lpvData)[at] = ((const BYTE *)answer)[at];
                }
                data->ddRVal = V9X_DD_OK;
            }
        }
        v9x_trace_exit(V9X_TRACE_GETDRIVERINFO, data->ddRVal);
        return V9X_DDHAL_DRIVER_HANDLED;
    }
    if (ddi6 &&
        v9x_d3d_guid_matches(data->guidInfo, v9x_guid_z_pixel_formats)) {
        data->dwActualSize = v9x_d3d_z_pixel_formats(0, 0ul);
        if (data->lpvData != 0 && data->dwExpectedSize != 0ul) {
            (void)v9x_d3d_z_pixel_formats((BYTE *)data->lpvData,
                                          data->dwExpectedSize);
            data->ddRVal = V9X_DD_OK;
            ++v9x_hal->d3d_diagnostics.dp2_zformats_served;
        }
        v9x_trace_exit(V9X_TRACE_GETDRIVERINFO, data->ddRVal);
        return V9X_DDHAL_DRIVER_HANDLED;
    }

    /*
     * GUID_D3DExtendedCaps, which the runtime asks for and this driver
     * refused until 2026-09-20.
     *
     * The answer comes from the shared block, where the engine that
     * published the device description put its own texture limits; the
     * handler cannot ask v9x_d3d_engine() because it may run before the
     * engine descriptor is filled, which is the same reason
     * v9x_d3d_publish_engine exists.
     *
     * An engine that filled nothing leaves dwSize zero and is declined
     * rather than answered with zeros: a maximum texture width of zero is a
     * worse answer than no answer, and the runtime's own default is at
     * least a working one.
     */
    if (v9x_hal != 0 &&
        v9x_hal->d3d_extended_caps.dwSize != 0ul &&
        v9x_d3d_guid_matches(data->guidInfo, v9x_guid_d3d_extended_caps)) {
        /* At DDI 6 the DX6 and DX7 fields follow the nine: a DrawPrimitives2
         * runtime reads the blend stages, texture ops and FVF caps from
         * them. Otherwise the nine alone, exactly as before. */
        int dx6 = ddi6;
        V9X_D3DHAL_D3DEXTENDEDCAPS7 caps7;
        DWORD size = dx6 ? sizeof(V9X_D3DHAL_D3DEXTENDEDCAPS7)
                         : sizeof(V9X_D3DHAL_D3DEXTENDEDCAPS);
        DWORD copy = size;
        DWORD index;
        BYTE *destination;
        const BYTE *source;

        if (dx6) {
            v9x_d3d_extended_caps7(&caps7);
        }
        if (data->dwExpectedSize < copy) {
            copy = data->dwExpectedSize;
        }
        data->dwActualSize = size;
        if (data->lpvData != 0 && copy != 0ul) {
            destination = (BYTE *)data->lpvData;
            source = dx6 ? (const BYTE *)&caps7
                         : (const BYTE *)&v9x_hal->d3d_extended_caps;
            for (index = 0ul; index < copy; ++index) {
                destination[index] = source[index];
            }
            data->ddRVal = V9X_DD_OK;
        }
        v9x_trace_exit(V9X_TRACE_GETDRIVERINFO, data->ddRVal);
        return V9X_DDHAL_DRIVER_HANDLED;
    }
#if V9X_C3_SERVE_D3D_CALLBACKS2
    for (index = 0ul; index < 16ul; ++index) {
        if (data->guidInfo[index] != v9x_guid_d3d_callbacks2[index]) {
            if (v9x_hal != 0) {
                ++v9x_hal->d3d_diagnostics.driver_info_declined;
            }
            v9x_trace_exit(V9X_TRACE_GETDRIVERINFO, data->ddRVal);
            return V9X_DDHAL_DRIVER_HANDLED;
        }
    }
    bytes = data->dwExpectedSize < sizeof(v9x_d3d_callbacks2)
        ? data->dwExpectedSize : sizeof(v9x_d3d_callbacks2);
    data->dwActualSize = sizeof(v9x_d3d_callbacks2);
    if (data->lpvData != 0) {
        v9x_d3d_callbacks2.dwSize = bytes;
        destination = (BYTE *)data->lpvData;
        source = (const BYTE *)&v9x_d3d_callbacks2;
        for (index = 0ul; index < bytes; ++index) {
            destination[index] = source[index];
        }
        data->ddRVal = V9X_DD_OK;
    }
#endif
    if (v9x_hal != 0 && data->ddRVal != V9X_DD_OK) {
        ++v9x_hal->d3d_diagnostics.driver_info_declined;
    }
    v9x_trace_exit(V9X_TRACE_GETDRIVERINFO, data->ddRVal);
    return V9X_DDHAL_DRIVER_HANDLED;
}

/*
 * The engine whose caps this binary publishes at DriverInit.
 *
 * The same selector as v9x_d3d_engine(), without its validity pre-check:
 * the software capability must be honoured on a chip whose descriptor names
 * no engine. Until 2026-09-28 this defaulted to the ViRGE, because
 * engine_type was unreadable at DriverInit (the 2026-08-29 core/engine
 * split record measured D3DHalFound 1 -> 0 when it selected on the unset
 * field). dd16.c's v9x_dd_stamp_engine_caps now stamps engine_type and
 * V9X_DD_ENGINE_VALID on the DDGET32BITDRIVERNAME escape, before
 * DriverInit, for every chip with an engine descriptor, so the choice is
 * the chip's own. A chip with no D3D engine in this binary publishes no
 * caps rather than the ViRGE's.
 */
static const V9X_D3D_ENGINE_OPS *v9x_d3d_publish_engine(void)
{
    if (v9x_hal == 0) {
        return 0;
    }
    return v9x_d3d_selected_ops(
        v9x_d3d_select_engine(
            (v9x_hal->engine.flags & V9X_DD_ENGINE_VALID) != 0ul,
            v9x_hal->engine.engine_type, v9x_hal->engine.engine_caps));
}

/*
 * Publish the D3D tables into the shared block.
 *
 * The callbacks are this file's own entry points, so they are wired here; the
 * caps and the texture-format list come from the engine. Publishing them for a
 * chip that cannot serve them is safe and is what the driver has always done:
 * the 16-bit side nulls GetDriverInfo and both lpD3D* pointers for a family
 * whose engine_caps lack D3D, so DDRAW never reaches any of it, and every
 * entry point above independently declines when v9x_d3d_engine() resolves
 * nothing at call time.
 */
void v9x_d3d_publish(V9X_DD_SHARED *shared)
{
    const V9X_D3D_ENGINE_OPS *ops = v9x_d3d_publish_engine();

    /* No engine, no caps. The callbacks below are still wired: each one
     * declines when v9x_d3d_engine() resolves nothing at call time. */
    if (ops != 0) {
        ops->describe_caps(shared);
    }

    /*
     * THE TEXTURE ALIGNMENT DirectDraw will honour, corrected here to the
     * engine's own.
     *
     * ddhal_core.c publishes vmiData.dwTextureAlign as a flat 8 before this
     * runs - the ViRGE's requirement, written once for every chip because
     * there was one chip that sampled. Gen3's MAP_STATE address is page
     * aligned, so every texture DirectDraw handed back at an eight-byte
     * boundary was refused at bind time and its triangles drew untextured:
     * a wrong picture, no error, and a promise DirectDraw had been told it
     * could keep.
     *
     * Set from the resolved engine rather than from the chip, because the
     * engine is what binds the surface - and left alone when the engine
     * states no requirement, so a chip that samples nothing keeps the
     * core's answer.
     */
    if (ops != 0 && ops->limits != 0 && ops->limits->texture_align != 0ul) {
        shared->info.vmiData.dwTextureAlign = ops->limits->texture_align;
    }

    shared->d3d_callbacks.dwSize = sizeof(V9X_D3DHAL_CALLBACKS);
    shared->d3d_callbacks.ContextCreate =
        (V9X_DD_CODE_PTR)V9xD3dContextCreate;
    shared->d3d_callbacks.ContextDestroy =
        (V9X_DD_CODE_PTR)V9xD3dContextDestroy;
    shared->d3d_callbacks.ContextDestroyAll =
        (V9X_DD_CODE_PTR)V9xD3dContextDestroyAll;
    shared->d3d_callbacks.Execute = 0;
    shared->d3d_callbacks.ExecuteClipped = 0;
    shared->d3d_callbacks.RenderState =
        (V9X_DD_CODE_PTR)V9xD3dRenderState;
    shared->d3d_callbacks.RenderPrimitive =
        (V9X_DD_CODE_PTR)V9xD3dRenderPrimitive;
    shared->d3d_callbacks.TextureCreate =
        (V9X_DD_CODE_PTR)V9xD3dTextureCreate;
    shared->d3d_callbacks.TextureDestroy =
        (V9X_DD_CODE_PTR)V9xD3dTextureDestroy;
    shared->d3d_callbacks.TextureSwap =
        (V9X_DD_CODE_PTR)V9xD3dTextureSwap;
    shared->d3d_callbacks.TextureGetSurf =
        (V9X_DD_CODE_PTR)V9xD3dTextureGetSurf;

    v9x_d3d_callbacks2.dwSize = sizeof(V9X_D3DHAL_CALLBACKS2);
    v9x_d3d_callbacks2.dwFlags =
        V9X_D3DHAL2_CB32_SETRENDERTARGET |
        V9X_D3DHAL2_CB32_DRAWONEPRIMITIVE |
        V9X_D3DHAL2_CB32_DRAWONEINDEXEDPRIMITIVE |
        V9X_D3DHAL2_CB32_DRAWPRIMITIVES;
    v9x_d3d_callbacks2.SetRenderTarget =
        (V9X_DD_CODE_PTR)V9xD3dSetRenderTarget;
    v9x_d3d_callbacks2.DrawOnePrimitive =
        (V9X_DD_CODE_PTR)V9xD3dDrawOnePrimitive;
    v9x_d3d_callbacks2.DrawOneIndexedPrimitive =
        (V9X_DD_CODE_PTR)V9xD3dDrawOneIndexedPrimitive;
    v9x_d3d_callbacks2.DrawPrimitives =
        (V9X_DD_CODE_PTR)V9xD3dDrawPrimitives;

    /* Served only at DDI 6; see V9xHalGetDriverInfo. Clear2 is the DX6
     * driver's clear (see V9xD3dClear2). ValidateTextureStageState is
     * required by this runtime (see v9x_guid_d3d_parse_unknown), and every
     * pointer needs its flag bit: DDRAW.DLL checks the slots against
     * dwFlags one bit each. */
    v9x_d3d_callbacks3.dwSize = sizeof(V9X_D3DHAL_CALLBACKS3);
    v9x_d3d_callbacks3.dwFlags = V9X_D3DHAL3_CB32_CLEAR2 |
                                 V9X_D3DHAL3_CB32_VALIDATETEXTURESTAGESTATE |
                                 V9X_D3DHAL3_CB32_DRAWPRIMITIVES2;
    v9x_d3d_callbacks3.Clear2 = (V9X_DD_CODE_PTR)V9xD3dClear2;
    v9x_d3d_callbacks3.lpvReserved = 0;
    v9x_d3d_callbacks3.ValidateTextureStageState =
        (V9X_DD_CODE_PTR)V9xD3dValidateTextureStageState;
    v9x_d3d_callbacks3.DrawPrimitives2 =
        (V9X_DD_CODE_PTR)V9xD3dDrawPrimitives2;
    v9x_d3d_apply_ddi_level(v9x_d3d_ddi_for_object());
}

/*
 * The render interface, version 1 (include\velocity9x\r3d_abi.h;
 * docs\plans\opengl-1.1-icd.md, Phase 3).
 *
 * A second front end on the same engines, and it lives here rather than in
 * a file of its own for one reason: its surfaces are resolved by
 * v9x_d3d_set_target, the guarded INT -> LCL -> GBL path and every engine
 * rule a Direct3D render target is held to, and its batches go through the
 * same neutral list builder into ops->draw. Moving those out would make
 * them external for the sake of a file boundary. What it does not share is
 * a context: every request is described afresh on a scratch one, under the
 * Win16 mutex, and nothing from it is kept.
 *
 * Every request is an explicit draw (r3d.h): its CPU texture levels,
 * scissor, write mask, full blend factor set, alpha test and fog are all
 * stated, and each engine's accepts() refuses what that engine cannot draw
 * exactly - UNSUPPORTED, never an approximation. The software engine draws
 * all of it; the hardware engines take untextured and DirectDraw-texture
 * batches whose state they express. A DirectDraw texture's combine must be
 * one a D3D texture op is, or it is UNSUPPORTED.
 */

typedef char v9x_d3d_assert_r3d_abi_vertex[
    (sizeof(V9X_R3D_ABI_VERTEX) == sizeof(V9X_R3D_VERTEX) &&
     offsetof(V9X_R3D_ABI_VERTEX, rhw) == offsetof(V9X_R3D_VERTEX, rhw) &&
     offsetof(V9X_R3D_ABI_VERTEX, specular) ==
         offsetof(V9X_R3D_VERTEX, specular) &&
     offsetof(V9X_R3D_ABI_VERTEX, tv) == offsetof(V9X_R3D_VERTEX, tv))
        ? 1 : -1];

typedef char v9x_d3d_assert_r3d_abi_numbers[
    (V9X_R3D_ABI_FORMAT_RGB565 == V9X_D3D_TARGET_FORMAT_RGB565 &&
     V9X_R3D_ABI_FORMAT_XRGB1555 == V9X_D3D_TARGET_FORMAT_XRGB1555 &&
     V9X_R3D_ABI_FORMAT_XRGB8888 == V9X_D3D_TARGET_FORMAT_XRGB8888 &&
     V9X_R3D_ABI_FORMAT_RGB565 == V9X_R3D_FORMAT_RGB565 &&
     V9X_R3D_ABI_FORMAT_XRGB1555 == V9X_R3D_FORMAT_XRGB1555 &&
     V9X_R3D_ABI_FORMAT_XRGB8888 == V9X_R3D_FORMAT_XRGB8888 &&
     V9X_D3D_TARGET_FORMAT_R16F == V9X_R3D_FORMAT_R16F &&
     V9X_D3D_TARGET_FORMAT_A32B32G32R32F == V9X_R3D_FORMAT_A32B32G32R32F &&
     V9X_D3DFMT_A32B32G32R32F - V9X_D3DFMT_R16F ==
         V9X_D3D_TARGET_FORMAT_A32B32G32R32F - V9X_D3D_TARGET_FORMAT_R16F &&
     V9X_R3D_ABI_ADDRESS_WRAP == V9X_R3D_ADDRESS_WRAP &&
     V9X_R3D_ABI_ADDRESS_CLAMP == V9X_R3D_ADDRESS_CLAMP &&
     V9X_R3D_ABI_FILTER_NEAREST == V9X_R3D_FILTER_NEAREST &&
     V9X_R3D_ABI_FILTER_LINEAR == V9X_R3D_FILTER_LINEAR) ? 1 : -1];

/* ABI 11's vertex is the engine's wide vertex, handed over as it is; its
 * stages are v9x_d3d_ps_fixed's. */
typedef char v9x_d3d_assert_r3d_abi_shader[
    (V9X_R3D_ABI_SHADER_FLOATS == V9X_R3D_SHADER_FLOATS &&
     V9X_R3D_ABI_SHADER_STAGES <= V9X_D3D_PS_FIXED_STAGES &&
     V9X_R3D_ABI_SHADER_STAGES <= V9X_R3D_SHADER_STAGES) ? 1 : -1];

/* The current session. Starts at one so a zeroed request is always STALE. */
static DWORD v9x_r3d_generation = 1ul;
/* Scratch for one request's surfaces; valid only under the mutex. */
static V9X_D3D_CONTEXT v9x_r3d_context;
/* And for its CPU texture levels, likewise. */
static V9X_R3D_LEVEL v9x_r3d_levels[V9X_R3D_ABI_LEVELS_MAX];
/* And for the second unit's. */
static V9X_R3D_LEVEL v9x_r3d_levels1[V9X_R3D_ABI_LEVELS_MAX];

void v9x_d3d_render_new_session(void)
{
    ++v9x_r3d_generation;
    if (v9x_r3d_generation == 0ul) {
        v9x_r3d_generation = 1ul;
    }
}

/* The HAL links no C runtime, and a struct assignment may become a call to
 * one; a byte loop cannot. */
static void v9x_r3d_zero(void *memory, DWORD bytes)
{
    BYTE *cursor = (BYTE *)memory;

    while (bytes-- != 0ul) {
        *cursor++ = 0u;
    }
}

/* The engine that would draw, ready to, or null. */
static const V9X_D3D_ENGINE_OPS *v9x_r3d_engine(void)
{
    const V9X_D3D_ENGINE_OPS *ops = v9x_d3d_engine();

    /* The RTX 3080's engine serves Direct3D alone so far (Step 6 of
     * docs\plans\nvidia-ga102-3d.md), and so does the GT 630's (Phase 6 of
     * docs\plans\nvidia-gf108-gt630.md). */
    if (v9x_hal == 0 || ops == 0 || ops->ready == 0 || !ops->ready() ||
        ops->draw == 0 || ops == &v9x_d3d_engine_ga102 ||
        ops == &v9x_d3d_engine_gf108) {
        return 0;
    }
    return ops;
}

/*
 * The engine a refused draw falls back to, or null when it has none.
 *
 * The plan's answer to a capability refusal is the software engine on the
 * same target and depth surfaces, after the shared drain. That is only
 * sound where the hardware engine and the CPU are measured to agree on the
 * colour and depth encodings and on ordering in a shared target: Phase 0.5
 * measured it for Gen3, all three cells passing
 * (docs\decisions\2026-09-26-phase05-mixed-engine-ordering-and-virge-
 * colour-mismatch.md). The ViRGE is not included. Its S3D writes 1555 into
 * a 565 target, and its 555 target has not been measured, so a mixed frame
 * there could carry two encodings. The MGA-2164W passed the same probe on
 * A8U4I5 at 640x480x16 (docs\decisions\2026-10-18-mga2164w-software-
 * fallback.md): its Z16 holds z x 65535 as the software engine's does.
 * The Rage 128 passed it on A8U4I5 at 640x480x16, boot 530, with the same
 * readings (docs\decisions\2026-10-23-rage128-render-interface.md).
 */
static const V9X_D3D_ENGINE_OPS *v9x_r3d_fallback(
    const V9X_D3D_ENGINE_OPS *ops)
{
    /* The Mystique's Z16 matched the 2164W's model under MGA2D /depth;
     * the mixed-engine probe has not run on it. */
    return ops == &v9x_d3d_engine_i9xx || ops == &v9x_d3d_engine_mga ||
                   ops == &v9x_d3d_engine_mga16 ||
                   ops == &v9x_d3d_engine_r128
               ? &v9x_d3d_engine_soft
               : 0;
}

/* The largest texture a draw may name: the fallback's when there is one,
 * since a texture the hardware refuses for its size is then drawn by it. */
static v9x_u32 v9x_r3d_texture_size_max(const V9X_D3D_ENGINE_OPS *ops)
{
    const V9X_D3D_ENGINE_OPS *fallback = v9x_r3d_fallback(ops);

    if (fallback != 0 &&
        fallback->limits->texture_size_max > ops->limits->texture_size_max) {
        return fallback->limits->texture_size_max;
    }
    return ops->limits->texture_size_max;
}

/*
 * Bind target and depth on the scratch context through the Direct3D
 * target path. INVALID when either is refused; the depth refusal reason is
 * recorded where Direct3D's is (d3d_diagnostics.depth_reject), which is
 * shared bookkeeping, not state.
 */
static DWORD v9x_r3d_bind(void *target, void *depth)
{
    v9x_r3d_zero(&v9x_r3d_context, sizeof(v9x_r3d_context));
    if (!v9x_d3d_set_target(&v9x_r3d_context, target, depth)) {
        return V9X_R3D_RESULT_INVALID;
    }
    if (depth != 0 && v9x_r3d_context.zbuffer == 0) {
        return V9X_R3D_RESULT_INVALID;
    }
    return V9X_R3D_RESULT_OK;
}

/* The same for a draw that names its target by address (ABI 5). */
static DWORD v9x_r3d_bind_raw(const V9X_R3D_ABI_RAW *target,
                              const V9X_R3D_ABI_RAW *depth)
{
    v9x_r3d_zero(&v9x_r3d_context, sizeof(v9x_r3d_context));
    if (!v9x_d3d_set_target_raw(&v9x_r3d_context, target, depth)) {
        return V9X_R3D_RESULT_INVALID;
    }
    return V9X_R3D_RESULT_OK;
}

/*
 * The texture combine as the D3D texture op the engines implement, or zero
 * when none is exactly it. D3D MODULATE takes the texel's alpha when the
 * texture has one and the fragment's when it does not, so which ABI alpha op
 * it is depends on the format.
 */
static DWORD v9x_r3d_texture_op(const V9X_R3D_ABI_TEXTURE *texture)
{
    int has_alpha = texture->format != V9X_R3D_ABI_FORMAT_RGB565;

    if (texture->color_op == V9X_R3D_ABI_COLOROP_REPLACE &&
        texture->alpha_op == V9X_R3D_ABI_ALPHAOP_REPLACE) {
        return V9X_R3D_TEXOP_DECAL;
    }
    if (texture->color_op == V9X_R3D_ABI_COLOROP_MODULATE) {
        if (texture->alpha_op == V9X_R3D_ABI_ALPHAOP_MODULATE) {
            return V9X_R3D_TEXOP_MODULATEALPHA;
        }
        if (texture->alpha_op == (has_alpha ? V9X_R3D_ABI_ALPHAOP_REPLACE
                                            : V9X_R3D_ABI_ALPHAOP_FRAGMENT)) {
            return V9X_R3D_TEXOP_MODULATE;
        }
        return 0ul;
    }
    if (texture->color_op == V9X_R3D_ABI_COLOROP_DECALALPHA &&
        texture->alpha_op == V9X_R3D_ABI_ALPHAOP_FRAGMENT) {
        return V9X_R3D_TEXOP_DECALALPHA;
    }
    return 0ul;
}

/* D3D's six TEXTUREMIN values from a texel filter and a level filter. */
static DWORD v9x_r3d_min_filter(const V9X_R3D_ABI_TEXTURE *texture)
{
    int linear = texture->min_filter == V9X_R3D_ABI_FILTER_LINEAR;

    if (texture->mip == V9X_R3D_ABI_MIP_POINT) {
        return linear ? V9X_R3D_FILTER_MIPLINEAR : V9X_R3D_FILTER_MIPNEAREST;
    }
    if (texture->mip == V9X_R3D_ABI_MIP_LINEAR) {
        return linear ? V9X_R3D_FILTER_LINEARMIPLINEAR
                      : V9X_R3D_FILTER_LINEARMIPNEAREST;
    }
    return texture->min_filter;
}

/*
 * One unit's texture as the neutral core describes it, into `texture`, its
 * CPU levels into `levels`. A one-unit draw's surface texture must be a D3D
 * texture op, which is what the one-unit engines implement; on a two-unit
 * draw the engine reads color_op/alpha_op/env_color for both units, so they
 * are carried whatever the storage and `op` is not needed.
 */
static DWORD v9x_r3d_describe_texture(const V9X_R3D_ABI_TEXTURE *source,
                                      int two_units,
                                      V9X_R3D_LEVEL *levels,
                                      V9X_R3D_TEXTURE *texture)
{
    /* Direct3D's LOD bias, per-axis address and anisotropy are the
     * Direct3D front end's alone. */
    texture->lod_bias = 0ul;
    texture->srgb = 0ul;
    texture->address_u = 0ul;
    texture->address_v = 0ul;
    texture->anisotropy = 0ul;
    if (source->storage == V9X_R3D_ABI_TEXTURE_CPU) {
        DWORD level;

        /* The levels array, then each level's declared storage, proven
         * readable before any engine samples it: a bad pointer here would
         * fault inside the HAL with the Win16 mutex held. The validator has
         * already bounded count, sizes and extents arithmetically. */
        if (IsBadReadPtr(source->levels,
                         source->level_count * sizeof(V9X_R3D_ABI_LEVEL))) {
            return V9X_R3D_RESULT_INVALID;
        }
        for (level = 0ul; level < source->level_count; ++level) {
            const V9X_R3D_ABI_LEVEL *from = &source->levels[level];

            if (IsBadReadPtr(from->pixels, from->bytes)) {
                return V9X_R3D_RESULT_INVALID;
            }
            levels[level].pixels = from->pixels;
            levels[level].pitch = from->pitch;
            levels[level].width = from->width;
            levels[level].height = from->height;
        }
        texture->levels = levels;
        texture->level_count = source->level_count;
        texture->format = source->format;
        texture->mip = source->mip;
        texture->color_op = source->color_op;
        texture->alpha_op = source->alpha_op;
        texture->env_color = source->env_color;
        texture->min_filter = v9x_r3d_min_filter(source);
        texture->mag_filter = source->mag_filter;
        texture->address = source->address;
    }
    if (source->storage == V9X_R3D_ABI_TEXTURE_HW) {
        texture->object = v9x_d3d_surface_lcl(source->surface.surface,
                                              V9X_D3D_LCL_SITE_R3D_TEXTURE);
        if (texture->object == 0) {
            return V9X_R3D_RESULT_INVALID;
        }
        if (two_units) {
            texture->format = source->format;
            texture->color_op = source->color_op;
            texture->alpha_op = source->alpha_op;
            texture->env_color = source->env_color;
        } else {
            texture->op = v9x_r3d_texture_op(source);
            if (texture->op == 0ul) {
                return V9X_R3D_RESULT_UNSUPPORTED;
            }
        }
        texture->min_filter = v9x_r3d_min_filter(source);
        texture->mag_filter = source->mag_filter;
        texture->address = source->address;
    }
    return V9X_R3D_RESULT_OK;
}

/* The request as the neutral core describes a batch. */
static DWORD v9x_r3d_describe(const V9X_R3D_ABI_DRAW *request,
                              V9X_R3D_DRAW *draw)
{
    const V9X_R3D_ABI_STATE *state = &request->state;
    const V9X_D3D_CONTEXT *context = &v9x_r3d_context;
    int two_units = request->texcoords1 != 0;
    DWORD result;

    v9x_r3d_zero(draw, sizeof(*draw));
    draw->target.offset = context->target_offset;
    draw->target.pitch = context->pitch;
    draw->target.width = context->width;
    draw->target.height = context->height;
    draw->target.format = context->target_format;
    draw->target.object = context->target;
    draw->depth.offset = context->depth_offset;
    draw->depth.pitch = context->depth_pitch;
    draw->depth.width = context->width;
    draw->depth.height = context->height;
    draw->depth.format = context->depth_bytes == 4ul ? V9X_R3D_DEPTH_Z24X8
                                                     : V9X_R3D_DEPTH_Z16;
    draw->depth.object = context->zbuffer;

    result = v9x_r3d_describe_texture(&request->texture, two_units,
                                      v9x_r3d_levels, &draw->texture);
    if (result != V9X_R3D_RESULT_OK) {
        return result;
    }
    if (two_units) {
        result = v9x_r3d_describe_texture(&request->texture1, two_units,
                                          v9x_r3d_levels1, &draw->texture1);
        if (result != V9X_R3D_RESULT_OK) {
            return result;
        }
        draw->texcoords1 = request->texcoords1;
    }

    /* Everything the request states, stated: each engine's accepts()
     * refuses what it cannot draw exactly (the software engine draws all of
     * it; the hardware engines refuse CPU levels, a scissor and a mask). */
    draw->explicit_state = 1ul;
    /* The render interface's vertices are on the contract's centres. */
    draw->centre_offset = 0.0f;
    draw->scissor_left = state->scissor_left;
    draw->scissor_top = state->scissor_top;
    draw->scissor_right = state->scissor_right;
    draw->scissor_bottom = state->scissor_bottom;
    draw->write_mask = state->write_mask;

    draw->depth_enable = state->depth_enable != 0ul && context->zbuffer != 0
        ? 1ul : 0ul;
    draw->depth_write = draw->depth_enable != 0ul ? state->depth_write : 0ul;
    draw->depth_func = draw->depth_enable != 0ul ? state->depth_func
                                                 : V9X_R3D_CMP_ALWAYS;
    draw->blend_enable = state->blend_enable != 0ul ? 1ul : 0ul;
    draw->src_blend = draw->blend_enable != 0ul ? state->src_blend
                                                : V9X_R3D_BLEND_ONE;
    draw->dst_blend = draw->blend_enable != 0ul ? state->dst_blend
                                                : V9X_R3D_BLEND_ZERO;
    /* DirectX 9's blending and depth bias are the Direct3D front end's
     * alone. */
    draw->blend_op = 0ul;
    draw->blend_factor = 0ul;
    draw->color_write_off = 0ul;
    draw->srgb_write = 0ul;
    /* ABI 10: a back buffer made A8R8G8B8 keeps its alpha, and DESTALPHA
     * reads it, on an engine that describes alpha_targets; the mask's
     * alpha bit goes through DirectX 9's colour-write disables, which
     * that engine honours (V9X_D3D_DX9_BLEND). */
    draw->target_alpha = v9x_d3d_target_alpha(context->target) ? 1ul : 0ul;
    if (draw->target_alpha != 0ul &&
        (state->write_mask & V9X_R3D_ABI_WRITE_ALPHA) == 0ul) {
        draw->color_write_off = V9X_R3D_COLOR_WRITE_OFF_ALPHA;
    }
    draw->depth_bias = 0ul;
    draw->slope_bias = 0ul;
    draw->alpha_test_enable = state->alpha_test_enable != 0ul ? 1ul : 0ul;
    draw->alpha_func = draw->alpha_test_enable != 0ul ? state->alpha_func
                                                      : V9X_R3D_CMP_ALWAYS;
    draw->alpha_ref = state->alpha_ref;
    draw->shade_mode = V9X_R3D_SHADE_GOURAUD;
    draw->fog_enable = state->fog_enable != 0ul ? 1ul : 0ul;
    draw->fog_color = state->fog_color;
    /* ABI 9: stencil only into a depth surface that has one; the zeroed
     * draw leaves it off everywhere else. */
    if (state->stencil_enable != 0ul && context->stencil_bits != 0ul &&
        context->zbuffer != 0) {
        draw->stencil.enable = 1ul;
        draw->stencil.func = state->stencil_func;
        draw->stencil.ref = state->stencil_ref;
        draw->stencil.fail = state->stencil_fail;
        draw->stencil.zfail = state->stencil_zfail;
        draw->stencil.pass = state->stencil_pass;
        draw->stencil.mask = state->stencil_mask;
        draw->stencil.write_mask = state->stencil_write_mask;
    }
    return V9X_R3D_RESULT_OK;
}

/* The list builder's sink: every batch to the engine, counting what went. */
typedef struct v9x_r3d_sink {
    const V9X_D3D_ENGINE_OPS *ops;
    const V9X_R3D_DRAW *draw;
    DWORD submitted;
} V9X_R3D_SINK;

static int v9x_r3d_sink_batch(void *user, const V9X_R3D_VERTEX *vertices,
                              v9x_u32 triangle_count)
{
    V9X_R3D_SINK *sink = (V9X_R3D_SINK *)user;

    v9x_d3d_flip_guard(sink->ops, sink->draw->target.offset);
    if (!sink->ops->draw(sink->draw, vertices, triangle_count)) {
        return 0;
    }
    sink->submitted += triangle_count;
    return 1;
}

/* The ICD culls in window space before it sends anything. */
static int v9x_r3d_sink_culled(void *user, const V9X_R3D_VERTEX *triangle)
{
    (void)user;
    (void)triangle;
    return 0;
}

static DWORD v9x_r3d_drain(void);

/* Every vertex of a request with alpha 255: V9X_R3D_DRAW.vertex_alpha_opaque.
 * The vertices were proven readable by the caller. */
static v9x_u32 v9x_r3d_vertices_opaque(const V9X_R3D_ABI_VERTEX *vertices,
                                       v9x_u32 triangle_count)
{
    v9x_u32 index;

    if (vertices == 0 || triangle_count == 0ul) {
        return 0ul;
    }
    for (index = 0ul; index < triangle_count * 3ul; ++index) {
        if ((vertices[index].color & 0xFF000000ul) != 0xFF000000ul) {
            return 0ul;
        }
    }
    return 1ul;
}

/* Textures the engine combines in one render-interface draw; an engine that
 * leaves the limit zero has one. */
static DWORD v9x_r3d_texture_units(const V9X_D3D_ENGINE_OPS *ops)
{
    return ops->limits->texture_units > 1ul ? ops->limits->texture_units : 1ul;
}

/*
 * A two-unit draw, straight to the engine. The list builder is not used: it
 * clips, culls and stages, any of which would part a vertex from its entry
 * in texcoords1, and the ICD has already done all three to the drawable.
 * What the builder would refuse is refused here the same way - a coordinate
 * past the engine's guard band or not finite. An engine that needs its
 * triangles on the target (clip_in_core) gets no vertex more than a pixel
 * off it: rounding of the ICD's own clip is inside that, and anything
 * further is a caller that did not clip, whose triangle the engine would
 * otherwise draw with a moved edge.
 */
#define V9X_R3D_ON_TARGET_SLACK 1.0f

static DWORD v9x_r3d_draw_two_units(const V9X_D3D_ENGINE_OPS *ops,
                                    const V9X_R3D_DRAW *draw,
                                    const V9X_R3D_ABI_DRAW *request,
                                    V9X_R3D_ABI_OUTCOME *outcome)
{
    const V9X_R3D_VERTEX *vertices = (const V9X_R3D_VERTEX *)request->vertices;
    float limit = ops->limits->coordinate_limit;
    float left = -limit;
    float top = -limit;
    float right = limit;
    float bottom = limit;
    DWORD index;

    if (ops->limits->clip_in_core != 0ul) {
        left = -V9X_R3D_ON_TARGET_SLACK;
        top = -V9X_R3D_ON_TARGET_SLACK;
        right = (float)v9x_r3d_context.width + V9X_R3D_ON_TARGET_SLACK;
        bottom = (float)v9x_r3d_context.height + V9X_R3D_ON_TARGET_SLACK;
    }
    for (index = 0ul; index < request->triangle_count * 3ul; ++index) {
        /* Written so a NaN fails both compares and is refused. */
        if (!(vertices[index].sx >= left && vertices[index].sx <= right) ||
            !(vertices[index].sy >= top && vertices[index].sy <= bottom)) {
            return V9X_R3D_RESULT_INVALID;
        }
    }
    outcome->submitted = 0ul;
    v9x_d3d_flip_guard(ops, draw->target.offset);
    if (!ops->draw(draw, vertices, request->triangle_count)) {
        return V9X_R3D_RESULT_INDETERMINATE;
    }
    outcome->submitted = request->triangle_count;
    return V9X_R3D_RESULT_OK;
}

static DWORD V9X_R3D_CALL v9x_r3d_draw_body(const V9X_R3D_ABI_DRAW *request,
                               V9X_R3D_ABI_OUTCOME *outcome)
{
    const V9X_D3D_ENGINE_OPS *ops = v9x_r3d_engine();
    V9X_R3D_DRAW draw;
    V9X_R3D_LIST list;
    V9X_R3D_SINK sink;
    DWORD result;

    if (ops == 0) {
        return V9X_R3D_RESULT_NOT_READY;
    }
    result = v9x_r3d_validate_draw(request, v9x_r3d_generation,
                                   v9x_r3d_texture_size_max(ops));
    if (result != V9X_R3D_RESULT_OK) {
        return result;
    }
    if (IsBadReadPtr(request->vertices,
                     request->triangle_count * 3ul *
                         sizeof(V9X_R3D_ABI_VERTEX))) {
        return V9X_R3D_RESULT_INVALID;
    }
    if (request->texcoords1 != 0) {
        /* Describe said one unit to the ICD, so this is a caller that did
         * not ask; nothing here could draw it exactly. */
        if (v9x_r3d_texture_units(ops) < 2ul) {
            return V9X_R3D_RESULT_UNSUPPORTED;
        }
        if (IsBadReadPtr(request->texcoords1,
                         request->triangle_count * 3ul * 2ul *
                             sizeof(float))) {
            return V9X_R3D_RESULT_INVALID;
        }
    }
    result = request->raw_target.address != 0
        ? v9x_r3d_bind_raw(&request->raw_target, &request->raw_depth)
        : v9x_r3d_bind(request->target.surface, request->depth.surface);
    if (result != V9X_R3D_RESULT_OK) {
        return result;
    }
    result = v9x_r3d_validate_state(&request->state, v9x_r3d_context.width,
                                    v9x_r3d_context.height);
    if (result != V9X_R3D_RESULT_OK) {
        return result;
    }
    result = v9x_r3d_describe(request, &draw);
    if (result != V9X_R3D_RESULT_OK) {
        return result;
    }
    draw.vertex_alpha_opaque =
        v9x_r3d_vertices_opaque(request->vertices, request->triangle_count);
    if (ops->accepts == 0 || !ops->accepts(&draw)) {
        /* Refused before anything was emitted, so the fallback draws the
         * whole request or nothing. The drain comes first: the CPU must
         * not write the target or read the depth buffer while the engine
         * still owes either. The engine then sees the CPU's writes because
         * its next submission is an uncached register write, which empties
         * the processor's write-combining buffers ahead of it. */
        const V9X_D3D_ENGINE_OPS *fallback = v9x_r3d_fallback(ops);

        /* A surface texture stays with its engine: Gen3 places a mip chain
         * as one tree in its own layout, which the software engine's
         * surface sampler (one linear level) would read wrongly. The ICD
         * answers UNSUPPORTED by sending its CPU copy instead. The software
         * engine's depth is 16-bit, so a 32-bit cell stays refused. */
        if (fallback == 0 || draw.texture.object != 0 ||
            draw.depth.format != V9X_R3D_DEPTH_Z16 ||
            draw.texture1.object != 0 ||
            (draw.texcoords1 != 0 && v9x_r3d_texture_units(fallback) < 2ul) ||
            !fallback->accepts(&draw)) {
            return V9X_R3D_RESULT_UNSUPPORTED;
        }
        result = v9x_r3d_drain();
        if (result != V9X_R3D_RESULT_OK) {
            return result;
        }
        ops = fallback;
    }

    if (draw.texcoords1 != 0) {
        return v9x_r3d_draw_two_units(ops, &draw, request, outcome);
    }

    sink.ops = ops;
    sink.draw = &draw;
    sink.submitted = 0ul;
    list.width = (float)v9x_r3d_context.width;
    list.height = (float)v9x_r3d_context.height;
    list.clip_in_core = ops->limits->clip_in_core;
    list.batch = v9x_r3d_sink_batch;
    list.culled = v9x_r3d_sink_culled;
    list.user = &sink;
    list.staging = 0;
    list.staging_triangles = 0ul;
    list.stats = 0;
    /* Already on the contract's pixel centres. */
    list.pixel_offset = 0.0f;
    /* The caller has copied its provoking vertex's colour. Left unset, a
     * stray value asked for a flat copy, which needs staging, and the whole
     * draw was refused (docs\issues\2026-12-23-hd4600-opengl-cpu-draws-
     * missing.md). */
    list.flat = 0ul;
    /* The render interface states its own scissor; no viewport. */
    list.clip_rect = 0;
    if (v9x_r3d_draw_list(&list, (const V9X_R3D_VERTEX *)request->vertices,
                          request->triangle_count)) {
        outcome->submitted = sink.submitted;
        return V9X_R3D_RESULT_OK;
    }
    /* An engine that declines a batch does not say how much of it reached
     * the hardware, and a triangle the clipper refuses ends nothing
     * but itself; either way the target's contents are no longer known. */
    outcome->submitted = sink.submitted;
    return V9X_R3D_RESULT_INDETERMINATE;
}

/* V9xHalFlip already owns the mutex and has saved the caller's FPU.
 * Use the render interface's scratch context directly. Never re-enter
 * DDRAW or touch the game's scene, depth surface or state. */
int v9x_d3d_logo_draw(DWORD offset, DWORD format, DWORD elapsed)
{
    static V9X_STARTUP_LOGO scene;
    V9X_R3D_ABI_DRAW draw;
    DWORD width = v9x_hal->fb.width;
    DWORD height = v9x_hal->fb.height;

    v9x_r3d_zero(&draw, sizeof(draw));
    draw.generation = v9x_r3d_generation;
    draw.raw_target.address = (void *)(v9x_hal->fb.linear_base + offset);
    draw.raw_target.pitch = v9x_hal->fb.pitch;
    draw.raw_target.width = width;
    draw.raw_target.height = height;
    draw.raw_target.format = format;
    v9x_startup_logo_frame(&scene, width, height, elapsed);
    return v9x_startup_logo_draw(&scene, &draw, v9x_r3d_draw_body, width, height);
}

/* ABI 11: the stages the shader draw takes on this engine, 0 where it has
 * no draw_shader to hand v9x_d3d_ps_fixed's program to. */
static DWORD v9x_r3d_shader_stages(const V9X_D3D_ENGINE_OPS *ops)
{
    return ops != 0 && ops->draw_shader != 0 ? V9X_R3D_ABI_SHADER_STAGES
                                             : 0ul;
}

/*
 * ABI 11 (docs\decisions\2026-12-11-doom3-step2-shader-draw-design.md): a
 * draw whose stages are Direct3D's fixed-function ones, drawn as the
 * program v9x_d3d_ps_fixed writes for them, through the table, constants
 * and engine entry DDI 8's cube stages use. The target, depth and state go
 * through v9x_r3d_describe as an untextured draw's; each stage's texture
 * through v9x_r3d_describe_texture as a second unit's (no single-stage op
 * is needed). The vertices are the engine's wide vertex already, handed
 * over in batches of the DDI 8 path's size. No fallback: UNSUPPORTED
 * before anything is emitted sends the ICD to its own draw.
 */
static DWORD v9x_r3d_draw_shader_body(const V9X_R3D_ABI_SHADER_DRAW *request,
                                      V9X_R3D_ABI_OUTCOME *outcome)
{
    static V9X_R3D_ABI_DRAW inner;
    static V9X_R3D_SHADER shader;
    static V9X_R3D_LEVEL no_levels[V9X_R3D_ABI_LEVELS_MAX];
    const V9X_D3D_ENGINE_OPS *ops = v9x_r3d_engine();
    V9X_D3D_STATE_STAGE stages[V9X_D3D_PS_FIXED_STAGES];
    V9X_D3D_PS_STAGE ps_stage[V9X_D3D_PS_STAGES];
    v9x_u32 tokens[V9X_D3D_PS_FIXED_DWORDS];
    const V9X_D3D_PS_SHADER *program;
    static const float no_constants[8][4];
    V9X_R3D_DRAW draw;
    v9x_u32 dwords;
    DWORD result;
    DWORD done;
    DWORD s;

    if (ops == 0) {
        return V9X_R3D_RESULT_NOT_READY;
    }
    result = v9x_r3d_validate_shader_draw(request, v9x_r3d_generation,
                                          v9x_r3d_texture_size_max(ops));
    if (result != V9X_R3D_RESULT_OK) {
        return result;
    }
    if (v9x_r3d_shader_stages(ops) < request->stage_count) {
        return V9X_R3D_RESULT_UNSUPPORTED;
    }
    if (IsBadReadPtr(request->vertices,
                     request->triangle_count * 3ul *
                         V9X_R3D_ABI_SHADER_FLOATS * sizeof(float))) {
        return V9X_R3D_RESULT_INVALID;
    }
    result = v9x_r3d_bind(request->target.surface, request->depth.surface);
    if (result != V9X_R3D_RESULT_OK) {
        return result;
    }
    result = v9x_r3d_validate_state(&request->state, v9x_r3d_context.width,
                                    v9x_r3d_context.height);
    if (result != V9X_R3D_RESULT_OK) {
        return result;
    }

    /* Target, depth and state: an untextured one-unit draw's. */
    v9x_r3d_zero(&inner, sizeof(inner));
    inner.struct_bytes = sizeof(inner);
    inner.generation = request->generation;
    inner.target = request->target;
    inner.depth = request->depth;
    inner.state = request->state;
    inner.texture.storage = V9X_R3D_ABI_TEXTURE_NONE;
    inner.texture1.storage = V9X_R3D_ABI_TEXTURE_NONE;
    result = v9x_r3d_describe(&inner, &draw);
    if (result != V9X_R3D_RESULT_OK) {
        return result;
    }

    /* The program; stages past the count end the cascade. */
    for (s = 0ul; s < V9X_D3D_PS_FIXED_STAGES; ++s) {
        /* The ABI's three stages; the program's fourth (DDI 8's, 2026-12-19)
         * disabled here. */
        const V9X_R3D_ABI_SHADER_STAGE *from =
            &request->stages[s < V9X_R3D_ABI_SHADER_STAGES ? s : 0ul];

        /* The interface carries no third argument: Direct3D's default. */
        stages[s].color_arg0 = V9X_D3DTA_CURRENT;
        stages[s].alpha_arg0 = V9X_D3DTA_CURRENT;
        if (s >= request->stage_count || s >= V9X_R3D_ABI_SHADER_STAGES) {
            stages[s].color_op = V9X_R3D_ABI_D3DTOP_DISABLE;
            stages[s].color_arg1 = 0ul;
            stages[s].color_arg2 = 0ul;
            stages[s].alpha_op = V9X_R3D_ABI_D3DTOP_DISABLE;
            stages[s].alpha_arg1 = 0ul;
            stages[s].alpha_arg2 = 0ul;
            continue;
        }
        stages[s].color_op = from->color_op;
        stages[s].color_arg1 = from->color_arg1;
        stages[s].color_arg2 = from->color_arg2;
        stages[s].alpha_op = from->alpha_op;
        stages[s].alpha_arg1 = from->alpha_arg1;
        stages[s].alpha_arg2 = from->alpha_arg2;
    }
    dwords = v9x_d3d_ps_fixed(stages, request->stage_count,
                              request->specular != 0ul, tokens);
    program = dwords != 0ul ? v9x_d3d_ps_fixed_program(tokens, dwords) : 0;
    if (program == 0) {
        return V9X_R3D_RESULT_UNSUPPORTED;
    }

    /* Constants: the texture factor (c0, c1 signed); no bump terms. */
    v9x_r3d_zero(&shader, sizeof(shader));
    for (s = 0ul; s < V9X_D3D_PS_STAGES; ++s) {
        v9x_d3d_ps_stage_reset(&ps_stage[s], s);
    }
    shader.program = &program->program;
    shader.serial = program->serial;
    v9x_d3d_ps_env(no_constants, ps_stage, 0ul, &shader.env);
    v9x_d3d_ps_fixed_env(&program->program, ps_stage,
                         request->texture_factor, &shader.env);
    for (s = 0ul; s < request->stage_count; ++s) {
        if (request->stages[s].texture.storage !=
            V9X_R3D_ABI_TEXTURE_HW) {
            continue;
        }
        result = v9x_r3d_describe_texture(&request->stages[s].texture, 1,
                                          no_levels, &shader.texture[s]);
        if (result != V9X_R3D_RESULT_OK) {
            return result;
        }
    }

    /* The engine samples a cube by where it placed it; the vertices are
     * already its wide vertex. */
    for (done = 0ul; done < request->triangle_count;) {
        DWORD count = request->triangle_count - done;

        if (count > V9X_D3D_PS_TRIANGLES) {
            count = V9X_D3D_PS_TRIANGLES;
        }
        v9x_d3d_flip_guard(ops, draw.target.offset);
        if (!ops->draw_shader(&draw, &shader,
                              request->vertices +
                                  done * 3ul * V9X_R3D_ABI_SHADER_FLOATS,
                              count)) {
            outcome->submitted = done;
            return done == 0ul ? V9X_R3D_RESULT_UNSUPPORTED
                               : V9X_R3D_RESULT_INDETERMINATE;
        }
        done += count;
    }
    outcome->submitted = done;
    return V9X_R3D_RESULT_OK;
}

/*
 * ABI 7: a draw the engine transforms. Validated as a draw is, plus its own
 * fields; resolved and described as a draw is; then handed whole to the
 * engine's draw_tnl. There is no fallback here: an engine that declines
 * has emitted nothing, and UNSUPPORTED sends the ICD to its own transform
 * and the ordinary draw. The vertices' sx and sy are object coordinates,
 * so nothing that reads them as pixels - the list builder, the opacity
 * scan's neighbours, the two-unit bounds check - may see them.
 */
/*
 * A segmented request's segments, each described as a draw is (step 3b).
 * Every segment must name the request's own target and depth buffer -
 * the batch has one of each - and carry no second unit and no CPU
 * texture, whose levels describe keeps in one static set. Kept static:
 * the render interface runs one call at a time under the Win16 mutex.
 */
static V9X_R3D_TNL_SEGMENT v9x_r3d_tnl_segments[V9X_R3D_ABI_TNL_SEGMENTS_MAX];

static DWORD v9x_r3d_describe_segments(const V9X_R3D_ABI_TNL_DRAW *request,
                                       const V9X_R3D_ABI_DRAW *inner)
{
    DWORD index;
    DWORD result;

    if (IsBadReadPtr(request->segments,
                     request->segment_count *
                         sizeof(V9X_R3D_ABI_TNL_SEGMENT))) {
        return V9X_R3D_RESULT_INVALID;
    }
    for (index = 0ul; index < request->segment_count; ++index) {
        const V9X_R3D_ABI_TNL_SEGMENT *source = &request->segments[index];
        const V9X_R3D_ABI_DRAW *draw = source->draw;

        if (IsBadReadPtr(draw, sizeof(V9X_R3D_ABI_DRAW)) ||
            draw->struct_bytes != (v9x_u32)sizeof(V9X_R3D_ABI_DRAW) ||
            IsBadReadPtr(source->constants, sizeof(V9X_R3D_TNL_CONSTANTS))) {
            return V9X_R3D_RESULT_INVALID;
        }
        if (draw->target.surface != inner->target.surface ||
            draw->depth.surface != inner->depth.surface ||
            draw->raw_target.address != 0 || draw->texcoords1 != 0 ||
            draw->texture.storage == V9X_R3D_ABI_TEXTURE_CPU) {
            return V9X_R3D_RESULT_UNSUPPORTED;
        }
        result = v9x_r3d_validate_state(&draw->state, v9x_r3d_context.width,
                                        v9x_r3d_context.height);
        if (result != V9X_R3D_RESULT_OK) {
            return result;
        }
        result = v9x_r3d_describe(draw, &v9x_r3d_tnl_segments[index].draw);
        if (result != V9X_R3D_RESULT_OK) {
            return result;
        }
        v9x_r3d_tnl_segments[index].draw.vertex_alpha_opaque = 0ul;
        v9x_r3d_tnl_segments[index].constants = source->constants;
        v9x_r3d_tnl_segments[index].first_index = source->first_index;
        v9x_r3d_tnl_segments[index].index_count = source->index_count;
    }
    return V9X_R3D_RESULT_OK;
}

static DWORD v9x_r3d_draw_tnl_body(const V9X_R3D_ABI_TNL_DRAW *request,
                                   V9X_R3D_ABI_OUTCOME *outcome)
{
    const V9X_D3D_ENGINE_OPS *ops = v9x_r3d_engine();
    const V9X_R3D_ABI_DRAW *inner;
    V9X_R3D_DRAW draw;
    V9X_R3D_TNL tnl;
    DWORD result;
    DWORD vertex_count;
    int drawn;

    if (ops == 0) {
        return V9X_R3D_RESULT_NOT_READY;
    }
    if (ops->draw_tnl == 0 || ops->tnl_available == 0 ||
        !ops->tnl_available()) {
        return V9X_R3D_RESULT_UNSUPPORTED;
    }
    result = v9x_r3d_validate_tnl(request);
    if (result != V9X_R3D_RESULT_OK) {
        return result;
    }
    inner = request->draw;
    if (IsBadReadPtr(inner, sizeof(v9x_u32)) ||
        (inner->struct_bytes == (v9x_u32)sizeof(V9X_R3D_ABI_DRAW) &&
         IsBadReadPtr(inner, sizeof(V9X_R3D_ABI_DRAW))) ||
        IsBadReadPtr(request->key, sizeof(V9X_R3D_TNL_KEY)) ||
        IsBadReadPtr(request->constants, sizeof(V9X_R3D_TNL_CONSTANTS))) {
        return V9X_R3D_RESULT_INVALID;
    }
    result = v9x_r3d_validate_draw(inner, v9x_r3d_generation,
                                   v9x_r3d_texture_size_max(ops));
    if (result != V9X_R3D_RESULT_OK) {
        return result;
    }
    /* The vertices the draw names: vertex_count of them when indexed,
     * three a triangle otherwise; and the indices. */
    vertex_count = request->indices != 0 ? request->vertex_count
                                         : inner->triangle_count * 3ul;
    if (IsBadReadPtr(inner->vertices,
                     vertex_count * sizeof(V9X_R3D_ABI_VERTEX)) ||
        (request->indices != 0 &&
         IsBadReadPtr(request->indices,
                      request->index_count * sizeof(v9x_u16)))) {
        return V9X_R3D_RESULT_INVALID;
    }
    if (inner->texcoords1 != 0) {
        if (v9x_r3d_texture_units(ops) < 2ul) {
            return V9X_R3D_RESULT_UNSUPPORTED;
        }
        if (IsBadReadPtr(inner->texcoords1,
                         vertex_count * 2ul * sizeof(float))) {
            return V9X_R3D_RESULT_INVALID;
        }
    }
    if (request->normals != 0 &&
        IsBadReadPtr(request->normals, vertex_count * 3ul * sizeof(float))) {
        return V9X_R3D_RESULT_INVALID;
    }
    result = inner->raw_target.address != 0
        ? v9x_r3d_bind_raw(&inner->raw_target, &inner->raw_depth)
        : v9x_r3d_bind(inner->target.surface, inner->depth.surface);
    if (result != V9X_R3D_RESULT_OK) {
        return result;
    }
    result = v9x_r3d_validate_state(&inner->state, v9x_r3d_context.width,
                                    v9x_r3d_context.height);
    if (result != V9X_R3D_RESULT_OK) {
        return result;
    }
    result = v9x_r3d_describe(inner, &draw);
    if (result != V9X_R3D_RESULT_OK) {
        return result;
    }
    /* Every vertex opaque: the scan counts triangles, so a vertex count
     * that is not whole triangles is scanned as list and remainder. */
    draw.vertex_alpha_opaque =
        vertex_count >= 3ul &&
        v9x_r3d_vertices_opaque(inner->vertices, vertex_count / 3ul) &&
        v9x_r3d_vertices_opaque(inner->vertices + vertex_count - 3ul, 1ul)
            ? 1ul : 0ul;

    tnl.key = request->key;
    tnl.constants = request->constants;
    tnl.viewport_x = request->viewport_x;
    tnl.viewport_y = request->viewport_y;
    tnl.viewport_width = request->viewport_width;
    tnl.viewport_height = request->viewport_height;
    tnl.depth_near = request->depth_near;
    tnl.depth_far = request->depth_far;
    tnl.cull = request->cull == V9X_R3D_ABI_CULL_CW ? V9X_R3D_CULL_CW :
               request->cull == V9X_R3D_ABI_CULL_CCW ? V9X_R3D_CULL_CCW :
                                                       V9X_R3D_CULL_NONE;
    tnl.provoking = request->provoking;
    tnl.indices = request->indices;
    tnl.index_count = request->index_count;
    tnl.vertex_count = request->vertex_count;
    tnl.segments = 0;
    tnl.segment_count = 0ul;
    tnl.normals = request->normals;
    if (request->segment_count != 0ul) {
        result = v9x_r3d_describe_segments(request, inner);
        if (result != V9X_R3D_RESULT_OK) {
            return result;
        }
        tnl.segments = v9x_r3d_tnl_segments;
        tnl.segment_count = request->segment_count;
    }

    outcome->submitted = 0ul;
    v9x_d3d_flip_guard(ops, draw.target.offset);
    drawn = ops->draw_tnl(&draw, (const V9X_R3D_VERTEX *)inner->vertices,
                          inner->triangle_count, &tnl);
    if (drawn < 0) {
        return V9X_R3D_RESULT_UNSUPPORTED;
    }
    if (drawn == 0) {
        return V9X_R3D_RESULT_INDETERMINATE;
    }
    outcome->submitted = inner->triangle_count;
    return V9X_R3D_RESULT_OK;
}

/* The shared drain to completion: DONE, or the one failure it can end in. */
static DWORD v9x_r3d_drain(void)
{
    int drained = v9x_render_drain(1);

    while (drained == V9X_RENDER_DRAIN_BUSY) {
        drained = v9x_render_drain(1);
    }
    return drained == V9X_RENDER_DRAIN_DONE ? V9X_R3D_RESULT_OK
                                            : V9X_R3D_RESULT_TIMEOUT;
}

/*
 * A clear whose depth buffer is tiled (V9X_D3D_ENGINE_LIMITS.depth_tiled,
 * Haswell's Y tiles): the CPU writes the colour, which is linear, and each
 * depth rectangle goes through the DEPTHFILL path to the engine's own fill,
 * as Direct3D's Clear2 does (v9x_hal_depth_fill). v9x_r3d_clear would write
 * the depth value as linear words and scatter it across the wrong pixels.
 * A depth fill the engine refuses fails the clear rather than fall back.
 * full_scale is the depth on the buffer's own full scale, as the fill takes
 * dwFillDepth; until ABI 6 this passed the interface's 16-bit value, which
 * a 32-bit cell would have read as a depth near zero.
 */
static DWORD v9x_r3d_clear_tiled_depth(const V9X_R3D_ABI_CLEAR *request,
                                       V9X_R3D_CLEAR *clear,
                                       DWORD full_scale)
{
    DWORD index;

    if (v9x_r3d_context.zbuffer == 0) {
        return V9X_R3D_RESULT_INVALID;
    }
    clear->clear_depth = 0ul;
    if (clear->clear_color != 0ul && !v9x_r3d_clear(clear)) {
        return V9X_R3D_RESULT_INVALID;
    }
    if (request->rect_count == 0ul) {
        return v9x_hal_depth_fill(v9x_r3d_context.zbuffer, 0l, 0l,
                                  (LONG)v9x_r3d_context.width,
                                  (LONG)v9x_r3d_context.height,
                                  full_scale)
                   ? V9X_R3D_RESULT_OK
                   : V9X_R3D_RESULT_INVALID;
    }
    for (index = 0ul; index < request->rect_count; ++index) {
        const V9X_R3D_ABI_RECT *rect = &request->rects[index];

        if (rect->right <= rect->left || rect->bottom <= rect->top) {
            continue;
        }
        if (!v9x_hal_depth_fill(v9x_r3d_context.zbuffer, (LONG)rect->left,
                                (LONG)rect->top, (LONG)rect->right,
                                (LONG)rect->bottom, full_scale)) {
            return V9X_R3D_RESULT_INVALID;
        }
    }
    return V9X_R3D_RESULT_OK;
}

/*
 * A tiled D24S8 surface's depth, stencil or both over each request
 * rectangle or the whole target, through the engine's fill as Clear2
 * does (v9x_hal_depth_stencil_fill): the CPU's masked fill would scatter
 * the bits across the wrong pixels. The stencil is written whole or not
 * at all, as that path writes it; a partial stencil write mask is
 * INVALID, as is a rectangle the engine refuses.
 */
static DWORD v9x_r3d_clear_tiled_stencil(const V9X_R3D_ABI_CLEAR *request,
                                         const V9X_R3D_CLEAR *clear,
                                         DWORD value, DWORD mask)
{
    DWORD write = 0ul;
    DWORD index;

    if ((mask & V9X_BLT_MASK_DEPTH24) != 0ul) {
        write |= V9X_HAL_FILL_DEPTH;
    }
    if ((mask & V9X_BLT_MASK_STENCIL8) == V9X_BLT_MASK_STENCIL8) {
        write |= V9X_HAL_FILL_STENCIL;
    } else if ((mask & V9X_BLT_MASK_STENCIL8) != 0ul) {
        return V9X_R3D_RESULT_INVALID;
    }
    if (request->rect_count == 0ul) {
        return v9x_hal_depth_stencil_fill(
                   v9x_r3d_context.zbuffer, 0l, 0l, (LONG)clear->width,
                   (LONG)clear->height, value & V9X_BLT_MASK_DEPTH24,
                   value >> 24, write)
                   ? V9X_R3D_RESULT_OK
                   : V9X_R3D_RESULT_INVALID;
    }
    for (index = 0ul; index < request->rect_count; ++index) {
        const V9X_R3D_ABI_RECT *rect = &request->rects[index];

        if (rect->right <= rect->left || rect->bottom <= rect->top) {
            continue;
        }
        if (!v9x_hal_depth_stencil_fill(
                v9x_r3d_context.zbuffer, (LONG)rect->left, (LONG)rect->top,
                (LONG)rect->right, (LONG)rect->bottom,
                value & V9X_BLT_MASK_DEPTH24, value >> 24, write)) {
            return V9X_R3D_RESULT_INVALID;
        }
    }
    return V9X_R3D_RESULT_OK;
}

/*
 * A D24S8 depth surface's cells, `mask`'s bits set to `value`'s, over each
 * request rectangle or the whole target with none: the CPU's masked fill
 * (blt_mask.h), after the drain the clear has already done; through the
 * engine where the depth is tiled (the NV50's).
 */
static DWORD v9x_r3d_clear_stencil_cells(const V9X_R3D_ABI_CLEAR *request,
                                         const V9X_R3D_CLEAR *clear,
                                         DWORD value, DWORD mask)
{
    DWORD index;

    if (v9x_d3d_depth_tiled()) {
        return v9x_r3d_clear_tiled_stencil(request, clear, value, mask);
    }
    if (request->rect_count == 0ul) {
        v9x_blt_fill_masked32((BYTE *)clear->depth, (LONG)clear->depth_pitch,
                              clear->width, clear->height, value, mask);
        return V9X_R3D_RESULT_OK;
    }
    for (index = 0ul; index < request->rect_count; ++index) {
        const V9X_R3D_ABI_RECT *rect = &request->rects[index];

        if (rect->right <= rect->left || rect->bottom <= rect->top) {
            continue;
        }
        v9x_blt_fill_masked32((BYTE *)clear->depth +
                                  rect->top * clear->depth_pitch +
                                  rect->left * 4ul,
                              (LONG)clear->depth_pitch,
                              rect->right - rect->left,
                              rect->bottom - rect->top, value, mask);
    }
    return V9X_R3D_RESULT_OK;
}

/*
 * The colour part of a render-interface clear through the engine's
 * DDBLT_COLORFILL, as Clear2 sends its colour (v9x_hal_color_fill), the
 * colour packed as r3d_clear.c packs it. Only with all three channels
 * written: the CPU clear's masked form reads every pixel back, which
 * across the bus cost the 9500 GT about 380 ms of each Tux Racer menu
 * frame, 96% of the samples (V9XPROF, M-KCC008, 2026-12-01). 1 when every
 * rectangle was filled; 0 leaves the colour to the CPU clear.
 */
static int v9x_r3d_clear_color_engine(const V9X_R3D_ABI_CLEAR *request,
                                      const V9X_R3D_CLEAR *clear)
{
    DWORD rgb = clear->color_value;
    DWORD packed;
    DWORD index;

    if (v9x_r3d_context.target == 0 || !clear->write_red ||
        !clear->write_green || !clear->write_blue) {
        return 0;
    }
    /* An A8R8G8B8 target's fill writes all four bytes: only when alpha is
     * written too; a kept alpha is the CPU clear's masked form. */
    if (clear->alpha != 0ul) {
        if (!clear->write_alpha) {
            return 0;
        }
        rgb = clear->color_value;
    }
    if (clear->format == V9X_R3D_FORMAT_RGB565) {
        packed = ((rgb >> 8) & 0xf800ul) | ((rgb >> 5) & 0x07e0ul) |
                 ((rgb >> 3) & 0x001ful);
    } else if (clear->format == V9X_R3D_FORMAT_XRGB1555) {
        packed = ((rgb >> 9) & 0x7c00ul) | ((rgb >> 6) & 0x03e0ul) |
                 ((rgb >> 3) & 0x001ful);
    } else if (clear->format == V9X_R3D_FORMAT_XRGB8888) {
        packed = clear->alpha != 0ul ? rgb : rgb & 0x00fffffful;
    } else {
        return 0;
    }
    if (request->rect_count == 0ul) {
        return v9x_hal_color_fill(v9x_r3d_context.target, 0l, 0l,
                                  (LONG)clear->width, (LONG)clear->height,
                                  packed);
    }
    for (index = 0ul; index < request->rect_count; ++index) {
        const V9X_R3D_ABI_RECT *rect = &request->rects[index];

        if (rect->right <= rect->left || rect->bottom <= rect->top) {
            continue;
        }
        if (!v9x_hal_color_fill(v9x_r3d_context.target, (LONG)rect->left,
                                (LONG)rect->top, (LONG)rect->right,
                                (LONG)rect->bottom, packed)) {
            return 0;
        }
    }
    return 1;
}

static DWORD v9x_r3d_clear_body(const V9X_R3D_ABI_CLEAR *request)
{
    const V9X_D3D_ENGINE_OPS *ops = v9x_r3d_engine();
    V9X_R3D_CLEAR clear;
    DWORD full_scale;
    DWORD result;

    if (ops == 0) {
        return V9X_R3D_RESULT_NOT_READY;
    }
    result = v9x_r3d_validate_clear(request, v9x_r3d_generation);
    if (result != V9X_R3D_RESULT_OK) {
        return result;
    }
    if (request->rect_count != 0ul &&
        IsBadReadPtr(request->rects,
                     request->rect_count * sizeof(V9X_R3D_ABI_RECT))) {
        return V9X_R3D_RESULT_INVALID;
    }
    result = v9x_r3d_bind(request->target.surface,
                          request->clear_depth != 0ul ? request->depth.surface
                                                      : 0);
    if (result != V9X_R3D_RESULT_OK) {
        return result;
    }
    result = v9x_r3d_validate_rects(request->rects, request->rect_count,
                                    v9x_r3d_context.width,
                                    v9x_r3d_context.height);
    if (result != V9X_R3D_RESULT_OK) {
        return result;
    }
    /* The CPU writes the colour into the linear target: an engine holding
     * a copy of it (the NV50's tiled shadow) gives its drawing back and
     * lets the copy go, or the next draw would go on over the stale copy
     * and the clear be lost. Before the drain, which then waits for that
     * copy-back too. */
    if (request->clear_color != 0ul && v9x_r3d_context.target != 0) {
        v9x_d3d_surface_written(v9x_r3d_context.target);
    }
    /* The CPU writes both surfaces; anything the engine still owes them has
     * to land first, or it would land on top of the clear. */
    result = v9x_r3d_drain();
    if (result != V9X_R3D_RESULT_OK) {
        return result;
    }
    clear.color = (void *)(v9x_hal->fb.linear_base +
                           v9x_r3d_context.target_offset);
    clear.color_pitch = v9x_r3d_context.pitch;
    clear.depth = v9x_r3d_context.zbuffer != 0
        ? (void *)(v9x_hal->fb.linear_base + v9x_r3d_context.depth_offset)
        : 0;
    clear.depth_pitch = v9x_r3d_context.depth_pitch;
    clear.width = v9x_r3d_context.width;
    clear.height = v9x_r3d_context.height;
    clear.format = v9x_r3d_context.target_format;
    clear.clear_color = request->clear_color;
    clear.clear_depth = request->clear_depth;
    clear.color_value = request->color_value;
    /* The interface's value is on the 24-bit full scale (ABI 6). Onto the
     * buffer's own: a 32-bit cell's at the engine's depth32_bits, high bits
     * replicated so FFFFFFh stays the far plane, a 16-bit buffer's by its
     * top 16 bits - as Clear2 scales its float. Then as the engine's buffer
     * holds it: halved on the SiS, whose Z test compares 15 bits
     * (v9x_d3d_depth_fill_value). */
    clear.depth_bytes = v9x_r3d_context.depth_bytes;
    /* ABI 10: a back buffer made A8R8G8B8 keeps the colour's alpha, as
     * its own channel under GL's mask. */
    clear.alpha = v9x_d3d_target_alpha(v9x_r3d_context.target) ? 1ul : 0ul;
    clear.write_alpha =
        (request->write_mask & V9X_R3D_ABI_WRITE_ALPHA) != 0ul ? 1ul : 0ul;
    full_scale = v9x_d3d_state_depth_rescale(
        request->depth_value, 24ul,
        clear.depth_bytes == 4ul ? v9x_d3d_depth32_bits() : 16ul);
    clear.depth_value = v9x_d3d_depth_fill_value(full_scale,
                                                 clear.depth_bytes);
    clear.write_red = (request->write_mask & V9X_R3D_ABI_WRITE_RED) != 0ul;
    clear.write_green = (request->write_mask & V9X_R3D_ABI_WRITE_GREEN) != 0ul;
    clear.write_blue = (request->write_mask & V9X_R3D_ABI_WRITE_BLUE) != 0ul;
    clear.write_depth = request->write_depth;
    clear.rects = (const V9X_R3D_CLEAR_RECT *)request->rects;
    clear.rect_count = request->rect_count;
    /* ABI 9: a depth surface with a stencil has its depth and stencil
     * written apart, each keeping the other's bits; the clear below then
     * does the colour alone. */
    if (v9x_r3d_context.stencil_bits != 0ul && clear.depth != 0) {
        DWORD mask = 0ul;
        DWORD depth_bits;
        DWORD stencil_bits;
        DWORD stencil_at;

        /* The parts where the engine keeps them (v9x_d3d_zs_layout). */
        v9x_d3d_zs_layout(&depth_bits, &stencil_bits, &stencil_at);
        if (clear.clear_depth != 0ul && clear.write_depth != 0ul) {
            mask |= depth_bits;
        }
        if (request->clear_stencil != 0ul) {
            mask |= (request->stencil_write_mask << stencil_at) &
                    stencil_bits;
        }
        if (mask != 0ul) {
            result = v9x_r3d_clear_stencil_cells(
                request, &clear,
                (clear.depth_value & depth_bits) |
                    ((request->stencil_value << stencil_at) & stencil_bits),
                mask);
            if (result != V9X_R3D_RESULT_OK) {
                return result;
            }
        }
        clear.clear_depth = 0ul;
    }
    if (clear.clear_color != 0ul &&
        v9x_r3d_clear_color_engine(request, &clear)) {
        clear.clear_color = 0ul;
    }
    if (clear.clear_depth != 0ul && clear.write_depth != 0ul &&
        v9x_d3d_depth_tiled()) {
        return v9x_r3d_clear_tiled_depth(request, &clear, full_scale);
    }
    return v9x_r3d_clear(&clear) ? V9X_R3D_RESULT_OK
                                 : V9X_R3D_RESULT_INVALID;
}

/*
 * Clear2, the DX6 clear (D3DHAL_CALLBACKS3), served beside DrawPrimitives2.
 *
 * Its doc says it is "no longer used for DirectX 7.0 and beyond", where the
 * clear moved into the DrawPrimitives2 stream - which makes it the DX6
 * driver's clear, and this driver claims the DX6 interface, not the DX7 one.
 * The Z part goes through the DDBLT_DEPTHFILL path (the engine's fill, as
 * the DX5 runtime's Blt does); the rest is done on the CPU through the same
 * r3d clear the render interface uses, on the context's own target and Z
 * surface, after the engine has drained so nothing it still owes lands on
 * top. Rectangles are clamped to the target;
 * one that clamps to nothing is skipped. A D24S8 surface's depth and
 * stencil are filled apart, each keeping the other (step 6 of
 * docs\plans\stencil-buffers.md).
 */
static V9X_R3D_CLEAR_RECT v9x_d3d_clear2_rects[64];

/* A float to the nearest long through the FPU's own store. The HAL links no
 * C runtime and Open Watcom lowers a float-to-integer cast to a __CHP call,
 * so the conversion is the instruction itself, as in src\opengl\gl_state.c. */
static long v9x_d3d_to_long(double value);
#pragma aux v9x_d3d_to_long = \
    "sub esp,4" \
    "fistp dword ptr [esp]" \
    "pop eax" \
    parm [8087] value [eax] modify exact [eax];

/*
 * A clear refused, counted and named in V9XD7.LOG: where (1 the arguments,
 * 2 the engine's depth, stencil or colour fill, 3 the engine would not
 * drain, 4 the CPU clear), the flags and the first rectangle, then the
 * target's and the depth surface's sizes. The counter alone cannot say
 * whether a rectangle did not fit its surface or the engine gave no room.
 * The first V9X_D3D_CLEAR2_LOG_MAX of a boot are written, outside the shared
 * allowance, which a benchmark spends before its later tests.
 */
#define V9X_D3D_CLEAR2_LOG_MAX 32ul
static DWORD v9x_d3d_clear2_logged;

static void v9x_d3d_clear2_note_refused(DWORD where,
                                        const V9X_D3D_CONTEXT *context,
                                        const V9X_D3DHAL_CLEAR2DATA *data)
{
    DWORD corner = 0ul;
    DWORD size = 0ul;
    DWORD depth_size = 0ul;

    ++v9x_hal->d3d_diagnostics.dp2_clear2_refused;
    if (v9x_d3d_clear2_logged >= V9X_D3D_CLEAR2_LOG_MAX) {
        return;
    }
    ++v9x_d3d_clear2_logged;
    if (where != 1ul && data->dwNumRects != 0ul) {
        corner = ((DWORD)data->lpRects[0].x2 << 16) |
                 ((DWORD)data->lpRects[0].y2 & 0xfffful);
    }
    if (context != 0) {
        size = ((DWORD)context->width << 16) |
               ((DWORD)context->height & 0xfffful);
        if (context->zbuffer != 0 && context->zbuffer->lpGbl != 0) {
            depth_size = ((DWORD)context->zbuffer->lpGbl->wWidth << 16) |
                         (DWORD)context->zbuffer->lpGbl->wHeight;
        }
    }
    v9x_d3d_ddi7_log_always("clear2-refused", where, data->dwFlags,
                            data->dwNumRects, corner);
    v9x_d3d_ddi7_log_always("clear2-refused-size", size, depth_size,
                            context != 0 ? context->depth_offset : 0ul,
                            context != 0 ? context->target_offset : 0ul);
}

/* The NVIDIA engines that draw in a tiled copy of the target clear it there,
 * behind the draws before (ddhal_internal.h). 0 for any other. */
static int v9x_d3d_tiled_colour_fill(const V9X_DD_SURFACE_LCL *surface,
                                     DWORD layout, LONG x1, LONG y1, LONG x2,
                                     LONG y2, DWORD pixel)
{
    const V9X_D3D_ENGINE_OPS *ops = v9x_d3d_engine();

    if (ops == &v9x_d3d_engine_ga102) {
        return v9x_d3d_ga102_colour_fill(surface, layout, x1, y1, x2, y2,
                                         pixel);
    }
    return ops == &v9x_d3d_engine_gf108 &&
           v9x_d3d_gf108_colour_fill(surface, layout, x1, y1, x2, y2, pixel);
}

DWORD __stdcall V9xD3dClear2(V9X_D3DHAL_CLEAR2DATA *data)
{
    V9X_FPU_AREA fpu;
    V9X_D3D_CONTEXT *context;
    V9X_R3D_CLEAR clear;
    DWORD done = 0ul;
    DWORD depth_full_scale = 0ul;
    int drained;
    int ok = 1;

    if (data == 0) {
        return V9X_DDHAL_DRIVER_HANDLED;
    }
    if (v9x_hal != 0) {
        ++v9x_hal->d3d_diagnostics.dp2_clear2_calls;
    }
    V9X_DP2_RING_EVENT(V9X_DP2R_CLEAR2, data->dwFlags, data->dwNumRects);
    /* Pending triangles land before the clear, not on top of it. */
    v9x_d3d_dp2_flush_pending();
    v9x_fpu_save(&fpu);
    context = v9x_d3d_context_from_handle(data->dwhContext);
    if (context == 0 || v9x_hal == 0 ||
        (data->dwNumRects != 0ul &&
         (data->lpRects == 0 ||
          IsBadReadPtr(data->lpRects,
                       data->dwNumRects * sizeof(V9X_D3DRECT))))) {
        if (v9x_hal != 0) {
            v9x_d3d_clear2_note_refused(1ul, 0, data);
        }
        data->ddrval = 0x80070057ul;
        v9x_fpu_restore(&fpu);
        return V9X_DDHAL_DRIVER_HANDLED;
    }
    v9x_d3d_drawlog_clear(context, data);

    clear.color = (void *)(v9x_hal->fb.linear_base + context->target_offset);
    clear.color_pitch = context->pitch;
    clear.depth = context->zbuffer != 0
        ? (void *)(v9x_hal->fb.linear_base + context->depth_offset) : 0;
    clear.depth_pitch = context->depth_pitch;
    clear.width = context->width;
    clear.height = context->height;
    clear.format = context->target_format;
    clear.clear_color = (data->dwFlags & V9X_D3DCLEAR_TARGET) != 0ul;
    clear.clear_depth = (data->dwFlags & V9X_D3DCLEAR_ZBUFFER) != 0ul &&
                        context->zbuffer != 0;
    /* An A8R8G8B8 target keeps the colour's alpha (framebuffer alpha). */
    clear.alpha = v9x_d3d_target_alpha(context->target) ? 1ul : 0ul;
    clear.write_alpha = 1ul;
    clear.color_value = clear.alpha != 0ul
                            ? data->dwFillColor
                            : data->dwFillColor & 0x00fffffful;
    {
        float depth = data->dvFillDepth;
        DWORD value;
        /* The full scale of the buffer's own cell: 24 bits for a 32-bit
         * one, widened to the engine's depth32_bits (all 32 on the
         * MGA-2164W), 16 otherwise. */
        int deep = context->depth_bytes == 4ul;

        clear.depth_bytes = context->depth_bytes;
        if (!(depth > 0.0f)) {
            value = 0ul;
        } else if (depth >= 1.0f) {
            value = deep ? 0x00fffffful : 0xfffful;
        } else {
            value = (DWORD)v9x_d3d_to_long(
                (double)depth * (deep ? 16777215.0 : 65535.0));
        }
        if (deep) {
            value = v9x_d3d_state_depth_widen(value, 24ul,
                                              v9x_d3d_depth32_bits());
        }
        clear.depth_value = v9x_d3d_depth_fill_value(value,
                                                     clear.depth_bytes);
        depth_full_scale = value;
    }

    /*
     * A D24S8 surface: depth, stencil or both through the same path, each
     * keeping the other's bits of the cell (docs\plans\stencil-buffers.md,
     * step 6). Never to the CPU clear below, which writes whole cells; a
     * rectangle the path refuses fails the clear. D3DCLEAR_STENCIL on any
     * other surface has nothing to clear and is ignored, as before.
     */
    if (context->stencil_bits != 0ul && context->zbuffer != 0 &&
        (clear.clear_depth ||
         (data->dwFlags & V9X_D3DCLEAR_STENCIL) != 0ul)) {
        DWORD write = (clear.clear_depth ? V9X_HAL_FILL_DEPTH : 0ul) |
                      ((data->dwFlags & V9X_D3DCLEAR_STENCIL) != 0ul
                           ? V9X_HAL_FILL_STENCIL : 0ul);
        DWORD r;

        for (r = 0ul; r < data->dwNumRects; ++r) {
            const V9X_D3DRECT *rect = &data->lpRects[r];
            LONG x1 = rect->x1 < 0 ? 0 : rect->x1;
            LONG y1 = rect->y1 < 0 ? 0 : rect->y1;
            LONG x2 = rect->x2 > (LONG)context->width ? (LONG)context->width
                                                      : rect->x2;
            LONG y2 = rect->y2 > (LONG)context->height
                          ? (LONG)context->height : rect->y2;

            if (x1 < x2 && y1 < y2 &&
                !v9x_hal_depth_stencil_fill(context->zbuffer, x1, y1, x2, y2,
                                            depth_full_scale,
                                            data->dwFillStencil, write)) {
                ok = 0;
            }
        }
        clear.clear_depth = 0;
    }
    /*
     * The Z part through the DDBLT_DEPTHFILL path, the engine's own fill,
     * which is how the DX5 runtime clears depth (a Blt). Queued behind
     * whatever the engine is still drawing, exactly as that Blt is, so it
     * needs no drain. Done on the CPU it cost the Rage XL ~25 ms a frame
     * of Half-Life (v9x_hal_depth_fill). A rectangle the path refuses
     * leaves the Z part to the CPU clear below, for every rectangle.
     */
    if (clear.clear_depth) {
        DWORD r;
        int filled = 1;

        for (r = 0ul; r < data->dwNumRects && filled; ++r) {
            const V9X_D3DRECT *rect = &data->lpRects[r];
            LONG x1 = rect->x1 < 0 ? 0 : rect->x1;
            LONG y1 = rect->y1 < 0 ? 0 : rect->y1;
            LONG x2 = rect->x2 > (LONG)context->width ? (LONG)context->width
                                                      : rect->x2;
            LONG y2 = rect->y2 > (LONG)context->height
                          ? (LONG)context->height : rect->y2;

            if (x1 < x2 && y1 < y2) {
                filled = v9x_hal_depth_fill(context->zbuffer, x1, y1, x2, y2,
                                            depth_full_scale);
            }
        }
        if (filled) {
            clear.clear_depth = 0;
            if (v9x_hal != 0) {
                ++v9x_hal->d3d_diagnostics.dp2_clear2_engine_depth;
            }
        }
    }
    /*
     * The colour part the same way, through DDBLT_COLORFILL on the render
     * target, the colour packed as the CPU clear packs it (r3d_clear.c).
     * Done only for a render target's own layouts; anything else, and any
     * rectangle the path refuses, is left to the CPU clear below.
     */
    if (clear.clear_color && context->target != 0 &&
        (context->target_format == V9X_D3D_TARGET_FORMAT_RGB565 ||
         context->target_format == V9X_D3D_TARGET_FORMAT_XRGB1555 ||
         context->target_format == V9X_D3D_TARGET_FORMAT_XRGB8888)) {
        DWORD rgb = clear.color_value;
        DWORD packed;
        DWORD r;
        int filled = 1;

        if (context->target_format == V9X_D3D_TARGET_FORMAT_RGB565) {
            packed = ((rgb >> 8) & 0xf800ul) | ((rgb >> 5) & 0x07e0ul) |
                     ((rgb >> 3) & 0x001ful);
        } else if (context->target_format ==
                   V9X_D3D_TARGET_FORMAT_XRGB1555) {
            packed = ((rgb >> 9) & 0x7c00ul) | ((rgb >> 6) & 0x03e0ul) |
                     ((rgb >> 3) & 0x001ful);
        } else {
            /* X8R8G8B8 is D3DCOLOR's own layout; the X byte is cleared,
             * an A8R8G8B8 target's alpha written. */
            packed = clear.alpha != 0ul ? rgb : rgb & 0x00fffffful;
        }

        for (r = 0ul; r < data->dwNumRects && filled; ++r) {
            const V9X_D3DRECT *rect = &data->lpRects[r];
            LONG x1 = rect->x1 < 0 ? 0 : rect->x1;
            LONG y1 = rect->y1 < 0 ? 0 : rect->y1;
            LONG x2 = rect->x2 > (LONG)context->width ? (LONG)context->width
                                                      : rect->x2;
            LONG y2 = rect->y2 > (LONG)context->height
                          ? (LONG)context->height : rect->y2;

            if (x1 < x2 && y1 < y2) {
                /* Haswell queues it on the render engine, behind the
                 * frame's draws, and into the target's tiled shadow; the
                 * RTX 3080 and the GT 630 into the tiled copy they draw
                 * in. */
                filled = (context->target_format !=
                              V9X_D3D_TARGET_FORMAT_XRGB1555 &&
                          v9x_d3d_tiled_colour_fill(
                              (const V9X_DD_SURFACE_LCL *)context->target,
                              context->target_format, x1, y1, x2, y2,
                              packed)) ||
                         (v9x_d3d_engine_gen7() &&
                          v9x_d3d_hsw_color_fill(
                              (const V9X_DD_SURFACE_LCL *)context->target,
                              context->target_format, x1, y1, x2, y2,
                              context->target_format ==
                                      V9X_D3D_TARGET_FORMAT_XRGB8888
                                  ? packed : (rgb | 0xff000000ul))) ||
                         v9x_hal_color_fill(context->target, x1, y1, x2, y2,
                                            packed);
            }
        }
        if (filled) {
            clear.clear_color = 0;
            if (v9x_hal != 0) {
                ++v9x_hal->d3d_diagnostics.dp2_clear2_engine_color;
            }
        }
    }
    /* A float target: the engine's draw of the clear colour (D3DCOLOR,
     * so 0-1, as Direct3D 9 clears one), or nothing - no CPU or blitter
     * fill writes its layout. */
    if (clear.clear_color && context->target != 0 &&
        V9X_D3D_TARGET_IS_FLOAT(context->target_format)) {
        DWORD r;
        int filled = 1;

        for (r = 0ul; r < data->dwNumRects && filled; ++r) {
            const V9X_D3DRECT *rect = &data->lpRects[r];
            LONG x1 = rect->x1 < 0 ? 0 : rect->x1;
            LONG y1 = rect->y1 < 0 ? 0 : rect->y1;
            LONG x2 = rect->x2 > (LONG)context->width ? (LONG)context->width
                                                      : rect->x2;
            LONG y2 = rect->y2 > (LONG)context->height
                          ? (LONG)context->height : rect->y2;

            if (x1 < x2 && y1 < y2) {
                filled = v9x_d3d_tiled_colour_fill(
                             (const V9X_DD_SURFACE_LCL *)context->target,
                             context->target_format, x1, y1, x2, y2,
                             clear.color_value) ||
                         (v9x_d3d_engine_gen7() &&
                          v9x_d3d_hsw_color_fill(
                              (const V9X_DD_SURFACE_LCL *)context->target,
                              context->target_format, x1, y1, x2, y2,
                              clear.color_value));
            }
        }
        if (!filled) {
            ok = 0;
        } else if (v9x_hal != 0) {
            ++v9x_hal->d3d_diagnostics.dp2_clear2_engine_color;
        }
        clear.clear_color = 0;
    }
    if (!clear.clear_color && !clear.clear_depth) {
        if (!ok) {
            v9x_d3d_clear2_note_refused(2ul, context, data);
        }
        data->ddrval = ok ? V9X_DD_OK : 0x80070057ul;
        v9x_fpu_restore(&fpu);
        return V9X_DDHAL_DRIVER_HANDLED;
    }

    /* The CPU part. Bounded: each call is itself a bounded wait, and BUSY
     * forever is an engine that will not drain, which must refuse the clear
     * rather than spin inside a callback that holds the Win16 lock. The
     * CPU writes the target's own pixels, so an engine drawing it into a
     * copy puts them back first and forgets the copy. */
    if (clear.clear_color && context->target != 0) {
        v9x_d3d_surface_access(context->target, 1);
    }
    {
        DWORD tries = 0ul;

        drained = v9x_render_drain(1);
        while (drained == V9X_RENDER_DRAIN_BUSY && ++tries < 64ul) {
            drained = v9x_render_drain(1);
        }
    }
    if (drained != V9X_RENDER_DRAIN_DONE) {
        v9x_d3d_clear2_note_refused(3ul, context, data);
        data->ddrval = 0x80070057ul;
        v9x_fpu_restore(&fpu);
        return V9X_DDHAL_DRIVER_HANDLED;
    }
    clear.write_red = 1ul;
    clear.write_green = 1ul;
    clear.write_blue = 1ul;
    clear.write_depth = 1ul;
    clear.rects = v9x_d3d_clear2_rects;

    while (done < data->dwNumRects) {
        DWORD count = 0ul;

        while (done < data->dwNumRects && count < 64ul) {
            const V9X_D3DRECT *r = &data->lpRects[done++];
            LONG x1 = r->x1 < 0 ? 0 : r->x1;
            LONG y1 = r->y1 < 0 ? 0 : r->y1;
            LONG x2 = r->x2 > (LONG)context->width ? (LONG)context->width
                                                   : r->x2;
            LONG y2 = r->y2 > (LONG)context->height ? (LONG)context->height
                                                    : r->y2;

            if (x1 < x2 && y1 < y2) {
                v9x_d3d_clear2_rects[count].left = (v9x_u32)x1;
                v9x_d3d_clear2_rects[count].top = (v9x_u32)y1;
                v9x_d3d_clear2_rects[count].right = (v9x_u32)x2;
                v9x_d3d_clear2_rects[count].bottom = (v9x_u32)y2;
                ++count;
            }
        }
        if (count != 0ul) {
            clear.rect_count = count;
            if (!v9x_r3d_clear(&clear)) {
                ok = 0;
            }
        }
    }
    if (!ok) {
        v9x_d3d_clear2_note_refused(4ul, context, data);
    }
    data->ddrval = ok ? V9X_DD_OK : 0x80070057ul;
    v9x_fpu_restore(&fpu);
    return V9X_DDHAL_DRIVER_HANDLED;
}

typedef char v9x_d3d_assert_r3d_abi_rect[
    (sizeof(V9X_R3D_ABI_RECT) == sizeof(V9X_R3D_CLEAR_RECT) &&
     offsetof(V9X_R3D_ABI_RECT, bottom) ==
         offsetof(V9X_R3D_CLEAR_RECT, bottom)) ? 1 : -1];

static DWORD v9x_r3d_describe_body(V9X_R3D_ABI_DESCRIBE *out)
{
    const V9X_D3D_ENGINE_OPS *ops = v9x_r3d_engine();
    const char *name = "Velocity9x";
    DWORD format = 0ul;
    DWORD index;

    if (ops == 0) {
        /* UNSUPPORTED when no mode or retry could change the answer, so
         * that Glide reports no board: Mortal Kombat 4 and Tarzan took the
         * board it offered on the RTX 3080 and never tried Direct3D
         * (docs\issues\2026-12-28-rtx3080-first-games-faults.md). */
        return v9x_d3d_engine() == &v9x_d3d_engine_ga102 ||
                       v9x_d3d_engine() == &v9x_d3d_engine_gf108
                   ? V9X_R3D_RESULT_UNSUPPORTED
                   : V9X_R3D_RESULT_NOT_READY;
    }
    out->abi_version = V9X_R3D_ABI_VERSION;
    out->generation = v9x_r3d_generation;
    out->engine = 0ul;
    if (ops == &v9x_d3d_engine_soft) {
        out->engine = V9X_R3D_ABI_ENGINE_SOFTWARE;
        name = "Velocity9x Software";
    } else if (ops == &v9x_d3d_engine_virge) {
        out->engine = V9X_R3D_ABI_ENGINE_VIRGE;
        name = "Velocity9x ViRGE";
    } else if (ops == &v9x_d3d_engine_i9xx) {
        out->engine = V9X_R3D_ABI_ENGINE_GEN3;
        /* The two Gen3 identity bits name the chip: the stacked mip layout
         * is the GMA 900's alone, and FW_BLC left unwritten is Pineview's
         * alone. Neither is the 945GSE. Pineview read "GMA 950" until
         * 2026-10-20 (V9XGLP on TOMMO33). */
        if ((v9x_hal->engine.engine_caps &
             V9X_DD_ENGINE_CAP_I9XX_MIP_STACKED) != 0ul) {
            name = "Velocity9x GMA 900";
        } else if ((v9x_hal->engine.engine_caps &
                    V9X_DD_ENGINE_CAP_I9XX_NO_FW_BLC) != 0ul) {
            name = "Velocity9x GMA 3150";
        } else {
            name = "Velocity9x GMA 950";
        }
    } else if (ops == &v9x_d3d_engine_mach64) {
        out->engine = V9X_R3D_ABI_ENGINE_MACH64;
        name = "Velocity9x Mach64";
    } else if (ops == &v9x_d3d_engine_rage2) {
        out->engine = V9X_R3D_ABI_ENGINE_RAGE2;
        name = "Velocity9x Rage IIC";
    } else if (ops == &v9x_d3d_engine_sis6326) {
        out->engine = V9X_R3D_ABI_ENGINE_SIS6326;
        name = "Velocity9x SiS 6326";
    } else if (ops == &v9x_d3d_engine_mga) {
        out->engine = V9X_R3D_ABI_ENGINE_MGA;
        name = "Velocity9x Millennium II";
    } else if (ops == &v9x_d3d_engine_mga16) {
        out->engine = V9X_R3D_ABI_ENGINE_MGA;
        name = "Velocity9x Mystique";
    } else if (ops == &v9x_d3d_engine_tdfx) {
        out->engine = V9X_R3D_ABI_ENGINE_TDFX;
        name = "Velocity9x VSA-100";
    } else if (ops == &v9x_d3d_engine_hsw || ops == &v9x_d3d_engine_hsw_ivb ||
               ops == &v9x_d3d_engine_hsw_snb) {
        out->engine = V9X_R3D_ABI_ENGINE_GEN75;
        /* The same engine on Ivy Bridge, named by its identity bit; it
         * read "HD 4600" until 2026-10-21 (V9XGLP on W9QI4E14). Sandy
         * Bridge carries that bit too, so its own is asked first. */
        if (ops == &v9x_d3d_engine_hsw_snb) {
            name = "Velocity9x HD 3000";
        } else if ((v9x_hal->engine.engine_caps &
                    V9X_DD_ENGINE_CAP_GEN7_IVB) != 0ul) {
            name = "Velocity9x HD 4000";
        } else {
            name = "Velocity9x HD 4600";
        }
    } else if (ops == &v9x_d3d_engine_g4) {
        out->engine = V9X_R3D_ABI_ENGINE_GEN4;
        /* The same engine on Ironlake; it read "GMA X3100" there until
         * 2026-10-22 (V9XGLP on W9QI2F4F). On the G45 and Q45 it is named
         * by their identity bit, which both stamp, so one name serves the
         * GMA X4500 and the GMA 4500. */
        if ((v9x_hal->engine.engine_caps &
             V9X_DD_ENGINE_CAP_I9XX_GEN5) != 0ul) {
            name = "Velocity9x HD Graphics (ILK)";
        } else if ((v9x_hal->engine.engine_caps &
                    V9X_DD_ENGINE_CAP_I9XX_G4X) != 0ul) {
            name = "Velocity9x GMA 4500";
        } else {
            name = "Velocity9x GMA X3100";
        }
    } else if (ops == &v9x_d3d_engine_r128) {
        out->engine = V9X_R3D_ABI_ENGINE_R128;
        name = "Velocity9x Rage 128";
    } else if (ops == &v9x_d3d_engine_eg ||
               ops == &v9x_d3d_engine_eg_trinity) {
        out->engine = V9X_R3D_ABI_ENGINE_EVERGREEN;
        /* The same engine on Caicos, named by its identity bit; it read
         * "HD 5450" there until 2026-11-01 (Quake 3 on M-D7TFW4). */
        if ((v9x_hal->engine.engine_caps &
             V9X_DD_ENGINE_CAP_EG_CAICOS) != 0ul) {
            name = "Velocity9x Radeon HD 7470";
        } else if ((v9x_hal->engine.engine_caps &
                    V9X_DD_ENGINE_CAP_EG_JUNIPER) != 0ul) {
            name = "Velocity9x Radeon HD 5770";
        } else if ((v9x_hal->engine.engine_caps &
                    V9X_DD_ENGINE_CAP_EG_REDWOOD) != 0ul) {
            name = "Velocity9x Radeon HD 5570";
        } else if ((v9x_hal->engine.engine_caps &
                    V9X_DD_ENGINE_CAP_EG_TRINITY) != 0ul) {
            name = "Velocity9x Radeon HD 7660D";
        } else if (v9x_hal->engine.pci_device ==
                   (DWORD)V9X_PCI_DEVICE_TURKS_675D) {
            /* Turks carries no identity bit; its PCI id names it. */
            name = "Velocity9x Radeon HD 7570";
        } else if (v9x_hal->engine.pci_device ==
                   (DWORD)V9X_PCI_DEVICE_PALM_9804) {
            name = "Velocity9x Radeon HD 6250";
        } else {
            name = "Velocity9x Radeon HD 5450";
        }
    } else if (ops == &v9x_d3d_engine_vi ||
               ops == &v9x_d3d_engine_vi_carrizo ||
               ops == &v9x_d3d_engine_vi_oland) {
        out->engine = V9X_R3D_ABI_ENGINE_VI;
        /* The same engine on Mullins, named by its identity bit; it read
         * "R7E" there until 2026-11-08 (V9XGLP on M-JJN1ZZ). */
        if ((v9x_hal->engine.engine_caps &
             V9X_DD_ENGINE_CAP_VI_MULLINS) != 0ul) {
            name = "Velocity9x Radeon R3E";
        } else if ((v9x_hal->engine.engine_caps &
                    V9X_DD_ENGINE_CAP_VI_OLAND) != 0ul) {
            name = "Velocity9x Radeon Oland";
        } else {
            name = "Velocity9x Radeon R7E";
        }
    } else if (ops == &v9x_d3d_engine_vi_gfx9) {
        /* The Cezanne's: the VI engine's builders in their GFX9 mode
         * (d3d_vi.c). Left out of this list it was engine 0 with no
         * surface textures, and V9XGLIDP's five texture checks read 0000
         * (1.10.0 release checks, M-VEYK4N boot 271). */
        out->engine = V9X_R3D_ABI_ENGINE_VI;
        name = "Velocity9x Radeon Cezanne";
    } else if (ops == &v9x_d3d_engine_rs690 ||
               ops == &v9x_d3d_engine_rs690_x600) {
        out->engine = V9X_R3D_ABI_ENGINE_RS690;
        /* The same engine on the X1300 (ATI_RV515, its state built by
         * rv515_3d.c), named by its engine type. */
        if (v9x_hal->engine.engine_type == V9X_DD_ENGINE_TYPE_ATI_RV515) {
            name = "Velocity9x Radeon X1300";
        } else if (v9x_hal->engine.engine_type ==
                   V9X_DD_ENGINE_TYPE_ATI_RV380) {
            name = "Velocity9x Radeon X600";
        } else {
            name = "Velocity9x Radeon X1200";
        }
    } else if (ops == &v9x_d3d_engine_rv280) {
        out->engine = V9X_R3D_ABI_ENGINE_RV280;
        name = "Velocity9x Radeon 9250";
    } else if (ops == &v9x_d3d_engine_nv3) {
        out->engine = V9X_R3D_ABI_ENGINE_NV3;
        name = "Velocity9x RIVA 128";
    } else if (ops == &v9x_d3d_engine_r6) {
        out->engine = V9X_R3D_ABI_ENGINE_R600;
        /* The same engine on the RV610, named by its identity bit; it read
         * "HD 2600 XT" there on its first boot (V9XGLP on M-NZHWBR,
         * 2026-11-15). */
        if (v9x_hal->engine.pci_device ==
            (DWORD)V9X_PCI_DEVICE_RS880M_9712) {
            /* It carries the RV610's bit too; its PCI id names it. */
            name = "Velocity9x Radeon HD 4200";
        } else if (v9x_hal->engine.pci_device ==
                   (DWORD)V9X_PCI_DEVICE_RV730_9490) {
            name = "Velocity9x Radeon HD 4670";
        } else if (v9x_hal->engine.pci_device ==
                   (DWORD)V9X_PCI_DEVICE_M92_9553) {
            name = "Velocity9x Mobility HD 4570";
        } else if ((v9x_hal->engine.engine_caps &
                    V9X_DD_ENGINE_CAP_R6_RV610) != 0ul) {
            name = "Velocity9x Radeon HD 2400 Pro";
        } else {
            name = "Velocity9x Radeon HD 2600 XT";
        }
    } else if (ops == &v9x_d3d_engine_nv50) {
        out->engine = V9X_R3D_ABI_ENGINE_NV50;
        /* The G96 and the G92 share the engine and carry no identity bit;
         * their PCI ids name them. */
        if (v9x_hal->engine.pci_device ==
            (DWORD)V9X_PCI_DEVICE_G96_GEFORCE9500GT) {
            name = "Velocity9x GeForce 9500 GT";
        } else if (v9x_hal->engine.pci_device ==
                   (DWORD)V9X_PCI_DEVICE_G92_GEFORCEGTS250) {
            name = "Velocity9x GeForce GTS 250";
        } else if (V9X_NVIDIA_IS_G92(v9x_hal->engine.pci_device)) {
            name = "Velocity9x GeForce 9800 GT";
        } else {
            name = "Velocity9x GeForce 210";
        }
    } else if (ops == &v9x_d3d_engine_nv34) {
        /* No hw_texture branch below: the render interface's draws are
         * refused (d3d_nv34_map.c) and drawn by its CPU fallback. */
        out->engine = V9X_R3D_ABI_ENGINE_NV34;
        name = "Velocity9x GeForce FX 5200";
    } else if (ops == &v9x_d3d_engine_svga) {
        out->engine = V9X_R3D_ABI_ENGINE_SVGA3D;
        name = "Velocity9x VMware SVGA3D";
    } else if (ops == &v9x_d3d_engine_ga102) {
        /* Not reached while v9x_r3d_engine refuses it: named for the day it
         * is not. No hw_texture branch below. */
        out->engine = V9X_R3D_ABI_ENGINE_GA102;
        name = "Velocity9x GeForce RTX 3080";
    }
    /* The desktop's layout, when an engine can write it: the S3D writes
     * 1555 into any 16-bit target, so on a 565 desktop the ViRGE offers
     * none (docs\decisions\2026-09-26-phase05-mixed-engine-ordering-and-
     * virge-colour-mismatch.md). The Rage IIC writes either
     * (rage2_draw.c's policy, docs\plans\ati-555-desktop.md). */
    out->target_formats = 0ul;
    if (v9x_d3d_target_format_of(&v9x_hal->info.vmiData.ddpfDisplay,
                                 &format) &&
        v9x_d3d_engine_renders(ops->limits, format) &&
        !(ops == &v9x_d3d_engine_virge &&
          format != V9X_D3D_TARGET_FORMAT_XRGB1555)) {
        out->target_formats = 1ul << format;
    }
    out->texture_formats = (1ul << V9X_R3D_ABI_FORMAT_RGB565) |
                           (1ul << V9X_R3D_ABI_FORMAT_ARGB1555) |
                           (1ul << V9X_R3D_ABI_FORMAT_ARGB4444);
    out->texture_size_max = v9x_r3d_texture_size_max(ops);
    out->batch_max = V9X_R3D_ABI_BATCH_MAX;
    out->texture_units = v9x_r3d_texture_units(ops);
    /* Surface textures, where the engine samples them for the interface:
     * Gen3's bind takes powers of two within its limits, square or not
     * (v9x_d3d_i9xx_texture_shape); the ViRGE's takes a square power of
     * two, 4 to 512, in ARGB1555 or ARGB4444 only - the S3D samples no
     * 565, so its formats say so and the ICD stores RGB images as 1555
     * with alpha one (v9x_d3d_virge_texture_bindable). The Mach64 takes
     * what its policy accepts: power-of-two edges, 8 to 256 each, square or
     * not (2026-10-01), in all three formats, placed by the HAL
     * (v9x_d3d_mach64_create_surface); the ICD squares only an edge under
     * 8. The software engine reads CPU
     * levels. */
    out->hw_texture_size_max = 0ul;
    out->hw_texture_shape = 0ul;
    out->hw_texture_size_min = 1ul;
    if (ops == &v9x_d3d_engine_i9xx) {
        out->hw_texture_size_max = ops->limits->texture_size_max;
        out->hw_texture_shape = V9X_R3D_ABI_HWTEX_POW2;
    } else if (ops == &v9x_d3d_engine_virge) {
        out->texture_formats = (1ul << V9X_R3D_ABI_FORMAT_ARGB1555) |
                               (1ul << V9X_R3D_ABI_FORMAT_ARGB4444);
        out->hw_texture_size_max = ops->limits->texture_size_max;
        out->hw_texture_shape = V9X_R3D_ABI_HWTEX_SQUARE |
                                V9X_R3D_ABI_HWTEX_POW2;
    } else if (ops == &v9x_d3d_engine_mach64 ||
               ops == &v9x_d3d_engine_rage2) {
        /* The Rage IIC's as the Mach64's: powers of two, 8 to 256, square
         * or not (measured, Phase 4 T10/T14), all three formats, placed by
         * v9x_d3d_rage2_create_surface at pitch = width. */
        out->hw_texture_size_max = ops->limits->texture_size_max;
        out->hw_texture_size_min = ops->limits->texture_size_min;
        out->hw_texture_shape = V9X_R3D_ABI_HWTEX_POW2;
    } else if (ops == &v9x_d3d_engine_sis6326) {
        /* The SiS samples what its Direct3D path does: power-of-two edges,
         * 1 to 512, square or not, all three formats, placed by
         * v9x_d3d_sis_create_surface (docs\decisions\2026-10-05-sis6326-
         * 3d-textures.md). It has no software fallback, so a texture
         * the ICD keeps on the CPU is not drawn. */
        out->hw_texture_size_max = ops->limits->texture_size_max;
        out->hw_texture_size_min = ops->limits->texture_size_min;
        out->hw_texture_shape = V9X_R3D_ABI_HWTEX_POW2;
    } else if (ops == &v9x_d3d_engine_mga ||
               ops == &v9x_d3d_engine_mga16) {
        /* The 2164W's and the Mystique's: power-of-two edges, 1 to 256,
         * 565 and 1555, placed by v9x_d3d_mga_create_surface at a
         * power-of-two row (docs\decisions\2026-10-10-mga2164w-textures.md,
         * 2026-10-19-mystique-texture-interface.md). No 4444: TW12 drew
         * garbage on both, and every 4444 surface Half-Life OpenGL made was
         * refused at draw and sent again from the CPU (A8U4I5 boot 497).
         * Not offered, a 4444 texture goes to the fallback the first
         * time. */
        out->texture_formats = (1ul << V9X_R3D_ABI_FORMAT_RGB565) |
                               (1ul << V9X_R3D_ABI_FORMAT_ARGB1555);
        out->hw_texture_size_max = ops->limits->texture_size_max;
        out->hw_texture_size_min = ops->limits->texture_size_min;
        out->hw_texture_shape = V9X_R3D_ABI_HWTEX_POW2;
    } else if (ops == &v9x_d3d_engine_tdfx) {
        /* The VSA-100's: power-of-two edges, 1 to 256, all three formats,
         * placed by v9x_d3d_tdfx_create_surface. Rectangles to 8:1 only
         * (tLOD's aspect field); the shape flags cannot say so, and a
         * longer one is refused at draw (docs\decisions\2026-10-13-
         * voodoo4-mipmaps-and-direct3d-pixel-centres.md). */
        out->hw_texture_size_max = ops->limits->texture_size_max;
        out->hw_texture_size_min = ops->limits->texture_size_min;
        out->hw_texture_shape = V9X_R3D_ABI_HWTEX_POW2;
    } else if (ops == &v9x_d3d_engine_hsw || ops == &v9x_d3d_engine_hsw_ivb ||
               ops == &v9x_d3d_engine_hsw_snb) {
        /* Haswell samples DirectDraw's video-memory textures in all three
         * formats, 1 to 2048 (V9XDDP's texture checks, F2a). Powers of two
         * until a non-power-of-two edge is measured: Vol 2d allows one on a
         * linear 2D surface, which is a claim, not a measurement. CPU
         * levels are refused (d3d_hsw_map.c), so this is the path that
         * draws. */
        out->hw_texture_size_max = ops->limits->texture_size_max;
        out->hw_texture_size_min = ops->limits->texture_size_min;
        out->hw_texture_shape = V9X_R3D_ABI_HWTEX_POW2;
    } else if (ops == &v9x_d3d_engine_g4) {
        /* The GM965's Gen4 engine, on Haswell's terms: it shares the
         * mapping (d3d_hsw_map.c), refuses CPU levels the same way, and
         * samples video-memory textures in all three formats (V9XDDP's
         * TexM checks, TOMMOHP boot 12). */
        out->hw_texture_size_max = ops->limits->texture_size_max;
        out->hw_texture_size_min = ops->limits->texture_size_min;
        out->hw_texture_shape = V9X_R3D_ABI_HWTEX_POW2;
    } else if (ops == &v9x_d3d_engine_r128) {
        /* The Rage 128's: power-of-two edges, 1 to 1024, square or not,
         * all three formats, placed by v9x_d3d_r128_create_surface with
         * packed rows. Without this branch the ICD kept every texture on
         * the CPU, the engine refused every textured batch, and Half-Life
         * OpenGL ran at 0.75 fps in the software engine (A8U4I5, boot
         * 534). */
        out->hw_texture_size_max = ops->limits->texture_size_max;
        out->hw_texture_size_min = ops->limits->texture_size_min;
        out->hw_texture_shape = V9X_R3D_ABI_HWTEX_POW2;
    } else if (ops == &v9x_d3d_engine_eg ||
               ops == &v9x_d3d_engine_eg_trinity) {
        /* The HD 5450's: video-memory textures in all three formats, 1 to
         * 2048, placed by v9x_d3d_eg_create_surface with 64-byte rows
         * (V9XDDP's TexM checks, M-BXMFA8 boot 26). CPU levels are refused
         * (d3d_eg_map.c), as on the Rage 128. */
        out->hw_texture_size_max = ops->limits->texture_size_max;
        out->hw_texture_size_min = ops->limits->texture_size_min;
        out->hw_texture_shape = V9X_R3D_ABI_HWTEX_POW2;
    } else if (ops == &v9x_d3d_engine_vi ||
               ops == &v9x_d3d_engine_vi_carrizo ||
               ops == &v9x_d3d_engine_vi_oland) {
        /* The R7E's, on Cedar's terms: video-memory textures in all three
         * formats, placed by v9x_d3d_vi_create_surface with 64-byte rows
         * (V9XDDP's texture checks, M-XP7053 boot 34). CPU levels are
         * refused (d3d_vi_map.c). */
        out->hw_texture_size_max = ops->limits->texture_size_max;
        out->hw_texture_size_min = ops->limits->texture_size_min;
        out->hw_texture_shape = V9X_R3D_ABI_HWTEX_POW2;
    } else if (ops == &v9x_d3d_engine_vi_gfx9) {
        /* The Cezanne's, as the R7E's but placed with 256-byte rows
         * (v9x_d3d_vi_gfx9_linear_chain), the layout its Direct3D
         * textures pass V9XD32 with. CPU levels are refused
         * (d3d_vi_map.c) and there is no fallback, so without this branch
         * Glide kept every texture on the CPU and no textured draw was
         * drawn (docs\issues\2026-12-21-cezanne-glide-textures-black.md). */
        out->hw_texture_size_max = ops->limits->texture_size_max;
        out->hw_texture_size_min = ops->limits->texture_size_min;
        out->hw_texture_shape = V9X_R3D_ABI_HWTEX_POW2;
    } else if (ops == &v9x_d3d_engine_rs690 ||
               ops == &v9x_d3d_engine_rs690_x600) {
        /* The X1200's: power-of-two edges, 1 to 2048, all three formats,
         * placed by v9x_d3d_rs690_create_surface with 64-byte rows (the
         * V9XRS3D texture probes, docs\decisions\2026-11-05-rs690-texture-
         * probe.md). CPU levels are refused (d3d_rs690_map.c) and there is
         * no fallback, so without this branch the ICD and Glide kept every
         * texture on the CPU and no textured draw was drawn (V9XGLIDP's
         * five texture checks, M-GB8KRE boot 87). */
        out->hw_texture_size_max = ops->limits->texture_size_max;
        out->hw_texture_size_min = ops->limits->texture_size_min;
        out->hw_texture_shape = V9X_R3D_ABI_HWTEX_POW2;
    } else if (ops == &v9x_d3d_engine_rv280) {
        /* The Radeon 9250's, on the X1200's terms: power-of-two edges, 1
         * to 2048, the five formats, placed by v9x_d3d_rv280_create_surface
         * with 32-byte rows. CPU levels are refused (d3d_rv280_map.c) and
         * the tiled Z rules out a software fallback, so without this branch
         * no textured interface draw would be drawn. */
        out->hw_texture_size_max = ops->limits->texture_size_max;
        out->hw_texture_size_min = ops->limits->texture_size_min;
        out->hw_texture_shape = V9X_R3D_ABI_HWTEX_POW2;
    } else if (ops == &v9x_d3d_engine_svga) {
        /* VMware's: video-memory textures where DirectDraw put them, 1 to
         * 2048, copied to the host by d3d_svga.c (V9XD32's and V9XDDP's
         * texture checks, boot 34). CPU levels are refused
         * (d3d_svga_map.c) and the Z buffer being the host's rules out a
         * software fallback, so this is the path that draws. Powers of two
         * until another shape is measured. */
        out->hw_texture_size_max = ops->limits->texture_size_max;
        out->hw_texture_size_min = ops->limits->texture_size_min;
        out->hw_texture_shape = V9X_R3D_ABI_HWTEX_POW2;
    } else if (ops == &v9x_d3d_engine_nv3) {
        /* The RIVA 128's: power-of-two edges, 1 to 256, square or not, all
         * three formats, placed by v9x_d3d_nv3_create_surface with a
         * swizzled square copy. CPU levels are refused (d3d_nv3.c) and
         * there is no fallback, so without this branch the ICD and Glide
         * would keep every texture on the CPU and no textured draw would
         * be drawn, as on the RS690 before 99c78398. */
        out->hw_texture_size_max = ops->limits->texture_size_max;
        out->hw_texture_size_min = ops->limits->texture_size_min;
        out->hw_texture_shape = V9X_R3D_ABI_HWTEX_POW2;
    } else if (ops == &v9x_d3d_engine_r6) {
        /* The HD 2600 XT's, on Cedar's terms: video-memory textures, 1 to
         * 2048, placed by v9x_d3d_r6_create_surface at the linear-aligned
         * pitch (V9XD32's texture checks, M-NZHWBR boots 8-17). CPU levels
         * are refused (d3d_r6_map.c) and there is no fallback. */
        out->hw_texture_size_max = ops->limits->texture_size_max;
        out->hw_texture_size_min = ops->limits->texture_size_min;
        out->hw_texture_shape = V9X_R3D_ABI_HWTEX_POW2;
    } else if (ops == &v9x_d3d_engine_nv50) {
        /* The GeForce 210's: video-memory textures, 1 to 2048, all three
         * formats, placed by v9x_d3d_nv50_create_surface with 64-byte
         * rows on 256-byte bases (V9XD32's texture checks, W9QI0DAD).
         * CPU levels are refused (d3d_nv50_map.c) and there is no
         * fallback: without this branch the ICD kept every texture on the
         * CPU, the engine refused every textured draw, and Quake 3 and
         * Quake II drew a black window (M-BXMFA8, 2026-11-15). Powers of
         * two until another shape is measured. */
        out->hw_texture_size_max = ops->limits->texture_size_max;
        out->hw_texture_size_min = ops->limits->texture_size_min;
        out->hw_texture_shape = V9X_R3D_ABI_HWTEX_POW2;
    }
    for (index = 0ul; index + 1ul < sizeof(out->renderer) &&
                      name[index] != '\0'; ++index) {
        out->renderer[index] = name[index];
    }
    while (index < sizeof(out->renderer)) {
        out->renderer[index++] = '\0';
    }
    /* A 32-bit depth cell where the engine binds one and DirectDraw will
     * make one: the published Z depths, which on the MGA name 32 only for
     * the 2164W's MGA_DEPTH32. Nothing without a target format. */
    out->depth32_bits = 0ul;
    if (out->target_formats != 0ul &&
        (v9x_hal->d3d_global.hwCaps.dwDeviceZBufferBitDepth &
         V9X_DDBD_32) != 0ul) {
        out->depth32_bits = ops->limits->depth32_bits;
    }
    /* ABI 7: draw_tnl is worth calling only where the engine has a vertex
     * stage it drives on this chip (docs\plans\hardware-tnl.md). */
    out->tnl = ops->draw_tnl != 0 && ops->tnl_available != 0 &&
               ops->tnl_available() ? 1ul : 0ul;
    /* ABI 9: the stencil in that 32-bit cell, where there is one. */
    out->stencil_bits = out->depth32_bits != 0ul
                            ? ops->limits->stencil_bits : 0ul;
    /* ABI 10: destination alpha on the 32 bpp desktop, where the engine
     * keeps an A8R8G8B8 target's alpha and honours a masked alpha channel
     * (DirectX 9's colour-write disables, V9X_D3D_DX9_BLEND). */
    out->alpha_targets =
        (out->target_formats & (1ul << V9X_R3D_ABI_FORMAT_XRGB8888)) != 0ul &&
        ops->limits->alpha_targets != 0ul &&
        (ops->limits->dx9_features & V9X_D3D_DX9_BLEND) != 0ul ? 1ul : 0ul;
    /* ABI 11: the shader draw, where there is a target to draw into. */
    out->shader_stages =
        out->target_formats != 0ul ? v9x_r3d_shader_stages(ops) : 0ul;
    return V9X_R3D_RESULT_OK;
}

/*
 * The five entries. Each takes the Win16 mutex for the whole call - the
 * ICD is not DirectDraw, so nobody has taken it on the HAL's behalf - and
 * never calls USER, GDI or DirectDraw while holding it. The only waits under
 * it are the shared drain's, bounded by the engines' own timeouts.
 */
static v9x_u32 V9X_R3D_CALL v9x_r3d_entry_describe(V9X_R3D_ABI_DESCRIBE *out)
{
    DWORD result;

    if (out == 0 || IsBadWritePtr(out, sizeof(v9x_u32))) {
        return V9X_R3D_RESULT_INVALID;
    }
    if (out->struct_bytes != (v9x_u32)sizeof(V9X_R3D_ABI_DESCRIBE)) {
        return V9X_R3D_RESULT_ABI;
    }
    if (IsBadWritePtr(out, sizeof(V9X_R3D_ABI_DESCRIBE))) {
        return V9X_R3D_RESULT_INVALID;
    }
    if (!v9x_win16_enter()) {
        return V9X_R3D_RESULT_NOT_READY;
    }
    v9x_d3d_note_process(V9X_DIAG_PROCESS_GL);
    result = v9x_r3d_describe_body(out);
    v9x_win16_leave();
    return result;
}

static v9x_u32 V9X_R3D_CALL v9x_r3d_entry_draw(const V9X_R3D_ABI_DRAW *draw,
                                               V9X_R3D_ABI_OUTCOME *outcome)
{
    V9X_FPU_AREA fpu;
    DWORD result;
    DWORD started = V9X_TIME_BEGIN();

    if (outcome == 0 || IsBadWritePtr(outcome, sizeof(*outcome))) {
        return V9X_R3D_RESULT_INVALID;
    }
    outcome->submitted = 0ul;
    if (draw == 0 || IsBadReadPtr(draw, sizeof(v9x_u32))) {
        outcome->result = V9X_R3D_RESULT_INVALID;
        return outcome->result;
    }
    if (draw->struct_bytes == (v9x_u32)sizeof(V9X_R3D_ABI_DRAW) &&
        IsBadReadPtr(draw, sizeof(V9X_R3D_ABI_DRAW))) {
        outcome->result = V9X_R3D_RESULT_INVALID;
        return outcome->result;
    }
    if (!v9x_win16_enter()) {
        outcome->result = V9X_R3D_RESULT_NOT_READY;
        return outcome->result;
    }
    /*
     * The application's FPU state saved, and the FPU reinitialised, as at
     * every Direct3D entry: fnsave leaves it at its default precision and
     * rounding. Without it an engine's floating-point setup ran under the
     * caller's control word - Quake 2's 24-bit precision - and on the Rage
     * IIC, whose triangle setup is double arithmetic, 68,270 of Quake 2's
     * pieces failed the texture fit (A8U4I5 boot 147) that the same inputs
     * pass on the host.
     */
    v9x_fpu_save(&fpu);
    v9x_d3d_dp2_flush_pending();
    result = v9x_r3d_draw_body(draw, outcome);
    v9x_fpu_restore(&fpu);
    v9x_win16_leave();
    if (V9X_TIME_ENABLED()) {
        DWORD delta = v9x_rdtsc_low() - started;
        DWORD *pair = v9x_hal->d3d_diagnostics.r3d_draw_cycles;

        pair[0] += delta;
        if (pair[0] < delta) {
            ++pair[1];
        }
        ++v9x_hal->d3d_diagnostics.r3d_draw_calls;
    }
    outcome->result = result;
    return result;
}

/* ABI 7, under the same mutex and FPU discipline as draw. */
static v9x_u32 V9X_R3D_CALL v9x_r3d_entry_draw_tnl(
    const V9X_R3D_ABI_TNL_DRAW *draw, V9X_R3D_ABI_OUTCOME *outcome)
{
    V9X_FPU_AREA fpu;
    DWORD result;

    if (outcome == 0 || IsBadWritePtr(outcome, sizeof(*outcome))) {
        return V9X_R3D_RESULT_INVALID;
    }
    outcome->submitted = 0ul;
    if (draw == 0 || IsBadReadPtr(draw, sizeof(v9x_u32))) {
        outcome->result = V9X_R3D_RESULT_INVALID;
        return outcome->result;
    }
    if (draw->struct_bytes == (v9x_u32)sizeof(V9X_R3D_ABI_TNL_DRAW) &&
        IsBadReadPtr(draw, sizeof(V9X_R3D_ABI_TNL_DRAW))) {
        outcome->result = V9X_R3D_RESULT_INVALID;
        return outcome->result;
    }
    if (!v9x_win16_enter()) {
        outcome->result = V9X_R3D_RESULT_NOT_READY;
        return outcome->result;
    }
    v9x_fpu_save(&fpu);
    v9x_d3d_dp2_flush_pending();
    result = v9x_r3d_draw_tnl_body(draw, outcome);
    v9x_fpu_restore(&fpu);
    v9x_win16_leave();
    outcome->result = result;
    return result;
}

/* ABI 11, under the same mutex and FPU discipline as draw. */
static v9x_u32 V9X_R3D_CALL v9x_r3d_entry_draw_shader(
    const V9X_R3D_ABI_SHADER_DRAW *draw, V9X_R3D_ABI_OUTCOME *outcome)
{
    V9X_FPU_AREA fpu;
    DWORD result;

    if (outcome == 0 || IsBadWritePtr(outcome, sizeof(*outcome))) {
        return V9X_R3D_RESULT_INVALID;
    }
    outcome->submitted = 0ul;
    if (draw == 0 || IsBadReadPtr(draw, sizeof(v9x_u32))) {
        outcome->result = V9X_R3D_RESULT_INVALID;
        return outcome->result;
    }
    if (draw->struct_bytes == (v9x_u32)sizeof(V9X_R3D_ABI_SHADER_DRAW) &&
        IsBadReadPtr(draw, sizeof(V9X_R3D_ABI_SHADER_DRAW))) {
        outcome->result = V9X_R3D_RESULT_INVALID;
        return outcome->result;
    }
    if (!v9x_win16_enter()) {
        outcome->result = V9X_R3D_RESULT_NOT_READY;
        return outcome->result;
    }
    v9x_fpu_save(&fpu);
    v9x_d3d_dp2_flush_pending();
    result = v9x_r3d_draw_shader_body(draw, outcome);
    v9x_fpu_restore(&fpu);
    v9x_win16_leave();
    outcome->result = result;
    return result;
}

static v9x_u32 V9X_R3D_CALL v9x_r3d_entry_clear(const V9X_R3D_ABI_CLEAR *clear)
{
    DWORD result;

    if (clear == 0 || IsBadReadPtr(clear, sizeof(v9x_u32))) {
        return V9X_R3D_RESULT_INVALID;
    }
    if (clear->struct_bytes == (v9x_u32)sizeof(V9X_R3D_ABI_CLEAR) &&
        IsBadReadPtr(clear, sizeof(V9X_R3D_ABI_CLEAR))) {
        return V9X_R3D_RESULT_INVALID;
    }
    if (!v9x_win16_enter()) {
        return V9X_R3D_RESULT_NOT_READY;
    }
    v9x_d3d_dp2_flush_pending();
    result = v9x_r3d_clear_body(clear);
    v9x_win16_leave();
    return result;
}

/* Every engine submits each batch before its draw returns, so there is
 * nothing pending to push; flush answers only whether the session holds. */
static v9x_u32 V9X_R3D_CALL v9x_r3d_entry_flush(v9x_u32 generation)
{
    DWORD result;

    if (!v9x_win16_enter()) {
        return V9X_R3D_RESULT_NOT_READY;
    }
    if (v9x_r3d_engine() == 0) {
        result = V9X_R3D_RESULT_NOT_READY;
    } else if (generation != v9x_r3d_generation) {
        result = V9X_R3D_RESULT_STALE;
    } else {
        result = V9X_R3D_RESULT_OK;
    }
    v9x_win16_leave();
    return result;
}

static v9x_u32 V9X_R3D_CALL v9x_r3d_entry_finish(v9x_u32 generation)
{
    DWORD result;

    if (!v9x_win16_enter()) {
        return V9X_R3D_RESULT_NOT_READY;
    }
    if (v9x_r3d_engine() == 0) {
        result = V9X_R3D_RESULT_NOT_READY;
    } else if (generation != v9x_r3d_generation) {
        result = V9X_R3D_RESULT_STALE;
    } else {
        result = v9x_r3d_drain();
    }
    v9x_win16_leave();
    return result;
}

static void *V9X_R3D_CALL v9x_r3d_entry_storage_alloc(v9x_u32 bytes)
{
    void *storage;

    /* The table of processes is the HAL's one instance's. */
    if (!v9x_win16_enter()) {
        return 0;
    }
    storage = v9x_soft_rows_storage_alloc(bytes);
    v9x_win16_leave();
    return storage;
}

/* Without the mutex, which may be refused, and then nobody could say whose the
 * storage is: this reads and writes the calling process's own entry alone. */
static v9x_u32 V9X_R3D_CALL v9x_r3d_entry_storage_free(void *storage)
{
    return v9x_soft_rows_storage_free(storage) ? 1ul : 0ul;
}

static const V9X_R3D_INTERFACE v9x_r3d_interface = {
    V9X_R3D_ABI_VERSION,
    sizeof(V9X_R3D_INTERFACE),
    v9x_r3d_entry_describe,
    v9x_r3d_entry_draw,
    v9x_r3d_entry_clear,
    v9x_r3d_entry_flush,
    v9x_r3d_entry_finish,
    v9x_r3d_entry_draw_tnl,
    v9x_r3d_entry_draw_shader,
    v9x_r3d_entry_storage_alloc,
    v9x_r3d_entry_storage_free
};

/* The export (build-ddraw-hal-dll.ps1 names it). Exact negotiation: the
 * ICD gets this build's table only when it was built against this header. */
const V9X_R3D_INTERFACE * __stdcall V9xRenderInterface(v9x_u32 abi_version,
                                                       v9x_u32 struct_bytes)
{
    if (abi_version != V9X_R3D_ABI_VERSION ||
        struct_bytes != (v9x_u32)sizeof(V9X_R3D_INTERFACE)) {
        return 0;
    }
    return &v9x_r3d_interface;
}
