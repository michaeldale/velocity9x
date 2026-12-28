/*
 * Intel Gen7.5 (Haswell) blitter for V9XHAL.DLL: DirectDraw solid fill and
 * screen copy on the BCS ring. Phase B2 of docs\plans\intel-haswell-
 * direct3d.md.
 *
 * The ring and its status page were opened by the mini-VDD at the reserve
 * the 16-bit side placed (engine.reserve_offset), under a forcewake it holds
 * for the engine's lifetime, so nothing here touches power management.
 * Commands come from the host-tested builders in src\chipsets\intel\
 * hsw_3d.c; each submission ends with MI_STORE_DATA_IMM of a sequence
 * number into status dword 0, the store B1 measured landing.
 *
 * No state lives in this DLL. It is mapped into every DirectDraw process,
 * so the tail is read from the hardware and the submitted sequence is kept
 * in status dword 1, where every process sees the same value; DirectDraw
 * serialises HAL calls. Each operation waits for the previous one first,
 * as the 3dfx engine does, which also means HEAD equals TAIL whenever a new
 * submission is written.
 *
 * A timeout gives the engine up for the rest of the mode and declines to
 * the CPU. There is no reset (plan: "no reset").
 */
#include "ddhal_internal.h"
#include "velocity9x/intel_hsw.h"
#include "velocity9x/intel_hsw_3d.h"
#include "velocity9x/intel_hsw_pipe.h"

/* Status reads at about a microsecond; long enough for a full-screen 32 bpp
 * fill, short enough to tell stuck from slow. */
#define V9X_HSW_WAIT_SPINS 0x00200000ul

/* The largest submission: an 8-dword copy plus the 4-dword store. */
#define V9X_HSW_SUBMIT_MAX 16ul
#define V9X_HSW_STORE_DWORDS 4ul

/* Fault-trace tag: "HSWB". */
#define V9X_HSW_FAULT_TAG 0x48535742ul

/* The framebuffer is at aperture offset 0 (VBE's LFB is GMADR); graphics
 * addresses are aperture offsets, so a surface's is its offset in the
 * mapped framebuffer plus the framebuffer's place in a 256 MB aperture. */
#define V9X_HSW_APERTURE_MASK 0x0ffffffful

/* Blitter coordinates are signed 16-bit, pitches 16-bit (Vol 2b). */
#define V9X_HSW_COORD_MAX 0x7ffful
#define V9X_HSW_PITCH_MAX 0xfffful
/* XY_ blits' DW0: source 15 and destination 11 X tiled (Vol 2b). */
#define V9X_HSW_BLT_SRC_TILED ((v9x_u32)0x00008000ul)
#define V9X_HSW_BLT_DST_TILED ((v9x_u32)0x00000800ul)

static int v9x_hsw_ready(void)
{
    return v9x_hal != 0 &&
        (v9x_hal->fb.flags & V9X_DD_FB_VALID) != 0ul &&
        (v9x_hal->engine.flags & V9X_DD_ENGINE_VALID) != 0ul &&
        v9x_hal->engine.engine_type == V9X_DD_ENGINE_TYPE_INTEL_GEN75 &&
        v9x_hal->engine.control_linear_base != 0ul &&
        v9x_hal->engine.ring_linear_base != 0ul &&
        v9x_hal->engine.ring_bytes == V9X_INTEL_HSW_RING_BYTES;
}

static DWORD v9x_hsw_read32(DWORD offset)
{
    return *(volatile DWORD *)(v9x_hal->engine.control_linear_base + offset);
}

static void v9x_hsw_write32(DWORD offset, DWORD value)
{
    *(volatile DWORD *)(v9x_hal->engine.control_linear_base + offset) = value;
}

static volatile DWORD *v9x_hsw_ring(void)
{
    return (volatile DWORD *)v9x_hal->engine.ring_linear_base;
}

static volatile DWORD *v9x_hsw_status(void)
{
    return (volatile DWORD *)(v9x_hal->engine.ring_linear_base +
                              v9x_hal->engine.ring_bytes);
}

/* The ring must still be enabled at the reserve; a mode set or anything
 * else that turned it off since open makes the engine unusable. */
static int v9x_hsw_validate(void)
{
    if (!v9x_hsw_ready()) {
        return 0;
    }
    if ((v9x_hal->engine.flags & V9X_DD_ENGINE_STATUS_VALIDATED) != 0ul) {
        return 1;
    }
    if (v9x_hal->engine.reserve_offset == 0ul ||
        (v9x_hsw_read32(V9X_INTEL_HSW_BCS_CTL) & V9X_INTEL_HSW_CTL_ENABLE) ==
            0ul ||
        v9x_hsw_read32(V9X_INTEL_HSW_BCS_START) !=
            v9x_hal->engine.reserve_offset) {
        return 0;
    }
    v9x_hal->engine.flags |= V9X_DD_ENGINE_STATUS_VALIDATED;
    return 1;
}

static int v9x_hsw_validated(void)
{
    return v9x_hsw_ready() &&
        (v9x_hal->engine.flags & V9X_DD_ENGINE_STATUS_VALIDATED) != 0ul;
}

