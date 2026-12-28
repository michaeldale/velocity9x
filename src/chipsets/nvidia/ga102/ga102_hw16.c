/*
 * NVIDIA GeForce RTX 3080, PCI 10DE:2216: a GA102 (nouveau's NV172,
 * Ampere), on M-Y594FB (docs\plans\nvidia-ga102-rtx3080.md, Phase 3).
 *
 * The VBE sets modes, and its framebuffer is BAR1 itself, 16 MiB of it. The
 * BIOS has 8 and 32 bpp modes only; the family offers 16 bpp ones converted
 * to a 32 bpp screen (velocity9x\convert16.h), as the vbe package does.
 *
 * DirectDraw's fills and copies run on a copy engine, which needs no
 * firmware (engines\eng_ga102.c). Its channel lives in the last 2 MiB of the
 * 16 (ga102_fb.h). GDI is the CPU's, in the screen shadow. Page flips are
 * writes to the VGA display start (eng_nv50.c), in the mode Windows
 * started in; other modes are copied ones (hw16.h), because the CPU reads
 * this card's memory at about 1 us a dword.
 *
 * Direct3D is on the graphics engine, which the 32-bit side starts at the
 * first Direct3D use, and only when the card's owner has put NVIDIA's signed
 * files on the machine, which we may not ship (engines\eng_ga102_3d.c). It
 * takes the capability stamped here back when they are not there (dd16.c,
 * caps_withheld). What happens here is that the two pieces of memory it
 * needs are mapped, and that it is told where the pages of a copied mode's
 * surfaces lie, which are in system memory.
 */
#include "velocity9x/hw16.h"
#include "velocity9x/engine_abi.h"
#include "velocity9x/ga102_fb.h"

/* runtime.asm, nvidia family only: BAR0 from PCI, and its mapping by the
 * mini-VDD, which hands it over only for a chipset it names, 172h among
 * them (loader.asm). */
extern unsigned short __far __pascal V9xPciReadNv3MmioBar(
    unsigned long __far *base);
extern unsigned short __far __pascal V9xMiniNv3MmioMap(
    unsigned long bar0, unsigned long __far *linear);
/* ga102_pages16.c: the 3D engine's memory, and the page list of a copied or
 * converted mode's surfaces. */
extern unsigned long V9X_LEAF_FAR v9x_ga102_map_3d(
    unsigned long __far *video, unsigned long __far *buffer);

/* gt218_hw16.c: PAT write-combining over the whole mapping, the family's
 * one copy, since _TEXT has no room for one a row. */
extern void v9x_nvidia_pat_write_combine(
    unsigned long linear, unsigned long bytes, unsigned short mtrr_reason,
    void (*write)(const char *key, const char *value));

/* BAR0's 16 MiB, all of it mapped by the mini-VDD. */
#define V9X_GA102_MMIO_BYTES 0x01000000ul

/* Where the channel's region starts, once the heap has been cut for it; 0
 * before that, or when the screen left no room. */
static unsigned long v9x_ga102_region_at;

/* External for nvidia_hw16.c's family hook, as the GT218's is: the heap
 * ends where the channel's region starts. */
unsigned long v9x_ga102_reserve_video_memory(unsigned long usable_bytes,
                                             unsigned long visible_bytes)
{
    v9x_ga102_region_at = v9x_ga102_region_start(usable_bytes,
                                                 visible_bytes);
    return v9x_ga102_region_at != 0ul ? v9x_ga102_region_at : usable_bytes;
}

static unsigned long v9x_ga102_reserve_offset(void)
{
    return v9x_ga102_region_at;
}

/* ga102_pages16.c: the second heap's size as v9x_ga102_map_3d left it. */
extern unsigned long v9x_ga102_pool;

/* hw16.h engine_pool, asked after the descriptor each time. dd16.c refuses
 * it when the mapping was cut short. */
static unsigned long v9x_ga102_engine_pool(unsigned long *bytes)
{
    *bytes = v9x_ga102_pool;
    return V9X_GA102_POOL_START;
}

/* hw16.h fill_engine_descriptor. BAR0 refused leaves no engine, and the
 * CPU draws, as under the vbe package. */
static void v9x_ga102_fill_engine(unsigned long framebuffer_linear_base,
                                  unsigned long *control_linear_base,
                                  unsigned long *mapped_aperture_bytes,
                                  unsigned long *engine_type,
                                  unsigned long *engine_caps,
                                  unsigned long *gtt_linear_base,
                                  unsigned long *ring_linear_base,
                                  unsigned long *ring_bytes)
{
    unsigned long bar0 = 0ul;
    unsigned long linear = 0ul;

    (void)framebuffer_linear_base;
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
        *engine_caps |= V9X_DD_ENGINE_CAP_D3D;
    }
}

/* Not static: resolved by name in the link map by the per-object audit. */
const V9X_HW16_DEVICE v9x_ga102_device = {
    0x10deu, 0x2216u,
    "NVIDIA GeForce RTX 3080",
    "10DE", "2216",
    "nvidia-ga102-unavailable-v1",
    "vbe-lfb",
    "directdraw-fill-copy",
    "hardware-ampere-gr",
    0,
    v9x_ga102_fill_engine,
    1u,                     /* framebuffer_bar: BAR1, a record only */
    0u,                     /* packed_pitch */
    V9X_GA102_MAP_BYTES,
    v9x_ga102_reserve_offset,
    V9X_HW16_WC_VRAM,
    /* PAT entry 4 over the mapping: M-Y594FB's BIOS leaves no variable
     * MTRR that fits, and the vbe package write-combined these same
     * 16 MiB this way (PatWrite=ok pages=00001000, docs\probe\
     * conv16-rtx3080-2026-12-27\V9XBOOT.INI). */
    v9x_nvidia_pat_write_combine,
    V9X_HW16_SCREEN_SHADOW_COPY,
    v9x_ga102_engine_pool,
    0u                      /* aperture_from_bar: the VBE's is BAR1 */
};
