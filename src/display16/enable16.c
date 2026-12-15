/*
 * The staged hardware enable sequence.
 *
 * Lifted out of V9XHARDWAREENABLE in runtime.asm. The order it runs in encodes
 * two hard-won fixes and must not be rearranged:
 *
 *   VDD pre-mode -> PCI find -> 4F02h -> pitch -> aperture -> chip pokes ->
 *   DPMI map -> VDD register
 *
 * Three things are preserved verbatim from the assembly:
 *
 *   - Stage code numbering. v9x_trace_hardware_failure maps these to the
 *     fail-hardware-* markers the boot-trace tooling matches on, so the codes
 *     are a published contract rather than an implementation detail. Code 1 is
 *     kept even though it is unreachable - V9xHardwarePresent short-circuits
 *     first and both paths call the same PCI find - so the numbering does not
 *     shift under the rest.
 *   - Selector reuse across Enable cycles: if a selector is already live and
 *     the physical base has not moved, the same selector is returned.
 *   - Disable never frees the selector. The DIB Engine caches it inside the
 *     PDEVICE it builds and does not reacquire it on a later Enable, so a
 *     changed value leaves the engine writing through a descriptor that has
 *     been returned to the LDT. See
 *     docs/issues/2026-08-14-hellbender-dibeng-gpf.md.
 *
 * The DPMI selector and mapping stages stay in one chip-agnostic assembly
 * helper: they need 32-bit registers, and this file is compiled for 8086.
 */
#include <windows.h>

#include "velocity9x/diagpaths.h"
#include "velocity9x/hw16.h"
#ifdef V9X_HW16_PANEL_CONTROLS
#include "panel16.h"
#endif
#include "velocity9x/vbe16.h"
#include "velocity9x/vbe_cache.h"
#include "velocity9x/vbe_modes.h"
#include "velocity9x/mtrr.h"

extern WORD v9x_active_vbe_mode;
extern WORD v9x_vbe_mode_flags;
extern WORD v9x_map_pages_hi;
extern WORD v9x_map_pages_lo;

/* modes16.c: the committed mode table, which sizes the smallest mapping the
 * tier-0 retry may fall back to. */
extern V9X_HW16_MODE v9x_runtime_modes[];
extern WORD v9x_runtime_count;

/* ddi.c. The mode row being enabled, valid before the PDEVICE exists. */
extern WORD v9x_selected_mode_geometry(WORD FAR *width, WORD FAR *height,
                                       WORD FAR *bpp, WORD FAR *pitch);

/* Chip-agnostic primitives that remain in runtime.asm. */
extern WORD FAR PASCAL V9xHardwarePresent(void);
/* runtime.asm: INT 1Ah AX=B101h, so a family's register identification can be
 * offered to a machine with no PCI without also offering it a foreign card that
 * happens to be on a PCI bus. */
extern WORD FAR PASCAL V9xPciBiosPresent(void);
#ifdef V9X_HW16_APERTURE_FROM_BAR
/* runtime.asm: one validated memory BAR of the family's card, by index. */
extern WORD FAR PASCAL V9xPciReadBar(DWORD FAR *base, WORD bar_index);
#endif
extern WORD FAR PASCAL V9xMapAperture(void);

/* ddi.c: which family entry the PCI scan matched, 0xFFFF for none, and
 * the chip that follows from it. Read here only to say why stage 3
 * refused. */
extern WORD v9x_pci_match;
extern const V9X_HW16_DEVICE *v9x_hw16_active_device(void);

/*
 * Shared with the assembly helper.
 *
 * The stage code is written from both sides - here for stages 1 to 3, 8 and 9,
 * and by the mapping helper for 4 to 7 - so the whole numbered sequence stays
 * one variable rather than two that could drift.
 */
WORD v9x_hardware_stage_code = 0u;
DWORD v9x_map_physical_base = 0ul;

/*
 * AX as the DPMI host left it after refusing the 0800h physical map, written
 * by the mapping helper. Shared for the same reason as the stage code: stage 5
 * alone cannot tell "no linear space left" from "address refused", and that
 * difference is the whole of issue 13's open question.
 */
WORD v9x_dpmi_map_error = 0u;

/*
 * Non-zero once the aperture is write-combined this boot: the pair written
 * (MtrrWrite=ok) or found already in place (MtrrWrite=present). Zero when the
 * chip does not opt in, the policy refused, the NOWC.TXT marker is set, or
 * the write failed. Set by v9x_mtrr_install at the first Enable, before
 * gdi_accel.c configures; gdi_accel.c reads it to keep the GT218's fills on
 * the CPU, where combined stores beat an engine kick
 * (docs\decisions\2026-11-15-gt218-write-combining.md).
 */
WORD v9x_mtrr_wc_active = 0u;

/*
 * VRAM as the BIOS reported it, or 0 when nothing asked.
 *
 * Only the tier-0 path fills this in: a family with a read_aperture hook knows
 * its own memory size and never calls 4F00h, so its images leave this zero and
 * dd16.c keeps the size it always used.
 */
DWORD v9x_vbe_vram_bytes = 0ul;

/*
 * The card's total memory as reported to the main VDD, and 0 until something
 * can report it. Read by runtime.asm, which hands it over with
 * VDD_REGISTER_DISPLAY_DRIVER_INFO.
 *
 * Separate from v9x_vbe_vram_bytes on purpose. That one is the *usable* figure,
 * clamped against the active mode's surface, and it is only established inside
 * V9xHardwareEnable - which is too late: the main VDD asks the mini-VDD for the
 * total exactly once per boot, before the driver has reached that point, and
 * never asks again. Measured on the s3 guest, serial order `vram-asked` then
 * `regdd-called`. So this figure has to exist earlier, and it is the raw total
 * rather than the usable remainder.
 */
DWORD v9x_vdd_total_vram_bytes = 0ul;

/*
 * The raw 4F00h answer, before the floor below is applied.
 *
 * publish_diagnostics reports this rather than the usable figure on purpose.
 * "This BIOS claims 512 KiB" is exactly the fact a bug report from an untested
 * card needs, and a corrected number would hide it. The Rage Mobility really
 * does answer 512 KiB from a Windows DOS box, and 4 MiB from real DOS.
 */
DWORD v9x_vbe_vram_reported = 0ul;

/*
 * What the mini-VDD's cached BIOS answers said. Written by the API callers in
 * runtime.asm, read here.
 *
 * These live in C rather than in the assembly so that the assembly declares
 * them EXTRN and the linker checks the pair agree, which is the same
 * arrangement as the stage code.
 */
DWORD v9x_minivdd_base = 0ul;
WORD v9x_minivdd_bytes = 0u;
WORD v9x_minivdd_lin_bytes = 0u;
WORD v9x_minivdd_attr = 0u;
WORD v9x_minivdd_mode_number = 0u;
WORD v9x_minivdd_width = 0u;
WORD v9x_minivdd_height = 0u;
WORD v9x_minivdd_bpp = 0u;
WORD v9x_minivdd_significant = 0u;
WORD v9x_minivdd_model = 0u;
WORD v9x_minivdd_record_flags = 0u;
WORD v9x_minivdd_red = 0u;
WORD v9x_minivdd_green = 0u;
WORD v9x_minivdd_blue = 0u;
WORD v9x_minivdd_rsvd = 0u;
WORD v9x_minivdd_version = 0u;
WORD v9x_minivdd_total64k = 0u;
DWORD v9x_minivdd_capabilities = 0ul;
WORD v9x_minivdd_oem_revision = 0u;
/* Diagnostic only: what the mini-VDD's init-time collection achieved. */
WORD v9x_minivdd_bufseg = 0u;
WORD v9x_minivdd_listed = 0u;
WORD v9x_minivdd_queried = 0u;
WORD v9x_minivdd_cached = 0u;
WORD v9x_minivdd_probed = 0u;
WORD v9x_minivdd_status = 0u;

/*
 * The memory-type registers the mini-VDD read at init, one call's worth at a
 * time. Filled by the runtime.asm helpers below; V9xMiniMtrrWrite is the one
 * call that changes them (v9x_mtrr_install).
 */