/*
 * Idle: every sequence submitted to either ring has been stored back.
 *
 * The render ring's pair is in the same status page (dwords 8 and 9, which
 * d3d_hsw.c keeps), so this reads nothing new. Including it here is what
 * makes every caller of this test - Flip, Lock, Blt, GetBltStatus,
 * v9x_render_drain - wait for draws as well as blits. The two rings are not
 * ordered against each other, so a blit must not start while the render
 * engine may still read or write its surfaces, and the CPU must not touch a
 * surface it is drawing. Phase 2 of docs\plans\intel-haswell-pipelined-
 * submission.md: d3d_hsw.c still waits for each draw, so today the render
 * pair always agrees here and this changes nothing observable; it is what
 * lets later draws be left running. A ring that was never opened leaves
 * both dwords zero, which agree.
 */
static int v9x_hsw_render_idle_now(void)
{
    volatile DWORD *status = v9x_hsw_status();

    return status[V9X_INTEL_HSW_STATUS_RCS_DONE] ==
           status[V9X_INTEL_HSW_STATUS_RCS_SENT];
}

static int v9x_hsw_idle_now(void)
{
    volatile DWORD *status = v9x_hsw_status();

    return status[0] == status[1] && v9x_hsw_render_idle_now();
}

static DWORD v9x_hsw_busy_head(void);

/* The blitter sequence of the last present copied without waiting for the
 * render engine (hsw_scanout.c's queued present): it writes the copy target
 * alone, which no draw reads or writes. */
static DWORD v9x_hsw_present_sequence = 0ul;

int v9x_hsw_blitter_presenting(DWORD sent)
{
    return sent != 0ul && sent == v9x_hsw_present_sequence;
}

/*
 * The blitter's work this DLL submitted and has not yet seen stored
 * (2026-12-19). A draw asked the status page, uncached, whether a blit
 * could still be writing what it reads; the 16-bit driver's GDI blits are
 * synchronous (gdi_hsw.c), so only this DLL's own can, and it knows when
 * it sent one. Set at every submission, cleared when a read of the page
 * shows the sequence it sent stored. A ring open zeroes the page with the
 * engines idle, so a set flag left from before it costs one read.
 */
static int v9x_hsw_bcs_pending;
static DWORD v9x_hsw_bcs_last;

int v9x_hsw_blitter_quiet(void)
{
    return !v9x_hsw_bcs_pending ||
           v9x_hsw_blitter_presenting(v9x_hsw_bcs_last);
}

void v9x_hsw_blitter_caught_up(DWORD sent)
{
    if ((LONG)(sent - v9x_hsw_bcs_last) >= 0l) {
        v9x_hsw_bcs_pending = 0;
    }
}

/* The blitter's own pair only: a present whose frame the render engine has
 * finished need not wait for the draws queued after it. */
static int v9x_hsw_blitter_wait(void)
{
    volatile DWORD *status = v9x_hsw_status();
    DWORD spins;

    for (spins = 0ul; spins < V9X_HSW_WAIT_SPINS; ++spins) {
        if (status[0] == status[1]) {
            return 1;
        }
        V9X_POLL_BACKOFF();
    }
    /* A blitter that never finishes is the engine's timeout, as the idle
     * wait's: recorded once, and the engine given up. */
    if (v9x_hal->engine.idle_timeouts++ == 0ul) {
        v9x_trace_flush_fault(V9X_HSW_FAULT_TAG, v9x_hsw_busy_head());
        v9x_hsw_trace_hang();
    }
    v9x_hal->engine.flags &= ~V9X_DD_ENGINE_VALID;
    return 0;
}

/*
 * The hang record (docs\issues\2026-12-04-ivb-3dmark99-fill-rate-hang.md).
 * 3DMark 99's fill-rate test freezes the HD 4000 whole, and a timeout's
 * dump named one ring head and nothing about why. At the first timeout this
 * appends what i915's error capture reads on Gen7: each ring's HEAD, TAIL,
 * START, CTL and ACTHD, the render ring's IPEIR, IPEHR, INSTDONE, BBADDR,
 * EIR and MI_MODE, the blitter's IPEHR, INSTDONE and EIR, ERROR_GEN6 and
 * each ring's fault register (Vol 2c offsets; the fault and error offsets
 * are i915's, RING_FAULT_REG at 4094h + 100h x engine id, blitter id 2).
 * ACTHD is read again after a fixed spin, to tell a stuck engine from a
 * slow one, and when it lies in the reserve the batch words around it are
 * copied, so the command it stopped at can be decoded offline. Reads only.
 */
