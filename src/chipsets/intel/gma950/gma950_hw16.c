#include "velocity9x/hw16.h"
#include "velocity9x/intel_gma.h"
#include "velocity9x/i9xx_vbuf.h"
#include "velocity9x/engine_abi.h"
#include "velocity9x/pat.h"

/*
 * The two linear windows the mini-VDD has already mapped: BAR0 and BAR3.
 *
 * Declared here rather than in a shared header because this is the only
 * caller. Returns non-zero with both written, or zero with both zeroed.
 */
extern unsigned short __far __pascal V9xMiniI9xxEngineMap(
    unsigned long __far *bar0, unsigned long __far *bar3);

/*
 * Enable the ring and report where it is.
 *
 * Asked for HERE rather than by the 32-bit side, which has no way to reach
 * the mini-VDD at all: the HAL talks to this driver only through the shared
 * block. It also must not derive the address - it did once, from the already
 * reduced fb.vram_bytes, and landed inside the DirectDraw heap.
 *
 * gmadr is BAR2, read fresh from PCI config just before the call: the
 * mini-VDD maps the ring through it. It was a constant there, the netbook's
 * D0000000, which on the 915GM survey is BAR0 - the register file.
 */
extern unsigned short __far __pascal V9xMiniI9xxRingOpen(
    unsigned long gmadr, unsigned long reserve,
    unsigned long __far *base, unsigned long __far *bytes);

/* runtime.asm, the mini-VDD's PAT verbs (include\velocity9x\pat.h). */
extern unsigned short __far __pascal V9xMiniPatInfo(
    unsigned long __far *low, unsigned long __far *high,
    unsigned short __far *flags);
extern unsigned short __far __pascal V9xMiniPatCover(
    unsigned long linear, unsigned long bytes, unsigned long old_high,
    unsigned long new_high, unsigned long __far *pages,
    unsigned long __far *back, unsigned short __far *why);

/* What V9xMiniI9xxRingOpen maps from the reserve's start: the ring, its
 * batches and their vertices (loader.asm, V9X_I9XX_RESERVE_BYTES_TOTAL). */
#define V9X_I9XX_RESERVE_MAP_BYTES 0x00100000ul

/* Fresh BAR2, BAR3, BSM and GGC reads into the globals below; non-zero when
 * every read validated (runtime.asm). Read-only config access. */
extern unsigned short __far __pascal V9xPciReadIntelGttConfig(void);
extern unsigned long v9x_i9xx_gmadr_bar2;
extern unsigned long v9x_vbe_vram_bytes;

/*
 * Whether this boot may touch the ring at all. Data, not a call, so no
 * segment crossing: it is set once by v9x_intel_boot_arm_prepare at
 * DriverInit, which is strictly before DDRAW asks for this descriptor.
 *
 * Declared here alongside the two verbs it governs rather than in intel16.h,
 * which exists for the CALLS that cross into I9XXCODE - the compact model
 * addresses all data far already. intel_exec16.c and intel_ring16.c extern
 * v9x_intel_boot_arm_latch the same way.
 */
extern unsigned short v9x_intel_runtime3d_allowed;
extern unsigned short v9x_intel_flip_allowed;
extern unsigned short v9x_intel_async_submit_allowed;

/*
 * Why the last descriptor call did or did not claim Direct3D.
 *
 * Added because a boot could not be read. On 2026-09-16 the netbook came up
 * with IntelRuntime3D=1 and Direct3DMode=none, and nothing on disk said which
 * of four things had happened: the mapping verb refused, it returned a half
 * mapping, the permission was clear, or the ring refused. Every one of those
 * produces the same absent capability and the same silent page.
 *
 * The strings are the chip module's, published by intel_hw16.c as
 * EngineStatus= beside the other per-chip words. They are deliberately
 * mechanical rather than descriptive: each names the step that stopped, so a
 * capture answers "which" without anyone having to infer it.
 */
static const char *v9x_gma950_engine_status = "not-called";

/*
 * The texture pool, for dd16.c (V9X_HW16_DEVICE.engine_pool). A near
 * function in this segment reading what intel_pool16.c, in LEAFCODE, left
 * in data: a hook slot must not hold a function in another code segment
 * (velocity9x\intel16.h).
 */
extern unsigned long v9x_intel_pool_offset;
extern unsigned long v9x_intel_pool_bytes;

static unsigned long v9x_gma950_engine_pool(unsigned long *bytes)
{
    /* Gen3 draws vertices from the end of a full-size pool
     * (velocity9x\i9xx_vbuf.h), so the heap stops short of it. */
    *bytes = V9X_I9XX_POOL_HEAP_BYTES(v9x_intel_pool_bytes);
    return v9x_intel_pool_offset;
}

/* The GM965's: Gen4 draws from its own reserve and gives textures all. */
static unsigned long v9x_gm965_engine_pool(unsigned long *bytes)
{
    *bytes = v9x_intel_pool_bytes;
    return v9x_intel_pool_offset;
}

const char *v9x_gma950_engine_status_text(void)
{
    return v9x_gma950_engine_status;
}

/*
 * Whether the last reserve_video_memory call found no room for a reserve and
 * gave the whole of video memory to the heap. The ring must not open then:
 * its pages would be the heap's.
 */
static unsigned short v9x_gma950_reserve_refused;

/*
 * Where the reserve starts for this much usable video memory, or 0 when there
 * is no room for one above the visible surface.
 *
 * ONE calculation for both of its consumers: the heap boundary below, which
 * dd16.c publishes as fb.vram_bytes and from which the HAL places the status
 * page and every breadcrumb, and the ring the descriptor opens. They were two
 * until 2026-10-20 - the heap followed the VBE size and the ring sat at a
 * build-time 0x6B0000 - and agreed only on parts reporting 0x7B0000. Pineview
 * reports 0x7F0000 (docs\decisions\2026-10-20-pineview-tommo33-tier0.md).
 *
 * Physical BSM is irrelevant to the offset, so zero is the honest base. The
 * first-write path independently checks the measured BSM before it may use
 * the physical fields.
 */
