/*
 * The vm family's decisions, with no I/O: which register interface drives a
 * device, and what DISPI's memory register means. vm_hw16.c reads the
 * registers and applies the answers; tests\host\test_vm.c holds them to the
 * Phase 0 measurements (docs\decisions\2026-12-14-vm-phase0-survey.md).
 */
#include "velocity9x/vm.h"

#define V9X_VM_64K 0x10000ul

v9x_u16 v9x_vm_dispi_present(v9x_u16 dispi_id)
{
    return (v9x_u16)(dispi_id >= V9X_DISPI_ID_FIRST &&
                     dispi_id <= V9X_DISPI_ID_LAST);
}

v9x_u16 v9x_vm_choose_interface(v9x_u16 dispi_id, v9x_u16 svga_version)
{
    /* DISPI first: see vm.h for why QEMU's SVGA II is not driven yet. */
    if (v9x_vm_dispi_present(dispi_id)) {
        return V9X_VM_IFACE_DISPI;
    }

    /* SVGA_ID_0 has no capability register and no FB_START worth trusting
     * (svga_reg.h); nothing measured offers only version 0. */
    if (svga_version != V9X_VM_SVGA_NONE && svga_version >= 1u) {
        return V9X_VM_IFACE_SVGA;
    }
    return V9X_VM_IFACE_NONE;
}

v9x_u16 v9x_vm_dispi_scan_width(v9x_u16 width)
{
    /* QEMU 11's DISPI takes an XRES only in multiples of 8 (V9XVMS /xres,
     * 2026-12-15: 1360 and 1368 taken, 1364, 1366 and 1367 not). */
    return (v9x_u16)((width + 7u) & ~7u);
}

v9x_u32 v9x_vm_dispi_vram_bytes(v9x_u16 dispi_id, v9x_u16 count_64k)
{
    /* Register 10 exists from B0C5; an older ID's register 10 is not a
     * memory count. */
    if (dispi_id < V9X_DISPI_ID_VRAM || !v9x_vm_dispi_present(dispi_id)) {
        return 0ul;
    }
    return (v9x_u32)count_64k * V9X_VM_64K;
}