WORD v9x_minivdd_mtrr_flags = 0u;
WORD v9x_minivdd_mtrr_count = 0u;
DWORD v9x_minivdd_mtrr_cap = 0ul;
DWORD v9x_minivdd_mtrr_deftype = 0ul;
DWORD v9x_minivdd_mtrr_base = 0ul;
DWORD v9x_minivdd_mtrr_mask = 0ul;
WORD v9x_minivdd_mtrr_high = 0u;
/* Why V9xMiniMtrrWrite refused, V9XMINI_FN_MTRR_WRITE's codes. */
WORD v9x_minivdd_mtrr_why = 0u;
/* One 16-byte EDID chunk, as the four dwords the API hands back. */
DWORD v9x_minivdd_edid0 = 0ul;
DWORD v9x_minivdd_edid1 = 0ul;
DWORD v9x_minivdd_edid2 = 0ul;
DWORD v9x_minivdd_edid3 = 0ul;
/* What the card was scanning at before tier-0 corrected it, for the record. */
WORD v9x_vbe_pitch_before = 0u;

/* runtime.asm: the mini-VDD API, which needs 32-bit registers. */
extern WORD FAR PASCAL V9xMiniVbeModeInfo(WORD mode);
extern WORD FAR PASCAL V9xMiniVbeController(void);
extern WORD FAR PASCAL V9xMiniVbeStatus(void);
extern WORD FAR PASCAL V9xMiniVbeModeAt(WORD index);
extern WORD FAR PASCAL V9xMiniVbeModeMasks(WORD index);
extern WORD FAR PASCAL V9xMiniMtrrInfo(void);
extern WORD FAR PASCAL V9xMiniMtrrRange(WORD index);
extern WORD FAR PASCAL V9xMiniMtrrWrite(WORD index, DWORD base, DWORD mask);

/*
 * Establish that figure before the driver's first call into the VDD.
 *
 * Two sources, in the order that costs least: a family's own hook is a couple
 * of register reads, and the mini-VDD's cached controller answer is a read of a
 * table it filled at Device_Init. Neither calls the BIOS from here, which is
 * what makes this safe to run this early - the whole reason the size was
 * established late in the first place.
 *
 * Latched: the answer cannot change for the life of the driver, and a family
 * whose hook declines should not be asked again on every Enable.
 */
void v9x_establish_vdd_vram_size(void)
{
    static WORD established;

    if (established != 0u) {
        return;
    }
    established = 1u;

    if (v9x_hw16.read_video_memory != 0) {
        v9x_vdd_total_vram_bytes = v9x_hw16.read_video_memory();
    }
    if (v9x_vdd_total_vram_bytes == 0ul && V9xMiniVbeController() != 0u) {
        v9x_vdd_total_vram_bytes = (DWORD)v9x_minivdd_total64k * 65536ul;
    }
}

WORD FAR PASCAL V9xHardwareStage(void)
{
    return v9x_hardware_stage_code;
}

/*
 * Non-zero when this family will work with whatever the PCI scan found.
 *
 * The scan always runs. It is what records which entry matched, and so which
 * chip's hooks the rest of the sequence calls; only whether a miss is fatal
 * depends on the family. A family whose code reads chip registers or a PCI BAR
 * needs the card to be one it names. A tier-0 family does not: it pokes
 * nothing, takes its aperture from 4F01h and its size from 4F00h, so the id
 * told it nothing it uses.
 *
 * This exists as one function because three call sites ask the same question -
 * the Enable entry point and ValidateMode in ddi.c, and the staged sequence
 * below - and they have to agree. They did not: fixing only the staged
 * sequence left Enable still refusing at ddi.c's own check, and left
 * ValidateMode rejecting every mode, which is how GDI ends up told that a
 * driver loaded fine and then refused everything it offered. Measured on an
 * ATI Mach64 VT2; see docs\issues\2026-08-16-tier0-defects-deferred.md D3.
 */
/*
 * Why the last call refused, or 0 when it accepted.
 *
 * ValidateMode gates every mode on this function's answer and, until this
 * existed, recorded nothing when the answer was no - so a driver that loaded
 * cleanly and then rejected its whole mode list left a boot trace reading
 * `libmain` and no way to tell which half of the check had failed. GDI asks
 * ValidateMode before it ever calls Enable, so the Enable path's
 * fail-hardware-* stages never run in that case and cannot say either.
 *
 *   1  no identify_without_pci hook, so the PCI scan was the only route
 *   2  the hook exists but a PCI BIOS is present, so it was not offered
 *   3  no PCI BIOS, the hook ran and did not recognise the card
 *
 * Numbered rather than named to match v9x_hardware_stage_code above, which the
 * assembly half also writes. Measured on the 486 VLB Trio64; see
 * docs\handoffs\2026-08-21-vlb-first-driver-run.md.
 */
WORD v9x_identify_reason = 0u;

/*
 * What a family's identify_without_pci hook last saw, reported by the trace
 * when reason 3 says the hook ran and declined. Knowing it declined is not
 * enough to fix anything: the s3 hook reads an id the DOS survey had already
 * measured as 88h/11h on the same card, so the interesting question is what it
 * reads instead under Windows.
 *
 * All three are family-defined. The s3 hook fills them with the id it read
 * from CR2D/CR2E, the CRTC index port it read through - a mono 3B4h here would
 * itself be the bug - and the CR38/CR39 lock bytes as it found them, which
 * says whether something re-locked the extended registers after POST.
 *
 * Owned here rather than by the chipset so ddi.c can report them without
 * depending on any one family, the same way ddi.c owns v9x_pci_device and the
 * chipset objects extern-declare it.
 */
WORD v9x_identify_read = 0u;
WORD v9x_identify_locked_read = 0u;
WORD v9x_identify_port = 0u;
WORD v9x_identify_locks = 0u;

WORD v9x_hardware_acceptable(void)
{
    if (V9xHardwarePresent() != 0u) {
        v9x_identify_reason = 0u;
        return 1u;
    }
    /*
     * No PCI match. Two different situations reach here and they want opposite
     * answers.
     *
     * A machine with no PCI BIOS is a VESA Local Bus or ISA one: there was no
     * configuration space for the scan to have matched in, so a family that can
     * identify its own silicon should be allowed to try, and the hook sets
     * v9x_pci_match itself so everything downstream that asks "which chip" gets
     * the same answer the scan would have given.
     *
     * A machine that *has* a PCI BIOS and still did not match is our package
     * bound to somebody else's card. Reading that card's extended registers is
     * the one thing not to do - the hook is a narrow second route to
     * recognising our own hardware, not a licence to probe a stranger's - so
     * the identification is not offered there at all, and the family's
     * pci_match_optional flag decides as it always did.
     */
    if (v9x_hw16.identify_without_pci == 0) {
        v9x_identify_reason = 1u;
    } else if (V9xPciBiosPresent() != 0u) {
        v9x_identify_reason = 2u;
    } else if (v9x_hw16.identify_without_pci() < v9x_hw16.device_count) {
        v9x_identify_reason = 0u;
        return 1u;
    } else {
        v9x_identify_reason = 3u;
    }
    if (v9x_hw16.pci_match_optional != 0u) {
        v9x_identify_reason = 0u;
        return 1u;
    }
    return 0u;
}

/*
 * Stage 3 for a family with no read_aperture hook: ask the BIOS.
 *
 * This is the tier-0 backend. Nothing here is chip-specific, which is the
 * point - a family whose hooks are all NULL reaches this and gets a working
 * linear framebuffer out of VBE alone.
 *
 * The mode agreement check is a refusal, not an adaptation. GDI and the
 * registry have already agreed on the pitch in the family's table, and the
 * PDEVICE is built from it, so a BIOS reporting a different stride would put
 * every scan line in the wrong place. Refusing at stage 3 leaves a legible
 * boot trace instead; adapting would leave a display that looks broken with
 * no failure recorded anywhere.
 */
/*
 * The tier-0 sub-reason, beside the coarse stage code.
 *
 * v9x_trace_hardware_failure writes "fail-hardware-aperture" for anything that
 * refuses here, which is the right granularity for the stage contract the
 * boot-trace tooling matches on but the wrong granularity to act on: a BIOS
 * that reports a stride we cannot use is a different problem from a BIOS call
 * that never ran. Separate key, so neither overwrites the other.
 */
/* runtime.asm: create V9X_DIAG_DIR once, before the first diagnostic write.
 * WritePrivateProfileString will not create it and fails silently if it is
 * missing, which would turn every diagnostic below into a no-op. */
extern void FAR PASCAL V9xEnsureDiagDir(void);

/*
 * Non-zero while V9xHardwareReset runs, which drops every write below.
 *
 * The VDD calls ResetHiResMode, and so V9xHardwareReset, nested inside its
 * own critical section on the way back from a full-screen DOS box (read from
 * VDD.VXD, docs\decisions\2026-11-10-dos-box-return-screen-switch-hook.md).
 * A profile write there is file I/O through DOS, and it hung the GMA 950
 * netbook at the first one, the stride trace after 4F06h - the only chip
 * that sets its stride on every reset, because Gen3 scans 1024x576x16 out
 * at an unaliased 2112 bytes (netbook boot 294, step marks: mode set
 * returned, stride step never did). The traces on this path describe a
 * stride Enable has already recorded, so nothing is lost.
 */
