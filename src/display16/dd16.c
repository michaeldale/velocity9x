/*
 * 16-bit DirectDraw ABI glue.
 *
 * This module holds no policy: it answers the DCICOMMAND escape, hands
 * DDRAW the linear address of the shared block and the V9XHAL.DLL name,
 * stamps the few 16:16 far pointers DDRAW16 requires, refreshes the
 * framebuffer descriptor from the active mode, and calls the SetInfo
 * entry captured from DDNEWCALLBACKFNS. All DirectDraw content (caps,
 * mode table, callback tables, heap policy) is built by V9XHAL.DLL.
 */
#define SetCursor V9xUserSetCursor
#include <windows.h>
#undef SetCursor

#include "velocity9x/build.h"
#include "velocity9x/d3dmode.h"
#include "velocity9x/vsync.h"
#include "velocity9x/diagpaths.h"
#include "velocity9x/hw16.h"
#ifdef V9X_HW16_PANEL_CONTROLS
#include "panel16.h"
#endif
#include "velocity9x/vbe_modes.h"
#include "velocity9x/win9x_ddraw_abi.h"
#include "velocity9x/mtrr.h"
#include "velocity9x/probe_counts.h"
#include "dd16.h"
#include "debug16.h"
#include "gdi_accel.h"
#ifdef V9X_SCREEN_SHADOW
#include "shadow16.h"
#endif

extern void v9x_serial_write(const char FAR *message);
extern LONG FAR PASCAL V9xDibControlCall(LPVOID device, WORD function,
                                         LPVOID input, LPVOID output);

/*
 * Which Direct3D back end this boot serves, resolved at Enable.
 *
 * The chip's own descriptor is read here rather than taken from the shared
 * block, for the same reason gdi_accel.c reads it: the shared block does not
 * exist yet at Enable, and DirectDraw may never create it at all.
 */
#define V9X_SETTINGS_INI     "SYSTEM.INI"
#define V9X_SETTINGS_SECTION "Velocity9x"

extern const V9X_HW16_DEVICE *v9x_hw16_active_device(void);
extern DWORD FAR PASCAL V9xLinearBase(void);
/* ddi.c: the framebuffer aperture mapping's last page offset, hi and lo. */
extern WORD v9x_map_pages_hi;
extern WORD v9x_map_pages_lo;

static v9x_u16 v9x_dd_d3d_state = V9X_D3D_STATE_NONE;
/*
 * [Velocity9x] D3DSoftSysMem, latched beside the Direct3D mode.
 *
 * Only the software engine can act on it, and it is read unconditionally
 * anyway: reading a key costs nothing and a machine running the hardware path
 * publishes the resolved answer in V9XHW.INI either way, which is what a bug
 * report needs.
 */
#define V9X_D3D_SOFT_SYSMEM_KEY "D3DSoftSysMem"
static v9x_u16 v9x_dd_d3d_soft_sysmem = V9X_FALSE;

/* The type from the last descriptor call, for v9x_dd_engine_wants_555. */
static DWORD v9x_dd_engine_type = V9X_DD_ENGINE_TYPE_NONE;

/* The engine types whose Z buffers may be 32-bit, one bit each, for the
 * caps below. A mask tested with one shift: four DWORD compares of the type
 * put the intel-gma driver's _TEXT segment over its budget. Every type
 * here is below 16. */
#define V9X_DD_DEEP_Z_ENGINES \
    ((1u << V9X_DD_ENGINE_TYPE_INTEL_GEN3) | \
     (1u << V9X_DD_ENGINE_TYPE_INTEL_GEN75) | \
     (1u << V9X_DD_ENGINE_TYPE_MGA) | \
     (1u << V9X_DD_ENGINE_TYPE_ATI_VI) | \
     (1u << V9X_DD_ENGINE_TYPE_ATI_EVERGREEN))

/* What an absent Direct3D key means on this adapter. */
static WORD v9x_dd_d3d_default = (WORD)V9X_D3D_DEFAULT_REQUEST;

void v9x_dd_d3d_configure(void)
{
    const V9X_HW16_DEVICE *device = v9x_hw16_active_device();
    DWORD control_base = 0ul;
    DWORD aperture_bytes = 0ul;
    DWORD engine_type = V9X_DD_ENGINE_TYPE_NONE;
    DWORD engine_caps = 0ul;
    WORD requested;

    if (device != 0 && device->fill_engine_descriptor != 0) {
        DWORD gtt_base = 0ul;
        DWORD ring_base = 0ul;
        DWORD ring_size = 0ul;

        device->fill_engine_descriptor(V9xLinearBase(), &control_base,
                                       &aperture_bytes, &engine_type,
                                       &engine_caps, &gtt_base,
                                       &ring_base, &ring_size);
        v9x_dd_engine_type = engine_type;
    }

    /*
     * Same section, same call and same enable-time timing as the GdiAccel
     * keys. An absent key is V9X_D3D_DEFAULT_REQUEST, which is
     * V9X_D3D_REQUEST_HARDWARE unless the family manifest overrode it - see
     * the macro's comment in include\velocity9x\d3dmode.h. On every family
     * that does not override it, a machine that never heard of this setting
     * behaves exactly as it did before the setting existed.
     */
    requested = (WORD)GetPrivateProfileInt(V9X_SETTINGS_SECTION,
                                           V9X_D3D_SETTING_KEY,
                                           (int)V9X_D3D_DEFAULT_REQUEST,
                                           V9X_SETTINGS_INI);
#ifdef V9X_D3D_PREFER_CHIP
    /*
     * A package whose default is the software rasterizer, because most of
     * what it drives has no 3D, and which has one adapter that may: the vm
     * family on VMware. With nobody's choice recorded the chip's engine
     * wins where it is claimed. The second read, with a default no one
     * writes, is what tells an absent key from a chosen 2.
     */
    v9x_dd_d3d_default = (WORD)V9X_D3D_DEFAULT_REQUEST;
    if ((engine_caps & V9X_DD_ENGINE_CAP_D3D) != 0ul) {
        v9x_dd_d3d_default = (WORD)V9X_D3D_REQUEST_HARDWARE;
        if (GetPrivateProfileInt(V9X_SETTINGS_SECTION, V9X_D3D_SETTING_KEY,
                                 -1, V9X_SETTINGS_INI) == 0xffffu) {
            requested = v9x_dd_d3d_default;
        }
    }
#endif

    v9x_dd_d3d_state = v9x_d3d_mode_resolve(
        (v9x_u16)requested,
        (engine_caps & V9X_DD_ENGINE_CAP_D3D) != 0ul ? V9X_TRUE : V9X_FALSE);

    /* Same section and the same enable-time timing again. Absent is off, so
     * this setting cannot change a machine that has not asked for it. */
    v9x_dd_d3d_soft_sysmem =
        GetPrivateProfileInt(V9X_SETTINGS_SECTION, V9X_D3D_SOFT_SYSMEM_KEY,
                             0, V9X_SETTINGS_INI) != 0
            ? V9X_TRUE : V9X_FALSE;
}

const char *v9x_dd_d3d_state_text(void)
{
    return v9x_d3d_mode_text(v9x_dd_d3d_state);
}

/* The default as text, for Direct3DDefault= in V9XHW.INI. Written by ddi.c,
 * which clears the section after the Enable-time configure, and again with
 * each engine stamp: the adapter may claim its engine only by then. */
const char *v9x_dd_d3d_default_text(void)
{
    return v9x_d3d_request_text(v9x_dd_d3d_default);
}

/*
 * Whether this chip's hardware Direct3D wants a 5:5:5 desktop.
 *
 * A fact about silicon, answered here because this is where the engine
 * descriptor is read, and consumed by v9x_highcolor_resolve, which is policy
 * and must not know about chips. The ViRGE's S3D unit writes nothing else.
 * The Rage IIC writes either, and 5:5:5 is what ATI's own driver runs it at
 * and what titles written for ATI cards assume
 * (docs\plans\ati-555-desktop.md; measured on A8U4I5,
 * docs\decisions\2026-10-14-rage-iic-555-desktop.md). The Rage Pro class
 * (Mach64 engine type) draws a 1555 target as it draws 565: V9XDDP on the
 * Rage XL agreed at both layouts but for untagged textures, since fixed
 * (docs\decisions\2026-10-14-rage-xl-555-desktop.md). Gen3 wants 5:6:5 and
 * every surface measured on it is 565. The RIVA 128's D3D object writes
 * X1R5G5B5 into a 5:6:5 target unchanged, and its 2D engine sets bit 15
 * (docs\decisions\2026-11-03-riva128-d3d-hal-first-light.md,
 * docs\decisions\2026-11-02-riva128-2d-engine-writes.md).
 *
 * Recorded from the last descriptor call rather than re-derived, because the
 * descriptor's answer can change during a boot - see v9x_dd_stamp_engine_caps.
 */
WORD v9x_dd_engine_wants_555(void)
{
#ifdef V9X_NVIDIA_FAMILY
    if (v9x_dd_engine_type == V9X_DD_ENGINE_TYPE_NV3) {
        return V9X_TRUE;
    }
#endif
    return (v9x_dd_engine_type == V9X_DD_ENGINE_TYPE_S3_VIRGE_DX ||
            v9x_dd_engine_type == V9X_DD_ENGINE_TYPE_ATI_RAGE2 ||
            v9x_dd_engine_type == V9X_DD_ENGINE_TYPE_ATI_MACH64)
               ? V9X_TRUE : V9X_FALSE;
}

/* The state code itself, for the layout decision in modes16.c, which wants
 * to compare rather than print. */
WORD v9x_dd_d3d_state_code(void)
{
    return (WORD)v9x_dd_d3d_state;
}

/*
 * What D3DSoftSysMem resolved to, for V9XHW.INI.
 *
 * Three answers rather than two, for the same reason Direct3DMode has more
 * states than the setting does: "you turned it off" and "it cannot apply to
 * this mode" are different facts, and a settings page or a bug report that
 * conflated them would send someone looking in the wrong place.
 */
const char *v9x_dd_d3d_soft_sysmem_text(void)
{
    if (v9x_dd_d3d_state != V9X_D3D_STATE_SOFTWARE) {
        return "not-applicable";
    }
    return v9x_dd_d3d_soft_sysmem != V9X_FALSE ? "allowed" : "refused";
}

/*
 * [Velocity9x] VSync as engine_caps policy bits.
 *
 * Read on every call rather than latched at Enable, so a change on the
 * settings page reaches the next DirectDraw program without a restart:
 * v9x_dd_refresh_framebuffer runs at each driver-object creation. The
 * resolved state goes to V9XHW.INI only when it changes, because this runs
 * on every DirectDraw session setup. Inside the DirectDraw guard: a target
 * with no HAL has no flip for it to act on.
 */
static v9x_u16 v9x_dd_vsync_published = (v9x_u16)0xffffu;

static DWORD v9x_dd_vsync_caps(void)
{
    v9x_u16 state;

    state = v9x_vsync_resolve(
        (v9x_u16)GetPrivateProfileInt(V9X_SETTINGS_SECTION,
                                      V9X_VSYNC_SETTING_KEY,
                                      (int)V9X_VSYNC_REQUEST_APPLICATION,
                                      V9X_SETTINGS_INI));
    if (state != v9x_dd_vsync_published) {
        WritePrivateProfileString("Velocity9xHardware", "VSync",
                                  v9x_vsync_text(state), V9X_DIAG_HW_INI);
        v9x_dd_vsync_published = state;
    }
    if (state == V9X_VSYNC_STATE_ON) {
        return V9X_DD_ENGINE_CAP_VSYNC_ON;
    }
    if (state == V9X_VSYNC_STATE_OFF) {
        return V9X_DD_ENGINE_CAP_VSYNC_OFF;
    }
    return 0ul;
}

/*
 * [Velocity9x] Direct3DDdi as the DDI 6 policy bits.
 *
 * Read on every call for the reason the VSync key is: a change reaches the
 * next DirectDraw program without a restart, and the runtime fetches the
 * callbacks once per driver object, which is when this runs. Granted only
 * beside CAP_D3D, so it can never advertise DrawPrimitives2 for a chip that
 * has no Direct3D to send it to. 5 is the DX5 interface for every program;
 * 6 is DrawPrimitives2 for every program; anything else, the absent key
 * included, lets the 32-bit side choose per program
 * (include\velocity9x\engine_abi.h says how and why). V9XHW.INI gets 5, 6,
 * or A for the per-program answer.
 */
#define V9X_D3D_DDI_KEY "Direct3DDdi"
static WORD v9x_dd_ddi_published = 0xffffu;

