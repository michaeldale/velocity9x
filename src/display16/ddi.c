/*
 * Velocity9x first active DIB Engine path.
 *
 * Scope is restricted to an unaccelerated standard VBE mode matrix. The
 * assembly runtime performs VBE mode entry and DPMI mapping; every drawing
 * operation remains with the Windows DIB Engine.
 *
 * This file is chip-agnostic. Everything that differs between cards - the
 * mode table, the PCI identity, the C:\V9XDIAG\V9XHW.INI strings, and the two places
 * where a family must run its own code - comes from the statically linked
 * v9x_hw16 table declared in include\velocity9x\hw16.h.
 */
#define SetCursor V9xUserSetCursor
#include <windows.h>
#undef SetCursor

#include "velocity9x/build.h"
#include "velocity9x/diagpaths.h"
#include "velocity9x/hw16.h"
#ifdef V9X_HW16_PANEL_CONTROLS
#include "panel16.h"
#endif
/* struct v9x_mode_masks, for the runtime mask table. */
#include "velocity9x/vbe_modes.h"
#include "win9x_display_abi.h"
/* DirectDraw glue accessors. A family with no DirectDraw HAL links the no-op
 * forms of the driver-object entries, so the calls below need no per-target
 * guard here. */
#include "dd16.h"
#include "debug16.h"
#include "gdi_accel.h"
#ifdef V9X_HW_CURSOR
#include "cursor16.h"
#endif
#include "palette16.h"
#ifdef V9X_SCREEN_SHADOW
#include "shadow16.h"
#endif

#define V9X_BITMAP_HEADER_SIZE     40u
#define V9X_PALETTE_ENTRIES       256u
#define V9X_PALETTE_BYTES        1024u

#define V9X_COM1_DATA_PORT      0x03f8u
#define V9X_COM1_LCR_PORT       0x03fbu
#define V9X_COM1_IIR_PORT       0x03fau
#define V9X_COM1_LSR_PORT       0x03fdu
#define V9X_COM1_TX_EMPTY          0x20u
/* IIR bits 7:6 both set: a 16550's transmit FIFO is enabled, and an empty
 * transmitter then takes this many bytes at once (PC16550D datasheet). */
#define V9X_COM1_IIR_FIFO_ON       0xc0u
#define V9X_COM1_FIFO_BYTES          16u
#define V9X_HARDWARE_INFO_PATH V9X_DIAG_HW_INI

#define V9X_COLOR_NONSTATIC        0x80u
#define V9X_COLOR_MAP_TO_WHITE     0x40u

#ifndef V9X_FORCE_MODE_INDEX
#define V9X_FORCE_MODE_INDEX         -1
#endif

extern WORD FAR PASCAL V9xDibEnableCall(LPVOID, WORD, LPSTR, LPSTR, LPVOID);
extern DWORD FAR PASCAL V9xCreateDibPDeviceCall(LPBITMAPINFO, LPVOID,
                                                LPVOID, WORD);
extern void FAR PASCAL V9xDibBeginAccess(void);
extern void FAR PASCAL V9xDibEndAccess(void);
#ifdef V9X_SCREEN_SHADOW
static WORD v9x_shadow_bits_selector(void);
/* What the last Enable did about the screen shadow, for V9XHW.INI
 * ScreenShadow=: on, off-marker, or alloc-failed. */
static const char *v9x_shadow_state = "off";
#endif
extern DWORD FAR PASCAL V9xDibSetPaletteCall(WORD, WORD, LPVOID, LPVOID);
extern DWORD FAR PASCAL V9xDibSetPaletteTranslateCall(LPVOID, LPVOID);
extern WORD FAR PASCAL V9xHardwarePresent(void);
/* runtime.asm: the linear aperture, and a selector on an engine register
 * window (the gamma ramp's DAC registers, as gdi_accel.c's engine). */
extern DWORD FAR PASCAL V9xLinearBase(void);
extern WORD FAR PASCAL V9xEngineSelector(DWORD linear_base, WORD limit);
/* runtime.asm: vendor (low word) and device (high word) of the machine's
 * first display-class PCI device, read straight from config space. Used only
 * to make V9XHW.INI name the actual silicon when the family's own list did
 * not claim it. */
extern WORD FAR PASCAL V9xPciDisplayId(DWORD FAR *ids);
/* runtime.asm: create V9X_DIAG_DIR once before the first diagnostic write;
 * WritePrivateProfileString fails silently into a missing directory. */
extern void FAR PASCAL V9xEnsureDiagDir(void);
/* enable16.c. V9xHardwarePresent plus the family's view of a miss: a tier-0
 * family accepts a card its device list does not name. Both call sites below
 * use this rather than the raw scan so they cannot disagree. */
extern WORD v9x_hardware_acceptable(void);
extern WORD FAR PASCAL V9xHardwareEnable(void);
extern WORD FAR PASCAL V9xHardwareStage(void);
extern WORD FAR PASCAL V9xHardwareReset(void);
extern DWORD FAR PASCAL V9xHardwareBase(void);
/* enable16.c: the off-screen heap size, read from the chip on a family with a
 * read_video_memory hook, from VBE 4F00h at tier-0, and 0 when neither
 * established one - in which case dd16.c applies its own default. */
extern DWORD v9x_vbe_vram_bytes;
/* enable16.c. Establishes the total the VDD is told, before the first VDD
 * call; see the comment on v9x_vdd_total_vram_bytes for why the timing is the
 * whole point. */
extern DWORD v9x_vdd_total_vram_bytes;
extern void v9x_establish_vdd_vram_size(void);
/* enable16.c: the card's total VRAM as claimed by the chip hook or VBE 4F00h,
 * before any deduction for the visible surface, and 0 when unmeasured. This is
 * the figure a mode has to fit inside, so it is what ValidateMode tests. */
extern DWORD v9x_vbe_vram_reported;
/* enable16.c: why v9x_hardware_acceptable last refused, or 0 when it accepted.
 * 1 no identify hook, 2 hook skipped because a PCI BIOS is present, 3 hook ran
 * and declined. Numbered to match v9x_hardware_stage_code. */
extern WORD v9x_identify_reason;
/* enable16.c: what the family's identify hook last saw. Family-defined; for s3
 * the CR2D/CR2E id, the CRTC index port used, and the CR38/CR39 locks. */
extern WORD v9x_identify_read;
extern WORD v9x_identify_locked_read;
extern WORD v9x_identify_port;
extern WORD v9x_identify_locks;
extern void FAR PASCAL V9xHardwareDisable(void);
extern WORD FAR PASCAL V9xVddPreMode(void);
extern WORD FAR PASCAL V9xVddRegister(void);
extern WORD FAR PASCAL V9xVddReregister(void);
extern void FAR PASCAL V9xVddPostMode(void);
extern void FAR PASCAL V9xVddUnregister(void);
extern void FAR PASCAL V9xVddSaveState(void);
extern void FAR PASCAL V9xHookScreenSwitch(void);
extern void FAR PASCAL V9xUnhookScreenSwitch(void);
/* Called by sswitch16.c's screen-switch handler, from SSWCODE. */
void FAR PASCAL V9xRequestRepaint(void);
extern WORD FAR PASCAL V9xVddGetDisplayConfig(V9X_DISPLAY_INFO FAR *);

/* The PCI identity and the C:\V9XDIAG\V9XHW.INI strings are family data, supplied by
 * the statically linked v9x_hw16 table. The mode table is not any more: GDI
 * reads the runtime table modes16.c commits at load - the family baseline,
 * merged with the BIOS's own list where the mini-VDD scan produced a valid
 * one, with per-row publication flags. Every consumer below reads the same
 * rows, the same count and the same flags through these two macros plus
 * v9x_modes16_is_published. */
extern V9X_HW16_MODE v9x_runtime_modes[];
extern WORD v9x_runtime_count;
extern WORD v9x_runtime_first;
extern void v9x_modes16_init(void);
/* The mode table's runtime state and its colour-layout judgement. Declared
 * here rather than beside their first use because both the diagnostics writer
 * and the mode-set path need them, and the writer comes first in the file. */
extern WORD v9x_modes16_row_is_555(const V9X_HW16_MODE *row);
extern WORD v9x_modes16_row_555_mode(const V9X_HW16_MODE *row);
extern WORD v9x_modes16_highcolor(void);
extern WORD v9x_modes16_highcolor_setting(void);
extern const char *v9x_modes16_layout_text(void);
extern void v9x_modes16_resolve_layout(WORD d3d_state, WORD engine_wants_555);
extern void v9x_dd_d3d_configure(void);
extern WORD v9x_dd_engine_wants_555(void);
extern WORD v9x_dd_d3d_state_code(void);
extern V9X_HW16_MODE v9x_runtime_modes[];
extern struct v9x_mode_masks v9x_runtime_masks[];
extern WORD v9x_runtime_count;
extern WORD v9x_modes16_is_published(WORD index);
#ifdef V9X_CONVERT_16BPP
extern const V9X_HW16_MODE *v9x_modes16_screen_row(const V9X_HW16_MODE *row);
#endif
extern void v9x_modes16_write_inventory(const V9X_HW16_MODE *active);
extern void v9x_modes16_display_text(char *text);
extern const V9X_HW16_MODE *v9x_modes16_edid_mode(WORD bits_per_pixel);
#define v9x_modes      (v9x_runtime_modes)
#define V9X_MODE_COUNT (v9x_runtime_count)

V9X_DIB_ENGINE FAR *v9x_driver_pdevice;
/* These four are read by runtime.asm. LibMain applies the family's first mode
 * to them before any DDI entry point can run, so the initialisers here only
 * have to be a sane VGA-ish default rather than a per-family one. */
WORD v9x_active_vbe_mode = 0x0101u;
DWORD v9x_active_visible_bytes = 307200ul;
WORD v9x_active_width = 640u;
WORD v9x_active_pitch = 640u;
#ifdef V9X_HW16_PANEL_ROWS
WORD v9x_active_small = 0u;
#endif
WORD v9x_palettized = 1u;

/*
 * What VDD_DRIVER_REGISTER answered, written by runtime.asm and read here.
 *
 * The DDK's framebuffer driver documents the three cases and what they mean:
 * the function code back means the call failed, -1 means "memory-shy" (the
 * visible screen reaches into the last physical bank), and anything else is
 * "the size in bytes of the visible screen plus the memory allocated by the
 * VDD" - with the VDD using the memory directly below the visible screen, so
 * that the driver's own off-screen areas have to sit below the VDD's.
 *
 * This driver has never read it. Recorded first, because how much the VDD
 * reserves here is unmeasured and the DOS-box round trip restores from
 * whatever it put there (docs\decisions\2026-08-29-dos-box-exit-tier0.md).
 */
DWORD v9x_vdd_register_result;

/*
 * What VDD_REGISTER_DISPLAY_DRIVER_INFO answered, written by runtime.asm.
 *
 * The service number coming back means no mini-VDD handled the call, which is
 * what the DDK's XGA driver tests for; ours installs no REGISTER_DISPLAY_DRIVER
 * handler, so that is the expected answer and is not a failure. It is reported
 * because the point of making the call is what the *main* VDD does with the
 * memory size on the way past.
 */
DWORD v9x_vdd_info_result;

/*
 * The rest of what runtime.asm needs from the family table, flattened into
 * DGROUP so the assembly can read it without walking a struct of far
 * pointers. Stamped once at load, below.
 *
 * V9xFindPciDevice walks v9x_pci_vendor/device, which is what lets one family
 * binary serve more than one card.
 *
 * The limit was 8 while a family meant a chip or two. Aliases - ids a chip's
 * code drives unchanged - put the s3 family at seven, and the overflow below
 * truncates silently: the ids past the limit would simply never be scanned
 * for, with nothing to say why. Raised to leave room, and check-tree.ps1
 * asserts every family's id count against this number so the manifest cannot
 * outgrow the array unnoticed. 40 since the ati family bound the Rage II and
 * Rage Pro classes (32 ids, 2026-10-03); the scan is one INT 1Ah B102h a
 * slot, at load. 48 since Mullins made the ati family's 41st id
 * (2026-11-08). 56 since the RV280 9200 ids and Oland 6611 made its 49th
 * (2026-11-20). 64 since the Radeon X600 made its 57th (2026-12-08).
 */
#define V9X_PCI_ID_LIMIT 64u
WORD v9x_pci_vendor[V9X_PCI_ID_LIMIT];
WORD v9x_pci_device[V9X_PCI_ID_LIMIT];
WORD v9x_pci_count = 0u;
/*
 * Index of the entry V9xFindPciDevice matched, or 0xFFFF before it has run or
 * when nothing answered. It is the one thing the scan learns that the family
 * table cannot state in advance, and with more than one chip per binary it
 * decides whose hooks run and which identity is published.
 */
WORD v9x_pci_match = 0xffffu;
/*
 * Vendor (low word) and device (high word) of the first display-class PCI
 * device, or 0 when unread or unreadable. Filled in only when the family's
 * own scan missed: on a claimed card the family entry is the identity, and
 * on an unclaimed one this is the only record of what the silicon actually
 * is - which matters most on a machine whose V9XHW.INI is the whole report.
 */
