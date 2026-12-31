/*
 * 1440x900 on the GT 630: plan the change to the video BIOS's mode table at
 * Enable (velocity9x\nv_vbios.h has what it changes and why).
 *
 * Reads the shadowed video BIOS and the EDID the mini-VDD collected, asks
 * v9x_nv_vbios_plan, and leaves five records in SYSTEM.INI for the mini-VDD
 * to apply at the next Device_Init. The outcome goes to V9XHW.INI as
 * VbiosMode=.
 *
 * LEAFCODE (leaf16.h): called far from nvidia_hw16.c's diagnostics hook. It
 * calls only far entries (runtime.asm, KERNEL) and nv_vbios.c, atom_vesa.c
 * and edid.c, which share the segment in this family, never a near function
 * in _TEXT.
 */
#define SetCursor V9xUserSetCursor
#include <windows.h>
#undef SetCursor

#include "velocity9x/diagpaths.h"
#include "velocity9x/edid.h"
#include "velocity9x/nv_vbios.h"

extern WORD FAR PASCAL V9xRomSelector(void);
extern WORD FAR PASCAL V9xMiniVbeEdidChunk(WORD index);
extern DWORD v9x_minivdd_edid0;
extern DWORD v9x_minivdd_edid1;
extern DWORD v9x_minivdd_edid2;
extern DWORD v9x_minivdd_edid3;

void V9X_LEAF_FAR v9x_nvidia_plan_mode(void);

/* A readable ROM window: the selector's limit. */
#define V9X_NVMODE_ROM_BYTES ((v9x_u16)0xFFFFu)

#define V9X_NVMODE_SYSTEM_INI "SYSTEM.INI"
#define V9X_NVMODE_SECTION "Velocity9x"
#define V9X_NVMODE_HW_SECTION "Velocity9xHardware"
#define V9X_NVMODE_HW_KEY "VbiosMode"

/* V9X_ATOM_VESA_'s codes, as ati_timing16.c names them. */
static const char *const v9x_nvmode_codes[] = {
    "?", "planned", "already", "no-edid", "not-rom", "no-table", "no-slot",
    "split", "not-needed", "no-rule", "no-larger", "stale", "no-bridge"
};

static const char *const v9x_nvmode_keys[] = {
    V9X_NV_VBIOS_PITCH8_KEY, V9X_NV_VBIOS_PITCH16_KEY,
    V9X_NV_VBIOS_PITCH32_KEY, V9X_NV_VBIOS_CRTC_KEY, V9X_NV_VBIOS_SIZE_KEY
};

/* The host bridge's vendor and device and the processor's family, as
 * ati_timing16.c reads them: see there. */
WORD v9x_nvmode_bridge_word(WORD config_register);
#pragma aux v9x_nvmode_bridge_word = \
    "mov ax,0b109h" \
    "xor bx,bx" \
    "int 1ah" \
    "jnc got" \
    "mov cx,0ffffh" \
    "got:" \
    parm [di] \
    value [cx] \
    modify [ax bx cx dx];

WORD v9x_nvmode_amd_family(void);
#pragma aux v9x_nvmode_amd_family = \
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

static v9x_u8 v9x_nvmode_edid[V9X_EDID_BLOCK_BYTES];
static struct v9x_atom_vesa_patch v9x_nvmode_parts[5];
static char v9x_nvmode_record[V9X_ATOM_VESA_TEXT_BYTES];

/* The EDID base block the mini-VDD collected, 16 bytes a call. */
static WORD v9x_nvmode_read_edid(void)
{
    WORD chunk;

    for (chunk = 0u; chunk < (WORD)(V9X_EDID_BLOCK_BYTES / 16u); ++chunk) {
        DWORD *slice = (DWORD *)&v9x_nvmode_edid[chunk * 16u];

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

/*
 * The plan is remade at every Enable, so a monitor that does not need it
 * takes the records away. With no EDID nothing is known about the monitor
 * and they stay, as they do once they are in force.
 */
void V9X_LEAF_FAR v9x_nvidia_plan_mode(void)
{
    v9x_u16 code = V9X_ATOM_VESA_NO_EDID;
    v9x_u8 lock;
    WORD selector;
    WORD part;

    lock = v9x_atom_vesa_lock(v9x_nvmode_bridge_word(0u),
                              v9x_nvmode_bridge_word(2u),
                              v9x_nvmode_amd_family());
    if (lock == 0u) {
        code = V9X_ATOM_VESA_NO_BRIDGE;
    } else if (v9x_nvmode_read_edid() != 0u) {
        selector = V9xRomSelector();
        code = V9X_ATOM_VESA_NOT_ROM;
        if (selector != 0u) {
            code = v9x_nv_vbios_plan((const v9x_u8 *)MAKELP(selector, 0),
                                     V9X_NVMODE_ROM_BYTES, v9x_nvmode_edid,
                                     lock, v9x_nvmode_parts);
        }
    }
    WritePrivateProfileString(V9X_NVMODE_HW_SECTION, V9X_NVMODE_HW_KEY,
                              v9x_nvmode_codes[code], V9X_DIAG_HW_INI);
    if (code == V9X_ATOM_VESA_ALREADY || code == V9X_ATOM_VESA_NO_EDID) {
        return;
    }
    for (part = 0u; part < V9X_NV_VBIOS_PARTS; ++part) {
        if (code == V9X_ATOM_VESA_PLANNED) {
            v9x_atom_vesa_format(&v9x_nvmode_parts[part], v9x_nvmode_record);
        }
        WritePrivateProfileString(V9X_NVMODE_SECTION, v9x_nvmode_keys[part],
                                  code == V9X_ATOM_VESA_PLANNED ?
                                      v9x_nvmode_record : 0,
                                  V9X_NVMODE_SYSTEM_INI);
    }
}
