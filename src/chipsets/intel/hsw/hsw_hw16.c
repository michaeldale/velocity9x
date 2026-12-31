#include "velocity9x/hw16.h"
#include "velocity9x/intel_hsw.h"
#include "velocity9x/intel_hsw_mmio16.h"
#include "velocity9x/panel_controls.h"
#include "velocity9x/engine_abi.h"
#include "velocity9x/pat.h"

/*
 * Intel HD Graphics 4600 (Haswell GT2, 8086:0412): DirectDraw fills and
 * copies on the BCS ring. Phase B2 of docs\plans\intel-haswell-direct3d.md.
 *
 * Nothing in this file shares a path with the Gen3 chips beside it: no Gen3
 * verb, no arm token, no BAR3, no ring sandbox. The mini-VDD verbs are
 * HSW_ENGINE_OPEN and HSW_ENGINE_CLOSE (include\asm\V9XMAPI.INC), which run
 * Phase B1's measured sequence and its teardown.
 */

/* runtime.asm. PASCAL, so the first argument is the farthest on the stack. */
extern unsigned short __far __pascal V9xPciReadHswConfig(
    unsigned long __far *bar0, unsigned long __far *gmadr,
    unsigned long __far *bdsm);
extern unsigned short __far __pascal V9xPciReadHswGgc(
    unsigned short __far *ggc);
extern unsigned short __far __pascal V9xMiniHswStolenReserved(
    unsigned long bar0, unsigned long __far *reg);
extern unsigned short __far __pascal V9xMiniHswEngineOpen(
    unsigned long bar0, unsigned long gmadr, unsigned long bdsm,
    unsigned long offset, unsigned long chip, unsigned long __far *mmio,
    unsigned long __far *reserve, unsigned short __far *code);

/* HSW_ENGINE_OPEN's chip argument (EDI, V9XMAPI.INC): which forcewake the
 * mini-VDD takes. */
#define V9X_HSW_OPEN_CHIP_HASWELL 0ul
#define V9X_HSW_OPEN_CHIP_IVYBRIDGE 1ul
#define V9X_HSW_OPEN_CHIP_SANDYBRIDGE 2ul
/* Defined below; v9x_ivb_fill_engine tells Sandy Bridge by them. */
extern const V9X_HW16_DEVICE v9x_snb_hd3000_device;
extern const V9X_HW16_DEVICE v9x_snb_hd3000_0122_device;
extern const V9X_HW16_DEVICE v9x_snb_hd3000_0126_device;
extern unsigned short __far __pascal V9xMiniHswEngineClose(void);
extern unsigned short __far __pascal V9xMiniHswRps(
    unsigned long request, unsigned long __far *cap,
    unsigned long __far *rpnswreq, unsigned long __far *rpstat1);
extern unsigned short __far __pascal V9xMiniPatInfo(
    unsigned long __far *low, unsigned long __far *high,
    unsigned short __far *flags);
extern unsigned short __far __pascal V9xMiniPatCover(
    unsigned long linear, unsigned long bytes, unsigned long old_high,
    unsigned long new_high, unsigned long __far *pages,
    unsigned long __far *back, unsigned short __far *why);

/*
 * 64 MiB of GMADR: above the 32 and 64 MiB of stolen memory the two boards
 * on record carry, and what every non-Intel family maps. The heap never
 * reaches past the protected base, and the GTT past stolen memory holds junk
 * with the valid bit set (docs\decisions\2026-10-20-haswell-stolen-
 * layout.md), so nothing may touch the mapping above the reserve.
 */
#define V9X_HSW_MAP_BYTES 0x04000000ul
/* The mobile HD 4600's: its 64 MiB of stolen memory and the 32 MiB
 * texture pool after it, and no further (intel_pool16.c). */
#define V9X_HSW_MAP_BYTES_MOBILE 0x06000000ul

/* The reserve does not depend on the mode, so the layout is planned against
 * one page of desktop; the heap hook checks the real mode against it. */
#define V9X_HSW_LAYOUT_VISIBLE 0x00001000ul

/*
 * Where the heap ends and the engine reserve sits, decided once a boot
 * (docs\plans\intel-haswell-heap-beyond-16-mib.md). Every step that cannot
 * be read or is not understood leaves the fallback, the 16 MiB heap and
 * 1800000h reserve every release before it ran, and says which step in
 * source.
 */
static unsigned short v9x_hsw_layout_decided;
static const char *v9x_hsw_layout_source = "undecided";
static unsigned long v9x_hsw_stolen_bytes;
static unsigned long v9x_hsw_protected_bytes;
static unsigned long v9x_hsw_reserved_reg;
static unsigned long v9x_hsw_reserve_at = V9X_INTEL_HSW_FALLBACK_RESERVE_OFFSET;
static unsigned long v9x_hsw_heap_at = V9X_INTEL_HSW_FALLBACK_HEAP_END;