DWORD v9x_pci_display_ids = 0ul;
WORD v9x_vbe_mode_flags = 0x8000u;
WORD v9x_map_pages_hi = 0x03ffu;
WORD v9x_map_pages_lo = 0xffffu;
static RGBQUAD FAR *v9x_color_table;
static const V9X_HW16_MODE *v9x_selected_mode;
static const V9X_HW16_MODE *v9x_active_mode;
static WORD v9x_dib_pdevice_size;
static WORD v9x_screen_selector;
static WORD v9x_enabled;
/* Non-zero while ReEnable rebuilds the PDEVICE in place for a live mode
 * switch (mirrors vmdisp9x's bReEnabling): keeps the realized palette and
 * suppresses the boot-style teardown on failure. */
static WORD v9x_reenabling;
static WORD v9x_dpi = 96u;
/* Enable/Disable lifecycle counts published through the HAL trace. */
static WORD v9x_enable_count;
static WORD v9x_disable_count;
/* The PDEVICE size reported to GDI at the first query. GDI allocates once
 * from that value, so a later live depth change has to fit inside it. */
static WORD v9x_pdevice_allocated;
/* Non-zero while ReEnable rebuilds at a different colour depth. */
static WORD v9x_depth_changed;
/*
 * USER's "repaint every window" entry point, resolved by ordinal once and
 * cached. Zero means unresolved, and v9x_repaint_resolved says whether that
 * is because nothing has tried yet or because the lookup failed - a driver
 * that cannot find it must still work, just without the forced repaint.
 *
 * USER.EXE exports this at ordinal 275 with no name, which is why every
 * Windows 98 DDK display sample reaches it with GetProcAddress on a far
 * pointer whose selector is zero and whose offset is the ordinal
 * (98DDK\src\display\mini\{framebuf,mini,s3v,xga}\SSWITCH.ASM,
 * REPAINT_EXPORT_INDEX). It takes no arguments and is a far PASCAL call.
 */
#define V9X_USER_REPAINT_ORDINAL 275
static FARPROC v9x_user_repaint;
static WORD v9x_repaint_resolved;
static void v9x_resolve_user_repaint(void);
/*
 * The DDK's deferred-repaint protocol. USER calls UserRepaintDisable (every
 * DDK display sample exports it at ordinal 500) to say whether the driver may
 * ask for a repaint right now. A request made while repaints are disabled is
 * remembered and issued on the enabling call instead.
 *
 * USER does not use it around a mode change - measured, see
 * v9x_request_repaint - so on that path nothing is ever deferred. It is here
 * for the screen-switch path the samples use it for.
 */
static WORD v9x_repaint_disabled;
static WORD v9x_repaint_pending;
/*
 * Latched on the first successful Enable and never cleared.
 *
 * The boot trace records the furthest stage reached, so a GDIINFO query must
 * not overwrite an existing enable-ok marker. Guarding those writes on
 * v9x_enabled is not enough: Disable clears it, and Windows disables and
 * re-enables the display during startup, so a query arriving while the driver
 * was between the two rewrote the marker back to query-ok. The settings page
 * then reported a healthy driver as "Not confirmed".
 */
static WORD v9x_ever_enabled;

/*
 * One Velocity9x display per Windows session.
 *
 * Windows 98 loads a separate instance of this driver, with its own data
 * segment, for every Display-class device bound to it. A second device is
 * usually the second PCI function of the same card (class 0380), forced onto
 * one of our rows by a Have Disk pick. The Settings tab of Display Properties
 * then enables that instance. Each instance believes it owns the card: its
 * Enable sets a mode through the BIOS or the chip registers, and its Disable
 * sets VGA text mode. All of that lands on the one card the desktop is
 * using. On a Radeon 9250 this put the screen into text mode under the live
 * desktop (docs\issues\2026-11-13-vbe-radeon-9200-sixteen-thumbnails.md).
 *
 * The instances share no memory, so the owner is marked with a global atom:
 * Windows 9x keeps one global atom table for the whole session. The first
 * instance to reach enable-ok adds the atom. An instance that finds it
 * present without having added it refuses both the GDIINFO query and Enable
 * before touching any hardware, and Windows reports that display as unusable.
 * The owner deletes the atom in Disable and adds it again on its next
 * successful Enable, so its own live mode switches pass.
 *
 * A second card of a different design is refused as well. Nothing in this
 * driver can drive two displays: INT 10h reaches only the boot adapter, and
 * the chip paths find their registers by the first PCI match.
 */
#define V9X_DISPLAY_OWNER_ATOM "Velocity9xDisplayOwner"
static ATOM v9x_owner_atom;
static WORD v9x_display_owned_elsewhere(void);

#ifdef V9X_DOSBOX_TRACE
/*
 * Trace the DOS-box round trip to disk, for
 * docs\issues\2026-08-28-dos-box-entry-hang-gma950.md.
 *
 * Three differential builds have eliminated causes without producing any
 * evidence, because the mini-VDD cannot be traced on this path: the machine
 * has no serial port and a VxD cannot write a file there. The display driver
 * can. It is ring 3 GDI code, and Disable already writes a file through
 * v9x_gdi_accel_flush_report, so this is a channel that exists on exactly the
 * path in question.
 *
 * Its own key, not Stage: the settings page and the boot-trace tooling match
 * on Stage, and a driver mid-DOS-box is not a driver that failed to start.
 *
 * The flush is the point. Profile writes are cached, and every one of these
 * is followed by something that may take the machine down before the cache is
 * written back - which is precisely the case this has to survive.
 */
static char v9x_dosbox_trail[128];
static WORD v9x_dosbox_trail_used;

static void v9x_dosbox_trace(const char FAR *step)
{
    WORD limit = (WORD)sizeof(v9x_dosbox_trail);
    WORD i;

    V9xEnsureDiagDir();
    WritePrivateProfileString("Velocity9x", "DosBox", step,
                              V9X_DIAG_BOOT_INI);

    /* The key above keeps only the last step, which was enough while the
     * question was "is the driver entered at all" - the answer being no, on
     * two families and two chips. The question now is which entry points do
     * fire across one round trip and in what order, so the steps accumulate
     * into a second key as well.
     *
     * Bounded and truncating rather than wrapping: a trail that lost its
     * beginning would be indistinguishable from one that started late, and the
     * beginning is the part that says what ran first. Cursor and palette
     * entries are deliberately not traced - they fire continuously and would
     * fill this with noise.
     */
    if ((WORD)(v9x_dosbox_trail_used + 1u) < limit) {
        if (v9x_dosbox_trail_used != 0u) {
            v9x_dosbox_trail[v9x_dosbox_trail_used++] = ',';
        }
        for (i = 0u; step[i] != '\0'; i++) {
            if ((WORD)(v9x_dosbox_trail_used + 1u) >= limit) {
                break;
            }
            v9x_dosbox_trail[v9x_dosbox_trail_used++] = step[i];
        }
        v9x_dosbox_trail[v9x_dosbox_trail_used] = '\0';
        WritePrivateProfileString("Velocity9x", "DosBoxTrail",
                                  v9x_dosbox_trail, V9X_DIAG_BOOT_INI);
    }

    WritePrivateProfileString(0, 0, 0, V9X_DIAG_BOOT_INI);
}
#else
#define v9x_dosbox_trace(step) ((void)0)
#endif

#ifdef V9X_DURABLE_TRAIL
extern void FAR PASCAL V9xDosClock(DWORD FAR *date_time);
extern WORD FAR PASCAL V9xTrailWrite(const char FAR *text, WORD length);

/*
 * One line of C:\V9XDIAG\V9XTRAIL.TXT, committed to disk before it returns:
 * "hh:mm:ss.cc stage". The profile writes below leave Stage= in VCACHE, whose
 * lazy writer a hang with interrupts off stops, so a boot that hangs keeps
 * nothing of where it got to; M-GB8KRE's did exactly that
 * (docs\issues\2026-11-04-rs690-ati-build-black-screen-at-boot.md). External
 * so a chip module can mark its own steps. A diagnostic build's only.
 */
void v9x_durable_trail(const char FAR *stage)
{
    static const char digits[] = "0123456789";
    DWORD date_time[2];
    char line[80];
    WORD at;
    WORD field;
    BYTE parts[4];

    V9xEnsureDiagDir();
    V9xDosClock((DWORD FAR *)date_time);
    parts[0] = (BYTE)(date_time[1] >> 24);
    parts[1] = (BYTE)(date_time[1] >> 16);
    parts[2] = (BYTE)(date_time[1] >> 8);
    parts[3] = (BYTE)date_time[1];
    at = 0u;
    for (field = 0u; field < 4u; ++field) {
        line[at++] = digits[parts[field] / 10u % 10u];
        line[at++] = digits[parts[field] % 10u];
        line[at++] = field == 3u ? ' ' : (field == 2u ? '.' : ':');
    }
    while (*stage != '\0' && at < sizeof(line) - 2u) {
        line[at++] = *stage++;
    }
    line[at++] = '\r';
    line[at++] = '\n';
    (void)V9xTrailWrite((const char FAR *)line, at);
}
#endif

#ifdef V9X_BOOT_TRACE
static BOOL v9x_boot_trace(const char FAR *stage)
{
    BOOL written;

#ifdef V9X_DURABLE_TRAIL
    v9x_durable_trail(stage);
#endif
    V9xEnsureDiagDir();
    written = WritePrivateProfileString("Velocity9x", "Stage", stage,
                                        V9X_DIAG_BOOT_INI);
    /*
     * Flush. Without this the marker sits in Windows' profile cache and never
     * reaches disk when the boot that wrote it does not finish normally,
     * which is exactly the boot whose trace is wanted. A stale file then reads
     * as "the driver never loaded" and sends the next person after the wrong
     * fault; it did that twice on the netbook on 2026-09-13.
     */
    WritePrivateProfileString(0, 0, 0, V9X_DIAG_BOOT_INI);
    return written;
}

static void v9x_trace_hardware_failure(void)
{
    switch (V9xHardwareStage()) {
    case 1u: v9x_boot_trace("fail-hardware-pci"); break;
    case 2u: v9x_boot_trace("fail-hardware-vbe-mode"); break;
    case 3u: v9x_boot_trace("fail-hardware-aperture"); break;
    case 4u: v9x_boot_trace("fail-hardware-selector"); break;
    case 5u: v9x_boot_trace("fail-hardware-dpmi-map"); break;
    case 6u: v9x_boot_trace("fail-hardware-selector-base"); break;
    case 7u: v9x_boot_trace("fail-hardware-selector-limit"); break;
    case 8u: v9x_boot_trace("fail-hardware-s3-linear-aperture"); break;
    case 9u: v9x_boot_trace("fail-hardware-vbe-pitch"); break;
    case 10u: v9x_boot_trace("fail-hardware-matrox-direct-format"); break;
    /* A live selector whose aperture has moved under it. Its own name because
     * V9XMAPAPERTURE used to leave the stage code alone on this path, so it
     * reported as the aperture read and cost a guest investigation. */
    case 11u: v9x_boot_trace("fail-hardware-aperture-moved"); break;
    /*
     * Inside the PCI BAR read, which is the one place a diagnostic cannot be
     * written: an INI write from within a failing Enable never reaches the
     * file, so the reason has to travel in the stage code itself.
     */
    case 12u: v9x_boot_trace("fail-hardware-bar-index"); break;
    case 13u: v9x_boot_trace("fail-hardware-bar-read"); break;
    case 14u: v9x_boot_trace("fail-hardware-bar-is-io"); break;
    case 15u: v9x_boot_trace("fail-hardware-bar-range"); break;
    default: v9x_boot_trace("fail-hardware-unknown"); break;
    }
}

/*
 * The same refusal seen from ValidateMode, which is a different and earlier
 * place than the Enable path above.
 *
 * GDI asks ValidateMode about every mode before it ever calls Enable, so a
 * hardware answer of "no" rejects the whole list and Windows falls back to the
 * INF's 4-bpp vga.drv row - and the fail-hardware-* stages, which only the
 * Enable path writes, never run. That is how a 486 came up on VGA with nothing
 * in the trace but `libmain`.
 */
static void v9x_boot_trace_hex16(const char FAR *key, WORD value)
{
    static const char digits[] = "0123456789ABCDEF";
    char text[5];
    short shift;

    for (shift = 12; shift >= 0; shift -= 4) {
        text[(12 - shift) / 4] = digits[(WORD)(value >> shift) & 0x000fu];
    }
    text[4] = '\0';
    V9xEnsureDiagDir();
    WritePrivateProfileString("Velocity9x", key, text, V9X_DIAG_BOOT_INI);
}

static void v9x_trace_validate_hardware_failure(void)
{
    switch (v9x_identify_reason) {
    case 1u: v9x_boot_trace("fail-validate-no-identify-hook"); break;
    case 2u: v9x_boot_trace("fail-validate-pci-bios-present"); break;
    case 3u:
        v9x_boot_trace("fail-validate-identify-declined");
        /* Which is only half an answer on its own - see the globals in
         * enable16.c. These say whether the hook read an id at all, through
         * which CRTC pair, and how it found the extended-register locks. */
        v9x_boot_trace_hex16("IdentifyRead", v9x_identify_read);
        v9x_boot_trace_hex16("IdentifyLockedRead", v9x_identify_locked_read);
        v9x_boot_trace_hex16("IdentifyPort", v9x_identify_port);
        v9x_boot_trace_hex16("IdentifyLocks", v9x_identify_locks);
        break;
    default: v9x_boot_trace("fail-validate-hardware"); break;
    }
}
#else
#define v9x_boot_trace(stage) ((void)0)
#define v9x_trace_hardware_failure() ((void)0)
#define v9x_trace_validate_hardware_failure() ((void)0)
#endif

static BYTE v9x_port_in(WORD port);
#pragma aux v9x_port_in = "in al,dx" parm [dx] value [al] modify exact [al]