#define V9X_HSW_RCS_IPEIR       0x00002064ul
#define V9X_HSW_RCS_IPEHR       0x00002068ul
#define V9X_HSW_RCS_INSTDONE    0x0000206cul
#define V9X_HSW_RCS_ACTHD       0x00002074ul
#define V9X_HSW_RCS_MI_MODE     0x0000209cul
#define V9X_HSW_RCS_EIR         0x000020b0ul
#define V9X_HSW_RCS_BBADDR      0x00002140ul
#define V9X_HSW_BCS_IPEHR       0x00022068ul
#define V9X_HSW_BCS_INSTDONE    0x0002206cul
#define V9X_HSW_BCS_ACTHD       0x00022074ul
#define V9X_HSW_BCS_EIR         0x000220b0ul
#define V9X_HSW_ERROR_GEN6      0x000040a0ul
#define V9X_HSW_RCS_FAULT       0x00004094ul
#define V9X_HSW_BCS_FAULT       0x00004294ul
/* Gen7 render-domain done registers (i915 GEN7_SC_INSTDONE, ROW_INSTDONE). */
#define V9X_HSW_SC_INSTDONE     0x00007100ul
#define V9X_HSW_ROW_INSTDONE    0x0000e164ul
/* About a millisecond of status reads between the two ACTHD samples. */
#define V9X_HSW_HANG_SPINS      0x00000400ul
/* Batch words after ACTHD; the slot's target surface states (0h-40h) and
 * texture surface states with binding tables (1300h-1380h). */
#define V9X_HSW_HANG_AFTER        16ul
#define V9X_HSW_HANG_RT_WORDS     16ul
#define V9X_HSW_HANG_TEX_WORDS    32ul
/* Words a file write carries. */
#define V9X_HSW_HANG_GROUP        8ul
#define V9X_HSW_HANG_KEYS         40ul

static V9X_TRACE_KEY v9x_hsw_hang_keys[V9X_HSW_HANG_KEYS];
static DWORD v9x_hsw_hang_count;
static V9X_TRACE_KEY v9x_hsw_hang_group[V9X_HSW_HANG_GROUP];
static struct v9x_hsw_pipe_slot v9x_hsw_hang_slot;

/* Each key goes to the file as soon as it is read: the first capture of
 * this record (boot 30, 2026-12-04) wrote the fault dump and none of the
 * record, so the machine stopped within the record's reads or right after
 * the stall, and only a key-by-key file says which. */
static void v9x_hsw_hang_key(const char *name, DWORD value)
{
    V9X_TRACE_KEY *key;

    if (v9x_hsw_hang_count >= V9X_HSW_HANG_KEYS) {
        return;
    }
    key = &v9x_hsw_hang_keys[v9x_hsw_hang_count++];
    key->name = name;
    key->index = 0ul;
    key->indexed = 0;
    key->value = value;
    v9x_trace_flush_keys(0, key, 1ul);
}

static void v9x_hsw_hang_reg(const char *name, DWORD offset)
{
    v9x_hsw_hang_key(name, v9x_hsw_read32(offset));
}

/* `words` dwords of the reserve from `offset`, keyed `name` plus the
 * reserve offset, eight to a file write. */
static void v9x_hsw_hang_block(const char *name, DWORD offset, DWORD words)
{
    DWORD index;
    DWORD filled = 0ul;
    V9X_TRACE_KEY *key;

    if (offset >= V9X_INTEL_HSW_RESERVE_BYTES) {
        return;
    }
    if (words > (V9X_INTEL_HSW_RESERVE_BYTES - offset) / 4ul) {
        words = (V9X_INTEL_HSW_RESERVE_BYTES - offset) / 4ul;
    }
    for (index = 0ul; index < words; ++index) {
        key = &v9x_hsw_hang_group[filled++];
        key->name = name;
        key->index = offset + index * 4ul;
        key->indexed = 1;
        key->value = *(volatile DWORD *)(v9x_hal->engine.ring_linear_base +
                                        offset + index * 4ul);
        if (filled == V9X_HSW_HANG_GROUP || index + 1ul == words) {
            v9x_trace_flush_keys(0, v9x_hsw_hang_group, filled);
            filled = 0ul;
        }
    }
}

