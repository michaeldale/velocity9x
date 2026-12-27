/*
 * NVIDIA GeForce 210, PCI 10DE:0A65: a GT218 (nouveau's NVA8, Tesla).
 *
 * Seen under the vbe package on M-BXMFA8 on 2026-11-11
 * (docs\decisions\2026-11-11-m-bxmfa8-gt218-first-look.md): a Gainward
 * board, subsystem 10B0:1401, revision A2. VBE 3.0 reports 14 MiB and puts
 * every mode's linear framebuffer at CF000000h, which configuration space
 * places 16 MiB into BAR3 (docs\decisions\2026-11-11-gt218-register-
 * probe.md). The card has 512 MiB.
 *
 * The VBE sets modes. The aperture mapped is BAR1, not the VBE's window:
 * with the BAR VM off, as the BIOS leaves it, BAR1 + 0 shows the same
 * desktop and BAR1 holds distinct writes at 16, 32, 64, 128 and 256 MiB -
 * 4 KiB with no alias (docs\decisions\2026-11-11-gt218-bar-windows.md), so
 * the DirectDraw heap grows past the VBE's 14 MiB through it.
 *
 * The engine hook has the mini-VDD map BAR0 and claims the 2D engine for
 * DirectDraw fill and copy as NV50; the HAL engine (engines\eng_nv50.c)
 * builds one PFIFO channel and brings PFIFO and PGRAPH up itself
 * (docs\plans\nvidia-gt218-nv50-engine.md). The channel's structures
 * live in the top 2 MiB of the mapping, which the reserve hook keeps
 * off the heap. No register is read or written from here. Nothing NV3
 * applies: this chip has no NV3 engine, RAMIN or PRAMDAC, and the
 * family's NV3 paths stay off. GDI fills and copies on the same channel
 * once the HAL has built it (gdi_accel.c, the NV50 arm), and on the CPU
 * before that.
 */
#include "velocity9x/hw16.h"
#include "velocity9x/engine_abi.h"
#include "velocity9x/gt218_reserve.h"
#include "velocity9x/pat.h"

/* runtime.asm, nvidia family only. The BAR0 read is generic (a 32-bit
 * memory BAR, 16 MiB aligned); the mini-VDD's map accepts chipset A8h
 * beside NV3 since 2026-11-14 (V9XMAPI.INC). */
extern unsigned short __far __pascal V9xPciReadNv3MmioBar(
    unsigned long __far *base);
extern unsigned short __far __pascal V9xMiniNv3MmioMap(
    unsigned long bar0, unsigned long __far *linear);

/* runtime.asm, the mini-VDD's PAT verbs (V9X_PAT_ROUTE). PASCAL, so the
 * first argument is the farthest on the stack. */
extern unsigned short __far __pascal V9xMiniPatInfo(
    unsigned long __far *low, unsigned long __far *high,
    unsigned short __far *flags);
extern unsigned short __far __pascal V9xMiniPatCover(
    unsigned long linear, unsigned long bytes, unsigned long old_high,
    unsigned long new_high, unsigned long __far *pages,
    unsigned long __far *back, unsigned short __far *why);

/* All of BAR0, as the mini-VDD maps it. */
#define V9X_GT218_MMIO_BYTES 0x01000000ul

/* Where the reserve starts (gt218_reserve.c decides), once the heap has been cut for it; 0 before
 * that, or when there was no room, which leaves the HAL without an
 * engine. */
static unsigned long v9x_gt218_reserve_at;

/*
 * 128 MiB of BAR1's 256 MiB: the size the Evergreen rows map on the same
 * host (cedar_hw16.c), which Windows 98 granted there, and well inside the
 * span the write test covered. A host that refuses the mapping is asked
 * again for less (enable16.c, v9x_vbe_map_smaller).
 */
#define V9X_GT218_MAP_BYTES 0x08000000ul

/* BAR1, configuration offset 14h: the VRAM aperture (nouveau), 256 MiB on
 * M-BXMFA8 at D0000000h. */
#define V9X_GT218_FRAMEBUFFER_BAR 1u

/*
 * The heap is the whole mapping: the card holds 512 MiB (PFB 10020Ch on
 * boot 82), so every byte of the 128 MiB mapped is memory, whatever 4F00h
 * said. External for nvidia_hw16.c's measure_video_memory hook, which asks
 * it only for this chip; a family-internal symbol, as the Cedar's is.
 */