static void v9x_port_out(WORD port, BYTE value);
#pragma aux v9x_port_out = "out dx,al" parm [dx] [al] modify exact []

/*
 * Publish the hardware diagnostics file the settings page and the support
 * instructions both read.
 *
 * The section is cleared here, and the family hook appends its keys. Key
 * order is part of the contract - the file is written by appending - so the
 * hook owns it rather than this function.
 */
/*
 * "pitch=N bpp=N dwb=N dds=N w=N h=N debpp=N" into the boot trace.
 *
 * pitch/bpp are what the family mode table asked for; dwb/dds/w/h/debpp are
 * what the DIB Engine settled on for the surface. On the S3 families
 * CreateDIBPDevice derives the stride itself from the BITMAPINFO, so these can
 * disagree with the table - and when they do, every other check in the driver
 * still passes, because GDI draws and reads back through the same deWidthBytes.
 *
 * Built by hand with no sprintf, like the rest of the tracing here.
 */
static WORD v9x_append_uint(char *text, WORD at, DWORD value)
{
    char digits[11];
    WORD count = 0u;

    do {
        digits[count++] = (char)('0' + (char)(value % 10ul));
        value /= 10ul;
    } while (value != 0ul && count < 11u);
    while (count != 0u) {
        text[at++] = digits[--count];
    }
    return at;
}

static WORD v9x_append_field(char *text, WORD at, const char *label,
                             DWORD value)
{
    while (*label != '\0') {
        text[at++] = *label++;
    }
    at = v9x_append_uint(text, at, value);
    text[at++] = ' ';
    return at;
}

static void v9x_trace_surface_layout(void)
{
    char text[96];
    WORD at = 0u;

    if (v9x_driver_pdevice == 0 || v9x_selected_mode == 0) {
        return;
    }
    at = v9x_append_field(text, at, "pitch=", (DWORD)v9x_selected_mode->pitch);
    at = v9x_append_field(text, at, "bpp=",
                          (DWORD)v9x_selected_mode->bits_per_pixel);
    at = v9x_append_field(text, at, "dwb=",
                          (DWORD)v9x_driver_pdevice->deWidthBytes);
    at = v9x_append_field(text, at, "dds=", v9x_driver_pdevice->deDeltaScan);
    at = v9x_append_field(text, at, "w=", (DWORD)v9x_driver_pdevice->deWidth);
    at = v9x_append_field(text, at, "h=", (DWORD)v9x_driver_pdevice->deHeight);
    at = v9x_append_field(text, at, "debpp=",
                          (DWORD)v9x_driver_pdevice->deBitsPixel);
    text[at - 1u] = '\0';
    V9xEnsureDiagDir();
    WritePrivateProfileString("Velocity9x", "Surface", (LPCSTR)text,
                              V9X_DIAG_BOOT_INI);
}

/*
 * The channel layout, from the three places that have to agree about it.
 *
 * `row` is the VESA mode number in the table, `set` the one actually
 * programmed - they differ when a 5:5:5 desktop is asked for - and `mask` is
 * what the DirectDraw mode list publishes for the row. `hc` is the SYSTEM.INI
 * setting that decided.
 *
 * Written because a GDI screenshot cannot see any of it: the driver's own
 * readback goes through the same DIB the driver filled, so a scanout in one
 * layout and pixels in another looks perfectly correct to every test this
 * driver can run on itself. That is the same trap FlipPixelOk fell into
 * (docs\issues\2026-09-02-flippixelok-is-uninterpretable.md), and the only way
 * out is to publish the numbers rather than a rendered result.
 */
static void v9x_trace_colour_layout(void)
{
    char text[96];
    WORD at = 0u;
    WORD index;

    if (v9x_selected_mode == 0) {
        return;
    }
    at = v9x_append_field(text, at, "hc=", (DWORD)v9x_modes16_highcolor());
    at = v9x_append_field(text, at, "ini=",
                          (DWORD)v9x_modes16_highcolor_setting());
    at = v9x_append_field(text, at, "row=",
                          (DWORD)v9x_selected_mode->vbe_mode);
    at = v9x_append_field(text, at, "set=", (DWORD)v9x_active_vbe_mode);
    at = v9x_append_field(text, at, "is555=",
                          (DWORD)v9x_modes16_row_is_555(v9x_selected_mode));
    /* The published mask for this row, found the same way the DirectDraw
     * publisher finds it. Zero when the row is not in the runtime table,
     * which is itself worth seeing. */
    for (index = 0u; index < v9x_runtime_count; ++index) {
        if (v9x_runtime_modes[index].vbe_mode ==
            v9x_selected_mode->vbe_mode) {
            at = v9x_append_field(text, at, "mask=",
                                  v9x_runtime_masks[index].red);
            break;
        }
    }
    if (index >= v9x_runtime_count) {
        at = v9x_append_field(text, at, "mask=", 0ul);
    }
    text[at - 1u] = '\0';
    V9xEnsureDiagDir();
    WritePrivateProfileString("Velocity9x", "Colour", (LPCSTR)text,
                              V9X_DIAG_BOOT_INI);
}

/*
 * What the VDD said at registration, and what the driver assumed instead.
 *
 * vdd= is EAX from VDD_DRIVER_REGISTER: the visible screen plus whatever the
 * VDD reserved below it, or 0xffffffff for the memory-shy case, or the service
 * number if the call failed. visible= is what the driver told it. The pair is
 * the measurement: their difference is video memory the VDD has taken and this
 * driver has never accounted for.
 */
static void v9x_trace_vdd_reservation(void)
{
    char text[64];
    WORD at = 0u;

    at = v9x_append_field(text, at, "vdd=", v9x_vdd_register_result);
    at = v9x_append_field(text, at, "visible=", v9x_active_visible_bytes);
    at = v9x_append_field(text, at, "vram=", v9x_vbe_vram_bytes);
    at = v9x_append_field(text, at, "info=", v9x_vdd_info_result);
    text[at - 1u] = '\0';
    V9xEnsureDiagDir();
    WritePrivateProfileString("Velocity9x", "VddReserve", (LPCSTR)text,
                              V9X_DIAG_BOOT_INI);
}

static void v9x_write_hardware_info(const char *key, const char *value)
{
    if (value == 0) {
        return;
    }
    V9xEnsureDiagDir();
    WritePrivateProfileString("Velocity9xHardware", (LPCSTR)key,
                              (LPCSTR)value, V9X_HARDWARE_INFO_PATH);
}

/*
 * The chip this binary is actually driving.
 *
 * Falls back to the first entry when the PCI scan has not run or matched
 * nothing, which is what a single-chip family always saw. For a family with
 * several chips the fallback is only ever reached before Enable, and every
 * caller of a per-chip hook runs after it.
 */
const V9X_HW16_DEVICE *v9x_hw16_active_device(void)
{
    if (v9x_hw16.device_count == 0u) {
        return 0;
    }
    if (v9x_pci_match >= v9x_hw16.device_count) {
        return v9x_hw16.devices[0];
    }
    return v9x_hw16.devices[v9x_pci_match];
}

/* What v9x_gdi_accel_configure settled on. One copy: the intel-gma family
 * writes the keys a second time, and its _TEXT is at its budget. */
static void v9x_write_engine_keys(void)
{
    v9x_write_hardware_info("GdiAcceleration", v9x_gdi_accel_state_text());
    v9x_write_hardware_info("EngineCaps", v9x_gdi_accel_engine_caps_text());
#ifdef V9X_HW_CURSOR
    /* The Gen3 hardware cursor, configured with GDI acceleration. */
    v9x_write_hardware_info("HwCursor", v9x_cursor_state_text());
#endif
}

static void v9x_publish_hardware_diagnostics(void)
{
    const V9X_HW16_DEVICE *device = v9x_hw16_active_device();

    if (v9x_hw16.publish_diagnostics == 0 || device == 0) {
        return;
    }
    if (v9x_pci_match == 0xffffu && v9x_pci_display_ids == 0ul) {
        if (V9xPciDisplayId(&v9x_pci_display_ids) == 0u) {
            v9x_pci_display_ids = 0ul;
        }
    }
    V9xEnsureDiagDir();
    WritePrivateProfileString("Velocity9xHardware", 0, 0,
                              V9X_HARDWARE_INFO_PATH);
    v9x_hw16.publish_diagnostics(device, v9x_write_hardware_info);
    /*
     * GDI acceleration gets its own key rather than being appended to the
     * family's Acceleration= string.
     *
     * The parent plan asked for one combined value. Acceleration= is per-chip
     * manifest data written by the chip module (s3_regs16.c:315 writes
     * device->acceleration), and GDI acceleration is decided by the shared
     * 16-bit layer from SYSTEM.INI - so appending to it from here would put
     * this layer's policy inside the chip's key, and settings_status.c reads
     * that key expecting the manifest's own words. A second key says the same
     * thing without either half having to know about the other.
     */
    v9x_write_engine_keys();
    /*
     * The same split, for the same reason. Direct3D= is the chip module's
     * manifest word for what the silicon has ("hardware-s3d" on the ViRGE,
     * "not-advertised" everywhere else); Direct3DMode= is what this boot
     * actually resolved from SYSTEM.INI against it. Two keys, because a
     * settings page needs to tell "this card has none" apart from "you turned
     * it off", and neither key can express both.
     */
    v9x_write_hardware_info("Direct3DMode", v9x_dd_d3d_state_text());
#ifdef V9X_SCREEN_SHADOW
    v9x_write_hardware_info("ScreenShadow", v9x_shadow_state);
#endif
    /*
     * And what this build reads an absent Direct3D= key as, which the page
     * cannot work out for itself.
     *
     * settings_propsheet.c preselects its selector from the raw SYSTEM.INI
     * value, so on a package whose default is not HARDWARE an absent key
     * would leave the page showing one thing and the driver doing another.
     * The default is a build property of the package the page shipped in, so
     * the package is what has to say it, or the adapter where that decides
     * (V9X_D3D_PREFER_CHIP): dd16.c knows which.
     */
    v9x_write_hardware_info("Direct3DDefault",
                            v9x_dd_d3d_default_text());
    /* And whether the software engine may sample a texture the runtime put in
     * system memory, which changes what DirectDraw is told it can do. */
    v9x_write_hardware_info("D3DSoftSysMem",
                            v9x_dd_d3d_soft_sysmem_text());
    /* The 16 bpp layout and how it was decided, for the same reader. */
    v9x_write_hardware_info("ColourLayout", v9x_modes16_layout_text());
    /* The display's own size and what became of it, here as well as in
     * V9XMODES.INI because this file is the one every report carries: a
     * machine left below its display's size shows in reports without an
     * owner having to say so (docs\plans\display-native-modes.md step 2). */
    {
        static char display[48];

        v9x_modes16_display_text(display);
        v9x_write_hardware_info("Display", display);
    }
}

static void v9x_publish_hardware_event(WORD kind,
                                       const V9X_HW16_MODE *mode)
{
#ifdef V9X_HW16_PANEL_CONTROLS
    /* The panel goes back to the firmware before a Disable hands the
     * display over, and the saved profile returns after every other event
     * (velocity9x\panel_controls.h); before the family's own handler, which
     * on Haswell closes the register window at Disable. */
    if (kind == V9X_HW16_EVENT_DISABLE) {
        v9x_panel16_release(v9x_hw16_active_device());
    } else {
        v9x_panel16_reapply(v9x_hw16_active_device());
    }
#endif
    if (v9x_hw16.publish_event != 0) {
        v9x_hw16.publish_event(kind, mode != 0 ? mode->vbe_mode : 0u);
    }
}

/*
 * A message to COM1, never waiting for it: only what the transmitter takes
 * at once - its FIFO's worth when it is empty, one byte without a FIFO -
 * and the rest dropped. Waiting for each byte held every mode set for about
 * two seconds on a machine with a real port: 3DMark 2000's switch to its
 * test mode and back on A8U4I5, inside this function's poll (V9XPROF, boot
 * 557, 2026-10-24, docs\plans\d3d-core-throughput.md). An emulator's port
 * is drained at once and still gets most of each message.
 */
void v9x_serial_write(const char FAR *message)
{
    BYTE saved_lcr;
    WORD room;

    if (v9x_debug16_on() == 0u) {
        return;
    }
    if (v9x_port_in(V9X_COM1_LSR_PORT) == 0xffu) {
        return;
    }
    if ((v9x_port_in(V9X_COM1_LSR_PORT) & V9X_COM1_TX_EMPTY) == 0u) {
        return;
    }
    room = (v9x_port_in(V9X_COM1_IIR_PORT) & V9X_COM1_IIR_FIFO_ON) ==
                   V9X_COM1_IIR_FIFO_ON
               ? V9X_COM1_FIFO_BYTES
               : 1u;
    saved_lcr = v9x_port_in(V9X_COM1_LCR_PORT);
    v9x_port_out(V9X_COM1_LCR_PORT, (BYTE)(saved_lcr & 0x7fu));

    while (*message != '\0' && room != 0u) {
        v9x_port_out(V9X_COM1_DATA_PORT, (BYTE)*message++);
        --room;
    }
    v9x_port_out(V9X_COM1_LCR_PORT, saved_lcr);
}

static void v9x_serial_write_hex32(DWORD value)
{
    static const char digits[] = "0123456789ABCDEF";
    char text[9];
    short shift;

    for (shift = 28; shift >= 0; shift -= 4) {
        text[(28 - shift) / 4] = digits[(WORD)(value >> shift) & 0x000fu];
    }
    text[8] = '\0';
    v9x_serial_write(text);
}