static DWORD v9x_dd_ddi_caps(DWORD engine_caps)
{
    WORD level = 5u;
    WORD asked;
    char text[4];

    if ((engine_caps & V9X_DD_ENGINE_CAP_D3D) != 0ul) {
        asked = (WORD)GetPrivateProfileInt(V9X_SETTINGS_SECTION,
                                           V9X_D3D_DDI_KEY, 0,
                                           V9X_SETTINGS_INI);
        level = asked == 5u ? 5u : (asked == 6u ? 6u : 0u);
    }
    if (level != v9x_dd_ddi_published) {
        text[0] = level == 0u ? 'A' : (char)('0' + level);
        text[1] = '\0';
        WritePrivateProfileString("Velocity9xHardware", V9X_D3D_DDI_KEY,
                                  text, V9X_DIAG_HW_INI);
        v9x_dd_ddi_published = level;
    }
    if (level == 5u) {
        return 0ul;
    }
    /* The capture diagnostic (engine_abi.h), only where DDI 6 can be. */
    return V9X_DD_ENGINE_CAP_D3D_DP2 |
           (level == 6u ? V9X_DD_ENGINE_CAP_D3D_DP2_ALL : 0ul) |
           (GetPrivateProfileInt(V9X_SETTINGS_SECTION, "Dp2Capture", 0,
                                 V9X_SETTINGS_INI) != 0
                ? V9X_DD_ENGINE_CAP_DP2_CAPTURE : 0ul);
}

extern WORD FAR PASCAL V9xDdSharedAlloc(void);
/* runtime.asm: the DOS date and time, packed as diag_identity.h describes
 * block_date and block_time. */
extern void FAR PASCAL V9xDosClock(DWORD FAR *date_time);
extern DWORD FAR PASCAL V9xDdSharedLinear(void);
extern DWORD FAR PASCAL V9xHardwareBase(void);

typedef WORD (FAR PASCAL *V9X_SETINFO_FN)(V9X_DDHALINFO FAR *info,
                                          WORD reset);

static V9X_DD_SHARED FAR *v9x_dd_shared;

#ifdef V9X_TDFX_FAMILY
/* Re-withhold the engine from the HAL after the flags are restamped while
 * 3dfx Glide holds it; defined with the EXT_HWC handler below. */
static void v9x_hwc_restamp(void);
#endif
static V9X_SETINFO_FN v9x_dd_set_info;
static V9X_DDHALINFO v9x_dd_info16;
static V9X_DDHAL_DDCALLBACKS v9x_dd_callbacks16;
static V9X_DDHAL_DDSURFACECALLBACKS v9x_dd_surface_callbacks16;
#ifdef V9X_INTEL_GMA_FAMILY
/* The FourCC codes DirectDraw may make in video memory: Haswell's DXT1, 3
 * and 5 (BC1-3), which its DDI 7 texture list names too
 * (v9x_d3d_ddi7_formats). DirectDraw 7 refuses a FourCC surface the
 * driver does not list; Direct3D 8 makes its own through the HAL. */
static DWORD v9x_dd_fourcc16[3] = {
    0x31545844ul, /* DXT1 */
    0x33545844ul, /* DXT3 */
    0x35545844ul  /* DXT5 */
};
#endif
static V9X_DDHAL_DDPALETTECALLBACKS v9x_dd_palette_callbacks16;
static V9X_VIDMEM v9x_dd_heap16[2];
static V9X_DDHALMODEINFO v9x_dd_modes16[V9X_DD_MODE_COUNT];

static void v9x_dd_copy(void FAR *destination, const void FAR *source,
                        WORD bytes)
{
    BYTE FAR *out = (BYTE FAR *)destination;
    const BYTE FAR *in = (const BYTE FAR *)source;

    while (bytes-- != 0u) {
        *out++ = *in++;
    }
}

/* runtime.asm: create V9X_DIAG_DIR once before the first diagnostic write. */
extern void FAR PASCAL V9xEnsureDiagDir(void);

static void v9x_dd_trace(const char FAR *stage)
{
    V9xEnsureDiagDir();
    v9x_debug16_write("Velocity9xDDraw", "Stage", stage,
                              V9X_DIAG_DDHOOK_INI);
}

/* Stage= is last-write-wins, and DDRAW's retry pattern makes the last write
 * frequently a transient ("setinfo-callback-missing" from a retry that raced
 * DDNEWCALLBACKFNS) even on a boot that went on to complete. Measured on the
 * GMA 950 netbook: CountDd16CreateObject=3 against one NewCallbackFns, session
 * Result=COMPLETE, yet the file's only Stage was the miss. LastGoodStage= is
 * the same key discipline applied only to stages that mean forward progress,
 * so the file can no longer report a healthy boot as a failure. */
static void v9x_dd_trace_good(const char FAR *stage)
{
    v9x_dd_trace(stage);
    v9x_debug16_write("Velocity9xDDraw", "LastGoodStage", stage,
                              V9X_DIAG_DDHOOK_INI);
}

/* 16-bit writer for the shared callback trace ring (same record layout as
 * the 32-bit HAL writers in ddhal.c). */
static void v9x_dd_trace_event(WORD id, DWORD detail)
{
    V9X_DD_TRACE FAR *trace;
    DWORD slot;

    if (v9x_dd_shared == 0) {
        return;
    }
    trace = &v9x_dd_shared->trace;
    if ((id & V9X_DD_TRACE_EXIT_FLAG) != 0u) {
        trace->last_exit_id = id & (WORD)~V9X_DD_TRACE_EXIT_FLAG;
        trace->last_exit_result = detail;
    } else {
        trace->last_enter_id = id;
        trace->last_enter_detail = detail;
        if (id < V9X_DD_TRACE_ID_COUNT) {
            ++trace->counters[id];
        }
    }
    slot = trace->head < V9X_DD_TRACE_RING_COUNT ? trace->head : 0ul;
    trace->ring[slot].id = id;
    trace->ring[slot].seq = (WORD)trace->seq;
    trace->ring[slot].detail = detail;
    trace->head = slot + 1ul < V9X_DD_TRACE_RING_COUNT ? slot + 1ul : 0ul;
    ++trace->seq;
}

/* Provided by ddi.c: the live PDEVICE far pointer and the active mode. */
extern V9X_DD_VOID_PTR v9x_dd_active_pdevice(void);
extern WORD v9x_dd_active_mode(WORD FAR *width, WORD FAR *height,
                               WORD FAR *bpp, WORD FAR *pitch);
extern WORD v9x_dd_screen_selector(void);
extern WORD v9x_dd_enable_count(void);
extern WORD v9x_dd_disable_count(void);

/* enable16.c: VBE-reported VRAM, 0 unless the tier-0 path ran. */
extern DWORD v9x_vbe_vram_bytes;
/* enable16.c: the V9X_MTRR_CPU_* facts the mini-VDD read. */
extern WORD v9x_minivdd_mtrr_flags;
#ifdef V9X_CONVERT_16BPP
/* ddi.c: the pitch the card scans out at. */
extern WORD v9x_active_pitch;
#endif

/* modes16.c: the committed runtime table, its parallel masks and the per-row
 * publication bytes. */
extern V9X_HW16_MODE v9x_runtime_modes[];
extern struct v9x_mode_masks v9x_runtime_masks[];
extern v9x_u8 v9x_runtime_publication[];
extern WORD v9x_runtime_count;
extern WORD v9x_modes16_is_published(WORD index);

/*
 * Publish the runtime mode table to DirectDraw.
 *
 * This lives on the 16-bit side because this is the side that owns the table:
 * one V9XHAL.DLL ships to every family, and the rows here are whatever
 * modes16.c committed at load - the family baseline alone on a non-scanning
 * build, or the baseline merged with the BIOS's own list.
 *
 * Only published rows are offered, so this list is a subset of GDI's
 * published list by construction and can never advertise a geometry
 * ValidateMode would refuse. The masks come from the parallel runtime mask
 * table - the BIOS's own answer for a scanned row, the canonical layout for a
 * baseline one - so DirectDraw describes exactly the surface the DIB engine
 * draws. 8 bpp is palettized and carries none.
 *
 * Capacity is bounded: when more rows are published than the shared block
 * holds (QEMU publishes 46 against 32 slots), v9x_vbe_dd_subset chooses -
 * 640x480, 800x600 and 1024x768 at every depth, then the other 8/16-bpp
 * rows in table order, then the other 32 bpp rows by ascending area. The
 * active desktop row is then guaranteed a slot: if the subset cut it, it
 * replaces the last (lowest-priority) selection, because a DirectDraw list
 * without the mode the primary surface is in is useless to every caller.
 *
 * Every row's refresh is 0, "the default", as in the Win98 DDK's S3 sample
 * (src\display\mini\s3v\DDDRV.C), not the 60 Hz the inventory records. At
 * 60, DirectDraw dropped every mode below 640x480 - 640x400, 512x384,
 * 400x300, 320x240, 320x200 - from EnumDisplayModes and refused them in
 * SetDisplayMode, while GDI set them all: measured on the SiS 6326, 10 of 22
 * modes enumerated at 60 and all 22 at 0 (boots 209-210,
 * docs\issues\2026-08-15-doom95-low-resolution-modes.md). Why is
 * inferred, not measured: with an explicit rate DirectDraw appears to judge
 * the mode's implied line rate against the monitor.
 */
static void v9x_dd_fill_modes(V9X_DD_SHARED FAR *shared)
{
    /* Static, not stack: 64 words is more than the Win16 stack owes us. */
    static v9x_u16 chosen_rows[V9X_MODE_TABLE_MAX];
    WORD chosen;
    WORD index;
    WORD active_width;
    WORD active_height;
    WORD active_bpp;
    WORD active_pitch;
    WORD have_active;

    chosen = 0u;
    for (index = 0u; index < v9x_runtime_count &&
                     chosen < (WORD)V9X_MODE_TABLE_MAX; ++index) {
        if (v9x_modes16_is_published(index) != 0u) {
            chosen_rows[chosen++] = index;
        }
    }
    if (chosen > (WORD)V9X_DD_MODE_COUNT) {
        chosen = v9x_vbe_dd_subset(v9x_runtime_modes, v9x_runtime_count,
                                   v9x_runtime_publication, chosen_rows,
                                   (v9x_u16)V9X_DD_MODE_COUNT);
    }

    /* The active desktop row must be present. v9x_dd_active_mode is gated on
     * an enabled PDEVICE; before the first Enable there is no desktop row to
     * guarantee and the ordinary selection stands. */
    have_active = v9x_dd_active_mode(&active_width, &active_height,
                                     &active_bpp, &active_pitch);
    if (have_active != 0u && chosen != 0u) {
        WORD present = 0u;

        for (index = 0u; index < chosen; ++index) {
            const V9X_HW16_MODE *row = &v9x_runtime_modes[chosen_rows[index]];

            if (row->width == active_width && row->height == active_height &&
                row->bits_per_pixel == active_bpp) {
                present = 1u;
                break;
            }
        }
        if (present == 0u) {
            for (index = 0u; index < v9x_runtime_count; ++index) {
                const V9X_HW16_MODE *row = &v9x_runtime_modes[index];

                if (v9x_modes16_is_published(index) != 0u &&
                    row->width == active_width &&
                    row->height == active_height &&
                    row->bits_per_pixel == active_bpp) {
                    chosen_rows[chosen - 1u] = index;
                    break;
                }
            }
        }
    }

    for (index = 0u; index < chosen; ++index) {
        const V9X_HW16_MODE *source = &v9x_runtime_modes[chosen_rows[index]];
        const struct v9x_mode_masks *layout =
            &v9x_runtime_masks[chosen_rows[index]];
        V9X_DDHALMODEINFO FAR *mode = &shared->modes[index];

        mode->dwWidth = (DWORD)source->width;
        mode->dwHeight = (DWORD)source->height;
        mode->lPitch = (LONG)(DWORD)source->pitch;
        mode->dwBPP = (DWORD)source->bits_per_pixel;
        /* 0, the default: see the comment above this function. */
        mode->wRefreshRate = 0u;
        mode->dwAlphaBitMask = 0ul;
        if (source->bits_per_pixel == 8u) {
            mode->wFlags = V9X_DDMODEINFO_PALETTIZED;
            mode->dwRBitMask = 0ul;
            mode->dwGBitMask = 0ul;
            mode->dwBBitMask = 0ul;
        } else {
            mode->wFlags = 0u;
            mode->dwRBitMask = layout->red;
            mode->dwGBitMask = layout->green;
            mode->dwBBitMask = layout->blue;
        }
    }
    shared->mode_count = (DWORD)chosen;
}

/*
 * The engine capability word, resolved from the chip and the Direct3D mode.
 *
 * Split out of v9x_dd_refresh_framebuffer so it can also run at block
 * allocation, which is before DriverInit. Both callers must agree, so there is
 * one copy of the rule rather than two that can drift.
 */
/* Append a literal into the EngineStamp line. Declarations at the top of the
 * block and no library: this module links against no C runtime. */
static void v9x_dd_stamp_append(char *line, WORD *at, const char *text)
{
    WORD index = 0u;

    while (text[index] != '\0') {
        line[*at] = text[index];
        ++(*at);
        ++index;
    }
}

