/*
 * The X1300's monitor at its own size: plan the AtomBIOS VESA timing patch
 * at Enable (route A of docs\plans\display-native-modes-route-m-ati.md).
 *
 * Reads the shadowed video BIOS, the EDID the mini-VDD collected and the
 * VBE modes the driver publishes, asks v9x_atom_vesa_plan which timing
 * entry to give the monitor's own timing, and leaves the record in
 * SYSTEM.INI for the mini-VDD to apply at the next Device_Init
 * (velocity9x\atom_vesa.h has the split). The outcome goes to V9XHW.INI as
 * VbiosTiming=.
 *
 * LEAFCODE (leaf16.h): called far from ati_hw16.c's diagnostics hook. It
 * calls only far entries (runtime.asm, KERNEL) and atom_vesa.c and edid.c,
 * which share the segment in this family, never a near function in _TEXT.
 * The desktop X1300 (7146) only: the one AtomBIOS whose table was read
 * against its hardware (docs\decisions\2026-12-10-route-m-x1300-phase0.md).
 */
#define SetCursor V9xUserSetCursor
#include <windows.h>
#undef SetCursor

#include "velocity9x/atom_vesa.h"
#include "velocity9x/diagpaths.h"
#include "velocity9x/edid.h"
#include "velocity9x/hw16.h"
#include "velocity9x/vbe_modes.h"

extern WORD FAR PASCAL V9xRomSelector(void);
extern WORD FAR PASCAL V9xMiniVbeEdidChunk(WORD index);
extern DWORD v9x_minivdd_edid0;
extern DWORD v9x_minivdd_edid1;
extern DWORD v9x_minivdd_edid2;
extern DWORD v9x_minivdd_edid3;
/* modes16.c: the committed table. */
extern V9X_HW16_MODE v9x_runtime_modes[];
extern v9x_u8 v9x_runtime_publication[];
extern WORD v9x_runtime_count;

/* A readable ROM window: the selector's limit. */
#define V9X_TIMING_ROM_BYTES ((v9x_u16)0xFFFFu)

#define V9X_TIMING_SYSTEM_INI "SYSTEM.INI"
#define V9X_TIMING_SECTION "Velocity9x"
#define V9X_TIMING_HW_SECTION "Velocity9xHardware"
#define V9X_TIMING_HW_KEY "VbiosTiming"

static const char *const v9x_timing_codes[] = {
    "?", "planned", "already", "no-edid", "not-rom", "no-table", "no-slot",
    "split"
};

static void v9x_timing_note(const char *text)
{
    WritePrivateProfileString(V9X_TIMING_HW_SECTION, V9X_TIMING_HW_KEY, text,
                              V9X_DIAG_HW_INI);
}

/* The EDID base block the mini-VDD collected, 16 bytes a call. */
static WORD v9x_timing_read_edid(v9x_u8 *block)
{
    WORD chunk;

    for (chunk = 0u; chunk < (WORD)(V9X_EDID_BLOCK_BYTES / 16u); ++chunk) {
        DWORD *slice = (DWORD *)&block[chunk * 16u];

        if (V9xMiniVbeEdidChunk(chunk) == 0u) {
            return 0u;
        }
        slice[0] = v9x_minivdd_edid0;
        slice[1] = v9x_minivdd_edid1;
        slice[2] = v9x_minivdd_edid2;
        slice[3] = v9x_minivdd_edid3;
    }
    return 1u;
}

void V9X_LEAF_FAR v9x_rv515_plan_timing(void)
{
    static v9x_u8 edid[V9X_EDID_BLOCK_BYTES];
    static v9x_u16 modes[V9X_MODE_TABLE_MAX];
    static struct v9x_atom_vesa_patch patch;
    static char record[V9X_ATOM_VESA_TEXT_BYTES];
    static char note[V9X_ATOM_VESA_TEXT_BYTES + 16];
    WORD selector;
    WORD index;
    v9x_u16 count = 0u;
    v9x_u16 code;
    WORD at = 0u;
    const char *name;

    if (v9x_timing_read_edid(edid) == 0u) {
        v9x_timing_note("no-edid-api");
        return;
    }
    selector = V9xRomSelector();
    if (selector == 0u) {
        v9x_timing_note("no-selector");
        return;
    }
    for (index = 0u; index < v9x_runtime_count &&
                     count < V9X_MODE_TABLE_MAX; ++index) {
        if ((v9x_runtime_publication[index] & V9X_MODE_PUB_PUBLISHED) != 0u) {
            modes[count++] = v9x_runtime_modes[index].vbe_mode;
        }
    }
    code = v9x_atom_vesa_plan((const v9x_u8 *)MAKELP(selector, 0),
                              V9X_TIMING_ROM_BYTES, edid, modes, count,
                              &patch);

    /* The code's name, then the record when there is one. */
    name = code < (v9x_u16)(sizeof(v9x_timing_codes) /
                            sizeof(v9x_timing_codes[0])) ?
           v9x_timing_codes[code] : v9x_timing_codes[0];
    while (*name != '\0') {
        note[at++] = *name++;
    }
    if (code == V9X_ATOM_VESA_PLANNED || code == V9X_ATOM_VESA_ALREADY) {
        WORD copy = 0u;

        v9x_atom_vesa_format(&patch, record);
        note[at++] = ' ';
        while (record[copy] != '\0') {
            note[at++] = record[copy++];
        }
    }
    note[at] = '\0';
    v9x_timing_note(note);

    /* Only a new plan is stored. "Already" leaves the record that produced
     * it, and a refusal leaves any earlier record to the mini-VDD's own
     * check of the bytes it would replace. */
    if (code == V9X_ATOM_VESA_PLANNED) {
        WritePrivateProfileString(V9X_TIMING_SECTION, V9X_ATOM_VESA_KEY,
                                  record, V9X_TIMING_SYSTEM_INI);
    }
}