static void v9x_serial_write_u16(WORD value)
{
    char text[6];
    WORD length = 0u;
    WORD index;

    do {
        text[length++] = (char)('0' + (value % 10u));
        value /= 10u;
    } while (value != 0u && length < 5u);
    for (index = 0u; index < length / 2u; ++index) {
        char temporary = text[index];
        text[index] = text[length - index - 1u];
        text[length - index - 1u] = temporary;
    }
    text[length] = '\0';
    v9x_serial_write(text);
}

static void v9x_serial_write_mode(const char FAR *prefix)
{
    v9x_serial_write(prefix);
    v9x_serial_write_u16(v9x_selected_mode->width);
    v9x_serial_write("x");
    v9x_serial_write_u16(v9x_selected_mode->height);
    v9x_serial_write("x");
    v9x_serial_write_u16(v9x_selected_mode->bits_per_pixel);
}

static const V9X_HW16_MODE *v9x_find_mode(WORD width,
                                              WORD height,
                                              WORD bits_per_pixel)
{
    WORD index;

    for (index = 0u; index < V9X_MODE_COUNT; ++index) {
        /* A hidden row keeps its slot but is offered to nothing: this is the
         * one lookup ValidateMode, requested-mode selection, Enable and
         * ReEnable all go through, so refusing it here is what makes a
         * scan-contradicted baseline row invisible everywhere at once. */
        if (v9x_modes16_is_published(index) == 0u) {
            continue;
        }
        if (v9x_modes[index].width == width &&
            v9x_modes[index].height == height &&
            v9x_modes[index].bits_per_pixel == bits_per_pixel) {
            return &v9x_modes[index];
        }
    }
    return 0;
}


static void v9x_apply_mode(const V9X_HW16_MODE *mode)
{
    WORD mode_555;

    v9x_selected_mode = mode;
    v9x_active_vbe_mode = mode->vbe_mode;
#ifdef V9X_HW16_PANEL_ROWS
    /* For the family's after_mode_set: show a part of the mode only. */
    v9x_active_small = (WORD)(v9x_active_vbe_mode & V9X_MODE_CARRIED_SMALL);
    /* A carried 256-colour row (vbe_modes.h): the carrier's own number. */
    v9x_active_vbe_mode &=
        (WORD)~(V9X_MODE_CARRIED_8BPP | V9X_MODE_CARRIED_SMALL);
#endif
    /*
     * A 5:5:5 desktop is the same row programmed through its 15 bpp
     * sibling. The row keeps saying 16 bits, because that is what Windows
     * calls both layouts and what the pitch arithmetic needs; only the mode
     * number and the published masks change, and one function decides both so
     * they cannot disagree.
     */
    mode_555 = v9x_modes16_row_555_mode(mode);
    if (mode_555 != 0u) {
        v9x_active_vbe_mode = mode_555;
    }
    v9x_active_visible_bytes =
        (DWORD)mode->pitch * (DWORD)mode->height;
    v9x_active_width = mode->width;
    v9x_active_pitch = mode->pitch;
#ifdef V9X_CONVERT_16BPP
    /* These two describe the card: what the VDD saves and what is scanned
     * out. */
    {
        const V9X_HW16_MODE *screen = v9x_modes16_screen_row(mode);

        if (screen != 0) {
            v9x_active_visible_bytes =
                (DWORD)screen->pitch * (DWORD)screen->height;
            v9x_active_pitch = screen->pitch;
        }
    }
#endif
    v9x_palettized = mode->bits_per_pixel == 8u ? 1u : 0u;
}

static void v9x_select_requested_mode(void)
{
    const V9X_HW16_MODE *requested = 0;

#if V9X_FORCE_MODE_INDEX >= 0
    requested = &v9x_modes[V9X_FORCE_MODE_INDEX];
#else
    V9X_DISPLAY_INFO display_info;
    BYTE *bytes = (BYTE *)&display_info;
    WORD index;

    for (index = 0u; index < sizeof(display_info); ++index) {
        bytes[index] = 0u;
    }
    if (V9xVddGetDisplayConfig(&display_info) != 0u) {
        requested = v9x_find_mode(display_info.width, display_info.height,
                                  display_info.bits_per_pixel);
        /* The configured mode always wins when it resolves. Only when it is
         * absent or hidden may the panel's EDID preference stand in, at the
         * same storage depth - a monitor change never overrides a valid
         * selection, and EDID never invents a row v9x_find_mode could not
         * have returned itself. */
        if (requested == 0) {
            requested = v9x_modes16_edid_mode(display_info.bits_per_pixel);
        }
        if (display_info.dpi >= 72u && display_info.dpi <= 200u) {
            v9x_dpi = display_info.dpi;
        }
    }
#endif
    if (requested == 0) {
        /* Fallback follows publication: the first published row, which is
         * baseline row zero everywhere except a machine whose scan
         * contradicts it. */
        requested = &v9x_modes[v9x_runtime_first];
    }
    v9x_apply_mode(requested);
}

LPVOID v9x_dd_active_pdevice(void)
{
    return (LPVOID)v9x_driver_pdevice;
}

/* Diagnostics for the DIBENG fault investigation: the live framebuffer
 * selector, and how many times the driver has been enabled and disabled.
 * Disable frees this selector, so a stale copy anywhere else would dangle. */
WORD v9x_dd_screen_selector(void)
{
    return v9x_screen_selector;
}

WORD v9x_dd_enable_count(void)
{
    return v9x_enable_count;
}

WORD v9x_dd_disable_count(void)
{
    return v9x_disable_count;
}

/*
 * The mode the hardware sequence is currently bringing up.
 *
 * Deliberately not v9x_dd_active_mode: that one reports what the DIB Engine is
 * drawing into and so is gated on v9x_enabled, which is not set until the
 * PDEVICE has been built. V9xHardwareEnable runs before that and needs the row
 * it is enabling, to ask the BIOS whether the mode it just set agrees with the
 * family's table. v9x_selected_mode is stamped by v9x_apply_mode, which every
 * path runs before the hardware sequence starts.
 */
WORD v9x_selected_mode_geometry(WORD FAR *width, WORD FAR *height,
                                WORD FAR *bpp, WORD FAR *pitch)
{
    const V9X_HW16_MODE *mode = v9x_selected_mode;

    if (mode == 0) {
        return 0u;
    }
#ifdef V9X_CONVERT_16BPP
    /* The hardware sequence sets and checks the 32 bpp mode. */
    if (v9x_modes16_screen_row(mode) != 0) {
        mode = v9x_modes16_screen_row(mode);
    }
#endif
#ifdef V9X_HW16_PANEL_ROWS
    /* The hardware sequence sets and checks the 16 bpp mode that carries a
     * 256-colour row; the plane turns to 8 bpp, and to the row's size, with
     * the first palette (hw16.h load_palette). */
    v9x_vbe_carrier_geometry(mode, width, height, bpp, pitch);
#else
    *width = mode->width;
    *height = mode->height;
    *bpp = mode->bits_per_pixel;
    *pitch = mode->pitch;
#endif
    return 1u;
}

WORD v9x_dd_active_mode(WORD FAR *width, WORD FAR *height,
                        WORD FAR *bpp, WORD FAR *pitch)
{
    if (v9x_enabled == 0u || v9x_active_mode == 0) {
        return 0u;
    }
    *width = v9x_active_mode->width;
    *height = v9x_active_mode->height;
    *bpp = v9x_active_mode->bits_per_pixel;
    *pitch = v9x_active_mode->pitch;
    return 1u;
}

/*
 * A boot marker any _TEXT caller may write.
 *
 * v9x_boot_trace is static and every marker it wrote came from this file, so
 * the window between `libmain` and `query-start` - which is where DriverInit
 * makes its one call into the Intel family's second code segment - had no
 * markers in it at all. A netbook that stopped there left `libmain` on disk
 * and nothing else, and the failure point had to be inferred from the
 * timestamp of a different file. Measured 2026-09-15: that inference was the
 * weakest link in the whole diagnosis.
 *
 * Under V9X_BOOT_TRACE only, like every other marker.
 */
void v9x_display_boot_mark(const char FAR *stage)
{
#ifdef V9X_BOOT_TRACE
    (void)v9x_boot_trace(stage);
#else
    (void)stage;
#endif
}

/*
 * A boot fact that is not a stage.
 *
 * `Stage` is last-writer-wins, which is right for "how far did it get" and
 * wrong for anything whose earlier value matters. A driver entry point called
 * twice overwrites its own evidence, and that is precisely the case this was
 * added to tell apart.
 */
void v9x_display_boot_note(const char FAR *key, const char FAR *value)
{
#ifdef V9X_BOOT_TRACE
    V9xEnsureDiagDir();
    WritePrivateProfileString("Velocity9x", key, value, V9X_DIAG_BOOT_INI);
    WritePrivateProfileString(0, 0, 0, V9X_DIAG_BOOT_INI);
#else
    (void)key;
    (void)value;
#endif
}

void v9x_display_boot_log(void)
{
    WORD index;

    /* Stamp the family table into the DGROUP variables runtime.asm reads,
     * before any DDI entry point can run. V9XHARDWAREENABLE is reached only
     * through Enable, which is long after LibMain. */
    v9x_pci_count = v9x_hw16.device_count;
    if (v9x_pci_count > V9X_PCI_ID_LIMIT) {
        v9x_pci_count = V9X_PCI_ID_LIMIT;
    }
    for (index = 0u; index < v9x_pci_count; ++index) {
        v9x_pci_vendor[index] = v9x_hw16.devices[index]->vendor_id;
        v9x_pci_device[index] = v9x_hw16.devices[index]->device_id;
    }
    v9x_vbe_mode_flags = v9x_hw16.vbe_mode_flags;
    v9x_map_pages_hi = v9x_hw16.map_pages_hi;
    v9x_map_pages_lo = v9x_hw16.map_pages_lo;
    /* Build the runtime table before the first v9x_apply_mode and before any
     * DDI entry point can run. Its transaction falls back to the baseline
     * table with every row published, so this line cannot make load worse
     * than the static path it replaces. */
    v9x_modes16_init();
    v9x_apply_mode(&v9x_modes[v9x_runtime_first]);
    v9x_serial_write("V9X-DRV load build=" V9X_BUILD_ID "\r\n");
    /* Boot-capture evidence shows ring-3 serial writes from LibMain do not
     * normally reach the host log. The INI marker is strong load evidence,
     * but its absence is inconclusive because the early file write can fail. */
#ifdef V9X_BOOT_TRACE
    /*
     * A second instance must not overwrite the owner's Stage=: on M-HNBJNV
     * (2026-11-15) a refused instance left Stage=libmain over a healthy
     * boot's enable-ok. The trail still gets the line.
     */
    if (v9x_display_owned_elsewhere() != 0u) {
#ifdef V9X_DURABLE_TRAIL
        v9x_durable_trail("libmain");
#endif
        return;
    }
    if (!v9x_boot_trace("libmain")) {
        v9x_serial_write("V9X-DRV trace-write-fail stage=libmain build="
                         V9X_BUILD_ID "\r\n");
    }
#endif
}

static void v9x_set_color(RGBQUAD FAR *entry,
                          BYTE red,
                          BYTE green,
                          BYTE blue,
                          BYTE flags)
{
    entry->rgbRed = red;
    entry->rgbGreen = green;
    entry->rgbBlue = blue;
    entry->rgbReserved = flags;
}

static void v9x_build_palette(RGBQUAD FAR *palette)
{
    WORD index;

    for (index = 0u; index < V9X_PALETTE_ENTRIES; ++index) {
        v9x_set_color(&palette[index], 0u, 0u, 0u, V9X_COLOR_NONSTATIC);
    }

    v9x_set_color(&palette[0],   0u,   0u,   0u, 0u);
    v9x_set_color(&palette[1], 128u,   0u,   0u, 0u);
    v9x_set_color(&palette[2],   0u, 128u,   0u, 0u);
    v9x_set_color(&palette[3], 128u, 128u,   0u, 0u);
    v9x_set_color(&palette[4],   0u,   0u, 128u, 0u);
    v9x_set_color(&palette[5], 128u,   0u, 128u, 0u);
    v9x_set_color(&palette[6],   0u, 128u, 128u, 0u);
    v9x_set_color(&palette[7], 192u, 192u, 192u, V9X_COLOR_MAP_TO_WHITE);
    v9x_set_color(&palette[8], 192u, 220u, 192u,
                  V9X_COLOR_NONSTATIC | V9X_COLOR_MAP_TO_WHITE);
    v9x_set_color(&palette[9], 166u, 202u, 240u,
                  V9X_COLOR_NONSTATIC | V9X_COLOR_MAP_TO_WHITE);

    v9x_set_color(&palette[246], 255u, 251u, 240u,
                  V9X_COLOR_NONSTATIC | V9X_COLOR_MAP_TO_WHITE);
    v9x_set_color(&palette[247], 160u, 160u, 164u,
                  V9X_COLOR_NONSTATIC | V9X_COLOR_MAP_TO_WHITE);
    v9x_set_color(&palette[248], 128u, 128u, 128u, V9X_COLOR_MAP_TO_WHITE);
    v9x_set_color(&palette[249], 255u,   0u,   0u, 0u);
    v9x_set_color(&palette[250],   0u, 255u,   0u, V9X_COLOR_MAP_TO_WHITE);
    v9x_set_color(&palette[251], 255u, 255u,   0u, V9X_COLOR_MAP_TO_WHITE);
    v9x_set_color(&palette[252],   0u,   0u, 255u, 0u);
    v9x_set_color(&palette[253], 255u,   0u, 255u, 0u);
    v9x_set_color(&palette[254],   0u, 255u, 255u, V9X_COLOR_MAP_TO_WHITE);
    v9x_set_color(&palette[255], 255u, 255u, 255u, V9X_COLOR_MAP_TO_WHITE);
}