unsigned long v9x_gt218_measure_video_memory(unsigned long mapped_bytes,
                                             unsigned long reported_bytes)
{
    (void)reported_bytes;
    return mapped_bytes;
}

/*
 * The heap ends where the engine's reserve starts. External for
 * nvidia_hw16.c's reserve_video_memory hook, which asks it only for this
 * chip; a family-internal symbol, as the measure hook above is. Without
 * room for the reserve above the visible screen the heap is left whole
 * and no engine is claimed.
 */
unsigned long v9x_gt218_reserve_video_memory(unsigned long usable_bytes,
                                             unsigned long visible_bytes)
{
    v9x_gt218_reserve_at = v9x_gt218_reserve_start(usable_bytes,
                                                   visible_bytes);
    /* Below the reserve, where it fits, the 32 MiB tiled texture pool the
     * HAL finds between the heap's end and the reserve
     * (docs\plans\nvidia-gt218-mipmaps.md). */
    return v9x_gt218_heap_end(usable_bytes, visible_bytes);
}

static unsigned long v9x_gt218_reserve_offset(void)
{
    return v9x_gt218_reserve_at;
}

/* PatWrite=<head><eight hex digits>. */
static void v9x_tesla_pat_record(void (*write)(const char *key,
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
        text[at++] = digits[(value >> (shift - 4u)) & 0x0ful];
    }
    text[at] = '\0';
    write("PatWrite", text);
}

/*
 * V9X_HW16_DEVICE.write_combine_fallback for the Tesla rows: when the MTRR
 * plan refused for a reason the BIOS's ranges caused, write-combine the
 * whole BAR1 mapping through PAT entry 4 (include\velocity9x\pat.h), as
 * the vbe family and the HD 4600 do. The whole mapping, not the 14 MiB
 * the VBE reports: every byte of it is the card's memory (the measure
 * hook above), and the engine's reserve, which holds the pushbuffers the
 * CPU writes, is at its top. M-Z2T02D's BIOS takes all eight MTRRs
 * (MtrrWrite=refused), and the 9500 GT's profile spent 19% of a 3DMark
 * 2001 SE run on single stores into that reserve
 * (docs\decisions\2026-11-28-g96-3dmark2001se-profile.md).
 * External for the GF108 and GA102 rows, which use it too.
 */
void v9x_nvidia_pat_write_combine(unsigned long linear, unsigned long bytes,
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
        v9x_tesla_pat_record(write, "plan=", (unsigned long)plan.reason);
        return;
    }
    if (V9xMiniPatCover(linear, bytes, plan.old_high, plan.new_high,
                        &pages, &back, &why) == 0u) {
        v9x_tesla_pat_record(write, "why=", (unsigned long)why);
        return;
    }
    v9x_tesla_pat_record(write, "ok pages=", pages);
}

/* BAR0 mapped by the mini-VDD, which hands the window over only if
 * PMC_BOOT_0 names chipset A8h, 96h or 92h; 0 when it did not. No register is
 * touched from here. */
static unsigned long v9x_tesla_map_bar0(unsigned long *control_linear_base,
                                        unsigned long *mapped_aperture_bytes,
                                        unsigned long *engine_type,
                                        unsigned long *engine_caps,
                                        unsigned long *gtt_linear_base,
                                        unsigned long *ring_linear_base,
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

    if (V9xPciReadNv3MmioBar(&bar0) == 0u) {
        return 0ul;
    }
    if (V9xMiniNv3MmioMap(bar0, &linear) == 0u || linear == 0ul) {
        return 0ul;
    }
    *control_linear_base = linear;
    *mapped_aperture_bytes = V9X_GT218_MMIO_BYTES;
    *engine_type = V9X_DD_ENGINE_TYPE_NV50;
    return linear;
}