static void v9x_hsw_decide_layout(void)
{
    struct v9x_intel_hsw_ggc ggc;
    struct v9x_intel_hsw_heap_inputs in;
    struct v9x_intel_hsw_heap_plan plan;
    unsigned long bar0 = 0ul;
    unsigned long gmadr = 0ul;
    unsigned long bdsm = 0ul;
    unsigned long reg = 0ul;
    unsigned long protected_bytes = 0ul;
    unsigned short ggc_word = 0u;

    if (v9x_hsw_layout_decided != 0u) {
        return;
    }
    v9x_hsw_layout_decided = 1u;

    if (V9xPciReadHswConfig(&bar0, &gmadr, &bdsm) == 0u ||
        V9xPciReadHswGgc(&ggc_word) == 0u) {
        v9x_hsw_layout_source = "fallback-config-unread";
        return;
    }
    if (v9x_intel_hsw_decode_ggc(ggc_word, &ggc) != V9X_STATUS_OK) {
        v9x_hsw_layout_source = "fallback-ggc-undecoded";
        return;
    }
    v9x_hsw_stolen_bytes = ggc.stolen_bytes;
    if (V9xMiniHswStolenReserved(bar0, &reg) != 1u) {
        v9x_hsw_layout_source = "fallback-register-unread";
        return;
    }
    v9x_hsw_reserved_reg = reg;
    if (v9x_intel_hsw_protected_bytes(bdsm, ggc.stolen_bytes, reg,
                                      &protected_bytes) != V9X_STATUS_OK) {
        v9x_hsw_layout_source = "fallback-protected-not-understood";
        return;
    }
    v9x_hsw_protected_bytes = protected_bytes;

    in.stolen_bytes = ggc.stolen_bytes;
    in.protected_bytes = protected_bytes;
    in.mapped_bytes = V9X_HSW_MAP_BYTES;
    in.vbe_bytes = 0ul;
    in.visible_bytes = V9X_HSW_LAYOUT_VISIBLE;
    if (v9x_intel_hsw_plan_heap(&in, &plan) != V9X_STATUS_OK) {
        v9x_hsw_layout_source = "fallback-no-room";
        return;
    }
    v9x_hsw_reserve_at = plan.reserve_offset;
    v9x_hsw_heap_at = plan.heap_end;
    v9x_hsw_layout_source = "chip";
}

/* The heap's end for intel_hw16.c's reserve hook, before the mode and
 * VBE's figure clamp it. */
unsigned long v9x_hsw_heap_end(void)
{
    v9x_hsw_decide_layout();
    return v9x_hsw_heap_at;
}

static unsigned long v9x_hsw_reserve_offset(void)
{
    v9x_hsw_decide_layout();
    return v9x_hsw_reserve_at;
}

static void v9x_hsw_format_hex(char *text, unsigned long value)
{
    static const char digits[] = "0123456789ABCDEF";
    unsigned short at;

    for (at = 0u; at < 8u; ++at) {
        text[at] = digits[(unsigned short)((value >> (28u - at * 4u)) & 0xful)];
    }
    text[8] = '\0';
}

/*
 * The render clock request at engine open (intel_hsw.h has why and what).
 * The last open's outcome and the three registers as read after it, for
 * V9XHW.INI. Haswell, Ivy Bridge and Sandy Bridge; the chip picks the
 * request field (HSW_ENGINE_OPEN's chip values are
 * V9X_INTEL_HSW_RPS_CHIP_*'s).
 */
static const char *v9x_hsw_rps_status = "not-requested";
static unsigned long v9x_hsw_rps_cap;
static unsigned long v9x_hsw_rps_rpnswreq;
static unsigned long v9x_hsw_rps_rpstat1;
static unsigned long v9x_hsw_rps_chip;

/*
 * The clocks V9XHW.INI reports for a Gen7 row (intel_hw16.c), each 0 when
 * unknown: the render clock RPSTAT1 showed after the request at the last
 * engine open, and the DRAM clock read now through the register window.
 * Contributed by sdz for the mobile HD 4600 (GitHub PR 52); the same
 * registers on the desktop rows. Ivy Bridge keeps the render clock one bit
 * higher and the memory reference at bit 8 (velocity9x\intel_hsw.h), and
 * decodes with its own fields. Sandy Bridge likely shares Ivy Bridge's
 * fields but is not decoded until one is measured.
 */
void v9x_hsw_clocks(unsigned long *core_khz, unsigned long *memory_khz)
{
    unsigned long request;
    unsigned long data;
    unsigned short ivb = v9x_hsw_rps_chip == V9X_HSW_OPEN_CHIP_IVYBRIDGE;

    *core_khz = 0ul;
    *memory_khz = 0ul;
    if (v9x_hsw_rps_chip == V9X_HSW_OPEN_CHIP_SANDYBRIDGE) {
        return;
    }
    if (v9x_hsw_rps_rpstat1 != 0ul && v9x_hsw_rps_rpstat1 != 0xfffffffful) {
        *core_khz = (ivb ? v9x_intel_hsw_ivb_rps_actual_mhz(v9x_hsw_rps_rpstat1) :
                           v9x_intel_hsw_rps_actual_mhz(v9x_hsw_rps_rpstat1)) *
                    1000ul;
    }
    if (v9x_intel_hsw_mmio16_mc_bios(&request, &data)) {
        *memory_khz = ivb ? v9x_intel_hsw_ivb_memory_khz(request, data) :
                            v9x_intel_hsw_memory_khz(request, data);
    }
}

