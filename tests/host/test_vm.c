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

    {
        v9x_u32 min = 0xdeadul;
        v9x_u32 max = 0xbeeful;

        /* VMware 26: extended FIFO, 291 registers (1164 bytes, a page),
         * 256 KiB of FIFO used up to the 64 KiB mapping. */
        CHECK(v9x_vm_fifo_layout(0xfdffc3e2ul, 291ul, 0x40000ul, &min,
                                 &max) == 1u);
        CHECK(min == 0x1000ul);
        CHECK(max == 0x10000ul);
        /* QEMU 11 -vga vmware: caps E3h, no extended FIFO, 64 KiB. */
        CHECK(v9x_vm_fifo_layout(0xe3ul, 0ul, 0x10000ul, &min, &max) == 1u);
        CHECK(min == 0x1000ul);
        CHECK(max == 0x10000ul);
        /* MEM_REGS is ignored without the extended FIFO. */
        CHECK(v9x_vm_fifo_layout(0xe3ul, 5000ul, 0x10000ul, &min, &max) ==
              1u);
        CHECK(min == 0x1000ul);
        /* A register block past a page rounds up to the next. */
        CHECK(v9x_vm_fifo_layout(V9X_SVGA_CAP_EXTENDED_FIFO, 1025ul,
                                 0x10000ul, &min, &max) == 1u);
        CHECK(min == 0x2000ul);
        /* A small FIFO keeps its own end, whole doublewords. */
        CHECK(v9x_vm_fifo_layout(0ul, 0ul, 0x4002ul, &min, &max) == 1u);
        CHECK(max == 0x4000ul);
        /* Under 10K of data, refused, and nothing written. */
        min = 0x1234ul;
        max = 0x5678ul;
        CHECK(v9x_vm_fifo_layout(0ul, 0ul, 0x1000ul + 10236ul, &min,
                                 &max) == 0u);
        CHECK(min == 0x1234ul && max == 0x5678ul);
        CHECK(v9x_vm_fifo_layout(0ul, 0ul, 0x1000ul + 10240ul, &min,
                                 &max) == 1u);
        CHECK(v9x_vm_fifo_layout(0ul, 0ul, 0x800ul, &min, &max) == 0u);
        /* A register count that would not fit the mapping, or would wrap
         * when multiplied, is refused. */
        CHECK(v9x_vm_fifo_layout(V9X_SVGA_CAP_EXTENDED_FIFO, 0x4001ul,
                                 0x40000ul, &min, &max) == 0u);
        CHECK(v9x_vm_fifo_layout(V9X_SVGA_CAP_EXTENDED_FIFO, 0x40000001ul,
                                 0x40000ul, &min, &max) == 0u);
        CHECK(v9x_vm_fifo_layout(V9X_SVGA_CAP_EXTENDED_FIFO, 0x3c00ul,
                                 0x40000ul, &min, &max) == 0u);
    }

    /* The ring: the last doubleword before MAX wraps to MIN. */
    CHECK(v9x_vm_fifo_advance(0x1000ul, 0x1000ul, 0x10000ul) == 0x1004ul);
    CHECK(v9x_vm_fifo_advance(0xfffcul, 0x1000ul, 0x10000ul) == 0x1000ul);
    /* Full: one more would land on STOP, including across the wrap. */
    CHECK(v9x_vm_fifo_full(0x1000ul, 0x1000ul, 0x1000ul, 0x10000ul) == 0u);
    CHECK(v9x_vm_fifo_full(0x1ffcul, 0x2000ul, 0x1000ul, 0x10000ul) == 1u);
    CHECK(v9x_vm_fifo_full(0xfffcul, 0x1000ul, 0x1000ul, 0x10000ul) == 1u);
    CHECK(v9x_vm_fifo_full(0xfff8ul, 0x1000ul, 0x1000ul, 0x10000ul) == 0u);

    return failures;
}
