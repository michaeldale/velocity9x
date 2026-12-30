/*
 * GDI acceleration for V9XDISP.DRV: the BitBlt dispatcher, its acceptance
 * gates, the S3 and Matrox primitives, the bounded waits, and the poison
 * latch.
 *
 * Ordinal 1 used to be an unconditional `jmp DIB_BitBlt`. It is this file now,
 * and that has a consequence worth stating at the top: every family links the
 * same display16 layer, and only the two S3 engines and, in the matrox
 * family's build, the MGA have primitives here. So
 * for every other family the decline path below is not scaffolding on the
 * way to acceleration; it is the shipping code, on every blit. Its cost is one WORD test
 * against v9x_gdi_enabled, which a family with no engine leaves at zero.
 *
 * The signature and the gate order are copied from first-party DDK code, not
 * from the documentation: 98DDK\src\display\mini\xga\BITBLT.ASM:57 declares the
 * eleven-argument entry point with its arguments named in push order, and
 * :66-77 is the gate sequence - test VRAM, test BUSY, test PALETTE_XLAT, then
 * give it a try. 98DDK\src\display\mini\s3v\S3BLT.ASM is the same driver family
 * as ours and does the same thing at :128-133.
 *
 * A far-Pascal frame that disagrees with the caller by one word corrupts the
 * stack on the first blit GDI issues, which on this path is during boot. That
 * is why the argument list below is transcribed rather than reconstructed.
 *
 * See docs\plans\gdi-acceleration.md for the design and
 * docs\plans\gdi-accel-000-and-harness.md for this build.
 */
/*
 * Ordinal 1 is named BitBlt, and so is the Win16 GDI API windows.h declares.
 * Rename the API out of the way for the duration of the include, the same way
 * ddi.c does for SetCursor: this file exports the driver-side entry point, and
 * it never calls the application-side one.
 */
#define BitBlt V9xUserBitBlt
#define ExtTextOut V9xUserExtTextOut
#define SetCursor V9xUserSetCursor
#include <windows.h>
#undef SetCursor
#undef ExtTextOut
#undef BitBlt

#include "velocity9x/diagpaths.h"
#include "velocity9x/engine_abi.h"
#include "velocity9x/hw16.h"
#include "velocity9x/s3_engine_regs.h"
#include "velocity9x/win9x_ddraw_abi.h"
#include "win9x_display_abi.h"
#include "gdi_accel.h"
/*
 * The Matrox arm uses the same host-tested register builder as the HAL's
 * eng_mga.c, linked into this family's DRV only; every other family's
 * build has no mga_engine object and compiles none of this.
 */
#ifdef V9X_MGA_FAMILY
#include "velocity9x/mga_engine.h"
#endif
/* The 3dfx arm likewise uses tdfx_2d.c, the builder eng_tdfx.c uses, linked
 * into the 3dfx family's DRV only. */
#ifdef V9X_TDFX_FAMILY
#include "velocity9x/tdfx_2d.h"

/* tdfx_hw16.c: the desktop's byte offset in video memory. */
extern unsigned long v9x_tdfx_desktop_offset(void);
#endif
/* The NV3 arm uses nv3_2d.c, the builder eng_nv3.c uses, linked into the
 * nvidia family's DRV only. */
/* The Gen3 arm: copies on the blitter, in gdi_gen3.c (LEAFCODE), and the
 * hardware cursor, which is configured from the same engine descriptor
 * (cursor16.c). intel-gma family only. */
#ifdef V9X_INTEL_GMA_FAMILY
#include "cursor16.h"
#include "gdi_gen3.h"
#include "gdi_hsw.h"

/* enable16.c: the video memory the BIOS reported. */
extern DWORD v9x_vbe_vram_bytes;
#endif
#ifdef V9X_NVIDIA_FAMILY
#include "velocity9x/nv3_2d.h"
/* The NV50 arm (the GT218) uses nv50_2d.c's pushes, the ones eng_nv50.c
 * issues, and nv50_init.h's names for the registers both sides poll. */
#include "velocity9x/nv50_chan.h"
#include "velocity9x/nv50_init.h"
/* The NV34 arm (the GeForce FX 5200) uses nv34_2d.c's fill and copy words,
 * the ones eng_nv34.c issues, and gdi_nv34.c's channel test and
 * submission; both in NV34CODE. */
#include "gdi_nv34.h"

/* runtime.asm, nvidia family only: BAR0 through a 16 MiB selector, and
 * video memory through the framebuffer selector, by 32-bit offset. The
 * helpers are named for the NV3, which they were written for; the GT218's
 * BAR0 is the same 16 MiB and its framebuffer selector the same kind. */
extern WORD FAR PASCAL V9xNv3Selector(DWORD linear);
extern DWORD FAR PASCAL V9xNv3Read(DWORD offset);
extern void FAR PASCAL V9xNv3Write(DWORD offset, DWORD value);
extern DWORD FAR PASCAL V9xNv3FbRead(DWORD offset);
extern void FAR PASCAL V9xNv3FbWrite(DWORD offset, DWORD value);
/* The CPU's write-combining buffers emptied, before a kick. */
extern void FAR PASCAL V9xWcDrain(void);

/* ddi.c: the framebuffer selector's limit, the map's bytes less one. */
extern WORD v9x_map_pages_hi;
extern WORD v9x_map_pages_lo;
/* enable16.c: non-zero when this boot's aperture is write-combined. */
extern WORD v9x_mtrr_wc_active;
#endif

/* ddi.c: the live screen PDEVICE, or NULL between Disable and Enable. This is
 * the driver's own liveness test and the identity an accelerated destination
 * has to match. */
extern V9X_DIB_ENGINE FAR *v9x_driver_pdevice;
extern void v9x_serial_write(const char FAR *message);
extern const V9X_HW16_DEVICE *v9x_hw16_active_device(void);

/* runtime.asm. */
extern DWORD FAR PASCAL V9xLinearBase(void);
extern WORD FAR PASCAL V9xEngineSelector(DWORD linear_base, WORD limit);
extern DWORD FAR PASCAL V9xEngineRead(WORD offset);
extern void FAR PASCAL V9xEngineWrite(WORD offset, DWORD value);
extern void FAR PASCAL V9xEngineImageRow(WORD source_selector,
                                         WORD source_offset, WORD bytes);
extern WORD FAR PASCAL V9xDibBitBltCall(V9X_DIB_ENGINE FAR *destination_device,
                                        WORD destination_x,
                                        WORD destination_y,
                                        V9X_DIB_ENGINE FAR *source_device,
                                        WORD source_x, WORD source_y,
                                        WORD x_extent, WORD y_extent,
                                        DWORD rop,
                                        V9X_DIB_BRUSH FAR *brush,
                                        LPVOID draw_mode);
/*
 * The DIB Engine's two text entries, typed (runtime.asm forwards). The first
 * is the plain software path. The second is the same twelve arguments plus
 * two far pointers to driver callbacks - one that expands the realized string
 * bitmap, one that fills the opaque rectangle - which the DIB Engine calls
 * after it has laid the string out and clipped it. That is the hook every
 * Windows 98 DDK display sample uses for text; the argument order is
 * transcribed from 98DDK\src\display\mini\xga\STRBLT.ASM:78-89 and the two
 * appended pointers from :126-135.
 */
extern DWORD FAR PASCAL V9xDibExtTextOutCall(V9X_DIB_ENGINE FAR *device,
                                             WORD x, WORD y,
                                             V9X_RECT16 FAR *clip_rect,
                                             LPVOID string, short count,
                                             LPVOID font, LPVOID draw_mode,
                                             LPVOID xform, LPVOID dx,
                                             V9X_RECT16 FAR *opaque_rect,
                                             WORD options);
extern DWORD FAR PASCAL V9xDibExtTextOutExtCall(V9X_DIB_ENGINE FAR *device,
                                                WORD x, WORD y,
                                                V9X_RECT16 FAR *clip_rect,
                                                LPVOID string, short count,
                                                LPVOID font, LPVOID draw_mode,
                                                LPVOID xform, LPVOID dx,
                                                V9X_RECT16 FAR *opaque_rect,
                                                WORD options,
                                                void FAR *draw_text_bitmap,
                                                void FAR *draw_opaque_rect);
/* runtime.asm: `rep outsw` of one run of string-bitmap words to PIX_TRANS. */
extern void FAR PASCAL V9xTrioPixTransWords(WORD source_selector,
                                            WORD source_offset, WORD words);

static WORD v9x_gdi_port_in_word(WORD port);
#pragma aux v9x_gdi_port_in_word = "in ax,dx" parm [dx] value [ax] \
    modify exact [ax]

static void v9x_gdi_port_out_word(WORD port, WORD value);
#pragma aux v9x_gdi_port_out_word = "out dx,ax" parm [dx] [ax] \
    modify exact []

static BYTE v9x_gdi_port_in(WORD port);
#pragma aux v9x_gdi_port_in = "in al,dx" parm [dx] value [al] \
    modify exact [al]

static void v9x_gdi_port_out(WORD port, BYTE value);
#pragma aux v9x_gdi_port_out = "out dx,al" parm [dx] [al] modify exact []

#define V9X_HARDWARE_INFO_PATH  V9X_DIAG_HW_INI
#define V9X_SYSTEM_INI          "SYSTEM.INI"
#define V9X_INI_SECTION         "Velocity9x"

/*
 * Compile-time primitive defaults, advanced per rollout build.
 *
 * Build 000 was all zeroes on purpose: every primitive compiled and none of
 * them reachable, so its exit gate could ask whether adding this file changed
 * what the driver does rather than whether the new code was correct.
 *
 * Build 001 turns fill on. It is on because it was measured, not because it
 * was written: the randomized comparison against a DIB Engine reference passes
 * with the engine executing the fills, and it did not pass on the first
 * attempt - the colour came from the wrong field of the realized brush, which
 * is recorded on V9X_DIB_BRUSH_SOLID and was worth an issue of its own.
 *
 * Build 002 turns copy on, non-overlapping only. Build 003 turns overlap on,
 * which is the last of the three: an overlapping same-surface copy is correct
 * only if the engine walks from the corner that keeps it correct, and the
 * direction logic below is what decides that.
 */
/*
 * Master switch. Forced to 0 on 2026-08-27 when the fill path corrupted real
 * Trio64 silicon; back to 1 later the same day with the divergence understood
 * and fixed. The cause was never in the fills: ADVFUNC_CNTL (4AE8H) bit 0 is
 * cleared by DOS-box/VDD activity on real silicon, after which the engine
 * executes commands and discards every write - and 86Box does not model that
 * gate, which is why 11/11 emulated modes passed while hardware failed.
 * v9x_gdi_trio_prepare() now re-asserts the bit per operation; verified on
 * BARRY at 640x480x16 and 800x600x16 with /probe exact (3072/3072) and
 * /accel PASS immediately after deliberate DOS-box poisoning
 * (docs/issues/2026-08-27-gdi-accel-corrupts-display-on-physical-trio64.md).
 */
#define V9X_GDI_DEFAULT_MASTER   1
#define V9X_GDI_DEFAULT_FILL     1
#define V9X_GDI_DEFAULT_COPY     1
#define V9X_GDI_DEFAULT_OVERLAP  1
/* Build 004: monochrome CPU-source expansion, compiled and OFF, which is what
 * the rollout table specifies for this build. */
#define V9X_GDI_DEFAULT_UPLOAD   0
/* Build 005: text through DIB_ExtTextOutExt, Trio64 only. Compiled and OFF,
 * as every new primitive has shipped until a guest and then a card measured
 * it (docs\decisions\2026-09-06-gdi-accel-005-text.md). */
#define V9X_GDI_DEFAULT_TEXT     0

/*
 * Smallest rectangle worth handing to the engine, in pixels.
 *
 * Below this the register programming and the cursor exclusion cost more than
 * the DIB Engine's inner loop, so a small fill accelerated is a small fill
 * made slower. 1024 is 32x32; INI-tunable so the crossover can be measured
 * rather than argued about.
 */
#define V9X_GDI_DEFAULT_THRESHOLD  1024ul
/* Synchronous operations off by default until the Trio64 hang is understood
 * on both physical machines; see the note at the end of BitBlt. */
#define V9X_GDI_DEFAULT_SYNC       0

/*
 * Bounded waits, in iterations. The same numbers the 32-bit HAL uses, and that
 * is not laziness - it is the correction of a derivation that was wrong.
 *
 * These started 64 times shorter, scaled down from the HAL's on the grounds
 * that this driver is built without a -3, so one iteration here is a far call
 * into V9xEngineRead plus a DWORD countdown - 60 to 100 clocks against the flat
 * HAL's ten or so.
 *
 * That argument scaled the wrong quantity. What an iteration costs is not its
 * instructions, it is its bus access: on the Trio64 every spin is an `in ax,dx`
 * on a 9AE8h port, which is ISA-timed at roughly a microsecond and costs
 * exactly the same in 16-bit and in 32-bit code, and on the ViRGE it is an
 * uncached MMIO dword read. The loop overhead is noise beside either. So the
 * two bitnesses' iterations cost about the same, and their limits should be the
 * same order - not a 64th of each other.
 *
 * Measured, which is how the error was found: at 0x00010000 the Trio64 timed
 * out on real uninjected work in exactly its three largest modes -
 * 1024x768x16, 1280x1024x8 and 1280x1024x16 - and poisoned the session, while
 * every mode of 960 KB or less was fine. The ViRGE, whose MMIO read is cheaper
 * than a port cycle, passed all eleven. That is a limit too short for the
 * hardware, not hardware too slow for the limit.
 *
 * The cost of being generous is bounded and paid at most once per session,
 * because an expiry latches the poison: a genuinely hung engine stalls for a
 * few seconds and then acceleration is off for good, which is the trade the
 * 32-bit side already accepts on the same registers.
 *
 * This closes open item 3 of docs\plans\gdi-acceleration.md.
 */
#define V9X_GDI_FIFO_SPIN_LIMIT   0x00200000ul
#define V9X_GDI_IDLE_SPIN_LIMIT   0x00400000ul

/* FIFO slots one accelerated operation needs before it starts writing. */
#define V9X_GDI_FIFO_SLOTS              8ul

/* ROP256 codes, the high word of a GDI Rop. */
#define V9X_ROP256_BLACKNESS          0x00u
#define V9X_ROP256_SRCCOPY            0xccu
#define V9X_ROP256_PATCOPY            0xf0u
#define V9X_ROP256_WHITENESS          0xffu

WORD v9x_gdi_engine_dirty;
WORD v9x_gdi_poisoned;

static V9X_GDI_STATS v9x_gdi;
static DWORD v9x_gdi_fault_inject;
static DWORD v9x_gdi_engine_type;
static DWORD v9x_gdi_engine_caps;
static WORD v9x_gdi_report_pending;

/*
 * What the engine is reachable through, resolved once per Enable.
 *
 * A ViRGE needs its MMIO selector; a Trio64 needs nothing but the fixed
 * 8514/A ports. Zero means "no primitive can run", which is the state every
 * engine-less family stays in for ever.
 */
static WORD v9x_gdi_engine_live;

/*
 * Set while another client owns the engine: 3dfx Glide between its exclusive
 * take and release (dd16.c). Every primitive declines at gate 1 and the DIB
 * Engine draws instead. Unlike the poison it is not a fault and is cleared
 * on release; like it, it lives in DGROUP so a mode set inside Glide's
 * session cannot reset it.
 */
static WORD v9x_gdi_held;

/*
 * Set by a text callback that could not draw what the DIB Engine handed it,
 * read by the ExtTextOut dispatcher when DIB_ExtTextOutExt returns. The
 * callbacks have no decline path of their own - by the time one runs, the DIB
 * Engine has already decided the driver is drawing - so the dispatcher makes
 * good by having DIB_ExtTextOut draw the whole string again in software.
 */
static WORD v9x_gdi_text_failed;
/* GdiAccelSync: wait for every accelerated operation before returning. */
static WORD v9x_gdi_sync;
#ifdef V9X_INTEL_GMA_FAMILY
static WORD v9x_gdi_hsw_thresholds;
#endif

/*
 * Text calls the dispatcher will accept with GdiAccelText off. Armed by
 * V9X_GDITEXTPROBE, spent one per accepted call, so a probe can make a single
 * known string the first accelerated string a machine draws
 * (docs\issues\2026-09-06-text-acceleration-hangs-physical-trio64.md).
 */
static DWORD v9x_gdi_text_probe_calls;

static void v9x_gdi_write(DWORD offset, DWORD value)
{
    V9xEngineWrite((WORD)offset, value);
}

static DWORD v9x_gdi_read(DWORD offset)
{
    return V9xEngineRead((WORD)offset);
}

#ifdef V9X_NVIDIA_FAMILY
/*
 * The NV3 engine's state on this side. eng_nv3.c brings the engine up in
 * the HAL, but GDI draws from boot, before any DirectDraw program has made
 * it do so, and every mode set wipes RAMIN. So this side runs the same
 * bring-up from the same builder whenever RAMIN's mark or PFB_CONFIG_0 is
 * not what that bring-up writes, the test the HAL makes: both sides write
 * identical values, so either one's bring-up satisfies the other's test.
 *
 * The setup is static because it is over a kilobyte and BitBlt runs on the
 * caller's stack.
 */
static struct v9x_nv3_setup v9x_gdi_nv3_setup;
/* Video memory offset of RAMIN's end, from the chip's reserve hook. */
static DWORD v9x_gdi_nv3_ramin_top;
/* The free count latched after this side's bring-up; 0 until one ran in
 * this mode, which is what makes the first operation after an Enable
 * bring the engine up here. */
static DWORD v9x_gdi_nv3_empty;
/* The PFB_CONFIG_0 that bring-up wrote. */
static DWORD v9x_gdi_nv3_pfb;

/*
 * The GT218's (NV50) engine on this side. Michael's choice A
 * (docs\plans\nvidia-gt218-gdi-engine.md): only the HAL builds the
 * channel (engines\eng_nv50.c). This side draws on it when it is live,
 * which it tests before every operation, and on the CPU otherwise, so GDI
 * is accelerated from the first DirectDraw use in a boot on, and the
 * channel outlives mode sets. Nothing is initialised here.
 *
 * The reserve's video memory offset, from the chip's reserve hook, as
 * v9x_gdi_nv50_live last read it; 0 when it found none.
 */
static DWORD v9x_gdi_nv50_reserve;
/* The chip's reserve hook, kept at Enable. The hook answers 0 until
 * DirectDraw first sizes its heap (dd16.c, v9x_dd_refresh_framebuffer),
 * which is after Enable, so it is asked per operation, not at Enable:
 * asked at Enable it kept the arm off for the whole first boot
 * (M-BXMFA8, step 5.4). */
static DWORD (*v9x_gdi_nv50_reserve_hook)(void);
static WORD v9x_gdi_nv50_live(void);

/*
 * The FX 5200's (NV34) engine on this side, on the GT218's pattern: only
 * the HAL builds the channel (engines\eng_nv34.c), and this side draws on
 * it when it is live, tested before every operation, and on the CPU
 * otherwise. Nothing is initialised here. The push buffer's video-memory
 * offset, from the chip's reserve hook at Enable (a constant for this
 * row, nv34_hw16.c); 0 when it does not fit the framebuffer selector.
 */
static DWORD v9x_gdi_nv34_reserve;
#endif

/*
 * Consume one armed fault injection.
 *
 * Mirrors the 32-bit injector (docs\decisions\2026-08-16-engine-fault-
 * injection.md): an armed count is spent by the production bounded waits
 * falling into their existing timeout tail, so the injector drives the
 * shipping recovery path rather than a parallel test one. The consequence
 * this build owns is that on a default 000 build no GDI bounded wait ever
 * runs, so an armed injection is never consumed and Poisoned stays 0 -
 * honestly. The harness gates its injection step on a primitive being enabled
 * for exactly that reason.
 */
static WORD v9x_gdi_fault_injected(void)
{
    if (v9x_gdi_fault_inject == 0ul) {
        return 0u;
    }
    --v9x_gdi_fault_inject;
    v9x_gdi.fault_inject = v9x_gdi_fault_inject;
    return 1u;
}

/*
 * Read one S3 CRTC register. Index then data, the same two ports the engine
 * reset below already uses, so this adds no new hardware surface.
 */
static BYTE v9x_gdi_crtc_read(BYTE index)
{
    v9x_gdi_port_out(V9X_CRTC_INDEX, index);
    return v9x_gdi_port_in(V9X_CRTC_DATA);
}

/*
 * CR66 bit 1 is the ViRGE/DX graphics-engine reset the Windows 98 S3 sample
 * uses, and it is touched only after a bounded wait has already expired. The
 * Trio64 has no recovery at all - the 32-bit side measured that a forced
 * timeout there raises idle_timeouts and leaves reset_count flat - so this is
 * deliberately ViRGE-only rather than a family-wide gesture.
 */
static void v9x_gdi_recover(void)
{
    BYTE cr66;

#ifdef V9X_MGA_FAMILY
    /*
     * An ILOAD that was sent too few dwords waits for the rest for ever
     * (MGA-1064SG 5.5.7). Writing OPMODE's byte 0 "will terminate the
     * current DMA sequence" (p.4-66); the dword is written back unchanged
     * because writes go through V9xEngineWrite whole. Whether that also
     * releases the drawing engine is not stated, and no timeout has been
     * seen to find out. The poison has already cleared engine_live; the
     * selector is still allocated, and without one the write does nothing.
     */
    if (v9x_gdi_engine_type == V9X_DD_ENGINE_TYPE_MGA) {
        v9x_gdi_write(V9X_MGA_OPMODE, v9x_gdi_read(V9X_MGA_OPMODE));
        ++v9x_gdi.resets;
        return;
    }
#endif
    if (v9x_gdi_engine_type != V9X_DD_ENGINE_TYPE_S3_VIRGE_DX) {
        return;
    }
    v9x_gdi_port_out(V9X_CRTC_INDEX, V9X_VIRGE_CRTC_CR66);
    cr66 = v9x_gdi_port_in(V9X_CRTC_DATA);
    v9x_gdi_port_out(V9X_CRTC_DATA,
                     (BYTE)(cr66 | V9X_VIRGE_CR66_ENGINE_RESET));
    v9x_gdi_port_out(V9X_CRTC_DATA, cr66);
    ++v9x_gdi.resets;
}

/*
 * Latch the session-long poison.
 *
 * This can run at interrupt time, on a software-cursor draw that took the
 * BeginAccess slow path, so it may touch nothing but DGROUP: no
 * WritePrivateProfileString, no serial port. The report is deferred to
 * whichever of the next BitBlt or Disable arrives first.
 */