static void v9x_hsw_request_render_clock(unsigned long chip)
{
    unsigned long request = 0ul;
    unsigned short answer;

    v9x_hsw_rps_chip = chip;
    if (V9xMiniHswRps(0ul, &v9x_hsw_rps_cap, &v9x_hsw_rps_rpnswreq,
                      &v9x_hsw_rps_rpstat1) != 1u) {
        v9x_hsw_rps_status = "unread";
        return;
    }
    if (v9x_intel_hsw_rps_request(chip, v9x_hsw_rps_cap, &request) !=
        V9X_STATUS_OK) {
        v9x_hsw_rps_status = "cap-not-understood";
        return;
    }
    /* Written on every open, reused ones too: the same request again is
     * harmless, and a check first would cost _TEXT bytes it does not have. */
    answer = V9xMiniHswRps(request, &v9x_hsw_rps_cap, &v9x_hsw_rps_rpnswreq,
                           &v9x_hsw_rps_rpstat1);
    if (answer == 1u) {
        v9x_hsw_rps_status = "rp0-granted";
    } else if (answer == 2u) {
        v9x_hsw_rps_status = "rp0-not-granted";
    } else {
        v9x_hsw_rps_status = "write-refused";
    }
}

/*
 * Pipe A's source size to the mode just set, when the VBIOS left the panel
 * fitter on over a full-size source (HSW_PIPE_SOURCE in V9XMAPI.INC;
 * docs\issues\2026-11-18-haswell-vga-1080p-pipe-source-left-at-native.md).
 * On every open, reused ones too, because a DirectDraw mode change reaches
 * here through the same descriptor call.
 */
extern unsigned short __far __pascal V9xMiniHswPipeSource(
    unsigned long srcsz, unsigned long __far *found);
extern unsigned short v9x_selected_mode_geometry(unsigned short __far *width,
                                                 unsigned short __far *height,
                                                 unsigned short __far *bpp,
                                                 unsigned short __far *pitch);

static const char *v9x_hsw_pipe_status = "not-called";
static unsigned long v9x_hsw_pipe_found;

static void v9x_hsw_fit_pipe_source(void)
{
    static const char *const words[4] = {
        "refused", "written", "fitter-off", "matches"
    };
    unsigned short width;
    unsigned short height;
    unsigned short bpp;
    unsigned short pitch;
    unsigned short answer;

    if (v9x_selected_mode_geometry(&width, &height, &bpp, &pitch) == 0u ||
        width == 0u || height == 0u) {
        v9x_hsw_pipe_status = "no-mode";
        return;
    }
    answer = V9xMiniHswPipeSource(
        ((unsigned long)(width - 1u) << 16) | (unsigned long)(height - 1u),
        &v9x_hsw_pipe_found);
    v9x_hsw_pipe_status = words[answer < 4u ? answer : 0u];
}

/* The layout's keys for V9XHW.INI, so a field report says which heap a
 * machine got and why. */
void v9x_hsw_publish_layout(v9x_hw16_write_fn write)
{
    char number[9];

    v9x_hsw_decide_layout();
    write("HeapLayout", v9x_hsw_layout_source);
    v9x_hsw_format_hex(number, v9x_hsw_stolen_bytes);
    write("StolenBytes", number);
    v9x_hsw_format_hex(number, v9x_hsw_reserved_reg);
    write("Reg1082C0", number);
    v9x_hsw_format_hex(number, v9x_hsw_protected_bytes);
    write("ProtectedBytes", number);
    v9x_hsw_format_hex(number, v9x_hsw_reserve_at);
    write("ReserveOffset", number);
    v9x_hsw_format_hex(number, v9x_hsw_heap_at);
    write("HeapEnd", number);
    write("RenderClock", v9x_hsw_rps_status);
    v9x_hsw_format_hex(number, v9x_hsw_rps_cap);
    write("RpStateCap", number);
    v9x_hsw_format_hex(number, v9x_hsw_rps_rpnswreq);
    write("Rpnswreq", number);
    v9x_hsw_format_hex(number, v9x_hsw_rps_rpstat1);
    write("Rpstat1", number);
    write("PipeSource", v9x_hsw_pipe_status);
    v9x_hsw_format_hex(number, v9x_hsw_pipe_found);
    write("PipeSourceFound", number);
    /* What the panel controls found (velocity9x\panel_controls.h): 0 on a
     * row without the backend or with the engine closed, else 52xx with
     * the capability bits. Reads registers only. */
    v9x_hsw_format_hex(number, (unsigned long)v9x_intel_panel_controls(
                                   v9x_hw16_active_device(),
                                   V9X_PANEL_OP_QUERY, 0, 0));
    write("PanelControls", number);
}

/*
 * Why the last descriptor call did or did not open the engine, published as
 * EngineStatusEnable= by intel_hw16.c. Mechanical names, one per refusal
 * code of HSW_ENGINE_OPEN, so a capture says which stage stopped without
 * anyone inferring it.
 */
static const char *v9x_hsw_engine_status = "not-called";

static const char *v9x_hsw_refusal_text(unsigned short code)
{
    switch (code) {
    case 1u:
        return "open-refused-input";
    case 2u:
        return "open-refused-map";
    case 3u:
        return "open-refused-pte";
    case 4u:
        return "open-refused-cpu-path";
    case 5u:
        return "open-refused-forcewake-held";
    case 6u:
        return "open-refused-forcewake-timeout";
    case 7u:
        return "open-refused-ring-on";
    case 8u:
        return "open-refused-ring-readback";
    case 0xffffu:
        return "open-refused-no-api";
    default:
        return "open-refused-unknown";
    }
}