/*
 * What the engine looked like AT THE MOMENT THE SHARED BLOCK WAS STAMPED.
 *
 * V9XHW.INI is written once per Enable, and on this family that is too early
 * to describe the engine: the mini-VDD's windows are not mapped until the
 * capture paths run, so Direct3DMode= and EngineStatus= record a descriptor
 * that had to refuse. intel50 is the case in point - both keys said the engine
 * was absent while the event capture showed RING_START and RING_CTL carrying
 * the values this driver had just written. A file that disagrees with the
 * hardware is worse than one that says nothing.
 *
 * So this rewrites Direct3DMode= from the re-resolved state, and adds one
 * EngineStamp= line describing the descriptor this stamp actually used. The
 * key is rewritten rather than given a second name because the settings page
 * reads Direct3DMode= and there is only one true answer; the Enable-time value
 * was not it.
 *
 * Written from here rather than from ddi.c because this is the only place that
 * knows when the block was stamped. ddi.c owns the file and its other keys,
 * and this is the one it does not have the timing for.
 */
static void v9x_dd_publish_engine_stamp(DWORD engine_type, DWORD engine_caps,
                                        DWORD ring_base)
{
    static const char digits[] = "0123456789ABCDEF";
    char line[64];
    WORD at = 0u;
    WORD nibble;

    WritePrivateProfileString("Velocity9xHardware", "Direct3DMode",
                              v9x_dd_d3d_state_text(), V9X_DIAG_HW_INI);
#ifdef V9X_D3D_PREFER_CHIP
    WritePrivateProfileString("Velocity9xHardware", "Direct3DDefault",
                              v9x_dd_d3d_default_text(), V9X_DIAG_HW_INI);
#endif

    v9x_dd_stamp_append(line, &at, "type=");
    for (nibble = 8u; nibble != 0u; --nibble) {
        line[at++] = digits[(WORD)((engine_type >> ((nibble - 1u) * 4u)) & 0xful)];
    }
    v9x_dd_stamp_append(line, &at, " caps=");
    for (nibble = 8u; nibble != 0u; --nibble) {
        line[at++] = digits[(WORD)((engine_caps >> ((nibble - 1u) * 4u)) & 0xful)];
    }
    v9x_dd_stamp_append(line, &at, " ring=");
    for (nibble = 8u; nibble != 0u; --nibble) {
        line[at++] = digits[(WORD)((ring_base >> ((nibble - 1u) * 4u)) & 0xful)];
    }
    line[at] = '\0';
    WritePrivateProfileString("Velocity9xHardware", "EngineStamp", line,
                              V9X_DIAG_HW_INI);
}

/* Where DirectDraw's first heap starts; fb.vram_bytes is its end. Behind the
 * screen, unless a chip's reserve_video_memory sets it: external for that
 * (hw16.h), and only in the family that has such a chip. */
#ifdef V9X_CONVERT_16BPP
DWORD v9x_dd_heap_start = 0ul;
#define V9X_DD_HEAP_START v9x_dd_heap_start
#elif defined(V9X_DCE_CURSOR)
/* Behind the hardware pointer's image (dce_cursor16.c). */
extern DWORD V9X_LEAF_FAR v9x_pointer_heap_start(DWORD visible);
static DWORD v9x_dd_heap_behind;
#define V9X_DD_HEAP_START v9x_dd_heap_behind
#else
#define V9X_DD_HEAP_START shared->fb.visible_bytes
#endif

/*
 * The texture pool the chip's family mapped at Enable, or none: the engine
 * record's pool_offset and pool_bytes, which refresh_info publishes as
 * heap 1 and the HAL places textures in. A pool that does not lie wholly
 * past the stolen heap's end and inside the mapped aperture is not
 * published (docs\plans\intel-gen3-system-memory-textures.md).
 */
static void v9x_dd_engine_pool(V9X_DD_SHARED FAR *shared,
                               const V9X_HW16_DEVICE *device)
{
    unsigned long bytes = 0ul;
    unsigned long offset = 0ul;
    /* The framebuffer aperture this driver mapped (enable16.c), which is
     * where fb.linear_base points and the CPU writes the pool. */
    unsigned long mapped = (((unsigned long)v9x_map_pages_hi << 16) |
                            (unsigned long)v9x_map_pages_lo) + 1ul;

    shared->engine.pool_offset = 0ul;
    shared->engine.pool_bytes = 0ul;
    if (device == 0 || device->engine_pool == 0) {
        return;
    }
    offset = device->engine_pool(&bytes);
#ifdef V9X_VM_FAMILY
    /* VMware's is guest RAM mapped apart from the frame buffer, at a
     * wrapped offset from it (vm_hw16.c, v9x_vm_texture_heap). */
    (void)mapped;
    if (bytes == 0ul || offset < shared->fb.vram_bytes) {
        return;
    }
#else
    if (bytes == 0ul || offset < shared->fb.vram_bytes ||
        offset > mapped || bytes > mapped - offset) {
        return;
    }
#endif
    shared->engine.pool_offset = offset;
    shared->engine.pool_bytes = bytes;
}

static void v9x_dd_stamp_engine_caps(V9X_DD_SHARED FAR *shared)
{
    const V9X_HW16_DEVICE *device = v9x_hw16_active_device();
    DWORD control_base = 0ul;
    DWORD aperture_bytes = 0ul;
    DWORD engine_type = V9X_DD_ENGINE_TYPE_NONE;
    DWORD engine_caps = 0ul;

    /*
     * RE-RESOLVED HERE, because the descriptor's answer changes during a boot.
     *
     * v9x_dd_d3d_state was settled at Enable, and on a Gen3 part that is too
     * early: the engine's two linear windows are mapped by the mini-VDD's
     * capture paths, which run from v9x_publish_hardware_diagnostics AFTER
     * both Enable-time calls to v9x_dd_d3d_configure. So the descriptor
     * refused - EngineStatus=map-refused, measured on the netbook 2026-09-16
     * in C:\temp\intel49 - the state froze at NONE, and the mask below then
     * cleared a capability the engine had by the time anyone asked.
     *
     * The comment at the Enable-time call says running it early "costs
     * nothing and changes nothing". That was true of the one engine that
     * existed when it was written and is false here, which is why this
     * re-resolve is not merely defensive.
     *
     * The layout is NOT re-resolved with it, deliberately. A desktop that
     * changed its pixel format when DirectDraw started would be far worse
     * than one decided early, and the Enable-time answer is the one every
     * published mask and the DIB engine already agree on.
     */
    v9x_dd_d3d_configure();

    if (device != 0 && device->fill_engine_descriptor != 0) {
        device->fill_engine_descriptor(V9xLinearBase(), &control_base,
                                       &aperture_bytes, &engine_type,
                                       &engine_caps,
                                       &shared->engine.gtt_linear_base,
                                       &shared->engine.ring_linear_base,
                                       &shared->engine.ring_bytes);
        shared->engine.reserve_offset =
            device->engine_reserve_offset != 0 ?
            device->engine_reserve_offset() : 0ul;
        v9x_dd_engine_pool(shared, device);
        /*
         * The TYPE, stamped here and not only by the later refresh.
         *
         * It was passed to the hook and thrown away, so at DriverInit the
         * field still read zero - and v9x_d3d_publish_engine() selects on it.
         * Zero is no engine, its fallback is the binary's one hardware engine,
         * and that is the ViRGE: an Intel part published the ViRGE's device
         * description, advertising textures, Z and blending that this engine's
         * runtime path does not build. With the D3D capability now stamped
         * beside it, nothing downstream would have hidden them.
         *
         * Which chip this is does not depend on a mapping, so it is knowable
         * here. The control window and aperture size still are not, and still
         * come from the refresh.
         */
        shared->engine.engine_type = engine_type;
        shared->engine.flags |= V9X_DD_ENGINE_VALID;
    }
    /* The part within its engine identity, for limits that follow it
     * (ABI 2026112001: Ivy Bridge GT1's thread counts). */
    shared->engine.pci_device = device != 0 ? (DWORD)device->device_id : 0ul;
    if (v9x_d3d_mode_advertises(v9x_dd_d3d_state) == V9X_FALSE) {
        engine_caps &= ~V9X_DD_ENGINE_CAP_D3D;
    }
    if (v9x_dd_d3d_state == V9X_D3D_STATE_SOFTWARE) {
        engine_caps |= V9X_DD_ENGINE_CAP_D3D |
                       V9X_DD_ENGINE_CAP_D3D_SOFTWARE;
        /* Only with the software engine: the bit says the CPU may sample a
         * system-memory texture, and no chip can. */
        if (v9x_dd_d3d_soft_sysmem != V9X_FALSE) {
            engine_caps |= V9X_DD_ENGINE_CAP_D3D_SOFT_SYSMEM;
        }
        shared->engine.flags |= V9X_DD_ENGINE_VALID;
    }
    /* The vsync bits, here and again in v9x_dd_refresh_framebuffer. */
    engine_caps |= v9x_dd_vsync_caps();
    /* And the DDI level, last: it depends on the final D3D bit. */
    engine_caps |= v9x_dd_ddi_caps(engine_caps);
    shared->engine.engine_caps = engine_caps;
    v9x_dd_publish_engine_stamp(engine_type, engine_caps,
                                shared->engine.ring_linear_base);
#ifdef V9X_TDFX_FAMILY
    v9x_hwc_restamp();
#endif
}

static V9X_DD_SHARED FAR *v9x_dd_block(void)
{
    WORD selector;

    if (v9x_dd_shared != 0) {
        return v9x_dd_shared;
    }
    selector = V9xDdSharedAlloc();
    if (selector == 0u) {
        return 0;
    }
    v9x_dd_shared = (V9X_DD_SHARED FAR *)MAKELP(selector, 0u);
    {
        BYTE FAR *bytes = (BYTE FAR *)v9x_dd_shared;
        WORD index;

        for (index = 0u; index < sizeof(V9X_DD_SHARED); ++index) {
            bytes[index] = 0u;
        }
    }
    v9x_dd_shared->dwSize = sizeof(V9X_DD_SHARED);
    v9x_dd_shared->abi = V9X_DD_SHARED_ABI;
#ifdef V9X_SCREEN_SHADOW
    /*
     * Where the cursor thunks keep GDI's cursor for the pages a full-screen
     * program flips (velocity9x\flip_cursor.h). Attached here, for the
     * block's whole life, and never detached: a colour cursor is passed in
     * the screen's pixel format, so USER sets it again across a mode change,
     * and a shape set while the block was detached would be lost, leaving
     * one the HAL will not draw on the new mode's pages. Not what hid Age
     * of Mythology's pointer on M-KCC008 (that was the capture refusing
     * its 16-bit shape, flip_cursor.c); not measured on its own.
     */
    v9x_shadow16_attach_flip_cursor(&v9x_dd_shared->flip_cursor,
                                    v9x_dd_shared->flip_cursor_under,
                                    &v9x_dd_shared->flip_cursor_newest,
                                    &v9x_dd_shared->flip_cursor_draws);
#endif
    /*
     * This side's half of the trace identity: the build and the clock. The
     * block is made once per boot - the selector outlives every mode change -
     * so the clock - read at the first DirectDraw use or V9XTRACE run, not
     * at startup - identifies the boot: two snapshots carrying the same
     * stamp are from one boot. The rest of the block was zeroed above,
     * which is what leaves the build field terminated.
     */
    {
        static const char build[] = V9X_VERSION_STRING " " V9X_BUILD_ID;
        DWORD date_time[2];
        WORD index;

        for (index = 0u; index + 1u < V9X_DIAG_BUILD_BYTES &&
                         build[index] != '\0'; ++index) {
            v9x_dd_shared->identity.driver_build[index] = build[index];
        }
        V9xDosClock((DWORD FAR *)date_time);
        v9x_dd_shared->identity.block_date = date_time[0];
        v9x_dd_shared->identity.block_time = date_time[1];
    }
    v9x_dd_fill_modes(v9x_dd_shared);
    /*
     * Stamp the engine capabilities here, before DriverInit rather than after.
     *
     * This function runs on the DDGET32BITDRIVERNAME escape, which is where
     * DDRAW learns the name of V9XHAL.DLL - so it is strictly before
     * DriverInit, and the framebuffer refresh that used to be the only writer
     * of this field runs strictly after. That ordering is why
     * v9x_d3d_publish_engine() could not select an engine: at publish time
     * engine_caps was zero, and selecting on it published nothing at all.
     *
     * Only the capability word and the valid flag are stamped. The control
     * window, aperture size and engine_type still come from the full refresh,
     * because those describe a mapping this side has not made yet. What the
     * 32-bit HAL needs at DriverInit is not "where is the engine" but "which
     * engine am I publishing for", and that is a capability question.
     */
    v9x_dd_stamp_engine_caps(v9x_dd_shared);
    /* Here for the same reason: DriverInit decides how the HAL reads video
     * memory from it. Set in the refresh, it reached only the second
     * DirectDraw program after a boot (measured on the t630, 2026-12-29). */
    if ((v9x_minivdd_mtrr_flags & V9X_MTRR_CPU_OSFXSR) != 0u) {
        v9x_dd_shared->fb.flags |= V9X_DD_FB_OS_SSE;
    }
    v9x_dd_trace_good("shared-ready");
    return v9x_dd_shared;
}

