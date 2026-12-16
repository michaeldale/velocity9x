/*
 * The vm family: virtual display adapters (docs\plans\vm-family.md).
 *
 * Two register interfaces, measured in
 * docs\decisions\2026-12-14-vm-phase0-survey.md:
 *
 *   - VMware SVGA II (15AD:0405, also QEMU -vga vmware and VirtualBox
 *     VMSVGA): an index/value port pair at the function's I/O BAR.
 *     Register numbers and bits are svga_reg.h's (Mesa, MIT, revision
 *     32552010d1e0).
 *   - Bochs DISPI (QEMU -vga std, QEMU -vga vmware, VirtualBox VBoxVGA):
 *     ports 01CEh/01CFh. Register numbers are QEMU's hw/display/vga.h.
 *
 * This header has no includes beyond the backend's and no I/O: the 16-bit
 * driver, the HAL and the host tests share it.
 */
#ifndef VELOCITY9X_VM_H
#define VELOCITY9X_VM_H

#include "velocity9x/backend.h"

#define V9X_PCI_VENDOR_VMWARE      ((v9x_u16)0x15adu)
#define V9X_PCI_DEVICE_SVGA2       ((v9x_u16)0x0405u)
/* QEMU -vga std (and Bochs); the vbe family's until 2026-12-15. */
#define V9X_PCI_VENDOR_QEMU_BOCHS  ((v9x_u16)0x1234u)
#define V9X_PCI_DEVICE_STDVGA      ((v9x_u16)0x1111u)

/* SVGA II: port offsets from the I/O BAR, and the registers used. */
#define V9X_SVGA_INDEX_PORT        0u
#define V9X_SVGA_VALUE_PORT        1u
#define V9X_SVGA_ID_MAGIC          0x900000ul
#define V9X_SVGA_ID(version)       ((V9X_SVGA_ID_MAGIC << 8) | (version))
#define V9X_SVGA_REG_ID            0ul
#define V9X_SVGA_REG_ENABLE        1ul
#define V9X_SVGA_REG_WIDTH         2ul
#define V9X_SVGA_REG_HEIGHT        3ul
#define V9X_SVGA_REG_BITS_PER_PIXEL 7ul
#define V9X_SVGA_REG_BYTES_PER_LINE 12ul
#define V9X_SVGA_REG_FB_START      13ul
#define V9X_SVGA_REG_FB_OFFSET     14ul
#define V9X_SVGA_REG_VRAM_SIZE     15ul
#define V9X_SVGA_REG_CAPABILITIES  17ul
#define V9X_SVGA_REG_MEM_START     18ul
#define V9X_SVGA_REG_MEM_SIZE      19ul
#define V9X_SVGA_REG_CONFIG_DONE   20ul
#define V9X_SVGA_REG_SYNC          21ul
#define V9X_SVGA_REG_BUSY          22ul
#define V9X_SVGA_REG_MEM_REGS      30ul
#define V9X_SVGA_REG_PITCHLOCK     32ul
#define V9X_SVGA_REG_TRACES        45ul
#define V9X_SVGA_ENABLE_ON         1ul
#define V9X_SVGA_CAP_RECT_COPY     0x00000002ul
#define V9X_SVGA_CAP_CURSOR        0x00000020ul
#define V9X_SVGA_CAP_EXTENDED_FIFO 0x00008000ul
#define V9X_SVGA_CAP_PITCHLOCK     0x00020000ul
#define V9X_SVGA_CAP_TRACES        0x00200000ul

/* The SVGA II command FIFO: register indices (32-bit words from the
 * FIFO's start) and the commands this family sends. */
#define V9X_SVGA_FIFO_MIN          0u
#define V9X_SVGA_FIFO_MAX          1u
#define V9X_SVGA_FIFO_NEXT_CMD     2u
#define V9X_SVGA_FIFO_STOP         3u
#define V9X_SVGA_FIFO_CAPABILITIES 4u
/* Cursor bypass 3 (valid with V9X_SVGA_FIFO_CAP_CURSOR_BYPASS_3): show,
 * position, and a count the guest increments after changing them. */
