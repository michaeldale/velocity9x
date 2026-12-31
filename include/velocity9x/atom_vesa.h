/*
 * A monitor's own timing in an AtomBIOS VBE's timing table.
 *
 * An AtomBIOS video BIOS sets a VBE mode from data table 3,
 * StandardVESA_Timing: 32-byte ATOM_MODE_TIMING entries, keyed by an
 * internal mode number that data table 13, VESA_ToInternalModeLUT, gives
 * each VBE mode. On M-5CAPM3's X1300 the timing D1 and PLL1 ran at 800x600
 * was exactly entry 10 of that table
 * (docs\decisions\2026-12-10-route-m-x1300-phase0.md). A monitor whose own
 * size no entry has (a 1920x1080 there) can have its EDID detailed timing
 * written over the entry of a listed mode it cannot show, in shadow RAM,
 * and the BIOS's own 4F02h then sets it (route A of
 * docs\plans\display-native-modes-route-m-ati.md).
 *
 * Split as velocity9x\vbios_panel.h is: this file reads a ROM image, an
 * EDID block and the VBE modes the driver published, and decides; it does
 * no I/O. The 16-bit driver stores the plan in SYSTEM.INI; the mini-VDD
 * applies it at the next Device_Init, only while the ROM holds the bytes
 * planned against.
 */
#ifndef VELOCITY9X_ATOM_VESA_H
#define VELOCITY9X_ATOM_VESA_H

#include "velocity9x/types.h"
#include "velocity9x/leaf16.h"

/* The bytes of an ATOM_MODE_TIMING entry that carry the timing (Linux
 * atombios.h): H and V total, display, sync start (absolute) and width,
 * the pixel clock in 10 kHz units and the mode-misc word. Overscan, the
 * internal mode number (30) and the refresh rate (31) are not written. */
#define V9X_ATOM_VESA_ENTRY_BYTES  ((v9x_u16)32u)
#define V9X_ATOM_VESA_PATCH_BYTES  ((v9x_u16)20u)

/* Mode-misc polarity bits, set for a negative sync (Linux radeon reads
 * ATOM_VSYNC_POLARITY as DRM_MODE_FLAG_NVSYNC). Entry 5 of the X1300's
 * table, VESA 640x480 at 60 Hz (both negative), carries 0006h; entry 10,
 * 800x600 at 60 Hz (both positive), 0000h. */
#define V9X_ATOM_VESA_HSYNC_NEGATIVE ((v9x_u16)0x0002u)
#define V9X_ATOM_VESA_VSYNC_NEGATIVE ((v9x_u16)0x0004u)

/* The refresh byte of the entry the BIOS takes for a mode: on the X1300 the
 * 60 Hz entry at 800x600 (Phase 0's one data point). */
#define V9X_ATOM_VESA_REFRESH_60 ((v9x_u8)60u)

/*
 * Table 3 at revision 1.2, the RS880's and the HD 7570's: 28-byte
 * ATOM_DTD_FORMAT entries (Linux atombios.h). The clock in 10 kHz units,
 * active and blanking, sync offset and width, the image size and borders,
 * the mode-misc word at 24, then the internal mode number (26) and the
 * refresh rate (27), which are not written.
 */
#define V9X_ATOM_VESA_DTD_ENTRY_BYTES ((v9x_u16)28u)
#define V9X_ATOM_VESA_DTD_PATCH_BYTES ((v9x_u16)26u)
#define V9X_ATOM_VESA_MAX_BYTES       V9X_ATOM_VESA_DTD_PATCH_BYTES

/* The immediate of the BIOS's "cmp ax,640h", all the limit plan writes. */
#define V9X_ATOM_VESA_LIMIT_BYTES ((v9x_u16)2u)