static void v9x_gt218_fill_engine(unsigned long framebuffer_linear_base,
                                  unsigned long *control_linear_base,
                                  unsigned long *mapped_aperture_bytes,
                                  unsigned long *engine_type,
                                  unsigned long *engine_caps,
                                  unsigned long *gtt_linear_base,
                                  unsigned long *ring_linear_base,
                                  unsigned long *ring_bytes)
{
    (void)framebuffer_linear_base;
    if (v9x_tesla_map_bar0(control_linear_base, mapped_aperture_bytes,
                           engine_type, engine_caps, gtt_linear_base,
                           ring_linear_base, ring_bytes) == 0ul) {
        return;
    }
    /* D3D: the Tesla 3D engine on the same channel (d3d_nv50.c), whose
     * builders the channel probe drew right on M-BXMFA8. DDI 8 over DDI
     * 6: pixel shaders on the translator V9XN5CH /3d:ps11 drew right, two
     * stages first as Michael chose (step 4 of docs\plans\
     * nvidia-gt218-ps11.md). FLIP: the HAL writes the start address
     * through the VGA CRTC emulation (eng_nv50.c, nv50_crtc.h), measured
     * on W9QI0DAD; no BAR0 register is involved. */
    *engine_caps = V9X_DD_ENGINE_CAP_SOLID_FILL |
                   V9X_DD_ENGINE_CAP_SCREEN_COPY |
                   V9X_DD_ENGINE_CAP_FLIP |
                   V9X_DD_ENGINE_CAP_D3D |
                   V9X_DD_ENGINE_CAP_D3D_DDI8;
}

/* Not static: resolved by name in the link map by the per-object audit. */
const V9X_HW16_DEVICE v9x_gt218_device = {
    0x10deu, 0x0a65u,
    "NVIDIA GeForce 210",
    "10DE", "0A65",
    "nvidia-gt218-unavailable-v1",
    "vbe-lfb",
    "directdraw-fill-copy",
    "hardware-nv50",
    0,
    v9x_gt218_fill_engine,
    V9X_GT218_FRAMEBUFFER_BAR,
    0u,                     /* packed_pitch */
    V9X_GT218_MAP_BYTES,
    v9x_gt218_reserve_offset,
    /*
     * Write-combine over the memory reported, clamped to the mapping: the
     * measure_video_memory hook makes that the whole 128 MiB BAR1 map.
     * Measured on W9QI0DAD: FbWrite 332 to 2,965 MB/s, engine probe
     * results identical either way
     * (docs\decisions\2026-11-15-gt218-write-combining.md).
     */
    V9X_HW16_WC_VRAM,
    v9x_nvidia_pat_write_combine,
    0u,                     /* screen_shadow: GDI has the engine */
    0,                      /* engine_pool */
    /* aperture_from_bar: map BAR1, not the VBE's BAR3 window. */
    1u
};

/*
 * NVIDIA GeForce G210, PCI 10DE:0A60: the same GT218 die under the id its
 * OEM boards carry (pci.ids "GT218 [GeForce G210]"), so the GeForce 210's
 * row with the id changed: the mini-VDD maps BAR0 by PMC_BOOT_0's chipset
 * (A8h), not by PCI id, and every hook below keys on the chipset or the
 * row's hooks. Without it the package stopped at fail-hardware-present on
 * GitHub 44's card (mesterak6271, 1.3.0), which runs under vbe with the
 * GeForce 210's VBE layout: 14 MiB, every mode's framebuffer at CF000000h.
 * Not run on an 0A60 by this driver.
 */
/* Not static: resolved by name in the link map by the per-object audit. */
const V9X_HW16_DEVICE v9x_gt218_g210_device = {
    0x10deu, 0x0a60u,
    "NVIDIA GeForce G210",
    "10DE", "0A60",
    "nvidia-gt218-unavailable-v1",
    "vbe-lfb",
    "directdraw-fill-copy",
    "hardware-nv50",
    0,
    v9x_gt218_fill_engine,
    V9X_GT218_FRAMEBUFFER_BAR,
    0u,                     /* packed_pitch */
    V9X_GT218_MAP_BYTES,
    v9x_gt218_reserve_offset,
    V9X_HW16_WC_VRAM,       /* the GeForce 210's, above */
    v9x_nvidia_pat_write_combine,
    0u,                     /* screen_shadow: GDI has the engine */
    0,                      /* engine_pool */
    1u                      /* aperture_from_bar */
};

/*
 * The GeForce 210's aliases: the GT218's other desktop ids, named so by
 * pci.ids, on the same terms as the G210 above. The mini-VDD's map refuses
 * a card whose PMC_BOOT_0 is not a claimed chipset, so a wrong name there
 * costs the engine, not the machine. Not surveyed and not run
 * (docs\decisions\2026-12-15-eleven-sibling-ids-claimed-unrun.md).
 */
