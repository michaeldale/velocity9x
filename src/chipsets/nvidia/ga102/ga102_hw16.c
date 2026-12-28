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

/* ga102_pages16.c: the hook below, whose body _TEXT has no room for. */
extern void V9X_LEAF_FAR v9x_ga102_engine(
    unsigned long *control_linear_base, unsigned long *mapped_aperture_bytes,
    unsigned long *engine_type, unsigned long *engine_caps,
    unsigned long *gtt_linear_base, unsigned long *ring_linear_base,
    unsigned long *ring_bytes);

/* gt218_hw16.c: PAT write-combining over the whole mapping, the family's
 * one copy, since _TEXT has no room for one a row. */
extern void v9x_nvidia_pat_write_combine(
    unsigned long linear, unsigned long bytes, unsigned short mtrr_reason,
    void (*write)(const char *key, const char *value));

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

/* ga102_pages16.c: the second heap's size as v9x_ga102_engine left it. */
extern unsigned long v9x_ga102_pool;

/* hw16.h engine_pool, asked after the descriptor each time. dd16.c refuses
 * it when the mapping was cut short. */
static unsigned long v9x_ga102_engine_pool(unsigned long *bytes)
{
    *bytes = v9x_ga102_pool;
    return V9X_GA102_POOL_START;
}

/* hw16.h fill_engine_descriptor. */
static void v9x_ga102_fill_engine(unsigned long framebuffer_linear_base,
                                  unsigned long *control_linear_base,
                                  unsigned long *mapped_aperture_bytes,
                                  unsigned long *engine_type,
                                  unsigned long *engine_caps,
                                  unsigned long *gtt_linear_base,
                                  unsigned long *ring_linear_base,
                                  unsigned long *ring_bytes)
{
    (void)framebuffer_linear_base;
    v9x_ga102_engine(control_linear_base, mapped_aperture_bytes, engine_type,
                     engine_caps, gtt_linear_base, ring_linear_base,
                     ring_bytes);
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