void v9x_hsw_trace_hang(void)
{
    volatile DWORD *status;
    DWORD acthd;
    DWORD first;
    DWORD spins;

    if (v9x_hal == 0 || v9x_hal->engine.control_linear_base == 0ul ||
        v9x_hal->engine.ring_linear_base == 0ul) {
        return;
    }
    status = v9x_hsw_status();
    v9x_hsw_hang_count = 0ul;

    /* The header and a key that reads nothing, so a file that stops here
     * says the record started. The status page before any register: it is
     * memory, not the GPU. */
    v9x_trace_flush_keys("Velocity9xHswHang", 0, 0ul);
    v9x_hsw_hang_key("Started", GetTickCount());
    v9x_hsw_hang_key("BcsDone", status[0]);
    v9x_hsw_hang_key("BcsSent", status[1]);
    v9x_hsw_hang_key("RcsDone", status[V9X_INTEL_HSW_STATUS_RCS_DONE]);
    v9x_hsw_hang_key("RcsSent", status[V9X_INTEL_HSW_STATUS_RCS_SENT]);
    v9x_hsw_hang_key("ReserveGfx", v9x_hal->engine.reserve_offset);

    v9x_hsw_hang_reg("RcsHead", V9X_INTEL_HSW_RCS_HEAD);
    v9x_hsw_hang_reg("RcsTail", V9X_INTEL_HSW_RCS_TAIL);
    v9x_hsw_hang_reg("RcsStart", V9X_INTEL_HSW_RCS_START);
    v9x_hsw_hang_reg("RcsCtl", V9X_INTEL_HSW_RCS_CTL);
    acthd = v9x_hsw_read32(V9X_HSW_RCS_ACTHD);
    v9x_hsw_hang_key("RcsActhd", acthd);
    v9x_hsw_hang_reg("RcsIpeir", V9X_HSW_RCS_IPEIR);
    v9x_hsw_hang_reg("RcsIpehr", V9X_HSW_RCS_IPEHR);
    v9x_hsw_hang_reg("RcsInstdone", V9X_HSW_RCS_INSTDONE);
    v9x_hsw_hang_reg("RcsBbaddr", V9X_HSW_RCS_BBADDR);
    v9x_hsw_hang_reg("RcsEir", V9X_HSW_RCS_EIR);
    v9x_hsw_hang_reg("RcsMiMode", V9X_HSW_RCS_MI_MODE);
    v9x_hsw_hang_reg("RcsFault", V9X_HSW_RCS_FAULT);

    /* A second ACTHD and the render sequence after a fixed spin: moved
     * means slow, the same means stopped. */
    first = acthd;
    for (spins = 0ul; spins < V9X_HSW_HANG_SPINS; ++spins) {
        (void)status[V9X_INTEL_HSW_STATUS_RCS_DONE];
    }
    v9x_hsw_hang_reg("RcsActhdLater", V9X_HSW_RCS_ACTHD);
    v9x_hsw_hang_key("RcsDoneLater", status[V9X_INTEL_HSW_STATUS_RCS_DONE]);

    /* Memory before more registers: the reserve is read through the
     * aperture, which answered (the status page did) where the second
     * capture stopped at the blitter's HEAD. The stuck sequence's slot:
     * its batch up to just past ACTHD, its targets' surface states and its
     * textures' surface states and binding tables. */
    if (v9x_intel_hsw_pipe_slot(status[V9X_INTEL_HSW_STATUS_RCS_DONE] + 1ul,
                                &v9x_hsw_hang_slot) == V9X_STATUS_OK) {
        const struct v9x_hsw_pipe_slot *slot = &v9x_hsw_hang_slot;
        DWORD batch_gfx = v9x_hal->engine.reserve_offset + slot->batch_off;
        DWORD batch_words = V9X_HSW_PIPE_BATCH_BYTES / 4ul;

        acthd = first & ~3ul;
        if (acthd >= batch_gfx &&
            acthd < batch_gfx + V9X_HSW_PIPE_BATCH_BYTES) {
            batch_words = (acthd - batch_gfx) / 4ul + V9X_HSW_HANG_AFTER;
            if (batch_words > V9X_HSW_PIPE_BATCH_BYTES / 4ul) {
                batch_words = V9X_HSW_PIPE_BATCH_BYTES / 4ul;
            }
        }
        v9x_hsw_hang_key("SlotIndex", slot->index);
        v9x_hsw_hang_key("SlotState", slot->state_off);
        v9x_hsw_hang_key("SlotBatch", slot->batch_off);
        v9x_hsw_hang_block("B", slot->batch_off, batch_words);
        v9x_hsw_hang_block("S", slot->state_off, V9X_HSW_HANG_RT_WORDS);
        v9x_hsw_hang_block("S",
                           slot->state_off + V9X_HSW_SHADE_TEX_SURFACE(0),
                           V9X_HSW_HANG_TEX_WORDS);
    }

    v9x_hsw_hang_reg("ScInstdone", V9X_HSW_SC_INSTDONE);
    v9x_hsw_hang_reg("RowInstdone", V9X_HSW_ROW_INSTDONE);
    v9x_hsw_hang_reg("ErrorGen6", V9X_HSW_ERROR_GEN6);
    /* The blitter last: the second capture stopped at this first read. */
    v9x_hsw_hang_reg("BcsHead", V9X_INTEL_HSW_BCS_HEAD);
    v9x_hsw_hang_reg("BcsTail", V9X_INTEL_HSW_BCS_TAIL);
    v9x_hsw_hang_reg("BcsActhd", V9X_HSW_BCS_ACTHD);
    v9x_hsw_hang_reg("BcsIpehr", V9X_HSW_BCS_IPEHR);
    v9x_hsw_hang_reg("BcsInstdone", V9X_HSW_BCS_INSTDONE);
    v9x_hsw_hang_reg("BcsFault", V9X_HSW_BCS_FAULT);
    v9x_hsw_hang_key("Finished", GetTickCount());
}

/* The head a stuck wait is traced with: the render ring's when it is the
 * one still busy, so a capture names the engine that did not finish. */
static DWORD v9x_hsw_busy_head(void)
{
    if (!v9x_hsw_render_idle_now()) {
        return v9x_hsw_read32(V9X_INTEL_HSW_RCS_HEAD);
    }
    return v9x_hsw_read32(V9X_INTEL_HSW_BCS_HEAD);
}