static WORD v9x_ini_writes_held;

static void v9x_write_ini_key(const char FAR *key, const char FAR *value)
{
    if (v9x_ini_writes_held != 0u) {
        return;
    }
    V9xEnsureDiagDir();
    WritePrivateProfileString("Velocity9x", key, value, V9X_DIAG_BOOT_INI);
    /*
     * Flushed, because Windows caches profile writes and a diagnostic written
     * during a failing Enable is exactly the one that never reaches the disk:
     * the driver is torn down and the display falls back before the cache is
     * written. Measured on the Millennium guest - a key written immediately
     * before a stage-3 refusal was absent from the file while the coarse
     * stage, written later from ddi.c, was there. The DirectDraw probe
     * learned the same lesson the same way and its v9x_write_stage flushes
     * for the same reason
     * (docs\issues\2026-09-05-setrendertarget-is-accepted-and-ignored.md).
     */
    WritePrivateProfileString(0, 0, 0, V9X_DIAG_BOOT_INI);
}

/* v9x_write_ini_key in the shape a chip hook takes. */
static void v9x_write_boot_key(const char *key, const char *value)
{
    v9x_write_ini_key(key, value);
}

/* runtime.asm: the mapped aperture's linear address. */
extern DWORD FAR PASCAL V9xLinearBase(void);

static void v9x_vbe_trace(const char FAR *detail)
{
    v9x_write_ini_key("VbeDetail", detail);
}

/* Decimal, appending at "at" and returning the new position. */
static WORD v9x_append_decimal(char *text, WORD at, WORD value)
{
    char digits[6];
    WORD count = 0u;

    do {
        digits[count++] = (char)('0' + (value % 10u));
        value /= 10u;
    } while (value != 0u && count < 6u);
    while (count != 0u) {
        text[at++] = digits[--count];
    }
    return at;
}

static WORD v9x_append_hex16(char *text, WORD at, WORD value)
{
    static const char digits[] = "0123456789abcdef";

    text[at++] = digits[(value >> 12) & 0x0fu];
    text[at++] = digits[(value >> 8) & 0x0fu];
    text[at++] = digits[(value >> 4) & 0x0fu];
    text[at++] = digits[value & 0x0fu];
    return at;
}

static WORD v9x_append_hex32(char *text, WORD at, DWORD value)
{
    at = v9x_append_hex16(text, at, (WORD)(value >> 16));
    return v9x_append_hex16(text, at, (WORD)value);
}

static void v9x_vbe_mode_key(char *key, WORD index)
{
    static const char digits[] = "0123456789abcdef";
    WORD at = 0u;

    key[at++] = 'V'; key[at++] = 'b'; key[at++] = 'e'; key[at++] = 'M';
    key[at++] = 'o'; key[at++] = 'd'; key[at++] = 'e';
    key[at++] = digits[(index >> 4) & 0x0fu];
    key[at++] = digits[index & 0x0fu];
    key[at] = '\0';
}

/* One API-v2 record, kept diagnostic-only during Stage 1. */
static void v9x_vbe_trace_record(WORD index)
{
    static char key[10];
    static char text[128];
    WORD at = 0u;

    if (V9xMiniVbeModeAt(index) == 0u ||
        V9xMiniVbeModeMasks(index) == 0u) {
        return;
    }
    v9x_vbe_mode_key(key, index);
    text[at++] = 'm'; text[at++] = '=';
    at = v9x_append_hex16(text, at, v9x_minivdd_mode_number);
    text[at++] = ' '; text[at++] = 'a'; text[at++] = '=';
    at = v9x_append_hex16(text, at, v9x_minivdd_attr);
    text[at++] = ' '; text[at++] = 'g'; text[at++] = '=';
    at = v9x_append_decimal(text, at, v9x_minivdd_width);
    text[at++] = 'x';
    at = v9x_append_decimal(text, at, v9x_minivdd_height);
    text[at++] = 'x';
    at = v9x_append_decimal(text, at, v9x_minivdd_bpp);
    text[at++] = ' '; text[at++] = 's'; text[at++] = '=';
    at = v9x_append_decimal(text, at, v9x_minivdd_bytes);
    text[at++] = '/';
    at = v9x_append_decimal(text, at, v9x_minivdd_lin_bytes);
    text[at++] = ' '; text[at++] = 'b'; text[at++] = '=';
    at = v9x_append_hex32(text, at, v9x_minivdd_base);
    text[at++] = ' '; text[at++] = 'm'; text[at++] = 'm'; text[at++] = '=';
    at = v9x_append_decimal(text, at, v9x_minivdd_model);
    text[at++] = ' '; text[at++] = 's'; text[at++] = 'i'; text[at++] = 'g';
    text[at++] = '=';
    at = v9x_append_decimal(text, at, v9x_minivdd_significant);
    text[at++] = ' '; text[at++] = 'r'; text[at++] = 'g'; text[at++] = 'b';
    text[at++] = '=';
    at = v9x_append_hex16(text, at, v9x_minivdd_red);
    text[at++] = ',';
    at = v9x_append_hex16(text, at, v9x_minivdd_green);
    text[at++] = ',';
    at = v9x_append_hex16(text, at, v9x_minivdd_blue);
    text[at++] = ',';
    at = v9x_append_hex16(text, at, v9x_minivdd_rsvd);
    text[at++] = ' '; text[at++] = 'f'; text[at++] = '=';
    at = v9x_append_hex16(text, at, v9x_minivdd_record_flags);
    text[at] = '\0';
    v9x_write_ini_key(key, text);
}

/*
 * What stage 3 obtained, beside the coarse stage code.
 *
 * Written on every enable, not only on a refusal, because a zero aperture
 * and a wrong one look the same from outside and because a *successful*
 * read is what tells the next failure apart from this one. A zero has two
 * causes the stage name cannot separate: the family's PCI scan never
 * matched, so the hook was asked about the wrong chip or none at all, or it
 * matched and the configuration read came back unusable. On a family whose chips disagree about which BAR holds the
 * framebuffer that difference is the whole diagnosis, and it cost a guest
 * reboot to guess at once
 * (docs\decisions\2026-09-10-the-2064w-is-drivable-by-the-vbe-path.md).
 *
 * m= is the matched device index or "none", bar= the index that chip asked
 * for, and pci= whether a PCI BIOS answered at all.
 */
static void v9x_trace_aperture(unsigned long base);

/*
 * The aperture to map: the VBE's, or for a chip that sets
 * aperture_from_bar, its framebuffer_bar read from PCI (hw16.h). After the
 * Aperture trace, so the boot record keeps what the BIOS reported, and
 * recorded as ApertureFromBar. A refused BAR read keeps the VBE's base and
 * puts the stage code back, so a later failure is not blamed on it.
 *
 * Compiled only into a family whose manifest defines
 * V9X_HW16_APERTURE_FROM_BAR: the ati image's _TEXT went 113 bytes past
 * the audit's budget with it, and only the nvidia family has a chip that
 * sets the field. Elsewhere the field is ignored.
 */
#ifdef V9X_HW16_APERTURE_FROM_BAR
static unsigned long v9x_aperture_from_bar(const V9X_HW16_DEVICE *device,
                                           unsigned long vbe_base)
{
    DWORD bar_base = 0ul;
    char text[24];
    WORD at = 0u;

    if (v9x_hw16.read_aperture != 0 || device == 0 ||
        device->aperture_from_bar == 0u) {
        return vbe_base;
    }
    if (V9xPciReadBar(&bar_base, device->framebuffer_bar) == 0u) {
        v9x_hardware_stage_code = 3u;
        v9x_write_ini_key("ApertureFromBar", "refused");
        return vbe_base;
    }
    text[at++] = 'b'; text[at++] = '=';
    at = v9x_append_hex32(text, at, bar_base);
    text[at] = '\0';
    v9x_write_ini_key("ApertureFromBar", text);
    return bar_base;
}
#endif