#define V9X_SVGA_FIFO_CURSOR_ON    9u
#define V9X_SVGA_FIFO_CURSOR_X     10u
#define V9X_SVGA_FIFO_CURSOR_Y     11u
#define V9X_SVGA_FIFO_CURSOR_COUNT 12u
#define V9X_SVGA_FIFO_CAP_CURSOR_BYPASS_3 0x00000010ul
#define V9X_SVGA_CURSOR_ON_HIDE    0ul
#define V9X_SVGA_CURSOR_ON_SHOW    1ul
#define V9X_SVGA_CMD_UPDATE        1ul
#define V9X_SVGA_CMD_RECT_COPY     3ul
/* SVGAFifoCmdDefineCursor: id (0), hot spot, size, the two mask depths,
 * then the AND mask's rows and the XOR mask's, each row padded to 32
 * bits. */
#define V9X_SVGA_CMD_DEFINE_CURSOR 19ul
#define V9X_SVGA_DEFINE_CURSOR_WORDS 8ul

/* The largest cursor this family hands the host, Windows' own 32 x 32,
 * and the most bytes each mask may take: a 1-bit AND mask with rows
 * padded up to 8 bytes, and an XOR mask at up to 32 bits a pixel. */
#define V9X_VM_CURSOR_MAX_SIZE     32u
#define V9X_VM_CURSOR_AND_BYTES    256u
#define V9X_VM_CURSOR_XOR_BYTES    4096u

/* The most of the FIFO this family uses: one 16-bit selector's worth, so
 * the 16-bit driver addresses it with a WORD offset. VMware 26 offers
 * 256 KiB and QEMU 64 KiB (Phase 0); the guest picks MAX, so less is
 * allowed. */
#define V9X_VM_FIFO_MAP_BYTES      0x00010000ul
/* svga_reg.h: "The distance from MIN to MAX must be at least 10K". */
#define V9X_VM_FIFO_MIN_DATA_BYTES 10240ul
/* MIN is rounded up to a page, as Linux's vmwgfx does (recalled, not
 * checked against a copy here): the register block then never shares a
 * page with command data. */
#define V9X_VM_FIFO_PAGE_BYTES     4096ul

/* SVGA3D (Phase 5): the guest RAM asked of the mini-VDD for the
 * guest-backed objects, at most and at least. A 1024x768x32 target with
 * its 32-bit Z is 6 MiB before any texture, so less than the least is not
 * worth starting 3D for. The most is the mini-VDD's
 * (V9XMINI_FN_VM_POOL). */
#define V9X_VM_POOL_BYTES_MAX      0x08000000ul
#define V9X_VM_POOL_BYTES_MIN      0x00800000ul
#define V9X_VM_HEAP_POOL_MIN       0x02000000ul
#define V9X_VM_POOL_ROUND_PAGES    4096ul
#define V9X_VM_POOL_QUARTER_PAGES  0x00010000ul   /* 256 MiB */

/* Bochs DISPI. */
#define V9X_DISPI_INDEX_PORT       0x01ceu
#define V9X_DISPI_DATA_PORT        0x01cfu
#define V9X_DISPI_REG_ID           0u
#define V9X_DISPI_REG_XRES         1u
#define V9X_DISPI_REG_YRES         2u
#define V9X_DISPI_REG_BPP          3u
#define V9X_DISPI_REG_ENABLE       4u
#define V9X_DISPI_REG_VIRT_WIDTH   6u
#define V9X_DISPI_REG_X_OFFSET     8u
#define V9X_DISPI_REG_Y_OFFSET     9u
#define V9X_DISPI_REG_VIDEO_MEMORY_64K 10u
#define V9X_DISPI_ENABLED          0x0001u
#define V9X_DISPI_LFB_ENABLED      0x0040u
#define V9X_DISPI_ID_FIRST         0xb0c0u
/* The highest ID QEMU 11 and VirtualBox take; B0C5 adds VIDEO_MEMORY_64K
 * as register 10, which this family reads for the memory size. */