static void v9x_gdi_poison(void)
{
    v9x_gdi_poisoned = 1u;
    v9x_gdi.poisoned = 1ul;
    v9x_gdi_engine_live = 0u;
    v9x_gdi.enabled = 0ul;
    v9x_gdi_report_pending = 1u;
    v9x_gdi_recover();
}

void v9x_gdi_accel_flush_report(void)
{
    if (v9x_gdi_report_pending == 0u) {
        return;
    }
    v9x_gdi_report_pending = 0u;
    v9x_serial_write("V9X-DRV gdi-poisoned\r\n");
    {
        /* runtime.asm: the directory must exist before this write; on a boot
         * poisoned this early it may not yet. */
        extern void FAR PASCAL V9xEnsureDiagDir(void);
        V9xEnsureDiagDir();
    }
    WritePrivateProfileString("Velocity9xHardware", "GdiAcceleration",
                              "gdi-poisoned", V9X_DIAG_HW_INI);
}

/* ViRGE SUBSYS_STAT carries a FIFO free-slot count and an idle bit. */
static DWORD v9x_gdi_virge_status(void)
{
    return v9x_gdi_read(V9X_VIRGE_ENGINE_STATUS);
}

static DWORD v9x_gdi_virge_fifo_free(DWORD status)
{
    return (status & V9X_VIRGE_STATUS_FIFO_MASK) >>
           V9X_VIRGE_STATUS_FIFO_SHIFT;
}

static WORD v9x_gdi_wait_fifo(DWORD entries)
{
    DWORD spins;

    if (v9x_gdi_engine_live == 0u) {
        return 0u;
    }
    if (v9x_gdi_fault_injected() == 0u) {
        if (v9x_gdi_virge_fifo_free(v9x_gdi_virge_status()) >= entries) {
            return 1u;
        }
        spins = V9X_GDI_FIFO_SPIN_LIMIT;
        while (spins-- != 0ul) {
            if (v9x_gdi_virge_fifo_free(v9x_gdi_virge_status()) >= entries) {
                return 1u;
            }
        }
    }
    ++v9x_gdi.fifo_timeouts;
    v9x_gdi_poison();
    return 0u;
}

static WORD v9x_gdi_wait_idle(void)
{
    DWORD spins;

    if (v9x_gdi_engine_live == 0u) {
        return 0u;
    }
    if (v9x_gdi_fault_injected() == 0u) {
        spins = V9X_GDI_IDLE_SPIN_LIMIT;
        if (v9x_gdi_engine_type == V9X_DD_ENGINE_TYPE_S3_TRIO64) {
            do {
                if ((v9x_gdi_port_in_word(V9X_TRIO_CMD_STATUS) &
                     V9X_TRIO_STATUS_BUSY) == 0u) {
                    return 1u;
                }
            } while (spins-- != 0ul);
#ifdef V9X_MGA_FAMILY
        } else if (v9x_gdi_engine_type == V9X_DD_ENGINE_TYPE_MGA) {
            do {
                if (v9x_mga_status_busy(v9x_gdi_read(V9X_MGA_STATUS)) ==
                        0ul) {
                    /*
                     * The engine's writes do not flush the chip's CPU read
                     * cache, and any VGA register write invalidates it
                     * (MGA-1064SG 5.1.6); the CPU reads the framebuffer
                     * next, as on the HAL side (eng_mga.c). The CRTC index
                     * written back with its own value changes nothing else,
                     * so this is safe at interrupt time between another
                     * caller's index and data cycles.
                     */
                    v9x_gdi_port_out(V9X_CRTC_INDEX,
                                     v9x_gdi_port_in(V9X_CRTC_INDEX));
                    return 1u;
                }
            } while (spins-- != 0ul);
#endif
#ifdef V9X_TDFX_FAMILY
        } else if (v9x_gdi_engine_type == V9X_DD_ENGINE_TYPE_TDFX) {
            /* Idle is three consecutive reads with the busy bit clear
             * (docs\specifications\vsa100-registers.md, status), as in
             * eng_tdfx.c. */
            WORD clear = 0u;

            do {
                if (v9x_tdfx_status_busy(v9x_gdi_read(V9X_TDFX_2D_STATUS)) ==
                        0ul) {
                    if (++clear >= 3u) {
                        return 1u;
                    }
                } else {
                    clear = 0u;
                }
            } while (spins-- != 0ul);
#endif
#ifdef V9X_NVIDIA_FAMILY
        } else if (v9x_gdi_engine_type == V9X_DD_ENGINE_TYPE_NV3) {
            /* rivafb's nv3Busy, as in eng_nv3.c: busy while the free count
             * is below the latched empty count or PGRAPH STATUS bit 0 is
             * set. MMIO reads only, so safe at interrupt time. */
            do {
                if ((V9xNv3Read(V9X_NV3_USER_FREE) & V9X_NV3_FREE_MASK) >=
                        v9x_gdi_nv3_empty &&
                    (V9xNv3Read(V9X_NV3_PGRAPH_STATUS) &
                     V9X_NV3_STATUS_BUSY) == 0ul) {
                    return 1u;
                }
            } while (spins-- != 0ul);
        } else if (v9x_gdi_engine_type == V9X_DD_ENGINE_TYPE_NV50) {
            /* eng_nv50.c's idle test: IB get at PFIFO's PUT (whoever kicked
             * last waited for PUT to show it), the pusher drained, PGRAPH
             * idle. A latched PFIFO or PGRAPH error, or a pusher error, is
             * no idle. MMIO reads only, so safe at interrupt time. */
            do {
                if (V9xNv3Read(V9X_NV50_PFIFO_IB_GET) ==
                        V9xNv3Read(V9X_NV50_PFIFO_IB_PUT) &&
                    V9xNv3Read(V9X_NV50_PFIFO_DMA_GET) ==
                        V9xNv3Read(V9X_NV50_PFIFO_DMA_PUT) &&
                    V9xNv3Read(V9X_NV50_PGRAPH_STATUS) == 0ul) {
                    if (V9xNv3Read(V9X_NV50_PFIFO_INTR) != 0ul ||
                        V9xNv3Read(V9X_NV50_PGRAPH_INTR) != 0ul ||
                        (V9xNv3Read(V9X_NV50_PFIFO_DMA_STATE) >>
                         V9X_NV50_PFIFO_DMA_ERROR_SHIFT) != 0ul) {
                        break;
                    }
                    return 1u;
                }
            } while (spins-- != 0ul);
        } else if (v9x_gdi_engine_type == V9X_DD_ENGINE_TYPE_NV34) {
            /* eng_nv34.c's idle test: the pusher's GET at PFIFO's PUT
             * (whoever kicked last waited for PUT to show it), PGRAPH
             * idle. MMIO reads only, so safe at interrupt time. */
            do {
                if (V9xNv3Read(V9X_NV34_USER_GET) ==
                        V9xNv3Read(V9X_NV34_CACHE1_DMA_PUT) &&
                    V9xNv3Read(V9X_NV34_PGRAPH_STATUS) == 0ul) {
                    return 1u;
                }
            } while (spins-- != 0ul);
#endif
#ifdef V9X_INTEL_GMA_FAMILY
        } else if (v9x_gdi_engine_type == V9X_DD_ENGINE_TYPE_INTEL_GEN75) {
            if (v9x_gdi_hsw_idle() != 0u) {
                return 1u;
            }
#endif
        } else {
            do {
                if ((v9x_gdi_virge_status() & V9X_VIRGE_STATUS_IDLE) != 0ul) {
                    return 1u;
                }
            } while (spins-- != 0ul);
        }
    }
    ++v9x_gdi.idle_timeouts;
    v9x_gdi_poison();
    return 0u;
}

/*
 * The BeginAccess slow path, reached from runtime.asm only when the dirty flag
 * is set.
 *
 * Interrupt-time constraints apply: MMIO, ports and DGROUP only. The drain
 * clears the flag whether or not the engine went idle, because a poisoned
 * engine will never go idle and leaving the flag set would take every later
 * CPU access down this path for nothing. The pixels stay correct either way -
 * the failed operation was completed by the DIB Engine.
 */
void __loadds FAR PASCAL V9xGdiBeginAccessSlow(void)
{
    ++v9x_gdi.drains;
    (void)v9x_gdi_wait_idle();
    v9x_gdi_engine_dirty = 0u;
}

/*
 * Hand the engine to another client or take it back. Handing it over waits
 * for the engine to go idle first, dirty or not: the busy bit covers the
 * whole engine, so this also outlasts the HAL's last blit, which leaves no
 * flag on this side. The wait is the BeginAccess drain and poisons on a
 * timeout, as any bounded wait here does.
 */
void v9x_gdi_accel_hold(WORD held)
{
    /* The GT218 has nothing to wait for until the HAL's channel exists,
     * and its idle test reads PFIFO, which is unmeasured before then (see
     * the NV50 arm of v9x_gdi_accel_configure). */
    if (held != 0u && v9x_gdi_engine_live != 0u
#ifdef V9X_NVIDIA_FAMILY
        && (v9x_gdi_engine_type != V9X_DD_ENGINE_TYPE_NV50 ||
            v9x_gdi_nv50_live() != 0u)
        && (v9x_gdi_engine_type != V9X_DD_ENGINE_TYPE_NV34 ||
            v9x_gdi_nv34_live(v9x_gdi_nv34_reserve) != 0u)
#endif
        ) {
        V9xGdiBeginAccessSlow();
    }
    v9x_gdi_held = held;
}

/*
 * One accelerated operation, resolved from the DDI arguments before any
 * register is touched. Gathering it first is what lets the gates run
 * cheapest-first without the primitives re-deriving anything.
 */
typedef struct v9x_gdi_op {
    DWORD base;              /* destination byte offset into the aperture */
    DWORD pitch;
    DWORD color;             /* physical fill colour, already depth-sized */
    WORD rop256;             /* the GDI Rop's high byte, unchanged         */
    /* Monochrome CPU source, build 004. Zero selector means "not an upload". */
    WORD source_selector;
    DWORD source_bits_offset;   /* 32-bit: deBits is an fword, not a word   */
    WORD source_stride;
    WORD source_bit_offset;  /* the source x within its first byte, 0..7    */
    WORD upload_bytes;       /* whole source bytes to feed per row          */
    DWORD foreground;
    DWORD background;
    WORD bytes_per_pixel;
    WORD destination_x;
    WORD destination_y;
    WORD source_x;
    WORD source_y;
    WORD width;
    WORD height;
#ifdef V9X_MGA_FAMILY
    /* The MGA fill or copy, built at gate 8 so a rectangle the builder
     * refuses declines before the cursor is excluded. */
    struct v9x_mga_writes mga;
#endif
#ifdef V9X_TDFX_FAMILY
    /* The VSA-100 fill or copy, built at gate 8 for the same reason. */
    struct v9x_tdfx_blt tdfx;
#endif
#ifdef V9X_NVIDIA_FAMILY
    /* The NV3 fill or copy, likewise. */
    struct v9x_nv3_op nv3;
    /* The NV50 push, likewise: at most 43 words (the copy). */
    v9x_u32 nv50_words[48];
    v9x_u32 nv50_count;
#endif
} V9X_GDI_OP;

#ifdef V9X_NVIDIA_FAMILY
/* The NV34 push words, built at gate 8 likewise. Static, as the NV3's
 * setup is: up to 96 dwords, and BitBlt runs on the caller's stack. One
 * BitBlt at a time (the Win16 mutex). */
static struct v9x_nv34_op v9x_gdi_nv34_op;
#endif

static WORD v9x_gdi_virge_fill(const V9X_GDI_OP *op)
{
    DWORD command;

    if (v9x_gdi_wait_fifo(V9X_GDI_FIFO_SLOTS) == 0u) {
        return 0u;
    }
    /*
     * The ROP goes into the command word rather than being normalised into a
     * colour. That is what the reference driver does - DoBltNoDSP puts the
     * ROP256 code straight into CMD_SET bits 24:17 and writes no colour at all
     * for BLACKNESS and WHITENESS - and it is better than normalising for a
     * concrete reason: with an all-ones mono pattern the engine generates the
     * pixel values itself from the ROP, so BLACKNESS and WHITENESS need no
     * opinion about what black and white are. Only PATCOPY reads the colour.
     */
    command = ((DWORD)op->rop256 << V9X_VIRGE_CMD_ROP_SHIFT) |
              V9X_VIRGE_CMD_MONO_PATTERN |
              V9X_VIRGE_CMD_X_POSITIVE | V9X_VIRGE_CMD_Y_POSITIVE |
              V9X_VIRGE_CMD_DRAW_ENABLE |
              ((DWORD)(op->bytes_per_pixel - 1u) << 2);
    v9x_gdi_write(V9X_VIRGE_DEST_BASE, op->base);
    v9x_gdi_write(V9X_VIRGE_PATTERN_FG, op->color);
    v9x_gdi_write(V9X_VIRGE_DEST_SRC_STRIDE, op->pitch << 16);
    /* An all-ones mono pattern is what turns a pattern blit into a solid
     * fill, so no realized-brush pattern is ever parsed. */
    v9x_gdi_write(V9X_VIRGE_MONO_PAT_0, 0xfffffffful);
    v9x_gdi_write(V9X_VIRGE_MONO_PAT_1, 0xfffffffful);
    v9x_gdi_write(V9X_VIRGE_RECT_WH,
                  (((DWORD)op->width - 1ul) << 16) | (DWORD)op->height);
    v9x_gdi_write(V9X_VIRGE_RECT_DEST_XY,
                  ((DWORD)op->destination_x << 16) |
                  (DWORD)op->destination_y);
    /* Autoexecute is left clear, so this write is what starts the blit. */
    v9x_gdi_write(V9X_VIRGE_COMMAND, command);
    return 1u;
}

/*
 * Screen-to-screen SRCCOPY on the ViRGE 2D engine.
 *
 * Overlap is handled by direction rather than by row order: the engine walks
 * from whichever corner keeps a same-surface copy correct, which is why the
 * scan direction is derived from the rectangles. Mirrors v9x_virge_copy in
 * src\display32\engines\eng_s3_virge.c, whose measured result is
 * docs\decisions\2026-08-14-virge-blitter.md.
 */
static WORD v9x_gdi_virge_copy(const V9X_GDI_OP *op)
{
    DWORD command;
    DWORD source_x = (DWORD)op->source_x;
    DWORD source_y = (DWORD)op->source_y;
    DWORD destination_x = (DWORD)op->destination_x;
    DWORD destination_y = (DWORD)op->destination_y;
    WORD x_positive = 1u;
    WORD y_positive = 1u;

    /*
     * Scan direction for an overlapping same-surface copy. Build 003's whole
     * correctness rests on these five lines, so the reasoning is here rather
     * than in a decision record nobody reads while editing this function.
     *
     * The rule: flip Y when the copy moves down; otherwise, and only if the
     * copy stays on the same rows, flip X when it moves right.
     *
     * Why the "otherwise" is safe, which is the part worth checking. Once rows
     * are walked from the far end, the source row for any destination row lies
     * in the direction not yet written - moving down and walking bottom-up, the
     * source row is above and still intact - and the two rows are *different
     * rows*, so within-row order cannot alias anything. The X test is therefore
     * needed only when the copy stays on one row, which is exactly when it is
     * applied. Enumerated: down-any-x flips Y only; up-any-x flips nothing;
     * same-row-right flips X; same-row-left flips nothing. All four are safe.
     *
     * The reference driver is more conservative and flips X whenever the
     * destination x exceeds the source x, independent of the Y flip
     * (ScreenToScreenBlt in 98DDK\src\display\mini\s3v\S3BLT.ASM compares
     * the packed (x,y) dword for its second test). That is also correct, and
     * the difference is not a disagreement about the hardware - it is one
     * driver testing a condition the other has already made irrelevant.
     */
    if (destination_y > source_y) {
        y_positive = 0u;
        source_y += (DWORD)op->height - 1ul;
        destination_y += (DWORD)op->height - 1ul;
    } else if (destination_y == source_y && destination_x > source_x) {
        x_positive = 0u;
        source_x += (DWORD)op->width - 1ul;
        destination_x += (DWORD)op->width - 1ul;
    }

    if (v9x_gdi_wait_fifo(V9X_GDI_FIFO_SLOTS) == 0u) {
        return 0u;
    }
    command = V9X_VIRGE_CMD_ROP_SRCCOPY | V9X_VIRGE_CMD_DRAW_ENABLE |
              ((DWORD)(op->bytes_per_pixel - 1u) << 2) |
              (x_positive != 0u ? V9X_VIRGE_CMD_X_POSITIVE : 0ul) |
              (y_positive != 0u ? V9X_VIRGE_CMD_Y_POSITIVE : 0ul);
    v9x_gdi_write(V9X_VIRGE_SRC_BASE, op->base);
    v9x_gdi_write(V9X_VIRGE_DEST_BASE, op->base);
    v9x_gdi_write(V9X_VIRGE_DEST_SRC_STRIDE,
                  (op->pitch << 16) | op->pitch);
    v9x_gdi_write(V9X_VIRGE_RECT_WH,
                  (((DWORD)op->width - 1ul) << 16) | (DWORD)op->height);
    v9x_gdi_write(V9X_VIRGE_RECT_SRC_XY, (source_x << 16) | source_y);
    v9x_gdi_write(V9X_VIRGE_RECT_DEST_XY,
                  (destination_x << 16) | destination_y);
    v9x_gdi_write(V9X_VIRGE_COMMAND, command);
    return 1u;
}

/*
 * Monochrome CPU-source expansion on the ViRGE (build 004).
 *
 * The CPU writes one bit per pixel into the image-transfer window and the
 * engine expands it to the destination depth, which is eight times less
 * CPU-to-bus traffic at 8 bpp and sixteen times less at 16 - the whole reason
 * this primitive is worth having when a colour upload is not
 * (docs\decisions6-08-27-gdi-accel-004-design.md).
 *
 * Two things here are counter-intuitive and both are copied from the reference
 * driver's MonoSourceBlt rather than reasoned out:
 *
 * 1. THE COLOURS ARE SWAPPED - for THIS source. A GDI monochrome BitBlt source
 *    uses a set bit for the background colour and a clear bit for the text
 *    colour, so the reference writes DRAWMODE.TextColor to SRC_BG and
 *    DRAWMODE.bkColor to SRC_FG to get the conventional result. This comment
 *    used to blame the ViRGE for reading a set bit as background; the text
 *    primitive measured otherwise on 2026-09-06 (a DIB Engine string bitmap,
 *    set bit = glyph, needs the registers straight), so the convention is
 *    GDI's, not the chip's. The reference's own comment describes it: "the
 *    monochrome foreground/background bit designations are reversed from the
 *    typical designation ... The foreground/background color settings are
 *    reversed to convert bits back to the expected designations." Getting this
 *    wrong produces a correctly shaped blit in inverted colours - the same
 *    class of defect as the build 001 fill colour, and equally invisible to
 *    reasoning.
 *
 * 2. THE CLIP RECTANGLE IS LOAD BEARING. A mono source starts at an arbitrary
 *    bit within a byte, and the engine can only be fed whole bytes. So the
 *    transfer starts at the byte containing the first source pixel, the
 *    destination x is moved LEFT by that bit offset to line the pixels up, and
 *    the leading padding pixels then fall outside the true destination
 *    rectangle - where hardware clipping discards them. Without the clip they
 *    would be drawn.
 */
static WORD v9x_gdi_virge_upload(const V9X_GDI_OP *op)
{
    DWORD command;
    DWORD row;
    DWORD source_offset = op->source_bits_offset;
    /* Destination shifted left to absorb the source's bit offset, and the true
     * rectangle kept for the clip. Both are last-pixel-inclusive, as the
     * engine's clip registers expect. */
    WORD shifted_x = (WORD)(op->destination_x - op->source_bit_offset);

    if (v9x_gdi_wait_fifo(V9X_GDI_FIFO_SLOTS) == 0u) {
        return 0u;
    }
    command = ((DWORD)op->rop256 << V9X_VIRGE_CMD_ROP_SHIFT) |
              V9X_VIRGE_CMD_SRC_SYS | V9X_VIRGE_CMD_SRC_MONO |
              V9X_VIRGE_CMD_CPU_ALIGN_DWORD | V9X_VIRGE_CMD_CLIP_ENABLE |
              V9X_VIRGE_CMD_X_POSITIVE | V9X_VIRGE_CMD_Y_POSITIVE |
              V9X_VIRGE_CMD_DRAW_ENABLE |
              ((DWORD)(op->bytes_per_pixel - 1u) << 2);

    v9x_gdi_write(V9X_VIRGE_DEST_BASE, op->base);
    v9x_gdi_write(V9X_VIRGE_DEST_SRC_STRIDE, op->pitch << 16);
    v9x_gdi_write(V9X_VIRGE_CLIP_L_R,
                  ((DWORD)op->destination_x << 16) |
                  (DWORD)(op->destination_x + op->width - 1u));
    v9x_gdi_write(V9X_VIRGE_CLIP_T_B,
                  ((DWORD)op->destination_y << 16) |
                  (DWORD)(op->destination_y + op->height - 1u));
    /* Swapped, deliberately - see note 1 above. */
    v9x_gdi_write(V9X_VIRGE_SRC_BG_COLOR, op->background);
    v9x_gdi_write(V9X_VIRGE_SRC_FG_COLOR, op->foreground);
    v9x_gdi_write(V9X_VIRGE_RECT_WH,
                  (((DWORD)(op->upload_bytes * 8u) - 1ul) << 16) |
                  (DWORD)op->height);
    v9x_gdi_write(V9X_VIRGE_RECT_DEST_XY,
                  ((DWORD)shifted_x << 16) | (DWORD)op->destination_y);
    v9x_gdi_write(V9X_VIRGE_COMMAND, command);

    /*
     * Feed the rows. The window is a port rather than memory, so every row
     * restarts at offset 0, and there is no FIFO polling in this loop - the
     * engine throttles the bus itself and a pacing loop would be a slower way
     * to do nothing (the reference's ColorSourceBlt does the same).
     */
    for (row = 0ul; row < (DWORD)op->height; ++row) {
        /* The cast is safe by the gate's 64 KiB bound and is written out so
         * the narrowing is deliberate rather than incidental. */
        V9xEngineImageRow(op->source_selector, (WORD)source_offset,
                          op->upload_bytes);
        source_offset += (DWORD)op->source_stride;
    }
    return 1u;
}

#ifdef V9X_MGA_FAMILY
static void v9x_gdi_mga_emit(const struct v9x_mga_writes *writes)
{
    DWORD index;

    for (index = 0ul; index < writes->count; ++index) {
        v9x_gdi_write(writes->offsets[index], writes->values[index]);
    }
}