static void v9x_trace_aperture(unsigned long base)
{
    const V9X_HW16_DEVICE *device = v9x_hw16_active_device();
    char text[48];
    WORD at = 0u;

    text[at++] = 'm'; text[at++] = '=';
    if (v9x_pci_match == 0xffffu) {
        text[at++] = 'n'; text[at++] = 'o'; text[at++] = 'n'; text[at++] = 'e';
    } else {
        at = v9x_append_decimal(text, at, v9x_pci_match);
    }
    text[at++] = ' '; text[at++] = 'b'; text[at++] = 'a'; text[at++] = 'r';
    text[at++] = '=';
    at = v9x_append_decimal(text, at,
                            device != 0 ? device->framebuffer_bar : 0xffffu);
    text[at++] = ' '; text[at++] = 'p'; text[at++] = 'c'; text[at++] = 'i';
    text[at++] = '=';
    at = v9x_append_decimal(text, at, V9xPciBiosPresent());
    text[at++] = ' '; text[at++] = 'b'; text[at++] = '=';
    at = v9x_append_hex32(text, at, base);
    text[at] = '\0';
    v9x_write_ini_key("Aperture", text);
}


/*
 * A real-mode addressable buffer for the buffered VBE calls, as
 * (selector << 16) | real-mode segment, or 0.
 *
 * UNRESOLVED - and deliberately left refusing rather than guessing again.
 * Both mechanisms tried so far are measured failures on an 86Box Mach64 VT2:
 *
 *   - DPMI 0100h returns failure under Windows' DPMI host, which is what
 *     Microsoft's guidance implies when it tells applications to use
 *     GlobalDosAlloc instead. Trace: VbeDetail=4f01-no-dos-buffer.
 *   - GlobalDosAlloc from this path took the guest down with a fatal
 *     exception 0D before Enable reached its own trace point, so the driver
 *     did not merely fail, it faulted.
 *
 * DPMI 0100h is what is wired up, because failing cleanly is worth more than
 * crashing: tier-0 refuses at stage 3, Windows falls back to VGA, and the
 * boot trace says why. The tier is inert on cards needing 4F01h until this is
 * solved - most likely by doing the call from the mini-VDD at ring 0, where
 * neither the DPMI host nor the global heap is in the way.
 *
 * See docs\issues\2026-08-16-tier0-defects-deferred.md D4.
 */

/*
 * Record what the mini-VDD's collection achieved, next to the refusal reason.
 *
 * An empty cache has two very different causes - it never got a V86 buffer, or
 * it got one and the BIOS refused every call - and the difference decides
 * whether the bug is in the allocation or in the nested-execution call. Writing
 * the three numbers out is how the guest answers that instead of the host
 * guessing, which this defect has already cost twice.
 */
static void v9x_vbe_trace_cache(void)
{
    static char text[80];
    static char key[10];
    static WORD traced = 0u;
    WORD at = 0u;
    WORD count;
    WORD index;

    if (traced != 0u) {
        return;
    }
    traced = 1u;

    /* Clear the previous boot's generation even when this boot has no API. */
    V9xEnsureDiagDir();
    WritePrivateProfileString("Velocity9x", "VbeController", 0,
                              V9X_DIAG_BOOT_INI);
    for (index = 0u; index < V9X_VBE_CACHE_MAX; ++index) {
        v9x_vbe_mode_key(key, index);
        WritePrivateProfileString("Velocity9x", key, 0,
                                  V9X_DIAG_BOOT_INI);
    }

    if (V9xMiniVbeStatus() == 0u) {
        v9x_write_ini_key("VbeCache", "no-api");
        return;
    }
    /* Bounded v2 counts plus the exact status bits, built without sprintf. */
    text[at++] = 's'; text[at++] = '=';
    at = v9x_append_decimal(text, at, v9x_minivdd_bufseg);
    text[at++] = ' '; text[at++] = 'l'; text[at++] = '=';
    at = v9x_append_decimal(text, at, v9x_minivdd_listed);
    text[at++] = ' '; text[at++] = 'q'; text[at++] = '=';
    at = v9x_append_decimal(text, at, v9x_minivdd_queried);
    text[at++] = ' '; text[at++] = 'c'; text[at++] = '=';
    at = v9x_append_decimal(text, at, v9x_minivdd_cached);
    text[at++] = ' '; text[at++] = 'p'; text[at++] = '=';
    at = v9x_append_decimal(text, at, v9x_minivdd_probed);
    text[at++] = ' '; text[at++] = 'f'; text[at++] = '=';
    at = v9x_append_hex16(text, at, v9x_minivdd_status);
    text[at] = '\0';
    v9x_write_ini_key("VbeCache", text);

    if (V9xMiniVbeController() != 0u) {
        at = 0u;
        text[at++] = 'v'; text[at++] = '=';
        at = v9x_append_hex16(text, at, v9x_minivdd_version);
        text[at++] = ' '; text[at++] = 'm'; text[at++] = 'e'; text[at++] = 'm';
        text[at++] = '=';
        at = v9x_append_decimal(text, at, v9x_minivdd_total64k);
        text[at++] = ' '; text[at++] = 'c'; text[at++] = 'a'; text[at++] = 'p';
        text[at++] = 's'; text[at++] = '=';
        at = v9x_append_hex32(text, at, v9x_minivdd_capabilities);
        text[at++] = ' '; text[at++] = 'r'; text[at++] = 'e'; text[at++] = 'v';
        text[at++] = '=';
        at = v9x_append_hex16(text, at, v9x_minivdd_oem_revision);
        text[at] = '\0';
        v9x_write_ini_key("VbeController", text);
    }

    if ((v9x_minivdd_status & (V9X_VBE_ST_CTRL_VALID |
                               V9X_VBE_ST_LIST_VALID)) ==
        (V9X_VBE_ST_CTRL_VALID | V9X_VBE_ST_LIST_VALID)) {
        count = v9x_minivdd_cached > V9X_VBE_CACHE_MAX
                    ? V9X_VBE_CACHE_MAX : v9x_minivdd_cached;
    } else {
        count = 0u;
    }
    for (index = 0u; index < count; ++index) {
        v9x_vbe_trace_record(index);
    }
}

static DWORD v9x_map_bytes(void);

/*
 * The aperture bytes the write-combining policy plans over.
 *
 * For a chip that opts in, the whole mapping: every CPU store this driver
 * makes to the card goes through it, and the chip's maintainer has checked
 * that the mapping lies inside the card's own BAR before opting in. On the
 * Rage 128 that is the card's 32 MiB, which is also its VRAM. On Intel Gen3
 * the usable size VBE reports, 7.69 MiB on the netbook, rounds down to a
 * 4 MiB window and would leave the engine reserve above it (the ring at
 * 0x6B0000 and up) uncached; the 16 MiB mapping inside the 256 MiB GMADR
 * covers all of stolen memory, and its upper half reaches only the GTT's
 * fill page (docs\decisions\2026-10-25-intel-gen3-write-combining.md).
 *
 * Every other chip keeps Stage A's report as it was: VRAM, rounded down,
 * since a family's mapping is not known to stop inside its BAR. A chip that
 * opts in with V9X_HW16_WC_VRAM (the vbe family) writes that same window:
 * the memory its BIOS exposes through the linear frame buffer, clamped to
 * the mapping, which is what Stage A already planned on every machine.
 */
static DWORD v9x_mtrr_aperture_bytes(void)
{
    const V9X_HW16_DEVICE *device = v9x_hw16_active_device();

    if (device != 0 && device->write_combine == V9X_HW16_WC_MAPPING) {
        return v9x_map_bytes();
    }
    if (device != 0 && device->write_combine == V9X_HW16_WC_BAR256) {
        return V9X_HW16_WC_BAR256_BYTES;
    }
    return v9x_vbe_vram_bytes;
}

/*
 * Stage B: write the pair the policy planned, for a chip that opts in
 * (V9X_HW16_DEVICE.write_combine), and record what the CPU now holds as
 * MtrrWrite= in the boot INI.
 *
 * Every chip that does not opt in stays at Stage A: the plan recorded,
 * nothing written. The opted-in chip's range is written once a boot, when
 * the aperture is first mapped; the mini-VDD re-checks what it can and reads
 * the pair back. Skipped, with the reason recorded, when the range is
 * already there (Windows restarted without a reset kept the CPU's MTRRs),
 * when the policy refused, or when the recovery marker exists
 * (docs\plans\write-combining-stage-b.md, decision 1).
 */
