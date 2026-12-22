/*
 * Haswell's register window for the 16-bit driver
 * (velocity9x\intel_hsw_mmio16.h): the accessors the panel-controls
 * backend (src\chipsets\intel\hsw\hsw_panel.c) is written against, the
 * memory-clock read, and the intel-gma family's panel_controls hook.
 *
 * An OS boundary (scripts\check-tree.ps1): it allocates its own selector
 * with the Win16 kernel, so it never changes a selector another client of
 * the engine holds. The mini-VDD has already mapped the 2 MiB window at
 * HSW_ENGINE_OPEN; the selector looks at it through a 1 MiB view, moved
 * when an offset falls in the other half (the MCHBAR mirror is at
 * 140000h), because a byte-granular limit stops at 1 MiB.
 *
 * Every transfer is one 32-bit move, as the hardware requires, including
 * from this 16-bit code: the two inline helpers below.
 */
#include <windows.h>

#include "velocity9x/intel_hsw.h"
#include "velocity9x/intel_gma.h"
#include "velocity9x/intel_gm45_panel.h"
#include "velocity9x/intel_hsw_mmio16.h"
#include "velocity9x/intel_hsw_panel.h"
#include "velocity9x/panel_controls.h"

/* The mobile HD 4600, the one row the panel backend was written and run
 * on (sdz's Dell Precision M4800, GitHub PR 51). */
#define V9X_HSW_MMIO16_PANEL_DEVICE 0x0416u
#define V9X_HSW_MMIO16_VIEW_LIMIT 0x000ffffful
#define V9X_HSW_MMIO16_VIEW_MASK 0xfff00000ul

extern DWORD FAR PASCAL V9xPciReadIgdSubsystem(void);
extern WORD FAR PASCAL V9xMiniI9xxEngineMap(DWORD FAR *bar0, DWORD FAR *bar3);

static unsigned long v9x_hsw_mmio16_linear;
static unsigned long v9x_hsw_mmio16_view;
static WORD v9x_hsw_mmio16_selector;

/* EAX = ES:[EBX], for a 32-bit offset in DX:AX. */
static DWORD v9x_hsw_mmio16_load(WORD selector, DWORD offset);
#pragma aux v9x_hsw_mmio16_load = \
    ".386" \
    "push es" \
    "mov es,cx" \
    "mov bx,dx" \
    "shl ebx,16" \
    "mov bx,ax" \
    "mov eax,es:[ebx]" \
    "mov edx,eax" \
    "shr edx,16" \
    "pop es" \
    parm [cx] [dx ax] \
    value [dx ax] \
    modify exact [bx];

/* ES:[EBX] = SI:DI, for a 32-bit offset in DX:AX. */
static void v9x_hsw_mmio16_store(WORD selector, DWORD offset, WORD high,
                                 WORD low);
#pragma aux v9x_hsw_mmio16_store = \
    ".386" \
    "push es" \
    "mov es,cx" \
    "mov bx,dx" \
    "shl ebx,16" \
    "mov bx,ax" \
    "mov ax,si" \
    "shl eax,16" \
    "mov ax,di" \
    "mov es:[ebx],eax" \
    "pop es" \
    parm [cx] [dx ax] [si] [di] \
    modify exact [ax bx];

void V9X_LEAF_FAR v9x_intel_hsw_mmio16_bind(unsigned long linear)
{
    v9x_hsw_mmio16_linear = linear;
    v9x_hsw_mmio16_view = 0xfffffffful;
}

/* Point the selector at the 1 MiB view holding OFFSET. Returns V9X_FALSE
 * while unbound or when the kernel refuses the selector. */
static unsigned short v9x_hsw_mmio16_reach(unsigned long offset)
{
    unsigned long view = offset & V9X_HSW_MMIO16_VIEW_MASK;
    unsigned long base;

    if (v9x_hsw_mmio16_linear == 0ul) {
        return V9X_FALSE;
    }
    if (v9x_hsw_mmio16_selector == 0u) {
        v9x_hsw_mmio16_selector =
            AllocSelector(SELECTOROF((LPSTR)&v9x_hsw_mmio16_selector));
        if (v9x_hsw_mmio16_selector == 0u) {
            return V9X_FALSE;
        }
        v9x_hsw_mmio16_view = 0xfffffffful;
    }
    if (view == v9x_hsw_mmio16_view) {
        return V9X_TRUE;
    }

    base = v9x_hsw_mmio16_linear + view;
    SetSelectorBase(v9x_hsw_mmio16_selector, base);
    SetSelectorLimit(v9x_hsw_mmio16_selector, V9X_HSW_MMIO16_VIEW_LIMIT);
    if (GetSelectorBase(v9x_hsw_mmio16_selector) != base ||
        GetSelectorLimit(v9x_hsw_mmio16_selector) != V9X_HSW_MMIO16_VIEW_LIMIT) {
        v9x_hsw_mmio16_view = 0xfffffffful;
        return V9X_FALSE;
    }
    v9x_hsw_mmio16_view = view;
    return V9X_TRUE;
}