static unsigned long v9x_gma950_ring_reserve(unsigned long usable_bytes,
                                             unsigned long visible_bytes)
{
    struct v9x_i9xx_sandbox_layout layout;

    if (v9x_i9xx_sandbox_calculate(usable_bytes, 0ul, &layout) !=
            V9X_STATUS_OK ||
        layout.heap_bytes < visible_bytes) {
        return 0ul;
    }
    return layout.reserve_offset;
}

unsigned long v9x_gma950_reserve_video_memory(
    unsigned long usable_bytes, unsigned long visible_bytes)
{
    unsigned long reserve;

    /* The heap ends where the reserve begins (i9xx_ring.c: heap_bytes is
     * reserve_offset). */
    reserve = v9x_gma950_ring_reserve(usable_bytes, visible_bytes);
    if (reserve == 0ul) {
        v9x_gma950_reserve_refused = 1u;
        return usable_bytes;
    }
    v9x_gma950_reserve_refused = 0u;
    return reserve;
}

/*
 * Write-combining through the page attribute table, for a BIOS that leaves
 * the MTRRs no room: the HD 4600's route (hsw_hw16.c,
 * docs\decisions\2026-10-28-haswell-pat-write-combining.md) on Gen3 to Gen5.
 *
 * An Acer Aspire 4740 (Ironlake mobile, GitHub issue 28) uses all eight
 * MTRR pairs, so its boot record reads MtrrWrite=refused (NO_SLOT) and every
 * CPU store to the aperture went uncached. On the desktop Ironlake the same
 * stores write-combined took 3DMark 2000 from 1246 to 2909
 * (docs\decisions\2026-10-25-ironlake-write-combining.md).
 *
 * Two mappings carry those stores, as on Haswell: the driver's DPMI
 * mapping of the aperture (framebuffer, heap, the texture pool where there
 * is one), typed when enable16.c's MTRR step refuses, and the mini-VDD's
 * mapping of the ring reserve (the ring, batches, vertices), typed when the
 * descriptor next opens the ring. The ring may open before or after the
 * aperture's plan is made, so the reserve is covered on whichever
 * descriptor call comes after both.
 *
 * pat_high is IA32_PAT's high dword once the aperture is covered, and the
 * licence for the reserve; zero before or after a refusal. The submit path
 * drains before RING_TAIL and each flip already, as it does under the MTRR.
 */
static unsigned long v9x_i9xx_pat_high;
static unsigned long v9x_i9xx_pat_reserve;
static void (*v9x_i9xx_pat_write)(const char *key, const char *value);

/* Eight uppercase hex digits into a caller-owned buffer of at least 8. */
static void v9x_i9xx_format_hex32(char *text, unsigned long value)
{
    static const char digits[] = "0123456789ABCDEF";
    unsigned short i;

    for (i = 0u; i < 8u; ++i) {
        text[i] = digits[(unsigned short)(value >> (28u - 4u * i)) & 0xfu];
    }
}

/* key = head, eight hex digits, mid, eight hex digits. */
static void v9x_i9xx_pat_record(const char *key, const char *head,
                                unsigned long first, const char *mid,
                                unsigned long second)
{
    char text[48];
    unsigned short at = 0u;

    if (v9x_i9xx_pat_write == 0) {
        return;
    }
    while (*head != '\0') {
        text[at++] = *head++;
    }
    v9x_i9xx_format_hex32(text + at, first);
    at += 8u;
    while (*mid != '\0') {
        text[at++] = *mid++;
    }
    v9x_i9xx_format_hex32(text + at, second);
    at += 8u;
    text[at] = '\0';
    v9x_i9xx_pat_write(key, text);
}

/* Cover one mapping under a plan already made; 1 when it is covered. */
static unsigned short v9x_i9xx_pat_cover(const char *key,
                                         unsigned long linear,
                                         unsigned long bytes,
                                         const struct v9x_pat_plan *plan)
{
    unsigned long pages = 0ul;
    unsigned long back = 0ul;
    unsigned short why = 0u;

    if (V9xMiniPatCover(linear, bytes, plan->old_high, plan->new_high,
                        &pages, &back, &why) == 0u) {
        v9x_i9xx_pat_record(key, "why=", (unsigned long)why, " hi=", back);
        return 0u;
    }
    v9x_i9xx_pat_record(key, "ok pages=", pages, " hi=", back);
    return 1u;
}

/*
 * The ring reserve's mapping, once the aperture is covered; once per
 * mapping, since V9xMiniI9xxRingOpen hands the same one back each session.
 * Under the aperture's plan, with entry 4 already WC; ring 0 re-checks the
 * range.
 */
static void v9x_i9xx_pat_cover_reserve(unsigned long reserve)
{
    struct v9x_pat_plan plan;

    if (v9x_i9xx_pat_high == 0ul || reserve == 0ul ||
        reserve == v9x_i9xx_pat_reserve) {
        return;
    }
    v9x_i9xx_pat_reserve = reserve;
    plan.old_high = v9x_i9xx_pat_high;
    plan.new_high = v9x_i9xx_pat_high;
    (void)v9x_i9xx_pat_cover("PatReserve", reserve,
                             V9X_I9XX_RESERVE_MAP_BYTES, &plan);
}

/* V9X_HW16_DEVICE.write_combine_fallback: the aperture mapping. The rows
 * that take it have write_combine 1, a mapping inside GMADR. */
static void v9x_i9xx_write_combine(unsigned long linear, unsigned long bytes,
                                   unsigned short mtrr_reason,
                                   void (*write)(const char *key,
                                                 const char *value))
{
    struct v9x_pat_plan plan;
    unsigned long low = 0ul;
    unsigned long high = 0ul;
    unsigned short flags = 0u;

    v9x_i9xx_pat_write = write;
    (void)V9xMiniPatInfo(&low, &high, &flags);
    if (v9x_pat_plan_wc(mtrr_reason, flags, high, linear, bytes,
                        &plan) == V9X_FALSE) {
        v9x_i9xx_pat_record("PatWrite", "plan=", (unsigned long)plan.reason,
                            " hi=", high);
        return;
    }
    if (v9x_i9xx_pat_cover("PatWrite", linear, bytes, &plan) != 0u) {
        v9x_i9xx_pat_high = plan.new_high;
    }
}