static void v9x_mtrr_install(const struct v9x_mtrr_state *state,
                             const struct v9x_mtrr_plan *plan)
{
    static char text[64];
    static OFSTRUCT marker;
    const V9X_HW16_DEVICE *device = v9x_hw16_active_device();
    DWORD window;
    DWORD mask;
    WORD written;
    WORD at = 0u;

    if (device == 0 || device->write_combine == 0u) {
        return;
    }
    window = v9x_mtrr_window(v9x_map_physical_base,
                             v9x_mtrr_aperture_bytes());
    if (v9x_mtrr_wc_present(state, v9x_map_physical_base, window)) {
        v9x_mtrr_wc_active = 1u;
        v9x_write_ini_key("MtrrWrite", "present");
        return;
    }
    if (plan->reason != V9X_MTRR_OK) {
        v9x_write_ini_key("MtrrWrite", "refused");
        /* The chip's other route, when the BIOS's ranges are what stopped
         * this one; it writes its own record (PatWrite= on the HD 4600). */
        if (device->write_combine_fallback != 0) {
            if (OpenFile(V9X_DIAG_NOWC_TXT, &marker, OF_EXIST) !=
                HFILE_ERROR) {
                v9x_write_ini_key("PatWrite", "off-marker");
                return;
            }
            device->write_combine_fallback(V9xLinearBase(), v9x_map_bytes(),
                                           plan->reason, v9x_write_boot_key);
        }
        return;
    }
    if (OpenFile(V9X_DIAG_NOWC_TXT, &marker, OF_EXIST) != HFILE_ERROR) {
        v9x_write_ini_key("MtrrWrite", "off-marker");
        return;
    }

    mask = v9x_mtrr_physmask(plan->size);
    written = V9xMiniMtrrWrite(plan->slot, plan->base | V9X_MTRR_TYPE_WC,
                               mask);

    /* ok or the mini-VDD's reason, then the pair as read back. */
    if (written != 0u) {
        v9x_mtrr_wc_active = 1u;
        text[at++] = 'o'; text[at++] = 'k';
    } else {
        text[at++] = 'w'; text[at++] = 'h'; text[at++] = 'y';
        text[at++] = '=';
        at = v9x_append_decimal(text, at, v9x_minivdd_mtrr_why);
    }
    text[at++] = ' '; text[at++] = 's'; text[at++] = '=';
    at = v9x_append_decimal(text, at, plan->slot);
    text[at++] = ' '; text[at++] = 'b'; text[at++] = '=';
    at = v9x_append_hex32(text, at, v9x_minivdd_mtrr_base);
    text[at++] = ' '; text[at++] = 'm'; text[at++] = '=';
    at = v9x_append_hex32(text, at, v9x_minivdd_mtrr_mask);
    text[at] = '\0';
    v9x_write_ini_key("MtrrWrite", text);
}

/*
 * Record whether the framebuffer aperture could be made write-combining, and
 * what would be written if it were.
 *
 * This is Stage A of docs\plans\tier0-quality.md: the mini-VDD reads the
 * memory-type registers, the host-tested policy in src\common\mtrr.c decides
 * from them, and the answer goes in the boot INI so that what the rules
 * conclude on every machine this project can reach is known before any of
 * them acts. An MTRR is global CPU state and a wrong range corrupts memory
 * that has nothing to do with this driver, so the evidence comes first. Only
 * a chip that opts in goes on to Stage B's write (v9x_mtrr_install).
 *
 * The aperture handed to the policy is the one the driver actually mapped and
 * draws through, not the BIOS's claim about some mode: v9x_map_physical_base
 * is what stage 4 mapped, and the size is what dd16.c hands out, or the
 * whole mapping for a chip that opts in (v9x_mtrr_aperture_bytes).
 */
static void v9x_mtrr_trace(void)
{
    static char text[80];
    static WORD traced = 0u;
    struct v9x_mtrr_state state;
    struct v9x_mtrr_plan plan;
    WORD at = 0u;
    WORD index;

    if (traced != 0u) {
        return;
    }
    traced = 1u;

    V9xEnsureDiagDir();
    if (V9xMiniMtrrInfo() == 0u) {
        v9x_write_ini_key("Mtrr", "no-api");
        return;
    }

    for (index = 0u; index < V9X_MTRR_RANGE_MAX; ++index) {
        state.base[index] = 0ul;
        state.mask[index] = 0ul;
    }
    state.cpu_flags = v9x_minivdd_mtrr_flags;
    state.cap = v9x_minivdd_mtrr_cap;
    state.def_type = v9x_minivdd_mtrr_deftype;
    state.high_bits = 0u;
    state.range_count = v9x_minivdd_mtrr_count > V9X_MTRR_RANGE_MAX
                            ? V9X_MTRR_RANGE_MAX : v9x_minivdd_mtrr_count;
    for (index = 0u; index < state.range_count; ++index) {
        if (V9xMiniMtrrRange(index) == 0u) {
            /* The count and the pairs came from the same read, so a refusal
             * here is a contract disagreement. Believe the smaller number. */
            state.range_count = index;
            break;
        }
        state.base[index] = v9x_minivdd_mtrr_base;
        state.mask[index] = v9x_minivdd_mtrr_mask;
        if (v9x_minivdd_mtrr_high != 0u) {
            state.high_bits |= (WORD)(1u << index);
        }
    }

    (void)v9x_mtrr_plan_wc(&state, v9x_map_physical_base,
                           v9x_mtrr_aperture_bytes(), &plan);

    /* cpu flags, MTRRCAP, DEF_TYPE, pairs read, then the decision. */
    text[at++] = 'c'; text[at++] = 'p'; text[at++] = 'u'; text[at++] = '=';
    at = v9x_append_hex16(text, at, state.cpu_flags);
    text[at++] = ' '; text[at++] = 'c'; text[at++] = 'a'; text[at++] = 'p';
    text[at++] = '=';
    at = v9x_append_hex32(text, at, state.cap);
    text[at++] = ' '; text[at++] = 'd'; text[at++] = 'e'; text[at++] = 'f';
    text[at++] = '=';
    at = v9x_append_hex32(text, at, state.def_type);
    text[at++] = ' '; text[at++] = 'n'; text[at++] = '=';
    at = v9x_append_decimal(text, at, state.range_count);
    text[at++] = ' '; text[at++] = 'r'; text[at++] = '=';
    at = v9x_append_decimal(text, at, plan.reason);
    text[at++] = ' '; text[at++] = 's'; text[at++] = '=';
    at = v9x_append_decimal(text, at, plan.slot);
    text[at++] = ' '; text[at++] = 'b'; text[at++] = '=';
    at = v9x_append_hex32(text, at, plan.base);
    text[at++] = ' '; text[at++] = 'z'; text[at++] = '=';
    at = v9x_append_hex32(text, at, plan.size);
    text[at] = '\0';
    v9x_write_ini_key("Mtrr", text);

    /* The pairs themselves, so a refusal can be re-derived off the machine
     * rather than taken on trust from the reason code above. */
    for (index = 0u; index < state.range_count; ++index) {
        static char key[10];
        WORD keyat = 0u;

        key[keyat++] = 'M'; key[keyat++] = 't'; key[keyat++] = 'r';
        key[keyat++] = 'r';
        keyat = v9x_append_decimal(key, keyat, index);
        key[keyat] = '\0';

        at = 0u;
        at = v9x_append_hex32(text, at, state.base[index]);
        text[at++] = ' ';
        at = v9x_append_hex32(text, at, state.mask[index]);
        if ((state.high_bits & (WORD)(1u << index)) != 0u) {
            text[at++] = ' '; text[at++] = 'h'; text[at++] = 'i';
        }
        text[at] = '\0';
        WritePrivateProfileString("Velocity9x", key, text, V9X_DIAG_BOOT_INI);
    }

    v9x_mtrr_install(&state, &plan);
}

/*
 * Stage 9 for a family with no post_mode_set hook: make the card scan the
 * surface out at the stride we are going to draw with.
 *
 * A mode set does not settle this. The BIOS may accept 4F02h and leave the CRTC
 * scanning at a stride of its own choosing, and 4F01h will not say so - it
 * reports what the mode is defined as, not what the hardware was left
 * programmed with. Draw at one stride while the card scans at another and the
 * picture is shredded while every check inside the driver still agrees with
 * itself: GDI writes and reads through the same wrong number, so a framebuffer
 * grab looks perfect and only the monitor disagrees. That is exactly how a
 * six-mode matrix passed on a Mach64 while the screen was garbage.
 *
 * So ask, and if it disagrees, set it and ask again. Refusing on a stride that
 * cannot be made to match is the same bargain as the rest of tier-0: a legible
 * stage 9 failure beats a display that looks broken with nothing recorded.
 *
 * The Millennium II family has forced this through its own hook since long
 * before tier-0 existed. This is the chip-agnostic version of the same lesson.
 */
