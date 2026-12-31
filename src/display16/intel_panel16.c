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
#include "velocity9x/hw16.h"
#include "velocity9x/vbe_modes.h"
#include "velocity9x/vbios_panel.h"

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
/* Sandy Bridge's lowest id. */
#define V9X_PANEL_DEVICE_SNB_FIRST 0x0100u
/* Ivy Bridge's lowest id; Haswell's are above it. Both read: builds 2137
 * (03/2012, two machines) and the i5-4570's (2026-12-23). */
#define V9X_PANEL_DEVICE_IVB_FIRST 0x0150u

/* The largest size these BIOSes offer when they can use no timing of the
 * monitor's (docs\decisions\2026-12-23-hd4600-vbios-modes.md). */
#define V9X_PANEL_FALLBACK_WIDTH 1024u
#define V9X_PANEL_FALLBACK_HEIGHT 768u

/* A readable ROM window: the selector's limit. */
#define V9X_PANEL_ROM_BYTES ((v9x_u16)0xFFFFu)

/* Where the old and the new bytes start in the descriptor's record
 * (v9x_vbios_panel_format). */
#define V9X_PANEL_RECORD_OLD ((WORD)11u)
#define V9X_PANEL_RECORD_NEW ((WORD)48u)

#define V9X_PANEL_SYSTEM_INI "SYSTEM.INI"
#define V9X_PANEL_HW_SECTION "Velocity9xHardware"
#define V9X_PANEL_HW_KEY "VbiosPanel"
#define V9X_PANEL_HW_EDID_KEY "VbiosEdid"

/* The first of the mini-VDD's EDID chunks of block 1 (V9XMAPI.INC). */
#define V9X_PANEL_EXT_CHUNK ((WORD)8u)

static const char *const v9x_panel_codes[] = {
    "?", "planned", "already", "no-edid", "not-rom", "no-table", "tables",
    "no-slot", "slots", "split", "planned-blank", "no-vbt", "in-limit",
    "no-other-timing", "no-copy", "copies", "recheck"
};

/* The two plans' working storage, one set for both: a chip runs one plan or
 * the other, and DGROUP has no room for two. */
static v9x_u8 v9x_panel_edid[V9X_EDID_BLOCK_BYTES];
static v9x_u8 v9x_panel_ext[V9X_EDID_BLOCK_BYTES];
static struct v9x_vbios_patch v9x_panel_patch;
static char v9x_panel_record_buf[V9X_VBIOS_PATCH_TEXT_BYTES];
static char v9x_panel_header_buf[V9X_VBIOS_HEADER_TEXT_BYTES];
static char v9x_panel_note_buf[V9X_VBIOS_PATCH_TEXT_BYTES +
                               V9X_VBIOS_HEADER_TEXT_BYTES + 24];

