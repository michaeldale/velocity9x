/*
 * NVIDIA GA102 (GeForce RTX 3080), 16-bit side: the memory the 32-bit
 * side's graphics engine works in, and where the pages of a copied or
 * converted mode's surfaces lie. Apart from ga102_hw16.c only to be in
 * LEAFCODE: _TEXT has no room left (family.psd1).
 */
#include "velocity9x/engine_abi.h"
#include "velocity9x/ga102_fb.h"
#include "velocity9x/mtrr.h"
#include "velocity9x/pat.h"

/* runtime.asm, nvidia family only: BAR0 from PCI, and its mapping by the
 * mini-VDD, which hands it over only for a chipset it names, 172h among
 * them (loader.asm). */
extern unsigned short __far __pascal V9xPciReadNv3MmioBar(
    unsigned long __far *base);
extern unsigned short __far __pascal V9xMiniNv3MmioMap(
    unsigned long bar0, unsigned long __far *linear);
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

/* runtime.asm, the mini-VDD's PAT verbs, as gt218_hw16.c has them. */
extern unsigned short __far __pascal V9xMiniPatInfo(
    unsigned long __far *low, unsigned long __far *high,
    unsigned short __far *flags);
extern unsigned short __far __pascal V9xMiniPatCover(
    unsigned long linear, unsigned long bytes, unsigned long old_high,
    unsigned long new_high, unsigned long __far *pages,
    unsigned long __far *back, unsigned short __far *why);

/* BAR0's 16 MiB, all of it mapped by the mini-VDD. */
#define V9X_GA102_MMIO_BYTES 0x01000000ul

/* dd16.c: where DirectDraw's heap starts, behind the screen unless set; and
 * ddi.c: the high word of the frame buffer mapping's last byte. */
extern unsigned long v9x_dd_heap_start;
extern unsigned short v9x_map_pages_hi;

/* The mapping at 128 MiB, V9X_GA102_3D_MAPPED_BYTES (ga102_start.h, whose
 * structures are too large for this side). */
#define V9X_GA102_WINDOW_BYTES    0x01100000ul

/* The 3D memory already covered: every DirectDraw open asks again. */
static unsigned long v9x_ga102_window_covered;

/* Past the BIOS's data at 010E0000h, mapped whole, short of the 3D memory. */
typedef char v9x_ga102_heap_lies_free[
    V9X_GA102_HEAP_START >= 0x01100000ul &&
    V9X_GA102_MAP_BYTES <= 0x08000000ul ? 1 : -1];

#define V9X_GA102_HOST_PAGE_SHIFT 12
#define V9X_GA102_HOST_PAGE_MASK  0xffful

/*
 * Write-combines the 3D memory, which the mini-VDD maps apart from the frame
 * buffer: the frame buffer's own cover (v9x_nvidia_pat_write_combine) does
 * not reach it, and uncached, every vertex and command word was a write of
 * its own (docs\decisions\2026-12-28-ga102-half-life-frame-time.md). As
 * the CP window on ATI's (ati_wc16.c). Only where that cover took, which
 * PAT entry 4 being WC says; that is also the MTRR reason it had, a BIOS
 * range over the whole BAR. Refused, the memory stays as it was.
 */
static void V9X_LEAF_FAR v9x_ga102_combine_window(unsigned long linear)
{
    struct v9x_pat_plan plan;
    unsigned long low = 0ul;
    unsigned long high = 0ul;
    unsigned long pages = 0ul;
    unsigned long back = 0ul;
    unsigned short flags = 0u;
    unsigned short why = 0u;

    if (linear == v9x_ga102_window_covered) {
        return;
    }
    (void)V9xMiniPatInfo(&low, &high, &flags);
    if ((high & V9X_PAT_ENTRY4_MASK) != V9X_PAT_TYPE_WC ||
        v9x_pat_plan_wc(V9X_MTRR_ALREADY_COVERED, flags, high, linear,
                        V9X_GA102_WINDOW_BYTES, &plan) == V9X_FALSE) {
        return;
    }
    if (V9xMiniPatCover(linear, V9X_GA102_WINDOW_BYTES, plan.old_high,
                        plan.new_high, &pages, &back, &why) != 0u) {
        v9x_ga102_window_covered = linear;
    }
}

/* External for ga102_hw16.c: the end of DirectDraw's heap (ga102_fb.h), whose
 * start it sets; a mapping cut short leaves the memory between the screen
 * and the region. dd16.c puts both right for a copied or converted mode. */
unsigned long V9X_LEAF_FAR v9x_ga102_heap_end(unsigned long region_start)
{
    if (v9x_map_pages_hi <
        (unsigned short)((V9X_GA102_MAP_BYTES - 1ul) >> 16)) {
        return region_start;
    }
    v9x_dd_heap_start = V9X_GA102_HEAP_START;
    return V9X_GA102_MAP_BYTES;
}

/* The buffer's size, 0 without the two. */
static unsigned long V9X_LEAF_FAR v9x_ga102_map_3d(
    unsigned long __far *video, unsigned long __far *buffer)
{
    unsigned long linear;

    V9xMiniGa1023dMap(V9xHardwareBase(), video, buffer);
    if (*video == 0ul || *buffer == 0ul) {
        return 0ul;
    }
    v9x_ga102_combine_window(*video);
    linear = v9x_shadow16_convert_linear();
    if (linear != 0ul) {
        V9xMiniGa102Pages(linear, (v9x_shadow16_convert_bytes() +
                                   V9X_GA102_HOST_PAGE_MASK) >>
                                  V9X_GA102_HOST_PAGE_SHIFT);
    }
    return V9X_GA102_BUFFER_BYTES;
}

/* External for ga102_hw16.c, its fill_engine_descriptor. BAR0 refused leaves
 * no engine, and the CPU draws, as under the vbe package. */
void V9X_LEAF_FAR v9x_ga102_engine(
    unsigned long *control_linear_base, unsigned long *mapped_aperture_bytes,
    unsigned long *engine_type, unsigned long *engine_caps,
    unsigned long *gtt_linear_base, unsigned long *ring_linear_base,
    unsigned long *ring_bytes)
{
    unsigned long bar0 = 0ul;
    unsigned long linear = 0ul;

    *control_linear_base = 0ul;
    *mapped_aperture_bytes = 0ul;
    *engine_type = V9X_DD_ENGINE_TYPE_NONE;
    *engine_caps = 0ul;
    *gtt_linear_base = 0ul;
    *ring_linear_base = 0ul;
    *ring_bytes = 0ul;

    if (V9xPciReadNv3MmioBar(&bar0) == 0u ||
        V9xMiniNv3MmioMap(bar0, &linear) == 0u || linear == 0ul) {
        return;
    }
    /* Zero leaves 2D as it is and 3D off. */
    *ring_bytes = v9x_ga102_map_3d(gtt_linear_base, ring_linear_base);
    *control_linear_base = linear;
    *mapped_aperture_bytes = V9X_GA102_MMIO_BYTES;
    *engine_type = V9X_DD_ENGINE_TYPE_GA102;
    *engine_caps = V9X_DD_ENGINE_CAP_SOLID_FILL |
                   V9X_DD_ENGINE_CAP_SCREEN_COPY |
                   V9X_DD_ENGINE_CAP_FLIP;
    if (*ring_bytes != 0ul) {
        *engine_caps |= V9X_DD_ENGINE_CAP_D3D | V9X_DD_ENGINE_CAP_D3D_DDI8;
    }
}