static WORD v9x_vbe_default_pitch(void)
{
    WORD width;
    WORD height;
    WORD bpp;
    WORD pitch;

    if (v9x_selected_mode_geometry(&width, &height, &bpp, &pitch) == 0u) {
        v9x_vbe_trace("pitch-no-mode");
        return 0u;
    }
    if (v9x_vbe_get_scan_line() == 0u) {
        /* No 4F06h at all. Nothing can be verified, so nothing is claimed:
         * carry on and let the aperture step decide. Older BIOSes that lack it
         * generally have not repurposed the stride either. */
        v9x_vbe_trace("pitch-no-4f06");
        return 1u;
    }
    /*
     * Agreeing is enough for a packed pitch, which is what the mode set
     * produces. A WIDER one (v9x_mode_pitch_unaliased) is set every time:
     * the mode set puts the hardware back to the packed stride, and the
     * netbook showed a sheared panel after 3DMark99 switched screens with
     * this driver trusting the get (2026-09-25) - consistent with a VBIOS
     * that answers 4F06h's get from what it last set rather than from the
     * register. Not established which; the unconditional set covers both.
     */
    if (v9x_vbe_scan_bytes == pitch &&
        pitch == (WORD)(width * (WORD)(bpp / 8u))) {
        return 1u;
    }

    /*
     * A controller that 4F00h says is not VGA compatible (capabilities bit
     * 1) is left at the stride 4F01h describes, without a set.
     *
     * Measured on the Matrox Millennium P650 at 640x480x8 (docs\decisions\
     * 2026-11-18-p650-vbe-palette-and-stride.md): its BIOS presents mode
     * 101h at the 640 bytes 4F01h reports, over hardware it leaves at a
     * 1024-byte pitch, through a remapping it sets up after the mode set.
     * 4F06h's get reads the hardware pitch, 1024, and 4F06h's set rewrites
     * that pitch to 640 under the remapping, which shreds the picture into
     * displaced blocks while every readback still agrees. Trusting the get
     * is the right default for a VGA-compatible CRTC and the wrong one for
     * a controller whose BIOS sits between the two. Only the P650 has
     * reported the bit so far, so no other card changes path.
     */
    if (V9xMiniVbeController() != 0u &&
        (v9x_minivdd_capabilities & V9X_VBE_CAP_NOT_VGA_COMPAT) != 0ul) {
        v9x_vbe_trace("pitch-bios-view");
        return 1u;
    }

    /*
     * It disagrees. Ask for the table pitch in pixels: the geometry width for
     * a packed pitch, which is every family's case but one, and more for a
     * family that scans out at an unaliased stride (v9x_mode_pitch_unaliased,
     * 1056 pixels for 1024x576x16 on Gen3). A pitch that is not a whole
     * number of pixels cannot be asked for and is refused.
     */
    v9x_vbe_pitch_before = v9x_vbe_scan_bytes;
    if (bpp < 8u || (pitch % (WORD)(bpp / 8u)) != 0u) {
        v9x_vbe_trace("pitch-not-pixels");
        return 0u;
    }
    if (v9x_vbe_set_scan_line_pixels((WORD)(pitch / (WORD)(bpp / 8u))) ==
            0u) {
        v9x_vbe_trace("pitch-set-refused");
        return 0u;
    }
    if (v9x_vbe_scan_bytes != pitch) {
        v9x_vbe_trace("pitch-unsettable");
        return 0u;
    }
    v9x_vbe_trace("pitch-corrected");
    return 1u;
}

/*
 * Turn a claimed video-memory size into one the DirectDraw heap can be built
 * on, for whichever source claimed it.
 *
 * Two callers, and they used to be one: the tier-0 4F00h path below, and the
 * native read_video_memory hook in V9xHardwareEnable. Both need the same two
 * corrections applied in the same order, and both corrections exist because
 * the heap arithmetic in dd16.c is unsigned:
 *
 *   fpEnd        = base + vram_bytes - 1
 *   dwVidMemTotal = vram_bytes - visible_bytes
 *
 * Ceiling: clamp to what the family actually maps. The heap has to stay inside
 * the mapping however much memory the card claims to hold.
 *
 * Floor: a source reporting less than the mode it just set actually displays is
 * wrong, and believing it puts fpEnd before fpStart and underflows
 * dwVidMemTotal to about 4.29 GB - a heap the size of the address space,
 * starting past the end of the framebuffer. Flooring at the visible bytes
 * rather than at a fixed size is the conservative choice: off-screen memory
 * that has not been proven would hand DirectDraw surfaces aliasing the visible
 * framebuffer.
 *
 * Rounded up to the next 64 KiB by masking rather than complementing, because
 * ~ on a 16-bit int would not widen the way this needs.
 */
static DWORD v9x_vram_usable_bytes(DWORD claimed_bytes, WORD pitch, WORD height)
{
    DWORD mapped_bytes = (((DWORD)v9x_map_pages_hi << 16) |
                          (DWORD)v9x_map_pages_lo) + 1ul;
    DWORD visible_bytes = (DWORD)pitch * (DWORD)height;
    DWORD usable = claimed_bytes > mapped_bytes ? mapped_bytes : claimed_bytes;

    if (usable < visible_bytes) {
        usable = (visible_bytes + 0xfffful) & 0xffff0000ul;
    }
    return usable;
}

/*
 * A family's measured memory figure, once the aperture is mapped.
 *
 * Every Enable, because the paths above recompute v9x_vbe_vram_bytes from the
 * BIOS's figure on every mode set; the family's hook walks the memory only
 * the first time and answers from that afterwards. v9x_vbe_vram_reported
 * keeps the BIOS's figure, so the diagnostics still say what the BIOS said.
 */
static void v9x_apply_measured_video_memory(void)
{
    DWORD mapped_bytes = (((DWORD)v9x_map_pages_hi << 16) |
                          (DWORD)v9x_map_pages_lo) + 1ul;
    DWORD chosen;
    WORD width;
    WORD height;
    WORD bpp;
    WORD pitch;

    if (v9x_hw16.measure_video_memory == 0) {
        return;
    }
    chosen = v9x_hw16.measure_video_memory(mapped_bytes,
                                           v9x_vbe_vram_reported);
    if (chosen == 0ul ||
        v9x_selected_mode_geometry(&width, &height, &bpp, &pitch) == 0u) {
        return;
    }
    v9x_vbe_vram_bytes = v9x_vram_usable_bytes(chosen, pitch, height);
}

static DWORD v9x_vbe_default_aperture(void)
{
    struct v9x_vbe_mode_summary mode;
    struct v9x_vbe_controller_summary controller;
    WORD width;
    WORD height;
    WORD bpp;
    WORD pitch;

    if (v9x_selected_mode_geometry(&width, &height, &bpp, &pitch) == 0u) {
        v9x_vbe_trace("no-mode-selected");
        return 0ul;
    }
    v9x_vbe_trace_cache();
    /*
     * The bare mode number: 4F01h describes a mode, not a mode plus the
     * family's linear and no-clear request bits.
     *
     * The answer comes from the mini-VDD, which collected it at ring 0 during
     * its own init. Ring 3 cannot do this call: the DPMI host will not allocate
     * a DOS block for the buffer, and given a buffer that works the simulated
     * interrupt faults. See D4 in the deferred-defects issue.
     */
    {
        WORD answered = V9xMiniVbeModeInfo(v9x_active_vbe_mode);
        if (answered != 1u) {
            /* Two very different faults. "no-api" means the VxD is absent, or
             * present but not ours, so look at the mini-VDD's load and its id.
             * "no-mode" means it is ours and answered, but its init-time BIOS
             * query produced nothing for this mode, so look at the collection. */
            v9x_vbe_trace(answered == 2u ? "minivdd-no-mode"
                                         : "minivdd-no-api");
            v9x_vbe_trace_cache();
            return 0ul;
        }
    }
    /* Registers, not a BIOS block, so start from a defined summary: the API
     * reports a subset of the fields and the rest must read as "not reported"
     * rather than as whatever was on the stack. */
    v9x_vbe_mode_summary_clear(&mode);
    mode.attributes = v9x_minivdd_attr;
    mode.bytes_per_scan_line = v9x_minivdd_bytes;
    /* The retained by-mode operation deliberately keeps its v1 register shape:
     * active static-table lookup needs the legacy stride and aperture only.
     * Indexed v2 diagnostics carry the linear stride and channel layout. */
    mode.lin_bytes_per_scan_line = 0u;
    mode.width = v9x_minivdd_width;
    mode.height = v9x_minivdd_height;
    /* Storage, not colour bits: an ATI BIOS calls its 5:5:5 modes 15 bpp,
     * and the 555 sibling of a 16 bpp row is two bytes a pixel like it. */
    mode.bits_per_pixel = v9x_vbe_storage_bits(v9x_minivdd_bpp);
    mode.memory_model = v9x_minivdd_model;
    mode.phys_base = v9x_minivdd_base;
    /* Derivable from what the API did report, and only from the depth here:
     * with no channel fields, this is the palettized or 5:6:5 answer. */
    mode.significant_depth = v9x_vbe_summary_significant_depth(&mode);

    /* Same judgement the block parser applies, on the same rule. */
    if (v9x_vbe_mode_summary_is_drivable(&mode) == 0u) {
        v9x_vbe_trace("4f01-mode-rejected");
        return 0ul;
    }
#ifdef V9X_HW16_PANEL_ROWS
    /* A panel row (hw16.h panel_rows) is wider than the carrier mode 4F01h
     * describes, by design: the family widens the scanout afterwards. The
     * carrier's width is what the BIOS's answer must match, at the stride
     * 4F06h confirmed. Every other row's width is the mode's. Measured:
     * without this, 1366x768x32 over mode 0123h refused here on M-08VNTK. */
    if (width > mode.width) {
        width = mode.width;
    }
#endif
    /* A widened stride matches only as the one 4F06h just confirmed; a
     * packed one exactly as before. */
    if (v9x_vbe_mode_matches_widened(&mode, width, height, bpp, pitch,
                                     v9x_vbe_scan_bytes) == 0u) {
        v9x_vbe_trace("stride-disagrees");
        return 0ul;
    }

    if (V9xMiniVbeController() != 0u) {
        /* Registers again, so start defined before copying all v2 fields. */
        v9x_vbe_controller_summary_clear(&controller);
        controller.version = v9x_minivdd_version;
        controller.total_memory_bytes = (DWORD)v9x_minivdd_total64k * 65536ul;
        controller.capabilities = v9x_minivdd_capabilities;
        controller.oem_software_rev = v9x_minivdd_oem_revision;

        /*
         * VRAM only sizes the off-screen heap, and dd16.c has a floor to fall
         * back on, so a BIOS with a broken 4F00h costs some off-screen surfaces
         * rather than the whole enable.
         */
        v9x_vbe_vram_reported = controller.total_memory_bytes;
        v9x_vbe_vram_bytes = v9x_vram_usable_bytes(controller.total_memory_bytes,
                                                   pitch, height);
    }

    v9x_vbe_trace("ok");
    return mode.phys_base;
}