const char *v9x_hsw_engine_status_text(void)
{
    return v9x_hsw_engine_status;
}

/*
 * Write-combining through the page attribute table
 * (docs\decisions\2026-10-28-haswell-pat-write-combining.md).
 *
 * The 4570's BIOS uses every MTRR pair and covers GMADR with an explicit UC
 * range, so the MTRR plan refuses (ALREADY_COVERED). Two mappings carry the
 * CPU's stores to the aperture: the driver's DPMI mapping (framebuffer,
 * heap, textures) and the mini-VDD's mapping of the engine reserve (ring
 * words and every vertex the HAL copies, 60 us of a 3DMark 2000 batch
 * uncached). Both are typed: the first when enable16.c's MTRR step refuses,
 * the second when HSW_ENGINE_OPEN next hands out the reserve, since on a
 * boot the engine opens before the aperture's plan is made.
 *
 * pat_high is IA32_PAT's high dword once the aperture is covered, and the
 * licence for the reserve; zero before or after a refusal.
 */
static unsigned long v9x_hsw_pat_high;
static unsigned long v9x_hsw_pat_reserve;
static void (*v9x_hsw_pat_write)(const char *key, const char *value);

/* key = head, eight hex digits, mid, eight hex digits. */
static void v9x_hsw_pat_record(const char *key, const char *head,
                               unsigned long first, const char *mid,
                               unsigned long second)
{
    char text[48];
    unsigned short at = 0u;

    if (v9x_hsw_pat_write == 0) {
        return;
    }
    while (*head != '\0') {
        text[at++] = *head++;
    }
    v9x_hsw_format_hex(text + at, first);
    at += 8u;
    while (*mid != '\0') {
        text[at++] = *mid++;
    }
    v9x_hsw_format_hex(text + at, second);
    v9x_hsw_pat_write(key, text);
}

/* Cover one mapping under a plan already made; 1 when it is covered. */
static unsigned short v9x_hsw_pat_cover(const char *key, unsigned long linear,
                                        unsigned long bytes,
                                        const struct v9x_pat_plan *plan)
{
    unsigned long pages = 0ul;
    unsigned long back = 0ul;
    unsigned short why = 0u;

    if (V9xMiniPatCover(linear, bytes, plan->old_high, plan->new_high,
                        &pages, &back, &why) == 0u) {
        v9x_hsw_pat_record(key, "why=", (unsigned long)why, " hi=", back);
        return 0u;
    }
    v9x_hsw_pat_record(key, "ok pages=", pages, " hi=", back);
    return 1u;
}

/* V9X_HW16_DEVICE.write_combine_fallback: the aperture mapping. */
static void v9x_hsw_write_combine(unsigned long linear, unsigned long bytes,
                                  unsigned short mtrr_reason,
                                  void (*write)(const char *key,
                                                const char *value))
{
    struct v9x_pat_plan plan;
    unsigned long low = 0ul;
    unsigned long high = 0ul;
    unsigned short flags = 0u;

    v9x_hsw_pat_write = write;
    (void)V9xMiniPatInfo(&low, &high, &flags);
    if (v9x_pat_plan_wc(mtrr_reason, flags, high, linear, bytes,
                        &plan) == V9X_FALSE) {
        v9x_hsw_pat_record("PatWrite", "plan=", (unsigned long)plan.reason,
                           " hi=", high);
        return;
    }
    if (v9x_hsw_pat_cover("PatWrite", linear, bytes, &plan) != 0u) {
        v9x_hsw_pat_high = plan.new_high;
    }
}

/*
 * The engine reserve's mapping, once the aperture is covered; once per
 * mapping, since HSW_ENGINE_OPEN hands the same one back each session.
 * Under the aperture's plan, with entry 4 already WC: the CPU and the entry
 * are what that plan checked, and ring 0 re-checks the range.
 */
static void v9x_hsw_pat_cover_reserve(unsigned long reserve)
{
    struct v9x_pat_plan plan;

    if (v9x_hsw_pat_high == 0ul || reserve == v9x_hsw_pat_reserve) {
        return;
    }
    v9x_hsw_pat_reserve = reserve;
    plan.old_high = v9x_hsw_pat_high;
    plan.new_high = v9x_hsw_pat_high;
    (void)v9x_hsw_pat_cover("PatReserve", reserve,
                            V9X_INTEL_HSW_RESERVE_BYTES, &plan);
}

/* Disable: give the ring and forcewake back. The next Enable reopens. The
 * close waits, bounded, for the draw the HAL may have left running; 2 says
 * it closed without seeing that draw finish. */
void v9x_hsw_engine_close(void)
{
    unsigned short closed = V9xMiniHswEngineClose();

    v9x_intel_hsw_mmio16_bind(0ul);

    if (closed == 2u) {
        v9x_hsw_engine_status = "closed-render-busy";
        return;
    }
    if (closed != 0u) {
        v9x_hsw_engine_status = "closed";
    }
}

