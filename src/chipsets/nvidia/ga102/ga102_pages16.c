/*
 * NVIDIA GA102 (GeForce RTX 3080), 16-bit side: the memory the 32-bit
 * side's graphics engine works in, and where the pages of a copied or
 * converted mode's surfaces lie. Apart from ga102_hw16.c only to be in
 * LEAFCODE: _TEXT has no room left (family.psd1).
 */
#include "velocity9x/ga102_fb.h"

/* runtime.asm: the framebuffer's physical base, here BAR1's; the
 * mini-VDD's view of the 3D memory at 128 MiB and its buffer of RAM
 * (V9XMINI_FN_GA102_3D_MAP), both 0 when it has none to give; and its page
 * list of a locked block, kept in that buffer (V9XMINI_FN_GA102_PAGES). */
extern unsigned long __far __pascal V9xHardwareBase(void);
extern void __far __pascal V9xMiniGa1023dMap(
    unsigned long bar1, unsigned long __far *video,
    unsigned long __far *buffer);
extern void __far __pascal V9xMiniGa102Pages(unsigned long linear,
                                             unsigned long pages);
/* The block DirectDraw's surfaces are in in such a mode, 0 in the others,
 * and its size (src\display16\shadow16.h). */
extern unsigned long V9X_LEAF_FAR v9x_shadow16_convert_linear(void);
extern unsigned long V9X_LEAF_FAR v9x_shadow16_convert_bytes(void);

#define V9X_GA102_HOST_PAGE_SHIFT 12
#define V9X_GA102_HOST_PAGE_MASK  0xffful

/* External for ga102_hw16.c: the buffer's size, 0 without the two. */
unsigned long V9X_LEAF_FAR v9x_ga102_map_3d(unsigned long __far *video,
                                            unsigned long __far *buffer)
{
    unsigned long linear;

    V9xMiniGa1023dMap(V9xHardwareBase(), video, buffer);
    if (*video == 0ul || *buffer == 0ul) {
        return 0ul;
    }
    linear = v9x_shadow16_convert_linear();
    if (linear != 0ul) {
        V9xMiniGa102Pages(linear, (v9x_shadow16_convert_bytes() +
                                   V9X_GA102_HOST_PAGE_MASK) >>
                                  V9X_GA102_HOST_PAGE_SHIFT);
    }
    return V9X_GA102_BUFFER_BYTES;
}
