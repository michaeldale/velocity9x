/*
 * The Intel panel-mode plan at Enable: read the shadowed video BIOS and the
 * panel's EDID (or, with no EDID, the BIOS's own panel table), ask v9x_vbios_panel_plan whether the BIOS's panel slot needs
 * the panel's own timing, and leave the answer where the mini-VDD reads it
 * at the next boot (include\velocity9x\vbios_panel.h has the whole split).
 *
 * LEAFCODE: called far from intel_hw16.c's diagnostics hook. It calls only
 * far entries (runtime.asm, KERNEL, the far v9x_edid_parse,
 * v9x_vbios_panel_plan and v9x_vbios_panel_plan_vbt), never a near function
 * in _TEXT.
 */
#define SetCursor V9xUserSetCursor
#include <windows.h>
#undef SetCursor

#include "velocity9x/diagpaths.h"
#include "velocity9x/edid.h"
#include "velocity9x/vbios_panel.h"

extern WORD FAR PASCAL V9xRomSelector(void);
extern WORD FAR PASCAL V9xMiniVbeEdidChunk(WORD index);
extern DWORD v9x_minivdd_edid0;
extern DWORD v9x_minivdd_edid1;
extern DWORD v9x_minivdd_edid2;
extern DWORD v9x_minivdd_edid3;

/* The chips whose BIOS layout has been read: the GM965's (TOMMOHP,
 * 2026-11-12) and the 945GSE's (the netbook's build 1585, 2026-12-12: the
 * GM965's table and slots, five of six blank; GitHub issue 49's HP 530), and
 * the 945GM's (GitHub issue 59's build 1436, 2026-12-16: the same again),
 * and Pineview's (an Acer NAV50's build 1818, all six slots blank; GitHub
 * issue 73). Its PAM1 is at 91h with the 945's bits (Atom N400/N500
 * datasheet vol 2, 322848, 8.5.19).
 * Another chip gets the plan once its own BIOS has been read. */
#define V9X_PANEL_DEVICE_GM965 0x2A02u
#define V9X_PANEL_DEVICE_945GSE 0x27AEu
#define V9X_PANEL_DEVICE_945GM 0x27A2u
#define V9X_PANEL_DEVICE_PNV 0xA011u

/* A readable ROM window: the selector's limit. */
#define V9X_PANEL_ROM_BYTES ((v9x_u16)0xFFFFu)

#define V9X_PANEL_SYSTEM_INI "SYSTEM.INI"
#define V9X_PANEL_HW_SECTION "Velocity9xHardware"
#define V9X_PANEL_HW_KEY "VbiosPanel"

static const char *const v9x_panel_codes[] = {
    "?", "planned", "already", "no-edid", "not-rom", "no-table", "tables",
    "no-slot", "slots", "split", "planned-blank", "no-vbt"
};

/* The EDID base block the mini-VDD collected, 16 bytes a call. */
static WORD v9x_panel_read_edid(v9x_u8 *block)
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

static void v9x_panel_note(const char *text)
{
    WritePrivateProfileString(V9X_PANEL_HW_SECTION, V9X_PANEL_HW_KEY, text,
                              V9X_DIAG_HW_INI);
}

void V9X_LEAF_FAR v9x_intel_plan_panel(unsigned short device_id)
{
    static v9x_u8 edid[V9X_EDID_BLOCK_BYTES];
    static struct v9x_vbios_patch patch;
    static char record[V9X_VBIOS_PATCH_TEXT_BYTES];
    static char header[V9X_VBIOS_HEADER_TEXT_BYTES];
    static char note[V9X_VBIOS_PATCH_TEXT_BYTES +
                     V9X_VBIOS_HEADER_TEXT_BYTES + 24];
    const v9x_u8 *rom;
    WORD selector;
    v9x_u16 code;
    WORD at = 0u;
    const char *name;

    if (device_id != V9X_PANEL_DEVICE_GM965 &&
        device_id != V9X_PANEL_DEVICE_945GSE &&
        device_id != V9X_PANEL_DEVICE_945GM &&
        device_id != V9X_PANEL_DEVICE_PNV) {
        return;
    }
    selector = V9xRomSelector();
    if (selector == 0u) {
        v9x_panel_note("no-selector");
        return;
    }
    rom = (const v9x_u8 *)MAKELP(selector, 0);

    /* The EDID first: it is the panel's own word. Without one, the timing
     * the BIOS itself sets the panel to, which "vbt " marks in the note. */
    code = V9X_VBIOS_PANEL_NO_EDID;
    if (v9x_panel_read_edid(edid) != 0u) {
        code = v9x_vbios_panel_plan(rom, V9X_PANEL_ROM_BYTES, edid, &patch);
    }
    if (code == V9X_VBIOS_PANEL_NO_EDID) {
        code = v9x_vbios_panel_plan_vbt(rom, V9X_PANEL_ROM_BYTES, &patch);
        note[at++] = 'v';
        note[at++] = 'b';
        note[at++] = 't';
        note[at++] = ' ';
    }

    /* The code's name, then the record when there is one: what was planned,
     * or, for "already", what the mini-VDD wrote at this boot. */
    name = code < (v9x_u16)(sizeof(v9x_panel_codes) /
                            sizeof(v9x_panel_codes[0])) ?
           v9x_panel_codes[code] : v9x_panel_codes[0];
    while (*name != '\0') {
        note[at++] = *name++;
    }
    if (code == V9X_VBIOS_PANEL_PLANNED || code == V9X_VBIOS_PANEL_ALREADY ||
        code == V9X_VBIOS_PANEL_BLANK) {
        WORD index = 0u;

        v9x_vbios_panel_format(&patch, record);
        note[at++] = ' ';
        while (record[index] != '\0') {
            note[at++] = record[index++];
        }
    }
    if (code == V9X_VBIOS_PANEL_BLANK) {
        WORD index = 0u;

        v9x_vbios_panel_format_header(&patch, header);
        note[at++] = ' ';
        while (header[index] != '\0') {
            note[at++] = header[index++];
        }
    }
    note[at] = '\0';
    v9x_panel_note(note);

    /* Only a new plan is stored. "Already" leaves the records that produced
     * it in place, and a refusal leaves any earlier record to the mini-VDD's
     * own check of the bytes it would replace. A blank slot takes both
     * records; the mini-VDD writes the header only after the descriptor. */
    if (code == V9X_VBIOS_PANEL_PLANNED || code == V9X_VBIOS_PANEL_BLANK) {
        WritePrivateProfileString(V9X_VBIOS_PATCH_SECTION,
                                  V9X_VBIOS_PATCH_KEY, record,
                                  V9X_PANEL_SYSTEM_INI);
    }
    if (code == V9X_VBIOS_PANEL_BLANK) {
        WritePrivateProfileString(V9X_VBIOS_PATCH_SECTION,
                                  V9X_VBIOS_HEADER_KEY, header,
                                  V9X_PANEL_SYSTEM_INI);
    }
}