static int v9x_hsw_wait_idle(int wait)
{
    DWORD spins;

    if (!v9x_hsw_validate()) {
        return 0;
    }
    /* Draws still gathering in a shared batch are submitted first. */
    v9x_d3d_hsw_close_open();
    if (!(wait && v9x_fault_injected())) {
        if (v9x_hsw_idle_now()) {
            /* A queued present is the engines' work too (hsw_scanout.c). */
            v9x_hsw_present_flush();
            return v9x_hsw_idle_now();
        }
        if (!wait) {
            return 0;
        }
        for (spins = 0ul; spins < V9X_HSW_WAIT_SPINS; ++spins) {
            if (v9x_hsw_idle_now()) {
                v9x_hsw_present_flush();
                return 1;
            }
            V9X_POLL_BACKOFF();
        }
        if (v9x_hal->engine.idle_timeouts++ == 0ul) {
            v9x_trace_flush_fault(V9X_HSW_FAULT_TAG, v9x_hsw_busy_head());
            v9x_hsw_trace_hang();
        }
        v9x_hal->engine.flags &= ~V9X_DD_ENGINE_VALID;
        return 0;
    }
    ++v9x_hal->engine.idle_timeouts;
    v9x_trace_flush_fault(V9X_HSW_FAULT_TAG, v9x_hsw_busy_head());
    return 0;
}

/*
 * Append count dwords (even) and the sequence store, then move TAIL. Called
 * idle, so HEAD equals TAIL: if the rest of the ring is too short, it is
 * filled with MI_NOOP (0) and the commands start at 0, and the blitter
 * walks the no-ops and wraps to them.
 */
static void v9x_hsw_submit(const v9x_u32 *dw, DWORD count)
{
    volatile DWORD *ring = v9x_hsw_ring();
    volatile DWORD *status = v9x_hsw_status();
    v9x_u32 store[V9X_HSW_STORE_DWORDS];
    struct v9x_hsw_batch batch;
    DWORD tail;
    DWORD total;
    DWORD index;
    DWORD sequence;

    /*
     * The sequence is stored by MI_FLUSH_DW's post-sync write, not by
     * MI_STORE_DATA_IMM: only the flush waits for the blit's writes to
     * reach memory before the store lands. With the plain store the status
     * pair agreed while a 32 bpp copy was still writing, so the render
     * engine drew under its tail and GDI read the frame before (the HD 4600,
     * 2026-10-21, docs\issues\2026-10-21-haswell-gl-present-at-32-bpp-
     * half-width.md). The status page's first dword is qword aligned.
     */
    sequence = status[1] + 1ul;
    v9x_intel_hsw_batch_init(&batch, store, V9X_HSW_STORE_DWORDS);
    v9x_intel_hsw_mi_flush_dw_store(&batch,
                                    v9x_hal->engine.reserve_offset +
                                        V9X_INTEL_HSW_RING_BYTES,
                                    sequence);

    total = (count + V9X_HSW_STORE_DWORDS) * 4ul;
    tail = v9x_hsw_read32(V9X_INTEL_HSW_BCS_TAIL) & V9X_INTEL_HSW_TAIL_MASK;
    if (tail + total > v9x_hal->engine.ring_bytes) {
        for (index = tail / 4ul; index < v9x_hal->engine.ring_bytes / 4ul;
             ++index) {
            ring[index] = 0ul;
        }
        tail = 0ul;
    }
    for (index = 0ul; index < count; ++index) {
        ring[tail / 4ul + index] = dw[index];
    }
    for (index = 0ul; index < V9X_HSW_STORE_DWORDS; ++index) {
        ring[tail / 4ul + count + index] = store[index];
    }
    status[1] = sequence;
    v9x_hsw_bcs_last = sequence;
    v9x_hsw_bcs_pending = 1;
    tail += total;
    if (tail >= v9x_hal->engine.ring_bytes) {
        tail = 0ul;
    }
    /* The ring words and the surfaces out of any write-combining buffers
     * before TAIL tells the blitter to read them (d3d_i9xx.c, same rule). */
    v9x_wc_drain();
    v9x_hsw_write32(V9X_INTEL_HSW_BCS_TAIL, tail);
    (void)v9x_hsw_read32(V9X_INTEL_HSW_BCS_TAIL);
    v9x_present_note_submission();
}

static DWORD v9x_hsw_address(DWORD offset)
{
    return (v9x_hal->fb.physical_base & V9X_HSW_APERTURE_MASK) + offset;
}

static int v9x_hsw_depth_ok(DWORD bytes_per_pixel)
{
    return bytes_per_pixel == 1ul || bytes_per_pixel == 2ul ||
           bytes_per_pixel == 4ul;
}