/* The family's current mapping size in bytes. */
static DWORD v9x_map_bytes(void)
{
    return (((DWORD)v9x_map_pages_hi << 16) | (DWORD)v9x_map_pages_lo) + 1ul;
}

/* One "size:result" entry of the DpmiMap key: the error AX, or "ok". */
static WORD v9x_append_map_attempt(char *text, WORD at, DWORD bytes,
                                   WORD mapped)
{
    if (at != 0u) {
        text[at++] = ' ';
    }
    at = v9x_append_hex32(text, at, bytes);
    text[at++] = ':';
    if (mapped != 0u) {
        text[at++] = 'o'; text[at++] = 'k';
        return at;
    }
    return v9x_append_hex16(text, at, v9x_dpmi_map_error);
}

/*
 * Map again, smaller, after the DPMI host refused the family's mapping.
 *
 * Tier-0 only. A native family's mapping size is a fact about its chip - the
 * registers or the GTT can sit past the framebuffer inside it - so shrinking
 * it would trade a clean refusal for a fault. A tier-0 mapping is only the
 * framebuffer and the DirectDraw heap after it, and the heap is the part that
 * gives: v9x_vbe_map_retry_bytes halves the request down to the size of the
 * largest mode, and the heap is clamped to whatever was granted.
 *
 * Every attempt goes to the boot record as DpmiMap, refused ones with the
 * host's AX, so a refusal at the floor still says why. Issue 13: an HD 3000
 * laptop's host refused the 16 MiB request at 0xB0000000 with no reason
 * recorded.
 */
static WORD v9x_vbe_map_smaller(void)
{
    static char text[160];
    DWORD floor_bytes;
    DWORD tried = v9x_map_bytes();
    DWORD next;
    WORD width;
    WORD height;
    WORD bpp;
    WORD pitch;
    WORD mapped = 0u;
    WORD at = 0u;

    at = v9x_append_map_attempt(text, at, tried, 0u);
    if (v9x_hw16.read_aperture != 0 || v9x_hardware_stage_code != 5u) {
        text[at] = '\0';
        v9x_write_ini_key("DpmiMap", text);
        return 0u;
    }

    floor_bytes = v9x_vbe_map_floor_bytes(v9x_runtime_modes,
                                          v9x_runtime_count);
    /* Each entry is at most 14 characters; stop while one more still fits. */
    while (mapped == 0u && v9x_hardware_stage_code == 5u &&
           at + 15u < (WORD)sizeof(text)) {
        next = v9x_vbe_map_retry_bytes(tried, floor_bytes);
        if (next == 0ul) {
            break;
        }
        tried = next;
        v9x_map_pages_hi = (WORD)((tried - 1ul) >> 16);
        v9x_map_pages_lo = (WORD)((tried - 1ul) & 0xfffful);
        v9x_dpmi_map_error = 0u;
        v9x_hardware_stage_code = 4u;
        mapped = V9xMapAperture();
        at = v9x_append_map_attempt(text, at, tried, mapped);
    }
    text[at] = '\0';
    v9x_write_ini_key("DpmiMap", text);

    if (mapped == 0u) {
        return 0u;
    }
    /* The heap was sized against the request that failed. The literal dd16.c
     * falls back to on a zero is 4 MiB, which can also exceed what was
     * granted, so a zero is replaced with the mapping itself. */
    if (v9x_selected_mode_geometry(&width, &height, &bpp, &pitch) != 0u) {
        v9x_vbe_vram_bytes = v9x_vram_usable_bytes(
            v9x_vbe_vram_reported != 0ul ? v9x_vbe_vram_reported : tried,
            pitch, height);
    }
    return mapped;
}

/*
 * Set the family's mode and hand back a mapped framebuffer selector, or 0.
 *
 * Every failure leaves v9x_hardware_stage_code at the stage that refused,
 * which is what the boot trace reports.
 */
/* The family's place_desktop hook, with the selected mode's pitch; 0 for a
 * family without one or a mode with no geometry. */
static DWORD v9x_place_desktop(void)
{
    WORD width;
    WORD height;
    WORD bpp;
    WORD pitch;

    if (v9x_hw16.place_desktop == 0 ||
        v9x_selected_mode_geometry(&width, &height, &bpp, &pitch) == 0u) {
        return 0ul;
    }
    return v9x_hw16.place_desktop(pitch);
}

#ifdef V9X_HW16_PANEL_ROWS
/* The family's panel scanout (hw16.h panel_scanout) for the selected row,
 * after the mode set on both paths. 1 for a family without the hook or a
 * mode with no geometry; 0 is the hook's refusal. */
static WORD v9x_panel_scanout(const V9X_HW16_DEVICE *device)
{
    WORD width;
    WORD height;
    WORD bpp;
    WORD pitch;

    if (v9x_hw16.panel_scanout == 0 ||
        v9x_selected_mode_geometry(&width, &height, &bpp, &pitch) == 0u) {
        return 1u;
    }
    return v9x_hw16.panel_scanout(device, width, height, bpp, pitch);
}
#endif

/* The mode set: the family's registers where it has the hook (hw16.h
 * set_mode), VBE 4F02h otherwise. A macro without the hook, so the families
 * that do not define it carry not a byte more of _TEXT. */
#ifdef V9X_HW16_SET_MODE
static WORD v9x_family_set_mode(const V9X_HW16_DEVICE *device)
{
    WORD width;
    WORD height;
    WORD bpp;
    WORD pitch;

    if (v9x_hw16.set_mode == 0) {
        return v9x_vbe_set_mode(v9x_active_vbe_mode, v9x_vbe_mode_flags);
    }
    if (v9x_selected_mode_geometry(&width, &height, &bpp, &pitch) == 0u) {
        return 0u;
    }
    return v9x_hw16.set_mode(device, width, height, bpp, pitch);
}
#else
#define v9x_family_set_mode(device) \
    v9x_vbe_set_mode(v9x_active_vbe_mode, v9x_vbe_mode_flags)
#endif