#define V9X_GT218_ALIAS_TAIL \
    "nvidia-gt218-unavailable-v1", \
    "vbe-lfb", \
    "directdraw-fill-copy", \
    "hardware-nv50", \
    0, \
    v9x_gt218_fill_engine, \
    V9X_GT218_FRAMEBUFFER_BAR, \
    0u, \
    V9X_GT218_MAP_BYTES, \
    v9x_gt218_reserve_offset, \
    V9X_HW16_WC_VRAM, \
    v9x_nvidia_pat_write_combine, \
    0u, \
    0, \
    1u

const V9X_HW16_DEVICE v9x_gt218_0a62_device = {
    0x10deu, 0x0a62u,
    "NVIDIA GeForce 205",
    "10DE", "0A62",
    V9X_GT218_ALIAS_TAIL
};

const V9X_HW16_DEVICE v9x_gt218_0a63_device = {
    0x10deu, 0x0a63u,
    "NVIDIA GeForce 310 (0A63)",
    "10DE", "0A63",
    V9X_GT218_ALIAS_TAIL
};

const V9X_HW16_DEVICE v9x_gt218_0a66_device = {
    0x10deu, 0x0a66u,
    "NVIDIA GeForce 310 (0A66)",
    "10DE", "0A66",
    V9X_GT218_ALIAS_TAIL
};

const V9X_HW16_DEVICE v9x_gt218_0a67_device = {
    0x10deu, 0x0a67u,
    "NVIDIA GeForce 315",
    "10DE", "0A67",
    V9X_GT218_ALIAS_TAIL
};

const V9X_HW16_DEVICE v9x_gt218_0a7b_device = {
    0x10deu, 0x0a7bu,
    "NVIDIA GeForce 505",
    "10DE", "0A7B",
    V9X_GT218_ALIAS_TAIL
};

const V9X_HW16_DEVICE v9x_gt218_10c3_device = {
    0x10deu, 0x10c3u,
    "NVIDIA GeForce 8400 GS Rev. 3",
    "10DE", "10C3",
    V9X_GT218_ALIAS_TAIL
};

const V9X_HW16_DEVICE v9x_gt218_10c5_device = {
    0x10deu, 0x10c5u,
    "NVIDIA GeForce 405",
    "10DE", "10C5",
    V9X_GT218_ALIAS_TAIL
};

/*
 * NVIDIA GeForce 9500 GT, PCI 10DE:0640: a G96 (nouveau's NV96, Tesla),
 * on M-Z2T02D (docs\plans\nvidia-g96-geforce9500gt.md, Phase 3). Its VBE
 * has the GT218's layout, 14 MiB at BAR3 + 16 MiB; PMC_BOOT_0 096000C1h,
 * 256 MiB GDDR3, no BAR VM, and BAR1 held distinct writes at 16, 32, 64
 * and 128 MiB with no alias (docs\decisions\2026-11-28-g96-register-
 * probe.md), so the GT218's BAR1 map, heap and reserve apply unchanged:
 * every byte of the 128 MiB mapped is memory. The engine is the GT218's
 * channel and 2D object; the bring-up takes the chipset from PMC_BOOT_0
 * (nv50_init.c, nv50_grctx.c's pre-A0h branches). D3D and DDI 8: the
 * channel's 3D object is NV84_3D (8297h) here (nv50_chan.c picks the
 * class by chipset), and every method d3d_nv50.c and nv50_d3d.c send is
 * an NV50_3D one that class has (docs\decisions\2026-11-28-g96-
 * direct3d.md). FLIP: this VBIOS (62.94.2C.00.91) sets the start address with the
 * GT218's code instruction for instruction - its 4F07 handler at
 * C000:94B2 calls a writer at C000:6D8B that splits the dword address
 * into CR0C/CR0D/CR35/CR34, and its int 10h entry opens CR3F with 57h -
 * so eng_nv50.c's flip applies unchanged (docs\decisions\
 * 2026-11-28-g96-flips-from-the-vbios.md).
 */