static int v9x_hsw_fill(V9X_DDHAL_BLTDATA *data, DWORD offset,
                        DWORD bytes_per_pixel, int wait)
{
    v9x_u32 dw[V9X_HSW_SUBMIT_MAX];
    struct v9x_hsw_batch batch;
    DWORD color;

    /* A Z buffer is Y-tiled: the blitter's linear rectangle is not its
     * pixels, so the render engine draws the fill (Phase F2b). */
    if (data != 0 && data->lpDDDestSurface != 0 &&
        (data->lpDDDestSurface->ddsCaps & V9X_DDSCAPS_ZBUFFER) != 0ul) {
        /* D16, or a 32-bit D24_UNORM_X8; the fill takes the value's low
         * 16 or 24 bits by the surface's cell (v9x_d3d_hsw_fill_z). */
        if (!v9x_hsw_validate() ||
            (bytes_per_pixel != 2ul && bytes_per_pixel != 4ul)) {
            return V9X_BLT_DECLINED;
        }
        return v9x_d3d_hsw_depth_fill(data->lpDDDestSurface, data->rDest,
                                      data->bltFX.dwFillColor, 0ul, wait);
    }
    if (!v9x_hsw_validate() || data == 0 || data->lpDDDestSurface == 0 ||
        data->lpDDDestSurface->lpGbl == 0 ||
        !v9x_hsw_depth_ok(bytes_per_pixel) ||
        data->lpDDDestSurface->lpGbl->lPitch <= 0l ||
        (DWORD)data->lpDDDestSurface->lpGbl->lPitch > V9X_HSW_PITCH_MAX ||
        data->rDest[0] < 0l || data->rDest[1] < 0l ||
        data->rDest[2] <= data->rDest[0] ||
        data->rDest[3] <= data->rDest[1] ||
        (DWORD)data->rDest[2] > V9X_HSW_COORD_MAX ||
        (DWORD)data->rDest[3] > V9X_HSW_COORD_MAX) {
        return V9X_BLT_DECLINED;
    }
    color = data->bltFX.dwFillColor;
    if (bytes_per_pixel == 1ul) {
        color &= 0xfful;
    } else if (bytes_per_pixel == 2ul) {
        color &= 0xfffful;
    }
    /* A target whose tiled copy holds its pixels (d3d_hsw.c) is filled
     * there: the Direct3D clear at the start of every frame. */
    {
        DWORD fill_offset = offset;
        DWORD fill_pitch = (DWORD)data->lpDDDestSurface->lpGbl->lPitch;
        int tiled = v9x_d3d_hsw_shadow_fill(
            offset, (const V9X_DD_SURFACE_LCL *)data->lpDDDestSurface,
            &fill_offset, &fill_pitch);

        v9x_intel_hsw_batch_init(&batch, dw, V9X_HSW_SUBMIT_MAX -
                                 V9X_HSW_STORE_DWORDS);
        if (v9x_intel_hsw_xy_color_blt(&batch, (v9x_u8)bytes_per_pixel,
                (v9x_u16)(tiled ? fill_pitch / 4ul : fill_pitch),
                (v9x_u16)data->rDest[0], (v9x_u16)data->rDest[1],
                (v9x_u16)data->rDest[2], (v9x_u16)data->rDest[3],
                v9x_hsw_address(fill_offset), color) != V9X_STATUS_OK) {
            return V9X_BLT_DECLINED;
        }
        if (tiled) {
            dw[0] |= V9X_HSW_BLT_DST_TILED;
        }
        if (!v9x_hsw_wait_idle(wait)) {
            return V9X_BLT_BUSY;
        }
        v9x_hsw_submit(dw, batch.used);
        if (tiled) {
            v9x_d3d_hsw_shadow_filled(offset);
        }
    }
    return V9X_BLT_DONE;
}

/* Rectangles of one surface that share any pixel; the blitter's direction
 * on overlap is not measured, so those copies stay on the CPU, as Gen3's
 * builder refuses them. */
static int v9x_hsw_overlaps(V9X_DDHAL_BLTDATA *data, DWORD source_offset,
                            DWORD destination_offset)
{
    LONG width;
    LONG height;
    LONG dx;
    LONG dy;

    if (source_offset != destination_offset) {
        return 0;
    }
    width = data->rSrc[2] - data->rSrc[0];
    height = data->rSrc[3] - data->rSrc[1];
    dx = data->rDest[0] - data->rSrc[0];
    dy = data->rDest[1] - data->rSrc[1];
    return dx < width && -dx < width && dy < height && -dy < height;
}