/* The only 16-bit HAL callback: DDRAW is done with the driver object. */
static DWORD __loadds FAR PASCAL v9x_dd_destroy_driver(
    V9X_DDHAL_DESTROYDRIVERDATA FAR *data)
{
    v9x_dd_trace_event(V9X_TRACE_DD16_DESTROYDRIVER, 0ul);
    data->ddRVal = V9X_DD_OK;
    v9x_dd_set_info = 0;
    v9x_serial_write("V9X-DD destroy-driver\r\n");
    return V9X_DDHAL_DRIVER_HANDLED;
}

static void v9x_dd_refresh_framebuffer(void)
{
    V9X_DD_SHARED FAR *shared = v9x_dd_shared;
    const V9X_HW16_DEVICE *device;
    WORD width;
    WORD height;
    WORD bpp;
    WORD pitch;

    if (shared == 0) {
        return;
    }
    if (v9x_dd_active_mode(&width, &height, &bpp, &pitch) == 0u) {
        shared->fb.flags &= ~V9X_DD_FB_VALID;
        return;
    }
    shared->fb.linear_base = V9xLinearBase();
    shared->fb.physical_base = V9xHardwareBase();
    /* Tier-0 learns this from VBE 4F00h, and a family with a read_video_memory
     * hook from its own chip - CR36 on both S3 parts. The literal is the last
     * resort for a family with neither, or one whose size code did not decode:
     * no family today. It is an assumption, and on a card holding less
     * than 4 MiB it is an over-advertisement that DirectDraw will allocate
     * against, so a family that can read the real size should. */
    shared->fb.vram_bytes = v9x_vbe_vram_bytes != 0ul ? v9x_vbe_vram_bytes
                                                      : 0x00400000ul;
    shared->fb.pitch = pitch;
    shared->fb.width = width;
    shared->fb.height = height;
    shared->fb.bits_per_pixel = bpp;
    shared->fb.visible_bytes = (DWORD)pitch * (DWORD)height;
#ifdef V9X_CONVERT_16BPP
    v9x_dd_heap_start = shared->fb.visible_bytes;
#endif
#ifdef V9X_DCE_CURSOR
    v9x_dd_heap_behind = v9x_pointer_heap_start(shared->fb.visible_bytes);
#endif
    if (v9x_hw16.reserve_video_memory != 0) {
        shared->fb.vram_bytes = v9x_hw16.reserve_video_memory(
            shared->fb.vram_bytes, shared->fb.visible_bytes);
    }
    shared->fb.screen_selector = (DWORD)v9x_dd_screen_selector();
    shared->fb.enable_count = (DWORD)v9x_dd_enable_count();
    shared->fb.disable_count = (DWORD)v9x_dd_disable_count();
#ifdef V9X_SCREEN_SHADOW
    shared->shadow_linear = v9x_shadow16_linear();
    /* Where the HAL marks what its engine copies leave stale; cleared. */
    v9x_shadow16_attach_stale(&shared->shadow_stale, shared->shadow_log,
                              &shared->shadow_log_count,
                              &shared->shadow_direction_set,
                              &shared->shadow_hold);
    shared->present_front_offset = 0ul;
    shared->present_flip_serial = 0ul;
    v9x_shadow16_attach_present(&shared->present_front_offset,
                                &shared->present_flip_serial,
                                (((DWORD)v9x_map_pages_hi << 16) |
                                 (DWORD)v9x_map_pages_lo) + 1ul);
#endif
#ifdef V9X_CONVERT_16BPP
    /*
     * A converted 16 bpp mode, or a copied one: DirectDraw's video memory
     * is the system memory frame buffer, and the card's own is only what the
     * HAL shows the page on (velocity9x\convert16.h). No physical address:
     * the block's pages are not contiguous, and no engine reads them.
     */
    shared->convert_screen = 0ul;
    if (v9x_shadow16_convert_linear() != 0ul) {
        shared->convert_screen = shared->fb.linear_base;
        shared->convert_pitch = (DWORD)v9x_active_pitch;
        shared->convert_bits = (DWORD)v9x_shadow16_convert_bits();
        shared->fb.linear_base = v9x_shadow16_convert_linear();
        shared->fb.physical_base = 0ul;
        shared->fb.vram_bytes = v9x_shadow16_convert_bytes();
        v9x_dd_heap_start = shared->fb.visible_bytes;
        v9x_shadow16_attach_present(&shared->present_front_offset,
                                    &shared->present_flip_serial,
                                    shared->fb.vram_bytes);
    }
#endif
    shared->fb.flags |= V9X_DD_FB_VALID;

    /* V9xHardwareEnable maps the complete 64-MiB ViRGE linear aperture.
     * New-MMIO is a 64-KiB window at BAR + 16 MiB; register offsets such as
     * SUBSYS_STAT (0x8504) are relative to that window, not to VRAM. */
    device = v9x_hw16_active_device();
    if (device != 0 && device->fill_engine_descriptor != 0) {
        DWORD control_base = 0ul;
        DWORD aperture_bytes = 0ul;
        DWORD engine_type = V9X_DD_ENGINE_TYPE_NONE;
        DWORD engine_caps = 0ul;

        device->fill_engine_descriptor(shared->fb.linear_base,
                                       &control_base, &aperture_bytes,
                                       &engine_type, &engine_caps,
                                       &shared->engine.gtt_linear_base,
                                       &shared->engine.ring_linear_base,
                                       &shared->engine.ring_bytes);
        shared->engine.reserve_offset =
            device->engine_reserve_offset != 0 ?
            device->engine_reserve_offset() : 0ul;
        v9x_dd_engine_pool(shared, device);
        /*
         * The user's Direct3D setting, applied before the stamp rather than
         * after it.
         *
         * Everything downstream already reads engine_caps as the statement of
         * what may be advertised - V9xDdCreateDriverObject's clamp below nulls
         * GetDriverInfo and both lpD3D* pointers when the D3D bit is clear,
         * and has done since the Trio64 shipped - so clearing the bit here
         * needs no new code anywhere else and no change at all on the 32-bit
         * side. It also keeps the 16-bit side the single capability authority
         * it is documented to be: a setting can take a capability away, and
         * v9x_d3d_mode_resolve is what guarantees it cannot grant one.
         */
        if (v9x_d3d_mode_advertises(v9x_dd_d3d_state) == V9X_FALSE) {
            engine_caps &= ~V9X_DD_ENGINE_CAP_D3D;
        }
        /* What the HAL found this machine cannot use (win9x_ddraw_abi.h).
         * Not in v9x_dd_stamp_engine_caps: DriverInit follows that one and
         * asks again. */
        engine_caps &= ~shared->caps_withheld;
        shared->engine.control_linear_base = control_base;
        shared->engine.mapped_aperture_bytes = aperture_bytes;
        shared->engine.engine_type = engine_type;
        shared->engine.engine_caps = engine_caps;
        /* VALID says the descriptor was filled in, nothing more. Which chip
         * this is, and what its engine will do, are engine_type and
         * engine_caps above; the per-chip identity bits that used to be
         * derived here retired with the 32-bit vtable.
         *
         * That derivation also read as ViRGE for any engine_type it did not
         * recognise, including NONE. A family with a descriptor hook but no
         * engine now says so. */
        shared->engine.flags = V9X_DD_ENGINE_VALID;
    } else {
        shared->engine.control_linear_base = 0ul;
        shared->engine.mapped_aperture_bytes = 0ul;
        shared->engine.engine_type = V9X_DD_ENGINE_TYPE_NONE;
        shared->engine.engine_caps = 0ul;
        shared->engine.gtt_linear_base = 0ul;
        shared->engine.ring_linear_base = 0ul;
        shared->engine.ring_bytes = 0ul;
        shared->engine.reserve_offset = 0ul;
        shared->engine.pool_offset = 0ul;
        shared->engine.pool_bytes = 0ul;
        shared->engine.flags = 0ul;
    }

    /*
     * The software rasterizer serves Direct3D on any chip, so this is the one
     * place a capability is added rather than taken away - and it is outside
     * the descriptor branch above on purpose.
     *
     * Four of the six families supply no fill_engine_descriptor at all and
     * take the else arm, which zeroes everything. Those are exactly the cards
     * this mode exists for. Stamping the capability inside the if would have
     * made software Direct3D reachable only on the two chips that least need
     * it, and the symptom would have been a mode that silently did nothing on
     * a Trio64 or a tier-0 card.
     *
     * VALID is set with it because the 32-bit selector tests that flag before
     * anything else. It means "the engine descriptor has been filled in", and
     * for a software engine this is that filling-in: engine_type stays NONE
     * because no chip engine is being described.
     *
     * It is not the "a setting cannot grant a capability" rule being broken:
     * that rule is about silicon, and the thing granting this one is code in
     * this driver that implements it. CAP_D3D goes on with it so the clamp in
     * V9xDdCreateDriverObject keeps publishing the Direct3D tables.
     */
    if (v9x_dd_d3d_state == V9X_D3D_STATE_SOFTWARE) {
        shared->engine.engine_caps |= V9X_DD_ENGINE_CAP_D3D |
                                      V9X_DD_ENGINE_CAP_D3D_SOFTWARE;
        /*
         * And the system-memory permission, which must be set in both places
         * that stamp this word.
         *
         * It was added to v9x_dd_stamp_engine_caps alone at first, and this
         * function - which runs on every DirectDraw session setup and
         * rewrites engine_caps from scratch above - erased it every time. The
         * symptom was a setting that V9XHW.INI reported as `allowed` while
         * the engine went on refusing, which took a guest A/B and the
         * engine's new refusal counters to see
         * (docs\decisions\2026-09-10-software-d3d-system-memory-textures.md).
         * The header comment on the split says both callers must agree; this
         * is what that costs when they do not.
         */
        if (v9x_dd_d3d_soft_sysmem != V9X_FALSE) {
            shared->engine.engine_caps |=
                V9X_DD_ENGINE_CAP_D3D_SOFT_SYSMEM;
        }
        shared->engine.flags |= V9X_DD_ENGINE_VALID;
    }

    /* The vsync bits, outside the descriptor branch: the setting applies to
     * every chip, and a family with no flip simply never consults them.
     * Stamped here as well as in v9x_dd_stamp_engine_caps, for the reason
     * the system-memory bit above gives. */
    shared->engine.engine_caps |= v9x_dd_vsync_caps();
    shared->engine.engine_caps |=
        v9x_dd_ddi_caps(shared->engine.engine_caps);

    shared->engine.io_base = 0ul;
    shared->engine.crtc_index_port = 0ul;
    /* fault_inject is deliberately NOT cleared here. This runs on every
     * DirectDraw session setup, which is exactly between arming the injector
     * and the workload that is supposed to consume it, so clearing it made
     * the knob unusable. v9x_dd_block zeroes the whole block on allocation,
     * so it starts disarmed; after that the escape is the only writer and
     * the HAL's own consumption is the only decrementer. A forced timeout
     * acts on whichever bounded wait runs next, which is mode-independent. */
#ifdef V9X_TDFX_FAMILY
    v9x_hwc_restamp();
#endif
}

/*
 * NOTHING IS CLEARED HERE ANY MORE, and the line that was is worth recording.
 *
 * This function used to end by zeroing engine.reserved1 - a spare, cleared
 * because a spare should be. On 2026-09-16 reserved1 became gtt_linear_base
 * and a mechanical rename turned that line into one that erased a live
 * address on every framebuffer refresh, so the engine reported itself not
 * ready from the first mode change onward.
 *
 * The rename was mine and the line read correctly after it; what made it wrong
 * was the field's meaning, which no compiler checks.
 */

/*
 * Copy the mode-dependent DDHALINFO fields from the DLL-built mode table
 * and the framebuffer descriptor (mechanical field plumbing only).
 */