#ifdef V9X_HW16_LOAD_PALETTE
static void v9x_gamma_after_palette(void);
#endif

/* The family's own registers, the DAC ports or VBE 4F09h: palette16.c
 * decides. */
static void v9x_program_palette(WORD start, WORD count)
{
    if (v9x_color_table == 0 || start >= V9X_PALETTE_ENTRIES) {
        return;
    }
    if (count > V9X_PALETTE_ENTRIES - start) {
        count = V9X_PALETTE_ENTRIES - start;
    }
#ifdef V9X_HW16_LOAD_PALETTE
    if (v9x_palette16_load(v9x_color_table, start, count) != 0u) {
        v9x_gamma_after_palette();
    }
#else
    v9x_palette16_load(v9x_color_table, start, count);
#endif
}

/*
 * The gamma ramp, into the DAC table a family's high-colour modes are
 * scanned out through, by its V9X_HW16_OPS.load_gamma hook.
 *
 * GDI hands a ramp of 3 x 256 WORDs, red then green then blue; the DAC
 * holds 8 bits a channel at most, so the high byte is kept, as ATI's
 * MACXW4.DRV keeps it, and a read-back returns that byte shifted up.
 * v9x_gamma_loaded says whether anything but the identity has been set,
 * so a mode set - after which the BIOS has reloaded the table - restores
 * only a ramp somebody asked for.
 */
static BYTE v9x_gamma_table[3][V9X_PALETTE_ENTRIES];
static WORD v9x_gamma_loaded = 0u;
static WORD v9x_gamma_initialised = 0u;
static WORD v9x_gamma_sets = 0u;
static WORD v9x_gamma_writes = 0u;
/* The first sets are recorded in V9XESC.INI's [Velocity9xGamma]: count,
 * whether the DAC was written, and entries 64 and 128 of the red ramp. */
#define V9X_GAMMA_LOGGED 16u

static void v9x_gamma_hex(char *text, WORD value)
{
    static const char hex[] = "0123456789ABCDEF";
    WORD index;

    for (index = 0u; index < 4u; ++index) {
        text[index] = hex[(value >> ((3u - index) * 4u)) & 15u];
    }
    text[4] = '\0';
}

static void v9x_gamma_log(void)
{
    char line[40];

    if (v9x_gamma_sets > V9X_GAMMA_LOGGED) {
        return;
    }
    v9x_gamma_hex(line, v9x_gamma_sets);
    line[4] = ' ';
    v9x_gamma_hex(line + 5, v9x_gamma_writes);
    line[9] = ' ';
    v9x_gamma_hex(line + 10, (WORD)v9x_gamma_table[0][64] << 8);
    line[14] = ' ';
    v9x_gamma_hex(line + 15, (WORD)v9x_gamma_table[0][128] << 8);
    v9x_debug16_write("Velocity9xGamma", "SetsWritesRed64Red128",
                              line, V9X_DIAG_ESC_INI);
}

/* A family hook, the family's word that the hook's table is this device's
 * DAC, and a device that names the register window it writes through: the
 * ATI family's tier-0 VT2, VT3 and VT4 have no window, and claiming gamma
 * there would accept ramps that change nothing. */
static WORD v9x_gamma_hardware(void)
{
    const V9X_HW16_DEVICE *device;

    if (v9x_hw16.load_gamma == 0 || v9x_hw16.gamma_device == 0) {
        return 0u;
    }
    /* GDI asks for the caps before Enable has scanned PCI, when the active
     * device is still the family's first entry (the ATI family's VT2);
     * the scan is PCI BIOS reads only, safe to make here. */
    if (v9x_pci_match == 0xffffu) {
        (void)V9xHardwarePresent();
    }
    device = v9x_hw16_active_device();
    return device != 0 &&
           device->fill_engine_descriptor != 0 &&
           v9x_hw16.gamma_device(device) != 0u;
}

static WORD v9x_gamma_available(void)
{
    return v9x_gamma_hardware() && v9x_palettized == 0u;
}

static void v9x_gamma_identity(void)
{
    WORD index;

    for (index = 0u; index < V9X_PALETTE_ENTRIES; ++index) {
        v9x_gamma_table[0][index] = (BYTE)index;
        v9x_gamma_table[1][index] = (BYTE)index;
        v9x_gamma_table[2][index] = (BYTE)index;
    }
    v9x_gamma_initialised = 1u;
}

#ifdef V9X_HW16_LOAD_PALETTE
/*
 * A palette went into the family's own table. Where that is also the table
 * a high-colour mode's gamma goes through, as on the AVIVO Radeons, nothing
 * says the BIOS puts it back at the next mode set, so the next high-colour
 * Enable writes the ramp: the one last asked for, or the identity. Only in
 * a family with that hook; nvidia's _TEXT has no room for it.
 */
static void v9x_gamma_after_palette(void)
{
    if (v9x_gamma_loaded != 0u || v9x_gamma_hardware() == 0u) {
        return;
    }
    if (v9x_gamma_initialised == 0u) {
        v9x_gamma_identity();
    }
    v9x_gamma_loaded = 1u;
}
#endif

/*
 * The ramp into the family's DAC table, through its register window: the
 * device's engine descriptor names the window and V9xEngineSelector maps
 * it, as the GDI acceleration does. 0 when the family or device has no
 * window or the hook declined.
 */
static WORD v9x_program_gamma(void)
{
#ifdef V9X_GAMMA_OWN_WINDOW
    /* The engine hook is not asked for the window here: on Haswell it opens
     * the engine again, and a game calls this in the middle of its drawing.
     * The family's hook has a window of its own, bound at Enable. */
    return v9x_hw16.load_gamma(0, 0ul, &v9x_gamma_table[0][0]);
#else
    const V9X_HW16_DEVICE *device = v9x_hw16_active_device();
    DWORD control_base = 0ul;
    DWORD aperture_bytes = 0ul;
    DWORD engine_type = 0ul;
    DWORD engine_caps = 0ul;
    DWORD gtt_base = 0ul;
    DWORD ring_base = 0ul;
    DWORD ring_size = 0ul;
    WORD selector;

    if (v9x_hw16.load_gamma == 0 || device == 0 ||
        device->fill_engine_descriptor == 0) {
        return 0u;
    }
    device->fill_engine_descriptor(V9xLinearBase(), &control_base,
                                   &aperture_bytes, &engine_type,
                                   &engine_caps, &gtt_base, &ring_base,
                                   &ring_size);
    if (control_base == 0ul || aperture_bytes == 0ul) {
        return 0u;
    }
    selector = V9xEngineSelector(control_base,
                                 aperture_bytes > 0x10000ul
                                     ? 0xffffu
                                     : (WORD)(aperture_bytes - 1ul));
    if (selector == 0u) {
        return 0u;
    }
    return v9x_hw16.load_gamma(
        (volatile unsigned char FAR *)((DWORD)selector << 16),
        aperture_bytes > 0x10000ul ? 0x10000ul : aperture_bytes,
        &v9x_gamma_table[0][0]);
#endif
}

/*
 * GDI's ordinal 32, for SetDeviceGammaRamp (set non-zero) and
 * GetDeviceGammaRamp. The arguments are those of ATI's DDIGAMMARAMP:
 * RETF 10, the flag at [bp+0Ah] and the ramp at [bp+6]. Returns 1 when
 * done, 0 when this mode or family has no gamma.
 */
DWORD __loadds FAR PASCAL DdiGammaRamp(LPVOID device,
                                       WORD set,
                                       LPVOID ramp)
{
    WORD FAR *words = (WORD FAR *)ramp;
    WORD channel;
    WORD index;

    (void)device;
    if (ramp == 0 || !v9x_gamma_available()) {
        return 0ul;
    }
    if (!v9x_gamma_initialised) {
        v9x_gamma_identity();
    }
    if (set == 0u) {
        for (channel = 0u; channel < 3u; ++channel) {
            for (index = 0u; index < V9X_PALETTE_ENTRIES; ++index) {
                words[channel * V9X_PALETTE_ENTRIES + index] =
                    (WORD)((WORD)v9x_gamma_table[channel][index] << 8);
            }
        }
        return 1ul;
    }
    for (channel = 0u; channel < 3u; ++channel) {
        for (index = 0u; index < V9X_PALETTE_ENTRIES; ++index) {
            v9x_gamma_table[channel][index] =
                (BYTE)(words[channel * V9X_PALETTE_ENTRIES + index] >> 8);
        }
    }
    v9x_gamma_loaded = 1u;
    /*
     * Written now unless the driver is disabled (a full-screen DOS box),
     * after which Enable writes it. Not gated on the DIB engine's BUSY
     * flag as SetPalette is: a DirectDraw game holds BUSY for as long as it
     * runs, and Thief II's brightness slider was stored and never shown
     * (A8U4I5 boot 475: ramp 7700/AF00 held, DAC still the identity).
     */
    ++v9x_gamma_sets;
    if (v9x_enabled != 0u && v9x_program_gamma() != 0u) {
        ++v9x_gamma_writes;
    }
    v9x_gamma_log();
    return 1ul;
}

static void v9x_set_point(V9X_POINT_TYPE FAR *point, short x, short y)
{
    point->x = x;
    point->y = y;
}

/*
 * The global atom functions live in USER, which this module must not import:
 * GDI loads a display driver before USER exists, and an import of a module
 * that is not loaded fails the whole load (scripts\audit-family-binary.ps1
 * refuses it). USER is loaded by the time it asks for a GDIINFO query or an
 * Enable, so they are looked up by name then, as v9x_resolve_user_repaint
 * does for the repaint export. If the lookup fails the guard is off and the
 * driver behaves as it did before it existed.
 */
typedef ATOM (FAR PASCAL *V9X_ATOM_BY_NAME)(LPCSTR name);
typedef ATOM (FAR PASCAL *V9X_ATOM_DELETE)(ATOM atom);
static V9X_ATOM_BY_NAME v9x_global_add_atom;
static V9X_ATOM_BY_NAME v9x_global_find_atom;
static V9X_ATOM_DELETE v9x_global_delete_atom;
static WORD v9x_atom_resolved;

static WORD v9x_resolve_atom_functions(void)
{
    HMODULE user;

    if (v9x_atom_resolved == 0u) {
        /*
         * LibMain asks too. The boot's first instance loads before USER, so
         * a missing USER is not latched: it means "ask again later".
         */
        user = GetModuleHandle("USER");
        if (user == 0) {
            return 0u;
        }
        v9x_atom_resolved = 1u;
        v9x_global_add_atom =
            (V9X_ATOM_BY_NAME)GetProcAddress(user, "GLOBALADDATOM");
        v9x_global_find_atom =
            (V9X_ATOM_BY_NAME)GetProcAddress(user, "GLOBALFINDATOM");
        v9x_global_delete_atom =
            (V9X_ATOM_DELETE)GetProcAddress(user, "GLOBALDELETEATOM");
        if (v9x_global_add_atom == 0 || v9x_global_find_atom == 0 ||
            v9x_global_delete_atom == 0) {
            v9x_serial_write("V9X-DRV atom-exports-missing\r\n");
        }
    }
    return (WORD)(v9x_global_add_atom != 0 && v9x_global_find_atom != 0 &&
                  v9x_global_delete_atom != 0);
}

/* The ownership test described at v9x_owner_atom, without a trace. */
static WORD v9x_display_owned_elsewhere(void)
{
    if (v9x_owner_atom != 0) {
        return 0u;
    }
    if (v9x_resolve_atom_functions() == 0u) {
        return 0u;
    }
    return (WORD)((*v9x_global_find_atom)(V9X_DISPLAY_OWNER_ATOM) != 0);
}

/* The same test at the query and at Enable, which refuse on it. */
static WORD v9x_other_instance_owns_display(void)
{
    if (v9x_display_owned_elsewhere() == 0u) {
        return 0u;
    }
    /*
     * The trail only: Stage= in V9XBOOT.INI belongs to the owner, and a
     * refused instance must not make a healthy boot read as failed.
     */
#ifdef V9X_DURABLE_TRAIL
    v9x_durable_trail("refused-second-display");
#endif
    v9x_serial_write("V9X-DRV refused second display instance\r\n");
    return 1u;
}

static void v9x_claim_display(void)
{
    if (v9x_owner_atom == 0 && v9x_resolve_atom_functions() != 0u) {
        v9x_owner_atom = (*v9x_global_add_atom)(V9X_DISPLAY_OWNER_ATOM);
    }
}

static void v9x_release_display(void)
{
    if (v9x_owner_atom != 0) {
        (void)(*v9x_global_delete_atom)(v9x_owner_atom);
        v9x_owner_atom = 0;
    }
}