/*
 * The Gen3 engine descriptor.
 *
 * Unlike every chip before it, this one cannot derive its control window from
 * the framebuffer base. The ViRGE's is the framebuffer BAR plus 16 MiB; Gen3's
 * registers are in BAR0 and its page table in BAR3, two independent regions
 * that this project has measured to move between DOS and Windows on the same
 * machine. So both come from the mini-VDD, which mapped them during the
 * capture and GTT paths, and neither is computed here.
 *
 * D3D is claimed only with a ring (below). Caps published against an engine
 * that cannot submit is the exact failure V9X_D3D_ENGINE_OPS gained its
 * `ready` member to prevent: every call accepted, every HRESULT a success,
 * and nothing on the screen.
 *
 * The type is set even without the claim, which matters. Leaving it NONE would make
 * v9x_d3d_publish_engine fall through to its default - the binary's one
 * hardware engine, which is the ViRGE - so a Gen3 part would resolve an S3
 * engine at the point in DriverInit where engine_type is normally unreadable.
 * Naming the type is what keeps that from happening.
 *
 * Nothing is advertised on a failed mapping. A descriptor carrying a type and
 * no aperture would be a chip claiming an engine it cannot reach.
 */
static void v9x_gma950_fill_engine(unsigned long framebuffer_linear_base,
                                   unsigned long *control_linear_base,
                                   unsigned long *mapped_aperture_bytes,
                                   unsigned long *engine_type,
                                   unsigned long *engine_caps,
                                   unsigned long *gtt_linear_base,
                                   unsigned long *ring_linear_base,
                                   unsigned long *ring_bytes)
{
    unsigned long bar0 = 0ul;
    unsigned long bar3 = 0ul;
    unsigned long ring = 0ul;
    unsigned long ring_size = 0ul;
    unsigned long reserve;

    (void)framebuffer_linear_base;
    *control_linear_base = 0ul;
    *mapped_aperture_bytes = 0ul;
    *gtt_linear_base = 0ul;
    *ring_linear_base = 0ul;
    *ring_bytes = 0ul;
    *engine_type = V9X_DD_ENGINE_TYPE_NONE;
    *engine_caps = 0ul;

    v9x_gma950_engine_status = "map-refused";
    if (V9xMiniI9xxEngineMap(&bar0, &bar3) == 0u) {
        return;
    }
    v9x_gma950_engine_status = "map-incomplete";
    if (bar0 == 0ul || bar3 == 0ul) {
        /* The verb promises both or neither, and this is the caller not
         * taking that on trust: a half-mapped engine is the one state where
         * submitting would reach a window nobody mapped. */
        return;
    }

    /*
     * The ring, brought up once here rather than on a draw - and ONLY with
     * this boot's permission.
     *
     * RingOpen is a card-state write: it sets RING_START and RING_CTL on a
     * boot that carries no arm token, which is a thing nothing in this driver
     * had ever done before 2026-09-16. Reaching it merely because the BARs
     * mapped would have put the one register sequence that can start a GPU
     * fetching behind no permission at all, on every DirectDraw session, with
     * no way to stop it from DOS after a hang. That last part is what makes it
     * a defect rather than a preference.
     *
     * Its absence is not fatal to the descriptor - the windows are still worth
     * publishing, and the engine reports itself not ready without a ring
     * rather than submitting to one that is not there.
     */
    /*
     * The refusals ahead of RingOpen are about WHERE the ring goes, and all
     * run before it because RingOpen writes RING_START.
     *
     * The ring opens at the reserve the heap boundary was computed from, so
     * the two cannot disagree. The input is v9x_vbe_vram_bytes, the figure
     * dd16.c passes the reserve hook. With none yet - the earliest calls run
     * before 4F00h, when the windows are not mapped either - there is no
     * reserve to place, and a later call opens the ring. A hook that found no
     * room for a reserve gave its pages to the heap, so the ring stays shut.
     */
    reserve = v9x_gma950_ring_reserve(v9x_vbe_vram_bytes, 0ul);
    if (v9x_intel_runtime3d_allowed == 0u) {
        v9x_gma950_engine_status = "runtime3d-not-permitted";
    } else if (v9x_vbe_vram_bytes == 0ul) {
        v9x_gma950_engine_status = "vbe-size-unread";
    } else if (reserve == 0ul || v9x_gma950_reserve_refused != 0u) {
        v9x_gma950_engine_status = "reserve-refused";
    } else if (V9xPciReadIntelGttConfig() == 0u ||
               v9x_i9xx_gmadr_bar2 == 0ul) {
        v9x_gma950_engine_status = "gmadr-unread";
    } else if (V9xMiniI9xxRingOpen(v9x_i9xx_gmadr_bar2, reserve, &ring,
                                   &ring_size) == 0u) {
        v9x_gma950_engine_status = "ring-refused";
    } else if (ring == 0ul || ring_size == 0ul) {
        v9x_gma950_engine_status = "ring-incomplete";
    } else {
        v9x_gma950_engine_status = "d3d-claimed";
        v9x_i9xx_pat_cover_reserve(ring);
        *ring_linear_base = ring;
        *ring_bytes = ring_size;
    }

    *control_linear_base = bar0;
    *mapped_aperture_bytes = V9X_I9XX_MMIO_BYTES;
    *gtt_linear_base = bar3;
    *engine_type = V9X_DD_ENGINE_TYPE_INTEL_GEN3;
    /*
     * DIRECT3D IS CLAIMED, from 2026-09-16.
     *
     * Authorised by the sustained-3D amendment to the errata gate, which was
     * asked for explicitly and which records what it gives up: no draw bound,
     * no combined-CRC gate, no one-shot token, and a hang that names a frame
     * nobody can reconstruct. The decoder's allowlist is what stands in their
     * place, and it runs on every stream this engine builds.
     *
     * Only claimed when the mapping AND the ring came up, which in turn needs
     * this boot's IntelRuntime3D permission. An engine advertised without a
     * ring would accept every call and draw nothing, which is the failure the
     * ops table's `ready` member exists to prevent - and a capability is
     * checked before `ready` is ever consulted.
     *
     * The permission is tested again here rather than inferred from the ring
     * address being non-zero. The two are the same fact today only because the
     * gate above is the only writer of that address; a capability that says
     * "an application may drive this engine" should not rest on that staying
     * true.
     *
     * No 2D bit is needed for DirectDraw fills and copies: the HAL routes
     * those by engine_type to engines\eng_i9xx.c, which falls back to the
     * CPU without a ring. FLIP is claimed below; the VBIOS keeps the mode.
     */
    if (v9x_intel_runtime3d_allowed != 0u && *ring_linear_base != 0ul) {
        /* DDI 8 with the Gen3 engine's pixel shaders (docs\plans\gen3-
         * ps11-pixel-shaders.md, 5f): dd16.c sets GETDRIVERINFO2 on it,
         * without which DirectX 8 programs never see the driver's
         * D3DCAPS8. Vertex processing stays the runtime's, as it is at
         * Haswell's DDI 8. The Gen4 and Gen5 wrappers below take it off:
         * their engine runs no pixel shaders. */
        *engine_caps = V9X_DD_ENGINE_CAP_D3D | V9X_DD_ENGINE_CAP_D3D_DDI8;
        if (v9x_intel_async_submit_allowed != 0u) {
            *engine_caps |= V9X_DD_ENGINE_CAP_ASYNC_SUBMIT;
        }
    }
    /*
     * FLIP, from 2026-09-17, unless this boot's IntelFlip reads 0 (on by
     * default from 2026-09-18).
     *
     * The HAL moves the scanout through the live pipe's plane base register
     * and reads the pipe's display line for the retrace (engines\
     * i9xx_scanout.c); both need only the control window, which is mapped
     * by this point. Without the bit the HAL declines every Flip and
     * DirectDraw copies each frame with the CPU, which is intel56's flicker.
     * Independent of the ring: a flip is a display write, not an engine one.
     *
     * Measured intel62 through intel66: the write moves the scanout and the
     * line register sweeps; what remains open is where the base takes
     * effect relative to the retrace (the issue record).
     */
    if (v9x_intel_flip_allowed != 0u) {
        *engine_caps |= V9X_DD_ENGINE_CAP_FLIP;
        /* Through the ring whenever there is a ring to put it in - the
         * default from 2026-09-18, no key; the HAL checks the ring again
         * at the flip and falls back to the register write without one. */
        if (*ring_linear_base != 0ul) {
            *engine_caps |= V9X_DD_ENGINE_CAP_FLIP_RING;
        }
    }
}

