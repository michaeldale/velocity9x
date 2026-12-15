/*
 * Flips on a virtual adapter's Bochs DISPI (docs\plans\vm-family.md,
 * Phase 3): the vm family on QEMU -vga std and -vga vmware.
 *
 * DISPI has no drawing engine and no start-address register of its own;
 * the X and Y offset registers place the visible screen in the virtual
 * one, which the vm family sets as wide as the mode's pitch and as tall as
 * video memory allows. A flip is a new offset pair, from
 * v9x_vm_dispi_start (vm_policy.c, host-tested). Measured on QEMU 11 in
 * Phase 0: Y_OFFSET moved the scanout
 * (docs\decisions\2026-12-14-vm-phase0-survey.md).
 *
 * The retrace is the VGA input status port's, which QEMU emulates, so
 * v9x_in_vblank keeps its VGA answer for this type.
 */
#include "ddhal_internal.h"
#include "velocity9x/vm.h"

int v9x_vm_scanout_active(void)
{
    if (v9x_hal == 0 ||
        (v9x_hal->engine.flags & V9X_DD_ENGINE_VALID) == 0ul ||
        v9x_hal->engine.engine_type != V9X_DD_ENGINE_TYPE_VM_DISPI) {
        return 0;
    }
    return (v9x_hal->engine.engine_caps & V9X_DD_ENGINE_CAP_FLIP) != 0ul;
}

int v9x_vm_set_display_start(DWORD byte_offset)
{
    v9x_u16 x;
    v9x_u16 y;

    /* A start the registers cannot express is declined, not rounded: see
     * v9x_vga_set_display_start. */
    if ((v9x_hal->fb.flags & V9X_DD_FB_VALID) == 0ul ||
        v9x_vm_dispi_start(byte_offset, v9x_hal->fb.pitch,
                           v9x_hal->fb.bits_per_pixel / 8ul, &x, &y) ==
            0u) {
        return 0;
    }
    v9x_outpw(V9X_DISPI_INDEX_PORT, V9X_DISPI_REG_X_OFFSET);
    v9x_outpw(V9X_DISPI_DATA_PORT, x);
    v9x_outpw(V9X_DISPI_INDEX_PORT, V9X_DISPI_REG_Y_OFFSET);
    v9x_outpw(V9X_DISPI_DATA_PORT, y);
    return 1;
}