/* What the plans found. */
#define V9X_ATOM_VESA_PLANNED   ((v9x_u16)1u)  /* a patch to apply */
#define V9X_ATOM_VESA_ALREADY   ((v9x_u16)2u)  /* an entry holds it already */
#define V9X_ATOM_VESA_NO_EDID   ((v9x_u16)3u)  /* no digital-separate timing */
#define V9X_ATOM_VESA_NOT_ROM   ((v9x_u16)4u)  /* no 55AAh, or no ATOM header */
#define V9X_ATOM_VESA_NO_TABLE  ((v9x_u16)5u)  /* table 3 or 13 absent, or not rev 1.1 */
#define V9X_ATOM_VESA_NO_SLOT   ((v9x_u16)6u)  /* no listed mode the monitor cannot show */
#define V9X_ATOM_VESA_SPLIT     ((v9x_u16)7u)  /* the entry crosses a PAM half */
#define V9X_ATOM_VESA_NOT_NEEDED ((v9x_u16)8u) /* the BIOS offers what it can */
#define V9X_ATOM_VESA_NO_RULE   ((v9x_u16)9u)  /* the width rule not found once */
#define V9X_ATOM_VESA_NO_LARGER ((v9x_u16)10u) /* no declared size to let in */
#define V9X_ATOM_VESA_STALE     ((v9x_u16)11u) /* patched, for another monitor */
#define V9X_ATOM_VESA_NO_BRIDGE ((v9x_u16)12u) /* the driver's: PAM not known */

struct v9x_atom_vesa_patch {
    v9x_u16 rom_offset;     /* of the entry, from C0000h */
    v9x_u16 byte_count;     /* of old_bytes and new_bytes in use */
    v9x_u8 pam_register;    /* 0:0.0 configuration offset, PAM1 or PAM2, or
                             * on AMD the MSR's low byte (v9x_atom_vesa_lock) */
    v9x_u8 pam_rw;          /* 03h for the low half, 30h for the high; 18h on
                             * AMD */
    v9x_u8 internal_mode;   /* the entry's, kept */
    v9x_u8 entry_index;     /* in table 3, for the boot record */
    v9x_u16 width;          /* the monitor's */
    v9x_u16 height;
    v9x_u16 old_width;      /* the entry's before the patch */
    v9x_u16 old_height;
    v9x_u8 old_bytes[26];   /* V9X_ATOM_VESA_MAX_BYTES */
    v9x_u8 new_bytes[26];
};

/*
 * Plan the patch from the shadowed ROM (rom_bytes readable from rom[0]), a
 * 128-byte EDID base block, and the VBE mode numbers the driver publishes.
 * Returns a V9X_ATOM_VESA_ code; the patch is filled for PLANNED and
 * ALREADY, zeroed otherwise.
 *
 * The entry: among the internal modes of the listed VBE modes, the one of
 * largest area that is wider or taller than the monitor, so no mode the
 * monitor can show is taken; its 60 Hz entry, else its first. An entry
 * whose mode-misc has any bit but the two polarities (interlace, doubling,
 * composite sync) is not taken. ALREADY: an entry's 20 bytes are the ones
 * this would write.
 */
v9x_u16 V9X_LEAF_FAR v9x_atom_vesa_plan(const v9x_u8 *rom, v9x_u16 rom_bytes,
                                        const v9x_u8 *edid,
                                        const v9x_u16 *vbe_modes,
                                        v9x_u16 vbe_mode_count,
                                        struct v9x_atom_vesa_patch *patch);