/*
 * One MGA fill or copy, built at gate 8 by the builder eng_mga.c uses.
 *
 * Waits for idle first rather than for FIFO slots: idle means the 32-entry
 * FIFO is empty (STATUS dwgengsts, p.4-74), and the setup and the operation
 * together are at most fifteen writes.
 *
 * The per-mode state - pixel width, plane mask, clip window - is written
 * before every operation, for the reason v9x_gdi_trio_prepare gives: it is
 * write-only, so nothing here can tell whether a DOS box's BIOS mode set or
 * anything else changed it since the last call, and the HAL writes the same
 * values on its own schedule. Its last write goes to YDSTLEN + 100h, which
 * starts the engine; the setup writes go to the plain registers and start
 * nothing.
 */
static WORD v9x_gdi_mga_draw(const V9X_GDI_OP *op)
{
    struct v9x_mga_writes setup;

    if (v9x_mga_build_setup((v9x_u32)op->bytes_per_pixel, &setup) !=
            V9X_STATUS_OK) {
        return 0u;
    }
    if (v9x_gdi_wait_idle() == 0u) {
        return 0u;
    }
    v9x_gdi_mga_emit(&setup);
    v9x_gdi_mga_emit(&op->mga);
    return 1u;
}
#endif

#ifdef V9X_TDFX_FAMILY
/*
 * One VSA-100 fill or copy, built at gate 8 by the builder eng_tdfx.c uses.
 * Waits for idle first, as the MGA arm does; the builder's writes carry
 * their own setup (open clip, no colour key) and end with the command,
 * whose initiate bit starts the engine, so there is no separate per-mode
 * state to restore.
 */
static WORD v9x_gdi_tdfx_draw(const V9X_GDI_OP *op)
{
    DWORD index;

    if (v9x_gdi_wait_idle() == 0u) {
        return 0u;
    }
    for (index = 0ul; index < op->tdfx.count; ++index) {
        v9x_gdi_write(op->tdfx.offsets[index], op->tdfx.values[index]);
    }
    return 1u;
}
#endif

#ifdef V9X_NVIDIA_FAMILY
static void v9x_gdi_nv3_put(const struct v9x_nv3_write *writes, DWORD count)
{
    DWORD index;

    for (index = 0ul; index < count; ++index) {
        V9xNv3Write(writes[index].offset, writes[index].value);
    }
}

/*
 * The engine brought up for the screen's mode, here if not already: the
 * order eng_nv3.c's bring-up uses, which is rivafb's LoadStateExt, then
 * the bindings, the latched free count and the defaults. A PGRAPH that
 * does not go idle after the bindings poisons the session. Derived from
 * riva_hw.c: Copyright 1993-1999 NVIDIA, Corporation.  All rights
 * reserved. Provided "as is"; the notice in full is in
 * packaging\win98se\NOTICES.TXT.
 */
static WORD v9x_gdi_nv3_ready(DWORD bytes_per_pixel, DWORD width,
                              DWORD height, DWORD pitch)
{
    struct v9x_nv3_setup *setup = &v9x_gdi_nv3_setup;
    DWORD index;
    DWORD spins;

    if (v9x_gdi_nv3_empty != 0ul &&
        V9xNv3FbRead(v9x_nv3_ramin_vram_offset(
            v9x_gdi_nv3_ramin_top, V9X_NV3_RAMIN_MARK_OFFSET)) ==
            V9X_NV3_RAMIN_MARK_VALUE &&
        V9xNv3Read(V9X_NV3_PFB_CONFIG_0) == v9x_gdi_nv3_pfb) {
        return 1u;
    }
    v9x_gdi_nv3_empty = 0ul;
    if (v9x_nv3_build_setup(bytes_per_pixel, width, height, pitch, setup) !=
            V9X_STATUS_OK) {
        return 0u;
    }
    v9x_gdi_nv3_put(setup->before, setup->before_count);
    for (index = 0ul; index < setup->ramin_count; ++index) {
        V9xNv3FbWrite(v9x_nv3_ramin_vram_offset(v9x_gdi_nv3_ramin_top,
                                                setup->ramin[index].offset),
                      setup->ramin[index].value);
    }
    v9x_gdi_nv3_put(setup->after, setup->after_count);
    v9x_gdi_nv3_put(setup->bind, setup->bind_count);
    spins = V9X_GDI_IDLE_SPIN_LIMIT;
    while ((V9xNv3Read(V9X_NV3_PGRAPH_STATUS) & V9X_NV3_STATUS_BUSY) != 0ul) {
        if (spins-- == 0ul) {
            ++v9x_gdi.idle_timeouts;
            v9x_gdi_poison();
            return 0u;
        }
    }
    v9x_gdi_nv3_empty = V9xNv3Read(V9X_NV3_USER_FREE) & V9X_NV3_FREE_MASK;
    if (v9x_gdi_nv3_empty == 0ul) {
        /* No FIFO room at idle is no engine; the idle test would pass on
         * anything. */
        v9x_gdi_poison();
        return 0u;
    }
    v9x_gdi_nv3_put(setup->defaults, setup->defaults_count);
    v9x_gdi_nv3_pfb = v9x_nv3_pfb_config(bytes_per_pixel, width);
    return 1u;
}

/*
 * One NV3 fill or copy, built at gate 8 by the builder eng_nv3.c uses.
 * Waits for idle first, as eng_nv3.c does: the surface registers are
 * written directly and the methods then all fit in the empty FIFO.
 */
static WORD v9x_gdi_nv3_draw(const V9X_GDI_OP *op, DWORD width, DWORD height)
{
    if (v9x_gdi_nv3_ready((DWORD)op->bytes_per_pixel, width, height,
                          op->pitch) == 0u) {
        return 0u;
    }
    if (v9x_gdi_wait_idle() == 0u) {
        return 0u;
    }
    v9x_gdi_nv3_put(op->nv3.surface, op->nv3.surface_count);
    v9x_gdi_nv3_put(op->nv3.methods, op->nv3.method_count);
    return 1u;
}

/* The HAL's channel is live at the reserve: its table entry is there and
 * PGRAPH holds its context (the values eng_nv50.c tests, from nv50_2d.c).
 * The pushbuffer and IB ring, inside the reserve, have to lie inside the
 * framebuffer selector, which reaches them by offset. Reads only. */
static WORD v9x_gdi_nv50_live(void)
{
    DWORD map_limit = ((DWORD)v9x_map_pages_hi << 16) |
                      (DWORD)v9x_map_pages_lo;

    v9x_gdi_nv50_reserve = 0ul;
    if (v9x_gdi_nv50_reserve_hook == 0) {
        return 0u;
    }
    v9x_gdi_nv50_reserve = v9x_gdi_nv50_reserve_hook();
    if (v9x_gdi_nv50_reserve == 0ul ||
        v9x_gdi_nv50_reserve + V9X_NV50_REGION_BYTES - 1ul > map_limit) {
        v9x_gdi_nv50_reserve = 0ul;
        return 0u;
    }
    return V9xNv3Read(V9X_NV50_PFIFO_CHAN(1ul)) ==
               v9x_nv50_live_chan_entry(v9x_gdi_nv50_reserve) &&
           V9xNv3Read(V9X_NV50_PGRAPH_CTX) ==
               v9x_nv50_live_context(v9x_gdi_nv50_reserve);
}

/* A kick shows in PFIFO's copy of PUT at once in every run measured; this
 * only has to end. */
#define V9X_GDI_NV50_PUT_SPINS 0x00010000ul

/*
 * One NV50 fill or copy, built at gate 8 by nv50_2d.c, the builder
 * eng_nv50.c uses, on the channel the HAL built. Waits for idle first, as
 * eng_nv50.c does; the next IB entry goes where PFIFO's IB get then
 * stands, the push and the entry through the framebuffer selector, the
 * write-combining buffers emptied, then the kick, and a wait for PFIFO's
 * PUT to show it so the next idle test means what it says.
 */
static WORD v9x_gdi_nv50_draw(const V9X_GDI_OP *op)
{
    DWORD push = v9x_nv50_live_push(v9x_gdi_nv50_reserve);
    DWORD ring = v9x_nv50_live_ib(v9x_gdi_nv50_reserve);
    v9x_u32 entry[2];
    DWORD at;
    DWORD next;
    DWORD index;
    DWORD spins;

    if (v9x_gdi_wait_idle() == 0u) {
        return 0u;
    }
    at = V9xNv3Read(V9X_NV50_PFIFO_IB_GET);
    if (at >= V9X_NV50_IB_ENTRIES) {
        v9x_gdi_poison();
        return 0u;
    }
    for (index = 0ul; index < op->nv50_count; ++index) {
        V9xNv3FbWrite(push + index * 4ul, op->nv50_words[index]);
    }
    v9x_nv50_ib_entry(push, op->nv50_count, entry);
    V9xNv3FbWrite(ring + at * 8ul, entry[0]);
    V9xNv3FbWrite(ring + at * 8ul + 4ul, entry[1]);
    V9xWcDrain();
    next = v9x_nv50_ib_next(at);
    V9xNv3Write(V9X_NV50_USERD(1ul) + V9X_NV50_USERD_IB_PUT, next);
    spins = V9X_GDI_NV50_PUT_SPINS;
    while (V9xNv3Read(V9X_NV50_PFIFO_IB_PUT) != next) {
        if (spins-- == 0ul) {
            ++v9x_gdi.idle_timeouts;
            v9x_gdi_poison();
            return 0u;
        }
    }
    return 1u;
}

/*
 * One NV34 operation, built at gate 8 by nv34_2d.c, the builder
 * eng_nv34.c uses, on the channel the HAL built: idle first, then
 * gdi_nv34.c writes the words at PFIFO's PUT as eng_nv34.c does. A failed
 * submission is an engine not to be fed again.
 */
static WORD v9x_gdi_nv34_draw(void)
{
    if (v9x_gdi_wait_idle() == 0u) {
        return 0u;
    }
    if (v9x_gdi_nv34_submit(v9x_gdi_nv34_reserve, &v9x_gdi_nv34_op) !=
            V9X_GDI_NV34_DONE) {
        ++v9x_gdi.idle_timeouts;
        v9x_gdi_poison();
        return 0u;
    }
    return 1u;
}
#endif

/*
 * Establish the engine's latched global state.
 *
 * Everything here is write-only and undefined or inherited, and the databook
 * lists it as the setup every drawing operation depends on (DB014-B 13.4.2).
 * Before this existed the driver programmed only the per-operation registers -
 * colour, mix, coordinates, extent, command - and inherited clipping, colour
 * compare, the write mask and the destination base from whatever had used the
 * engine previously. In emulation that inheritance is a zeroed struct and
 * everything works; on real Trio64 silicon it is whatever the BIOS, the VDD or
 * a DirectDraw session left, and the fills went nowhere.
 *
 * Written before the per-operation registers, and written on every operation
 * rather than once at Enable: the 32-bit HAL drives the same engine through the
 * same registers with no lock shared with this side, so state established once
 * here could be changed underneath by a DirectDraw blit between two GDI calls.
 */
static void v9x_gdi_trio_prepare(void)
{
    /*
     * The one that was the actual hardware defect: ADVFUNC_CNTL bit 0. DOS-box
     * activity clears it on real silicon (0x008B measured dropping to 0x008A),
     * after which the engine executes every command and writes nothing - the
     * exact "busy toggles, pixels vanish" signature this file's fills showed
     * on BARRY. The register is Read/Write, so assert the bit and preserve
     * the rest; count the restores so a field failure can show whether the
     * environment is flipping it.
     */
    WORD advfunc = v9x_gdi_port_in_word(V9X_TRIO_ADVFUNC_CNTL);

    v9x_gdi.last_advfunc = (DWORD)advfunc;
    if ((advfunc & V9X_TRIO_ADVFUNC_ENABLE) == 0u) {
        v9x_gdi_port_out_word(V9X_TRIO_ADVFUNC_CNTL,
                              (WORD)(advfunc | V9X_TRIO_ADVFUNC_ENABLE));
        ++v9x_gdi.advfunc_restores;
    }
    /* Both bases in the first MByte of display memory, no external clipping,
     * no colour compare. */
    v9x_gdi_port_out_word(V9X_TRIO_MULTIFUNC_CNTL, V9X_TRIO_MULT_MISC2);
    v9x_gdi_port_out_word(V9X_TRIO_MULTIFUNC_CNTL, V9X_TRIO_MULT_MISC);
    /* All planes enabled for writing. */
    v9x_gdi_port_out_word(V9X_TRIO_WRT_MASK, V9X_TRIO_WRT_MASK_ALL);
    /*
     * The clip rectangle, opened to the engine's full 12-bit coordinate space.
     * The dispatcher's geometry gate has already bounded the operation to the
     * surface, so a second and narrower bound here would only be another thing
     * to get wrong - and with EXT CLIP now known to be clear, wide open means
     * wide open.
     */
    v9x_gdi_port_out_word(V9X_TRIO_MULTIFUNC_CNTL, V9X_TRIO_SCISSORS_T);
    v9x_gdi_port_out_word(V9X_TRIO_MULTIFUNC_CNTL, V9X_TRIO_SCISSORS_L);
    v9x_gdi_port_out_word(V9X_TRIO_MULTIFUNC_CNTL,
                          (WORD)(V9X_TRIO_SCISSORS_B | V9X_TRIO_SCISSORS_MAX));
    v9x_gdi_port_out_word(V9X_TRIO_MULTIFUNC_CNTL,
                          (WORD)(V9X_TRIO_SCISSORS_R | V9X_TRIO_SCISSORS_MAX));
}

/*
 * Solid rectangle fill on the Trio32/64 enhanced 8514/A engine, per the
 * databook section 13.3.3 sequence the 32-bit side already drives.
 *
 * This engine has no per-surface base or stride: it walks display memory as
 * one surface at the display pitch, so the destination's byte offset has to be
 * folded into the y coordinate, which the gates have already required to be a
 * whole number of scan lines.
 */
static WORD v9x_gdi_trio_fill(const V9X_GDI_OP *op)
{
    DWORD y = op->base / op->pitch + (DWORD)op->destination_y;

    if (v9x_gdi_wait_idle() == 0u) {
        return 0u;
    }
    v9x_gdi_trio_prepare();
    v9x_gdi_port_out_word(V9X_TRIO_FRGD_MIX, V9X_TRIO_FRGD_MIX_NEW);
    v9x_gdi_port_out_word(V9X_TRIO_FRGD_COLOR, (WORD)op->color);
    v9x_gdi_port_out_word(V9X_TRIO_MULTIFUNC_CNTL,
                          V9X_TRIO_PIXEL_CNTL_FRGD_MIX);
    v9x_gdi_port_out_word(V9X_TRIO_CUR_X, op->destination_x);
    v9x_gdi_port_out_word(V9X_TRIO_CUR_Y, (WORD)y);
    v9x_gdi_port_out_word(V9X_TRIO_MAJ_AXIS_PCNT, (WORD)(op->width - 1u));
    v9x_gdi_port_out_word(V9X_TRIO_MULTIFUNC_CNTL, (WORD)(op->height - 1u));
    v9x_gdi.last_status_entry =
        (DWORD)v9x_gdi_port_in_word(V9X_TRIO_CMD_STATUS);
    v9x_gdi_port_out_word(V9X_TRIO_CMD_STATUS, V9X_TRIO_CMD_RECT_SOLID);
    v9x_gdi.last_status_issued =
        (DWORD)v9x_gdi_port_in_word(V9X_TRIO_CMD_STATUS);
    /* Where the engine's memory origin is being taken from. See the note on
     * last_cr6a: a non-zero bank would put this fill outside the displayed
     * part of video memory. */
    v9x_gdi.last_cr50 = (DWORD)v9x_gdi_crtc_read(0x50u);
    v9x_gdi.last_cr6a = (DWORD)v9x_gdi_crtc_read(0x6au);
    v9x_gdi.last_cr51 = (DWORD)v9x_gdi_crtc_read(0x51u);
    v9x_gdi.last_cr31 = (DWORD)v9x_gdi_crtc_read(0x31u);
    return 1u;
}

static WORD v9x_gdi_trio_copy(const V9X_GDI_OP *op)
{
    DWORD rows = op->base / op->pitch;
    DWORD source_y = rows + (DWORD)op->source_y;
    DWORD destination_y = rows + (DWORD)op->destination_y;
    DWORD source_x = (DWORD)op->source_x;
    DWORD destination_x = (DWORD)op->destination_x;
    WORD command = (WORD)(V9X_TRIO_CMD_BITBLT | V9X_TRIO_CMD_INC_X |
                          V9X_TRIO_CMD_INC_Y);

    if (destination_y > source_y) {
        command = (WORD)(command & ~V9X_TRIO_CMD_INC_Y);
        source_y += (DWORD)op->height - 1ul;
        destination_y += (DWORD)op->height - 1ul;
    } else if (destination_y == source_y && destination_x > source_x) {
        command = (WORD)(command & ~V9X_TRIO_CMD_INC_X);
        source_x += (DWORD)op->width - 1ul;
        destination_x += (DWORD)op->width - 1ul;
    }

    if (v9x_gdi_wait_idle() == 0u) {
        return 0u;
    }
    /* The copy path skipped the latched-state setup; the ADVFUNC guard it now
     * carries applies to every enhanced-engine operation equally. */
    v9x_gdi_trio_prepare();
    v9x_gdi_port_out_word(V9X_TRIO_FRGD_MIX, V9X_TRIO_FRGD_MIX_COPY);
    v9x_gdi_port_out_word(V9X_TRIO_MULTIFUNC_CNTL,
                          V9X_TRIO_PIXEL_CNTL_FRGD_MIX);
    v9x_gdi_port_out_word(V9X_TRIO_CUR_X, (WORD)source_x);
    v9x_gdi_port_out_word(V9X_TRIO_CUR_Y, (WORD)source_y);
    v9x_gdi_port_out_word(V9X_TRIO_DESTX_DIASTP, (WORD)destination_x);
    v9x_gdi_port_out_word(V9X_TRIO_DESTY_AXSTP, (WORD)destination_y);
    v9x_gdi_port_out_word(V9X_TRIO_MAJ_AXIS_PCNT, (WORD)(op->width - 1u));
    v9x_gdi_port_out_word(V9X_TRIO_MULTIFUNC_CNTL, (WORD)(op->height - 1u));
    v9x_gdi_port_out_word(V9X_TRIO_CMD_STATUS, command);
    return 1u;
}

#ifdef V9X_NVIDIA_FAMILY
/*
 * The FX 5200's text: the bitmap expanded by the GDI rectangle
 * (gdi_nv34.c), idle before and after, as the other primitives here. A
 * submission that did not complete poisons the arm; one the builder
 * refused leaves the string to the DIB Engine.
 */
static WORD v9x_gdi_nv34_text_draw(const V9X_GDI_TEXT_OP *op,
                                   const BYTE FAR *bits, WORD rows)
{
    WORD result;

    if (v9x_gdi_wait_idle() == 0u) {
        return 0u;
    }
    result = v9x_gdi_nv34_text(v9x_gdi_nv34_reserve, &v9x_gdi_nv34_op, op,
                               bits, rows);
    if (result == V9X_GDI_NV34_FAILED) {
        ++v9x_gdi.idle_timeouts;
        v9x_gdi_poison();
        return 0u;
    }
    if (result != V9X_GDI_NV34_DONE) {
        return 0u;
    }
    return v9x_gdi_wait_idle();
}
#endif

/*
 * Wait for the Trio64 command FIFO to report every slot free.
 *
 * This is the pacing for CPU-fed data, and it is deliberately the most
 * conservative reading of a register nobody here has a databook page for: the
 * low byte of CMD_STATUS is all zero when the FIFO is empty under either of
 * the two bit conventions the 8514/A family has used, and eight is the depth
 * the original adapter had. What a write to a full FIFO does on this chip is
 * not known - held off, or lost - so the text path never finds out. The cost
 * is one ISA-timed port read per eight words, which on a string of a hundred
 * words is a tenth of the transfer. Tunable once measured, not before.
 *
 * Same shape as the other bounded waits: an expiry counts, poisons, and
 * returns zero. The caller decides what to do with a transfer already in
 * flight - see v9x_gdi_trio_text.
 */
static WORD v9x_gdi_trio_wait_fifo_empty(void)
{
    DWORD spins;

    if (v9x_gdi_engine_live == 0u) {
        return 0u;
    }
    if (v9x_gdi_fault_injected() == 0u) {
        spins = V9X_GDI_FIFO_SPIN_LIMIT;
        do {
            if ((v9x_gdi_port_in_word(V9X_TRIO_CMD_STATUS) &
                 V9X_TRIO_STATUS_FIFO_MASK) == 0u) {
                return 1u;
            }
        } while (spins-- != 0ul);
    }
    ++v9x_gdi.fifo_timeouts;
    v9x_gdi_poison();
    return 0u;
}

/*
 * Monochrome expansion of a string bitmap on the Trio64: a CPU-data rectangle
 * fill, mix selected per pixel by the bits written to PIX_TRANS. The register
 * meanings are with the constants in s3_engine_regs.h.
 *
 * The rectangle is words_per_row * 16 pixels wide, not width_bytes * 8: the
 * engine consumes exactly sixteen pixels per word written and runs rows
 * together with no padding, so a row that is not a whole number of words
 * would spill its last word's remaining bits into the next row. Rounding the
 * width up to whole words keeps every row on a word boundary, and the extra
 * pixels - eight of them, at most, on an odd width_bytes - are cut off by the
 * scissors, whose right edge the caller bounds at the true bitmap width. That
 * odd last byte is written on its own as the low half of a word rather than
 * read as a word from the buffer, because the byte after it may be the next
 * row's first byte or, on the last row, past the end of the selector.
 *
 * Two things differ from the fill and copy primitives, deliberately. The
 * scissors are narrowed to the clip rather than opened wide, because clipping
 * is what the DIB Engine has asked this callback to do and the engine's clip
 * registers are the one place it can be done without touching the bits. And
 * the primitive waits for the engine to go idle before returning, where the
 * fill and copy return with the command still in flight: the DIB Engine ends
 * its own cursor exclusion the moment the callback returns, with CPU writes
 * that do not pass through deBeginAccess, so the dirty-flag drain that
 * protects the other primitives would not run here.
 *
 * The scissors and the pixel-control register are restored behind the data,
 * in FIFO order, because the 32-bit HAL drives this same engine and programs
 * neither - a narrowed clip left behind would cut the next DirectDraw blit.
 *
 * A bounded wait expiring part way through does not stop the feed. The engine
 * has been told how many pixels to expect, and the remaining words are the
 * cheapest way to let it finish and settle, whether the wait really failed or
 * was a fault injection. The caller then flags the string for the software
 * redraw regardless, so the pixels end up right either way.
 */