static int v9x_hsw_copy(V9X_DDHAL_BLTDATA *data, DWORD source_offset,
                        DWORD destination_offset, DWORD bytes_per_pixel,
                        int wait)
{
    v9x_u32 dw[V9X_HSW_SUBMIT_MAX];
    struct v9x_hsw_batch batch;
    LONG width;
    LONG height;

    if (!v9x_hsw_validate() || data == 0 ||
        data->lpDDSrcSurface == 0 || data->lpDDSrcSurface->lpGbl == 0 ||
        data->lpDDDestSurface == 0 || data->lpDDDestSurface->lpGbl == 0 ||
        !v9x_hsw_depth_ok(bytes_per_pixel) ||
        data->lpDDSrcSurface->lpGbl->lPitch <= 0l ||
        data->lpDDDestSurface->lpGbl->lPitch <= 0l ||
        (DWORD)data->lpDDSrcSurface->lpGbl->lPitch > V9X_HSW_PITCH_MAX ||
        (DWORD)data->lpDDDestSurface->lpGbl->lPitch > V9X_HSW_PITCH_MAX ||
        data->rSrc[2] <= data->rSrc[0] || data->rSrc[3] <= data->rSrc[1] ||
        data->rSrc[0] < 0l || data->rSrc[1] < 0l ||
        data->rDest[0] < 0l || data->rDest[1] < 0l) {
        return V9X_BLT_DECLINED;
    }
    width = data->rSrc[2] - data->rSrc[0];
    height = data->rSrc[3] - data->rSrc[1];
    if ((DWORD)(data->rDest[0] + width) > V9X_HSW_COORD_MAX ||
        (DWORD)(data->rDest[1] + height) > V9X_HSW_COORD_MAX ||
        (DWORD)data->rSrc[2] > V9X_HSW_COORD_MAX ||
        (DWORD)data->rSrc[3] > V9X_HSW_COORD_MAX ||
        v9x_hsw_overlaps(data, source_offset, destination_offset)) {
        return V9X_BLT_DECLINED;
    }
    v9x_intel_hsw_batch_init(&batch, dw, V9X_HSW_SUBMIT_MAX -
                             V9X_HSW_STORE_DWORDS);
    if (v9x_intel_hsw_xy_src_copy_blt(&batch, (v9x_u8)bytes_per_pixel,
            (v9x_u16)data->lpDDDestSurface->lpGbl->lPitch,
            (v9x_u16)data->rDest[0], (v9x_u16)data->rDest[1],
            (v9x_u16)(data->rDest[0] + width),
            (v9x_u16)(data->rDest[1] + height),
            v9x_hsw_address(destination_offset),
            (v9x_u16)data->lpDDSrcSurface->lpGbl->lPitch,
            (v9x_u16)data->rSrc[0], (v9x_u16)data->rSrc[1],
            v9x_hsw_address(source_offset)) != V9X_STATUS_OK) {
        return V9X_BLT_DECLINED;
    }
    if (!v9x_hsw_wait_idle(wait)) {
        return V9X_BLT_BUSY;
    }
    v9x_hsw_submit(dw, batch.used);
    return V9X_BLT_DONE;
}

/*
 * The vsync-off copy-present (hsw_scanout.c): the whole visible frame at
 * source_offset copied to destination_offset at the display's pitch, on the
 * blitter. It writes rows top to bottom far faster than the plane scans
 * them, so the frame on the panel tears once, where the copy passes the
 * beam. 1 when the blitter took it. EXTERNAL for the scanout module, as the
 * Gen3 ring submit is for i9xx_scanout.c.
 */
static int v9x_hsw_present_copy_w(DWORD source_offset,
                                  DWORD destination_offset, int render_too)
{
    v9x_u32 dw[V9X_HSW_SUBMIT_MAX];
    struct v9x_hsw_batch batch;
    DWORD bytes_per_pixel = v9x_hal->fb.bits_per_pixel / 8ul;

    if (!v9x_hsw_validate() || !v9x_hsw_depth_ok(bytes_per_pixel) ||
        v9x_hal->fb.pitch == 0ul || v9x_hal->fb.pitch > V9X_HSW_PITCH_MAX ||
        v9x_hal->fb.width == 0ul || v9x_hal->fb.width > V9X_HSW_COORD_MAX ||
        v9x_hal->fb.height == 0ul ||
        v9x_hal->fb.height > V9X_HSW_COORD_MAX) {
        return 0;
    }
    v9x_intel_hsw_batch_init(&batch, dw, V9X_HSW_SUBMIT_MAX -
                             V9X_HSW_STORE_DWORDS);
    if (v9x_intel_hsw_xy_src_copy_blt(&batch, (v9x_u8)bytes_per_pixel,
            (v9x_u16)v9x_hal->fb.pitch, 0u, 0u,
            (v9x_u16)v9x_hal->fb.width, (v9x_u16)v9x_hal->fb.height,
            v9x_hsw_address(destination_offset),
            (v9x_u16)v9x_hal->fb.pitch, 0u, 0u,
            v9x_hsw_address(source_offset)) != V9X_STATUS_OK) {
        return 0;
    }
    if (render_too ? !v9x_hsw_wait_idle(1) : !v9x_hsw_blitter_wait()) {
        return 0;
    }
    v9x_hsw_submit(dw, batch.used);
    if (!render_too) {
        v9x_hsw_present_sequence = v9x_hsw_status()[1];
    }
    return 1;
}

int v9x_hsw_present_copy(DWORD source_offset, DWORD destination_offset)
{
    return v9x_hsw_present_copy_w(source_offset, destination_offset, 1);
}

int v9x_hsw_present_copy_after(DWORD source_offset, DWORD destination_offset)
{
    return v9x_hsw_present_copy_w(source_offset, destination_offset, 0);
}

/*
 * Haswell's tiled render targets (d3d_hsw.c, the target shadows): a whole
 * surface copied between its linear rows and an X-tiled copy, on the
 * blitter, which reads and writes X tiles itself (XY_SRC_COPY_BLT DW0
 * 15 source tiled, 11 destination tiled, a tiled pitch in dwords, Vol 2b).
 * Waits for both rings first, as every blit does, and with wait_after for
 * the copy too: a caller about to draw it or hand it to the CPU. 1 when
 * copied.
 */