WORD FAR PASCAL V9xHardwareEnable(void)
{
    DWORD base;
    DWORD desktop_offset;
    const V9X_HW16_DEVICE *device;
    WORD mapped;

    v9x_hardware_stage_code = 1u;
    if (v9x_hardware_acceptable() == 0u) {
        return 0u;
    }
    /* Read after the present check, not before: that is the call that runs the
     * PCI scan and so decides which chip's hooks the rest of this sequence
     * uses. */
    device = v9x_hw16_active_device();

    /* A chip's own mapping size, set before the aperture read below clamps
     * the heap to the mapping. Otherwise the family's, stamped at LibMain. */
    if (device != 0 && device->map_bytes != 0ul) {
        v9x_map_pages_hi = (WORD)((device->map_bytes - 1ul) >> 16);
        v9x_map_pages_lo = (WORD)((device->map_bytes - 1ul) & 0xfffful);
    }

    v9x_hardware_stage_code = 2u;
#ifdef V9X_HW16_PANEL_CONTROLS
    /* The VBIOS sets the mode over the panel state it handed over. */
    v9x_panel16_release(device);
#endif
    if (v9x_family_set_mode(device) == 0u) {
        return 0u;
    }

    if (v9x_hw16.post_mode_set != 0) {
        v9x_hardware_stage_code = 9u;
        if (v9x_hw16.post_mode_set() == 0u) {
            return 0u;
        }
    } else if (v9x_hw16.read_aperture == 0) {
        /* NULL hook, tier-0: use the chip-agnostic default, same rule as the
         * aperture below. */
        v9x_hardware_stage_code = 9u;
        if (v9x_vbe_default_pitch() == 0u) {
            return 0u;
        }
    }
#ifdef V9X_HW16_AFTER_MODE_SET
    if (v9x_hw16.after_mode_set != 0) {
        v9x_hw16.after_mode_set(device);
    }
#endif
    desktop_offset = v9x_place_desktop();

    v9x_hardware_stage_code = 3u;
    /* Written before the call and overwritten after it, so a hook that does
     * not return is told apart from one that returns zero. The first is not
     * hypothetical: on the Millennium guest this stage reported a refusal
     * with no diagnostic of its own, which is what a fault looks like. */
    v9x_write_ini_key("ApertureStage", "pre");
    /* NULL means "ask the BIOS", which is the whole of the tier-0 backend.
     * Either way a zero base is the same stage 3 refusal. */
    base = v9x_hw16.read_aperture != 0 ? v9x_hw16.read_aperture()
                                       : v9x_vbe_default_aperture();
    v9x_write_ini_key("ApertureStage", "post");
    v9x_trace_aperture(base);
    /* The hook path never reaches v9x_vbe_default_aperture, which is where
     * the boot record's VBE lines are written - and cleared. Without this a
     * card swapped in under a hooked family inherits the previous card's
     * lines: on A8U4I5 (2026-10-04) a Trio3D boot carried the Rage XL's
     * controller, modes and 8 MiB, and they were read as the Trio3D's. */
    if (v9x_hw16.read_aperture != 0) {
        v9x_vbe_trace_cache();
    }
    if (base == 0ul) {
        return 0u;
    }
#ifdef V9X_HW16_APERTURE_FROM_BAR
    base = v9x_aperture_from_bar(device, base);
#endif
    /* After the trace, so the boot record keeps the BAR the BIOS reported;
     * everything mapped from here on starts at the desktop. */
    base += desktop_offset;

    if (device != 0 && device->enable_aperture != 0) {
        v9x_hardware_stage_code = 8u;
        if (device->enable_aperture() == 0u) {
            return 0u;
        }
    }
#ifdef V9X_HW16_PANEL_ROWS
    v9x_hardware_stage_code = 8u;
    if (v9x_panel_scanout(device) == 0u) {
        return 0u;
    }
#endif

    /*
     * Size the off-screen heap from the chip, for a family that can read it.
     *
     * After the aperture enable, not before: on the S3 families the size code
     * sits behind the extended-register locks the sequence above has just been
     * through, and reading it here means the registers are in the state the
     * rest of the enable left them in.
     *
     * Not a failure path. A size code this driver cannot decode returns 0 and
     * leaves the variable alone, so the family falls back to dd16.c's default
     * exactly as it did before the hook existed - an undecodable card keeps
     * working, it just does not get the correction.
     *
     * Tier-0 families have no hook here and fill this in from 4F00h during the
     * aperture read instead, so the two paths cannot fight over the variable.
     */
    if (v9x_hw16.read_video_memory != 0) {
        DWORD claimed = v9x_hw16.read_video_memory();
        WORD width;
        WORD height;
        WORD bpp;
        WORD pitch;

        if (claimed != 0ul &&
            v9x_selected_mode_geometry(&width, &height, &bpp, &pitch) != 0u) {
            v9x_vbe_vram_reported = claimed;
            v9x_vbe_vram_bytes = v9x_vram_usable_bytes(claimed, pitch, height);
        }
    }

    /* Stages 4 to 7, the reuse decision and the unwind on failure belong to
     * the mapping helper; it advances the stage code itself. */
    v9x_hardware_stage_code = 4u;
    v9x_map_physical_base = base;
    v9x_dpmi_map_error = 0u;
    mapped = V9xMapAperture();
    if (mapped == 0u && v9x_hardware_stage_code == 5u) {
        mapped = v9x_vbe_map_smaller();
    } else if (mapped != 0u) {
        /* Written on success too, so a refusal recorded on an earlier boot
         * is not read as this one's. */
        char text[16];
        WORD at = v9x_append_map_attempt(text, 0u, v9x_map_bytes(), mapped);

        text[at] = '\0';
        v9x_write_ini_key("DpmiMap", text);
    }
    if (mapped != 0u) {
        v9x_apply_measured_video_memory();
        /* After the mapping, and only on success: the aperture handed to the
         * write-combining policy has to be the one the driver actually draws
         * through, which is not known until here. Written only for a chip
         * that opts in (v9x_mtrr_install). */
        v9x_mtrr_trace();
    }
    return mapped;
}

#ifdef V9X_INTEL_GMA_FAMILY
/* VBE 4F07h, BL=0, CX=DX=0: return scanout to the desktop origin.
 * On the mobile HD 4600, a successful 4F02h can leave the DOS game's
 * last page in PRI_OFFSET even after the desktop pitch is restored. */
static void v9x_hsw_reset_display_start(void);
#pragma aux v9x_hsw_reset_display_start =  \
    "mov ax,4f07h"                         \
    "xor bx,bx"                            \
    "xor cx,cx"                            \
    "xor dx,dx"                            \
    "int 10h"                              \
    modify [ax bx cx dx si di es]
#endif

/*
 * Re-establish the mode after a full-screen DOS box, without touching the
 * selector or the mapping.
 *
 * Returns the result of the last step that ran, matching the assembly this
 * replaced: a failed mode set stops there, and otherwise the family's own
 * follow-up decides.
 */
static WORD v9x_hardware_reset_steps(void)
{
    const V9X_HW16_DEVICE *device = v9x_hw16_active_device();

#ifdef V9X_HW16_PANEL_CONTROLS
    v9x_panel16_release(device);
#endif
    if (v9x_family_set_mode(device) == 0u) {
        return 0u;
    }
#ifdef V9X_INTEL_GMA_FAMILY
    if (device != 0 && device->device_id == 0x0416u) {
        v9x_hsw_reset_display_start();
    }
#endif
    if (v9x_hw16.post_mode_set != 0) {
        return v9x_hw16.post_mode_set();
    }
    /*
     * Tier-0's follow-up, which V9xHardwareEnable has always run and this
     * path never did. A BIOS may accept 4F02h and then scan the surface out
     * at a stride of its own choosing, so the stride is re-asserted rather
     * than assumed to have survived the trip through VGA - see the 4F06h
     * commentary in hw\vbe16.c for why a mismatch shreds the picture.
     *
     * That asymmetry is the corrupt band a full-screen DOS box left behind:
     * the mode came back and the stride did not.
     */
    if (v9x_hw16.read_aperture == 0 && v9x_vbe_default_pitch() == 0u) {
        return 0u;
    }
#ifdef V9X_HW16_AFTER_MODE_SET
    if (v9x_hw16.after_mode_set != 0) {
        v9x_hw16.after_mode_set(device);
    }
#endif
    /* The mapping is kept, so the offset is not used here; the mode set has
     * moved the scanout back to the start of memory, and this moves it to
     * the desktop again. */
    (void)v9x_place_desktop();
    if (device != 0 && device->enable_aperture != 0 &&
        device->enable_aperture() == 0u) {
        return 0u;
    }
#ifdef V9X_HW16_PANEL_ROWS
    return v9x_panel_scanout(device);
#else
    return 1u;
#endif
}

/* The reset itself, with profile writes held for its whole length: see
 * v9x_ini_writes_held for why none may happen on this path. */
WORD FAR PASCAL V9xHardwareReset(void)
{
    WORD result;

    v9x_ini_writes_held = 1u;
    result = v9x_hardware_reset_steps();
    v9x_ini_writes_held = 0u;
    return result;
}