/* One EDID block the mini-VDD collected, 16 bytes a call from chunk first. */
static WORD v9x_panel_read_edid(v9x_u8 *block, WORD first)
{
    WORD chunk;

    for (chunk = 0u; chunk < (WORD)(V9X_EDID_BLOCK_BYTES / 16u); ++chunk) {
        DWORD *slice = (DWORD *)&block[chunk * 16u];

        if (V9xMiniVbeEdidChunk((WORD)(first + chunk)) == 0u) {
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

static WORD v9x_panel_text(char *text, WORD at, const char *from)
{
    while (*from != '\0') {
        text[at++] = *from++;
    }
    text[at] = '\0';
    return at;
}

static const char *v9x_panel_code_name(v9x_u16 code)
{
    return code < (v9x_u16)(sizeof(v9x_panel_codes) /
                            sizeof(v9x_panel_codes[0])) ?
           v9x_panel_codes[code] : v9x_panel_codes[0];
}

/* A null value removes the key. */
static void v9x_panel_record(const char *key, const char *value)
{
    WritePrivateProfileString(V9X_VBIOS_PATCH_SECTION, key, value,
                              V9X_PANEL_SYSTEM_INI);
}

/* What this start's mode list and the last plan say (velocity9x\
 * vbios_panel.h, V9X_VBIOS_LISTED_LARGER and _RULED). 1440x900 is not looked
 * at: the slot below puts it in the list, whatever the BIOS offers. */
static v9x_u16 v9x_panel_listed(void)
{
    v9x_u16 listed = 0u;
    WORD index;

    for (index = 0u; index < v9x_runtime_count; ++index) {
        const V9X_HW16_MODE *mode = &v9x_runtime_modes[index];

        if ((v9x_runtime_publication[index] & V9X_MODE_PUB_PUBLISHED) != 0u &&
            (mode->width > V9X_PANEL_FALLBACK_WIDTH ||
             mode->height > V9X_PANEL_FALLBACK_HEIGHT) &&
            (mode->width != V9X_VBIOS_EXTRA_WIDTH ||
             mode->height != V9X_VBIOS_EXTRA_HEIGHT)) {
            listed |= V9X_VBIOS_LISTED_LARGER;
        }
    }
    if (GetPrivateProfileInt(V9X_VBIOS_PATCH_SECTION, V9X_VBIOS_EDID_RULE_KEY,
                             0, V9X_PANEL_SYSTEM_INI) != 0u) {
        listed |= V9X_VBIOS_LISTED_RULED;
    }
    return listed;
}

/*
 * Sandy Bridge: a slot for the screen's own size, where the BIOS offers none
 * (velocity9x\vbios_panel.h, v9x_vbios_native_plan; GitHub issue 96). The
 * note says what was found in any case, since no Sandy Bridge BIOS has been
 * read here. The slots are not in the BIOS's list on Haswell, so the record
 * of the mode number has the mini-VDD ask about them.
 *
 * A BIOS that offers the size by itself takes the records away, as does one
 * whose slots do not fit. With no EDID they stay: a slot is written only over
 * the bytes it was planned against.
 */
static void v9x_panel_plan_native(v9x_u16 listed)
{
    WORD selector;
    WORD at;
    v9x_u16 code;

    if (v9x_panel_read_edid(v9x_panel_edid, 0u) == 0u) {
        v9x_panel_note("no-edid");
        return;
    }
    selector = V9xRomSelector();
    if (selector == 0u) {
        v9x_panel_note("no-selector");
        return;
    }
    code = v9x_vbios_native_plan((const v9x_u8 *)MAKELP(selector, 0),
                                 V9X_PANEL_ROM_BYTES, v9x_panel_edid,
                                 listed != V9X_FALSE ?
                                     V9X_VBIOS_LISTED_NATIVE : 0u,
                                 &v9x_panel_patch);
    at = v9x_panel_text(v9x_panel_note_buf, 0u, v9x_panel_code_name(code));
    if (code == V9X_VBIOS_PANEL_PLANNED || code == V9X_VBIOS_PANEL_BLANK ||
        code == V9X_VBIOS_PANEL_ALREADY) {
        v9x_vbios_panel_format(&v9x_panel_patch, v9x_panel_record_buf);
        v9x_panel_note_buf[at++] = ' ';
        (void)v9x_panel_text(v9x_panel_note_buf, at, v9x_panel_record_buf);
    }
    v9x_panel_note(v9x_panel_note_buf);
    if (code == V9X_VBIOS_PANEL_ALREADY) {
        return;
    }
    if (code != V9X_VBIOS_PANEL_PLANNED && code != V9X_VBIOS_PANEL_BLANK) {
        v9x_panel_record(V9X_VBIOS_PATCH_KEY, 0);
        v9x_panel_record(V9X_VBIOS_HEADER_KEY, 0);
        v9x_panel_record(V9X_VBIOS_MODES_KEY, 0);
        return;
    }

    v9x_panel_record(V9X_VBIOS_PATCH_KEY, v9x_panel_record_buf);
    /* A slot headed with the size already needs no header; the mini-VDD
     * asks about the mode number only after one, and such a slot's modes
     * are ones the BIOS describes. */
    if (code == V9X_VBIOS_PANEL_BLANK) {
        v9x_vbios_panel_format_header(&v9x_panel_patch, v9x_panel_record_buf);
        v9x_panel_record(V9X_VBIOS_HEADER_KEY, v9x_panel_record_buf);
        v9x_vbios_format_mode(&v9x_panel_patch, v9x_panel_record_buf);
        v9x_panel_record(V9X_VBIOS_MODES_KEY, v9x_panel_record_buf);
    }
}

/*
 * Ivy Bridge and Haswell: a monitor whose own timing is past what the BIOS
 * will drive (velocity9x\vbios_panel.h, v9x_vbios_edid_plan; GitHub issue
 * 81). The BIOS's copy of that timing gets one the monitor also declares, and
 * a 1440x900 slot goes beside it when that is a smaller size. listed says the
 * BIOS offers the monitor's own size already; any other size past 1024x768
 * keeps the BIOS's timing too (v9x_panel_listed).
 *
 * The plan is remade at every Enable, so a monitor that does not need it
 * takes the records away again. With no EDID nothing is known about the
 * monitor and they stay: the first applies only over the old monitor's bytes.
 */
void V9X_LEAF_FAR v9x_intel_plan_monitor(unsigned short device_id,
                                         v9x_u16 listed)
{
    const v9x_u8 *rom;
    WORD selector;
    WORD have_ext;
    WORD at;
    v9x_u16 code;

    /* Sandy Bridge (01xxh below 0150h) shares the caller's path. */
    if (device_id < V9X_PANEL_DEVICE_IVB_FIRST) {
        if (device_id >= V9X_PANEL_DEVICE_SNB_FIRST) {
            v9x_panel_plan_native(listed);
        }
        return;
    }
    if (v9x_panel_read_edid(v9x_panel_edid, 0u) == 0u) {
        return;
    }
    selector = V9xRomSelector();
    if (selector == 0u) {
        return;
    }
    rom = (const v9x_u8 *)MAKELP(selector, 0);
    have_ext = v9x_panel_read_edid(v9x_panel_ext, V9X_PANEL_EXT_CHUNK);

    code = v9x_vbios_edid_plan(rom, V9X_PANEL_ROM_BYTES, v9x_panel_edid,
                               have_ext != 0u ? v9x_panel_ext : 0,
                               (v9x_u16)(v9x_panel_listed() |
                                         (listed != V9X_FALSE ?
                                          V9X_VBIOS_LISTED_NATIVE : 0u)),
                               &v9x_panel_patch);
    at = v9x_panel_text(v9x_panel_note_buf, 0u, v9x_panel_code_name(code));
    if (code == V9X_VBIOS_PANEL_PLANNED || code == V9X_VBIOS_PANEL_ALREADY) {
        v9x_vbios_panel_format(&v9x_panel_patch, v9x_panel_record_buf);
        v9x_panel_note_buf[at++] = ' ';
        (void)v9x_panel_text(v9x_panel_note_buf, at, v9x_panel_record_buf);
    }
    WritePrivateProfileString(V9X_PANEL_HW_SECTION, V9X_PANEL_HW_EDID_KEY,
                              v9x_panel_note_buf, V9X_DIAG_HW_INI);
    if (code == V9X_VBIOS_PANEL_PLANNED) {
        v9x_panel_record(V9X_VBIOS_EDID_KEY, v9x_panel_record_buf);
        v9x_panel_record(V9X_VBIOS_EDID_RULE_KEY, "1");
    } else if (code != V9X_VBIOS_PANEL_ALREADY) {
        v9x_panel_record(V9X_VBIOS_EDID_KEY, 0);
        v9x_panel_record(V9X_VBIOS_EDID_RULE_KEY, 0);
    }

    if ((code != V9X_VBIOS_PANEL_PLANNED &&
         code != V9X_VBIOS_PANEL_ALREADY) ||
        v9x_panel_patch.width <= V9X_VBIOS_EXTRA_WIDTH ||
        v9x_panel_patch.height < V9X_VBIOS_EXTRA_HEIGHT) {
        v9x_panel_record(V9X_VBIOS_PATCH_KEY, 0);
        v9x_panel_record(V9X_VBIOS_HEADER_KEY, 0);
        v9x_panel_record(V9X_VBIOS_MODES_KEY, 0);
        return;
    }

    code = v9x_vbios_extra_plan(rom, V9X_PANEL_ROM_BYTES, &v9x_panel_patch);
    v9x_panel_note(v9x_panel_code_name(code));
    if (code == V9X_VBIOS_PANEL_BLANK) {
        v9x_vbios_panel_format(&v9x_panel_patch, v9x_panel_record_buf);
        v9x_panel_record(V9X_VBIOS_PATCH_KEY, v9x_panel_record_buf);
        v9x_vbios_panel_format_header(&v9x_panel_patch, v9x_panel_record_buf);
        v9x_panel_record(V9X_VBIOS_HEADER_KEY, v9x_panel_record_buf);
        v9x_vbios_format_mode(&v9x_panel_patch, v9x_panel_record_buf);
        v9x_panel_record(V9X_VBIOS_MODES_KEY, v9x_panel_record_buf);
    }
}

/*
 * Nonzero when the stored descriptor record is the one that put this start's
 * timing in the slot: the plan would change nothing, and the record names the
 * same place and the same new bytes. Its old bytes are the BIOS's own, which
 * the next start holds again, so writing the plan over it would have the
 * mini-VDD refuse it. Uses the note's buffer, already written out.
 */
static WORD v9x_panel_record_stands(void)
{
    WORD index;

    for (index = 0u; index < (WORD)V9X_VBIOS_DTD_BYTES; ++index) {
        if (v9x_panel_patch.old_bytes[index] !=
            v9x_panel_patch.new_bytes[index]) {
            return 0u;
        }
    }
    if (GetPrivateProfileString(V9X_VBIOS_PATCH_SECTION, V9X_VBIOS_PATCH_KEY,
                                "", v9x_panel_note_buf,
                                sizeof(v9x_panel_note_buf),
                                V9X_PANEL_SYSTEM_INI) !=
        (int)(V9X_VBIOS_PATCH_TEXT_BYTES - 1u)) {
        return 0u;
    }
    for (index = 0u; index < (WORD)V9X_VBIOS_PATCH_TEXT_BYTES; ++index) {
        if (index >= V9X_PANEL_RECORD_OLD && index < V9X_PANEL_RECORD_NEW) {
            continue;
        }
        if (v9x_panel_note_buf[index] != v9x_panel_record_buf[index]) {
            return 0u;
        }
    }
    return 1u;
}

void V9X_LEAF_FAR v9x_intel_plan_panel(unsigned short device_id)
{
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
    if (v9x_panel_read_edid(v9x_panel_edid, 0u) != 0u) {
        code = v9x_vbios_panel_plan(rom, V9X_PANEL_ROM_BYTES, v9x_panel_edid,
                                    &v9x_panel_patch);
    }
    if (code == V9X_VBIOS_PANEL_NO_EDID) {
        code = v9x_vbios_panel_plan_vbt(rom, V9X_PANEL_ROM_BYTES,
                                        &v9x_panel_patch);
        v9x_panel_note_buf[at++] = 'v';
        v9x_panel_note_buf[at++] = 'b';
        v9x_panel_note_buf[at++] = 't';
        v9x_panel_note_buf[at++] = ' ';
    }

    /* The code's name, then the record when there is one: what was planned,
     * or, for "already", what the mini-VDD wrote at this boot. */
    name = code < (v9x_u16)(sizeof(v9x_panel_codes) /
                            sizeof(v9x_panel_codes[0])) ?
           v9x_panel_codes[code] : v9x_panel_codes[0];
    while (*name != '\0') {
        v9x_panel_note_buf[at++] = *name++;
    }
    if (code == V9X_VBIOS_PANEL_PLANNED || code == V9X_VBIOS_PANEL_ALREADY ||
        code == V9X_VBIOS_PANEL_BLANK) {
        WORD index = 0u;

        v9x_vbios_panel_format(&v9x_panel_patch, v9x_panel_record_buf);
        v9x_panel_note_buf[at++] = ' ';
        while (v9x_panel_record_buf[index] != '\0') {
            v9x_panel_note_buf[at++] = v9x_panel_record_buf[index++];
        }
    }
    if (v9x_panel_patch.header_offset != 0u) {
        WORD index = 0u;

        v9x_vbios_panel_format_header(&v9x_panel_patch, v9x_panel_header_buf);
        v9x_panel_note_buf[at++] = ' ';
        while (v9x_panel_header_buf[index] != '\0') {
            v9x_panel_note_buf[at++] = v9x_panel_header_buf[index++];
        }
    }
    v9x_panel_note_buf[at] = '\0';
    v9x_panel_note(v9x_panel_note_buf);

    /* Only a new plan is stored. "Already" leaves the records that produced
     * it in place, and a refusal leaves any earlier record to the mini-VDD's
     * own check of the bytes it would replace. A blank slot and one hidden
     * from the panel take both records; the mini-VDD writes the header only
     * after the descriptor went in or was there already. */
    if ((code == V9X_VBIOS_PANEL_PLANNED || code == V9X_VBIOS_PANEL_BLANK) &&
        v9x_panel_record_stands() == 0u) {
        WritePrivateProfileString(V9X_VBIOS_PATCH_SECTION,
                                  V9X_VBIOS_PATCH_KEY, v9x_panel_record_buf,
                                  V9X_PANEL_SYSTEM_INI);
    }
    if (v9x_panel_patch.header_offset != 0u) {
        WritePrivateProfileString(V9X_VBIOS_PATCH_SECTION,
                                  V9X_VBIOS_HEADER_KEY, v9x_panel_header_buf,
                                  V9X_PANEL_SYSTEM_INI);
    }
}
