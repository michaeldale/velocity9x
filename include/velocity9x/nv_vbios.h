/*
 * 1440x900 in an NVIDIA video BIOS's mode table.
 *
 * The GT 630's BIOS offers a mode only when it is no larger than the monitor
 * says it is, and has no 1440x900 among its sizes, so a 1440x900 monitor gets
 * 1280x800 at best. It drives that monitor at 1440x900 all the same and
 * scales every mode up to it (docs\decisions\2026-12-27-gf108-register-probe.md).
 * Its 1600x1200, at 8, 16 and 32 bits, is hidden behind that monitor. So the
 * plan turns 1600x1200 into 1440x900: the size entry, its set of CRTC values,
 * and the pitch in each of the three modes that name it (docs\decisions\
 * 2026-12-31-gf108-clocks-filters-and-1440x900.md has the tables as read).
 *
 * The set matters: the display's picture size comes from it, not from the size
 * entry. With the size alone changed, the desktop was 1440x900 and the display
 * fetched 1600x1200 (610BBCh). The BIOS sets the modes itself.
 *
 * Split as atom_vesa.h's plans are: this reads the ROM image and an EDID
 * block and decides, the 16-bit driver stores the records in SYSTEM.INI, and
 * the mini-VDD applies each at the next Device_Init while the bytes it would
 * replace are still the ones planned against. The records, their format, the
 * codes and what opens the shadow are atom_vesa.h's.
 */
#ifndef VELOCITY9X_NV_VBIOS_H
#define VELOCITY9X_NV_VBIOS_H

#include "velocity9x/types.h"
#include "velocity9x/leaf16.h"
#include "velocity9x/atom_vesa.h"

#define V9X_NV_VBIOS_WIDTH  ((v9x_u16)1440u)
#define V9X_NV_VBIOS_HEIGHT ((v9x_u16)900u)

/*
 * The parts, in the order they are written: the three pitches, the CRTC set,
 * then the size, which is what brings the modes out from behind the monitor.
 * The mini-VDD writes the size only after all the others.
 */
#define V9X_NV_VBIOS_PART_CRTC  ((v9x_u16)3u)
#define V9X_NV_VBIOS_PART_SIZE  ((v9x_u16)4u)
#define V9X_NV_VBIOS_PARTS      ((v9x_u16)5u)
#define V9X_NV_VBIOS_PITCH_BYTES ((v9x_u16)2u)
#define V9X_NV_VBIOS_CRTC_BYTES  ((v9x_u16)17u)
#define V9X_NV_VBIOS_SIZE_BYTES  ((v9x_u16)8u)

/* SYSTEM.INI [Velocity9x], one record a part. */
#define V9X_NV_VBIOS_PITCH8_KEY  "VbiosNvPitch8"
#define V9X_NV_VBIOS_PITCH16_KEY "VbiosNvPitch16"
#define V9X_NV_VBIOS_PITCH32_KEY "VbiosNvPitch32"
#define V9X_NV_VBIOS_CRTC_KEY    "VbiosNvCrtc"
#define V9X_NV_VBIOS_SIZE_KEY    "VbiosNvSize"

/*
 * Plan all five. lock is v9x_atom_vesa_lock's answer, not 0. Returns
 * V9X_ATOM_VESA_:
 *   PLANNED    parts are filled; some may be in place already
 *   ALREADY    all are in place
 *   NO_EDID    the monitor's size is not known
 *   NOT_NEEDED it is not 1440x900, or the BIOS has that size itself
 *   NOT_ROM    no 55AAh
 *   NO_TABLE   the size entry or its CRTC set is not there once
 *   NO_SLOT    one of the three modes is not there once
 *   SPLIT      a part crosses what one step opens
 */
v9x_u16 V9X_LEAF_FAR v9x_nv_vbios_plan(const v9x_u8 *rom, v9x_u16 rom_bytes,
                                       const v9x_u8 *edid, v9x_u8 lock,
                                       struct v9x_atom_vesa_patch *parts);

#endif