/*
 * The 915GM: the 945's descriptor, plus the one difference the HAL has to
 * know about. MAP_STATE carries no layout bit Mesa ever sets, and with it
 * clear a 945 samples levels in the i945 arrangement while a 915 samples them
 * stacked (gallium i915_resource_texture.c, i915_texture_layout_2d against
 * i945_texture_layout_2d, chosen by is_i945). The bit says which to place.
 */
static void v9x_gma900_fill_engine(unsigned long framebuffer_linear_base,
                                   unsigned long *control_linear_base,
                                   unsigned long *mapped_aperture_bytes,
                                   unsigned long *engine_type,
                                   unsigned long *engine_caps,
                                   unsigned long *gtt_linear_base,
                                   unsigned long *ring_linear_base,
                                   unsigned long *ring_bytes)
{
    v9x_gma950_fill_engine(framebuffer_linear_base, control_linear_base,
                           mapped_aperture_bytes, engine_type, engine_caps,
                           gtt_linear_base, ring_linear_base, ring_bytes);
    if (*engine_type == V9X_DD_ENGINE_TYPE_INTEL_GEN3) {
        *engine_caps |= V9X_DD_ENGINE_CAP_I9XX_MIP_STACKED;
    }
}

/*
 * Pineview: the 945's descriptor, and the 945's mip layout (gallium sets
 * is_i945 for both Pineview ids), plus the one display difference the HAL
 * acts on. Its watermarks are DSPFW1/DSPFW3 self-refresh fields, which i915
 * programs in pnv_update_wm without ever writing FW_BLC, so the HAL must
 * leave FW_BLC alone.
 */
static void v9x_gma3150_fill_engine(unsigned long framebuffer_linear_base,
                                    unsigned long *control_linear_base,
                                    unsigned long *mapped_aperture_bytes,
                                    unsigned long *engine_type,
                                    unsigned long *engine_caps,
                                    unsigned long *gtt_linear_base,
                                    unsigned long *ring_linear_base,
                                    unsigned long *ring_bytes)
{
    v9x_gma950_fill_engine(framebuffer_linear_base, control_linear_base,
                           mapped_aperture_bytes, engine_type, engine_caps,
                           gtt_linear_base, ring_linear_base, ring_bytes);
    if (*engine_type == V9X_DD_ENGINE_TYPE_INTEL_GEN3) {
        *engine_caps |= V9X_DD_ENGINE_CAP_I9XX_NO_FW_BLC;
    }
}

/*
 * The GM965's GMA X3100 (Gen4): the 945's descriptor for the ring and the
 * blits, and nothing else of the Gen3 engine.
 *
 * What carries over, by the 965 PRM: the ring registers at 2030h, and the
 * commands the 2D path builds - XY_COLOR_BLT and XY_SRC_COPY_BLT on the
 * render ring (no separate blitter ring before Gen6), MI_FLUSH, MI_NOOP and
 * the 1x1 colour-blit breadcrumb into the status page. The GTT window is
 * found by V9xPciReadIntelGttConfig in BAR0 instead of BAR3.
 *
 * D3D is the Gen4 engine's (d3d_g4.c), not the Gen3 one: Gen4 deleted the
 * Gen3 3D command set for a URB pipeline with EU kernels. The I9XX_GEN4
 * bit says so to the HAL, which selects by it.
 *
 * FLIP is the register flip, which the HAL makes through DSPxSURF and
 * DSPxLINOFF on this bit, without the Gen3 FW_BLC write (i9xx_scanout.c).
 * FLIP_RING stays: the 915 packet i9xx_flip.c builds is a valid Gen4
 * synchronous MI_DISPLAY_FLIP without the optional panel fitter dword (965
 * PRM Vol 1 9.5), and the HAL sends it only when LINOFF needs no change.
 * ASYNC_SUBMIT stays: it is how blits queue on the ring.
 */