#define V9X_DISPI_ID_LAST          0xb0c5u
#define V9X_DISPI_ID_VRAM          0xb0c5u

/* Which interface the family drives a device through. */
#define V9X_VM_IFACE_NONE          0u
#define V9X_VM_IFACE_DISPI         1u
#define V9X_VM_IFACE_SVGA          2u

/*
 * The interface for a device, from what the 16-bit probe read: the DISPI ID
 * register (FFFFh where nothing decodes it) and the SVGA II version the
 * device accepted (V9X_VM_SVGA_NONE where it has no SVGA II port or took
 * none).
 *
 * DISPI first, where it is present. QEMU's -vga vmware decodes both, and
 * its SVGA II reports screen changes to the host only through the FIFO,
 * which this family does not drive yet (plan Phase 2); its DISPI path is
 * the VGA core's, with the host's own dirty tracking. VMware decodes no
 * DISPI, so it takes SVGA II, where the host traces framebuffer writes
 * while no FIFO is configured.
 */
#define V9X_VM_SVGA_NONE           0xffffu
v9x_u16 v9x_vm_choose_interface(v9x_u16 dispi_id,
                                v9x_u16 svga_version);

/* A DISPI ID register value this family accepts as Bochs DISPI. */
v9x_u16 v9x_vm_dispi_present(v9x_u16 dispi_id);

/* The XRES DISPI is programmed with for a row WIDTH pixels wide: the next
 * multiple of 8, the only widths QEMU's DISPI takes. The row's pitch is
 * padded to match (vm_hw16.c), so the extra columns are never drawn. */
v9x_u16 v9x_vm_dispi_scan_width(v9x_u16 width);

/*
 * A display start at `byte_offset` from the frame buffer's start, as
 * DISPI's X_OFFSET and Y_OFFSET for a mode of `pitch` bytes a row and
 * `bytes_per_pixel`: whole rows in Y, the rest in X as pixels. 1 and both
 * set when they express it exactly; 0, with neither written, for an offset
 * that is not a whole pixel, a zero pitch or depth, or a row past 65535.
 * The HAL's flip (src\display32\engines\vm_scanout.c).
 */
v9x_u16 v9x_vm_dispi_start(v9x_u32 byte_offset, v9x_u32 pitch,
                           v9x_u32 bytes_per_pixel, v9x_u16 *x,
                           v9x_u16 *y);

/* Bytes of video memory DISPI reports, or 0 when the ID predates the
 * register (below B0C5) or the count is zero. */
v9x_u32 v9x_vm_dispi_vram_bytes(v9x_u16 dispi_id,
                                v9x_u16 count_64k);

/*
 * The FIFO's MIN and MAX, as byte offsets from its start, for an adapter
 * with capabilities `caps`, `mem_regs` FIFO registers (SVGA_REG_MEM_REGS)
 * and a FIFO of `mem_bytes` (SVGA_REG_MEM_SIZE). MIN leaves room for the
 * registers (four without SVGA_CAP_EXTENDED_FIFO), rounded up to a page;
 * MAX is the FIFO's end or V9X_VM_FIFO_MAP_BYTES, whichever is less.
 * Returns 1 and sets both, or 0 when the data area would be under the
 * 10K svga_reg.h requires.
 */
v9x_u16 v9x_vm_fifo_layout(v9x_u32 caps, v9x_u32 mem_regs,
                           v9x_u32 mem_bytes, v9x_u32 *min,
                           v9x_u32 *max);

/* The FIFO offset after `offset`: the next doubleword, or MIN where that
 * would reach MAX. */
v9x_u32 v9x_vm_fifo_advance(v9x_u32 offset, v9x_u32 min, v9x_u32 max);