/*
 * The engine descriptor. Fresh config reads, then HSW_ENGINE_OPEN; only a
 * successful open publishes a type and caps. Called on Enable and on every
 * DirectDraw session, so the verb hands back a ring it already has open
 * rather than reprogramming it.
 *
 * Ivy Bridge runs the same open with its own forcewake (chip 1) and stamps
 * V9X_DD_ENGINE_CAP_GEN7_IVB, which the HAL reads for the places its
 * render engine and plane differ from Haswell's
 * (docs\plans\intel-ivybridge-gen7.md, code audit).
 */
static void v9x_hsw_fill_engine_for(unsigned long chip,
                                    unsigned long *control_linear_base,
                                    unsigned long *mapped_aperture_bytes,
                                    unsigned long *engine_type,
                                    unsigned long *engine_caps,
                                    unsigned long *gtt_linear_base,
                                    unsigned long *ring_linear_base,
                                    unsigned long *ring_bytes)
{
    unsigned long bar0 = 0ul;
    unsigned long gmadr = 0ul;
    unsigned long bdsm = 0ul;
    unsigned long mmio = 0ul;
    unsigned long reserve = 0ul;
    unsigned short code = 0u;

    *control_linear_base = 0ul;
    *mapped_aperture_bytes = 0ul;
    *gtt_linear_base = 0ul;
    *ring_linear_base = 0ul;
    *ring_bytes = 0ul;
    *engine_type = V9X_DD_ENGINE_TYPE_NONE;
    *engine_caps = 0ul;

    v9x_intel_hsw_mmio16_bind(0ul);
    v9x_hsw_engine_status = "config-unread";
    if (V9xPciReadHswConfig(&bar0, &gmadr, &bdsm) == 0u) {
        return;
    }
    if (V9xMiniHswEngineOpen(bar0, gmadr, bdsm, v9x_hsw_reserve_offset(),
                             chip, &mmio, &reserve, &code) == 0u ||
        mmio == 0ul || reserve == 0ul) {
        v9x_hsw_engine_status = v9x_hsw_refusal_text(code);
        return;
    }

    v9x_hsw_engine_status = code == 0x10u ? "open-reused" : "open";
    v9x_hsw_pat_cover_reserve(reserve);
    /* The window the memory clock and the panel controls read through
     * (velocity9x\intel_hsw_mmio16.h), for as long as the engine is open. */
    v9x_intel_hsw_mmio16_bind(mmio);
    *control_linear_base = mmio;
    *mapped_aperture_bytes = 0x00200000ul;
    *ring_linear_base = reserve;
    *ring_bytes = V9X_INTEL_HSW_RING_BYTES;
    *engine_type = V9X_DD_ENGINE_TYPE_INTEL_GEN75;
    *engine_caps = V9X_DD_ENGINE_CAP_SOLID_FILL |
                   V9X_DD_ENGINE_CAP_SCREEN_COPY;
    if (chip != V9X_HSW_OPEN_CHIP_HASWELL) {
        /* Ivy Bridge: flips through plane A's base and PRI_LINOFF, and
         * Direct3D on the render ring the open programmed beside the
         * blitter's, with Gen7's surface, PS and PIPE_CONTROL rules. The
         * HAL picks both by the identity bit (engines\hsw_scanout.c,
         * d3d\d3d_hsw.c).
         *
         * Sandy Bridge flips the same way: Gen6 lays out DSPLINOFF as Ivy
         * Bridge does (i915 i9xx_plane_update_arm), so it carries the
         * identity bit for the scanout, and asks for RP0 with Ivy Bridge's
         * fields. Its Direct3D is the Gen6 builders', which CAP_GEN6_SNB
         * tells the HAL (docs\plans\intel-sandybridge-direct3d.md), with
         * DDI 8 for the Gen6 PS 1.1 kernels and DXT.
         *
         * Both take DDI 8: Ivy Bridge runs Haswell's Gen7 PS 1.1 kernels
         * through the same d3d_hsw.c, and without it DirectX 8 programs
         * see no pixel shaders at all (3DMark 2001 SE called Nature, both
         * bump tests and both shader tests unsupported on the HD 2500,
         * GitHub issue 29). */
        *engine_caps |= V9X_DD_ENGINE_CAP_FLIP | V9X_DD_ENGINE_CAP_GEN7_IVB |
                        V9X_DD_ENGINE_CAP_D3D | V9X_DD_ENGINE_CAP_D3D_DDI8;
        if (chip == V9X_HSW_OPEN_CHIP_SANDYBRIDGE) {
            *engine_caps |= V9X_DD_ENGINE_CAP_GEN6_SNB;
        }
        v9x_hsw_request_render_clock(chip);
        return;
    }
    v9x_hsw_request_render_clock(chip);
    v9x_hsw_fit_pipe_source();

    /* HSW_ENGINE_OPEN opens the render ring with the blitter's and refuses
     * both together, so an open engine has both (Phase F2). FLIP: plane A's
     * base, which the HAL writes only while pipe A and plane A are live
     * (Phase F3, engines\hsw_scanout.c). DDI 8: Haswell's alone, as its
     * T&L is (docs\plans\haswell-ddi8-pixel-shaders.md). */
    *engine_caps |= V9X_DD_ENGINE_CAP_D3D | V9X_DD_ENGINE_CAP_FLIP |
                    V9X_DD_ENGINE_CAP_D3D_DDI8;
}

