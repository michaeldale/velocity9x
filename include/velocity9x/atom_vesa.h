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

/* What v9x_atom_vesa_plan found. */
#define V9X_ATOM_VESA_PLANNED   ((v9x_u16)1u)  /* a patch to apply */
#define V9X_ATOM_VESA_ALREADY   ((v9x_u16)2u)  /* an entry holds it already */
#define V9X_ATOM_VESA_NO_EDID   ((v9x_u16)3u)  /* no digital-separate timing */
#define V9X_ATOM_VESA_NOT_ROM   ((v9x_u16)4u)  /* no 55AAh, or no ATOM header */
#define V9X_ATOM_VESA_NO_TABLE  ((v9x_u16)5u)  /* table 3 or 13 absent, or not rev 1.1 */
#define V9X_ATOM_VESA_NO_SLOT   ((v9x_u16)6u)  /* no listed mode the monitor cannot show */
#define V9X_ATOM_VESA_SPLIT     ((v9x_u16)7u)  /* the entry crosses a PAM half */

struct v9x_atom_vesa_patch {
    v9x_u16 rom_offset;     /* of the entry, from C0000h */
    v9x_u8 pam_register;    /* 0:0.0 configuration offset, 91h or 92h */
    v9x_u8 pam_rw;          /* 03h for the low half, 30h for the high */
    v9x_u8 internal_mode;   /* the entry's, kept */
    v9x_u8 entry_index;     /* in table 3, for the boot record */
    v9x_u16 width;          /* the monitor's */
    v9x_u16 height;
    v9x_u16 old_width;      /* the entry's before the patch */
    v9x_u16 old_height;
    v9x_u8 old_bytes[20];
    v9x_u8 new_bytes[20];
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
 * The SYSTEM.INI record the mini-VDD parses, in the layout of
 * vbios_panel.h's: "OOOO PP MM " then the old and the new 20 bytes as 40
 * hex digits each, separated by a space. Upper-case hex; 92 characters.
 */
#define V9X_ATOM_VESA_TEXT_BYTES ((v9x_u16)93u)
#define V9X_ATOM_VESA_KEY "VbiosTimingPatch"

void V9X_LEAF_FAR v9x_atom_vesa_format(
    const struct v9x_atom_vesa_patch *patch, char *text);

#endif /* VELOCITY9X_ATOM_VESA_H */