static void v9x_dd_refresh_info(void)
{
    V9X_DD_SHARED FAR *shared = v9x_dd_shared;
    V9X_DDHALINFO FAR *info;
    WORD index;

    if (shared == 0 || shared->driver_init_done == 0ul ||
        (shared->fb.flags & V9X_DD_FB_VALID) == 0ul) {
        return;
    }
    info = &shared->info;
    info->vmiData.fpPrimary = shared->fb.linear_base;
    info->vmiData.dwDisplayWidth = shared->fb.width;
    info->vmiData.dwDisplayHeight = shared->fb.height;
    info->vmiData.lDisplayPitch = (LONG)shared->fb.pitch;
    for (index = 0u; index < (WORD)shared->mode_count; ++index) {
        if (shared->modes[index].dwWidth == shared->fb.width &&
            shared->modes[index].dwHeight == shared->fb.height &&
            shared->modes[index].dwBPP == shared->fb.bits_per_pixel) {
            info->dwModeIndex = index;
            info->vmiData.ddpfDisplay.dwSize = sizeof(V9X_DDPIXELFORMAT);
            info->vmiData.ddpfDisplay.dwFlags = V9X_DDPF_RGB;
            if ((shared->modes[index].wFlags &
                 V9X_DDMODEINFO_PALETTIZED) != 0u) {
                info->vmiData.ddpfDisplay.dwFlags |=
                    V9X_DDPF_PALETTEINDEXED8;
            }
            info->vmiData.ddpfDisplay.dwRGBBitCount =
                shared->modes[index].dwBPP;
            info->vmiData.ddpfDisplay.dwRBitMask =
                shared->modes[index].dwRBitMask;
            info->vmiData.ddpfDisplay.dwGBitMask =
                shared->modes[index].dwGBitMask;
            info->vmiData.ddpfDisplay.dwBBitMask =
                shared->modes[index].dwBBitMask;
            break;
        }
    }
    shared->heaps[0].dwFlags = V9X_VIDMEM_ISLINEAR;
    shared->heaps[0].fpStart = shared->fb.linear_base + V9X_DD_HEAP_START;
#ifdef V9X_INTEL_GMA_FAMILY
    /* On a 4 KiB page from Sandy Bridge to Haswell, for the first back
     * buffer to start on one (v9x_request_back_buffer_blocks, ddhal_core.c);
     * the total below may then name up to a page too much. */
    if (v9x_dd_engine_type == V9X_DD_ENGINE_TYPE_INTEL_GEN75) {
        shared->heaps[0].fpStart =
            (shared->heaps[0].fpStart + 0xffful) & 0xfffff000ul;
    }
#endif
    shared->heaps[0].fpEnd =
        shared->fb.linear_base + shared->fb.vram_bytes - 1ul;
    shared->heaps[0].ddsCaps = 0ul;
    shared->heaps[0].ddsCapsAlt = 0ul;
    shared->heaps[0].lpHeap = 0ul;
    info->vmiData.dwNumHeaps = 1ul;
    /* DriverInit runs before the framebuffer descriptor is valid, so the
     * video-memory totals it computed were zero. The heap is known here. */
    info->ddCaps.dwVidMemTotal = shared->fb.vram_bytes - V9X_DD_HEAP_START;
    /*
     * The texture pool as heap 1, textures only: every other kind of
     * surface is excluded, in both passes. The 98 SE runtime honours the
     * restriction in allocation and in GetAvailableVidMem (measured, Phase 0
     * record, 2026-11-12). Render targets, Z buffers, flipping chains and
     * the primary stay in stolen memory.
     */
    if (shared->engine.pool_bytes != 0ul) {
        shared->heaps[1].dwFlags = V9X_VIDMEM_ISLINEAR;
        shared->heaps[1].fpStart =
            shared->fb.linear_base + shared->engine.pool_offset;
        shared->heaps[1].fpEnd = shared->heaps[1].fpStart +
                                 shared->engine.pool_bytes - 1ul;
        shared->heaps[1].ddsCaps =
            V9X_DDSCAPS_OFFSCREENPLAIN | V9X_DDSCAPS_PRIMARYSURFACE |
            V9X_DDSCAPS_BACKBUFFER | V9X_DDSCAPS_FLIP |
            V9X_DDSCAPS_ZBUFFER | V9X_DDSCAPS_3DDEVICE;
        shared->heaps[1].ddsCapsAlt = shared->heaps[1].ddsCaps;
        shared->heaps[1].lpHeap = 0ul;
        info->vmiData.dwNumHeaps = 2ul;
        info->ddCaps.dwVidMemTotal += shared->engine.pool_bytes;
    }
    info->ddCaps.dwVidMemFree = info->ddCaps.dwVidMemTotal;
    /*
     * The depths a Z buffer may be made at, which DirectDraw checks before it
     * allocates one. DriverInit set DDBD_16 before the chip was known; a
     * 32-bit one is added here for an engine that holds it, Gen3's D24X8,
     * Haswell's D24_UNORM_X8, the MGA-2164W's 32-bit Z, GCN's and Evergreen's
     * Z_24 (depth32_bits in d3d_i9xx.c, d3d_hsw.c, d3d_mga.c, d3d_vi.c and
     * d3d_eg.c;
     * docs\plans\32bpp-acceleration-and-3d.md). Of the MGA engine type
     * only the 2164W runs hardware Direct3D, which deep_z requires.
     */
    info->ddCaps.dwZBufferBitDepths = V9X_DDBD_16;
    if (v9x_d3d_mode_deep_z(v9x_dd_d3d_state,
                            v9x_dd_engine_type < 16ul &&
                                ((V9X_DD_DEEP_Z_ENGINES >>
                                  (unsigned)v9x_dd_engine_type) & 1u) != 0u
                                ? V9X_TRUE : V9X_FALSE) != V9X_FALSE) {
        info->ddCaps.dwZBufferBitDepths |= V9X_DDBD_32;
    }

    /* 16:16 far aliases DDRAW16 dereferences. */
    info->lpDDCallbacks = &shared->dd_callbacks;
    info->lpDDSurfaceCallbacks = &shared->surface_callbacks;
    info->lpDDPaletteCallbacks = &shared->palette_callbacks;
    info->vmiData.pvmList = &shared->heaps[0];
    info->lpModeInfo = &shared->modes[0];
    info->lpdwFourCC = 0;
    /* DDRAW16 identifies the HAL by the selector which owns its callback
     * tables (Win98 DDK S3 sample: SELECTOROF(&sData)), not by the flat
     * image base of the 32-bit companion DLL. */
    info->hInstance = (DWORD)SELECTOROF((LPVOID)&v9x_dd_shared);
    /* DriverInit supplies the flat DX5 extension callback. Preserve it when
     * refreshing the mode-dependent fields before SetInfo. */
    info->lpPDevice = v9x_dd_active_pdevice();
    shared->dd_callbacks.DestroyDriver =
        (V9X_DD_CODE_PTR)v9x_dd_destroy_driver;
}

WORD FAR PASCAL V9xDdCreateDriverObject(WORD reset)
{
    WORD result;
    WORD index;

    if (v9x_dd_set_info == 0) {
        v9x_dd_trace("setinfo-callback-missing");
        return 0u;
    }
    if (v9x_dd_block() == 0) {
        return 0u;
    }
    v9x_dd_trace_event(V9X_TRACE_DD16_CREATEOBJECT, (DWORD)reset);
    /* Refill on every driver-object refresh, not just at allocation: a live
     * mode switch can move the desktop onto a row the previous subset cut,
     * and the fill is what guarantees the active row a slot. */
    v9x_dd_fill_modes(v9x_dd_shared);
    v9x_dd_refresh_framebuffer();
    v9x_dd_refresh_info();
    if (v9x_dd_shared->driver_init_done == 0ul) {
        /* DriverInit has not filled the content yet; DDRAW retries via
         * the DDCREATEDRIVEROBJECT escape after loading V9XHAL.DLL. */
        v9x_dd_trace("driverinit-pending");
        return 0u;
    }
    /* DDRAW16 retains these 16:16 tables after SetInfo. Keep them in the
     * display driver's DGROUP exactly like the Windows 98 S3 sample; the
     * separately allocated shared selector remains only 16/32-bit state. */
    v9x_dd_copy(&v9x_dd_info16, &v9x_dd_shared->info,
                sizeof(v9x_dd_info16));
    v9x_dd_copy(&v9x_dd_callbacks16, &v9x_dd_shared->dd_callbacks,
                sizeof(v9x_dd_callbacks16));
    v9x_dd_copy(&v9x_dd_surface_callbacks16,
                &v9x_dd_shared->surface_callbacks,
                sizeof(v9x_dd_surface_callbacks16));
    v9x_dd_copy(&v9x_dd_palette_callbacks16,
                &v9x_dd_shared->palette_callbacks,
                sizeof(v9x_dd_palette_callbacks16));
    v9x_dd_copy(&v9x_dd_heap16[0], &v9x_dd_shared->heaps[0],
                sizeof(v9x_dd_heap16));
    for (index = 0u; index < (WORD)v9x_dd_shared->mode_count; ++index) {
        v9x_dd_copy(&v9x_dd_modes16[index], &v9x_dd_shared->modes[index],
                    sizeof(v9x_dd_modes16[index]));
    }
    v9x_dd_info16.lpDDCallbacks = &v9x_dd_callbacks16;
    v9x_dd_info16.lpDDSurfaceCallbacks = &v9x_dd_surface_callbacks16;
    v9x_dd_info16.lpDDPaletteCallbacks = &v9x_dd_palette_callbacks16;
    /* The execute-buffer table, a 16:16 pointer into the shared block (a
     * DGROUP copy as above put intel-gma's _TEXT over its budget). A flat
     * address here reached no callback (Phase 0 run D). The HAL clears
     * its flags where the engine does not place buffers (ddhal_core.c),
     * and the narrowing below nulls it without Direct3D. */
    v9x_dd_info16.lpDDExeBufCallbacks =
        &v9x_dd_shared->execute_buffer_callbacks;
#ifdef V9X_INTEL_GMA_FAMILY
    /* Haswell's DXT FourCCs, for DirectDraw 7 (v9x_dd_fourcc16): built only
     * where a Haswell can be, for the other families' _TEXT budget. */
    if (v9x_dd_engine_type == V9X_DD_ENGINE_TYPE_INTEL_GEN75 &&
        (v9x_dd_shared->engine.engine_caps & V9X_DD_ENGINE_CAP_D3D) != 0ul) {
        v9x_dd_info16.ddCaps.dwNumFourCCCodes = 3ul;
        v9x_dd_info16.lpdwFourCC = &v9x_dd_fourcc16[0];
    }
#endif
    v9x_dd_info16.vmiData.pvmList = &v9x_dd_heap16[0];
    v9x_dd_info16.lpModeInfo = &v9x_dd_modes16[0];
    v9x_dd_info16.hInstance =
        (DWORD)SELECTOROF((LPVOID)&v9x_dd_info16);

    /* DDI 8: the runtime asks GetDriverInfo2 only of a description with
     * this flag (docs\specifications\ddi8-on-win9x.md section 1). DriverInit
     * never sets it, and only an engine with D3D is stamped DDI8, so it is
     * added here for that engine alone. */
    if ((v9x_dd_shared->engine.engine_caps & V9X_DD_ENGINE_CAP_D3D_DDI8) !=
        0ul) {
        v9x_dd_info16.dwFlags |= V9X_DDHALINFO_GETDRIVERINFO2;
    }

    /* An overlay, on the Cezanne alone: DCN 2.1's pipe 1 above the desktop
     * (docs\plans\ati-cezanne-dcn21-overlay.md, ddhal_overlay.c). Every
     * engine_caps bit is taken, and the Cezanne is the only ATI_SOC15
     * engine; its scanout code is gated the same way. One visible
     * overlay, rows in 256-byte steps (the scanout's rule), and a stretch
     * the scaler takes on any desktop the panel shows: 16 up and 4 down on
     * the panel (Linux dcn21_resource.c), with pipe 0's own stretch between
     * 1 and 4, so 1/4 to 4 times on the desktop. Compiled into the ATI
     * family alone: in every family it put Intel's _TEXT 35 bytes past its
     * budget (57,379 of 57,344). */
#ifdef V9X_ATI_FAMILY
    if (v9x_dd_shared->engine.engine_type == V9X_DD_ENGINE_TYPE_ATI_SOC15 &&
        (v9x_dd_shared->engine.engine_caps & V9X_DD_ENGINE_CAP_FLIP) != 0ul) {
        v9x_dd_info16.ddCaps.dwCaps |= V9X_DDCAPS_OVERLAY |
                                       V9X_DDCAPS_OVERLAYSTRETCH |
                                       V9X_DDCAPS_ALIGNSTRIDE;
        v9x_dd_info16.ddCaps.ddsCaps |= V9X_DDSCAPS_OVERLAY;
        v9x_dd_info16.ddCaps.dwMaxVisibleOverlays = 1ul;
        v9x_dd_info16.ddCaps.dwAlignStrideAlign = 256ul;
        v9x_dd_info16.ddCaps.dwMinOverlayStretch = 250ul;
        v9x_dd_info16.ddCaps.dwMaxOverlayStretch = 4000ul;
        v9x_dd_info16.ddCaps.dwFXCaps |= V9X_DDFXCAPS_OVERLAYSTRETCHX |
                                         V9X_DDFXCAPS_OVERLAYSTRETCHY |
                                         V9X_DDFXCAPS_OVERLAYSHRINKX |
                                         V9X_DDFXCAPS_OVERLAYSHRINKY;
    }
#endif

    /* The shared HAL binary describes the ViRGE feature set. A family whose
     * engine does not claim D3D keeps the scanout and vertical-blank services
     * but has neither the new-MMIO window nor the S3D engine, so the
     * description handed to DDRAW is narrowed here - on the DGROUP copy only,
     * leaving the shared block's full description intact for the 32-bit side.
     *
     * Driven by engine_caps rather than by a build-time define: the 16-bit
     * side is the capability authority, so a family that does not claim D3D
     * cannot have it advertised on its behalf. */
    if ((v9x_dd_shared->engine.engine_caps & V9X_DD_ENGINE_CAP_D3D) == 0ul) {
    /* The flag goes with the entry point: DriverInit sets GETDRIVERINFOSET
     * for every family, and a flag naming a nulled entry is not a
     * description to hand DDRAW. On its own this was not what SetInfo
     * refused; see the surface callbacks below. */
    v9x_dd_info16.dwFlags &= ~V9X_DDHALINFO_GETDRIVERINFOSET;
    v9x_dd_info16.GetDriverInfo = 0;
    v9x_dd_info16.lpD3DGlobalDriverData = 0ul;
    v9x_dd_info16.lpD3DHALCallbacks = 0ul;
    v9x_dd_info16.lpDDExeBufCallbacks = 0;
    /* Only the Direct3D bit differs from the shared description; the blitter
     * caps and the dwRops table it depends on are set once in DriverInit and
     * carried through by the copy above. */
    v9x_dd_info16.ddCaps.dwCaps = V9X_DDCAPS_GDI | V9X_DDCAPS_BLT |
        V9X_DDCAPS_BLTCOLORFILL | V9X_DDCAPS_COLORKEY;
    v9x_dd_info16.ddCaps.ddsCaps =
        V9X_DDSCAPS_OFFSCREENPLAIN | V9X_DDSCAPS_FLIP |
        V9X_DDSCAPS_PRIMARYSURFACE | V9X_DDSCAPS_COMPLEX;
    /*
     * The surface callbacks are NOT narrowed, and must not be. This block
     * used to rewrite their dwFlags to the August 2026 list, which lacked
     * SETCOLORKEY because ea25f58 (2026-09-03) added it later to the shared
     * set, pointer and all. Dropping the flag while the pointer stood made
     * DDHAL_SetInfo return FALSE, and every chip without D3D has run on
     * DirectDraw's emulation since 0.7.0. Bisected on A8U4I5 by narrowing
     * one field at a time: only the callback-flag rewrite fails
     * (docs\issues\2026-10-02-directdraw-hal-refused-without-d3d-capability.md).
     * None of these callbacks is Direct3D; each declines what it cannot do.
     */
    }

    v9x_dd_trace_event(6u, v9x_dd_callbacks16.dwFlags);
    v9x_dd_trace_event(7u, (DWORD)v9x_dd_callbacks16.WaitForVerticalBlank);
    v9x_dd_trace_event(8u, v9x_dd_info16.ddCaps.dwCaps);
    v9x_dd_trace_event(9u, v9x_dd_info16.ddCaps.ddsCaps);
    result = v9x_dd_set_info(&v9x_dd_info16, reset);
    v9x_dd_trace_event((WORD)(V9X_TRACE_DD16_CREATEOBJECT |
                              V9X_DD_TRACE_EXIT_FLAG),
                       (DWORD)result);
    v9x_serial_write(result != 0u ? "V9X-DD setinfo-ok\r\n"
                                  : "V9X-DD setinfo-fail\r\n");
    if (result != 0u) {
        v9x_dd_trace_good("setinfo-ok");
    } else {
        v9x_dd_trace("setinfo-fail");
    }
    return result;
}

