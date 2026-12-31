/*
 * NVIDIA GeForce GT 630, PCI 10DE:0F00: a GF108 (nouveau's NVC1, Fermi), on
 * M-WR8B90 (docs\plans\nvidia-gf108-gt630.md, Phase 2).
 *
 * What the read-only probe found (docs\decisions\
 * 2026-12-27-gf108-register-probe.md): PMC_BOOT_0 0C1000A1h, 1 GiB, the
 * display still the BIOS's, no page table behind BAR1 or BAR3, PGRAPH and
 * the copy engine off. BAR1 shows video memory from its start: the BIOS's
 * framebuffer window (BAR3 + 16 MiB, 14 MiB) reads the same through it, and
 * its first 64 MiB read back with no wrap.
 *
 * The VBE sets modes. DirectDraw's heap is the first 58 of those 64 MiB, and
 * pages flip through the VGA start address (engines\eng_nv50.c). DirectDraw's
 * fills and copies and Direct3D run on the graphics engine with nouveau's
 * microcode (engines\eng_gf108.c, d3d\d3d_gf108.c, docs\decisions\
 * 2026-12-31-gf108-driver-2d.md), which has the last 6 MiB (gf108_fb.h). GDI
 * is the CPU's.
 */
#include "velocity9x/hw16.h"
#include "velocity9x/engine_abi.h"
#include "velocity9x/gf108_fb.h"

/* runtime.asm, nvidia family only: BAR0 from PCI, and its mapping by the
 * mini-VDD, which hands it over only for a chipset it names, C1h among them
 * (V9XMAPI.INC). */
extern unsigned short __far __pascal V9xPciReadNv3MmioBar(
    unsigned long __far *base);
extern unsigned short __far __pascal V9xMiniNv3MmioMap(
    unsigned long bar0, unsigned long __far *linear);

/* gt218_hw16.c: PAT write-combining over the whole mapping, the family's
 * one copy, since _TEXT has no room for one a row. */
extern void v9x_nvidia_pat_write_combine(
    unsigned long linear, unsigned long bytes, unsigned short mtrr_reason,
    void (*write)(const char *key, const char *value));

/* BAR1, configuration offset 14h: the video memory window, E8000000h on
 * M-WR8B90. */
#define V9X_GF108_FRAMEBUFFER_BAR 1u

/*
 * BAR0's linear address, or 0 when it was refused. External for
 * nvidia_hw16.c, which reads the memory size through it for V9XHW.INI; a
 * family-internal symbol, as the Tesla rows' heap hooks are.
 */
unsigned long v9x_gf108_control_window(void)
{
    unsigned long bar0 = 0ul;
    unsigned long linear = 0ul;

    if (V9xPciReadNv3MmioBar(&bar0) == 0u ||
        V9xMiniNv3MmioMap(bar0, &linear) == 0u) {
        return 0ul;
    }
    return linear;
}

/* Where the channel's region starts, once the heap has been cut for it; 0
 * before that, or when the screen left no room. */
static unsigned long v9x_gf108_region_at;

/* External for nvidia_hw16.c's family hook, as the GA102's is. */
unsigned long v9x_gf108_reserve_video_memory(unsigned long usable_bytes,
                                             unsigned long visible_bytes)
{
    v9x_gf108_region_at = v9x_gf108_region_start(usable_bytes,
                                                 visible_bytes);
    return v9x_gf108_region_at != 0ul ? v9x_gf108_region_at : usable_bytes;
}

static unsigned long v9x_gf108_reserve_offset(void)
{
    return v9x_gf108_region_at;
}

/* All of BAR0, which the mini-VDD maps for the chipsets it names. */
#define V9X_GF108_MMIO_BYTES 0x01000000ul

/*
 * hw16.h fill_engine_descriptor: flips always, fills and copies when BAR0 is
 * ours to use. The start address a flip writes is the GT218's four CRTC registers
 * behind CR3F, read from this card's own BIOS (4F07h at C000:79DF calls the
 * writer at C000:637C), so flips need no BAR0.
 */
static void v9x_gf108_fill_engine(unsigned long framebuffer_linear_base,
                                  unsigned long *control_linear_base,
                                  unsigned long *mapped_aperture_bytes,
                                  unsigned long *engine_type,
                                  unsigned long *engine_caps,
                                  unsigned long *gtt_linear_base,
                                  unsigned long *ring_linear_base,
                                  unsigned long *ring_bytes)
{
    unsigned long control = v9x_gf108_control_window();

    (void)framebuffer_linear_base;
    *control_linear_base = control;
    *mapped_aperture_bytes = control != 0ul ? V9X_GF108_MMIO_BYTES : 0ul;
    *engine_type = V9X_DD_ENGINE_TYPE_GF100;
    *engine_caps = V9X_DD_ENGINE_CAP_FLIP;
    if (control != 0ul) {
        *engine_caps |= V9X_DD_ENGINE_CAP_SOLID_FILL |
                        V9X_DD_ENGINE_CAP_SCREEN_COPY |
                        V9X_DD_ENGINE_CAP_D3D | V9X_DD_ENGINE_CAP_D3D_DDI8;
    }
    *gtt_linear_base = 0ul;
    *ring_linear_base = 0ul;
    *ring_bytes = 0ul;
}

/* Not static: resolved by name in the link map by the per-object audit. */
const V9X_HW16_DEVICE v9x_gf108_device = {
    0x10deu, 0x0f00u,
    "NVIDIA GeForce GT 630",
    "10DE", "0F00",
    "nvidia-gf108-unavailable-v1",
    "vbe-lfb",
    "directdraw-fill-copy",
    "hardware-fermi-gr",
    0,
    v9x_gf108_fill_engine,
    V9X_GF108_FRAMEBUFFER_BAR,
    0u,                     /* packed_pitch */
    V9X_GF108_MAP_BYTES,
    v9x_gf108_reserve_offset,
    V9X_HW16_WC_VRAM,
    /* PAT entry 4 over the whole mapping, all of it the card's memory.
     * M-WR8B90's BIOS leaves no variable MTRR that fits (MtrrWrite=
     * refused), and the vbe package write-combined the BIOS's 14 MiB
     * window there this way (PatWrite=ok, docs\probe\
     * rtx3080-gt630-vbe-2026-12-27\gt630\V9XBOOT.INI). */
    v9x_nvidia_pat_write_combine,
    /* GDI is the CPU's, so it draws in system memory, as under vbe. */
    V9X_HW16_SCREEN_SHADOW,
    0,                      /* engine_pool */
    1u                      /* aperture_from_bar */
};