/*
 * A monitor whose preferred timing is past a single link's 165 MHz, a 4K one,
 * on a BIOS with table 3 at revision 1.2 (docs\decisions\
 * 2026-12-30-route-m-hd7570-phase0.md). Such a BIOS allows a VBE mode only if
 * one of the EDID's standard timings covers it, and passes over every one
 * that is 1600 or wider, so nothing past 1280x1024 is offered.
 *
 * Two patches, each with its own outcome:
 *   - *limit: that 1600 becomes one more than the widest standard timing the
 *     monitor declares, the BIOS has an entry for, and a single link carries.
 *     The BIOS does not look at the clock there, so the new limit stops short
 *     of the first declared size whose entry is past 165 MHz.
 *   - *timing: when the monitor declares 1920x1080 at 60 Hz and the BIOS has
 *     no entry for it, the CTA-861 timing goes over the largest entry that is
 *     itself past 165 MHz and that the monitor does not declare.
 *
 * NOT_NEEDED: the preferred timing is within the limit, or a mode 1600 or
 * wider is published by an unpatched BIOS. STALE: the BIOS was patched for
 * another monitor; the records should go. pam1 is the host bridge's PAM1
 * register, 91h or 81h; PAM2 is the next. Returns the limit's code, and the
 * timing's in *timing_code; each patch is filled for PLANNED and ALREADY,
 * zeroed otherwise.
 */
v9x_u16 V9X_LEAF_FAR v9x_atom_vesa_plan_wide(
    const v9x_u8 *rom, v9x_u16 rom_bytes, const v9x_u8 *edid,
    const v9x_u16 *vbe_modes, v9x_u16 vbe_mode_count, v9x_u8 pam1,
    struct v9x_atom_vesa_patch *limit, struct v9x_atom_vesa_patch *timing,
    v9x_u16 *timing_code);

/*
 * PAM1's register on an Intel host bridge, from 0:0.0's vendor and device,
 * or 0 for one whose layout is not known here. 81h: Ivy Bridge (datasheet vol
 * 2, 2.5.22) and Haswell (328898-003, 3.1.21). 91h: the GM965 and the G33
 * family, both written by this driver before.
 */
v9x_u8 V9X_LEAF_FAR v9x_atom_vesa_pam1(v9x_u16 vendor, v9x_u16 device);

/*
 * What opens the BIOS's shadow for writing on this PC, for
 * v9x_atom_vesa_plan_wide's pam1, or 0 when nothing here is known to.
 *
 * On an AMD processor it is the processor and not the chipset: the
 * fixed-range MTRRs 268h (C0000h-C7FFFh) and 269h (C8000h-CFFFFh) hold a byte
 * for each 4 KiB page, whose bit 4 sends reads to memory and bit 3 writes
 * (RdMem and WrMem; coreboot's cpu/amd/mtrr.h, Linux's
 * K8_MTRR_RDMEM_WRMEM_MASK). LOCK_AMD is 268h's low byte, and 69h follows it
 * as PAM2 follows PAM1; the record's second field is then those two bits. 91h,
 * 92h, 81h and 82h stay Intel's.
 *
 * amd_family is CPUID's family with the extended one added, 0 for a processor
 * that is not AMD's. 0Fh to 16h are taken: before 0Fh there are no such bits,
 * and Zen has them but has not been read.
 */
#define V9X_ATOM_VESA_LOCK_AMD    ((v9x_u8)0x68u)
#define V9X_ATOM_VESA_LOCK_AMD_RW ((v9x_u8)0x18u)

v9x_u8 V9X_LEAF_FAR v9x_atom_vesa_lock(v9x_u16 vendor, v9x_u16 device,
                                       v9x_u16 amd_family);

/*
 * The SYSTEM.INI record the mini-VDD parses, in the layout of
 * vbios_panel.h's: "OOOO PP MM " then the old and the new bytes as two hex
 * digits each, separated by a space. Upper-case hex; 12 + 4 characters a
 * byte, so 92 for the 20-byte record and 116 for the longest. The mini-VDD
 * knows each key's byte count.
 */
#define V9X_ATOM_VESA_TEXT_BYTES ((v9x_u16)117u)
#define V9X_ATOM_VESA_KEY "VbiosTimingPatch"
#define V9X_ATOM_VESA_DTD_KEY "VbiosTimingDtd"
#define V9X_ATOM_VESA_LIMIT_KEY "VbiosTimingLimit"

void V9X_LEAF_FAR v9x_atom_vesa_format(
    const struct v9x_atom_vesa_patch *patch, char *text);

#endif /* VELOCITY9X_ATOM_VESA_H */