/* Bytes that can be written at NEXT_CMD before it would reach STOP. A
 * command is written only when it fits whole, so the host never holds the
 * front half of one the guest could not finish. */
v9x_u32 v9x_vm_fifo_room(v9x_u32 next_cmd, v9x_u32 stop, v9x_u32 min,
                         v9x_u32 max);

/*
 * Whether a Win16 CURSORSHAPE (windows.h tagCURSORSHAPE: size, bytes an
 * AND-mask row, planes, bits a pixel of the XOR mask) can go to the host
 * as SVGA_CMD_DEFINE_CURSOR takes it, in a mode of `mode_bpp`: one plane,
 * an XOR mask of 1 bit or of the mode's own depth (8, 16 or 32), which is
 * all the command allows, 1 to 32 pixels each way, rows wide enough for
 * the width, and each mask within its buffer. 1 when it can.
 */
v9x_u16 v9x_vm_cursor_check(v9x_u16 width, v9x_u16 height,
                            v9x_u16 width_bytes, v9x_u16 planes,
                            v9x_u16 bits_pixel, v9x_u16 mode_bpp);

/* Doublewords per mask row as SVGA_CMD_DEFINE_CURSOR takes it at `depth`
 * bits a pixel: the row's bits rounded up to 32. */
v9x_u16 v9x_vm_cursor_row_words(v9x_u16 width, v9x_u16 depth);

/* Bytes per XOR-mask row as GDI lays it out: the AND row's length at one
 * bit a pixel, otherwise the pixels' bytes rounded up to a word. */
v9x_u16 v9x_vm_cursor_xor_row_bytes(v9x_u16 width, v9x_u16 width_bytes,
                                    v9x_u16 bits_pixel);

/*
 * Doubleword `word` of row `row` of a mask whose rows are `width_bytes`
 * long, as the host reads it: the row's bytes in memory order, packed
 * little-endian, zero past the row's end.
 */
v9x_u32 v9x_vm_cursor_mask_word(const v9x_u8 *mask, v9x_u16 width_bytes,
                                v9x_u16 row, v9x_u16 word);

/* SVGA_CMD_DEFINE_CURSOR's bytes for a cursor of this size with its XOR
 * mask at `xor_depth`, command word included. */
v9x_u32 v9x_vm_cursor_define_bytes(v9x_u16 width, v9x_u16 height,
                                   v9x_u16 xor_depth);

/*
 * How many bytes of guest RAM to ask for on a machine of `pages` 4 KiB
 * pages: the largest power of two within a quarter of it, or an eighth of
 * one under 256 MiB, which Windows needs more of, up to
 * V9X_VM_POOL_BYTES_MAX; 0 when that is under V9X_VM_POOL_BYTES_MIN. The
 * memory is the 3D engine's until Windows restarts.
 */
v9x_u32 v9x_vm_pool_bytes(v9x_u32 pages);
/* The next size to try when Windows had no block of `bytes`: a
 * quarter or a third less, or 0. */
v9x_u32 v9x_vm_pool_smaller(v9x_u32 bytes);
/* How much of a block of `bytes` DirectDraw gets as a texture heap: three
 * eighths, since every texture there, every one in video memory and the
 * render targets have a copy in the rest; none of one under 32 MiB, which
 * the copies need whole. */
v9x_u32 v9x_vm_heap_bytes(v9x_u32 bytes);

v9x_status v9x_vm_probe(
    struct v9x_backend_state *state,
    const struct v9x_pci_identity *pci);
v9x_status v9x_vm_bind_framebuffer(
    struct v9x_backend_state *state,
    const struct v9x_pci_bar_resource *bar,
    v9x_u32 detected_vram_bytes,
    v9x_u32 override_vram_bytes);
v9x_status v9x_vm_validate_mode(
    struct v9x_backend_state *state,
    const struct v9x_mode_request *request,
    struct v9x_mode_layout *layout);
const struct v9x_backend_ops *v9x_vm_backend(void);

#endif