static WORD v9x_gdi_trio_text(const V9X_GDI_TEXT_OP *op)
{
    WORD whole_words = (WORD)(op->width_bytes >> 1);
    WORD tail_byte = (WORD)(op->width_bytes & 1u);
    WORD words_per_row = (WORD)(whole_words + tail_byte);
    WORD ok = 1u;
    WORD row;

    if (v9x_gdi_wait_idle() == 0u) {
        return 0u;
    }
    v9x_gdi_trio_prepare();
    v9x_gdi_port_out_word(V9X_TRIO_MULTIFUNC_CNTL,
                          (WORD)(V9X_TRIO_SCISSORS_T | op->clip_top));
    v9x_gdi_port_out_word(V9X_TRIO_MULTIFUNC_CNTL,
                          (WORD)(V9X_TRIO_SCISSORS_L | op->clip_left));
    v9x_gdi_port_out_word(V9X_TRIO_MULTIFUNC_CNTL,
                          (WORD)(V9X_TRIO_SCISSORS_B | op->clip_bottom));
    v9x_gdi_port_out_word(V9X_TRIO_MULTIFUNC_CNTL,
                          (WORD)(V9X_TRIO_SCISSORS_R | op->clip_right));
    v9x_gdi_port_out_word(V9X_TRIO_FRGD_MIX, V9X_TRIO_FRGD_MIX_NEW);
    v9x_gdi_port_out_word(V9X_TRIO_BKGD_MIX,
                          op->transparent != 0u ? V9X_TRIO_BKGD_MIX_DEST
                                                : V9X_TRIO_BKGD_MIX_NEW);
    v9x_gdi_port_out_word(V9X_TRIO_FRGD_COLOR, (WORD)op->foreground);
    v9x_gdi_port_out_word(V9X_TRIO_BKGD_COLOR, (WORD)op->background);
    v9x_gdi_port_out_word(V9X_TRIO_MULTIFUNC_CNTL,
                          V9X_TRIO_PIXEL_CNTL_CPU_MIX);
    v9x_gdi_port_out_word(V9X_TRIO_CUR_X, op->x);
    v9x_gdi_port_out_word(V9X_TRIO_CUR_Y, op->y);
    v9x_gdi_port_out_word(V9X_TRIO_MAJ_AXIS_PCNT,
                          (WORD)(words_per_row * 16u - 1u));
    v9x_gdi_port_out_word(V9X_TRIO_MULTIFUNC_CNTL, (WORD)(op->height - 1u));
    v9x_gdi_port_out_word(V9X_TRIO_CMD_STATUS, V9X_TRIO_CMD_RECT_CPU_MONO);

    for (row = 0u; row < op->height; ++row) {
        WORD offset = (WORD)(op->source_offset + row * op->width_bytes);
        WORD remaining = whole_words;

        while (remaining != 0u) {
            WORD burst = remaining < V9X_TRIO_FIFO_BURST_WORDS
                             ? remaining : V9X_TRIO_FIFO_BURST_WORDS;

            if (ok != 0u && v9x_gdi_trio_wait_fifo_empty() == 0u) {
                ok = 0u;
            }
            V9xTrioPixTransWords(op->source_selector, offset, burst);
            offset = (WORD)(offset + burst * 2u);
            remaining = (WORD)(remaining - burst);
        }
        if (tail_byte != 0u) {
            const BYTE FAR *last =
                (const BYTE FAR *)(((DWORD)op->source_selector << 16) |
                                   (DWORD)offset);

            if (ok != 0u && v9x_gdi_trio_wait_fifo_empty() == 0u) {
                ok = 0u;
            }
            v9x_gdi_port_out_word(V9X_TRIO_PIX_TRANS, (WORD)*last);
        }
    }

    if (ok != 0u && v9x_gdi_trio_wait_fifo_empty() == 0u) {
        ok = 0u;
    }
    v9x_gdi_port_out_word(V9X_TRIO_MULTIFUNC_CNTL, V9X_TRIO_SCISSORS_T);
    v9x_gdi_port_out_word(V9X_TRIO_MULTIFUNC_CNTL, V9X_TRIO_SCISSORS_L);
    v9x_gdi_port_out_word(V9X_TRIO_MULTIFUNC_CNTL,
                          (WORD)(V9X_TRIO_SCISSORS_B | V9X_TRIO_SCISSORS_MAX));
    v9x_gdi_port_out_word(V9X_TRIO_MULTIFUNC_CNTL,
                          (WORD)(V9X_TRIO_SCISSORS_R | V9X_TRIO_SCISSORS_MAX));
    v9x_gdi_port_out_word(V9X_TRIO_MULTIFUNC_CNTL,
                          V9X_TRIO_PIXEL_CNTL_FRGD_MIX);
    if (ok != 0u && v9x_gdi_wait_idle() == 0u) {
        ok = 0u;
    }
    return ok;
}

/*
 * The same string bitmap on the ViRGE: build 004's monochrome expansion
 * (MONOSRCBLT - a BitBLT with a CPU-supplied 1-bpp source through the
 * image-transfer window) with the clip set to the DIB Engine's rectangle and
 * the transparent bit following the callback's flag.
 *
 * The colours are NOT crossed here, and the first build had them crossed the
 * way build 004's upload does. Measured on the ViRGE/DX in A8U4I5, 2026-09-06:
 * opaque labels drew and every transparent label vanished - the TRANSPARENT
 * bit skips the pixels that take SRC_BG_COLOR, and with the text colour in that
 * register those were the glyphs. Which also corrects build 004's explanation
 * of its own swap: the ViRGE does not read a set mono bit as "background";
 * GDI's monochrome BitBlt source convention does - a 1 there is the background
 * colour and a 0 the text colour, so the upload crosses the registers to match
 * GDI. The DIB Engine's string bitmap uses the opposite convention, a set bit
 * is a glyph pixel, which the text dump showed byte for byte. Straight colours,
 * then: SRC_FG_COLOR is the text colour and SRC_BG_COLOR the background, and
 * transparency skips the background. The S3 sample writes them the same way
 * (TEXT_BT.ASM).
 *
 * Rows are fed with V9xEngineImageRow, which writes whole dwords and
 * assembles a short tail without reading past the row; the command is told
 * width_bytes * 8 pixels per row and discards the padding bits itself. Waits
 * idle before returning for the reason the Trio64 primitive gives: the DIB
 * Engine un-excludes the cursor the moment the callback returns.
 */
static WORD v9x_gdi_virge_text(const V9X_GDI_TEXT_OP *op)
{
    DWORD command;
    DWORD row;
    DWORD source_offset = op->source_offset;

    if (v9x_gdi_wait_fifo(V9X_GDI_FIFO_SLOTS) == 0u) {
        return 0u;
    }
    command = ((DWORD)V9X_ROP256_SRCCOPY << V9X_VIRGE_CMD_ROP_SHIFT) |
              V9X_VIRGE_CMD_SRC_SYS | V9X_VIRGE_CMD_SRC_MONO |
              V9X_VIRGE_CMD_CPU_ALIGN_DWORD | V9X_VIRGE_CMD_CLIP_ENABLE |
              V9X_VIRGE_CMD_X_POSITIVE | V9X_VIRGE_CMD_Y_POSITIVE |
              V9X_VIRGE_CMD_DRAW_ENABLE |
              ((DWORD)(op->bytes_per_pixel - 1u) << 2);
    if (op->transparent != 0u) {
        command |= V9X_VIRGE_CMD_TRANSPARENT;
    }
    v9x_gdi_write(V9X_VIRGE_DEST_BASE, op->base);
    v9x_gdi_write(V9X_VIRGE_DEST_SRC_STRIDE, op->pitch << 16);
    v9x_gdi_write(V9X_VIRGE_CLIP_L_R,
                  ((DWORD)op->clip_left << 16) | (DWORD)op->clip_right);
    v9x_gdi_write(V9X_VIRGE_CLIP_T_B,
                  ((DWORD)op->clip_top << 16) | (DWORD)op->clip_bottom);
    v9x_gdi_write(V9X_VIRGE_SRC_BG_COLOR, op->background);
    v9x_gdi_write(V9X_VIRGE_SRC_FG_COLOR, op->foreground);
    v9x_gdi_write(V9X_VIRGE_RECT_WH,
                  (((DWORD)op->width_bytes * 8ul - 1ul) << 16) |
                  (DWORD)op->height);
    v9x_gdi_write(V9X_VIRGE_RECT_DEST_XY,
                  ((DWORD)op->x << 16) | (DWORD)op->y);
    v9x_gdi_write(V9X_VIRGE_COMMAND, command);
    for (row = 0ul; row < (DWORD)op->height; ++row) {
        V9xEngineImageRow(op->source_selector, (WORD)source_offset,
                          op->width_bytes);
        source_offset += (DWORD)op->width_bytes;
    }
    return v9x_gdi_wait_idle();
}

#ifdef V9X_MGA_FAMILY
/*
 * The same string bitmap on the MGA: ILOAD with expansion, values from
 * v9x_mga_build_expand. The DIB Engine's bitmap is width_bytes * 8 pixels
 * by height rows with no padding between rows, so it goes to the engine
 * as one linear stream, and the rows above and below the clip are not sent
 * at all: the vertical clip is done here by starting further into the
 * bitmap, the horizontal one by CXBNDRY. Colours straight, for the reason
 * v9x_gdi_virge_text gives: a set bit is a glyph pixel.
 *
 * The data goes to DMAWIN through V9xEngineImageRow, one window's worth
 * at a time from offset 0, which assembles the last partial dword without
 * reading past the bitmap. Exactly v9x_mga_expand_dwords dwords must
 * follow the start: the engine waits for ever on fewer and reads more as
 * register writes (section 5.5.7), so a mismatch declines before anything
 * is written.
 *
 * OPMODE is put in DMA BLIT write mode first; its reset value would have
 * the window read as register indices. Afterwards the setup goes in again
 * to open CXBNDRY, because the HAL writes it once per mode and would
 * otherwise draw through this string's clip. Waits idle before returning,
 * as the S3 primitives do: the DIB Engine un-excludes the cursor next.
 */
static WORD v9x_gdi_mga_text(const V9X_GDI_TEXT_OP *op)
{
    struct v9x_mga_expand expand;
    struct v9x_mga_writes setup;
    struct v9x_mga_writes writes;
    DWORD skip = (DWORD)op->clip_top - (DWORD)op->y;
    DWORD rows = (DWORD)op->clip_bottom - (DWORD)op->clip_top + 1ul;
    DWORD source = (DWORD)op->source_offset + skip * (DWORD)op->width_bytes;
    DWORD remaining = rows * (DWORD)op->width_bytes;

    expand.vram_bytes = op->base +
        op->pitch * ((DWORD)op->clip_bottom + 1ul);
    expand.target_offset = op->base;
    expand.pitch_bytes = op->pitch;
    expand.bytes_per_pixel = (v9x_u32)op->bytes_per_pixel;
    expand.left = (v9x_u32)op->x;
    expand.top = (v9x_u32)op->clip_top;
    expand.width = (v9x_u32)op->width_bytes * 8ul;
    expand.height = rows;
    expand.clip_left = (v9x_u32)op->clip_left;
    expand.clip_right = (v9x_u32)op->clip_right;
    expand.foreground = op->foreground;
    expand.background = op->background;
    expand.transparent = op->transparent != 0u ? 1ul : 0ul;
    if (v9x_mga_build_setup(expand.bytes_per_pixel, &setup) !=
            V9X_STATUS_OK ||
        v9x_mga_build_expand(&expand, &writes) != V9X_STATUS_OK ||
        v9x_mga_expand_dwords(&expand) != (remaining + 3ul) / 4ul) {
        return 0u;
    }

    if (v9x_gdi_wait_idle() == 0u) {
        return 0u;
    }
    v9x_gdi_mga_emit(&setup);
    v9x_gdi_write(V9X_MGA_OPMODE,
                  v9x_mga_opmode_for_iload(v9x_gdi_read(V9X_MGA_OPMODE)));
    v9x_gdi_mga_emit(&writes);
    while (remaining != 0ul) {
        WORD chunk = remaining > V9X_MGA_DMAWIN_BYTES
                         ? (WORD)V9X_MGA_DMAWIN_BYTES : (WORD)remaining;

        /* Both stay inside the bitmap's selector: the callback bounded the
         * whole bitmap to 64 KiB of it. */
        V9xEngineImageRow(op->source_selector, (WORD)source, chunk);
        source += (DWORD)chunk;
        remaining -= (DWORD)chunk;
    }
    if (v9x_gdi_wait_idle() == 0u) {
        return 0u;
    }
    v9x_gdi_mga_emit(&setup);
    return 1u;
}
#endif

/*
 * Lift a software cursor out of the rectangle about to be drawn.
 *
 * Called through the PDEVICE, exactly as the reference blitter does
 * (98DDK\src\display\mini\s3v\S3BLT.ASM:1778 calls deCursorExclude, which
 * DIBENG.INC:45 defines as an alias for deBeginAccess, with the blit rectangle
 * and CURSOREXCLUDE). The right and bottom coordinates it wants are the last
 * pixel drawn, not one past it.
 *
 * This also drains any pending engine work, because our own dirty-check stub
 * sits in front of DIB_BeginAccess - which is the correct order: the cursor
 * exclusion is a CPU write to the framebuffer, and it must not overtake an
 * engine command already in flight.
 */
static void v9x_gdi_exclude_cursor(V9X_DIB_ENGINE FAR *device,
                                   const V9X_GDI_OP *op, WORD is_copy)
{
    V9X_CURSOR_EXCLUDE_PROC exclude =
        (V9X_CURSOR_EXCLUDE_PROC)device->deBeginAccess;
    WORD left = op->destination_x;
    WORD top = op->destination_y;
    WORD right = op->destination_x;
    WORD bottom = op->destination_y;

    if (exclude == 0) {
        return;
    }
    /*
     * A fill excludes its destination; a screen-to-screen copy has to exclude
     * the union of source and destination, and the reference driver keeps two
     * separate routines for exactly that distinction - B_SWCursorExcludeRect
     * for the pattern paths and B_SWCursorExcludeUnion for DSP_ScreenBlt
     * (S3BLT.ASM).
     *
     * The reason is specific to a copy: the engine READS the source. A software
     * cursor sitting over the source rectangle is part of the framebuffer, so
     * the engine would copy the cursor's pixels into the destination and leave
     * a second cursor painted on the screen. Excluding only the destination
     * lifts the cursor from where the pixels land and not from where they come
     * from.
     *
     * The union is the bounding box of the two equal-sized rectangles, which is
     * what B_SWCursorExcludeUnion computes: min of the origins, and max of the
     * origins plus the extent, less one for the last pixel drawn.
     *
     * Note the harness cannot catch this. /accel parks the pointer in the far
     * corner so the readback is not polluted by it, which by construction makes
     * it blind to every cursor interaction. The window-drag soak is what covers
     * this, and it is the reason build 002's exit gate asks for one.
     */
    if (is_copy != 0u) {
        left = op->destination_x < op->source_x ? op->destination_x
                                               : op->source_x;
        top = op->destination_y < op->source_y ? op->destination_y
                                              : op->source_y;
        right = op->destination_x > op->source_x ? op->destination_x
                                                : op->source_x;
        bottom = op->destination_y > op->source_y ? op->destination_y
                                                  : op->source_y;
    }
    (void)exclude((void FAR *)device, left, top,
                  (WORD)(right + op->width - 1u),
                  (WORD)(bottom + op->height - 1u),
                  V9X_CURSOREXCLUDE);
}

/*
 * Resolve this chip's engine and decide what may run.
 *
 * The capability mask comes from the chip module's own engine descriptor, the
 * same one dd16.c hands to DirectDraw, so a chip that does not claim
 * SOLID_FILL cannot have a GDI fill enabled on its behalf. An engine-less
 * family leaves v9x_gdi_engine_live at zero and every gate below short-circuits
 * on it.
 */
