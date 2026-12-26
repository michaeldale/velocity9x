/*
 * NVIDIA GeForce GT 630, PCI 10DE:0F00: a GF108 (nouveau's NVC1, Fermi), on
 * M-WR8B90 (docs\plans\nvidia-gf108-gt630.md, Phase 2). Not run on the card.
 *
 * What the read-only probe found (docs\decisions\
 * 2026-12-27-gf108-register-probe.md): PMC_BOOT_0 0C1000A1h, 1 GiB, the
 * display still the BIOS's, no page table behind BAR1 or BAR3, PGRAPH and
 * the copy engine off. BAR1 shows video memory from its start: the BIOS's
 * framebuffer window (BAR3 + 16 MiB, 14 MiB) reads the same through it, and
 * its first 64 MiB read back with no wrap.
 *
 * The VBE sets modes. DirectDraw's heap is those 64 MiB, and pages flip
 * through the VGA start address (engines\eng_nv50.c). No engine draws:
 * Fermi's needs page tables, a channel and microcode the driver does not
 * have yet, and none of the Tesla module's channel code fits it. So the
 * engine type is its own, GF100, which the HAL resolves to no engine at all,
 * and the CPU draws everything.
 */
#include "velocity9x/hw16.h"
#include "velocity9x/engine_abi.h"
#include "velocity9x/gf108_fb.h"
#include "velocity9x/pat.h"

/* runtime.asm, nvidia family only: BAR0 from PCI, and its mapping by the
 * mini-VDD, which hands it over only for a chipset it names, C1h among them
 * (V9XMAPI.INC). */
extern unsigned short __far __pascal V9xPciReadNv3MmioBar(
    unsigned long __far *base);
extern unsigned short __far __pascal V9xMiniNv3MmioMap(
    unsigned long bar0, unsigned long __far *linear);

/* runtime.asm, the mini-VDD's PAT verbs (V9X_PAT_ROUTE). */
extern unsigned short __far __pascal V9xMiniPatInfo(
    unsigned long __far *low, unsigned long __far *high,
    unsigned short __far *flags);
extern unsigned short __far __pascal V9xMiniPatCover(
    unsigned long linear, unsigned long bytes, unsigned long old_high,
    unsigned long new_high, unsigned long __far *pages,
    unsigned long __far *back, unsigned short __far *why);

/* BAR1, configuration offset 14h: the video memory window, E8000000h on
 * M-WR8B90. */
#define V9X_GF108_FRAMEBUFFER_BAR 1u

/*
 * BAR0's linear address, or 0 when it was refused. External for
 * nvidia_hw16.c, which reads the memory size through it for V9XHW.INI; a
 * family-internal symbol, as the Tesla rows' heap hooks are. Not in the
 * engine descriptor below: nothing there needs a register, and the family's
 * 5:5:5 hook writes a RIVA register through any window a descriptor names.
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

/*
 * hw16.h fill_engine_descriptor: flips and nothing else. The start address
 * is the GT218's four CRTC registers behind CR3F, read from this card's
 * own BIOS (4F07h at C000:79DF calls the writer at C000:637C), so no BAR0
 * register is involved.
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
    (void)framebuffer_linear_base;
    *control_linear_base = 0ul;
    *mapped_aperture_bytes = 0ul;
    *engine_type = V9X_DD_ENGINE_TYPE_GF100;
    *engine_caps = V9X_DD_ENGINE_CAP_FLIP;
    *gtt_linear_base = 0ul;
    *ring_linear_base = 0ul;
    *ring_bytes = 0ul;
}

/* PatWrite=<head><eight hex digits>, as the Tesla rows record it. */
static void v9x_gf108_pat_record(void (*write)(const char *key,
                                               const char *value),
                                 const char *head, unsigned long value)
{
    static const char digits[] = "0123456789ABCDEF";
    char text[24];
    unsigned short at = 0u;
    unsigned short shift;

    while (*head != '\0') {
        text[at++] = *head++;
    }
    for (shift = 32u; shift != 0u; shift -= 4u) {
        text[at++] = digits[(unsigned short)((value >> (shift - 4u)) &
                                             0x0ful)];
    }
    text[at] = '\0';
    write("PatWrite", text);
}

/*
 * V9X_HW16_DEVICE.write_combine_fallback: PAT entry 4 over the whole
 * mapping, all of it the card's memory. M-WR8B90's BIOS leaves no variable
 * MTRR that fits (MtrrWrite=refused), and the vbe package write-combined
 * the BIOS's 14 MiB window there this way (PatWrite=ok, docs\probe\
 * rtx3080-gt630-vbe-2026-12-27\gt630\V9XBOOT.INI). Not run through BAR1.
 */
static void v9x_gf108_write_combine(unsigned long linear, unsigned long bytes,
                                    unsigned short mtrr_reason,
                                    void (*write)(const char *key,
                                                  const char *value))
{
    struct v9x_pat_plan plan;
    unsigned long low = 0ul;
    unsigned long high = 0ul;
    unsigned long pages = 0ul;
    unsigned long back = 0ul;
    unsigned short flags = 0u;
    unsigned short why = 0u;

    bytes &= ~(V9X_PAT_PAGE_BYTES - 1ul);
    (void)V9xMiniPatInfo(&low, &high, &flags);
    if (v9x_pat_plan_wc(mtrr_reason, flags, high, linear, bytes,
                        &plan) == V9X_FALSE) {
        v9x_gf108_pat_record(write, "plan=", (unsigned long)plan.reason);
        return;
    }
    if (V9xMiniPatCover(linear, bytes, plan.old_high, plan.new_high,
                        &pages, &back, &why) == 0u) {
        v9x_gf108_pat_record(write, "why=", (unsigned long)why);
        return;
    }
    v9x_gf108_pat_record(write, "ok pages=", pages);
}

/* Not static: resolved by name in the link map by the per-object audit. */
const V9X_HW16_DEVICE v9x_gf108_device = {
    0x10deu, 0x0f00u,
    "NVIDIA GeForce GT 630",
    "10DE", "0F00",
    "nvidia-gf108-unavailable-v1",
    "vbe-lfb",
    "none",
    "not-advertised",
    0,
    v9x_gf108_fill_engine,
    V9X_GF108_FRAMEBUFFER_BAR,
    0u,                     /* packed_pitch */
    V9X_GF108_MAP_BYTES,
    0,                      /* engine_reserve_offset: no channel */
    V9X_HW16_WC_VRAM,
    v9x_gf108_write_combine,
    /* GDI is the CPU's, so it draws in system memory, as under vbe. */
    V9X_HW16_SCREEN_SHADOW,
    0,                      /* engine_pool */
    1u                      /* aperture_from_bar */
};