static void v9x_gm965_fill_engine(unsigned long framebuffer_linear_base,
                                  unsigned long *control_linear_base,
                                  unsigned long *mapped_aperture_bytes,
                                  unsigned long *engine_type,
                                  unsigned long *engine_caps,
                                  unsigned long *gtt_linear_base,
                                  unsigned long *ring_linear_base,
                                  unsigned long *ring_bytes)
{
    v9x_gma950_fill_engine(framebuffer_linear_base, control_linear_base,
                           mapped_aperture_bytes, engine_type, engine_caps,
                           gtt_linear_base, ring_linear_base, ring_bytes);
    /* Gen4's Direct3D (d3d_g4.c) runs no pixel shaders: no DDI 8. */
    *engine_caps &= ~V9X_DD_ENGINE_CAP_D3D_DDI8;
    if (*engine_type == V9X_DD_ENGINE_TYPE_INTEL_GEN3) {
        *engine_caps |= V9X_DD_ENGINE_CAP_I9XX_GEN4;
    }
}

/*
 * The G45's GMA X4500 and the Q45's GMA 4500 (G4x, Gen4.5): the GM965's
 * engine, from two DOS surveys and the G45 PRM, with nothing run on either
 * (docs\decisions\2026-10-23-g4x-gma4500-from-surveys.md). The GM45's GMA
 * 4500MHD takes the same hook, from one survey and nothing run
 * (docs\decisions\2026-11-04-gm45-gl40-from-a-survey.md).
 *
 * What differs from the GM965 lives outside this hook: the GTT at BAR0 +
 * 2 MiB (V9xPciReadIntelGttConfig), and two 3D encodings g4_3d.c builds for
 * V9X_G4_GEN45, which the HAL chooses on the I9XX_G4X bit. The display is
 * the 965's, with no PCH, so I9XX_GEN4 stays and so do FLIP_RING and the
 * FW_BLC omission; I9XX_GEN5's register omissions are Ironlake's and do not
 * apply.
 */
static void v9x_g4x_fill_engine(unsigned long framebuffer_linear_base,
                                unsigned long *control_linear_base,
                                unsigned long *mapped_aperture_bytes,
                                unsigned long *engine_type,
                                unsigned long *engine_caps,
                                unsigned long *gtt_linear_base,
                                unsigned long *ring_linear_base,
                                unsigned long *ring_bytes)
{
    v9x_gm965_fill_engine(framebuffer_linear_base, control_linear_base,
                          mapped_aperture_bytes, engine_type, engine_caps,
                          gtt_linear_base, ring_linear_base, ring_bytes);
    if (*engine_type == V9X_DD_ENGINE_TYPE_INTEL_GEN3) {
        *engine_caps |= V9X_DD_ENGINE_CAP_I9XX_G4X;
    }
}

/*
 * Ironlake's HD Graphics (Gen5): the GM965's start - the 945's descriptor for
 * the ring and the blits, and nothing else of the Gen3 engine.
 *
 * What carries over: the render ring at 2030h (Ironlake PRM Vol 1 Part 3
 * 1.1.5) and the 2D path's commands on it; Gen5 has no blitter ring either.
 * The GTT window is found by V9xPciReadIntelGttConfig at BAR0 + 2 MiB.
 *
 * FLIP is the register flip through DSPxSURF and DSPxLINOFF, as on Gen4,
 * with the I9XX_GEN5 bit telling the HAL which Gen3 display registers this
 * part does not have (engine_abi.h).
 *
 * D3D is the Gen4 engine's (d3d_g4.c) with its Gen5 encodings, chosen by
 * the same I9XX_GEN5 bit: Gen5 keeps Gen4's URB pipeline and EU kernels,
 * and moves a handful of command lengths and the send descriptor
 * (docs\decisions\2026-10-22-ironlake-direct3d.md). Claimed, as on every
 * part here, only with a ring and this boot's IntelRuntime3D.
 *
 * What is withheld, and why:
 *  - FLIP_RING. The HAL's ring flip completes on the Gen3 ISR's pending
 *    bit, and Ironlake's display interrupts are DEISR at 44000h instead.
 * ASYNC_SUBMIT stays: it is how blits queue on the ring.
 */
static void v9x_ilk_fill_engine(unsigned long framebuffer_linear_base,
                                unsigned long *control_linear_base,
                                unsigned long *mapped_aperture_bytes,
                                unsigned long *engine_type,
                                unsigned long *engine_caps,
                                unsigned long *gtt_linear_base,
                                unsigned long *ring_linear_base,
                                unsigned long *ring_bytes)
{
    v9x_gma950_fill_engine(framebuffer_linear_base, control_linear_base,
                           mapped_aperture_bytes, engine_type, engine_caps,
                           gtt_linear_base, ring_linear_base, ring_bytes);
    *engine_caps &= ~(V9X_DD_ENGINE_CAP_FLIP_RING |
                      V9X_DD_ENGINE_CAP_D3D_DDI8);
    if (*engine_type == V9X_DD_ENGINE_TYPE_INTEL_GEN3) {
        *engine_caps |= V9X_DD_ENGINE_CAP_I9XX_GEN5;
    }
}

/* Exact physical target. The aperture hook remains absent: this family takes
 * the engine only, and the VBIOS keeps the display. */