void v9x_gdi_accel_configure(void)
{
    const V9X_HW16_DEVICE *device = v9x_hw16_active_device();
    DWORD control_base = 0ul;
    DWORD aperture_bytes = 0ul;
    DWORD enabled = 0ul;
    DWORD caps;
    WORD master;
#ifdef V9X_INTEL_GMA_FAMILY
    DWORD gtt_base = 0ul;
    DWORD ring_base = 0ul;
    DWORD ring_size = 0ul;
    DWORD reserve = 0ul;
#endif

    v9x_gdi.dwSize = sizeof(V9X_GDI_STATS);
    v9x_gdi.abi = V9X_DD_SHARED_ABI;
    /* Every primitive below is compiled into every family's binary, so what is
     * advertised is a property of the source and not of the chip. What the
     * chip will actually run is `enabled`. */
    v9x_gdi.advertised = V9X_GDI_PRIM_FILL | V9X_GDI_PRIM_COPY |
                         V9X_GDI_PRIM_OVERLAP | V9X_GDI_PRIM_UPLOAD |
                         V9X_GDI_PRIM_TEXT;
    v9x_gdi_engine_type = V9X_DD_ENGINE_TYPE_NONE;
    v9x_gdi_engine_caps = 0ul;
    v9x_gdi_engine_live = 0u;
#ifdef V9X_NVIDIA_FAMILY
    /* Every Enable is a mode set, which wipes RAMIN. */
    v9x_gdi_nv3_empty = 0ul;
#endif

    if (device != 0 && device->fill_engine_descriptor != 0) {
#ifndef V9X_INTEL_GMA_FAMILY
        /* The 2D path has no use for a second aperture; it is discarded
         * here rather than made optional, so every implementer writes it.
         * The Gen3 arm uses the GTT and the ring (declared above). */
        DWORD gtt_base = 0ul;
        DWORD ring_base = 0ul;
        DWORD ring_size = 0ul;
#endif

        device->fill_engine_descriptor(V9xLinearBase(), &control_base,
                                       &aperture_bytes, &v9x_gdi_engine_type,
                                       &v9x_gdi_engine_caps, &gtt_base,
                                       &ring_base, &ring_size);
    }
    v9x_gdi.engine_type = v9x_gdi_engine_type;
#ifdef V9X_INTEL_GMA_FAMILY
    /*
     * The reserve the ring was opened at, by the same call dd16.c makes; a
     * hook that refused hands back the size unchanged. Read here because
     * gdi_gen3.c and cursor16.c sit in LEAFCODE and cannot call the hook,
     * a near pointer into _TEXT. Then the hardware cursor, from the same
     * descriptor at the same point: a new mode may move the pipes and
     * clear its image. It does not depend on GdiAccel.
     */
    if (v9x_gdi_engine_type == V9X_DD_ENGINE_TYPE_INTEL_GEN3 &&
        v9x_hw16.reserve_video_memory != 0 && v9x_vbe_vram_bytes != 0ul) {
        reserve = v9x_hw16.reserve_video_memory(v9x_vbe_vram_bytes, 0ul);
    }
    v9x_cursor_configure(v9x_gdi_engine_type, control_base, aperture_bytes,
                         gtt_base, reserve, v9x_vbe_vram_bytes,
                         device != 0 ? device->device_id : 0u);
#endif

    master = (WORD)GetPrivateProfileInt(V9X_INI_SECTION, "GdiAccel",
                                        V9X_GDI_DEFAULT_MASTER,
                                        V9X_SYSTEM_INI);
    v9x_gdi_sync = (WORD)GetPrivateProfileInt(V9X_INI_SECTION, "GdiAccelSync",
                                              V9X_GDI_DEFAULT_SYNC,
                                              V9X_SYSTEM_INI);
    v9x_gdi.sync = (DWORD)v9x_gdi_sync;
    v9x_gdi.threshold = (DWORD)GetPrivateProfileInt(
        V9X_INI_SECTION, "GdiAccelThreshold",
        0, V9X_SYSTEM_INI);
#ifdef V9X_INTEL_GMA_FAMILY
    /* Haswell's own smaller thresholds (gate 7), unless the INI sets one:
     * a 0 read means the key is absent. */
    v9x_gdi_hsw_thresholds =
        (v9x_gdi_engine_type == V9X_DD_ENGINE_TYPE_INTEL_GEN75 &&
         v9x_gdi.threshold == 0ul) ? 1u : 0u;
#endif
    if (v9x_gdi.threshold == 0ul) {
        v9x_gdi.threshold = V9X_GDI_DEFAULT_THRESHOLD;
    }
    if (master != 0u) {
        if (GetPrivateProfileInt(V9X_INI_SECTION, "GdiAccelFill",
                                 V9X_GDI_DEFAULT_FILL, V9X_SYSTEM_INI) != 0) {
            enabled |= V9X_GDI_PRIM_FILL;
        }
        if (GetPrivateProfileInt(V9X_INI_SECTION, "GdiAccelCopy",
                                 V9X_GDI_DEFAULT_COPY, V9X_SYSTEM_INI) != 0) {
            enabled |= V9X_GDI_PRIM_COPY;
        }
        if (GetPrivateProfileInt(V9X_INI_SECTION, "GdiAccelOverlap",
                                 V9X_GDI_DEFAULT_OVERLAP,
                                 V9X_SYSTEM_INI) != 0) {
            enabled |= V9X_GDI_PRIM_OVERLAP;
        }
        if (GetPrivateProfileInt(V9X_INI_SECTION, "GdiAccelUpload",
                                 V9X_GDI_DEFAULT_UPLOAD,
                                 V9X_SYSTEM_INI) != 0) {
            enabled |= V9X_GDI_PRIM_UPLOAD;
        }
        /* The MGA's text ships on: it was measured before it shipped
         * (docs\decisions\2026-10-09-mga2064w-text-on-the-engine.md), and
         * the S3 default is that family's own unfinished question. The
         * FX 5200's is on too (2026-12-07). */
        if (GetPrivateProfileInt(V9X_INI_SECTION, "GdiAccelText",
                                 (v9x_gdi_engine_type ==
                                      V9X_DD_ENGINE_TYPE_MGA ||
                                  v9x_gdi_engine_type ==
                                      V9X_DD_ENGINE_TYPE_NV34)
                                     ? 1 : V9X_GDI_DEFAULT_TEXT,
                                 V9X_SYSTEM_INI) != 0) {
            enabled |= V9X_GDI_PRIM_TEXT;
        }
    }
    /* The chip is the authority on capability, and an overlap-capable copy is
     * still a copy: overlap without copy would enable nothing. Text is a fill
     * variant on the one chip that has it, so it follows the fill capability
     * and is then narrowed to that chip below. */
    caps = v9x_gdi_engine_caps;
#ifdef V9X_INTEL_GMA_FAMILY
    /*
     * Gen3's descriptor claims no 2D bit: the HAL routes DirectDraw's blits
     * by engine type (gma950_hw16.c). GDI takes the screen copy, which makes
     * the CPU read uncached memory, and leaves fills on the CPU, which writes
     * write-combined memory nearly as fast as the blitter and pays no
     * submission and wait; text measured 3 to 5 times slower on the blitter
     * (docs\decisions\2026-11-24-gen3-gdi-copies-and-text-on-the-netbook.md).
     */
    if (v9x_gdi_engine_type == V9X_DD_ENGINE_TYPE_INTEL_GEN3) {
        caps = V9X_DD_ENGINE_CAP_SCREEN_COPY;
    }
    /*
     * Haswell (gdi_hsw.c, GitHub PR 54): copies, inversion and icon draws
     * on the BCS ring, at RGB565 and XRGB8888 on the real framebuffer.
     * Every Haswell and Ivy Bridge row; Ivy Bridge's BCS ring is the same
     * HAL ring DirectDraw already blits on (docs\decisions\2026-10-21-
     * ivybridge-bcs-blits.md). The mobile HD 4000 is on without a run.
     * Sandy Bridge shares the engine type but carries its chip bit, and is
     * left to the DIB Engine until one is measured.
     */
    if (v9x_gdi_engine_type == V9X_DD_ENGINE_TYPE_INTEL_GEN75) {
        caps = V9X_DD_ENGINE_CAP_SCREEN_COPY;
        v9x_gdi.advertised |= V9X_GDI_PRIM_INVERT | V9X_GDI_PRIM_ICON;
        if (master != 0u) {
            enabled |= V9X_GDI_PRIM_INVERT | V9X_GDI_PRIM_ICON;
        }
        if ((v9x_gdi_engine_caps & V9X_DD_ENGINE_CAP_GEN6_SNB) != 0ul ||
            device == 0 || device->screen_shadow != 0 ||
            v9x_driver_pdevice == 0 ||
            (v9x_driver_pdevice->deBitsPixel != 32u &&
             (v9x_driver_pdevice->deBitsPixel != 16u ||
              (v9x_driver_pdevice->deFlags & V9X_DE_FIVE6FIVE) == 0u))) {
            enabled = 0ul;
        }
    }
#endif
    if ((caps & V9X_DD_ENGINE_CAP_SOLID_FILL) == 0ul) {
        enabled &= ~(V9X_GDI_PRIM_FILL | V9X_GDI_PRIM_TEXT);
    }
    if ((caps & V9X_DD_ENGINE_CAP_SCREEN_COPY) == 0ul) {
        enabled &= ~(V9X_GDI_PRIM_COPY | V9X_GDI_PRIM_OVERLAP |
                     V9X_GDI_PRIM_UPLOAD);
    }
    /* Only the ViRGE has an implemented upload path; see gate 8. */
    if (v9x_gdi_engine_type != V9X_DD_ENGINE_TYPE_S3_VIRGE_DX) {
        enabled &= ~V9X_GDI_PRIM_UPLOAD;
    }
    /* Text has a primitive on both S3 chips - the Trio64's CPU-data fill and
     * the ViRGE's monochrome-source BitBLT - in the matrox build the MGA's
     * ILOAD expansion, and in the nvidia build the FX 5200's GDI-rectangle
     * expansion. Anything else declines. */
    if (v9x_gdi_engine_type != V9X_DD_ENGINE_TYPE_S3_TRIO64 &&
        v9x_gdi_engine_type != V9X_DD_ENGINE_TYPE_S3_VIRGE_DX
#ifdef V9X_MGA_FAMILY
        && v9x_gdi_engine_type != V9X_DD_ENGINE_TYPE_MGA
#endif
#ifdef V9X_NVIDIA_FAMILY
        && v9x_gdi_engine_type != V9X_DD_ENGINE_TYPE_NV34
#endif
        ) {
        enabled &= ~V9X_GDI_PRIM_TEXT;
    }
    if ((enabled & V9X_GDI_PRIM_COPY) == 0ul) {
        enabled &= ~V9X_GDI_PRIM_OVERLAP;
    }
#ifdef V9X_NVIDIA_FAMILY
    /* The NV3 draws 8 and 32 bpp only (gate 8 says why), and a ReEnable
     * comes back through here at the new depth. Clearing the mode's
     * primitives says so in GdiAcceleration=, where an enabled fill that
     * every gate-8 test declined read as a fill that never fired (V9XGDI
     * /accel at 800x600x16, M-7V636C boot 17). */
    if (v9x_gdi_engine_type == V9X_DD_ENGINE_TYPE_NV3 &&
        (v9x_driver_pdevice == 0 ||
         v9x_nv3_depth_drawn(
             (v9x_u32)v9x_driver_pdevice->deBitsPixel / 8ul) != V9X_TRUE)) {
        enabled = 0ul;
    }
    /* The FX 5200 draws fill and copy at 8, 16 and 32 bpp on the HAL's
     * channel (docs\plans\nvidia-nv34.md, Phase 6); text stays on the CPU
     * (the text gate above). Whether the channel is live is asked per
     * operation at gate 8: the HAL builds it on its first DirectDraw use
     * or at logon (V9xEngineStart). Only on a row without the screen
     * shadow, since the engine draws into video memory behind it; the
     * FX 5200's row keeps the shadow, because M-28DFMK froze without it
     * (docs\decisions\2026-12-06-nv34-no-shadow-freezes.md), so the arm
     * is off there until the shadow can follow the engine's work. */
    v9x_gdi_nv34_reserve = 0ul;
    if (v9x_gdi_engine_type == V9X_DD_ENGINE_TYPE_NV34 &&
        (device == 0 || device->screen_shadow != 0u ||
         v9x_driver_pdevice == 0 ||
         (v9x_driver_pdevice->deBitsPixel != 8 &&
          v9x_driver_pdevice->deBitsPixel != 16 &&
          v9x_driver_pdevice->deBitsPixel != 32))) {
        enabled = 0ul;
    }
    /* The GT218 and the G96 draw fill and copy at 8, 16 (5:6:5) and 32 bpp
     * on the HAL's channel. Text stays on the CPU (the
     * text gate above). Whether the channel is live is asked per
     * operation at gate 8, not here: the HAL may build it later in the
     * boot. */
    v9x_gdi_nv50_reserve = 0ul;
    v9x_gdi_nv50_reserve_hook = 0;
    if (v9x_gdi_engine_type == V9X_DD_ENGINE_TYPE_NV50 &&
        (v9x_driver_pdevice == 0 ||
         v9x_nv50_2d_format(
             (v9x_u32)v9x_driver_pdevice->deBitsPixel / 8ul) == 0ul)) {
        enabled = 0ul;
    }
    /* Fills stay on the CPU when the aperture is write-combined. Each
     * engine fill pays about 15 us to push, kick and wait; combined CPU
     * stores have no setup and run near the link's speed, so the engine
     * lost at every size from 32x32 to 128x128 and only tied at full
     * screen (W9QI0DAD, 1024x768x16: FillRect 64x64 5.24 cycles/px on the
     * CPU, 21.00 on the engine). Uncached, the engine wins from about
     * 128x128, so it keeps fills where WC is off or refused. Copies read
     * the screen, which WC does not speed up, and stay on the engine
     * (docs\decisions\2026-11-15-gt218-write-combining.md). */
    if (v9x_gdi_engine_type == V9X_DD_ENGINE_TYPE_NV50 &&
        v9x_mtrr_wc_active != 0u) {
        enabled &= ~V9X_GDI_PRIM_FILL;
    }
#endif
    /* A latched poison outlives a mode switch, so a ReEnable must not
     * re-enable what a timeout turned off. */
    if (v9x_gdi_poisoned != 0u) {
        enabled = 0ul;
    }
    v9x_gdi.enabled = enabled;

    if (enabled == 0ul) {
        return;
    }
    if (v9x_gdi_engine_type == V9X_DD_ENGINE_TYPE_S3_TRIO64) {
        /* Port I/O only: nothing to map, so the engine is reachable as soon as
         * the chip module says it is there. */
        v9x_gdi_engine_live = 1u;
    } else if (v9x_gdi_engine_type == V9X_DD_ENGINE_TYPE_S3_VIRGE_DX &&
               control_base != 0ul &&
               aperture_bytes > V9X_VIRGE_RECT_DEST_XY + 4ul) {
        v9x_gdi_engine_live =
            V9xEngineSelector(control_base, 0xffffu) != 0u ? 1u : 0u;
#ifdef V9X_MGA_FAMILY
    } else if (v9x_gdi_engine_type == V9X_DD_ENGINE_TYPE_MGA &&
               control_base != 0ul &&
               aperture_bytes > V9X_MGA_STATUS + 4ul) {
        /* The mini-VDD withholds a window whose STATUS reads all ones; this
         * is the same refusal on this side, before anything is written. */
        if (V9xEngineSelector(control_base, (WORD)(aperture_bytes - 1ul)) !=
                0u &&
            v9x_gdi_read(V9X_MGA_STATUS) != 0xfffffffful) {
            v9x_gdi_engine_live = 1u;
        }
#endif
#ifdef V9X_TDFX_FAMILY
    } else if (v9x_gdi_engine_type == V9X_DD_ENGINE_TYPE_TDFX &&
               control_base != 0ul &&
               aperture_bytes > V9X_TDFX_2D_COMMAND + 4ul) {
        /* The 2D block the mini-VDD mapped; it withholds one whose status
         * reads all ones, and this is the same refusal on this side. */
        if (V9xEngineSelector(control_base, (WORD)(aperture_bytes - 1ul)) !=
                0u &&
            v9x_gdi_read(V9X_TDFX_2D_STATUS) != 0xfffffffful) {
            v9x_gdi_engine_live = 1u;
        }
#endif
#ifdef V9X_INTEL_GMA_FAMILY
    } else if (v9x_gdi_engine_type == V9X_DD_ENGINE_TYPE_INTEL_GEN75 &&
               enabled != 0ul && device != 0 &&
               device->engine_reserve_offset != 0) {
        /* The register page and the ring windows; nothing is written. */
        v9x_gdi_engine_live = v9x_gdi_hsw_configure(
            control_base, ring_base, ring_size,
            device->engine_reserve_offset());
    } else if (v9x_gdi_engine_type == V9X_DD_ENGINE_TYPE_INTEL_GEN3) {
        /* The register and ring windows; nothing is read or written. */
        v9x_gdi_engine_live = v9x_gdi_gen3_configure(
            control_base, ring_base, ring_size, reserve, v9x_vbe_vram_bytes);
#endif
#ifdef V9X_NVIDIA_FAMILY
    } else if (v9x_gdi_engine_type == V9X_DD_ENGINE_TYPE_NV3 &&
               control_base != 0ul &&
               aperture_bytes >= V9X_NV3_USER_FREE + 4ul &&
               device->engine_reserve_offset != 0) {
        /* All of BAR0, which the mini-VDD mapped after checking PMC_BOOT_0
         * names NV3; a window reading all ones is refused here as on the
         * other arms. RAMIN, above the reserve's start, has to lie inside
         * the framebuffer selector, which reaches it by offset. */
        DWORD reserve = device->engine_reserve_offset();
        DWORD map_limit = ((DWORD)v9x_map_pages_hi << 16) |
                          (DWORD)v9x_map_pages_lo;

        if (reserve != 0ul &&
            reserve + V9X_NV3_RAMIN_BYTES - 1ul <= map_limit &&
            V9xNv3Selector(control_base) != 0u &&
            V9xNv3Read(V9X_NV3_PMC_BOOT_0) != 0xfffffffful) {
            v9x_gdi_nv3_ramin_top = reserve + V9X_NV3_RAMIN_BYTES;
            v9x_gdi_engine_live = 1u;
        }
    } else if (v9x_gdi_engine_type == V9X_DD_ENGINE_TYPE_NV50 &&
               control_base != 0ul &&
               aperture_bytes >= V9X_NV50_PGRAPH_STATUS + 4ul &&
               device->engine_reserve_offset != 0) {
        /* All of BAR0, which the mini-VDD mapped after checking PMC_BOOT_0
         * names chipset A8h or 96h. Live here means the arm can draw when the
         * HAL's channel exists; v9x_gdi_nv50_live asks that, and reads
         * the reserve then, because it is not known yet at Enable.
         * Nothing is read here: at boot PFIFO is as the BIOS left it,
         * and a PFIFO read in that state is unmeasured on this card,
         * where reads have hung it (USERD, runs 3 and 6). d96e5bb8 read
         * IB get here and M-BXMFA8 did not come back from its first
         * boot. The first read is v9x_gdi_nv50_live's, of the two
         * registers the HAL reads in the same state. */
        if (V9xNv3Selector(control_base) != 0u) {
            v9x_gdi_nv50_reserve_hook = device->engine_reserve_offset;
            v9x_gdi_engine_live = 1u;
        }
    } else if (v9x_gdi_engine_type == V9X_DD_ENGINE_TYPE_NV34 &&
               control_base != 0ul &&
               aperture_bytes >= V9X_NV34_USER_GET + 4ul &&
               device->engine_reserve_offset != 0) {
        /* All of BAR0, which the mini-VDD mapped after checking PMC_BOOT_0
         * names chipset 34h. The reserve is a constant on this row and
         * must lie inside the framebuffer selector, which reaches the push
         * buffer by offset. Nothing is read here; v9x_gdi_nv34_live reads
         * the HAL's channel per operation. */
        DWORD map_limit = ((DWORD)v9x_map_pages_hi << 16) |
                          (DWORD)v9x_map_pages_lo;
        DWORD reserve = device->engine_reserve_offset();

        if (reserve != 0ul &&
            reserve + V9X_NV34_PUSH_BYTES - 1ul <= map_limit &&
            V9xNv3Selector(control_base) != 0u) {
            v9x_gdi_nv34_reserve = reserve;
            v9x_gdi_engine_live = 1u;
        }
#endif
    }
    if (v9x_gdi_engine_live == 0u) {
        v9x_gdi.enabled = 0ul;
    }
}

/*
 * What the settings page needs to say which DirectDraw operations run on the
 * engine, published at every Enable. DirectDraw's own EngineStamp= carries
 * the same bits but is written only when DirectDraw builds its driver object,
 * and the next Enable - any mode change - clears the section it lives in, so
 * on most boots the page found nothing (A8U4I5, 2026-10-09). These are the
 * descriptor's bits before dd16.c adds its Direct3D and vsync policy ones,
 * which is all the page reads.
 */
const char *v9x_gdi_accel_engine_caps_text(void)
{
    static const char digits[] = "0123456789ABCDEF";
    static char text[9];
    WORD index;

    for (index = 0u; index < 8u; ++index) {
        text[index] = digits[(WORD)((v9x_gdi_engine_caps >>
                                     ((7u - index) * 4u)) & 0xful)];
    }
    text[8] = '\0';
    return text;
}

const char *v9x_gdi_accel_state_text(void)
{
    if (v9x_gdi_poisoned != 0u) {
        return "gdi-poisoned";
    }
    if (v9x_gdi.enabled == 0ul) {
        return "none";
    }
    /*
     * One word per enabled primitive, in rollout order, so the value reads the
     * same as it did when it was a fixed set of literals ("gdi-fill-copy-
     * overlap") and grows a suffix as a build turns something on. Built by
     * hand rather than with a formatting call: this runs at Enable, which is
     * not a place to pull in the C runtime's string machinery.
     */
    {
        static char text[48];
        static const char *const names[] = {
            "-fill", "-copy", "-overlap", "-upload", "-text", "-invert", "-icon"
        };
        static const DWORD bits[] = {
            V9X_GDI_PRIM_FILL, V9X_GDI_PRIM_COPY, V9X_GDI_PRIM_OVERLAP,
            V9X_GDI_PRIM_UPLOAD, V9X_GDI_PRIM_TEXT, V9X_GDI_PRIM_INVERT, V9X_GDI_PRIM_ICON
        };
        WORD length = 0u;
        WORD index;

        text[length++] = 'g';
        text[length++] = 'd';
        text[length++] = 'i';
        for (index = 0u; index < sizeof(bits) / sizeof(bits[0]); ++index) {
            const char *name = names[index];

            if ((v9x_gdi.enabled & bits[index]) == 0ul) {
                continue;
            }
            while (*name != '\0' && length < sizeof(text) - 1u) {
                text[length++] = *name++;
            }
        }
        text[length] = '\0';
        return text;
    }
}

WORD v9x_gdi_accel_stats(void FAR *output)
{
    BYTE FAR *destination = (BYTE FAR *)output;
    const BYTE FAR *source = (const BYTE FAR *)&v9x_gdi;
    WORD index;

    if (output == 0) {
        return 0u;
    }
    v9x_gdi.fault_inject = v9x_gdi_fault_inject;
    v9x_gdi.poisoned = v9x_gdi_poisoned != 0u ? 1ul : 0ul;
    for (index = 0u; index < sizeof(V9X_GDI_STATS); ++index) {
        destination[index] = source[index];
    }
    return 1u;
}

WORD v9x_gdi_accel_fault_inject(DWORD count)
{
    v9x_gdi_fault_inject = count;
    v9x_gdi.fault_inject = count;
    return 1u;
}

/*
 * Ordinal 1: the GDI BitBlt dispatcher.
 *
 * The argument list is transcribed from 98DDK\src\display\mini\xga\BITBLT.ASM:
 * 57-67, which declares it in first-party code with the arguments named in
 * push order. Do not reorder or retype anything here.
 */