static void v9x_hsw_fill_engine(unsigned long framebuffer_linear_base,
                                unsigned long *control_linear_base,
                                unsigned long *mapped_aperture_bytes,
                                unsigned long *engine_type,
                                unsigned long *engine_caps,
                                unsigned long *gtt_linear_base,
                                unsigned long *ring_linear_base,
                                unsigned long *ring_bytes)
{
    (void)framebuffer_linear_base;
    v9x_hsw_fill_engine_for(V9X_HSW_OPEN_CHIP_HASWELL, control_linear_base,
                            mapped_aperture_bytes, engine_type, engine_caps,
                            gtt_linear_base, ring_linear_base, ring_bytes);
}

static void v9x_ivb_fill_engine(unsigned long framebuffer_linear_base,
                                unsigned long *control_linear_base,
                                unsigned long *mapped_aperture_bytes,
                                unsigned long *engine_type,
                                unsigned long *engine_caps,
                                unsigned long *gtt_linear_base,
                                unsigned long *ring_linear_base,
                                unsigned long *ring_bytes)
{
    const V9X_HW16_DEVICE *device = v9x_hw16_active_device();

    (void)framebuffer_linear_base;
    /* Sandy Bridge shares this hook: a wrapper of its own cost _TEXT bytes
     * it does not have. */
    v9x_hsw_fill_engine_for(device == &v9x_snb_hd3000_device ||
                                    device == &v9x_snb_hd3000_0122_device ||
                                    device == &v9x_snb_hd3000_0126_device ?
                                V9X_HSW_OPEN_CHIP_SANDYBRIDGE :
                                V9X_HSW_OPEN_CHIP_IVYBRIDGE,
                            control_linear_base,
                            mapped_aperture_bytes, engine_type, engine_caps,
                            gtt_linear_base, ring_linear_base, ring_bytes);
}

/*
 * The texture pool intel_pool16.c mapped at Enable, for dd16.c's heap 1
 * (docs\plans\intel-haswell-system-memory-textures.md). A near call to the
 * pool's two words, which live in intel_pool16.c's data. The engine arena
 * at the pool's end is left out of the heap (intel_hsw.h).
 */
extern unsigned long v9x_intel_pool_offset;
extern unsigned long v9x_intel_pool_bytes;

static unsigned long v9x_hsw_engine_pool(unsigned long *bytes)
{
    /* The M4800's pool lies past the 64 MiB the arena is found in
     * (v9x_intel_hsw_arena_slot): all of it is the heap's. */
    *bytes = v9x_intel_pool_offset + v9x_intel_pool_bytes >
                     V9X_INTEL_HSW_POOL_MAPPED_BYTES
                 ? v9x_intel_pool_bytes
                 : V9X_INTEL_HSW_POOL_HEAP_BYTES(v9x_intel_pool_bytes);
    return v9x_intel_pool_offset;
}

const V9X_HW16_DEVICE v9x_hsw_hd4600_device = {
    0x8086u, 0x0412u,
    "Intel HD Graphics 4600 (Haswell)",
    "8086", "0412",
    "haswell-rps-ddr3",
    "vbe-lfb",
    "directdraw-fill-blt",
    "hardware-gen75",
    0,
    v9x_hsw_fill_engine,
    /* VBE reports the framebuffer in GMADR, BAR2 (offset 18h). */
    2u,
    /* The packed pitch the tier-0 desktop was measured at. */
    1u,
    V9X_HSW_MAP_BYTES,
    v9x_hsw_reserve_offset,
    /* Write-combined, through PAT where the BIOS leaves no MTRR pair. */
    1u,
    v9x_hsw_write_combine,
    /* GDI on the frame buffer, no screen shadow. */
    0u,
    v9x_hsw_engine_pool
};

/*
 * The HD 4600's alias: Haswell GT2 desktop sold as HD Graphics 4400. An entry
 * of its own because the PCI scan matches one per id and V9XHW.INI names the
 * part the machine has. Its DOS survey shows the 0412's BAR layout, GGC
 * encoding and VBE framebuffer in BAR2; it has not run this driver
 * (docs\decisions\2026-10-23-haswell-hd4400-041e-alias.md).
 */
const V9X_HW16_DEVICE v9x_hsw_hd4400_device = {
    0x8086u, 0x041Eu,
    "Intel HD Graphics 4400 (Haswell)",
    "8086", "041E",
    "haswell-rps-ddr3",
    "vbe-lfb",
    "directdraw-fill-blt",
    "hardware-gen75",
    0,
    v9x_hsw_fill_engine,
    2u,
    1u,
    V9X_HSW_MAP_BYTES,
    v9x_hsw_reserve_offset,
    /* Write-combined, through PAT where the BIOS leaves no MTRR pair. */
    1u,
    v9x_hsw_write_combine
};

/*
 * The HD 4600's mobile part, 8086:0416: the same GT2 in a laptop. A VOGONS
 * user ran 1.6.0 on a Dell Precision M4800 (coreboot and SeaBIOS) with only
 * this id added to the INF: OpenGL in Quake 2 and a 3DMark run worked,
 * Direct3D had issues and some DOS games twitched in full screen. It has not
 * run here; everything but the identity is the 0412's
 * (docs\decisions\2026-12-13-haswell-mobile-0416-alias.md).
 */
