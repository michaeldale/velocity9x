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

    /* SVGA3D's RAM: a quarter of a machine of 256 MiB or more, an eighth of
     * a smaller one, 8 to 128 MiB. The test guest has 512 MiB, of which
     * Windows counts 130,788 pages. */
    CHECK(v9x_vm_pool_bytes(0x20000ul) == 0x08000000ul);
    CHECK(v9x_vm_pool_bytes(130788ul) == 0x08000000ul);
    CHECK(v9x_vm_heap_bytes(0x08000000ul) == 0x03000000ul);
    CHECK(v9x_vm_heap_bytes(0x04000000ul) == 0x01800000ul);
    CHECK(v9x_vm_heap_bytes(0x02000000ul) == 0x00c00000ul);
    CHECK(v9x_vm_heap_bytes(0x01000000ul) == 0ul);
    CHECK(v9x_vm_pool_bytes(0x10000ul) == 0x04000000ul);
    CHECK(v9x_vm_pool_bytes(0xf000ul) == 0x01000000ul);
    CHECK(v9x_vm_pool_bytes(0x3ffful) == 0x00800000ul);
    CHECK(v9x_vm_pool_bytes(0x3000ul) == 0ul);
    CHECK(v9x_vm_pool_bytes(0ul) == 0ul);
    CHECK(v9x_vm_pool_bytes(0x00100000ul) == 0x08000000ul);
    /* 128, 96, 64, 48 and so on down to 8 MiB. */
    CHECK(v9x_vm_pool_smaller(0x08000000ul) == 0x06000000ul);
    CHECK(v9x_vm_pool_smaller(0x06000000ul) == 0x04000000ul);
    CHECK(v9x_vm_pool_smaller(0x04000000ul) == 0x03000000ul);
    CHECK(v9x_vm_pool_smaller(0x00c00000ul) == 0x00800000ul);
    CHECK(v9x_vm_pool_smaller(0x00800000ul) == 0ul);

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
        v9x_u16 x = 0x1234u;
        v9x_u16 y = 0x5678u;

        /* A flip target as DISPI's X and Y offsets: whole rows go to Y,
         * the rest to X in pixels. 1024x768x16 (pitch 2048), the second
         * page at 768 rows. */
        CHECK(v9x_vm_dispi_start(768ul * 2048ul, 2048ul, 2u, &x, &y) == 1u);
        CHECK(x == 0u && y == 768u);
        CHECK(v9x_vm_dispi_start(0ul, 2048ul, 2u, &x, &y) == 1u);
        CHECK(x == 0u && y == 0u);
        /* Mid-row, as a heap surface can start: 100 pixels in. */
        CHECK(v9x_vm_dispi_start(10ul * 5472ul + 400ul, 5472ul, 4u, &x,
                                 &y) == 1u);
        CHECK(x == 100u && y == 10u);
        /* 8 bpp, and the padded 1366 row (pitch 1368). */
        CHECK(v9x_vm_dispi_start(769ul * 1368ul + 5ul, 1368ul, 1u, &x,
                                 &y) == 1u);
        CHECK(x == 5u && y == 769u);
        /* Not a whole pixel, no pitch, no depth, or a row past what the
         * 16-bit register holds: refused, nothing written. */
        x = 0x1234u;
        y = 0x5678u;
        CHECK(v9x_vm_dispi_start(2048ul + 1ul, 2048ul, 2u, &x, &y) == 0u);
        CHECK(v9x_vm_dispi_start(2048ul, 0ul, 2u, &x, &y) == 0u);
        CHECK(v9x_vm_dispi_start(2048ul, 2048ul, 0u, &x, &y) == 0u);
        CHECK(v9x_vm_dispi_start(0x10000ul * 64ul, 64ul, 1u, &x, &y) == 0u);
        CHECK(x == 0x1234u && y == 0x5678u);
        CHECK(v9x_vm_dispi_start(0xfffful * 64ul, 64ul, 1u, &x, &y) == 1u);
        CHECK(y == 0xffffu);
    }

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

    /* Room: empty is the whole ring less one doubleword; queued bytes are
     * counted across the wrap; full is no room. */
    CHECK(v9x_vm_fifo_room(0x1000ul, 0x1000ul, 0x1000ul, 0x10000ul) ==
          0xeffcul);
    CHECK(v9x_vm_fifo_room(0x1100ul, 0x1000ul, 0x1000ul, 0x10000ul) ==
          0xeefcul);
    CHECK(v9x_vm_fifo_room(0x1010ul, 0xfff0ul, 0x1000ul, 0x10000ul) ==
          0xefdcul);
    CHECK(v9x_vm_fifo_room(0x1ffcul, 0x2000ul, 0x1000ul, 0x10000ul) == 0ul);
    CHECK(v9x_vm_fifo_room(0xfffcul, 0x1000ul, 0x1000ul, 0x10000ul) == 0ul);

    /* Cursor shapes, as GDI hands them to a DIB Engine driver: 32x32 with
     * a 1-bit AND mask (4 bytes a row) and the XOR mask at 1 bit or at the
     * mode's depth (VMware 26, boot 20: VmCursorShape=20202004). */
    CHECK(v9x_vm_cursor_check(32u, 32u, 4u, 1u, 1u, 16u) == 1u);
    CHECK(v9x_vm_cursor_check(32u, 32u, 4u, 1u, 32u, 32u) == 1u);
    CHECK(v9x_vm_cursor_check(32u, 32u, 4u, 1u, 16u, 16u) == 1u);
    CHECK(v9x_vm_cursor_check(32u, 32u, 4u, 1u, 8u, 8u) == 1u);
    CHECK(v9x_vm_cursor_check(16u, 16u, 2u, 1u, 1u, 8u) == 1u);
    /* A colour mask at another depth than the mode's, planar, empty,
     * oversized or short-rowed shapes are refused. */
    CHECK(v9x_vm_cursor_check(32u, 32u, 4u, 1u, 32u, 16u) == 0u);
    CHECK(v9x_vm_cursor_check(32u, 32u, 4u, 1u, 24u, 24u) == 0u);
    CHECK(v9x_vm_cursor_check(32u, 32u, 4u, 4u, 1u, 16u) == 0u);
    CHECK(v9x_vm_cursor_check(0u, 32u, 4u, 1u, 1u, 16u) == 0u);
    CHECK(v9x_vm_cursor_check(32u, 0u, 4u, 1u, 1u, 16u) == 0u);
    CHECK(v9x_vm_cursor_check(33u, 32u, 6u, 1u, 1u, 16u) == 0u);
    CHECK(v9x_vm_cursor_check(32u, 33u, 4u, 1u, 1u, 16u) == 0u);
    CHECK(v9x_vm_cursor_check(32u, 32u, 3u, 1u, 1u, 16u) == 0u);
    /* A padded AND row may be wider than needed, but not past the buffer
     * (256 bytes). */
    CHECK(v9x_vm_cursor_check(32u, 32u, 8u, 1u, 1u, 16u) == 1u);
    CHECK(v9x_vm_cursor_check(32u, 32u, 10u, 1u, 1u, 16u) == 0u);

    /* Doublewords a row at a depth. */
    CHECK(v9x_vm_cursor_row_words(1u, 1u) == 1u);
    CHECK(v9x_vm_cursor_row_words(32u, 1u) == 1u);
    CHECK(v9x_vm_cursor_row_words(33u, 1u) == 2u);
    CHECK(v9x_vm_cursor_row_words(32u, 8u) == 8u);
    CHECK(v9x_vm_cursor_row_words(32u, 16u) == 16u);
    CHECK(v9x_vm_cursor_row_words(32u, 32u) == 32u);
    CHECK(v9x_vm_cursor_row_words(3u, 16u) == 2u);

    /* The XOR mask's bytes a row: the AND row's at 1 bit, else the pixels'
     * bytes rounded to a word, as Win16 bitmaps are. */
    CHECK(v9x_vm_cursor_xor_row_bytes(32u, 4u, 1u) == 4u);
    CHECK(v9x_vm_cursor_xor_row_bytes(32u, 4u, 32u) == 128u);
    CHECK(v9x_vm_cursor_xor_row_bytes(32u, 4u, 16u) == 64u);
    CHECK(v9x_vm_cursor_xor_row_bytes(3u, 2u, 8u) == 4u);

    /* Eight words of header (command, id, hot spot, size, depths), the
     * AND mask, then the XOR mask at its depth. */
    CHECK(v9x_vm_cursor_define_bytes(32u, 32u, 1u) == 32ul + 128ul + 128ul);
    CHECK(v9x_vm_cursor_define_bytes(32u, 32u, 32u) ==
          32ul + 128ul + 4096ul);
    CHECK(v9x_vm_cursor_define_bytes(32u, 32u, 16u) ==
          32ul + 128ul + 2048ul);
    CHECK(v9x_vm_cursor_define_bytes(16u, 16u, 1u) == 32ul + 64ul + 64ul);

    {
        /* Rows of 2 bytes (a 16-pixel Win16 row) and of 6: bytes in memory
         * order, little-endian, zero past the row. */
        static const v9x_u8 narrow[4] = { 0x80u, 0x01u, 0xffu, 0x00u };
        static const v9x_u8 wide[12] = {
            0x11u, 0x22u, 0x33u, 0x44u, 0x55u, 0x66u,
            0xa1u, 0xa2u, 0xa3u, 0xa4u, 0xa5u, 0xa6u
        };

        CHECK(v9x_vm_cursor_mask_word(narrow, 2u, 0u, 0u) == 0x00000180ul);
        CHECK(v9x_vm_cursor_mask_word(narrow, 2u, 1u, 0u) == 0x000000fful);
        CHECK(v9x_vm_cursor_mask_word(wide, 6u, 0u, 0u) == 0x44332211ul);
        CHECK(v9x_vm_cursor_mask_word(wide, 6u, 0u, 1u) == 0x00006655ul);
        CHECK(v9x_vm_cursor_mask_word(wide, 6u, 1u, 0u) == 0xa4a3a2a1ul);
        CHECK(v9x_vm_cursor_mask_word(wide, 6u, 1u, 1u) == 0x0000a6a5ul);
    }

    return failures;
}