WORD __loadds FAR PASCAL BitBlt(V9X_DIB_ENGINE FAR *destination_device,
                                WORD destination_x,
                                WORD destination_y,
                                V9X_DIB_ENGINE FAR *source_device,
                                WORD source_x,
                                WORD source_y,
                                WORD x_extent,
                                WORD y_extent,
                                DWORD rop,
                                V9X_DIB_BRUSH FAR *brush,
                                LPVOID draw_mode)
{
    V9X_GDI_OP op;
    DWORD all_ones;
    DWORD minimum_pixels;
    WORD flags;
    WORD rop256;
    WORD screen_to_screen;
    WORD upload = 0u;
    /* The NV34's other ROPs, and those of them that read the screen. */
#ifdef V9X_NVIDIA_FAMILY
    WORD nv34_rop = 0u;
#endif
    WORD nv34_copy = 0u;
#ifdef V9X_INTEL_GMA_FAMILY
    WORD invert, icon;
#endif
    WORD issued;

    ++v9x_gdi.calls;
    /* Deferred from a bounded wait that expired at interrupt time, where
     * writing a file or a serial byte was not allowed. */
    if (v9x_gdi_report_pending != 0u) {
        v9x_gdi_accel_flush_report();
    }

    /*
     * Gate 1: is anything on at all?
     *
     * This is the whole cost of this file to every family but s3, whose
     * engines have no primitive here and therefore never leave
     * v9x_gdi.enabled non-zero. It is also where a poisoned session declines for ever, since
     * the latch clears the mask. A client holding the engine declines here
     * too.
     */
    if (v9x_gdi.enabled == 0ul || v9x_gdi_engine_live == 0u ||
        v9x_gdi_held != 0u) {
        ++v9x_gdi.decline_disabled;
        goto decline;
    }
    if (v9x_gdi_poisoned != 0u) {
        ++v9x_gdi.decline_poisoned;
        goto decline;
    }
    /* Gate 2: the destination must be this driver's live screen surface. */
    if (destination_device == 0 ||
        destination_device != v9x_driver_pdevice ||
        v9x_driver_pdevice == 0) {
        ++v9x_gdi.decline_not_screen;
        goto decline;
    }

    /*
     * Gate 3: the DIB Engine's own flags, in the reference driver's order -
     * VRAM, then BUSY, then PALETTE_XLAT (xga\BITBLT.ASM:66-77).
     */
    flags = destination_device->deFlags;
    if ((flags & V9X_DE_VRAM) == 0u) {
        ++v9x_gdi.decline_not_screen;
        goto decline;
    }
    if ((flags & V9X_DE_BUSY) != 0u) {
        ++v9x_gdi.decline_busy;
        goto decline;
    }
    screen_to_screen = source_device == destination_device ? 1u : 0u;
    /*
     * PALETTE_XLAT means the blit needs a background palette translation the
     * engine cannot do. Copy the rule exactly, not approximately: xga's
     * BB_JumpToDibEngineX (:44-50) re-checks lpSrcDev == lpDestDev and still
     * accelerates a screen-to-screen blit, because a copy that never leaves
     * VRAM moves pixel values untranslated. Fills arrive with lpSrcDev not
     * equal to the screen PDEVICE and so decline.
     *
     * The distinction is load bearing from build 002 onward: an 8-bpp desktop
     * with an active palette translate is precisely the desktop whose window
     * scrolls and moves the copy primitive exists to accelerate, and a blanket
     * decline would silently turn the feature off exactly there.
     *
     * The s3v sample is stricter - S3BLT.ASM:130 declines on PALETTE_XLAT with
     * no exemption at all. xga's rule is the one taken here because it is the
     * one that keeps 002 useful, and it is sound for the same reason s3v's is
     * safe: neither ever translates.
     */
    if ((flags & V9X_DE_PALETTE_XLAT) != 0u && screen_to_screen == 0u) {
        ++v9x_gdi.decline_palette_xlat;
        goto decline;
    }

    /* Gate 4: depth. 8 and 16 bpp only, as on the 32-bit side - no 24- or
     * 32-bpp S3 blit has ever been run on this hardware. */
    if (destination_device->deBitsPixel == 8u) {
        op.bytes_per_pixel = 1u;
        all_ones = 0x000000fful;
    } else if (destination_device->deBitsPixel == 16u) {
        op.bytes_per_pixel = 2u;
        all_ones = 0x0000fffful;
#ifdef V9X_MGA_FAMILY
    } else if (destination_device->deBitsPixel == 32u &&
               v9x_gdi_engine_type == V9X_DD_ENGINE_TYPE_MGA) {
        /* The MGA's fill and copy were measured at 32 bpp on silicon by the
         * write probe (docs\decisions\2026-10-09-mga2064w-drawing-engine.md). */
        op.bytes_per_pixel = 4u;
        all_ones = 0xfffffffful;
#endif
#ifdef V9X_INTEL_GMA_FAMILY
    } else if (destination_device->deBitsPixel == 32u &&
               (v9x_gdi_engine_type == V9X_DD_ENGINE_TYPE_INTEL_GEN3 ||
                v9x_gdi_engine_type == V9X_DD_ENGINE_TYPE_INTEL_GEN75)) {
        /* Gen3 copies at 32 bpp were checked on the GMA 950 netbook
         * (V9XGDIB, docs\decisions\2026-11-24-gen3-gdi-copies-and-text-
         * on-the-netbook.md). */
        op.bytes_per_pixel = 4u;
        all_ones = 0xfffffffful;
#endif
#ifdef V9X_NVIDIA_FAMILY
    } else if (destination_device->deBitsPixel == 32u &&
               (v9x_gdi_engine_type == V9X_DD_ENGINE_TYPE_NV3 ||
                v9x_gdi_engine_type == V9X_DD_ENGINE_TYPE_NV34 ||
                v9x_gdi_engine_type == V9X_DD_ENGINE_TYPE_NV50)) {
        /*
         * The NV3's fill and copy were measured at 32 bpp by the write
         * probe (docs\decisions\2026-11-02-riva128-2d-engine-writes.md),
         * and the NV34's by it, V9XBLTX and the overlap probe; that builder
         * picks the surface format by the colour's top byte (nv34_2d.c), and
         * GDI's X8R8G8B8 colours carry 00 there
         * (docs\decisions\2026-12-06-nv34-hal-engine.md). The owner found
         * the 32 bpp desktop laggy with GDI on the uncached CPU.
         *
         * The NV50's builder takes 32 bpp, and DirectDraw copies and fills
         * with it there (eng_nv50.c). Left out of this gate, a 9500 GT read
         * every pixel of a screen copy back over the bus: 35.8 ms for
         * 256x256, against 0.096 at 16 bpp (M-AM8SGR, 2026-12-30,
         * docs\issues\
         * 2026-12-17-github-39-9500gt-ut99-pistol-32bpp-windows.md).
         */
        op.bytes_per_pixel = 4u;
        all_ones = 0xfffffffful;
#endif
    } else {
        ++v9x_gdi.decline_depth;
        goto decline;
    }

    /*
     * Gate 5: the operation.
     *
     * The ROP256 code is the high word of the Rop DWORD, which is what the
     * reference driver reads (`mov di,wptr ss:[Rop+2]`, S3BLT.ASM:167) and
     * what the ViRGE command word's bits 24:17 take unchanged. The four codes
     * below are the ones s3v's own BltTypeTable classifies as needing no
     * source operand (0x00 and 0xff), a pattern only (0xf0), or a source only
     * (0xcc).
     *
     * BLACKNESS and WHITENESS reach the engine as ROPs wherever the hardware
     * has a ROP field, which is what the reference driver does and which means
     * neither chip needs an opinion about what black and white are: with an
     * all-ones mono pattern the engine generates the pixel values from the ROP
     * alone. The colour below is therefore ignored by the ViRGE for those two.
     *
     * The Trio64's 8514/A command set has no ROP field - FRGD_MIX selects a
     * mix, not a ternary operation - so on that chip the two are expressed as a
     * solid fill of 0 or of all ones, and the colour is how. All ones is the
     * right value there for the same reason it is what a ROP of 0xff produces.
     */
    rop256 = (WORD)((rop >> 16) & 0x00fful);
#ifdef V9X_INTEL_GMA_FAMILY
    icon = (v9x_gdi.enabled & V9X_GDI_PRIM_ICON) && !screen_to_screen &&
           (rop256 == V9X_HSW_SRCAND || rop256 == V9X_HSW_MERGEPAINT ||
            rop256 == V9X_HSW_SRCINVERT);
    invert = (v9x_gdi.enabled & V9X_GDI_PRIM_INVERT) &&
             (rop256 == V9X_HSW_DSTINVERT || rop256 == V9X_HSW_PATINVERT);
#endif
    op.color = 0ul;
#ifdef V9X_NVIDIA_FAMILY
    /*
     * The NV34 takes every other ROP and brush (gdi_nv34.c's classify and
     * nv34_2d.c's v9x_nv34_build_rop): its 2D objects run the ROP and
     * pattern objects. The four below keep the paths they had. A ROP that
     * reads the source reads the screen; a memory source stays the DIB
     * Engine's. The FX 5200's CPU path is uncached PCI (config B), where a
     * drag frame cost 5.8 ms and DSTINVERT of 256x256 84 ms at 32 bpp
     * (docs\decisions\2026-12-07-nv34-32bpp-gdi-costs.md).
     */
    if (v9x_gdi_engine_type == V9X_DD_ENGINE_TYPE_NV34) {
        nv34_rop = v9x_gdi_nv34_classify(rop256, brush);
    }
    if (nv34_rop >= V9X_GDI_NV34_ROP_FILL) {
        if (nv34_rop >= V9X_GDI_NV34_ROP_COPY) {
            if (screen_to_screen == 0u) {
                ++v9x_gdi.decline_rop;
                goto decline;
            }
            nv34_copy = 1u;
        }
    } else
#endif
#ifdef V9X_INTEL_GMA_FAMILY
    if (invert || icon) {
        op.color = 0ul;
    } else
#endif
    if (rop256 == V9X_ROP256_BLACKNESS) {
        op.color = 0ul;
    } else if (rop256 == V9X_ROP256_WHITENESS) {
        op.color = all_ones;
    } else if (rop256 == V9X_ROP256_PATCOPY) {
        /*
         * Style first, then the flag, then the colour - the order the
         * reference driver's PatternBlt uses. BS_HOLLOW draws nothing and the
         * other two carry a pattern this driver does not read, so only a
         * BS_SOLID brush with COLORSOLID set is a solid fill.
         *
         * The colour comes from the realized pattern, not from FgColor. See the
         * note on V9X_DIB_BRUSH_SOLID: FgColor holds the logical COLORREF, and
         * handing that to the engine painted every red-255 colour white.
         */
        if (brush == 0 ||
            brush->BrushStyle != V9X_BRUSH_STYLE_SOLID ||
            (brush->BrushFlags & V9X_BRUSH_COLORSOLID) == 0u) {
            ++v9x_gdi.decline_rop;
            goto decline;
        }
        op.color = ((const V9X_DIB_BRUSH_SOLID FAR *)brush)->Bits;
    } else if (rop256 != V9X_ROP256_SRCCOPY) {
        ++v9x_gdi.decline_rop;
        goto decline;
    }
    if (rop256 == V9X_ROP256_SRCCOPY && screen_to_screen == 0u) {
        /*
         * A memory source. Build 004: only a monochrome one is worth taking,
         * because a colour upload has the CPU move exactly the bytes the DIB
         * Engine would move anyway - see the design record. So a 1-bpp source
         * becomes an engine expansion and everything else declines here, which
         * the harness checks rather than assumes.
         */
        if ((v9x_gdi.enabled & V9X_GDI_PRIM_UPLOAD) == 0ul) {
            v9x_gdi.upload_reject_mask |= 1ul << 1;
            ++v9x_gdi.decline_upload;
            goto decline;
        }
        if (source_device == 0) {
            v9x_gdi.upload_reject_mask |= 1ul << 2;
            ++v9x_gdi.decline_upload;
            goto decline;
        }
        /*
         * deType decides which struct this is, and must be read before any
         * field past byte 10. A DIBENGINE has deFlags and can be VRAM; a plain
         * BITMAP has neither the field nor the possibility, so the VRAM test
         * only applies to the former - reading deFlags out of a BITMAP is a
         * read past the end of the object.
         */
        if (source_device->deType == V9X_TYPE_DIBENG) {
            if ((source_device->deFlags & V9X_DE_VRAM) != 0u) {
                v9x_gdi.upload_reject_mask |= 1ul << 3;
                ++v9x_gdi.decline_upload;
                goto decline;
            }
        } else if (source_device->deType != 0u) {
            v9x_gdi.upload_reject_mask |= 1ul << 10;
            v9x_gdi.upload_reject_detail = (DWORD)source_device->deType;
            ++v9x_gdi.decline_upload;
            goto decline;
        }
        if (source_device->deBitsPixel != 1u) {
            v9x_gdi.upload_reject_mask |= 1ul << 4;
            ++v9x_gdi.decline_upload;
            goto decline;
        }
        if (draw_mode == 0) {
            v9x_gdi.upload_reject_mask |= 1ul << 5;
            ++v9x_gdi.decline_upload;
            goto decline;
        }
        upload = 1u;
    } else if (rop256 == V9X_ROP256_SRCCOPY) {
        if ((v9x_gdi.enabled & V9X_GDI_PRIM_COPY) == 0ul) {
            ++v9x_gdi.decline_rop;
            goto decline;
        }
    } else if ((v9x_gdi.enabled & V9X_GDI_PRIM_FILL) == 0ul
#ifdef V9X_INTEL_GMA_FAMILY
               && !invert && !icon
#endif
               ) {
        ++v9x_gdi.decline_rop;
        goto decline;
    }

    /* Gate 6: geometry. In bounds, non-empty, and inside the engine's
     * 11-bit coordinate space. */
    op.width = x_extent;
    op.height = y_extent;
    op.destination_x = destination_x;
    op.destination_y = destination_y;
    op.source_x = source_x;
    op.source_y = source_y;
    op.pitch = (DWORD)destination_device->deWidthBytes;
    op.base = destination_device->deBitsOffset;
    v9x_gdi.last_base = op.base;
    v9x_gdi.last_pitch = op.pitch;
    if (op.width == 0u || op.height == 0u || op.pitch == 0ul ||
        (DWORD)destination_x + (DWORD)op.width >
            (DWORD)destination_device->deWidth ||
        (DWORD)destination_y + (DWORD)op.height >
            (DWORD)destination_device->deHeight ||
        (DWORD)destination_x + (DWORD)op.width > V9X_VIRGE_COORD_MAX ||
        (DWORD)destination_y + (DWORD)op.height > V9X_VIRGE_COORD_MAX) {
        ++v9x_gdi.decline_geometry;
        goto decline;
    }
    if (upload != 0u) {
        /*
         * Mono source addressing. The transfer must begin at the byte holding
         * the first source pixel, so the row start is floor(source_x / 8) and
         * the leftover bits are handed to the primitive to absorb by shifting
         * the destination. The byte count covers the bit offset as well as the
         * width, rounded up.
         */
        DWORD first_byte = (DWORD)source_x >> 3;
        DWORD span_bits = (DWORD)(source_x & 7u) + (DWORD)op.width;
        const V9X_DRAWMODE FAR *mode = (const V9X_DRAWMODE FAR *)draw_mode;
        /*
         * Where the bits fword lives depends on which struct this is: offset 18
         * in a DIBENGINE, offset 10 in a plain BITMAP. Same six bytes, same
         * meaning, different place - and getting it wrong is what made the
         * first enabled run compute a half-gigabyte source address.
         */
        DWORD bits_offset;
        WORD bits_selector;
        DWORD start;

        if (source_device->deType == V9X_TYPE_DIBENG) {
            bits_offset = source_device->deBitsOffset;
            bits_selector = source_device->deBitsSelector;
        } else {
            const V9X_BITMAP16 FAR *bitmap =
                (const V9X_BITMAP16 FAR *)source_device;

            bits_offset = (DWORD)bitmap->bmBitsOffset;
            bits_selector = bitmap->bmBitsSelector;
        }
        start = bits_offset +
                (DWORD)source_y * (DWORD)source_device->deWidthBytes +
                first_byte;

        op.source_bit_offset = (WORD)(source_x & 7u);
        op.upload_bytes = (WORD)((span_bits + 7ul) >> 3);
        op.source_stride = source_device->deWidthBytes;
        op.source_selector = bits_selector;
        /*
         * Swapped on purpose: the ViRGE reads a set bit as background. See the
         * note on v9x_gdi_virge_upload.
         */
        op.foreground = mode->bkColor;
        op.background = mode->TextColor;
        v9x_gdi.last_color = op.foreground;
        /*
         * Everything must sit inside one selector. A Win16 memory bitmap larger
         * than 64 KiB needs selector stepping to walk, and inventing that here
         * for a first cut is how a display driver reads the wrong memory - so a
         * source whose last row would run past the selector declines instead.
         * Also refuse a destination the bit-offset shift would push negative.
         */
        if (source_device->deWidthBytes == 0u || op.upload_bytes == 0u) {
            v9x_gdi.upload_reject_mask |= 1ul << 6;
            v9x_gdi.upload_reject_detail =
                ((DWORD)source_device->deWidthBytes << 16) |
                (DWORD)op.upload_bytes;
            ++v9x_gdi.decline_geometry;
            goto decline;
        }
        if (op.source_bit_offset > destination_x) {
            v9x_gdi.upload_reject_mask |= 1ul << 7;
            v9x_gdi.upload_reject_detail =
                ((DWORD)op.source_bit_offset << 16) | (DWORD)destination_x;
            ++v9x_gdi.decline_geometry;
            goto decline;
        }
        /*
         * The transfer helper addresses the source with a 16-bit si, which
         * costs nothing for a plain BITMAP - bmBits is a 16:16 pointer, so its
         * offset is 16 bits by definition. A DIBENGINE source is the case worth
         * guarding: deBits is an fword (DIBENG.INC:64) and its offset really is
         * 32 bits, so one whose last row would pass 64 KiB declines here rather
         * than being silently truncated into the wrong memory.
         */
        if (start + (DWORD)op.height * (DWORD)source_device->deWidthBytes >
                0x00010000ul) {
            v9x_gdi.upload_reject_mask |= 1ul << 8;
            v9x_gdi.upload_reject_detail = start;
            ++v9x_gdi.decline_geometry;
            goto decline;
        }
        op.source_bits_offset = start;
        if ((DWORD)source_y + (DWORD)op.height >
                (DWORD)source_device->deHeight ||
            (DWORD)source_x + (DWORD)op.width >
                (DWORD)source_device->deWidth) {
            v9x_gdi.upload_reject_mask |= 1ul << 9;
            v9x_gdi.upload_reject_detail =
                ((DWORD)source_device->deWidth << 16) |
                (DWORD)source_device->deHeight;
            ++v9x_gdi.decline_geometry;
            goto decline;
        }
        v9x_gdi.upload_reject_mask |= 1ul;
        v9x_gdi.upload_reject_detail = start;
    } else if (rop256 == V9X_ROP256_SRCCOPY || nv34_copy != 0u) {
        if ((DWORD)source_x + (DWORD)op.width >
                (DWORD)destination_device->deWidth ||
            (DWORD)source_y + (DWORD)op.height >
                (DWORD)destination_device->deHeight) {
            ++v9x_gdi.decline_geometry;
            goto decline;
        }
        /*
         * Overlap declines until build 003 turns it on. Two rectangles on one
         * surface overlap when they intersect on both axes; anything else is
         * a plain forward copy.
         */
        if ((v9x_gdi.enabled & V9X_GDI_PRIM_OVERLAP) == 0ul) {
            WORD left = destination_x < source_x ? source_x : destination_x;
            WORD top = destination_y < source_y ? source_y : destination_y;
            WORD right = (WORD)(destination_x < source_x
                                    ? destination_x + op.width
                                    : source_x + op.width);
            WORD bottom = (WORD)(destination_y < source_y
                                     ? destination_y + op.height
                                     : source_y + op.height);

            if (left < right && top < bottom) {
                ++v9x_gdi.decline_overlap;
                goto decline;
            }
        }
    }

    /* Gate 7: is the rectangle big enough to be worth it? */
    minimum_pixels = v9x_gdi.threshold;
#ifdef V9X_INTEL_GMA_FAMILY
    if (icon) {
        minimum_pixels = 0ul;
    } else if (v9x_gdi_hsw_thresholds) {
        if (screen_to_screen && rop256 == V9X_ROP256_SRCCOPY) {
            minimum_pixels = 128ul;
        } else if (invert && rop256 == V9X_HSW_PATINVERT &&
                   op.bytes_per_pixel == 4u && op.height == 1u) {
            /* The horizontal sides of a keyboard focus rectangle. */
            minimum_pixels = 64ul;
        }
    }
#endif
    if ((DWORD)op.width * (DWORD)op.height < minimum_pixels) {
        ++v9x_gdi.decline_threshold;
        goto decline;
    }

    /*
     * Gate 8: chip-specific surface constraints. The ViRGE masks strides to
     * 0xff8 and surface bases to an 8-byte boundary; the Trio64 has no
     * per-surface base or stride at all and can only express a rectangle whose
     * surface starts on a display-pitch scan line.
     */
    if (v9x_gdi_engine_type == V9X_DD_ENGINE_TYPE_S3_VIRGE_DX) {
        if ((op.pitch & ~V9X_VIRGE_STRIDE_MASK) != 0ul ||
            (op.base & 7ul) != 0ul) {
            ++v9x_gdi.decline_engine;
            goto decline;
        }
    } else if (v9x_gdi_engine_type == V9X_DD_ENGINE_TYPE_S3_TRIO64) {
        /*
         * No monochrome upload on the Trio64, and this is a deliberate gap
         * rather than an oversight. Its 8514/A CPU-data path needs PIX_TRANS,
         * the background mix and pixel-control registers, and this project has
         * no first-party source for those values - the DDK's S3 sample is
         * ViRGE, its other samples are other vendors' chips, and the 32-bit HAL
         * has never driven this path either. Writing invented values to a 2D
         * engine's command register on real silicon is not a guess worth
         * making; build 001's fill colour showed how far wrong a plausible
         * assumption about these engines can be. Declines until somebody has
         * the databook section.
         */
        if (upload != 0u || (op.base % op.pitch) != 0ul) {
            ++v9x_gdi.decline_engine;
            goto decline;
        }
#ifdef V9X_MGA_FAMILY
    } else if (v9x_gdi_engine_type == V9X_DD_ENGINE_TYPE_MGA) {
        /*
         * The builder is the authority: a pitch outside the linearizer's
         * list or an origin off its grid is UNSUPPORTED and declines here.
         * vram_bytes is the screen surface's own extent, which is all a GDI
         * screen operation can touch and all the builder needs to bound it.
         */
        v9x_u32 surface_bytes = op.base +
            op.pitch * (v9x_u32)destination_device->deHeight;
        v9x_status built;

        if (upload != 0u) {
            ++v9x_gdi.decline_engine;
            goto decline;
        }
        if (rop256 == V9X_ROP256_SRCCOPY) {
            struct v9x_mga_copy copy;

            copy.vram_bytes = surface_bytes;
            copy.source_offset = op.base;
            copy.source_pitch_bytes = op.pitch;
            copy.destination_offset = op.base;
            copy.destination_pitch_bytes = op.pitch;
            copy.bytes_per_pixel = (v9x_u32)op.bytes_per_pixel;
            copy.source_left = (v9x_u32)op.source_x;
            copy.source_top = (v9x_u32)op.source_y;
            copy.destination_left = (v9x_u32)op.destination_x;
            copy.destination_top = (v9x_u32)op.destination_y;
            copy.width = (v9x_u32)op.width;
            copy.height = (v9x_u32)op.height;
            built = v9x_mga_build_copy(&copy, &op.mga);
        } else {
            struct v9x_mga_fill fill;

            fill.vram_bytes = surface_bytes;
            fill.target_offset = op.base;
            fill.pitch_bytes = op.pitch;
            fill.bytes_per_pixel = (v9x_u32)op.bytes_per_pixel;
            fill.left = (v9x_u32)op.destination_x;
            fill.top = (v9x_u32)op.destination_y;
            fill.width = (v9x_u32)op.width;
            fill.height = (v9x_u32)op.height;
            fill.color = op.color;
            built = v9x_mga_build_fill(&fill, &op.mga);
        }
        if (built != V9X_STATUS_OK) {
            ++v9x_gdi.decline_engine;
            goto decline;
        }
#endif
#ifdef V9X_TDFX_FAMILY
    } else if (v9x_gdi_engine_type == V9X_DD_ENGINE_TYPE_TDFX) {
        /*
         * The builder is the authority, as for the MGA: a rectangle outside
         * the surface or the engine's fields is refused and declines here.
         * vram_bytes is the screen surface's own extent.
         *
         * The engine addresses video memory from its first byte, and the
         * surface's offset is from the desktop, which tdfx_hw16.c places
         * above Glide's memory; the desktop's offset is added to both.
         */
        v9x_u32 surface_base = op.base + v9x_tdfx_desktop_offset();
        v9x_u32 surface_bytes = surface_base +
            op.pitch * (v9x_u32)destination_device->deHeight;
        v9x_status built;

        if (upload != 0u) {
            ++v9x_gdi.decline_engine;
            goto decline;
        }
        if (rop256 == V9X_ROP256_SRCCOPY) {
            struct v9x_tdfx_copy copy;

            copy.vram_bytes = surface_bytes;
            copy.source_offset = surface_base;
            copy.source_pitch_bytes = op.pitch;
            copy.destination_offset = surface_base;
            copy.destination_pitch_bytes = op.pitch;
            copy.bytes_per_pixel = (v9x_u32)op.bytes_per_pixel;
            copy.source_left = (v9x_u32)op.source_x;
            copy.source_top = (v9x_u32)op.source_y;
            copy.destination_left = (v9x_u32)op.destination_x;
            copy.destination_top = (v9x_u32)op.destination_y;
            copy.width = (v9x_u32)op.width;
            copy.height = (v9x_u32)op.height;
            built = v9x_tdfx_build_copy(&copy, &op.tdfx);
        } else {
            struct v9x_tdfx_fill fill;

            fill.vram_bytes = surface_bytes;
            fill.target_offset = surface_base;
            fill.pitch_bytes = op.pitch;
            fill.bytes_per_pixel = (v9x_u32)op.bytes_per_pixel;
            fill.left = (v9x_u32)op.destination_x;
            fill.top = (v9x_u32)op.destination_y;
            fill.width = (v9x_u32)op.width;
            fill.height = (v9x_u32)op.height;
            /* A solid brush's Bits carry the pixel replicated across the
             * dword (the MGA builder masks it the same way); the VSA-100
             * builder refuses a colour wider than the pixel, so it is cut
             * to the pixel here. */
            fill.color = op.color & all_ones;
            fill.rop = V9X_TDFX_ROP_SRCCOPY;
            built = v9x_tdfx_build_fill(&fill, &op.tdfx);
        }
        if (built != V9X_STATUS_OK) {
            ++v9x_gdi.decline_engine;
            goto decline;
        }
#endif
#ifdef V9X_NVIDIA_FAMILY
    } else if (v9x_gdi_engine_type == V9X_DD_ENGINE_TYPE_NV3) {
        /*
         * The builder is the authority, as for the MGA. At 16 bpp the
         * engine sets bit 15 of every pixel, red's top bit at 5:6:5
         * (v9x_nv3_depth_drawn), so 16 bpp declines here.
         */
        v9x_u32 surface_bytes = op.base +
            op.pitch * (v9x_u32)destination_device->deHeight;
        v9x_status built;

        if (upload != 0u ||
            v9x_nv3_depth_drawn((v9x_u32)op.bytes_per_pixel) != V9X_TRUE) {
            ++v9x_gdi.decline_engine;
            goto decline;
        }
        if (rop256 == V9X_ROP256_SRCCOPY) {
            struct v9x_nv3_copy copy;

            copy.vram_bytes = surface_bytes;
            copy.source_offset = op.base;
            copy.source_pitch_bytes = op.pitch;
            copy.destination_offset = op.base;
            copy.destination_pitch_bytes = op.pitch;
            copy.bytes_per_pixel = (v9x_u32)op.bytes_per_pixel;
            copy.source_left = (v9x_u32)op.source_x;
            copy.source_top = (v9x_u32)op.source_y;
            copy.destination_left = (v9x_u32)op.destination_x;
            copy.destination_top = (v9x_u32)op.destination_y;
            copy.width = (v9x_u32)op.width;
            copy.height = (v9x_u32)op.height;
            built = v9x_nv3_build_copy(&copy, &op.nv3);
        } else {
            struct v9x_nv3_fill fill;

            fill.vram_bytes = surface_bytes;
            fill.target_offset = op.base;
            fill.pitch_bytes = op.pitch;
            fill.bytes_per_pixel = (v9x_u32)op.bytes_per_pixel;
            fill.left = (v9x_u32)op.destination_x;
            fill.top = (v9x_u32)op.destination_y;
            fill.width = (v9x_u32)op.width;
            fill.height = (v9x_u32)op.height;
            fill.color = op.color;
            built = v9x_nv3_build_fill(&fill, &op.nv3);
        }
        if (built != V9X_STATUS_OK) {
            ++v9x_gdi.decline_engine;
            goto decline;
        }
    } else if (v9x_gdi_engine_type == V9X_DD_ENGINE_TYPE_NV50) {
        /*
         * The HAL's channel must be live (choice A: nothing is built
         * here), the depth one 502D was measured at, and the push one the
         * builder writes without overflow. The surface is the screen: the
         * channel's VM is the identity and BAR1 linear, so its VM address
         * is its offset in video memory, as for DirectDraw.
         */
        struct v9x_nv50_push push;
        v9x_u32 format = v9x_nv50_2d_format((v9x_u32)op.bytes_per_pixel);

        if (upload != 0u || format == 0ul || v9x_gdi_nv50_live() == 0u) {
            ++v9x_gdi.decline_engine;
            goto decline;
        }
        v9x_nv50_push_init(&push, op.nv50_words,
                           sizeof(op.nv50_words) / sizeof(op.nv50_words[0]));
        if (rop256 == V9X_ROP256_SRCCOPY) {
            v9x_nv50_push_copy(&push, op.base, op.pitch,
                               (v9x_u32)destination_device->deWidth,
                               (v9x_u32)destination_device->deHeight,
                               format,
                               (v9x_u32)op.source_x, (v9x_u32)op.source_y,
                               (v9x_u32)op.destination_x,
                               (v9x_u32)op.destination_y,
                               (v9x_u32)op.width, (v9x_u32)op.height);
        } else {
            /* A solid brush carries the pixel replicated across the dword;
             * the 502D colour is the pixel alone. */
            v9x_nv50_push_fill(&push, op.base, op.pitch,
                               (v9x_u32)destination_device->deWidth,
                               (v9x_u32)destination_device->deHeight,
                               format, op.color & all_ones,
                               (v9x_u32)op.destination_x,
                               (v9x_u32)op.destination_y,
                               (v9x_u32)op.width, (v9x_u32)op.height);
        }
        if (push.overflow != 0ul) {
            ++v9x_gdi.decline_engine;
            goto decline;
        }
        op.nv50_count = push.count;
    } else if (v9x_gdi_engine_type == V9X_DD_ENGINE_TYPE_NV34) {
        /*
         * The HAL's channel must be live (nothing is built here) and the
         * builder must take the operation: it is the authority on depth,
         * alignment, overlap and, at 32 bpp, the colour's top byte. The
         * surface is the screen.
         */
        /* A solid brush carries the pixel replicated across the dword; the
         * rectangle colour is the pixel alone (gdi_nv34.c masks it). */
        DWORD surface_bytes = op.base + op.pitch *
                              (v9x_u32)destination_device->deHeight;

        if (upload != 0u ||
            v9x_gdi_nv34_live(v9x_gdi_nv34_reserve) == 0u ||
            v9x_gdi_nv34_prepare(op.base, op.pitch, surface_bytes,
                                 op.bytes_per_pixel, nv34_rop, op.source_x,
                                 op.source_y, op.destination_x,
                                 op.destination_y, op.width, op.height,
                                 op.color, brush, draw_mode,
                                 &v9x_gdi_nv34_op) == 0u) {
            ++v9x_gdi.decline_engine;
            goto decline;
        }
#endif
#ifdef V9X_INTEL_GMA_FAMILY
    } else if (v9x_gdi_engine_type == V9X_DD_ENGINE_TYPE_INTEL_GEN75) {
        WORD prepared = 0u;

        if (invert != 0u || icon != 0u ||
            (rop256 == V9X_ROP256_SRCCOPY && screen_to_screen != 0u)) {
            prepared = v9x_gdi_hsw_prepare(
                destination_device, destination_x, destination_y, source_x,
                source_y, op.width, op.height, rop256, source_device, brush,
                draw_mode);
        }
        if (prepared == V9X_HSW_MASK_UNCHANGED) {
            ++v9x_gdi.uploads;
            return 1u;
        }
        if (prepared == 0u) {
            ++v9x_gdi.decline_engine;
            goto decline;
        }
    } else if (v9x_gdi_engine_type == V9X_DD_ENGINE_TYPE_INTEL_GEN3) {
        /*
         * Copies only (configure). The band plan and the decoder are the
         * authority, as the builders are for the MGA: a copy they refuse
         * declines here, before the cursor is excluded.
         */
        if (upload != 0u || rop256 != V9X_ROP256_SRCCOPY ||
            v9x_gdi_gen3_prepare(destination_device, destination_x,
                                 destination_y, source_x, source_y,
                                 op.width, op.height) == 0u) {
            ++v9x_gdi.decline_engine;
            goto decline;
        }
#endif
    } else {
        ++v9x_gdi.decline_engine;
        goto decline;
    }

    /*
     * Every gate has passed, so from here the operation is ours.
     *
     * The cursor exclusion is issued before the primitive and not around it:
     * the engine command is asynchronous, so there is no "after" in which to
     * end an exclusion. Lifting the software cursor first and letting DIBENG
     * redraw it on its next check is what the reference blitter does
     * (S3BLT.ASM:1778).
     *
     * BUSY is set across the register programming for the same reason the
     * reference sets it (S3BLT.ASM:132): it keeps the DIB Engine out of a
     * surface whose registers are half written. It is not what protects the
     * pending engine work after we return - that is v9x_gdi_engine_dirty and
     * the BeginAccess drain.
     */
    op.rop256 = rop256;
    v9x_gdi.last_rop256 = (DWORD)rop256;
    v9x_gdi.last_color = op.color;
    v9x_gdi.last_brush_flags = brush != 0 ? (DWORD)brush->BrushFlags : 0ul;
    v9x_gdi.last_brush_bpp = brush != 0 ? (DWORD)brush->BrushBpp : 0ul;
    v9x_gdi.last_brush_style = brush != 0 ? (DWORD)brush->BrushStyle : 0ul;
    v9x_gdi.last_bpp = (DWORD)destination_device->deBitsPixel;
    /*
     * Destination-only for an upload: the engine reads the source from system
     * memory, not from the framebuffer, so there is no source rectangle on
     * screen for a cursor to be sitting over. The union form is a
     * screen-to-screen concern.
     */
    v9x_gdi_exclude_cursor(destination_device, &op,
                           (upload == 0u &&
                            (rop256 == V9X_ROP256_SRCCOPY || nv34_copy != 0u))
                               ? 1u : 0u);
    destination_device->deFlags |= V9X_DE_BUSY;
    if (v9x_gdi_engine_type == V9X_DD_ENGINE_TYPE_S3_VIRGE_DX) {
        if (upload != 0u) {
            issued = v9x_gdi_virge_upload(&op);
        } else {
            issued = rop256 == V9X_ROP256_SRCCOPY ? v9x_gdi_virge_copy(&op)
                                                  : v9x_gdi_virge_fill(&op);
        }
#ifdef V9X_MGA_FAMILY
    } else if (v9x_gdi_engine_type == V9X_DD_ENGINE_TYPE_MGA) {
        issued = v9x_gdi_mga_draw(&op);
#endif
#ifdef V9X_TDFX_FAMILY
    } else if (v9x_gdi_engine_type == V9X_DD_ENGINE_TYPE_TDFX) {
        issued = v9x_gdi_tdfx_draw(&op);
#endif
#ifdef V9X_NVIDIA_FAMILY
    } else if (v9x_gdi_engine_type == V9X_DD_ENGINE_TYPE_NV3) {
        issued = v9x_gdi_nv3_draw(&op,
                                  (DWORD)destination_device->deWidth,
                                  (DWORD)destination_device->deHeight);
    } else if (v9x_gdi_engine_type == V9X_DD_ENGINE_TYPE_NV50) {
        issued = v9x_gdi_nv50_draw(&op);
    } else if (v9x_gdi_engine_type == V9X_DD_ENGINE_TYPE_NV34) {
        issued = v9x_gdi_nv34_draw();
#endif
#ifdef V9X_INTEL_GMA_FAMILY
    } else if (v9x_gdi_engine_type == V9X_DD_ENGINE_TYPE_INTEL_GEN3 ||
               v9x_gdi_engine_type == V9X_DD_ENGINE_TYPE_INTEL_GEN75) {
        /* An engine that failed is not fed again. A copy that failed after
         * its first stream ran is reported done: its source may be half
         * moved, so the DIB Engine cannot start it again (gdi_gen3.c). */
        /* An armed fault injection is spent here as the ring-space wait's
         * timeout (gdi_gen3.c): before anything is queued, so the DIB
         * Engine draws the copy and the session is poisoned, as a real
         * timeout there leaves it. */
        if (v9x_gdi_fault_injected() != 0u) {
            ++v9x_gdi.fifo_timeouts;
            issued = V9X_GDI_GEN3_FAILED;
        } else {
            issued = v9x_gdi_engine_type == V9X_DD_ENGINE_TYPE_INTEL_GEN75
                         ? v9x_gdi_hsw_run(&v9x_gdi)
                         : v9x_gdi_gen3_run(&v9x_gdi);
        }
        if (issued == V9X_GDI_HSW_NOT_READY) {
            /* The HAL's ring is off for now: the DIB Engine draws, and
             * acceleration stays on for when it is opened again. */
            ++v9x_gdi.decline_engine;
            destination_device->deFlags &= (WORD)~V9X_DE_BUSY;
            goto decline;
        }
        if (issued != V9X_GDI_GEN3_DONE) {
            v9x_gdi_poison();
            issued = issued == V9X_GDI_GEN3_DONE_FAILED ? 1u : 0u;
        }
#endif
    } else {
        issued = rop256 == V9X_ROP256_SRCCOPY ? v9x_gdi_trio_copy(&op)
                                              : v9x_gdi_trio_fill(&op);
    }
    destination_device->deFlags &= (WORD)~V9X_DE_BUSY;
    if (issued == 0u) {
        /* A bounded wait expired and poisoned the session. The operation has
         * not been performed, so the DIB Engine still has to perform it -
         * which is what keeps the pixels correct through a timeout. */
        goto decline;
    }
    /*
     * GdiAccelSync=1: wait for the engine before returning, so no CPU access
     * to the framebuffer can ever overlap it. Added 2026-09-06 after a
     * Pentium III driving a physical Trio64 hard-locked within two seconds of
     * a run that mixed accelerated fills with GDI readbacks of the same
     * surface, and survived five hundred fills with the readbacks removed.
     * The dirty-flag drain covers the DIB Engine's deBeginAccess callers; a
     * readback path that reaches the aperture without it, on a CPU fast
     * enough to get there while the engine is still writing, is what the
     * evidence describes. Synchronous costs one bounded port poll per
     * operation and an operation's own duration; a GDI-sized fill is
     * microseconds.
     *
     * A Gen3 copy has already waited for its breadcrumb, and
     * v9x_gdi_wait_idle has no Gen3 arm, so neither applies to it.
     */
#ifdef V9X_INTEL_GMA_FAMILY
    if (v9x_gdi_engine_type == V9X_DD_ENGINE_TYPE_INTEL_GEN3 ||
        v9x_gdi_engine_type == V9X_DD_ENGINE_TYPE_INTEL_GEN75) {
        /* Complete. */
    } else
#endif
    if (v9x_gdi_sync != 0u) {
        if (v9x_gdi_wait_idle() == 0u) {
            /* Poisoned; the pixels are already on screen, so no decline. */
            ++v9x_gdi.sync_timeouts;
        }
    } else {
        v9x_gdi_engine_dirty = 1u;
    }
    if (upload != 0u
#ifdef V9X_INTEL_GMA_FAMILY
        || icon
#endif
        ) {
        ++v9x_gdi.uploads;
    } else if (rop256 == V9X_ROP256_SRCCOPY) {
        ++v9x_gdi.copies;
    } else {
        ++v9x_gdi.fills;
    }
    return 1u;

decline:
    ++v9x_gdi.declines;
    return V9xDibBitBltCall(destination_device, destination_x, destination_y,
                            source_device, source_x, source_y, x_extent,
                            y_extent, rop, brush, draw_mode);
}

