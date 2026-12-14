/*
 * The vm family's policy (src\chipsets\vm\vm_policy.c) against what the
 * Phase 0 survey measured (docs\decisions\2026-12-14-vm-phase0-survey.md).
 */
#include <stdio.h>
#include "velocity9x/vm.h"

static unsigned int failures;
#define CHECK(e) do { if (!(e)) { ++failures; \
    printf("FAIL %s:%u: %s\n", __FILE__, (unsigned int)__LINE__, #e); \
} } while (0)

unsigned int v9x_run_vm_tests(void)
{
    failures = 0u;

    /* VMware 26: no DISPI (FFFFh), SVGA_ID_2. */
    CHECK(v9x_vm_choose_interface(0xffffu, 2u) == V9X_VM_IFACE_SVGA);
    /* QEMU 11 -vga vmware: both; DISPI is driven. */
    CHECK(v9x_vm_choose_interface(0xb0c5u, 2u) == V9X_VM_IFACE_DISPI);
    /* QEMU 11 -vga std: DISPI and no SVGA II port. */
    CHECK(v9x_vm_choose_interface(0xb0c5u, V9X_VM_SVGA_NONE) ==
          V9X_VM_IFACE_DISPI);
    /* Neither: nothing to drive. Version 0 alone is not driven. */
    CHECK(v9x_vm_choose_interface(0xffffu, V9X_VM_SVGA_NONE) ==
          V9X_VM_IFACE_NONE);
    CHECK(v9x_vm_choose_interface(0xffffu, 0u) == V9X_VM_IFACE_NONE);
    CHECK(v9x_vm_choose_interface(0xffffu, 1u) == V9X_VM_IFACE_SVGA);

    /* The Bochs ID range, and only it. */
    CHECK(v9x_vm_dispi_present(0xb0c0u));
    CHECK(v9x_vm_dispi_present(0xb0c5u));
    CHECK(!v9x_vm_dispi_present(0xb0c6u));
    CHECK(!v9x_vm_dispi_present(0xbfffu));
    CHECK(!v9x_vm_dispi_present(0x0000u));

    /* QEMU's 0100h 64 KiB units are 16 MiB; register 10 is B0C5's. */
    CHECK(v9x_vm_dispi_vram_bytes(0xb0c5u, 0x0100u) == 0x01000000ul);
    CHECK(v9x_vm_dispi_vram_bytes(0xb0c4u, 0x0100u) == 0ul);
    CHECK(v9x_vm_dispi_vram_bytes(0xffffu, 0x0100u) == 0ul);
    CHECK(v9x_vm_dispi_vram_bytes(0xb0c5u, 0u) == 0ul);

    /* XRES in multiples of 8: what QEMU took and refused (V9XVMS /xres). */
    CHECK(v9x_vm_dispi_scan_width(1360u) == 1360u);
    CHECK(v9x_vm_dispi_scan_width(1366u) == 1368u);
    CHECK(v9x_vm_dispi_scan_width(1367u) == 1368u);
    CHECK(v9x_vm_dispi_scan_width(1368u) == 1368u);
    CHECK(v9x_vm_dispi_scan_width(1920u) == 1920u);

    return failures;
}
