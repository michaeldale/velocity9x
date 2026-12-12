/* Mobile Haswell internal-panel controls. The display driver calls release
 * before a BIOS mode set so the VBIOS sees the same state it handed us. */
#include <windows.h>
#define V9X_PANEL_PARSE
#include "hsw_panel16.h"
#include "velocity9x/panel_settings.h"
#include "velocity9x/hsw_panel.h"

unsigned long v9x_panel_mmio;
extern DWORD FAR PASCAL V9xPanelSubsystem(void);
static WORD selector;

/* The engine has already mapped the 2 MiB GTTMMADR register window. Use a
 * private selector so another GDI client's engine selector is never changed.
 * Each MMIO transfer must be one dword, including in the 16-bit binary. */
static DWORD reg_read(WORD sel, DWORD addr);
#pragma aux reg_read = ".386"                                                                \
                       "push es"                                                             \
                       "mov es,cx"                                                           \
                       "mov bx,dx"                                                           \
                       "shl ebx,16"                                                          \
                       "mov bx,ax"                                                           \
                       "mov eax,es:[ebx]"                                                    \
                       "mov edx,eax"                                                         \
                       "shr edx,16"                                                          \
                       "pop es" parm[cx][dx ax] value[dx ax] modify exact[bx]
static void reg_write(WORD sel, DWORD addr, WORD high, WORD low);
#pragma aux reg_write = ".386"                                                               \
                        "push es"                                                            \
                        "mov es,cx"                                                          \
                        "mov bx,dx"                                                          \
                        "shl ebx,16"                                                         \
                        "mov bx,ax"                                                          \
                        "mov ax,si"                                                          \
                        "shl eax,16"                                                         \
                        "mov ax,di"                                                          \
                        "mov es:[ebx],eax"                                                   \
                        "pop es" parm[cx][dx ax][si][di] modify exact[ax bx]

v9x_u32 v9x_hsw_panel_read(v9x_u32 addr) { return reg_read(selector, addr); }

void v9x_hsw_panel_write(v9x_u32 addr, v9x_u32 value)
{
    reg_write(selector, addr, (WORD)(value >> 16), (WORD)value);
}

int v9x_hsw_panel_dell_pwm(void) { return V9xPanelSubsystem() == 0x05cc1028ul; }

static int map_panel(void)
{
    if (!v9x_panel_mmio)
        return 0;
    if (!selector)
        selector = AllocSelector(SELECTOROF((LPSTR)&selector));
    if (!selector)
        return 0;
    if (GetSelectorBase(selector) != v9x_panel_mmio ||
        GetSelectorLimit(selector) != 0xffffful) {
        SetSelectorBase(selector, v9x_panel_mmio);
        SetSelectorLimit(selector, 0xffffful);
    }
    return GetSelectorBase(selector) == v9x_panel_mmio &&
           GetSelectorLimit(selector) == 0xffffful;
}

void V9X_LEAF_FAR v9x_panel_readings(V9X_PANEL_READINGS *out)
{
    V9X_PANEL_READINGS empty = {0};
    *out = empty;
    if (map_panel())
        v9x_hsw_panel_readings(out);
}

void V9X_LEAF_FAR v9x_panel_release(void)
{
    if (selector && v9x_panel_mmio && GetSelectorBase(selector) == v9x_panel_mmio)
        v9x_hsw_panel_restore();
}

WORD V9X_LEAF_FAR v9x_panel_action(WORD operation)
{

    char text[48];
    BYTE p[PF_COUNT];
    int i;
    if (operation == V9X_PANEL_APPLY) {
        v9x_panel_release();
        GetPrivateProfileString(V9X_PANEL_SECTION, V9X_PANEL_KEY, "", text, sizeof(text),
                                V9X_PANEL_FILE);
        panel_decode(text, p);
        for (i = 0; i < PF_COUNT && !p[i]; i++) {
        }
        if (i == PF_COUNT)
            return V9X_PANEL_SIGNATURE;
    }
    if (!map_panel())
        return V9X_PANEL_SIGNATURE;
    return V9X_PANEL_SIGNATURE |
           v9x_hsw_panel_controls(operation == V9X_PANEL_APPLY ? p : NULL);
}
