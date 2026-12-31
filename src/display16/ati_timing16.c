/*
 * A monitor's sizes the video BIOS does not offer: plan the AtomBIOS VESA
 * timing patches at Enable (route A of
 * docs\plans\display-native-modes-route-m-ati.md).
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
 * v9x_rv515_plan_timing is the desktop X1300's (7146), the one revision 1.1
 * table read against its hardware
 * (docs\decisions\2026-12-10-route-m-x1300-phase0.md). v9x_ati_plan_wide is
 * the Evergreen and GCN 1 cards', for a monitor past a single link
 * (docs\decisions\2026-12-30-route-m-hd7570-phase0.md); a BIOS without the
 * HD 7570's rule is refused by its bytes.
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
/* dce_fit16.c, in this segment too: the border of a mode the BIOS scales. */
const char * V9X_LEAF_FAR v9x_dce_fit_arm(const V9X_HW16_DEVICE *device,
                                          unsigned short armed);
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
#define V9X_TIMING_HW_LIMIT_KEY "VbiosTimingLimit"
/* What was done to the border: bios (left alone), set, fits, refused or
 * no-window. */
#define V9X_TIMING_HW_FIT_KEY "ImageFit"

static const char *const v9x_timing_codes[] = {
    "?", "planned", "already", "no-edid", "not-rom", "no-table", "no-slot",
    "split", "not-needed", "no-rule", "no-larger", "stale", "no-bridge"
};

/* PCI BIOS "read configuration word", bus 0, device 0, function 0: the host
 * bridge's vendor (register 0) or device (2). 0FFFFh on an error. An INT 1Ah,
 * as runtime.asm's reads are, and inline: _TEXT has no room for another
 * entry, and this segment may not call it near. */
WORD v9x_timing_bridge_word(WORD config_register);
#pragma aux v9x_timing_bridge_word = \
    "mov ax,0b109h" \
    "xor bx,bx" \
    "int 1ah" \
    "jnc got" \
    "mov cx,0ffffh" \
    "got:" \
    parm [di] \
    value [cx] \
    modify [ax bx cx dx];

/*
 * CPUID's family, the extended one added, on an AMD processor; 0 on any
 * other. Only the Evergreen and GCN plan asks, whose cards are PCI Express,
 * so the processor has CPUID. The 32-bit registers are kept whole: a Win16
 * caller's compiler does not know of their upper halves.
 */
WORD v9x_timing_amd_family(void);
#pragma aux v9x_timing_amd_family = \
    ".586" \
    "push eax" \
    "push ebx" \
    "push ecx" \
    "push edx" \
    "xor si,si" \
    "xor eax,eax" \
    "cpuid" \
    "cmp ebx,68747541h" \
    "jne done" \
    "cmp edx,69746e65h" \
    "jne done" \
    "cmp ecx,444d4163h" \
    "jne done" \
    "mov eax,1" \
    "cpuid" \
    "mov si,ax" \
    "shr si,8" \
    "and si,15" \
    "cmp si,15" \
    "jne done" \
    "shr eax,20" \
    "and ax,0ffh" \
    "add si,ax" \
    "done:" \
    "pop edx" \
    "pop ecx" \
    "pop ebx" \
    "pop eax" \
    value [si] \
    modify [si];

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

/* The plans' working storage, one set for both: a card runs one of them, and
 * DGROUP is shared with the rest of the driver. */
static v9x_u8 v9x_timing_edid[V9X_EDID_BLOCK_BYTES];
static v9x_u16 v9x_timing_modes[V9X_MODE_TABLE_MAX];
static struct v9x_atom_vesa_patch v9x_timing_patch;
static struct v9x_atom_vesa_patch v9x_timing_limit;
static char v9x_timing_record[V9X_ATOM_VESA_TEXT_BYTES];
static char v9x_timing_note_buf[V9X_ATOM_VESA_TEXT_BYTES + 16];

/* The EDID, the published modes and the ROM's selector, 0 when one is
 * missing, which V9XHW.INI then says. */
static WORD v9x_timing_gather(v9x_u16 *count)
{
    WORD selector;
    WORD index;

    *count = 0u;
    if (v9x_timing_read_edid(v9x_timing_edid) == 0u) {
        v9x_timing_note("no-edid-api");
        return 0u;
    }
    selector = V9xRomSelector();
    if (selector == 0u) {
        v9x_timing_note("no-selector");
        return 0u;
    }
    for (index = 0u; index < v9x_runtime_count &&
                     *count < V9X_MODE_TABLE_MAX; ++index) {
        if ((v9x_runtime_publication[index] & V9X_MODE_PUB_PUBLISHED) != 0u) {
            v9x_timing_modes[(*count)++] = v9x_runtime_modes[index].vbe_mode;
        }
    }
    return selector;
}