void FAR PASCAL V9xDdInvalidate(void)
{
    if (v9x_dd_shared != 0) {
        v9x_dd_shared->fb.flags &= ~V9X_DD_FB_VALID;
        v9x_dd_shared->engine.flags &= ~V9X_DD_ENGINE_VALID;
        /* Disable frees the shadow right after this. */
        v9x_dd_shared->shadow_linear = 0ul;
#ifdef V9X_SCREEN_SHADOW
        v9x_shadow16_attach_stale(0, 0, 0, 0, 0);
        v9x_shadow16_attach_present(0, 0, 0ul);
#endif
#ifdef V9X_CONVERT_16BPP
        v9x_dd_shared->convert_screen = 0ul;
#endif
#ifdef V9X_TDFX_FAMILY
        v9x_hwc_restamp();
#endif
    }
}

static LONG v9x_dd_command(V9X_DCICMD FAR *command, LPVOID output)
{
    switch (command->dwCommand) {
    case V9X_DDCREATEDRIVEROBJECT:
        if (V9xDdCreateDriverObject(0u) == 0u) {
            return 0;
        }
        if (output != 0) {
            *(DWORD FAR *)output =
                (DWORD)SELECTOROF((LPVOID)&v9x_dd_shared);
        }
        return 1;
    case V9X_DDGET32BITDRIVERNAME:
        if (v9x_dd_block() == 0 || output == 0) {
            return 0;
        }
        {
            static const char name[] = "V9XHAL.DLL";
            static const char entry[] = "DriverInit";
            V9X_DD32BITDRIVERDATA FAR *data =
                (V9X_DD32BITDRIVERDATA FAR *)output;
            WORD index;

            for (index = 0u; index < sizeof(data->szName); ++index) {
                data->szName[index] =
                    index < sizeof(name) ? name[index] : '\0';
            }
            for (index = 0u; index < sizeof(data->szEntryPoint); ++index) {
                data->szEntryPoint[index] =
                    index < sizeof(entry) ? entry[index] : '\0';
            }
            data->dwContext = V9xDdSharedLinear();
        }
        v9x_dd_trace_event(V9X_TRACE_DD16_GET32BITNAME, 0ul);
        v9x_serial_write("V9X-DD get32bitname\r\n");
        v9x_dd_trace_good("get32bitname");
        return 1;
    case V9X_DDNEWCALLBACKFNS:
        {
            V9X_DDHALDDRAWFNS FAR *fns =
                (V9X_DDHALDDRAWFNS FAR *)command->dwParam1;

            if (fns == 0) {
                return 0;
            }
            v9x_dd_set_info = (V9X_SETINFO_FN)fns->lpSetInfo;
        }
        v9x_dd_trace_event(V9X_TRACE_DD16_NEWCALLBACKFNS, 0ul);
        v9x_serial_write("V9X-DD newcallbackfns\r\n");
        v9x_dd_trace_good("newcallbackfns");
        return 1;
    case V9X_DDARMFRAME:
        /* Ask the scanout for a fresh frame capture. One counter bump; the
         * 32-bit sampler notices the change on its next sampled flip and
         * replaces the retained image only once a new one is written. */
        if (v9x_dd_block() == 0) {
            return 0;
        }
        ++v9x_dd_shared->d3d_diagnostics.frame_cover_request;
        return 1;
    case V9X_DDGRABFRAMES:
        /* Arm the flip-path frame grab (frame_grab.h): every dwParam1-th
         * flip, dwParam2 times. Plain stores; the 32-bit flip path counts
         * down and writes the files. The results of the last arming are
         * cleared so a reader never pairs them with this one. */
        if (v9x_dd_block() == 0) {
            return 0;
        }
        {
            V9X_D3D_DIAGNOSTICS FAR *d =
                &v9x_dd_shared->d3d_diagnostics;
            DWORD interval = command->dwParam1 != 0ul
                ? command->dwParam1 : 1ul;
            DWORD count = command->dwParam2;
            WORD index;

            if (count > (DWORD)V9X_D3D_FRAME_GRAB_FILES) {
                count = (DWORD)V9X_D3D_FRAME_GRAB_FILES;
            }
            d->frame_grab_remaining = 0ul;
            d->frame_grab_written = 0ul;
            d->frame_grab_status = 0ul;
            for (index = 0u; index < V9X_D3D_FRAME_GRAB_FILES; ++index) {
                d->frame_grab_sequence[index] = 0ul;
                d->frame_grab_offset[index] = 0ul;
            }
            d->frame_grab_interval = interval;
            d->frame_grab_countdown = interval;
            d->frame_grab_remaining = count;
        }
        return 1;

    case V9X_DDFLUSHVARIANT:
        /* The HD 4600 batch builder's omit mask, for the variant runs of
         * docs\plans\intel-haswell-batch-cost.md. A plain store the HAL
         * reads before each batch it builds. */
        if (v9x_dd_block() == 0) {
            return 0;
        }
        v9x_dd_shared->hsw_flush_omit = command->dwParam1;
        return 1;
    case V9X_DDGETTRACE:
        /* Copy a snapshot of the trace state for the diagnostics tool.
         * Byte copy keeps the 16-bit build free of runtime helpers. */
        if (v9x_dd_block() == 0 || output == 0) {
            return 0;
        }
        {
            V9X_DD_TRACE_SNAPSHOT FAR *snapshot =
                (V9X_DD_TRACE_SNAPSHOT FAR *)output;
            const BYTE FAR *source;
            BYTE FAR *destination;
            WORD index;

            snapshot->dwSize = sizeof(V9X_DD_TRACE_SNAPSHOT);
            snapshot->abi = v9x_dd_shared->abi;
            snapshot->driver_init_done = v9x_dd_shared->driver_init_done;
            source = (const BYTE FAR *)&v9x_dd_shared->fb;
            destination = (BYTE FAR *)&snapshot->fb;
            for (index = 0u; index < sizeof(V9X_DD_FRAMEBUFFER); ++index) {
                destination[index] = source[index];
            }
            source = (const BYTE FAR *)&v9x_dd_shared->engine;
            destination = (BYTE FAR *)&snapshot->engine;
            for (index = 0u; index < sizeof(V9X_DD_ENGINE); ++index) {
                destination[index] = source[index];
            }
            source = (const BYTE FAR *)&v9x_dd_shared->d3d_diagnostics;
            destination = (BYTE FAR *)&snapshot->d3d;
            for (index = 0u; index < sizeof(V9X_D3D_DIAGNOSTICS); ++index) {
                destination[index] = source[index];
            }
            source = (const BYTE FAR *)&v9x_dd_shared->trace;
            destination = (BYTE FAR *)&snapshot->trace;
            for (index = 0u; index < sizeof(V9X_DD_TRACE); ++index) {
                destination[index] = source[index];
            }
            source = (const BYTE FAR *)&v9x_dd_shared->census;
            destination = (BYTE FAR *)&snapshot->census;
            for (index = 0u; index < sizeof(V9X_D3D_DRAW_CENSUS); ++index) {
                destination[index] = source[index];
            }
            source = (const BYTE FAR *)&v9x_dd_shared->identity;
            destination = (BYTE FAR *)&snapshot->identity;
            for (index = 0u; index < sizeof(struct v9x_diag_identity);
                 ++index) {
                destination[index] = source[index];
            }
        }
        return 1;
    case V9X_DDGETCOUNTS:
        /* The probe's compact counter view (probe_counts.h): a handful of
         * DWORDs the probe reads before and after each cell so a refusal,
         * a skipped blend or a reset lands beside the pixel it affected.
         * Field by field rather than a byte copy, because the two structs
         * are different shapes on purpose. */
        if (v9x_dd_block() == 0 || output == 0) {
            return 0;
        }
        {
            V9X_PROBE_COUNTS FAR *counts = (V9X_PROBE_COUNTS FAR *)output;
            const V9X_D3D_DIAGNOSTICS FAR *d3d =
                &v9x_dd_shared->d3d_diagnostics;

            counts->dwSize = sizeof(V9X_PROBE_COUNTS);
            counts->render_primitive_calls = d3d->render_primitive_calls;
            counts->texture_refused = d3d->texture_refused_format +
                                      d3d->texture_refused_shape +
                                      d3d->texture_refused_other;
            counts->blend_skipped = d3d->blend_skipped;
            counts->engine_resets = v9x_dd_shared->engine.reset_count;
            counts->engine_idle_timeouts = v9x_dd_shared->engine.idle_timeouts;
            counts->engine_fifo_timeouts = v9x_dd_shared->engine.fifo_timeouts;
            counts->done_missing = d3d->done_missing;
            counts->texture_green_draws = d3d->texture_green_draws;
            counts->color_key_draws = d3d->color_key_draws;
            counts->texture_alpha_draws = d3d->texture_alpha_draws;
            /* From the trace ring's per-id enter count, because the
             * diagnostics block has no room left: see probe_counts.h. */
            counts->set_render_target_calls =
                v9x_dd_shared->trace.counters[V9X_TRACE_D3D_SETRENDERTARGET];
            counts->depth_offered = d3d->depth_offered;
            counts->depth_accepted = d3d->depth_accepted;
            counts->context_creates = d3d->context_creates;
            counts->context_destroys = d3d->context_destroys;
            counts->target_offset = d3d->target_offset;
            counts->target_pitch = d3d->target_pitch;
            counts->texture_creates = d3d->texture_creates;
            counts->texture_destroys = d3d->texture_destroys;
        }
        return 1;
    case V9X_DDFAULTINJECT:
        /* Arm the 32-bit side's engine fault injector. Writing the count is
         * the whole operation: this side never touches the engine, and the
         * HAL decrements it as the forced timeouts are consumed. */
        if (v9x_dd_block() == 0) {
            return 0;
        }
        v9x_dd_shared->engine.fault_inject = command->dwParam1;
        v9x_dd_trace("faultinject");
        return 1;
    case V9X_DDVERSIONINFO:
        if (output != 0) {
            V9X_DDVERSIONDATA FAR *version =
                (V9X_DDVERSIONDATA FAR *)output;

            version->dwHALVersion = V9X_DD_RUNTIME_VERSION;
            version->dwReserved1 = 0ul;
            version->dwReserved2 = 0ul;
        }
        return 1;
    default:
        return 0;
    }
}

/*
 * The two GDI acceleration escapes.
 *
 * Served on every family, including one with no DirectDraw HAL at all, and so
 * deliberately outside the target guard below: GDI acceleration is a display
 * driver service, its code links into all four binaries, and its counters are
 * the only evidence that a primitive fired rather than declined. A harness
 * that could not read them on an engine-less family could not tell "declined
 * correctly" from "never reached", which is the whole failure mode the /accel
 * phase exists to detect.
 */
