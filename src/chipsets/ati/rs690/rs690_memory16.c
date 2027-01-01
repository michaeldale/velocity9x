/*
 * The X1200's mapping size, read from the chip before the frame buffer is
 * mapped, in LEAFCODE (leaf16.h). rs690_memory.c holds the decision; this
 * reads the three registers it needs and hands the answer to enable16.c
 * through v9x_map_pages_hi and _lo, which size both the mapping and the
 * heap. Calls only runtime.asm's FAR entries and rs690_memory.c, which is
 * in LEAFCODE beside it.
 */
#include "velocity9x/hw16.h"
#include "velocity9x/leaf16.h"
#include "velocity9x/rs690_memory.h"

/* ddi.c: the mapping's size less one, as DPMI 0800h and 0008h take it. */
extern unsigned short v9x_map_pages_hi;
extern unsigned short v9x_map_pages_lo;
/* enable16.c: the frame buffer 4F01h reported for the mode being set. */
extern unsigned long v9x_minivdd_base;

/* runtime.asm, ati family only. The selector's limit is Evergreen's 128
 * KiB; the three offsets below lie inside this chip's 64 KiB. */
extern unsigned short __far __pascal V9xPciReadAtiMmioBar(
    unsigned long __far *base);
extern unsigned short __far __pascal V9xMiniRs690MmioMap(
    unsigned long bar2, unsigned long __far *linear);
extern unsigned short __far __pascal V9xEgAudioSelector(
    unsigned long linear_base);
extern unsigned long __far __pascal V9xEgAudioRmw(
    unsigned long offset, unsigned long keep, unsigned long set);

extern const V9X_HW16_DEVICE v9x_rs690_device;

/* RS690 register reference: the memory the BIOS carved out, and the CPU's
 * window onto it. rs690_2d.h has the first two for the HAL. */
#define V9X_RS690_REG_MEMSIZE     0x000000f8ul
#define V9X_RS690_REG_APER_0_BASE 0x00000100ul
#define V9X_RS690_REG_APER_SIZE   0x00000108ul
/* V9xEgAudioRmw's plain read. */
#define V9X_RS690_KEEP_ALL        0xfffffffful

#define V9X_RS690_MEMORY_KEYS  4u
#define V9X_RS690_HEX_DIGITS   8u

/* CONFIG_MEMSIZE, CONFIG_APER_0_BASE, CONFIG_APER_SIZE and the size asked
 * for, all 0 when the window was refused. */
static unsigned long v9x_rs690_memory[V9X_RS690_MEMORY_KEYS];
static char v9x_rs690_memory_text[V9X_RS690_HEX_DIGITS + 1u];
static unsigned short v9x_rs690_sized;

/*
 * Once per driver load, before the first mapping. The mapping is made once
 * and kept, so sizing it again could only disagree with what is mapped:
 * this runs on every Enable and after a full-screen DOS box, and a mapping
 * DPMI refused has been halved since (v9x_vbe_map_smaller).
 */
void V9X_LEAF_FAR v9x_rs690_size_mapping_leaf(void)
{
    unsigned long bar2 = 0ul;
    unsigned long linear = 0ul;
    unsigned long bytes;

    if (v9x_rs690_sized != 0u) {
        return;
    }
    v9x_rs690_sized = 1u;

    /* Any refusal leaves the family's 16 MiB. */
    if (V9xPciReadAtiMmioBar(&bar2) == 0u ||
        V9xMiniRs690MmioMap(bar2, &linear) == 0u || linear == 0ul ||
        V9xEgAudioSelector(linear) == 0u) {
        return;
    }
    v9x_rs690_memory[0] = V9xEgAudioRmw(V9X_RS690_REG_MEMSIZE,
                                        V9X_RS690_KEEP_ALL, 0ul);
    v9x_rs690_memory[1] = V9xEgAudioRmw(V9X_RS690_REG_APER_0_BASE,
                                        V9X_RS690_KEEP_ALL, 0ul);
    v9x_rs690_memory[2] = V9xEgAudioRmw(V9X_RS690_REG_APER_SIZE,
                                        V9X_RS690_KEEP_ALL, 0ul);
    bytes = v9x_rs690_map_bytes(v9x_minivdd_base, v9x_rs690_memory[1],
                                v9x_rs690_memory[2], v9x_rs690_memory[0]);
    v9x_rs690_memory[3] = bytes;
    v9x_map_pages_hi = (unsigned short)((bytes - 1ul) >> 16);
    v9x_map_pages_lo = (unsigned short)((bytes - 1ul) & 0xfffful);
}

/* Where the command ring starts, once the heap has been cut for it; 0
 * before that, or without room for it, and the HAL then writes registers. */
static unsigned long v9x_rs690_ring_at;

/* For the row's engine descriptor. */
unsigned long V9X_LEAF_FAR v9x_rs690_ring_linear(
    unsigned long framebuffer_linear_base)
{
    return v9x_rs690_ring_at != 0ul ?
        framebuffer_linear_base + v9x_rs690_ring_at : 0ul;
}

/*
 * ati_hw16.c's reserve_video_memory hook: the X1200's heap ends where its
 * ring starts, and every other row's stays whole.
 */
unsigned long V9X_LEAF_FAR v9x_rs690_reserve_video_memory(
    const V9X_HW16_DEVICE *device, unsigned long usable_bytes,
    unsigned long visible_bytes)
{
    if (device != &v9x_rs690_device) {
        return usable_bytes;
    }
    v9x_rs690_ring_at = v9x_rs690_ring_reserve(usable_bytes, visible_bytes);
    return v9x_rs690_ring_at != 0ul ? v9x_rs690_ring_at : usable_bytes;
}

/*
 * Diagnostic index's key and value for V9XHW.INI, or 0 past the last. One
 * static buffer, which the caller writes before it asks for the next.
 */
const char * V9X_LEAF_FAR v9x_rs690_memory_diagnostic(unsigned short index,
                                                      const char **key)
{
    static const char * const keys[V9X_RS690_MEMORY_KEYS] = {
        "Rs690MemSize", "Rs690AperBase", "Rs690AperSize", "Rs690MapBytes"
    };
    static const char digits[] = "0123456789ABCDEF";
    unsigned short digit;

    if (index >= V9X_RS690_MEMORY_KEYS) {
        return 0;
    }
    *key = keys[index];
    for (digit = 0u; digit < V9X_RS690_HEX_DIGITS; ++digit) {
        v9x_rs690_memory_text[digit] = digits[(unsigned short)(
            (v9x_rs690_memory[index] >> ((7u - digit) * 4u)) & 0xful)];
    }
    v9x_rs690_memory_text[V9X_RS690_HEX_DIGITS] = '\0';
    return v9x_rs690_memory_text;
}