/* The code's name, then the record when there is one, to V9XHW.INI. */
static void v9x_timing_report(const char *key, v9x_u16 code,
                              const struct v9x_atom_vesa_patch *patch)
{
    WORD at = 0u;
    const char *name = code < (v9x_u16)(sizeof(v9x_timing_codes) /
                                        sizeof(v9x_timing_codes[0])) ?
                       v9x_timing_codes[code] : v9x_timing_codes[0];

    while (*name != '\0') {
        v9x_timing_note_buf[at++] = *name++;
    }
    if (code == V9X_ATOM_VESA_PLANNED || code == V9X_ATOM_VESA_ALREADY) {
        WORD copy = 0u;

        v9x_atom_vesa_format(patch, v9x_timing_record);
        v9x_timing_note_buf[at++] = ' ';
        while (v9x_timing_record[copy] != '\0') {
            v9x_timing_note_buf[at++] = v9x_timing_record[copy++];
        }
    }
    v9x_timing_note_buf[at] = '\0';
    WritePrivateProfileString(V9X_TIMING_HW_SECTION, key, v9x_timing_note_buf,
                              V9X_DIAG_HW_INI);
}

void V9X_LEAF_FAR v9x_rv515_plan_timing(void)
{
    WORD selector;
    v9x_u16 count;
    v9x_u16 code;

    selector = v9x_timing_gather(&count);
    if (selector == 0u) {
        return;
    }
    code = v9x_atom_vesa_plan((const v9x_u8 *)MAKELP(selector, 0),
                              V9X_TIMING_ROM_BYTES, v9x_timing_edid,
                              v9x_timing_modes, count, &v9x_timing_patch);
    v9x_timing_report(V9X_TIMING_HW_KEY, code, &v9x_timing_patch);

    /* Only a new plan is stored. "Already" leaves the record that produced
     * it, and a refusal leaves any earlier record to the mini-VDD's own
     * check of the bytes it would replace. */
    if (code == V9X_ATOM_VESA_PLANNED) {
        WritePrivateProfileString(V9X_TIMING_SECTION, V9X_ATOM_VESA_KEY,
                                  v9x_timing_record, V9X_TIMING_SYSTEM_INI);
    }
}

/* Store a new record, keep the one that is in force, remove any other: the
 * plan is remade at every Enable, so a monitor that does not need it takes
 * the records away. */
static void v9x_timing_keep(const char *key, v9x_u16 code)
{
    if (code == V9X_ATOM_VESA_ALREADY) {
        return;
    }
    WritePrivateProfileString(V9X_TIMING_SECTION, key,
                              code == V9X_ATOM_VESA_PLANNED ?
                              v9x_timing_record : 0,
                              V9X_TIMING_SYSTEM_INI);
}

void V9X_LEAF_FAR v9x_ati_plan_wide(const V9X_HW16_DEVICE *device)
{
    WORD selector;
    v9x_u16 count;
    v9x_u16 limit_code;
    v9x_u16 timing_code;
    v9x_u8 pam1 = v9x_atom_vesa_lock(v9x_timing_bridge_word(0u),
                                     v9x_timing_bridge_word(2u),
                                     v9x_timing_amd_family());

    /* Nothing is planned on a board whose shadow cannot be opened: the
     * mini-VDD refuses another maker's bridge or processor, but writes
     * whatever register an Intel bridge is given. */
    if (pam1 == 0u) {
        v9x_timing_report(V9X_TIMING_HW_LIMIT_KEY, V9X_ATOM_VESA_NO_BRIDGE,
                          &v9x_timing_limit);
        v9x_timing_keep(V9X_ATOM_VESA_LIMIT_KEY, V9X_ATOM_VESA_NO_BRIDGE);
        v9x_timing_keep(V9X_ATOM_VESA_DTD_KEY, V9X_ATOM_VESA_NO_BRIDGE);
        return;
    }
    selector = v9x_timing_gather(&count);
    if (selector == 0u) {
        return;
    }
    limit_code = v9x_atom_vesa_plan_wide((const v9x_u8 *)MAKELP(selector, 0),
                                         V9X_TIMING_ROM_BYTES,
                                         v9x_timing_edid, v9x_timing_modes,
                                         count, pam1, &v9x_timing_limit,
                                         &v9x_timing_patch, &timing_code);

    /* Each report leaves its record in the buffer that is then stored. */
    v9x_timing_report(V9X_TIMING_HW_KEY, timing_code, &v9x_timing_patch);
    if (timing_code != V9X_ATOM_VESA_NO_EDID) {
        v9x_timing_keep(V9X_ATOM_VESA_DTD_KEY, timing_code);
    }
    v9x_timing_report(V9X_TIMING_HW_LIMIT_KEY, limit_code, &v9x_timing_limit);
    /* With no EDID nothing is known about the monitor, and the records stay. */
    if (limit_code != V9X_ATOM_VESA_NO_EDID) {
        v9x_timing_keep(V9X_ATOM_VESA_LIMIT_KEY, limit_code);
    }

    /* A patched BIOS stretches the smaller sizes inside a border of its own:
     * from here on each mode keeps its shape. */
    WritePrivateProfileString(V9X_TIMING_HW_SECTION, V9X_TIMING_HW_FIT_KEY,
                              v9x_dce_fit_arm(device,
                                              limit_code ==
                                              V9X_ATOM_VESA_ALREADY ? 1u : 0u),
                              V9X_DIAG_HW_INI);
}