static LONG v9x_gdi_command(V9X_DCICMD FAR *command, LPVOID output)
{
    switch (command->dwCommand) {
    case V9X_GDIGETSTATS:
        return v9x_gdi_accel_stats(output) != 0u ? 1 : 0;
    case V9X_GDIFAULTINJECT:
        return v9x_gdi_accel_fault_inject(command->dwParam1) != 0u ? 1 : 0;
    case V9X_GDITEXTDUMP:
        return v9x_gdi_accel_text_dump(output) != 0u ? 1 : 0;
    case V9X_GDITEXTPROBE:
        return v9x_gdi_accel_text_probe(command->dwParam1) != 0u ? 1 : 0;
    default:
        return 0;
    }
}

/*
 * OpenGL's discovery escape (docs\plans\opengl-1.1-icd.md).
 *
 * OPENGL32.DLL asks QUERYESCSUPPORT for OPENGL_GETINFO and, told yes, issues
 * it to learn which value under the OpenGLDrivers registry key names the
 * ICD. The answer is "Velocity9x" when this family advertises Direct3D - the
 * same capability decision the DirectDraw HAL publishes on, so a family with
 * no engine, or one whose Direct3D the settings page turned off, is never
 * asked for an ICD it cannot serve and the system's generic renderer takes
 * over as if this driver had never answered. No INI key: the D3D decision is
 * the OpenGL decision.
 *
 * The layout written is the one vendor drivers on 9x were measured to
 * return (win9x_ddraw_abi.h, V9X_OPENGL_GETINFO). The trace events record
 * what was asked, whether a buffer came with it and what its first DWORD
 * held before the driver wrote, which is the Phase 0.1 measurement.
 */
static int v9x_dd_opengl_advertised(void)
{
    if (v9x_dd_block() == 0) {
        return 0;
    }
    /* The RTX 3080's engine has no render interface yet, which the ICD
     * draws through (Step 6 of docs\plans\nvidia-ga102-3d.md). */
    if (v9x_dd_shared->engine.engine_type == V9X_DD_ENGINE_TYPE_GA102 &&
        (v9x_dd_shared->engine.engine_caps &
         V9X_DD_ENGINE_CAP_D3D_SOFTWARE) == 0ul) {
        return 0;
    }
    return (v9x_dd_shared->engine.engine_caps & V9X_DD_ENGINE_CAP_D3D) != 0ul
        ? 1 : 0;
}

static LONG v9x_dd_opengl_query(void)
{
    int advertised = v9x_dd_opengl_advertised();

    v9x_dd_trace_event(V9X_TRACE_DD16_OPENGL_QUERY, advertised ? 1ul : 0ul);
    v9x_serial_write(advertised ? "V9X-DD opengl-query yes\r\n"
                                : "V9X-DD opengl-query no\r\n");
    return advertised ? 1 : 0;
}

static LONG v9x_dd_opengl_getinfo(LPVOID output)
{
    V9X_OPENGL_GETINFO_DATA FAR *info = (V9X_OPENGL_GETINFO_DATA FAR *)output;
    const char *name = V9X_OPENGL_DRIVER_NAME;
    DWORD found = output != 0 ? info->version : 0xFFFFFFFFul;
    WORD index;

    v9x_dd_trace_event(V9X_TRACE_DD16_OPENGL_GETINFO, found);
    if (output == 0 || !v9x_dd_opengl_advertised()) {
        v9x_serial_write("V9X-DD opengl-getinfo refused\r\n");
        return 0;
    }
    info->version = V9X_OPENGL_INFO_VERSION;
    info->driver_version = V9X_OPENGL_DRIVER_VERSION;
    for (index = 0u; index < V9X_OPENGL_NAME_BYTES; ++index) {
        info->dll[index] = *name;
        if (*name != '\0') {
            ++name;
        }
    }
    v9x_serial_write("V9X-DD opengl-getinfo Velocity9x\r\n");
    return 1;
}

#ifdef V9X_TDFX_FAMILY
/*
 * 3dfx Glide's escapes (docs\plans\3dfx-vsa100-glide-ext-hwc.md, step 1):
 * EXT_HWC and EXT_HWC_OLD carry a 64-byte request whose second DWORD is the
 * sub-function; QUERYESCMODE carries one DWORD (vsa100-ext-hwc.md, section
 * 2). This step records each call in C:\V9XDIAG\V9XHWC.INI and declines it,
 * which is what Glide sees from a driver without them.
 *
 * The request is read only as far as its selector's limit allows: GDI hands
 * the buffer over as a 16:16 pointer, and a read past a short one would
 * fault inside the display driver.
 */
#define V9X_EXT_HWC             0x3df3u
#define V9X_EXT_HWC_OLD         0x0fd3u
#define V9X_QUERYESCMODE        0x8001u
#define V9X_HWC_REQUEST_DWORDS  16u
#define V9X_HWC_LOG_CALLS       32u
#define V9X_DIAG_HWC_INI        V9X_DIAG_PATH("V9XHWC.INI")

static WORD v9x_hwc_calls = 0u;
/* Every call counted, per escape, past the logged ones. */
static DWORD v9x_hwc_count_hwc = 0ul;
static DWORD v9x_hwc_count_query = 0ul;
static DWORD v9x_hwc_count_support = 0ul;

static void v9x_hwc_hex(char *text, DWORD value)
{
    static const char digits[] = "0123456789ABCDEF";
    WORD index;

    for (index = 0u; index < 8u; ++index) {
        text[index] = digits[(WORD)(value >> ((7u - index) * 4u)) & 15u];
    }
    text[8] = '\0';
}

/* DWORDs of the buffer readable from its offset, at most the request. */
static WORD v9x_hwc_readable(LPVOID buffer)
{
    DWORD limit;
    WORD offset = (WORD)(DWORD)buffer;
    WORD dwords;

    if (buffer == 0) {
        return 0u;
    }
    limit = GetSelectorLimit((UINT)((DWORD)buffer >> 16));
    if (limit < (DWORD)offset + 3ul) {
        return 0u;
    }
    dwords = (WORD)((limit - (DWORD)offset + 1ul) / 4ul);
    return dwords < V9X_HWC_REQUEST_DWORDS ? dwords
                                           : (WORD)V9X_HWC_REQUEST_DWORDS;
}

static LONG v9x_hwc_log(WORD function, WORD queried, LPVOID input,
                        LPVOID output)
{
    char line[200];
    char key[12];
    char number[9];
    WORD dwords;
    WORD index;
    WORD at;

    if (queried != 0u) {
        ++v9x_hwc_count_support;
    } else if (function == V9X_QUERYESCMODE) {
        ++v9x_hwc_count_query;
    } else {
        ++v9x_hwc_count_hwc;
    }
    /* The totals every 64 calls past the logged ones, so a loop shows as a
     * growing count without an INI write on every call. */
    if (v9x_hwc_calls >= V9X_HWC_LOG_CALLS) {
        if (((v9x_hwc_count_hwc + v9x_hwc_count_query +
              v9x_hwc_count_support) & 63ul) == 0ul) {
            v9x_hwc_hex(number, v9x_hwc_count_hwc);
            v9x_debug16_write("Velocity9xHwc", "TotalExtHwc", number,
                                      V9X_DIAG_HWC_INI);
            v9x_hwc_hex(number, v9x_hwc_count_query);
            v9x_debug16_write("Velocity9xHwc", "TotalQueryEscMode",
                                      number, V9X_DIAG_HWC_INI);
            v9x_hwc_hex(number, v9x_hwc_count_support);
            v9x_debug16_write("Velocity9xHwc", "TotalQuerySupport",
                                      number, V9X_DIAG_HWC_INI);
        }
        return 0;
    }

    /* esc=<function> [q=<queried escape>] out=<0|1> n=<dwords> then the
     * request DWORDs in hex. */
    lstrcpy(line, "esc=");
    v9x_hwc_hex(number, function);
    lstrcat(line, number + 4);
    if (queried != 0u) {
        lstrcat(line, " q=");
        v9x_hwc_hex(number, queried);
        lstrcat(line, number + 4);
    }
    lstrcat(line, output != 0 ? " out=1 n=" : " out=0 n=");
    dwords = queried != 0u ? 0u : v9x_hwc_readable(input);
    if (function == V9X_QUERYESCMODE && dwords > 1u) {
        dwords = 1u;
    }
    v9x_hwc_hex(number, dwords);
    lstrcat(line, number + 6);
    at = (WORD)lstrlen(line);
    for (index = 0u; index < dwords && at + 10u < sizeof(line); ++index) {
        line[at++] = ' ';
        v9x_hwc_hex(line + at, ((DWORD FAR *)input)[index]);
        at += 8u;
    }
    line[at] = '\0';

    lstrcpy(key, "Call");
    v9x_hwc_hex(number, v9x_hwc_calls);
    lstrcat(key, number + 6);
    v9x_debug16_write("Velocity9xHwc", key, line, V9X_DIAG_HWC_INI);
    ++v9x_hwc_calls;
    v9x_hwc_hex(number, v9x_hwc_calls);
    v9x_debug16_write("Velocity9xHwc", "Calls", number,
                              V9X_DIAG_HWC_INI);
    return 0;
}

/*
 * QUERYESCMODE sub-function 3, QUERYDEVNODE: the display adapter's devnode
 * in the first DWORD of a 12-byte reply (dwDevNode, dwValidDefGamma, then a
 * gamma byte; vsa100-ext-hwc.md section 2). 3dfx's shipped Glide asks this
 * before anything else and, declined, never sends EXT_HWC at all: it showed
 * its empty error box after 64-127 of these and no EXT_HWC call (A8U4I5,
 * boots 416-417). The devnode is the VDD's, from the same
 * VDD_GET_DISPLAY_CONFIG call Enable makes; no default gamma is offered.
 */
#include "win9x_display_abi.h"

#define V9X_QUERYDEVNODE        3ul
#define V9X_QDEVNODE_BYTES      12u

extern WORD FAR PASCAL V9xVddGetDisplayConfig(V9X_DISPLAY_INFO FAR *);

static LONG v9x_hwc_query_devnode(LPVOID input, LPVOID output)
{
    V9X_DISPLAY_INFO display_info;
    BYTE *bytes = (BYTE *)&display_info;
    DWORD FAR *reply = (DWORD FAR *)output;
    WORD index;

    if (input == 0 || v9x_hwc_readable(input) == 0u ||
        *(DWORD FAR *)input != V9X_QUERYDEVNODE || output == 0 ||
        GetSelectorLimit((UINT)((DWORD)output >> 16)) <
            (DWORD)(WORD)(DWORD)output + V9X_QDEVNODE_BYTES - 1ul) {
        return 0;
    }
    for (index = 0u; index < sizeof(display_info); ++index) {
        bytes[index] = 0u;
    }
    if (V9xVddGetDisplayConfig(&display_info) == 0u ||
        display_info.device_node == 0ul) {
        return 0;
    }
    reply[0] = display_info.device_node;
    reply[1] = 0ul;
    ((BYTE FAR *)output)[8] = 0u;
    return 1;
}

/*
 * EXT_HWC itself (plan step 2): the request copied in as far as its
 * selector allows, the answer from tdfx_hwc.c, the reply copied out only
 * into a buffer at least 44 bytes long. BAR0's and BAR1's first 32 MiB are
 * mapped by the mini-VDD only when Glide asks for linear addresses. fbRam
 * is the memory below the desktop (tdfx_hw16.c), so Glide's command FIFO
 * and buffers stay clear of GDI's drawing
 * (docs\issues\2026-10-12-glide-cmdfifo-overlaps-the-desktop.md).
 *
 * Exclusive take and release (step 3) move the engine between Glide and the
 * driver: on take, GDI drains and declines every primitive, and the HAL
 * loses V9X_DD_ENGINE_VALID, so both draw with the CPU; on release both get
 * back what they had. Release is at RLSEXCLUSIVE, which Glide sends after
 * its own idle wait and before its mode set back to the desktop, so the
 * engine is no longer Glide's by then. A killed Glide process never
 * releases, and the engine stays withheld until the next boot: the CPU
 * draws everything, slower and correct.
 */
#include "velocity9x/tdfx_hwc.h"

static struct v9x_tdfx_hwc_hold v9x_hwc_hold;

static void v9x_hwc_restamp(void)
{
    if (v9x_dd_shared == 0) {
        return;
    }
    v9x_dd_shared->engine.flags = v9x_tdfx_hwc_hold_restamp(
        &v9x_hwc_hold, v9x_dd_shared->engine.flags, V9X_DD_ENGINE_VALID);
}

/*
 * The evidence for a hold, in V9XHWC.INI: the HAL's engine flags (VALID is
 * bit 0) and GDI's engine counters at a stage of the exclusive. Fills and
 * copies flat between Taken and BeforeRelease, with DeclineDisabled rising,
 * is GDI staying off the engine while Glide had it. Static, not on the
 * caller's stack: the statistics block is several hundred bytes.
 */