static void v9x_g96_fill_engine(unsigned long framebuffer_linear_base,
                                unsigned long *control_linear_base,
                                unsigned long *mapped_aperture_bytes,
                                unsigned long *engine_type,
                                unsigned long *engine_caps,
                                unsigned long *gtt_linear_base,
                                unsigned long *ring_linear_base,
                                unsigned long *ring_bytes)
{
    (void)framebuffer_linear_base;
    if (v9x_tesla_map_bar0(control_linear_base, mapped_aperture_bytes,
                           engine_type, engine_caps, gtt_linear_base,
                           ring_linear_base, ring_bytes) == 0ul) {
        return;
    }
    *engine_caps = V9X_DD_ENGINE_CAP_SOLID_FILL |
                   V9X_DD_ENGINE_CAP_SCREEN_COPY |
                   V9X_DD_ENGINE_CAP_FLIP |
                   V9X_DD_ENGINE_CAP_D3D |
                   V9X_DD_ENGINE_CAP_D3D_DDI8;
}

/* Not static: resolved by name in the link map by the per-object audit. */
const V9X_HW16_DEVICE v9x_g96_device = {
    0x10deu, 0x0640u,
    "NVIDIA GeForce 9500 GT",
    "10DE", "0640",
    "nvidia-g96-unavailable-v1",
    "vbe-lfb",
    "directdraw-fill-copy",
    "hardware-nv50",
    0,
    v9x_g96_fill_engine,
    V9X_GT218_FRAMEBUFFER_BAR,
    0u,                     /* packed_pitch */
    V9X_GT218_MAP_BYTES,
    v9x_gt218_reserve_offset,
    V9X_HW16_WC_VRAM,
    v9x_nvidia_pat_write_combine,
    0u,                     /* screen_shadow: GDI has the engine */
    0,                      /* engine_pool */
    1u                      /* aperture_from_bar */
};

/*
 * NVIDIA GeForce 9800 GT, a G92 (nouveau's NV92, chipset 92h), under the
 * four ids pci.ids gives that name. Not surveyed and not run (docs\issues\
 * 2026-12-25-9800-gt-installed-as-9500-gt.md): the 9500 GT's row on the
 * grounds that the engine code takes the chipset from PMC_BOOT_0 and the
 * shader clusters and memory partitions from PBUS 1540h. Assumed, as for
 * the GT218's aliases: 128 MiB of linear BAR1 and the G96's VBE layout.
 *
 * No FLIP: the flip writes the VGA start address and CR3F as the GT218's
 * and G96's own BIOSes do, and this card's BIOS has not been read. Until it
 * is, DirectDraw presents with the copy, as the GT218 did before its flips.
 */
static void v9x_g92_fill_engine(unsigned long framebuffer_linear_base,
                                unsigned long *control_linear_base,
                                unsigned long *mapped_aperture_bytes,
                                unsigned long *engine_type,
                                unsigned long *engine_caps,
                                unsigned long *gtt_linear_base,
                                unsigned long *ring_linear_base,
                                unsigned long *ring_bytes)
{
    v9x_g96_fill_engine(framebuffer_linear_base, control_linear_base,
                        mapped_aperture_bytes, engine_type, engine_caps,
                        gtt_linear_base, ring_linear_base, ring_bytes);
    *engine_caps &= ~V9X_DD_ENGINE_CAP_FLIP;
}

#define V9X_G92_TAIL \
    "nvidia-g92-unavailable-v1", \
    "vbe-lfb", \
    "directdraw-fill-copy", \
    "hardware-nv50", \
    0, \
    v9x_g92_fill_engine, \
    V9X_GT218_FRAMEBUFFER_BAR, \
    0u, \
    V9X_GT218_MAP_BYTES, \
    v9x_gt218_reserve_offset, \
    V9X_HW16_WC_VRAM, \
    v9x_nvidia_pat_write_combine, \
    0u, \
    0, \
    1u

const V9X_HW16_DEVICE v9x_g92_device = {
    0x10deu, 0x0605u,
    "NVIDIA GeForce 9800 GT",
    "10DE", "0605",
    V9X_G92_TAIL
};

const V9X_HW16_DEVICE v9x_g92_0601_device = {
    0x10deu, 0x0601u,
    "NVIDIA GeForce 9800 GT (0601)",
    "10DE", "0601",
    V9X_G92_TAIL
};

const V9X_HW16_DEVICE v9x_g92_0614_device = {
    0x10deu, 0x0614u,
    "NVIDIA GeForce 9800 GT (0614)",
    "10DE", "0614",
    V9X_G92_TAIL
};

const V9X_HW16_DEVICE v9x_g92_0414_device = {
    0x10deu, 0x0414u,
    "NVIDIA GeForce 9800 GT (0414)",
    "10DE", "0414",
    V9X_G92_TAIL
};