/*
 * ---------------------------------------------------------------------------
 * Text, build 005.
 *
 * The mechanism is the DIB Engine's own. DIB_ExtTextOutExt takes the twelve
 * ExtTextOut arguments plus two driver callbacks, lays the string out itself -
 * glyph lookup, character spacing, clipping to the rectangle it is given - and
 * then calls back with the result: a monochrome bitmap of the whole string, its
 * position, and the clip it should be drawn through; and separately, if the
 * call was opaque, the rectangle to paint behind it. That is why text
 * acceleration on this platform is monochrome expansion and nothing else, and
 * why the driver never touches a font.
 *
 * The one thing the callbacks cannot do is decline. When one runs, the DIB
 * Engine has already committed to the driver drawing, so a callback that
 * cannot proceed sets v9x_gdi_text_failed and returns, and the dispatcher -
 * which owns all twelve original arguments - has DIB_ExtTextOut draw the
 * string again in software. The opaque rectangle may be painted twice that way,
 * which is harmless; a glyph is never painted zero times.
 * ---------------------------------------------------------------------------
 */

#define V9X_GDI_TEXT_REJECT(bit) (v9x_gdi.text_reject_mask |= 1ul << (bit))

/* Engine coordinates are twelve bits. Anything the fold pushes past that is a
 * fallback rather than a wrap. */
#define V9X_TRIO_COORD_LIMIT     4096ul

static void v9x_gdi_text_fail(WORD reason_bit)
{
    V9X_GDI_TEXT_REJECT(reason_bit);
    v9x_gdi_text_failed = 1u;
}

/*
 * The last string-bitmap callback's arguments and the head of its bitmap,
 * kept for V9X_GDITEXTDUMP. Filled before any gate runs, so a callback that
 * then fell back is captured as faithfully as one that drew.
 */
static V9X_GDI_TEXT_DUMP v9x_gdi_text_dump;

static void v9x_gdi_text_capture(const V9X_DIB_ENGINE FAR *device,
                                 const BYTE FAR *mono_buffer, WORD flags,
                                 DWORD background, DWORD foreground,
                                 WORD x, WORD y, WORD width_bytes,
                                 WORD height, const V9X_RECT16 FAR *clip)
{
    V9X_GDI_TEXT_DUMP *dump = &v9x_gdi_text_dump;
    DWORD total = (DWORD)width_bytes * (DWORD)height;
    WORD index;

    dump->dwSize = sizeof(V9X_GDI_TEXT_DUMP);
    ++dump->sequence;
    dump->buffer = (DWORD)mono_buffer;
    dump->flags = flags;
    dump->background = background;
    dump->foreground = foreground;
    dump->x = (DWORD)(long)(short)x;
    dump->y = (DWORD)(long)(short)y;
    dump->width_bytes = width_bytes;
    dump->height = height;
    dump->clip_present = clip != 0 ? 1ul : 0ul;
    if (clip != 0) {
        dump->clip_left = (DWORD)(long)clip->left;
        dump->clip_top = (DWORD)(long)clip->top;
        dump->clip_right = (DWORD)(long)clip->right;
        dump->clip_bottom = (DWORD)(long)clip->bottom;
    }
    if (device != 0) {
        dump->device_width = device->deWidth;
        dump->device_width_bytes = device->deWidthBytes;
        dump->device_bpp = device->deBitsPixel;
    }
    dump->copied = 0ul;
    if (mono_buffer == 0) {
        return;
    }
    if (total > V9X_GDI_TEXT_DUMP_BYTES) {
        total = V9X_GDI_TEXT_DUMP_BYTES;
    }
    /* Bounded to the selector the same way the feed is, so the diagnostic
     * cannot fault where the primitive would have declined. */
    if ((DWORD)(WORD)(DWORD)mono_buffer + total > 0x00010000ul) {
        return;
    }
    for (index = 0u; index < (WORD)total; ++index) {
        dump->bits[index] = mono_buffer[index];
    }
    dump->copied = total;
}

WORD v9x_gdi_accel_text_probe(DWORD count)
{
    v9x_gdi_text_probe_calls = count;
    return 1u;
}

WORD v9x_gdi_accel_text_dump(void FAR *output)
{
    BYTE FAR *destination = (BYTE FAR *)output;
    const BYTE *source = (const BYTE *)&v9x_gdi_text_dump;
    WORD index;

    if (output == 0) {
        return 0u;
    }
    v9x_gdi_text_dump.dwSize = sizeof(V9X_GDI_TEXT_DUMP);
    for (index = 0u; index < sizeof(V9X_GDI_TEXT_DUMP); ++index) {
        destination[index] = source[index];
    }
    return 1u;
}

/*
 * DIB_ExtTextOutExt's string-bitmap callback. Argument list transcribed from
 * 98DDK\src\display\mini\xga\STRBLT.ASM:152-164 (the framebuf sample declares
 * the same list at TSENGTXT.ASM:162-172 and names Flags bit 0 "transparent").
 * PASCAL, so the callee pops; __loadds because the DIB Engine calls with its
 * own DS and everything below is DGROUP.
 *
 * x and y arrive as words but mean signed coordinates - a string that starts
 * left of the surface and is clipped to it has a negative x. The engine's
 * current-position registers have no such sign, so that case falls back.
 */
WORD __loadds FAR PASCAL V9xGdiDrawTextBitmap(V9X_DIB_ENGINE FAR *device,
                                              const BYTE FAR *mono_buffer,
                                              WORD flags,
                                              DWORD background,
                                              DWORD foreground,
                                              WORD x, WORD y,
                                              WORD width_bytes, WORD height,
                                              const V9X_RECT16 FAR *clip)
{
    V9X_GDI_TEXT_OP op;
    DWORD rows;
    DWORD buffer_end;
    long left;
    long top;
    long right;
    long bottom;
    WORD issued;

    v9x_gdi.text_last_shape = ((DWORD)width_bytes << 16) | (DWORD)height;
    v9x_gdi_text_capture(device, mono_buffer, flags, background, foreground,
                         x, y, width_bytes, height, clip);
    if (device == 0 || device != v9x_driver_pdevice ||
        v9x_driver_pdevice == 0) {
        v9x_gdi_text_fail(9u);
        return 1u;
    }
    if (width_bytes == 0u || height == 0u) {
        /* Nothing to draw is not a failure; there is just nothing to draw. */
        V9X_GDI_TEXT_REJECT(11u);
        return 1u;
    }
    if (mono_buffer == 0) {
        v9x_gdi_text_fail(10u);
        return 1u;
    }
    /*
     * The whole bitmap must sit inside the buffer's selector, because the feed
     * addresses it with a 16-bit offset - the same bound build 004 placed on
     * its source and for the same reason.
     */
    buffer_end = (DWORD)(WORD)(DWORD)mono_buffer +
                 (DWORD)width_bytes * (DWORD)height;
    if (buffer_end > 0x00010000ul) {
        v9x_gdi_text_fail(10u);
        return 1u;
    }
    /* The FX 5200 takes a negative x and clips it (nv34_2d.h): GDI's
     * bitmap for a string at x 0 starts left of the surface, and every
     * string V9XGDIT drew there fell back (M-28DFMK boot 31). */
    if (((short)x < 0
#ifdef V9X_NVIDIA_FAMILY
         && v9x_gdi_engine_type != V9X_DD_ENGINE_TYPE_NV34
#endif
         ) || (short)y < 0) {
        v9x_gdi_text_fail(12u);
        return 1u;
    }
    /* The Trio64 folds the surface base into y; the dispatcher gated pitch
     * non-zero and base on a scan line, so this division is exact and cannot
     * fault. The ViRGE takes the base as a register and folds nothing. */
    rows = v9x_gdi_engine_type == V9X_DD_ENGINE_TYPE_S3_TRIO64
               ? device->deBitsOffset / (DWORD)device->deWidthBytes : 0ul;

    /*
     * The visible part: the string's own rectangle, the DIB Engine's clip, and
     * the surface, intersected. Right and bottom are exclusive here and become
     * inclusive when they reach the scissors. The clip bounds the drawn width
     * at width_bytes * 8, which is what keeps the primitive's word rounding
     * off the screen.
     */
    left = (long)(short)x;
    top = (long)y;
    right = (long)(short)x + (long)width_bytes * 8l;
    bottom = (long)y + (long)height;
    if (clip != 0) {
        if ((long)clip->left > left) { left = clip->left; }
        if ((long)clip->top > top) { top = clip->top; }
        if ((long)clip->right < right) { right = clip->right; }
        if ((long)clip->bottom < bottom) { bottom = clip->bottom; }
    }
    if (left < 0l) { left = 0l; }
    if (top < 0l) { top = 0l; }
    if (right > (long)device->deWidth) { right = device->deWidth; }
    if (bottom > (long)device->deHeight) { bottom = device->deHeight; }
    if (left >= right || top >= bottom) {
        /* Entirely clipped away. Correctly drawn, in the sense that matters. */
        return 1u;
    }
    if (v9x_gdi_engine_type == V9X_DD_ENGINE_TYPE_S3_TRIO64) {
        if ((DWORD)x + ((DWORD)width_bytes + 1ul) / 2ul * 16ul >
                V9X_TRIO_COORD_LIMIT ||
            rows + (DWORD)bottom > V9X_TRIO_COORD_LIMIT) {
            v9x_gdi_text_fail(12u);
            return 1u;
        }
    } else if ((long)(short)x + (long)width_bytes * 8l >
                   (long)V9X_VIRGE_COORD_MAX ||
               (DWORD)bottom > V9X_VIRGE_COORD_MAX) {
        v9x_gdi_text_fail(12u);
        return 1u;
    }

    op.base = device->deBitsOffset;
    op.pitch = (DWORD)device->deWidthBytes;
    op.bytes_per_pixel = (WORD)(device->deBitsPixel / 8u);
    op.source_selector = (WORD)((DWORD)mono_buffer >> 16);
    op.source_offset = (WORD)(DWORD)mono_buffer;
    op.width_bytes = width_bytes;
    op.height = height;
    op.x = x;
    op.y = (WORD)(rows + (DWORD)y);
    op.clip_left = (WORD)left;
    op.clip_top = (WORD)(rows + (DWORD)top);
    op.clip_right = (WORD)(right - 1l);
    op.clip_bottom = (WORD)(rows + (DWORD)bottom - 1ul);
    op.foreground = foreground;
    op.background = background;
    op.transparent = (WORD)(flags & V9X_TEXT_BITMAP_TRANSPARENT);
    v9x_gdi.last_color = foreground;

    /* BUSY across the register programming, as the reference does around its
     * own text callback (TEXT_BT.ASM:75). The DIB Engine excluded the cursor
     * before calling; the primitive waits idle before returning, so nothing is
     * left in flight for the exclusion's end to race. */
    device->deFlags |= V9X_DE_BUSY;
#ifdef V9X_MGA_FAMILY
    if (v9x_gdi_engine_type == V9X_DD_ENGINE_TYPE_MGA) {
        issued = v9x_gdi_mga_text(&op);
    } else
#endif
#ifdef V9X_NVIDIA_FAMILY
    if (v9x_gdi_engine_type == V9X_DD_ENGINE_TYPE_NV34) {
        issued = v9x_gdi_nv34_text_draw(&op, mono_buffer, device->deHeight);
    } else
#endif
    issued = v9x_gdi_engine_type == V9X_DD_ENGINE_TYPE_S3_TRIO64
                 ? v9x_gdi_trio_text(&op) : v9x_gdi_virge_text(&op);
    device->deFlags &= (WORD)~V9X_DE_BUSY;
    if (issued == 0u) {
        v9x_gdi_text_fail(13u);
        return 1u;
    }
    ++v9x_gdi.text_bitmaps;
    v9x_gdi.text_reject_mask |= 1ul;
    return 1u;
}