static V9X_GDI_STATS v9x_hwc_gdi_stats;

static void v9x_hwc_record_value(const char *stage, const char *name,
                                 DWORD value)
{
    char key[40];
    char number[9];

    lstrcpy(key, stage);
    lstrcat(key, name);
    v9x_hwc_hex(number, value);
    v9x_debug16_write("Velocity9xHwc", key, number, V9X_DIAG_HWC_INI);
}

static void v9x_hwc_record_engine(const char *stage)
{
    v9x_hwc_record_value(stage, "EngineFlags",
                         v9x_dd_shared != 0 ? v9x_dd_shared->engine.flags
                                            : 0xfffffffful);
    if (v9x_gdi_accel_stats(&v9x_hwc_gdi_stats) == 0u) {
        return;
    }
    v9x_hwc_record_value(stage, "GdiFills", v9x_hwc_gdi_stats.fills);
    v9x_hwc_record_value(stage, "GdiCopies", v9x_hwc_gdi_stats.copies);
    v9x_hwc_record_value(stage, "GdiDeclineDisabled",
                         v9x_hwc_gdi_stats.decline_disabled);
}

/* Take or release, for both clients of the engine. The HAL's share exists
 * only once DirectDraw has made the shared block; GDI's always. */
static void v9x_hwc_exclusive(v9x_u32 action)
{
    if (action == V9X_TDFX_HWC_ACTION_TAKE) {
        v9x_gdi_accel_hold(1u);
    }
    if (v9x_dd_shared != 0) {
        v9x_dd_shared->engine.flags = v9x_tdfx_hwc_hold_apply(
            &v9x_hwc_hold, action, v9x_dd_shared->engine.flags,
            V9X_DD_ENGINE_VALID);
    } else {
        (void)v9x_tdfx_hwc_hold_apply(&v9x_hwc_hold, action, 0ul,
                                      V9X_DD_ENGINE_VALID);
    }
    if (action == V9X_TDFX_HWC_ACTION_RELEASE) {
        v9x_gdi_accel_hold(0u);
    }
}

#define V9X_HWC_REPLY_BYTES     (V9X_TDFX_HWC_REPLY_DWORDS * 4u)

extern WORD FAR PASCAL V9xPciReadTdfxMmioBar(DWORD FAR *base);
extern WORD FAR PASCAL V9xMiniTdfxBar0Map(DWORD bar0, DWORD FAR *linear);
extern WORD FAR PASCAL V9xMiniTdfxBar1Map(DWORD bar1, DWORD FAR *linear);
/* tdfx_hw16.c: where the desktop was placed, and Glide's share below it. */
extern unsigned long v9x_tdfx_desktop_offset(void);
extern unsigned long v9x_tdfx_glide_bytes(void);

static LONG v9x_hwc_answer(LPVOID input, LPVOID output)
{
    struct v9x_tdfx_hwc_device device;
    struct v9x_tdfx_hwc_answer answer;
    v9x_u32 request[V9X_TDFX_HWC_REQUEST_DWORDS];
    WORD dwords = v9x_hwc_readable(input);
    WORD index;
    DWORD bar0 = 0ul;

    for (index = 0u; index < V9X_TDFX_HWC_REQUEST_DWORDS; ++index) {
        request[index] = index < dwords ? ((DWORD FAR *)input)[index] : 0ul;
    }

    device.vendor_id = 0x121aul;
    device.device_id = 0x0009ul;
    /* chipRev has no reader in Glide (vsa100-ext-hwc.md); not read here. */
    device.revision = 0ul;
    /* The memory below the desktop: Glide's FIFO starts at 18000h and its
     * buffers end at fbRam, so all of it stays clear of what GDI draws. */
    device.fb_bytes = v9x_tdfx_glide_bytes();
    device.bar0_linear = 0ul;
    device.bar1_linear = 0ul;
    /* Both mapped from byte 0. The driver's own framebuffer mapping starts
     * at the desktop, so BAR1 is the aperture less the desktop's offset. */
    if (dwords > V9X_TDFX_HWC_WHICH &&
        request[V9X_TDFX_HWC_WHICH] == V9X_TDFX_HWC_GETLINEARADDR) {
        if (V9xPciReadTdfxMmioBar(&bar0) != 0u) {
            (void)V9xMiniTdfxBar0Map(bar0, &device.bar0_linear);
        }
        (void)V9xMiniTdfxBar1Map(V9xHardwareBase() -
                                     v9x_tdfx_desktop_offset(),
                                 &device.bar1_linear);
    }

    if (v9x_tdfx_hwc_answer(request, (v9x_u32)dwords, &device, &answer) !=
            V9X_STATUS_OK ||
        answer.reply_dwords == 0u) {
        return 0;
    }
    if (output == 0 ||
        GetSelectorLimit((UINT)((DWORD)output >> 16)) <
            (DWORD)(WORD)(DWORD)output + V9X_HWC_REPLY_BYTES - 1ul) {
        return 0;
    }
    for (index = 0u; index < (WORD)answer.reply_dwords; ++index) {
        ((DWORD FAR *)output)[index] = answer.reply[index];
    }
    if (answer.action == V9X_TDFX_HWC_ACTION_TAKE) {
        v9x_hwc_exclusive(answer.action);
        v9x_debug16_write("Velocity9xHwc", "Exclusive", "taken",
                                  V9X_DIAG_HWC_INI);
        v9x_hwc_record_engine("Taken");
    } else if (answer.action == V9X_TDFX_HWC_ACTION_RELEASE) {
        v9x_hwc_record_engine("BeforeRelease");
        v9x_hwc_exclusive(answer.action);
        v9x_debug16_write("Velocity9xHwc", "Exclusive", "released",
                                  V9X_DIAG_HWC_INI);
        v9x_hwc_record_engine("Released");
    }
    return (LONG)answer.escape_return;
}
#endif

#ifdef V9X_HW16_PANEL_CONTROLS
/*
 * V9X_DDPANEL (velocity9x\panel_controls.h), from the settings page's Panel
 * tab: dwParam1 the operation, dwParam2 the reply's size, which must be
 * the operation's and fit the caller's buffer. src\display16\panel16.c
 * does the work; 0 refuses.
 */
static LONG v9x_dd_panel_command(const V9X_DCICMD FAR *command, LPVOID output)
{
    DWORD bytes = command->dwParam2;

    if (output == 0 || bytes == 0ul ||
        GetSelectorLimit((UINT)((DWORD)output >> 16)) <
            (DWORD)(WORD)(DWORD)output + bytes - 1ul) {
        return 0;
    }
    if (command->dwParam1 == V9X_PANEL_OP_READBACK &&
        bytes == sizeof(V9X_PANEL_READINGS)) {
        (void)v9x_panel16_readback(v9x_hw16_active_device(),
                                   (V9X_PANEL_READINGS FAR *)output);
        return 1;
    }
    if (bytes != sizeof(DWORD)) {
        return 0;
    }
    if (command->dwParam1 == V9X_PANEL_OP_QUERY) {
        *(DWORD FAR *)output = v9x_panel16_query(v9x_hw16_active_device());
        return 1;
    }
    if (command->dwParam1 == V9X_PANEL_OP_APPLY) {
        *(DWORD FAR *)output = v9x_panel16_apply(v9x_hw16_active_device());
        return 1;
    }
    return 0;
}
#endif

/*
 * The escapes this driver does not answer, as GDI sends them: one line per
 * distinct (function, queried escape) pair in C:\V9XDIAG\V9XESC.INI, with
 * the first four DWORDs of the input. Written to find how Windows 98 GDI
 * hands SetDeviceGammaRamp to a driver that claims C1_GAMMA_RAMP, which the
 * DDK does not document; kept because an escape a game sends is otherwise
 * invisible. The input is read only as far as its selector's limit allows.
 */
#define V9X_ESC_PAIRS       32u
#define V9X_ESC_DWORDS      4u

static WORD v9x_esc_function[V9X_ESC_PAIRS];
static WORD v9x_esc_queried[V9X_ESC_PAIRS];
static WORD v9x_esc_used = 0u;

static void v9x_esc_hex(char *text, DWORD value, WORD digits)
{
    static const char hex[] = "0123456789ABCDEF";
    WORD index;

    for (index = 0u; index < digits; ++index) {
        text[index] = hex[(WORD)(value >> ((digits - 1u - index) * 4u)) & 15u];
    }
    text[digits] = '\0';
}

static void v9x_esc_census(WORD function, LPVOID input, LPVOID output)
{
    char line[96];
    char key[8];
    WORD queried = 0u;
    WORD slot;
    WORD dwords = 0u;
    WORD index;
    WORD at;
    WORD offset;
    DWORD limit;

    if (function == V9X_QUERYESCSUPPORT && input != 0) {
        queried = *(WORD FAR *)input;
    }
    for (slot = 0u; slot < v9x_esc_used; ++slot) {
        if (v9x_esc_function[slot] == function &&
            v9x_esc_queried[slot] == queried) {
            return;
        }
    }
    if (v9x_esc_used >= V9X_ESC_PAIRS) {
        return;
    }
    slot = v9x_esc_used++;
    v9x_esc_function[slot] = function;
    v9x_esc_queried[slot] = queried;

    if (input != 0 && queried == 0u) {
        offset = (WORD)(DWORD)input;
        limit = GetSelectorLimit((UINT)((DWORD)input >> 16));
        if (limit >= (DWORD)offset + 3ul) {
            dwords = (WORD)((limit - (DWORD)offset + 1ul) / 4ul);
            if (dwords > V9X_ESC_DWORDS) {
                dwords = V9X_ESC_DWORDS;
            }
        }
    }
    lstrcpy(line, "esc=");
    v9x_esc_hex(line + 4, function, 4u);
    if (queried != 0u) {
        lstrcat(line, " q=");
        v9x_esc_hex(line + lstrlen(line), queried, 4u);
    }
    lstrcat(line, output != 0 ? " out=1 in=" : " out=0 in=");
    at = (WORD)lstrlen(line);
    for (index = 0u; index < dwords; ++index) {
        v9x_esc_hex(line + at, ((DWORD FAR *)input)[index], 8u);
        at += 8u;
        line[at++] = ' ';
    }
    line[at] = '\0';
    lstrcpy(key, "Esc");
    v9x_esc_hex(key + 3, slot, 2u);
    v9x_debug16_write("Velocity9xEscapes", key, line,
                              V9X_DIAG_ESC_INI);
}

LONG __loadds FAR PASCAL Control(LPVOID device,
                                 WORD function,
                                 LPVOID input,
                                 LPVOID output)
{
#ifdef V9X_TDFX_FAMILY
    if (function == V9X_QUERYESCMODE) {
        (void)v9x_hwc_log(function, 0u, input, output);
        return v9x_hwc_query_devnode(input, output);
    }
    if (function == V9X_EXT_HWC || function == V9X_EXT_HWC_OLD) {
        (void)v9x_hwc_log(function, 0u, input, output);
        return v9x_hwc_answer(input, output);
    }
    if (function == V9X_QUERYESCSUPPORT && input != 0 &&
        (*(WORD FAR *)input == V9X_EXT_HWC ||
         *(WORD FAR *)input == V9X_EXT_HWC_OLD ||
         *(WORD FAR *)input == V9X_QUERYESCMODE)) {
        return v9x_hwc_log(function, *(WORD FAR *)input, input, output);
    }
#endif
    if (function == V9X_QUERYESCSUPPORT && input != 0 &&
        *(WORD FAR *)input == V9X_OPENGL_GETINFO) {
        return v9x_dd_opengl_query();
    }
    if (function == V9X_OPENGL_GETINFO) {
        return v9x_dd_opengl_getinfo(output);
    }
    if (function == V9X_DCICOMMAND && input != 0) {
        V9X_DCICMD FAR *command = (V9X_DCICMD FAR *)input;

#ifdef V9X_HW16_PANEL_CONTROLS
        if (command->dwVersion == V9X_DD_VERSION &&
            command->dwCommand == V9X_DDPANEL) {
            return v9x_dd_panel_command(command, output);
        }
#endif
        if (command->dwVersion == V9X_DD_VERSION &&
            (command->dwCommand == V9X_GDIGETSTATS ||
             command->dwCommand == V9X_GDIFAULTINJECT ||
             command->dwCommand == V9X_GDITEXTDUMP ||
             command->dwCommand == V9X_GDITEXTPROBE)) {
            return v9x_gdi_command(command, output);
        }
    }
    if (function == V9X_QUERYESCSUPPORT && input != 0) {
        if (*(WORD FAR *)input == V9X_DCICOMMAND) {
            return (LONG)V9X_DD_HAL_VERSION;
        }
    } else if (function == V9X_DCICOMMAND && input != 0) {
        V9X_DCICMD FAR *command = (V9X_DCICMD FAR *)input;

        if (command->dwVersion == V9X_DD_VERSION) {
            return v9x_dd_command(command, output);
        }
        /* Real DCI and unknown versions fall through to the DIB engine
         * (required for correct behavior of the emulated path). */
    }
    v9x_esc_census(function, input, output);
    return V9xDibControlCall(device, function, input, output);
}