static WORD v9x_fill_gdi_info(V9X_GDI_INFO FAR *info,
                              LPSTR destination_type,
                              LPSTR output_file,
                              LPVOID data)
{
    WORD result;
    WORD extra_size;

    if (v9x_other_instance_owns_display() != 0u) {
        return 0u;
    }
    if (v9x_ever_enabled == 0u) {
        v9x_boot_trace("query-start");
    }
    if (v9x_enabled == 0u) {
        v9x_select_requested_mode();
    }
    if (v9x_ever_enabled == 0u) {
        v9x_boot_trace("query-mode-selected");
    }

    result = V9xDibEnableCall(info, 1u, destination_type, output_file, data);
    if (result == 0u || info->dpDEVICEsize <= 0) {
        v9x_boot_trace("fail-dib-query");
        return 0u;
    }

    v9x_dib_pdevice_size = (WORD)info->dpDEVICEsize;
    info->dpVersion = V9X_DRV_VERSION;
    info->dpTechnology = V9X_DT_RASDISPLAY;
    info->dpHorzSize = 208;
    info->dpVertSize = 156;
    info->dpHorzRes = v9x_selected_mode->width;
    info->dpVertRes = v9x_selected_mode->height;
    info->dpBitsPixel = v9x_selected_mode->bits_per_pixel;
    info->dpPlanes = 1;
    info->dpNumBrushes = -1;
    info->dpNumFonts = 0;
    /*
     * Reserve the colour table at every depth, not just at 8 bpp.
     *
     * GDI allocates the PDEVICE once, from the size reported by the first
     * query, and a live depth change rebuilds inside that same allocation.
     * Sizing it for the current depth made the 8-bpp PDEVICE 1 KiB larger
     * than the 16-bpp one, so switching down could not fit and the driver
     * had to refuse depth changes outright. Reserving the maximum costs
     * 1 KiB at 16 bpp and makes the switch expressible.
     */
    extra_size = V9X_BITMAP_HEADER_SIZE + V9X_PALETTE_BYTES;
    info->dpRaster |= V9X_RC_DIBTODEV;
    if (v9x_palettized != 0u) {
        info->dpNumPens = 16;
        info->dpNumColors = 20;
        info->dpRaster |= V9X_RC_PALETTE;
        info->dpNumPalReg = V9X_PALETTE_ENTRIES;
        info->dpPalReserved = 20u;
        info->dpColorRes = 18u;
    } else {
        info->dpNumPens = -1;
        info->dpNumColors = -1;
        info->dpRaster &= (WORD)~V9X_RC_PALETTE;
        info->dpNumPalReg = 0u;
        info->dpPalReserved = 0u;
        info->dpColorRes = 0u;
    }
    info->dpDEVICEsize = (short)(v9x_dib_pdevice_size + extra_size);
    if (v9x_pdevice_allocated == 0u) {
        v9x_pdevice_allocated = (WORD)info->dpDEVICEsize;
    }

    v9x_set_point(&info->dpMLoWin, 2080, 1560);
    v9x_set_point(&info->dpMLoVpt, (short)v9x_selected_mode->width,
                  -(short)v9x_selected_mode->height);
    v9x_set_point(&info->dpMHiWin, 20800, 15600);
    v9x_set_point(&info->dpMHiVpt, (short)v9x_selected_mode->width,
                  -(short)v9x_selected_mode->height);
    v9x_set_point(&info->dpELoWin, 325, 325);
    v9x_set_point(&info->dpELoVpt, v9x_selected_mode->english_low,
                  -v9x_selected_mode->english_low);
    v9x_set_point(&info->dpEHiWin, 1625, 1625);
    v9x_set_point(&info->dpEHiVpt, v9x_selected_mode->english_high,
                  -v9x_selected_mode->english_high);
    v9x_set_point(&info->dpTwpWin, 2340, 2340);
    v9x_set_point(&info->dpTwpVpt, v9x_selected_mode->english_high,
                  -v9x_selected_mode->english_high);

    info->dpLogPixelsX = (short)v9x_dpi;
    info->dpLogPixelsY = (short)v9x_dpi;
    info->dpDCManage = V9X_DC_IGNORE_DFNP;
    /* C1_DIBENGINE is a statement of fact to GDI: this driver builds its
     * PDEVICE with CreateDIBPDevice and forwards output to the DIB Engine.
     * It was briefly dropped on the theory that it caused DirectDraw to
     * publish DDCAPS_NOHARDWARE; that cause was measured to be an incomplete
     * dwRops table (see dd16.c), so the accurate declaration is restored.
     * C1_SLOW_CARD stays off now that fills reach the Trio64 engine.
     * C1_GAMMA_RAMP, above 8 bpp on a family with a load_gamma hook,
     * lets GDI accept SetDeviceGammaRamp - DirectDraw's gamma
     * control and Thief II's brightness - which arrives at ordinal 32,
     * DdiGammaRamp. Claimed without that export it crashed
     * DirectDrawCreate (A8U4I5 boot 472). */
    info->dpCaps1 |= V9X_C1_DIBENGINE | V9X_C1_REINIT_ABLE |
                     V9X_C1_BYTE_PACKED | V9X_C1_COLORCURSOR;
    if (v9x_gamma_hardware() &&
        v9x_selected_mode->bits_per_pixel > 8u) {
        info->dpCaps1 |= V9X_C1_GAMMA_RAMP;
    }
    if (v9x_ever_enabled == 0u) {
        v9x_boot_trace("query-ok");
    }
    return V9X_GDIINFO_SIZE;
}

/*
 * Give the screen back to VGA text mode: every path that stops driving the
 * display ends here. INT 10h AX=0003h alone is not enough on an adapter
 * whose own mode overrides the VGA (hw16.h leave_mode): on VMware, Restart
 * in MS-DOS mode ran DOS behind a picture of the empty desktop (GitHub issue
 * 40, docs\issues\2026-12-23-vm-restart-in-ms-dos-mode-keeps-the-desktop.md).
 * The adapter lets go first, so the BIOS sets a mode that can be seen.
 */
static void v9x_release_hardware(void)
{
#if defined(V9X_HW16_SET_MODE) || defined(V9X_HW16_LEAVE_MODE)
    if (v9x_hw16.leave_mode != 0) {
        v9x_hw16.leave_mode();
    }
#endif
    V9xHardwareDisable();
}