/*
 * The backend's accessors. hsw_panel.c reads and writes only after its
 * hook below has checked the window is reachable, and every offset it uses
 * is in the first view; an unreachable offset reads as all ones, which
 * fails each of its enable checks, and drops a write.
 */
v9x_u32 v9x_intel_hsw_panel_read(v9x_u32 offset)
{
    if (!v9x_hsw_mmio16_reach(offset)) {
        return 0xfffffffful;
    }
    return v9x_hsw_mmio16_load(v9x_hsw_mmio16_selector,
                               offset & V9X_HSW_MMIO16_VIEW_LIMIT);
}

void v9x_intel_hsw_panel_write(v9x_u32 offset, v9x_u32 value)
{
    if (!v9x_hsw_mmio16_reach(offset)) {
        return;
    }
    v9x_hsw_mmio16_store(v9x_hsw_mmio16_selector,
                         offset & V9X_HSW_MMIO16_VIEW_LIMIT,
                         (WORD)(value >> 16), (WORD)value);
}

v9x_u32 v9x_intel_hsw_panel_subsystem(void)
{
    return V9xPciReadIgdSubsystem();
}

unsigned short V9X_LEAF_FAR v9x_intel_hsw_mmio16_mc_bios(unsigned long *request,
                                                         unsigned long *data)
{
    *request = 0ul;
    *data = 0ul;
    if (!v9x_hsw_mmio16_reach(V9X_INTEL_HSW_MC_BIOS_REQ)) {
        return V9X_FALSE;
    }
    *request = v9x_intel_hsw_panel_read(V9X_INTEL_HSW_MC_BIOS_REQ);
    *data = v9x_intel_hsw_panel_read(V9X_INTEL_HSW_MC_BIOS_DATA);
    return V9X_TRUE;
}

unsigned short V9X_LEAF_FAR v9x_intel_panel_controls(
    const V9X_HW16_DEVICE *device, unsigned short operation,
    const unsigned char *profile, struct v9x_panel_readings *readings)
{
    unsigned short caps;

    if (device != 0 && device->device_id == V9X_PCI_DEVICE_GMA4500MHD_GM45) {
        DWORD bar0;
        DWORD bar3;

        /* The family's one panel hook picks the chip's backend: the GM45's
         * registers through the same window, bound to the i9xx register
         * BAR the mini-VDD already mapped (V9xMiniI9xxEngineMap only
         * reports it; it opens no ring). */
        if (!V9xMiniI9xxEngineMap(&bar0, &bar3) || !bar0) {
            return 0u;
        }
        v9x_intel_hsw_mmio16_bind(bar0);
        if (!v9x_hsw_mmio16_reach(0ul)) {
            return 0u;
        }
        return v9x_gm45_panel(operation, profile, readings);
    }
    if (device == 0 || device->device_id != V9X_HSW_MMIO16_PANEL_DEVICE) {
        return 0u;
    }
    if (!v9x_hsw_mmio16_reach(0ul)) {
        return 0u;
    }

    if (operation == V9X_PANEL_OP_RELEASE) {
        v9x_intel_hsw_panel_restore();
        return 0u;
    }
    if (operation == V9X_PANEL_OP_READBACK) {
        if (readings == 0) {
            return 0u;
        }
        v9x_intel_hsw_panel_readings(readings);
        return readings->status;
    }
    if (operation == V9X_PANEL_OP_APPLY) {
        v9x_intel_hsw_panel_restore();
        caps = v9x_intel_hsw_panel_controls(profile);
        return (unsigned short)(V9X_PANEL_SIGNATURE | caps);
    }
    if (operation == V9X_PANEL_OP_QUERY) {
        caps = v9x_intel_hsw_panel_controls(0);
        return (unsigned short)(V9X_PANEL_SIGNATURE | caps);
    }
    return 0u;
}
