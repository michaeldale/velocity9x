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

/* DISPI's offset registers are 16 bits. */
#define V9X_VM_DISPI_OFFSET_MAX 0xfffful

v9x_u16 v9x_vm_dispi_start(v9x_u32 byte_offset, v9x_u32 pitch,
                           v9x_u32 bytes_per_pixel, v9x_u16 *x,
                           v9x_u16 *y)
{
    v9x_u32 row;
    v9x_u32 column;

    if (pitch == 0ul || bytes_per_pixel == 0ul) {
        return 0u;
    }
    row = byte_offset / pitch;
    column = byte_offset % pitch;
    /* QEMU scans from Y_OFFSET * line + X_OFFSET * bytes a pixel (its
     * vga.c, recalled; Phase 0's /pan measured the Y half), so a part
     * pixel has no register value. */
    if ((column % bytes_per_pixel) != 0ul || row > V9X_VM_DISPI_OFFSET_MAX) {
        return 0u;
    }
    *x = (v9x_u16)(column / bytes_per_pixel);
    *y = (v9x_u16)row;
    return 1u;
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

/* The four basic FIFO registers every FIFO has (svga_reg.h block 1). */
#define V9X_VM_FIFO_BASIC_REGS 4ul

v9x_u16 v9x_vm_fifo_layout(v9x_u32 caps, v9x_u32 mem_regs,
                           v9x_u32 mem_bytes, v9x_u32 *min, v9x_u32 *max)
{
    v9x_u32 low = V9X_VM_FIFO_BASIC_REGS;
    v9x_u32 high;

    /* Without the extended FIFO, MEM_REGS is not defined (svga_reg.h: the
     * registers past the basic four "exist if the SVGA caps register
     * includes SVGA_CAP_EXTENDED_FIFO"). VMware 26 reports 291. A count
     * that leaves no room in the mapping is refused before it is
     * multiplied, so it cannot wrap. */
    if ((caps & V9X_SVGA_CAP_EXTENDED_FIFO) != 0ul) {
        if (mem_regs > V9X_VM_FIFO_MAP_BYTES / 4ul) {
            return 0u;
        }
        if (mem_regs > low) {
            low = mem_regs;
        }
    }
    low *= 4ul;
    low = (low + V9X_VM_FIFO_PAGE_BYTES - 1ul) &
          ~(V9X_VM_FIFO_PAGE_BYTES - 1ul);

    high = mem_bytes < V9X_VM_FIFO_MAP_BYTES ? mem_bytes
                                             : V9X_VM_FIFO_MAP_BYTES;
    /* MAX is where the data ends, so it is a whole doublewords too. */
    high &= ~3ul;
    if (high < low || high - low < V9X_VM_FIFO_MIN_DATA_BYTES) {
        return 0u;
    }
    *min = low;
    *max = high;
    return 1u;
}

v9x_u32 v9x_vm_fifo_advance(v9x_u32 offset, v9x_u32 min, v9x_u32 max)
{
    offset += 4ul;
    return offset >= max ? min : offset;
}

v9x_u32 v9x_vm_fifo_room(v9x_u32 next_cmd, v9x_u32 stop, v9x_u32 min,
                         v9x_u32 max)
{
    v9x_u32 used;

    /* Bytes queued and not yet read, around the ring. */
    if (next_cmd >= stop) {
        used = next_cmd - stop;
    } else {
        used = (max - stop) + (next_cmd - min);
    }
    /* One doubleword stays free: NEXT_CMD == STOP means empty to the host,
     * so the guest may never advance onto STOP. */
    return (max - min) - used - 4ul;
}

v9x_u16 v9x_vm_cursor_check(v9x_u16 width, v9x_u16 height,
                            v9x_u16 width_bytes, v9x_u16 planes,
                            v9x_u16 bits_pixel, v9x_u16 mode_bpp)
{
    /* svga_reg.h, SVGAFifoCmdDefineCursor: each mask depth "must be 1 or
     * equal to BITS_PER_PIXEL". A DIB Engine driver is handed colour
     * cursors with the XOR mask at the screen's depth. */
    if (planes != 1u) {
        return 0u;
    }
    if (bits_pixel != 1u &&
        (bits_pixel != mode_bpp ||
         (mode_bpp != 8u && mode_bpp != 16u && mode_bpp != 32u))) {
        return 0u;
    }
    if (width == 0u || height == 0u || width > V9X_VM_CURSOR_MAX_SIZE ||
        height > V9X_VM_CURSOR_MAX_SIZE) {
        return 0u;
    }
    if ((v9x_u32)width_bytes * 8ul < (v9x_u32)width ||
        (v9x_u32)width_bytes * (v9x_u32)height >
            (v9x_u32)V9X_VM_CURSOR_AND_BYTES ||
        (v9x_u32)v9x_vm_cursor_xor_row_bytes(width, width_bytes,
                                             bits_pixel) *
                (v9x_u32)height >
            (v9x_u32)V9X_VM_CURSOR_XOR_BYTES) {
        return 0u;
    }
    return 1u;
}

v9x_u16 v9x_vm_cursor_row_words(v9x_u16 width, v9x_u16 depth)
{
    return (v9x_u16)(((v9x_u32)width * (v9x_u32)depth + 31ul) / 32ul);
}

v9x_u16 v9x_vm_cursor_xor_row_bytes(v9x_u16 width, v9x_u16 width_bytes,
                                    v9x_u16 bits_pixel)
{
    if (bits_pixel == 1u) {
        return width_bytes;
    }
    return (v9x_u16)((((v9x_u32)width * (v9x_u32)bits_pixel / 8ul) + 1ul) &
                     ~1ul);
}

v9x_u32 v9x_vm_cursor_mask_word(const v9x_u8 *mask, v9x_u16 width_bytes,
                                v9x_u16 row, v9x_u16 word)
{
    const v9x_u8 *start = mask + (v9x_u32)row * (v9x_u32)width_bytes;
    v9x_u16 first = (v9x_u16)(word * 4u);
    v9x_u32 value = 0ul;
    v9x_u16 at;

    /* svga_reg.h gives the mask rows as 32-bit-padded scan lines. The
     * bytes go over in memory order, as a frame buffer holds them: pixels
     * of 8 bits and more are then the screen's own, and a 1-bit row keeps
     * Windows' bit order (top bit leftmost), which is taken to be the
     * host's. Recalled, not read from a spec: the measurement checks it. */
    for (at = 0u; at < 4u; ++at) {
        if (first + at < width_bytes) {
            value |= (v9x_u32)start[first + at] << (8u * at);
        }
    }
    return value;
}

v9x_u32 v9x_vm_pool_bytes(v9x_u32 pages)
{
    /* A quarter of the pages, or an eighth on a smaller machine: 3DMark03
     * lost its sky in one of two runs at an eighth of 512 MiB. Compared in
     * pages, so a machine of 4 GiB does not overflow. Windows counts a
     * little less than the machine has - 130,788 of 512 MiB's 131,072 - so
     * the count goes up to a whole 16 MiB first; every guest given a power
     * of two would otherwise get half. */
    v9x_u32 whole_pages =
        (pages / V9X_VM_POOL_ROUND_PAGES +
         (pages % V9X_VM_POOL_ROUND_PAGES != 0ul ? 1ul : 0ul)) *
        V9X_VM_POOL_ROUND_PAGES;
    v9x_u32 share_pages =
        whole_pages / (whole_pages >= V9X_VM_POOL_QUARTER_PAGES ? 4ul : 8ul);
    v9x_u32 bytes = V9X_VM_POOL_BYTES_MAX;

    while (bytes >= V9X_VM_POOL_BYTES_MIN) {
        if (bytes / V9X_VM_FIFO_PAGE_BYTES <= share_pages) {
            return bytes;
        }
        bytes /= 2ul;
    }
    return 0ul;
}

v9x_u32 v9x_vm_pool_smaller(v9x_u32 bytes)
{
    /* A power of two gives way to three quarters of itself, and that to the
     * next power of two: a quarter or a third less at a time. */
    bytes = (bytes & (bytes - 1ul)) == 0ul ? bytes / 4ul * 3ul
                                           : bytes / 3ul * 2ul;
    return bytes >= V9X_VM_POOL_BYTES_MIN ? bytes : 0ul;
}

v9x_u32 v9x_vm_heap_bytes(v9x_u32 bytes)
{
    return bytes >= V9X_VM_HEAP_POOL_MIN ? bytes / 8ul * 3ul : 0ul;
}

v9x_u32 v9x_vm_cursor_define_bytes(v9x_u16 width, v9x_u16 height,
                                   v9x_u16 xor_depth)
{
    return (V9X_SVGA_DEFINE_CURSOR_WORDS +
            ((v9x_u32)v9x_vm_cursor_row_words(width, 1u) +
             (v9x_u32)v9x_vm_cursor_row_words(width, xor_depth)) *
                (v9x_u32)height) * 4ul;
}