static WORD v9x_build_pdevice(LPVOID device_info,
                              LPSTR destination_type,
                              LPSTR output_file,
                              LPVOID data)
{
    BITMAPINFO FAR *bitmap_info;
    DWORD created;
    WORD bits_selector;
    WORD pdevice_flags = V9X_DE_MINIDRIVER | V9X_DE_VRAM;

    if (v9x_other_instance_owns_display() != 0u) {
        return 0u;
    }
    if (v9x_dib_pdevice_size == 0u) {
        v9x_boot_trace("fail-pdevice-size");
        return 0u;
    }
    v9x_boot_trace("enable-start");
    if (v9x_hardware_acceptable() == 0u) {
        v9x_boot_trace("fail-hardware-present");
        v9x_serial_write("V9X-DRV enable-fail stage=device-id\r\n");
        return 0u;
    }
    /*
     * The 16 bpp layout, now that the chip is known and before anything
     * downstream is told about it: the FIVE6FIVE flag below, the VBE mode
     * number the hardware sequence programs, and the masks DirectDraw
     * publishes all follow this. v9x_dd_d3d_configure runs again later at its
     * usual place; it is a pure read of SYSTEM.INI and the chip descriptor, so
     * running it early costs nothing and changes nothing. The re-apply
     * refreshes v9x_active_vbe_mode for the row the query stage selected.
     */
    v9x_dd_d3d_configure();
    v9x_modes16_resolve_layout(v9x_dd_d3d_state_code(),
                               v9x_dd_engine_wants_555());
    if (v9x_selected_mode != 0) {
        v9x_apply_mode(v9x_selected_mode);
    }
    /*
     * Before any call into the VDD, because the main VDD asks the mini-VDD for
     * the card's total memory exactly once per boot and does so during the
     * pre-mode call below - measured, and it never asks again. Establishing the
     * figure inside V9xHardwareEnable, as the driver used to, is too late by
     * one call.
     */
    v9x_establish_vdd_vram_size();
    if (V9xVddPreMode() == 0u) {
        v9x_boot_trace("fail-vdd-pre-mode");
        v9x_serial_write("V9X-DRV enable-fail stage=vdd-pre-mode\r\n");
        return 0u;
    }
    /*
     * From here every return closes the VDD_PRE_MODE_CHANGE above: a
     * successful (re-)registration sends VDD_POST_MODE_CHANGE itself
     * (runtime.asm), and each failure sends it through V9xVddPostMode,
     * which does nothing while the driver is not registered. Left open, the
     * master VDD believes a mode change is still in flight; a failed live
     * switch then sent a second PRE for the revert
     * (docs\issues\2026-12-19-vdd-mode-change-bracket-unbalanced.md).
     */
    v9x_screen_selector = V9xHardwareEnable();
    if (v9x_screen_selector == 0u) {
        v9x_trace_hardware_failure();
        v9x_serial_write("V9X-DRV enable-fail stage=mode-map\r\n");
        V9xVddPostMode();
        return 0u;
    }
    if ((v9x_reenabling != 0u ? V9xVddReregister()
                              : V9xVddRegister()) == 0u) {
        v9x_boot_trace("fail-vdd-register");
        v9x_serial_write("V9X-DRV enable-fail stage=vdd-register\r\n");
        V9xVddPostMode();
        if (v9x_reenabling == 0u) {
            v9x_release_hardware();
            v9x_screen_selector = 0u;
        }
        return 0u;
    }

    if (V9xDibEnableCall(device_info, 0u, destination_type,
                         output_file, data) == 0u) {
        v9x_boot_trace("fail-dib-enable");
        v9x_serial_write("V9X-DRV enable-fail stage=dib-enable\r\n");
        if (v9x_reenabling == 0u) {
            V9xVddUnregister();
            v9x_release_hardware();
            v9x_screen_selector = 0u;
        }
        return 0u;
    }
    /*
     * Three-way, not two. DIBENG.INC defines exactly two layout flags -
     * PALETTIZED and FIVE6FIVE ("16 bpp, 565 color format") - and nothing for
     * 24 or 32 bpp, where the engine takes the layout from biBitCount in the
     * BITMAPINFO built below. Claiming FIVE6FIVE at those depths, which the
     * old else-branch did for anything that was not 8 bpp, would tell the
     * engine to pack three channels into the first two bytes of each pixel.
     */
    if (v9x_palettized != 0u) {
        (void)V9xDibSetPaletteTranslateCall(0, device_info);
        pdevice_flags |= V9X_DE_PALETTIZED;
    } else if (v9x_selected_mode->bits_per_pixel == 16u &&
               v9x_modes16_row_is_555(v9x_selected_mode) == 0u) {
        /*
         * The third of three places that have to agree about a 16 bpp
         * layout, with the VBE mode number and the DirectDraw masks. Without
         * FIVE6FIVE the engine draws 5:5:5, which is what the row above asks
         * for when it asks for it; DirectDraw's primary format follows this
         * flag rather than ddpfDisplay, measured on 2026-09-02
         * (docs\decisions\2026-09-02-a-555-desktop-needs-three-places-to-agree.md).
         */
        pdevice_flags |= V9X_DE_FIVE6FIVE;
    }

    /*
     * The PDEVICE is GDI's allocation and cannot grow. Reserving the colour
     * table at every depth is what makes a live depth change fit, but verify
     * it rather than trusting it: overrunning GDI's buffer would corrupt the
     * heap silently, while refusing the switch is recoverable.
     */
    if (v9x_pdevice_allocated != 0u &&
        (DWORD)v9x_dib_pdevice_size + V9X_BITMAP_HEADER_SIZE +
            V9X_PALETTE_BYTES > (DWORD)v9x_pdevice_allocated) {
        v9x_boot_trace("fail-pdevice-too-small");
        return 0u;
    }
    bitmap_info = (BITMAPINFO FAR *)
        ((BYTE FAR *)device_info + v9x_dib_pdevice_size);
    bitmap_info->bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bitmap_info->bmiHeader.biWidth = v9x_selected_mode->width;
    bitmap_info->bmiHeader.biHeight = v9x_selected_mode->height;
    bitmap_info->bmiHeader.biPlanes = 1u;
    bitmap_info->bmiHeader.biBitCount = v9x_selected_mode->bits_per_pixel;
    bitmap_info->bmiHeader.biCompression = BI_RGB;
#ifdef V9X_CONVERT_16BPP
    /* The surface GDI is given, which need not be what the card shows. */
    bitmap_info->bmiHeader.biSizeImage =
        (DWORD)v9x_selected_mode->pitch * (DWORD)v9x_selected_mode->height;
#else
    bitmap_info->bmiHeader.biSizeImage = v9x_active_visible_bytes;
#endif
    bitmap_info->bmiHeader.biXPelsPerMeter = 0;
    bitmap_info->bmiHeader.biYPelsPerMeter = 0;
    bitmap_info->bmiHeader.biClrUsed =
        v9x_palettized != 0u ? V9X_PALETTE_ENTRIES : 0u;
    bitmap_info->bmiHeader.biClrImportant = bitmap_info->bmiHeader.biClrUsed;

    if (v9x_palettized != 0u) {
        v9x_color_table = bitmap_info->bmiColors;
        /* During a live switch the BITMAPINFO color table in the reused
         * PDEVICE still holds the realized palette; do not reset it to the
         * defaults (vmdisp9x preserves it the same way). */
        if (v9x_reenabling == 0u || v9x_depth_changed != 0u) {
            v9x_build_palette(v9x_color_table);
        }
    } else {
        v9x_color_table = 0;
    }
    /*
     * Where the DIB Engine draws. The frame buffer, or on a family with the
     * screen shadow a copy of the same layout in system memory: the flag
     * stays V9X_DE_VRAM either way, because the DIB Engine has to keep
     * calling deBeginAccess, and that call is what says what to copy out.
     */
    bits_selector = v9x_screen_selector;
#ifdef V9X_SCREEN_SHADOW
    bits_selector = v9x_shadow_bits_selector();
#endif
    /* A family supplies build_screen_pdevice only when its BIOS-selected
     * scan-line layout is not reconstructed reliably by CreateDIBPDevice.
     * The proven S3 path leaves the hook null and uses the DIB Engine. */
#ifdef V9X_CONVERT_16BPP
    if (bits_selector == 0u) {
        /* No memory for a converted mode's frame buffer: refused below. */
        created = 0ul;
    } else
#endif
    if (v9x_hw16.build_screen_pdevice != 0) {
        created = v9x_hw16.build_screen_pdevice(device_info, bitmap_info,
                                                v9x_selected_mode,
                                                bits_selector,
                                                pdevice_flags);
    } else {
        created = V9xCreateDibPDeviceCall(bitmap_info, device_info,
                                         MAKELP(bits_selector, 0u),
                                         pdevice_flags);
    }
    if (created == 0ul) {
        v9x_boot_trace("fail-create-pdevice");
        v9x_serial_write("V9X-DRV enable-fail stage=create-pdevice\r\n");
#ifdef V9X_SCREEN_SHADOW
        v9x_shadow16_disable();
#endif
        if (v9x_reenabling == 0u) {
            V9xVddUnregister();
            v9x_release_hardware();
            v9x_screen_selector = 0u;
            v9x_color_table = 0;
        }
        return 0u;
    }

    v9x_driver_pdevice = (V9X_DIB_ENGINE FAR *)device_info;
    /*
     * A family scanning out at an unaliased stride (v9x_mode_pitch_unaliased)
     * draws at the mode's pitch, not the packed row. CreateDIBPDevice derives
     * the stride from biWidth - 1024 pixels, 2048 bytes - while 4F06h has set
     * the scanout to 2112, and the first boot with the wider stride showed
     * exactly that: Surface=pitch=2112 dwb=2048 dds=2048 and a sheared panel
     * (MICHAEL-NETBOOK, 2026-09-25). The two stride fields are set to the
     * mode's, as the retired Millennium II candidate's own record builder
     * did.
     *
     * Not only for that family. A row merged from the BIOS carries the
     * stride the BIOS reports, and stage 9 keeps the card scanning at it,
     * so a BIOS that pads a mode needs the same correction: the 2064W
     * reports 960 bytes for 800x600x8, and the first live switch to it
     * drew at 800 and sheared every row (Win98SE-Millennium, 2026-10-09:
     * Surface=pitch=960 dwb=800 dds=800). Where the strides already agree
     * this changes nothing.
     */
    if (v9x_selected_mode != 0 &&
        v9x_driver_pdevice->deWidthBytes != v9x_selected_mode->pitch) {
        v9x_driver_pdevice->deWidthBytes = v9x_selected_mode->pitch;
        v9x_driver_pdevice->deDeltaScan = (DWORD)v9x_selected_mode->pitch;
    }
    v9x_driver_pdevice->deBeginAccess = V9xDibBeginAccess;
    v9x_driver_pdevice->deEndAccess = V9xDibEndAccess;
#ifdef V9X_SCREEN_SHADOW
    /* The same DIB Engine routines behind them, plus the copy out of the
     * shadow when an access ends (shadow16.c). */
    if (v9x_shadow16_active() != V9X_FALSE) {
        v9x_driver_pdevice->deBeginAccess =
            (V9X_ACCESS_PROC)V9xShadowBeginAccess;
        v9x_driver_pdevice->deEndAccess =
            (V9X_ACCESS_PROC)V9xShadowEndAccess;
    }
#endif
    v9x_driver_pdevice->deVersion = V9X_DE_VERSION;
    /*
     * Resolve GDI acceleration against the mode and the chip now that both are
     * settled, and before anything can call ordinal 1. A ReEnable comes back
     * through here, which is what re-clamps the primitives to a new depth -
     * and what a latched poison has to survive, which is why the latch is a
     * DGROUP word and not a field of the PDEVICE this line just rebuilt.
     */
    v9x_gdi_accel_configure();
    /*
     * And the Direct3D back end, from the same section of the same file, at
     * the same point and for the same reasons. It has to be resolved before
     * anything can stamp engine capabilities into the DirectDraw shared
     * block, and that block is not built until DDRAW asks for it - which is
     * always after this.
     */
    v9x_dd_d3d_configure();
    /*
     * The surface layout the DIB Engine actually settled on, next to the one
     * the mode table asked for.
     *
     * Nothing published these, and their disagreement is invisible to every
     * other check the driver makes: GDI draws and reads back through the same
     * deWidthBytes, so a wrong one is self-consistent right up to the point
     * somebody looks at the screen. That is how the high-colour tiling on the
     * physical Trio64 went unnoticed through a green mode matrix. Four numbers
     * in the boot trace are what let the next person compare two cards instead
     * of guessing between them.
     */
    v9x_trace_surface_layout();
    v9x_trace_colour_layout();
    v9x_trace_vdd_reservation();
    if (v9x_palettized != 0u) {
        v9x_palette16_choose();
        v9x_program_palette(0u, V9X_PALETTE_ENTRIES);
        v9x_palette16_trace();
    } else if (v9x_gamma_loaded != 0u && v9x_gamma_available()) {
        (void)v9x_program_gamma();
    }
    v9x_enabled = 1u;
    v9x_ever_enabled = 1u;
    ++v9x_enable_count;
    /* The screen-switch hook asks USER to repaint at interrupt time, so
     * USER's repaint entry is looked up now, where GetProcAddress may run. */
    v9x_resolve_user_repaint();
    V9xHookScreenSwitch();
    v9x_active_mode = v9x_selected_mode;
    v9x_serial_write("V9X-DRV lfb=0x");
    v9x_serial_write_hex32(V9xHardwareBase());
    /* The figure actually in force, not a literal.
     *
     * This printed 00400000 unconditionally, which was true of every card the
     * driver had run on and is the same 4 MiB assumption that let a 2 MiB
     * card's over-advertised heap go unnoticed - the checkpoint agreed with the
     * bug. A checkpoint that cannot disagree with the code is not a checkpoint.
     *
     * Documented as 00400000 in the package INSTALL.TXT, which is now wrong for
     * any card that is not 4 MiB. */
    v9x_serial_write(" bytes=0x");
    v9x_serial_write_hex32(v9x_vbe_vram_bytes);
    v9x_serial_write("\r\n");
    v9x_serial_write_mode("V9X-DRV enable-ok mode=");
    v9x_serial_write(" lfb-mapped\r\n");
    v9x_publish_hardware_diagnostics();
    v9x_publish_hardware_event(
        v9x_reenabling != 0u ? V9X_HW16_EVENT_MODE_SWITCH :
        (v9x_enable_count == 1u ? V9X_HW16_EVENT_BOOT_ENABLE :
                                  V9X_HW16_EVENT_ENABLE),
        v9x_active_mode);
#ifdef V9X_INTEL_GMA_FAMILY
    /*
     * GDI acceleration and the hardware cursor again, now that the publish
     * above has had the mini-VDD map the engine. On Gen3 the descriptor
     * refuses until then (dd16.c re-resolves Direct3D for the same reason),
     * so the call before it found no engine, and copies and the cursor
     * stayed off on every boot that did not change mode afterwards - on the
     * GMA 950 netbook, 2026-11-24: GdiAcceleration=none, HwCursor=no-engine
     * (docs\issues\2026-11-24-gen3-gdi-and-cursor-off-until-a-mode-change.md).
     * The keys are written again so V9XHW.INI says what this boot runs.
     */
    v9x_gdi_accel_configure();
    v9x_write_engine_keys();
#endif
    /* A live ReEnable owns a DIBENGINE BeginAccessRect exclusion until the
     * rebuilt PDEVICE has been finalized below. Calling DIBENGINE's SetInfo
     * from inside that exclusion re-enters DIBENG and can fault. The
     * ReEnable path publishes the refreshed HAL after EndAccessRect instead.
     * Normal Enable still performs the harmless pre-DDRAW refresh here. */
    if (v9x_reenabling == 0u) {
        (void)V9xDdCreateDriverObject(1u);
    }
    v9x_claim_display();
    v9x_boot_trace("enable-ok");
    /* The validated inventory is written only after a successful enable: a
     * boot that never reached the desktop must not leave a Complete=1 file
     * describing modes nothing verified. */
    v9x_modes16_write_inventory(v9x_active_mode);
    return 1u;
}

WORD __loadds FAR PASCAL Enable(LPVOID device_info,
                                WORD action,
                                LPSTR destination_type,
                                LPSTR output_file,
                                LPVOID data)
{
    if ((action & 1u) != 0u) {
        return v9x_fill_gdi_info((V9X_GDI_INFO FAR *)device_info,
                                 destination_type, output_file, data);
    }
    return v9x_build_pdevice(device_info, destination_type, output_file, data);
}

WORD __loadds FAR PASCAL Disable(LPVOID destination_device)
{
    V9X_DIB_ENGINE FAR *device =
        (V9X_DIB_ENGINE FAR *)destination_device;

    v9x_dosbox_trace("disable-enter");
    v9x_publish_hardware_event(V9X_HW16_EVENT_DISABLE, v9x_active_mode);
    if (device != 0) {
        device->deFlags |= V9X_DE_BUSY;
    }
    /* Last chance to say a bounded engine wait expired: the wait itself may
     * have run at interrupt time, where writing a file was not allowed. */
    v9x_gdi_accel_flush_report();
    v9x_enabled = 0u;
    ++v9x_disable_count;
    v9x_active_mode = 0;
#ifdef V9X_HW_CURSOR
    /* The overlay is not the DIB Engine's to take down. */
    V9xCursorHide();
#endif
    v9x_driver_pdevice = 0;
    v9x_color_table = 0;
    V9xUnhookScreenSwitch();
    V9xDdInvalidate();
    V9xVddUnregister();
#ifdef V9X_SCREEN_SHADOW
    v9x_shadow16_disable();
#endif
    v9x_dosbox_trace("disable-pre-hardware");
    v9x_release_hardware();
    v9x_screen_selector = 0u;
    v9x_release_display();
    v9x_serial_write("V9X-DRV disable\r\n");
    v9x_dosbox_trace("disable-exit");
    return 0xffffu;
}

/*
 * Force USER to repaint every window, the way every DDK display sample does
 * when it has changed the screen behind USER's back.
 *
 * Measured limit, recorded so nobody re-tries this as a cure: on the physical
 * Trio64 this does NOT fix the unrepainted desktop after a live mode switch
 * (docs\issues\2026-08-20-live-mode-switch-no-repaint-barry.md). Instrumented
 * on BARRY 2026-08-26, the export resolves to a valid far pointer and is
 * called exactly once per switch, and the desktop keeps the previous mode's
 * contents anyway - while an Explorer refresh straight afterwards repaints it
 * perfectly. Issued from inside ReEnable it is evidently too early to survive
 * whatever USER does next.
 *
 * It is kept because it is the right call on the paths the samples use it on:
 * a switch that failed and was reverted behind USER's back, and the deferred
 * request below.
 *
 * Deliberately not fatal and deliberately not checked - a driver that cannot
 * resolve the export is exactly as correct as this driver was before, so the
 * lookup failing must not fail the mode switch.
 */
static void v9x_resolve_user_repaint(void)
{
    if (v9x_repaint_resolved == 0u) {
        HMODULE user;

        v9x_repaint_resolved = 1u;
        user = GetModuleHandle("USER");
        if (user != 0) {
            v9x_user_repaint = GetProcAddress(
                user, (LPCSTR)MAKELONG(V9X_USER_REPAINT_ORDINAL, 0));
        }
        if (v9x_user_repaint == 0) {
            v9x_serial_write("V9X-DRV repaint-export-missing\r\n");
        }
    }
}

static void v9x_force_repaint(void)
{
    v9x_resolve_user_repaint();
    if (v9x_user_repaint != 0) {
        (*(void (FAR PASCAL *)(void))v9x_user_repaint)();
    }
}

/*
 * Ask for a repaint at the first moment USER will honour one: now if repaints
 * are enabled, otherwise on the enabling call.
 *
 * Measured on BARRY 2026-08-26: USER does not disable repaints around a
 * ChangeDisplaySettings - UserRepaintDisable is never called across a live
 * mode switch - so on that path this always takes the immediate branch, and
 * the immediate branch does not cure the unrepainted desktop. The deferral
 * exists for the screen-switch path the DDK samples use it for, where USER
 * does toggle the flag.
 */
static void v9x_request_repaint(void)
{
    if (v9x_repaint_disabled != 0u) {
        v9x_repaint_pending = 1u;
        return;
    }
    v9x_force_repaint();
}

/*
 * USER tells the driver whether repaint requests may be issued now. Exported
 * at ordinal 500, the ordinal every Windows 98 DDK display sample uses
 * (98DDK\src\display\mini\{framebuf,mini,s3v,xga}\*.DEF).
 *
 * Exporting it closes a real conformance gap - this driver had no ordinal 500
 * at all - but measurement says it is not the missing hook for a live mode
 * switch: USER never calls it across one. See v9x_request_repaint.
 */