const V9X_HW16_DEVICE v9x_gma950_device = {
    0x8086u, 0x27aeu,
    "Intel GMA 950 (945GSE)",
    "8086", "27AE",
    "intel-gen3-mmio-fingerprint-v1",
    "vbe-lfb",
    /*
     * DirectDraw fills and copies on the Gen3 blitter through the ring
     * (engines\eng_i9xx.c, since 2026-09-25), and page flips through the
     * ring or the plane base. It was null - "no 2D acceleration" - for a
     * week after the blits landed, so the settings page called DirectDraw
     * software emulation on the netbook (2026-10-04). The S3 word, because
     * it means the same thing there: fill and copy on the engine, flip and
     * vblank. GDI stays the DIB engine's; this word is DirectDraw only.
     * Like the Direct3D word below it says what the chip has: a boot with
     * no ring falls back to CPU blits and still publishes it.
     */
    "directdraw-fill-blt",
    /*
     * The chip's word for the engine it carries, and it was null until
     * 2026-09-16 - one line below a capability claiming Direct3D.
     *
     * This string is STATIC and says what the silicon has, not what this boot
     * permits. The two are separate on purpose: what the settings page offers
     * is a property of the card, while whether the engine may run is
     * IntelRuntime3D and the ring, and the resolved answer reaches the page
     * through Direct3DMode= instead. Conflating them would have made the
     * Hardware entry appear and disappear between boots.
     *
     * Left null, the property page offered Software and Disabled only: the
     * chip whose engine this driver had just spent three boots measuring was
     * the one card that could not be asked to use it. Photographed on the
     * netbook 2026-09-16, build 9655778.
     */
    "hardware-gen3",
    0,
    v9x_gma950_fill_engine,
    /* VBE reports the framebuffer in GMADR BAR2. */
    2u,
    0u,
    /*
     * 64 MiB of GMADR, not the family's 16: the texture pool's 32 MiB sits
     * above the 8 MiB stolen run, and the CPU writes it only through the
     * aperture (docs\decisions\2026-11-12-intel-gen3-texture-pool-
     * decisions.md). A power of two so one MTRR still covers the mapping.
     * The heap does not grow with it: VBE's 7.4 MiB bounds it.
     */
    0x04000000ul,
    0,
    /*
     * Write-combined: the 16 MiB mapping of the 256 MiB GMADR, through
     * which the CPU writes every surface, the ring and its inline vertices.
     * Uncached, the netbook wrote it at 105.5 MB/s (dispbench FbWrite,
     * 2026-10-25); the drains before each RING_TAIL and display flip are in
     * the HAL (docs\decisions\2026-10-25-intel-gen3-write-combining.md).
     * The GMA 900 and GMA 3150 below are the same design and take it too.
     */
    1u,
    /* PAT when the BIOS's ranges leave no MTRR (v9x_i9xx_write_combine). */
    v9x_i9xx_write_combine,
    0u,
    /* The texture pool intel_pool16.c mapped at Enable, if any. */
    v9x_gma950_engine_pool
};

/*
 * The 945GSE's aliases: the GMA 950 of the laptop 945GM/GMS and 940GML/
 * 943GML (27A2) and of the desktop 945G/GZ/GC (2772). Entries of their own
 * because the PCI scan matches one per id and V9XHW.INI names the part the
 * machine has. i915 and Mesa give the three ids one set of rules (is_i945,
 * FW_BLC, a physical cursor address), so the rows are the 945GSE's. Not
 * surveyed and not run (docs\decisions\2026-12-15-eleven-sibling-ids-
 * claimed-unrun.md).
 */
#define V9X_GMA950_ALIAS_TAIL \
    "intel-gen3-mmio-fingerprint-v1", \
    "vbe-lfb", \
    "directdraw-fill-blt", \
    "hardware-gen3", \
    0, \
    v9x_gma950_fill_engine, \
    2u, \
    0u, \
    0x04000000ul, \
    0, \
    1u, \
    v9x_i9xx_write_combine, \
    0u, \
    v9x_gma950_engine_pool

const V9X_HW16_DEVICE v9x_gma950_mobile_device = {
    0x8086u, 0x27a2u,
    "Intel GMA 950 (945GM)",
    "8086", "27A2",
    V9X_GMA950_ALIAS_TAIL
};

const V9X_HW16_DEVICE v9x_gma950_desktop_device = {
    0x8086u, 0x2772u,
    "Intel GMA 950 (945G)",
    "8086", "2772",
    V9X_GMA950_ALIAS_TAIL
};

/*
 * The 915GM's GMA 900. Its BARs, stolen-memory decode, BSM and VBE size match
 * the 945GSE's in the one survey there is
 * (docs\probe\references\lenovo-3000-c100-915gm-vgasurv-2026-10-07.ini);
 * the engine has run on two since (M-NGMX0T, M-8Z30ST).
 */
const V9X_HW16_DEVICE v9x_gma900_device = {
    0x8086u, 0x2592u,
    "Intel GMA 900 (915GM)",
    "8086", "2592",
    "intel-gen3-mmio-fingerprint-v1",
    "vbe-lfb",
    "directdraw-fill-blt",
    "hardware-gen3",
    0,
    v9x_gma900_fill_engine,
    2u,
    0u,
    /*
     * 64 MiB of GMADR, as the GMA 950's row and for its reason: the texture
     * pool's 32 MiB sits above the 8 MiB stolen run. Same design, same fix:
     * 3DMark 2000 ran out of video memory here without the pool
     * (docs\decisions\2026-11-26-gma900-m8z30st-release-probes.md).
     */
    0x04000000ul,
    0,
    /* Write-combined, as the GMA 950, PAT included. */
    1u,
    v9x_i9xx_write_combine,
    0u,
    /* The texture pool intel_pool16.c mapped at Enable, if any. */
    v9x_gma950_engine_pool
};

/*
 * The 915GM's alias: the desktop GMA 900 of the 915G, 915GV and 910GL. An
 * entry of its own because the PCI scan matches one per id and V9XHW.INI
 * names the part the machine has. Its DOS survey shows the 915GM's BAR
 * layout, GGC field and VBE size; Mesa's is_i945 is false for both, so it
 * takes the stacked mip layout too. Not run
 * (docs\decisions\2026-12-15-915gv-gma900-2582-alias.md).
 */
const V9X_HW16_DEVICE v9x_gma900_desktop_device = {
    0x8086u, 0x2582u,
    "Intel GMA 900 (915G/915GV)",
    "8086", "2582",
    "intel-gen3-mmio-fingerprint-v1",
    "vbe-lfb",
    "directdraw-fill-blt",
    "hardware-gen3",
    0,
    v9x_gma900_fill_engine,
    2u,
    0u,
    /* 64 MiB of GMADR for the texture pool, as the 915GM's row. */
    0x04000000ul,
    0,
    1u,
    v9x_i9xx_write_combine,
    0u,
    v9x_gma950_engine_pool
};