/*
 * DIB_ExtTextOutExt's opaque-rectangle callback, xga STRBLT.ASM:296-303. The
 * DIB Engine has clipped the rectangle already; the clamp below is against the
 * surface only, because a solid fill has no clip of its own and the alternative
 * to clamping is a fill the engine would wrap.
 */
WORD __loadds FAR PASCAL V9xGdiDrawOpaqueRect(V9X_DIB_ENGINE FAR *device,
                                              DWORD background,
                                              WORD x, WORD y,
                                              WORD x_extent, WORD y_extent)
{
    V9X_GDI_OP op;
    long right;
    long bottom;
    WORD issued;

    if (device == 0 || device != v9x_driver_pdevice ||
        v9x_driver_pdevice == 0) {
        v9x_gdi_text_fail(9u);
        return 1u;
    }
    if (x_extent == 0u || y_extent == 0u) {
        return 1u;
    }
    if ((short)x < 0 || (short)y < 0) {
        v9x_gdi_text_fail(12u);
        return 1u;
    }
    right = (long)x + (long)x_extent;
    bottom = (long)y + (long)y_extent;
    if (right > (long)device->deWidth) { right = device->deWidth; }
    if (bottom > (long)device->deHeight) { bottom = device->deHeight; }
    if ((long)x >= right || (long)y >= bottom) {
        return 1u;
    }
    op.base = device->deBitsOffset;
    op.pitch = (DWORD)device->deWidthBytes;
    op.color = background;
    op.rop256 = V9X_ROP256_PATCOPY;
    op.source_selector = 0u;
    op.bytes_per_pixel = (WORD)(device->deBitsPixel / 8u);
    op.destination_x = x;
    op.destination_y = y;
    op.source_x = 0u;
    op.source_y = 0u;
    op.width = (WORD)(right - (long)x);
    op.height = (WORD)(bottom - (long)y);

    device->deFlags |= V9X_DE_BUSY;
#ifdef V9X_MGA_FAMILY
    if (v9x_gdi_engine_type == V9X_DD_ENGINE_TYPE_MGA) {
        struct v9x_mga_fill fill;

        fill.vram_bytes = op.base + op.pitch * (DWORD)op.height +
            op.pitch * (DWORD)op.destination_y;
        fill.target_offset = op.base;
        fill.pitch_bytes = op.pitch;
        fill.bytes_per_pixel = (v9x_u32)op.bytes_per_pixel;
        fill.left = (v9x_u32)op.destination_x;
        fill.top = (v9x_u32)op.destination_y;
        fill.width = (v9x_u32)op.width;
        fill.height = (v9x_u32)op.height;
        fill.color = op.color;
        issued = v9x_mga_build_fill(&fill, &op.mga) == V9X_STATUS_OK
                     ? v9x_gdi_mga_draw(&op) : 0u;
    } else
#endif
#ifdef V9X_NVIDIA_FAMILY
    if (v9x_gdi_engine_type == V9X_DD_ENGINE_TYPE_NV34) {
        /* The plain fill (gdi_nv34.c keeps the pixel alone). */
        issued = v9x_gdi_nv34_prepare(
                     op.base, op.pitch,
                     op.base + op.pitch * (DWORD)device->deHeight,
                     op.bytes_per_pixel, 0u, 0u, 0u, x, y, op.width,
                     op.height, op.color,
                     0, 0, &v9x_gdi_nv34_op) != 0u
                     ? v9x_gdi_nv34_draw() : 0u;
    } else
#endif
    issued = v9x_gdi_engine_type == V9X_DD_ENGINE_TYPE_S3_TRIO64
                 ? v9x_gdi_trio_fill(&op) : v9x_gdi_virge_fill(&op);
    device->deFlags &= (WORD)~V9X_DE_BUSY;
    if (issued == 0u) {
        v9x_gdi_text_fail(13u);
        return 1u;
    }
    /* Idle before returning, for the same reason the bitmap callback does: the
     * DIB Engine's cursor un-exclusion follows immediately and bypasses the
     * drain. A text cell's background is microseconds of engine time. */
    if (v9x_gdi_wait_idle() == 0u) {
        v9x_gdi_text_fail(13u);
        return 1u;
    }
    ++v9x_gdi.text_orects;
    return 1u;
}

/*
 * Ordinal 14: the GDI ExtTextOut dispatcher.
 *
 * The argument list is transcribed from 98DDK\src\display\mini\xga\STRBLT.ASM:
 * 78-89, in push order, and the gate sequence from its :95-104 and the S3
 * sample's STRBLT.ASM:146-168: an extent call (negative count) and
 * ETO_LEVEL_MODE go to the DIB Engine unconditionally; then the destination
 * must be the screen, not BUSY, and not under a palette translate. The S3
 * sample reads deType before deFlags for the reason build 004 learned the hard
 * way - a memory bitmap destination is a plain BITMAP and has no deFlags - and
 * so does this, by comparing the pointer against the screen PDEVICE first.
 *
 * Returns what the DIB Engine returns, in DX:AX. StrBlt (ordinal 11) still
 * forwards straight to DIB_StrBlt: it is the Windows 2.x entry, GDI has issued
 * text through ordinal 14 since 3.0, and the DIB Engine's own StrBlt does not
 * route back through the driver.
 */
DWORD __loadds FAR PASCAL ExtTextOut(V9X_DIB_ENGINE FAR *device,
                                     WORD x, WORD y,
                                     V9X_RECT16 FAR *clip_rect,
                                     LPVOID string, short count,
                                     LPVOID font, LPVOID draw_mode,
                                     LPVOID xform, LPVOID dx,
                                     V9X_RECT16 FAR *opaque_rect,
                                     WORD options)
{
    DWORD result;
    WORD flags;
    WORD probing = 0u;

    ++v9x_gdi.text_calls;
    if (v9x_gdi_report_pending != 0u) {
        v9x_gdi_accel_flush_report();
    }
    /* Gate 1: on at all? This test is the whole cost of ordinal 14 becoming C
     * on the three families with no engine, and on every S3 build that ships
     * text off. An armed probe is the one way past it with text off, and it
     * is spent only when a call is actually accepted below, so the extent
     * calls GDI issues first do not consume it. */
    if ((v9x_gdi.enabled & V9X_GDI_PRIM_TEXT) == 0ul) {
        if (v9x_gdi_text_probe_calls == 0ul) {
            V9X_GDI_TEXT_REJECT(1u);
            goto decline;
        }
        probing = 1u;
    }
    if (v9x_gdi_engine_live == 0u || v9x_gdi_poisoned != 0u ||
        v9x_gdi_held != 0u) {
        V9X_GDI_TEXT_REJECT(1u);
        goto decline;
    }
    if (count < 0) {
        V9X_GDI_TEXT_REJECT(2u);
        goto decline;
    }
    if ((options & V9X_ETO_LEVEL_MODE) != 0u) {
        V9X_GDI_TEXT_REJECT(3u);
        goto decline;
    }
    if (device == 0 || device != v9x_driver_pdevice ||
        v9x_driver_pdevice == 0) {
        V9X_GDI_TEXT_REJECT(4u);
        goto decline;
    }
    flags = device->deFlags;
    if ((flags & V9X_DE_VRAM) == 0u) {
        V9X_GDI_TEXT_REJECT(4u);
        goto decline;
    }
    if ((flags & (V9X_DE_BUSY | V9X_DE_PALETTE_XLAT)) != 0u) {
        V9X_GDI_TEXT_REJECT(5u);
        goto decline;
    }
    if (device->deBitsPixel != 8u && device->deBitsPixel != 16u
#ifdef V9X_MGA_FAMILY
        && !(device->deBitsPixel == 32u &&
             v9x_gdi_engine_type == V9X_DD_ENGINE_TYPE_MGA)
#endif
#ifdef V9X_NVIDIA_FAMILY
        && !(device->deBitsPixel == 32u &&
             v9x_gdi_engine_type == V9X_DD_ENGINE_TYPE_NV34)
#endif
        ) {
        V9X_GDI_TEXT_REJECT(6u);
        goto decline;
    }
    /* The Trio64 folds the surface base into y, so the base has to be a whole
     * number of scan lines - the same constraint gate 8 puts on a fill. Gated
     * here so the callbacks can divide without checking. */
    if (device->deWidthBytes == 0u) {
        V9X_GDI_TEXT_REJECT(7u);
        goto decline;
    }
    if (v9x_gdi_engine_type == V9X_DD_ENGINE_TYPE_S3_TRIO64) {
        if ((device->deBitsOffset % (DWORD)device->deWidthBytes) != 0ul) {
            V9X_GDI_TEXT_REJECT(7u);
            goto decline;
        }
    } else if (v9x_gdi_engine_type == V9X_DD_ENGINE_TYPE_S3_VIRGE_DX) {
        /* The ViRGE's own surface constraints, the ones gate 8 puts on a
         * fill: stride masked to 0xff8, base on an 8-byte boundary. */
        if (((DWORD)device->deWidthBytes & ~V9X_VIRGE_STRIDE_MASK) != 0ul ||
            (device->deBitsOffset & 7ul) != 0ul) {
            V9X_GDI_TEXT_REJECT(7u);
            goto decline;
        }
#ifdef V9X_MGA_FAMILY
    } else if (v9x_gdi_engine_type == V9X_DD_ENGINE_TYPE_MGA) {
        /* The linearizer's pitch list and origin grid, the test every MGA
         * destination passes, so a callback is never handed a surface its
         * builder would refuse. */
        if (!v9x_mga_surface_ok((v9x_u32)device->deWidthBytes,
                                device->deBitsOffset,
                                (v9x_u32)device->deBitsPixel / 8ul)) {
            V9X_GDI_TEXT_REJECT(7u);
            goto decline;
        }
#endif
#ifdef V9X_NVIDIA_FAMILY
    } else if (v9x_gdi_engine_type == V9X_DD_ENGINE_TYPE_NV34) {
        /* The builders' surface rule: offset and pitch multiples of 64.
         * And the HAL's channel live, as BitBlt's gate 8 tests it: Windows
         * draws text at boot before the HAL has built the channel, and the
         * first build without this test fed a dead channel its first
         * string (M-28DFMK boot 29: the engine never idle, the arm
         * poisoned; the boot before froze the machine). */
        if (((DWORD)device->deWidthBytes & 0x3ful) != 0ul ||
            (device->deBitsOffset & 0x3ful) != 0ul ||
            v9x_gdi_nv34_live(v9x_gdi_nv34_reserve) == 0u) {
            V9X_GDI_TEXT_REJECT(7u);
            goto decline;
        }
#endif
    } else {
        V9X_GDI_TEXT_REJECT(8u);
        goto decline;
    }

    if (probing != 0u) {
        --v9x_gdi_text_probe_calls;
    }
    v9x_gdi_text_failed = 0u;
    ++v9x_gdi.text_accepted;
    result = V9xDibExtTextOutExtCall(device, x, y, clip_rect, string, count,
                                     font, draw_mode, xform, dx, opaque_rect,
                                     options,
                                     (void FAR *)V9xGdiDrawTextBitmap,
                                     (void FAR *)V9xGdiDrawOpaqueRect);
    if (v9x_gdi_text_failed == 0u) {
        return result;
    }
    /* A callback gave up. The string is drawn again, all of it, in software,
     * so what reaches the screen is what the DIB Engine would have drawn. */
    v9x_gdi_text_failed = 0u;
    ++v9x_gdi.text_fallbacks;
    return V9xDibExtTextOutCall(device, x, y, clip_rect, string, count, font,
                                draw_mode, xform, dx, opaque_rect, options);

decline:
    ++v9x_gdi.text_declines;
    return V9xDibExtTextOutCall(device, x, y, clip_rect, string, count, font,
                                draw_mode, xform, dx, opaque_rect, options);
}

#ifdef V9X_INTEL_GMA_FAMILY
extern WORD FAR PASCAL V9xDibStretchCall(V9X_DIB_ENGINE FAR *, WORD,
    short, short, short, short, short, short, short, short, const BYTE FAR *,
    const BITMAPINFOHEADER FAR *, LPVOID, DWORD, V9X_DIB_BRUSH FAR *,
    V9X_DRAWMODE FAR *, V9X_RECT16 FAR *);

extern WORD FAR PASCAL V9xHswAndIconRow(DWORD destination,
                                        const DWORD FAR *mask, WORD count);

/* StretchDIBits' dwROP values this entry takes (SRCAND, SRCINVERT). */
#define V9X_GDI_HSW_ROP3_SRCAND    0x008800c6ul
#define V9X_GDI_HSW_ROP3_SRCINVERT 0x00660046ul
/* The size of a BITMAPINFOHEADER, the only header taken. */
#define V9X_GDI_HSW_DIB_HEADER     40ul
/* Icon-sheet bounds for the RGB555 SRCAND row. */
#define V9X_GDI_HSW_SHEET_MAX_HEIGHT 16384
#define V9X_GDI_HSW_SHEET_MAX_WIDTH  4096

/*
 * One clipped scanline of Explorer's RGB555 icon sheet, SRCAND onto the
 * 32 bpp desktop, by the CPU from a converted and cached row
 * (gdi_hsw.c). Anything else returns 0 and the DIB Engine draws.
 */
static WORD v9x_gdi_hsw_and_icon_row(V9X_DIB_ENGINE FAR *dev, short dx,
                                     short dy, short dw, short dh, short sx,
                                     short sy, short sw, short sh,
                                     const BYTE FAR *bits,
                                     const BITMAPINFOHEADER FAR *info,
                                     const V9X_RECT16 FAR *clip)
{
    static WORD busy;
    V9X_GDI_OP op;
    const DWORD FAR *mask;
    short left;
    short right;
    short top;
    short bottom;
    DWORD stride;
    DWORD destination;
    WORD row;
    WORD result = 0u;

    if (busy != 0u || dev->deBitsPixel != 32u || clip == 0 ||
        info->biBitCount != 16u || info->biHeight <= 0 ||
        info->biHeight > V9X_GDI_HSW_SHEET_MAX_HEIGHT ||
        info->biWidth <= 0 || info->biWidth > V9X_GDI_HSW_SHEET_MAX_WIDTH) {
        return 0u;
    }
    if (dw != 32 || sw != dw || dh < 1 || dh > 32 || sh != dh || sx < 0 ||
        sy < 0 || (DWORD)sx + sw > (DWORD)info->biWidth ||
        (DWORD)sy + sh > (DWORD)info->biHeight) {
        return 0u;
    }
    left = max(dx, clip->left);
    right = min(dx + dw, clip->right);
    top = max(dy, clip->top);
    bottom = min(dy + dh, clip->bottom);
    if (right <= left || top >= bottom || bottom - top != 1) {
        return 0u;
    }

    /* With a bottom-up DIB the DDI source origin is the bottom of the
     * requested rectangle, even when the caller supplied a larger sheet. */
    row = sy + sh - 1 - (top - dy);
    stride = ((DWORD)info->biWidth * 2ul + 3ul) & ~3ul;
    busy = 1u;
    mask = v9x_gdi_hsw_icon_row(dev, bits, stride, row, sx);
    if (mask != 0) {
        op.destination_x = left;
        op.destination_y = top;
        op.width = right - left;
        op.height = 1;
        v9x_gdi_exclude_cursor(dev, &op, 0u);
        destination = dev->deBitsOffset +
                      (DWORD)(WORD)top * dev->deWidthBytes +
                      (DWORD)(WORD)left * 4ul;
        dev->deFlags |= V9X_DE_BUSY;
        result = V9xHswAndIconRow(destination, mask + (left - dx), op.width);
        dev->deFlags &= (WORD)~V9X_DE_BUSY;
    }
    busy = 0u;
    return result;
}

/*
 * Win9x display DDI ordinal 28, StretchDIBits, reached from
 * dib_thunks.asm only for SRCINVERT, and SRCAND on a 32 bpp desktop.
 * DrawIcon on RGB565 supplies its 32-bit colour image here, after the
 * separate monochrome mask; on 32 bpp Explorer's icon sheet comes here a
 * scanline at a time. Everything else goes on to the DIB Engine.
 */
WORD __loadds FAR PASCAL V9xHswStretchDib(V9X_DIB_ENGINE FAR *dev, WORD get,
    short dx, short dy, short dw, short dh, short sx, short sy, short sw,
    short sh, const BYTE FAR *bits, const BITMAPINFOHEADER FAR *info,
    LPVOID translation, DWORD rop, V9X_DIB_BRUSH FAR *brush,
    V9X_DRAWMODE FAR *mode, V9X_RECT16 FAR *clip)
{
    V9X_GDI_OP op;
    short left;
    short top;
    short right;
    short bottom;
    short row;
    short stride;
    WORD result;

    if (v9x_gdi_engine_type != V9X_DD_ENGINE_TYPE_INTEL_GEN75 ||
        (v9x_gdi.enabled & V9X_GDI_PRIM_ICON) == 0ul ||
        v9x_gdi_engine_live == 0u || v9x_gdi_held != 0u ||
        v9x_gdi_poisoned != 0u || get != 0u || translation != 0) {
        goto forward;
    }
    if (dev == 0 || dev != v9x_driver_pdevice ||
        (dev->deFlags & V9X_DE_VRAM) == 0u ||
        (dev->deFlags & (V9X_DE_BUSY | V9X_DE_PALETTE_XLAT)) != 0u) {
        goto forward;
    }
    if (bits == 0 || info == 0 || info->biSize != V9X_GDI_HSW_DIB_HEADER ||
        info->biPlanes != 1 || info->biCompression != BI_RGB ||
        info->biClrUsed != 0ul) {
        goto forward;
    }
    if (dw <= 0 || dw > 32 || dh <= 0 || dh > 32 || dx < 0 || dy < 0 ||
        (DWORD)dx + dw > dev->deWidth || (DWORD)dy + dh > dev->deHeight) {
        goto forward;
    }
    if (rop == V9X_GDI_HSW_ROP3_SRCAND) {
        if (v9x_gdi_hsw_and_icon_row(dev, dx, dy, dw, dh, sx, sy, sw, sh,
                                     bits, info, clip) != 0u) {
            return (WORD)dh;
        }
        goto forward;
    }
    if (rop != V9X_GDI_HSW_ROP3_SRCINVERT || dev->deBitsPixel != 16u ||
        (dev->deFlags & V9X_DE_FIVE6FIVE) == 0u || info->biBitCount != 32) {
        goto forward;
    }
    if (sx != 0 || sy != 0 || sw != dw || sh != dh || info->biWidth != dw ||
        (info->biHeight != dh && info->biHeight != -dh) ||
        (DWORD)(WORD)(DWORD)bits + (WORD)(dw * dh * 4) > 0x10000ul) {
        goto forward;
    }
    left = dx;
    top = dy;
    right = dx + dw;
    bottom = dy + dh;
    if (clip != 0) {
        left = max(left, clip->left);
        top = max(top, clip->top);
        right = min(right, clip->right);
        bottom = min(bottom, clip->bottom);
    }
    if (left >= right || top >= bottom) {
        goto forward;
    }
    row = top - dy;
    stride = dw * 4;
    if (info->biHeight > 0) {
        row = dh - 1 - row;
    }
    if (v9x_gdi_hsw_prepare_icon_dib(dev, left, top, right - left,
                                     bottom - top,
                                     bits + row * stride + (left - dx) * 4,
                                     info->biHeight > 0 ? -stride : stride) ==
        0u) {
        goto forward;
    }
    op.destination_x = left;
    op.destination_y = top;
    op.width = right - left;
    op.height = bottom - top;
    v9x_gdi_exclude_cursor(dev, &op, 0u);
    dev->deFlags |= V9X_DE_BUSY;
    result = v9x_gdi_hsw_run(&v9x_gdi);
    dev->deFlags &= (WORD)~V9X_DE_BUSY;
    if (result == V9X_GDI_HSW_NOT_READY) {
        goto forward;
    }
    if (result != V9X_GDI_GEN3_DONE) {
        v9x_gdi_poison();
        /* Replaying a possibly submitted XOR would apply it twice. */
        if (result == V9X_GDI_GEN3_FAILED) {
            goto forward;
        }
    }
    ++v9x_gdi.uploads;
    return (WORD)dh;
forward:
    return V9xDibStretchCall(dev, get, dx, dy, dw, dh, sx, sy, sw, sh, bits,
                             info, translation, rop, brush, mode, clip);
}
#endif