const V9X_HW16_DEVICE v9x_hsw_hd4600_mobile_device = {
    0x8086u, 0x0416u,
    "Intel HD Graphics 4600 (Haswell mobile)",
    "8086", "0416",
    "haswell-rps-ddr3",
    "vbe-lfb",
    "directdraw-fill-blt",
    "hardware-gen75",
    0,
    v9x_hsw_fill_engine,
    2u,
    1u,
    V9X_HSW_MAP_BYTES_MOBILE,
    v9x_hsw_reserve_offset,
    1u,
    v9x_hsw_write_combine,
    0u,
    v9x_hsw_engine_pool
};

/*
 * Haswell GT1 in the low-power parts, 8086:0A0E: ten EUs where the 0412 has
 * twenty. The HAL takes its vertex thread limit from the id; the rest is
 * the 0412's. Its DOS survey (a Celeron 2961Y) shows the same BAR layout,
 * GGC encoding and VBE framebuffer in BAR2. It has not run this driver
 * (docs\decisions\2026-12-23-haswell-ult-gt1-0a0e.md).
 */
const V9X_HW16_DEVICE v9x_hsw_ult_gt1_device = {
    0x8086u, 0x0A0Eu,
    "Intel HD Graphics (Haswell ULT GT1)",
    "8086", "0A0E",
    "haswell-rps-ddr3",
    "vbe-lfb",
    "directdraw-fill-blt",
    "hardware-gen75",
    0,
    v9x_hsw_fill_engine,
    2u,
    1u,
    V9X_HSW_MAP_BYTES,
    v9x_hsw_reserve_offset,
    1u,
    v9x_hsw_write_combine
};

/*
 * Ivy Bridge GT2 desktop on the same path. The heap layout is Haswell's:
 * i915 decodes 1082C0h the same way on Gen7 and Gen7.5
 * (gen7_get_stolen_reserved). Its Direct3D word names Gen7 rather than
 * Haswell's gen75; the engine is the same builders with the Gen7 words.
 */
const V9X_HW16_DEVICE v9x_ivb_hd4000_device = {
    0x8086u, 0x0162u,
    "Intel HD Graphics 4000 (Ivy Bridge)",
    "8086", "0162",
    "ivybridge-rps-ddr3",
    "vbe-lfb",
    "directdraw-fill-blt",
    "hardware-gen7",
    0,
    v9x_ivb_fill_engine,
    /* VBE reports the framebuffer in GMADR, BAR2: E0000000 on W9QI4E14. */
    2u,
    /* Packed pitch: 640 at 640x480x8, measured at tier 0 there. */
    1u,
    V9X_HSW_MAP_BYTES,
    v9x_hsw_reserve_offset,
    /* Write-combined, through PAT where the BIOS leaves no MTRR pair. */
    1u,
    v9x_hsw_write_combine
};

/*
 * The 0162's alias: Ivy Bridge GT2 mobile, HD Graphics 4000. An entry of its
 * own because the PCI scan matches one per id and V9XHW.INI names the part
 * the machine has. Same GT, same open and forcewake; its config decode and
 * VBE layout match the 0162's on W9QI75E0, where the panel is LVDS, not the
 * desktop's CRT (docs\decisions\2026-11-05-w9qi75e0-ivb-mobile-audit.md).
 */
const V9X_HW16_DEVICE v9x_ivb_hd4000_mobile_device = {
    0x8086u, 0x0166u,
    "Intel HD Graphics 4000 (Ivy Bridge mobile)",
    "8086", "0166",
    "ivybridge-rps-ddr3",
    "vbe-lfb",
    "directdraw-fill-blt",
    "hardware-gen7",
    0,
    v9x_ivb_fill_engine,
    /* VBE reports the framebuffer in GMADR, BAR2: D0000000 on W9QI75E0. */
    2u,
    /* Packed pitch: 640 at 640x480x8, measured at tier 0 there. */
    1u,
    V9X_HSW_MAP_BYTES,
    v9x_hsw_reserve_offset,
    /* Write-combined, through PAT where the BIOS leaves no MTRR pair. */
    1u,
    v9x_hsw_write_combine
};

/*
 * Ivy Bridge GT1 desktop, HD Graphics 2500: the 0162's path. Its DOS survey
 * (GitHub issue 29, docs\probe\references\asrock-ivb-gt1-hd2500-0152-
 * vgasurv-2026-11-20-a5156b16.ini) shows the 0162's layout: BAR0 64-bit at
 * F7800000, BAR2 64-bit prefetchable at E0000000 where VBE puts the LFB,
 * GGC 0241 (256 MiB stolen, 2 MiB GTT). GT1 has one subslice of six EUs,
 * so the 3D builders cap its VS and PS threads at 36 and 48 by the PCI id
 * the HAL now reads (engine.pci_device, intel_hsw_3d.h). Nothing has run
 * on one.
 */