/*
 * Pineview's GMA 3150, mobile (Atom N4xx/N5xx). Config space matches the
 * 945GSE's in everything this driver reads except addresses, and its BIOS
 * reports 0x7F0000 where the 945's reports 0x7B0000: two machines, TOMMO33
 * and the Acer NAV50 (docs\decisions\2026-10-20-pineview-tommo33-tier0.md).
 * Tier-0 has run on it; this engine has not.
 */
const V9X_HW16_DEVICE v9x_gma3150_device = {
    0x8086u, 0xa011u,
    "Intel GMA 3150 (Pineview)",
    "8086", "A011",
    "intel-gen3-mmio-fingerprint-v1",
    "vbe-lfb",
    "directdraw-fill-blt",
    "hardware-gen3",
    0,
    v9x_gma3150_fill_engine,
    2u,
    0u,
    /*
     * 64 MiB of GMADR and the texture pool, as the GMA 950's row: the
     * same 945 design with the same 8 MiB stolen run, so the same fix
     * (2026-12-03, measured on the G31's GMA 3100, M-XE3N3X). Not run on
     * a Pineview.
     */
    0x04000000ul,
    0,
    /* Write-combined, as the GMA 950, PAT included. */
    1u,
    v9x_i9xx_write_combine,
    0u,
    /* The texture pool intel_pool16.c mapped at Enable, if any. */
    v9x_gma950_engine_pool
};

/*
 * The G33/G31's GMA 3100. The 945's descriptor unchanged: is_i945 mip
 * layout, FW_BLC watermarks, GMADR in BAR2 and the GTT in BAR3. One survey
 * (docs\probe\references\g31-ich7-gma3100-vgasurv-2026-10-26-8804962d.ini):
 * 8 MiB stolen and a VBE size of 0x7F0000, as Pineview's. Nothing here has
 * run on one.
 */
const V9X_HW16_DEVICE v9x_g33_gma3100_device = {
    0x8086u, 0x29c2u,
    "Intel GMA 3100 (G33/G31)",
    "8086", "29C2",
    "intel-gen3-mmio-fingerprint-v1",
    "vbe-lfb",
    "directdraw-fill-blt",
    "hardware-gen3",
    0,
    v9x_gma950_fill_engine,
    2u,
    0u,
    /*
     * 64 MiB of GMADR and the texture pool, as the GMA 950's row: its
     * BIOS steals 8 MiB (GGC 0130h) and reports 8,323,072 bytes, of which
     * a 1280x1024x32 screen takes 5 MiB, so Direct3D had about 2 MiB for
     * textures (M-XE3N3X, 2026-12-03). The pool's 32 MiB sits above the
     * stolen run and the CPU writes it through the aperture.
     */
    0x04000000ul,
    0,
    /* Write-combined, as the GMA 950, PAT included. */
    1u,
    v9x_i9xx_write_combine,
    0u,
    /* The texture pool intel_pool16.c mapped at Enable, if any. */
    v9x_gma950_engine_pool
};

/*
 * The GM965's GMA X3100. Config space, GTT and display measured read-only
 * on TOMMOHP (docs\decisions\2026-10-20-gm965-tommohp-tier0-and-mmio.md),
 * and the ring and blits run (2026-10-20-gm965-ring-and-blits.md). The
 * Direct3D word names the Gen4 engine (d3d_g4.c).
 */
const V9X_HW16_DEVICE v9x_gm965_device = {
    0x8086u, 0x2a02u,
    "Intel GMA X3100 (GM965)",
    "8086", "2A02",
    "intel-gen3-mmio-fingerprint-v1",
    "vbe-lfb",
    "directdraw-fill-blt",
    "hardware-gen4",
    0,
    v9x_gm965_fill_engine,
    2u,
    0u,
    /*
     * 64 MiB of GMADR, as the GMA 950's row and for its reason: the
     * texture pool's 32 MiB sits above the 8 MiB stolen run and the CPU
     * writes it through the aperture. TOMMOHP's DPMI host maps it
     * (docs\decisions\2026-11-13-intel-gm965-texture-pool-phase0.md).
     * Every GM965 gets the mapping and the pool.
     */
    0x04000000ul,
    0,
    /*
     * Write-combined, as Ironlake below, which runs the same Gen4 engine:
     * the whole mapping, drained before each RING_TAIL and display flip
     * in the HAL. TOMMOHP's BIOS leaves the GMADR under the UC default
     * with five pairs free; uncached it wrote the aperture at 130 MB/s
     * (docs\decisions\2026-11-13-gm965-write-combining.md).
     */
    1u,
    /* PAT when the BIOS's ranges leave no MTRR (v9x_i9xx_write_combine). */
    v9x_i9xx_write_combine,
    0u,
    /* The texture pool intel_pool16.c mapped at Enable, if any. */
    v9x_gm965_engine_pool
};

/*
 * Ironlake's HD Graphics, desktop. Config space, GTT and display measured
 * read-only on W9QI2F4F (docs\decisions\2026-10-22-ironlake-gen5-read-only-
 * mmio.md), the ring, blits and flips run (2026-10-22-ironlake-igma-2d.md,
 * -flips.md). The Direct3D word names the Gen4 engine's Gen5 encodings.
 */