void __loadds FAR PASCAL UserRepaintDisable(WORD disable)
{
    /* Traced because this is the one hook of ours that the DDK samples use on
     * the screen-switch path and nobody has measured there. If USER calls it
     * across a full-screen DOS box, it is a driver-side trigger on a round trip
     * where the main VDD is measured never to call our registered callback -
     * and the only such trigger left. See
     * docs\decisions\2026-08-29-dos-box-exit-tier0.md.
     */
    v9x_dosbox_trace(disable != 0u ? "urd-disable" : "urd-enable");

    v9x_repaint_disabled = disable != 0u ? 1u : 0u;
    if (disable == 0u && v9x_repaint_pending != 0u) {
        v9x_repaint_pending = 0u;
        v9x_force_repaint();
    }
}

WORD __loadds FAR PASCAL ReEnable(LPVOID destination_device,
                                  LPVOID gdi_info)
{
    V9X_DIB_ENGINE FAR *device =
        (V9X_DIB_ENGINE FAR *)destination_device;
    const V9X_HW16_MODE *previous_mode;

    if (device == 0 || gdi_info == 0 || v9x_enabled == 0u ||
        v9x_active_mode == 0) {
        return 0u;
    }

    /* GDI writes the requested mode to the registry before calling
     * ReEnable; re-read it the way vmdisp9x's ReEnable does. */
    previous_mode = v9x_active_mode;
    v9x_select_requested_mode();

    if (v9x_selected_mode == previous_mode) {
        /* Unchanged mode: restore the current mode, e.g. returning from a
         * full-screen DOS box. */
        v9x_dosbox_trace("reenable-same-mode");
        if (v9x_fill_gdi_info((V9X_GDI_INFO FAR *)gdi_info, 0, 0, 0) == 0u ||
            V9xHardwareReset() == 0u) {
            v9x_serial_write("V9X-DRV reenable-fail\r\n");
            v9x_dosbox_trace("reenable-fail");
            return 0u;
        }
        v9x_dosbox_trace("reenable-hardware-ok");
#ifdef V9X_SCREEN_SHADOW
        /* The mode set lost the desktop; the shadow kept it. */
        v9x_shadow16_flush_all();
#endif
        device->deFlags &= (WORD)~V9X_DE_BUSY;
#ifdef V9X_HW_CURSOR
        V9xCursorRestore();
#endif
        if (v9x_palettized != 0u) {
            v9x_program_palette(0u, V9X_PALETTE_ENTRIES);
        } else if (v9x_gamma_loaded != 0u && v9x_gamma_available()) {
            (void)v9x_program_gamma();
        }
        v9x_publish_hardware_diagnostics();
        v9x_publish_hardware_event(V9X_HW16_EVENT_MODE_RESTORE,
                                   v9x_active_mode);
        V9xVddPostMode();
        v9x_serial_write("V9X-DRV reenable-ok\r\n");
        v9x_dosbox_trace("reenable-exit");
        return 1u;
    }

    /* Live same-depth mode switch: rebuild the PDEVICE in place.
     *
     * This is not wrapped in BeginAccess / EndAccess: CreateDIBPDevice
     * replaces cursor bookkeeping inside the same PDEVICE, so an exclusion
     * begun against the old contents cannot safely be ended against the
     * rebuilt contents.
     *
     * That is a departure from the DDK samples, which do wrap it - the
     * framebuf, mini and s3v ReEnables all call DIB_BeginAccess with
     * CURSOREXCLUDE over the new screen rectangle, and s3v ends the exclusion
     * only when the cursor is a software one. This comment used to claim they
     * did not; they do, and the reason for differing is the one above rather
     * than a precedent. */
    v9x_reenabling = 1u;
    /* Arriving at 8 bpp from 16 bpp there is no realized palette in the
     * reused colour table to preserve, so it has to be rebuilt. */
    v9x_depth_changed = v9x_selected_mode->bits_per_pixel !=
                        previous_mode->bits_per_pixel ? 1u : 0u;
    if (v9x_build_pdevice(device, 0, 0, 0) == 0u) {
        /* Bring the previous mode back before reporting failure. */
        v9x_apply_mode(previous_mode);
        (void)v9x_build_pdevice(device, 0, 0, 0);
        v9x_reenabling = 0u;
        v9x_serial_write("V9X-DRV switch-fail\r\n");
        /* The previous mode was put back behind USER's back, so USER has no
         * reason to repaint and every sample forces one here. */
        v9x_request_repaint();
        return 0u;
    }
    v9x_reenabling = 0u;
    v9x_depth_changed = 0u;
    if (v9x_fill_gdi_info((V9X_GDI_INFO FAR *)gdi_info, 0, 0, 0) == 0u) {
        v9x_serial_write("V9X-DRV switch-fail stage=gdi-info\r\n");
        v9x_request_repaint();
        return 0u;
    }
    device->deFlags &= (WORD)~V9X_DE_BUSY;
#ifdef V9X_HW_CURSOR
    V9xCursorRestore();
#endif
    /* PDEVICE reconstruction is complete; it is now safe to call the
     * runtime's SetInfo reset callback. */
    (void)V9xDdCreateDriverObject(1u);
    /*
     * No V9xVddPostMode here: v9x_build_pdevice's VDD_PRE_MODE_CHANGE was
     * closed inside it, by V9xVddReregister's VDD_POST_MODE_CHANGE and
     * VDD_SAVE_DRIVER_STATE (runtime.asm). A call here sent both a second
     * time (docs\issues\2026-12-19-vdd-mode-change-bracket-unbalanced.md).
     * The unchanged-mode branch above sends no PRE and keeps its one call.
     */
    v9x_serial_write_mode("V9X-DRV switch-ok mode=");
    v9x_serial_write("\r\n");
    /*
     * No forced repaint here, deliberately. One was tried and measured not to
     * help (see v9x_force_repaint), and a successful switch is the one case
     * where USER already knows the mode changed - so on every target where
     * live switching works today this would be a redundant full-screen
     * repaint on the hot path, bought with nothing. The failure paths above
     * keep theirs, which is where the DDK samples use it.
     */
    return 1u;
}

WORD __loadds FAR PASCAL ValidateMode(LPVOID display_info)
{
    V9X_DISPLAY_VALIDATE_MODE FAR *mode =
        (V9X_DISPLAY_VALIDATE_MODE FAR *)display_info;
    const V9X_HW16_MODE *candidate;

    if (mode == 0 || mode->size < sizeof(*mode)) {
        return V9X_VALMODE_NO_WRONG_DRIVER;
    }
    if (v9x_hardware_acceptable() == 0u) {
        /* Guarded like the query-ok write: Windows disables and re-enables the
         * display during startup, so a ValidateMode call arriving after a
         * successful bring-up must not rewrite that marker with a failure. */
        if (v9x_ever_enabled == 0u) {
            v9x_trace_validate_hardware_failure();
        }
        return V9X_VALMODE_NO_WRONG_DRIVER;
    }
    candidate = v9x_find_mode((WORD)mode->width, (WORD)mode->height,
                              mode->bits_per_pixel);
    if (candidate == 0) {
        return V9X_VALMODE_NO_NOMEM;
    }
    /*
     * A row being in the table is not the same as the card having the memory
     * for it. The table is per family, the VRAM is per card: the 2 MiB
     * physical Trio64 shares its rows with a 4 MiB ViRGE, and 1024x768 at
     * 24 bpp needs 2.25 MiB. Refuse here rather than letting Enable set a
     * mode the card cannot scan out.
     *
     * v9x_vbe_vram_reported is zero until something has established it, and
     * zero means "not known" rather than "no memory" - an unmeasured card
     * keeps the old behaviour of trusting the table.
     *
     * NO_NOMEM is also what "not in the table" returns above. The two causes
     * are different but the answer GDI needs is the same, and the ValidateMode
     * contract has no code that distinguishes them.
     */
    if (v9x_vbe_vram_reported != 0ul &&
        (DWORD)candidate->pitch * (DWORD)candidate->height >
            v9x_vbe_vram_reported) {
        return V9X_VALMODE_NO_NOMEM;
    }
    return V9X_VALMODE_YES;
}

DWORD __loadds FAR PASCAL SetPalette(WORD start,
                                     WORD count,
                                     LPVOID palette)
{
    DWORD result;

    if (v9x_driver_pdevice == 0 || palette == 0 || v9x_palettized == 0u) {
        return 0ul;
    }
    result = V9xDibSetPaletteCall(start, count, palette,
                                 v9x_driver_pdevice);
    if ((v9x_driver_pdevice->deFlags & V9X_DE_BUSY) == 0u) {
        v9x_program_palette(start, count);
    }
    return result;
}

void __loadds FAR PASCAL ResetHiResMode(void)
{
    v9x_dosbox_trace("reset-enter");
    if (V9xHardwareReset() != 0u) {
        v9x_dosbox_trace("reset-hardware-ok");
#ifdef V9X_SCREEN_SHADOW
        /* The DOS screen overwrote the frame buffer and not the shadow, so
         * the desktop comes back before USER's repaint does. A memory copy,
         * which is all this nested VDD callback may do (no file I/O here:
         * docs\decisions\2026-11-10-dos-box-return-screen-switch-hook.md). */
        v9x_shadow16_flush_all();
#endif
        if (v9x_palettized != 0u) {
            v9x_program_palette(0u, V9X_PALETTE_ENTRIES);
        } else if (v9x_gamma_loaded != 0u && v9x_gamma_available()) {
            (void)v9x_program_gamma();
        }
    }
    /* What the DDK's framebuffer ResetHiResMode does after the mode set
     * (98DDK\src\display\mini\framebuf\VGA.ASM): let the DIB Engine draw
     * again, and have the VDD save the restored state as the System VM's. */
    if (v9x_driver_pdevice != 0) {
        v9x_driver_pdevice->deFlags &= (WORD)~V9X_DE_BUSY;
    }
#ifdef V9X_HW_CURSOR
    /* The mode set may have cleared the cursor image. */
    V9xCursorRestore();
#endif
    V9xVddSaveState();
    v9x_dosbox_trace("reset-exit");
}

#ifdef V9X_SCREEN_SHADOW
/*
 * The screen PDEVICE's bits selector on a family with the screen shadow: the
 * shadow's, or the frame buffer's when the chip does not use it
 * (V9X_HW16_DEVICE.screen_shadow: the ati family's Mach64 and Rage chips
 * draw GDI on their engines, which would bypass the shadow), when
 * C:\V9XDIAG\NOSHADOW.TXT exists, or when the memory cannot be had. Sized
 * from the mode's pitch, which is the stride the PDEVICE is given below, so
 * a shadow offset and a frame buffer offset name the same pixel.
 */
static WORD v9x_shadow_bits_selector(void)
{
    OFSTRUCT marker;
    WORD selector;
    const V9X_HW16_DEVICE *device = v9x_hw16_active_device();
#ifdef V9X_CONVERT_16BPP
    const V9X_HW16_MODE *screen = v9x_modes16_screen_row(v9x_selected_mode);

    /* Not subject to NOSHADOW.TXT: the frame buffer cannot be drawn to at
     * this depth. 0 refuses the mode. */
    if (screen != 0) {
        selector = v9x_shadow16_enable_convert(
            v9x_selected_mode->width, v9x_selected_mode->height,
            (DWORD)v9x_selected_mode->pitch, (DWORD)screen->pitch);
        v9x_shadow_state = selector != 0u ? "convert-16bpp"
                                          : "convert-alloc-failed";
        return selector;
    }
#endif

    if (device == 0 || device->screen_shadow == 0u) {
        v9x_shadow16_disable();
        v9x_shadow_state = "off-chip";
        return v9x_screen_selector;
    }
#ifdef V9X_NVIDIA_FAMILY
    /* A chip whose GDI has an engine except at 16 bpp (hw16.h): the RIVA
     * 128 only, so the ati and vbe images do not carry it (ati's _TEXT is
     * at its budget). */
    if (device->screen_shadow == V9X_HW16_SCREEN_SHADOW_16BPP &&
        v9x_selected_mode->bits_per_pixel != 16u) {
        v9x_shadow16_disable();
        v9x_shadow_state = "off-depth";
        return v9x_screen_selector;
    }
#endif
    if (OpenFile(V9X_DIAG_NOSHADOW_TXT, &marker, OF_EXIST) != HFILE_ERROR) {
        v9x_shadow16_disable();
        v9x_shadow_state = "off-marker";
        return v9x_screen_selector;
    }
#ifdef V9X_CONVERT_16BPP
    if (device->screen_shadow == V9X_HW16_SCREEN_SHADOW_COPY ||
        device->screen_shadow == V9X_HW16_SCREEN_SHADOW_COPY_FIRST) {
        selector = v9x_shadow16_enable_copy(
            v9x_selected_mode->width, v9x_selected_mode->height,
            v9x_selected_mode->bits_per_pixel,
            (DWORD)v9x_selected_mode->pitch,
            device->screen_shadow == V9X_HW16_SCREEN_SHADOW_COPY_FIRST);
        if (selector != 0u) {
            v9x_shadow_state = "copy";
            return selector;
        }
    }
#endif
    selector = v9x_shadow16_enable(v9x_selected_mode->width,
                                   v9x_selected_mode->height,
                                   v9x_selected_mode->bits_per_pixel,
                                   (DWORD)v9x_selected_mode->pitch);
    if (selector == 0u) {
        v9x_shadow_state = "alloc-failed";
        return v9x_screen_selector;
    }
    v9x_shadow_state = "on";
    return selector;
}
#endif

/*
 * A repaint request for sswitch16.c, which sits in another code segment and
 * so needs a far entry: now if USER allows repaints, otherwise when it next
 * enables them.
 */
void FAR PASCAL V9xRequestRepaint(void)
{
    v9x_request_repaint();
}