const V9X_HW16_DEVICE v9x_ivb_hd2500_device = {
    0x8086u, 0x0152u,
    "Intel HD Graphics 2500 (Ivy Bridge)",
    "8086", "0152",
    "ivybridge-rps-ddr3",
    "vbe-lfb",
    "directdraw-fill-blt",
    "hardware-gen7",
    0,
    v9x_ivb_fill_engine,
    /* VBE reports the framebuffer in GMADR, BAR2: E0000000 in the survey. */
    2u,
    /* Packed pitch, as the 0162's: its BIOS lists 640x480x8 at 640. */
    1u,
    V9X_HSW_MAP_BYTES,
    v9x_hsw_reserve_offset,
    /* Write-combined, through PAT where the BIOS leaves no MTRR pair. */
    1u,
    v9x_hsw_write_combine
};

/*
 * The 0152's GT1 in a laptop, a Pentium 2020M's "HD Graphics" (report
 * V9X-9AZES8, docs\probe\references\toshiba-c870-ivb-gt1-0156-vgasurv-
 * 2026-12-29-b448cd08f.ini). The 0162's layout again: BAR0 64-bit at
 * C0000000, BAR2 64-bit prefetchable at B0000000 where VBE puts the LFB,
 * GGC 0211 (64 MiB stolen, 2 MiB GTT). Its panel is behind the panel
 * fitter, which the 0166 needed no code for. Not run
 * (docs\decisions\2026-12-31-ivybridge-gt1-mobile-0156.md).
 */
const V9X_HW16_DEVICE v9x_ivb_gt1_mobile_device = {
    0x8086u, 0x0156u,
    "Intel HD Graphics (Ivy Bridge GT1 mobile)",
    "8086", "0156",
    "ivybridge-rps-ddr3",
    "vbe-lfb",
    "directdraw-fill-blt",
    "hardware-gen7",
    0,
    v9x_ivb_fill_engine,
    2u,
    /* Packed pitch, as the 0162's: its BIOS lists 640x480x8 at 640. */
    1u,
    V9X_HSW_MAP_BYTES,
    v9x_hsw_reserve_offset,
    1u,
    v9x_hsw_write_combine
};

/*
 * Sandy Bridge GT2 desktop, HD Graphics 3000, on the same path for 2D: the
 * same BAR layout, GGC encoding, stolen-reserved register and BCS ring, with
 * Gen6's forcewake (chip 2). Measured read-only on M-NZHWBR, an i3-2105 on
 * the MSI board W9QI4E14's HD 4000 used
 * (docs\decisions\2026-11-19-sandybridge-read-only-mmio.md). Direct3D
 * through the Gen6 builders: docs\plans\intel-sandybridge-direct3d.md.
 */
const V9X_HW16_DEVICE v9x_snb_hd3000_device = {
    0x8086u, 0x0112u,
    "Intel HD Graphics 3000 (Sandy Bridge)",
    "8086", "0112",
    "none",
    "vbe-lfb",
    "directdraw-fill-blt",
    "hardware-gen6",
    0,
    v9x_ivb_fill_engine,
    /* VBE reports the framebuffer in GMADR, BAR2: E0000000 on M-NZHWBR. */
    2u,
    /* Packed pitch: 4096 at 1024x768x32, 640 at 640x480x8 (vbe, boot 60). */
    1u,
    V9X_HSW_MAP_BYTES,
    v9x_hsw_reserve_offset,
    /* Write-combined, through PAT where the BIOS leaves no MTRR pair. */
    1u,
    v9x_hsw_write_combine
};

/*
 * The 0112's alias: the other Sandy Bridge GT2 desktop id, which i915
 * lists beside it (INTEL_SNB_D_GT2_IDS) and Mesa gives the same GT2
 * limits. Same CPU die and same VBIOS family, so the 0112's BARs, GGC and
 * pitch rule are assumed, not read. Not surveyed and not run
 * (docs\decisions\2026-11-20-bus-siblings-claimed-unrun.md).
 */
const V9X_HW16_DEVICE v9x_snb_hd3000_0122_device = {
    0x8086u, 0x0122u,
    "Intel HD Graphics 3000 (Sandy Bridge 0122)",
    "8086", "0122",
    "none",
    "vbe-lfb",
    "directdraw-fill-blt",
    "hardware-gen6",
    0,
    v9x_ivb_fill_engine,
    2u,
    1u,
    V9X_HSW_MAP_BYTES,
    v9x_hsw_reserve_offset,
    1u,
    v9x_hsw_write_combine
};

/*
 * The 0112's mobile alias, in an HP EliteBook 8460p's i5-2520M (GitHub issue
 * 96): i915 and Mesa give it the 0112's generation and GT2 limits. Its panel
 * is LVDS, which the 0166 above needed nothing for. Not run
 * (docs\decisions\2026-12-29-hd3000-mobile-0126-claimed-unrun.md).
 */
const V9X_HW16_DEVICE v9x_snb_hd3000_0126_device = {
    0x8086u, 0x0126u,
    "Intel HD Graphics 3000 (Sandy Bridge mobile)",
    "8086", "0126",
    "none",
    "vbe-lfb",
    "directdraw-fill-blt",
    "hardware-gen6",
    0,
    v9x_ivb_fill_engine,
    2u,
    1u,
    V9X_HSW_MAP_BYTES,
    v9x_hsw_reserve_offset,
    1u,
    v9x_hsw_write_combine
};