const V9X_HW16_DEVICE v9x_ilk_hd_device = {
    0x8086u, 0x0042u,
    "Intel HD Graphics (Ironlake)",
    "8086", "0042",
    "intel-gen3-mmio-fingerprint-v1",
    "vbe-lfb",
    "directdraw-fill-blt",
    "hardware-gen5",
    0,
    v9x_ilk_fill_engine,
    2u,
    0u,
    /*
     * 128 MiB of GMADR, not the family's 16: Ironlake's BIOS reserves 128
     * MiB (GGC 0380; VBE 4F00h reports 134,152,192 bytes on the Aspire
     * 4740 of GitHub issue 28), and with 16 mapped the heap stopped at 16,
     * leaving little for textures at 1366x768x32. The reserve was already
     * placed from the VBE figure, at the top (v9x_gma950_ring_reserve), so
     * the heap now runs to it as on the HD 4600's 64 MiB. That laptop's
     * INTELGTT.TXT shows GTT entries 0-7FFEh linear from BSM, which covers
     * it. A power of two so one MTRR still covers the mapping.
     */
    0x08000000ul,
    0,
    /* Write-combined, as the GMA 950: the mapping above, of the 256 MiB
     * GMADR at D0000000, under the UC default with pairs 5-7 free on
     * W9QI2F4F; ring, batch and vertex writes drain before RING_TAIL in the
     * shared Gen3/Gen4 submit (docs\decisions\2026-10-25-ironlake-write-
     * combining.md). Through PAT when no pair is free. */
    1u,
    v9x_i9xx_write_combine
};

/*
 * The 0042's alias: Ironlake mobile (Arrandale), 8086:0046. An entry of its
 * own because the PCI scan matches one per id and V9XHW.INI names the part
 * the machine has. From one DOS survey, an Acer Aspire 4740 (GitHub issue
 * 28): BAR0 64-bit at B0000000, BAR2 64-bit prefetchable at A0000000 where
 * VBE puts the LFB, GGC 0380 as W9QI2F4F's. Nothing has run on one; the
 * panel is LVDS, and the flip path reads which pipe is live rather than
 * assuming plane A (i9xx_scanout.c).
 */
const V9X_HW16_DEVICE v9x_ilk_hd_mobile_device = {
    0x8086u, 0x0046u,
    "Intel HD Graphics (Ironlake mobile)",
    "8086", "0046",
    "intel-gen3-mmio-fingerprint-v1",
    "vbe-lfb",
    "directdraw-fill-blt",
    "hardware-gen5",
    0,
    v9x_ilk_fill_engine,
    2u,
    0u,
    /* 128 MiB, as the desktop's row above; this is the laptop whose GTT
     * capture that rests on. */
    0x08000000ul,
    0,
    /* Write-combined, as the desktop's. Its BIOS uses all eight MTRR
     * pairs (MtrrWrite=refused, NO_SLOT), so it is the PAT route here. */
    1u,
    v9x_i9xx_write_combine
};

/*
 * The G45's GMA X4500 and the Q45's GMA 4500. Config space and VBE from the
 * issue 3 surveys (docs\probe\references\dell-inspiron-560-g45-vgasurv-
 * 2026-10-07.ini, hp-8000-elite-sff-q45-vgasurv-2026-10-07.ini); nothing
 * here has run on either. The Direct3D word is the GM965's: the same engine.
 */
const V9X_HW16_DEVICE v9x_g45_x4500_device = {
    0x8086u, 0x2e22u,
    "Intel GMA X4500 (G45)",
    "8086", "2E22",
    "intel-gen3-mmio-fingerprint-v1",
    "vbe-lfb",
    "directdraw-fill-blt",
    "hardware-gen4",
    0,
    v9x_g4x_fill_engine,
    2u,
    0u,
    0ul,
    0,
    /* Write-combined, as the GM965: the same engine and submit path
     * (docs\decisions\2026-11-13-gm965-write-combining.md). Not run. */
    1u,
    v9x_i9xx_write_combine
};

const V9X_HW16_DEVICE v9x_q45_gma4500_device = {
    0x8086u, 0x2e12u,
    "Intel GMA 4500 (Q45)",
    "8086", "2E12",
    "intel-gen3-mmio-fingerprint-v1",
    "vbe-lfb",
    "directdraw-fill-blt",
    "hardware-gen4",
    0,
    v9x_g4x_fill_engine,
    2u,
    0u,
    0ul,
    0,
    /* Write-combined, as the GM965 (see the G45 above). Not run. */
    1u,
    v9x_i9xx_write_combine
};

/*
 * The G45's alias: the G41's GMA X4500, 8086:2E32. An entry of its own
 * because the PCI scan matches one per id and V9XHW.INI names the part the
 * machine has. From one DOS survey (GitHub issue 34, an Acer board with a
 * Pentium E5800): BAR0 64-bit at FE400000, BAR2 64-bit prefetchable at
 * D0000000, an "Eaglelake" VGA BIOS with 32 MiB by VBE, as the G45's
 * survey. Nothing has run on one; the engine and the GTT at BAR0 + 2 MiB
 * are the G45's (Linux intel-gtt.c groups the G41 under IS_G4X).
 */
const V9X_HW16_DEVICE v9x_g41_x4500_device = {
    0x8086u, 0x2e32u,
    "Intel GMA X4500 (G41)",
    "8086", "2E32",
    "intel-gen3-mmio-fingerprint-v1",
    "vbe-lfb",
    "directdraw-fill-blt",
    "hardware-gen4",
    0,
    v9x_g4x_fill_engine,
    2u,
    0u,
    0ul,
    0,
    /* Write-combined, as the GM965 (see the G45 above). Not run. */
    1u,
    v9x_i9xx_write_combine
};

/*
 * The GM45's GMA 4500MHD (also the GS45's and GL40's). Config space and VBE
 * from an HP t5740's survey (docs\probe\references\hp-t5740-gl40-vgasurv-
 * 2026-11-04-d9d7aeb9.ini): the G45's BAR layout, GMS 64 MiB, a Cantiga
 * BIOS. Nothing here has run on one; the engine is the G45's.
 */
const V9X_HW16_DEVICE v9x_gm45_gma4500mhd_device = {
    0x8086u, 0x2a42u,
    "Intel GMA 4500MHD (GM45)",
    "8086", "2A42",
    "intel-gen3-mmio-fingerprint-v1",
    "vbe-lfb",
    "directdraw-fill-blt",
    "hardware-gen4",
    0,
    v9x_g4x_fill_engine,
    2u,
    0u,
    0ul,
    0,
    /* Write-combined, as the GM965 (see the G45 above). */
    1u,
    v9x_i9xx_write_combine
};