static int v9x_hsw_tiled_copy_w(DWORD source_offset, DWORD source_pitch,
                                int source_tiled, DWORD destination_offset,
                                DWORD destination_pitch,
                                int destination_tiled, DWORD width,
                                DWORD height, DWORD bytes_per_pixel,
                                int wait_after, int render_too)
{
    v9x_u32 dw[V9X_HSW_SUBMIT_MAX];
    struct v9x_hsw_batch batch;
    DWORD source_field = source_tiled ? source_pitch / 4ul : source_pitch;
    DWORD destination_field = destination_tiled ? destination_pitch / 4ul
                                                : destination_pitch;

    if (!v9x_hsw_validate() || !v9x_hsw_depth_ok(bytes_per_pixel) ||
        width == 0ul || height == 0ul || width > V9X_HSW_COORD_MAX ||
        height > V9X_HSW_COORD_MAX || source_field == 0ul ||
        destination_field == 0ul || source_field > V9X_HSW_PITCH_MAX ||
        destination_field > V9X_HSW_PITCH_MAX) {
        return 0;
    }
    v9x_intel_hsw_batch_init(&batch, dw, V9X_HSW_SUBMIT_MAX -
                             V9X_HSW_STORE_DWORDS);
    if (v9x_intel_hsw_xy_src_copy_blt(&batch, (v9x_u8)bytes_per_pixel,
            (v9x_u16)destination_field, 0u, 0u, (v9x_u16)width,
            (v9x_u16)height, v9x_hsw_address(destination_offset),
            (v9x_u16)source_field, 0u, 0u,
            v9x_hsw_address(source_offset)) != V9X_STATUS_OK) {
        return 0;
    }
    if (source_tiled) {
        dw[0] |= V9X_HSW_BLT_SRC_TILED;
    }
    if (destination_tiled) {
        dw[0] |= V9X_HSW_BLT_DST_TILED;
    }
    if (render_too ? !v9x_hsw_wait_idle(1) : !v9x_hsw_blitter_wait()) {
        return 0;
    }
    v9x_hsw_submit(dw, batch.used);
    if (!render_too) {
        v9x_hsw_present_sequence = v9x_hsw_status()[1];
    }
    return wait_after ? v9x_hsw_wait_idle(1) : 1;
}

int v9x_hsw_blitter_settle(void)
{
    return v9x_hsw_blitter_wait();
}

int v9x_hsw_tiled_copy(DWORD source_offset, DWORD source_pitch,
                       int source_tiled, DWORD destination_offset,
                       DWORD destination_pitch, int destination_tiled,
                       DWORD width, DWORD height, DWORD bytes_per_pixel,
                       int wait_after)
{
    return v9x_hsw_tiled_copy_w(source_offset, source_pitch, source_tiled,
                                destination_offset, destination_pitch,
                                destination_tiled, width, height,
                                bytes_per_pixel, wait_after, 1);
}

/* A present from a shadow whose frame is drawn: waits for the blitter
 * only, so the draws queued after the frame run on (hsw_scanout.c). */
int v9x_hsw_tiled_present_after(DWORD source_offset, DWORD source_pitch,
                                DWORD destination_offset,
                                DWORD destination_pitch, DWORD width,
                                DWORD height, DWORD bytes_per_pixel)
{
    return v9x_hsw_tiled_copy_w(source_offset, source_pitch, 1,
                                destination_offset, destination_pitch, 0,
                                width, height, bytes_per_pixel, 0, 0);
}

/* CANBLT is the non-blocking idle poll, as on the 3dfx and the SiS. */
static int v9x_hsw_can_blt(void)
{
    return v9x_hsw_wait_idle(0);
}

/* A D24S8's depth or stencil alone (H5f4): the render engine's fill with
 * the mask, as the Oland's is. Nothing else is masked here. */
static int v9x_hsw_fill_masked(V9X_DDHAL_BLTDATA *data, DWORD offset,
                               DWORD mask, int wait)
{
    (void)offset;
    if (!v9x_hsw_validate() || data == 0 || data->lpDDDestSurface == 0 ||
        (data->lpDDDestSurface->ddsCaps & V9X_DDSCAPS_ZBUFFER) == 0ul) {
        return V9X_BLT_DECLINED;
    }
    return v9x_d3d_hsw_depth_fill(data->lpDDDestSurface, data->rDest,
                                  data->bltFX.dwFillColor, mask, wait);
}

const V9X_ENGINE32_OPS v9x_engine32_hsw = {
    v9x_hsw_ready,
    v9x_hsw_validate,
    v9x_hsw_validated,
    v9x_hsw_can_blt,
    v9x_hsw_wait_idle,
    v9x_hsw_fill,
    v9x_hsw_copy,
    0ul,                    /* surface_align */
    v9x_hsw_fill_masked     /* fill_masked: H5f4's D24S8 */
};
