/*
 * AMD Cezanne SDMA engine for V9XHAL.DLL: DirectDraw solid fill and screen
 * copy (V9X_DD_ENGINE_TYPE_ATI_SOC15), Phase 3 of
 * docs\plans\ati-cezanne-engine-integration.md.
 *
 * Every engine on this chip runs AMD microcode, and only the PSP can load
 * it: the direct ports read FFFFFFFFh and ignore writes
 * (docs\decisions\2026-12-06-cezanne-register-probe.md). So, once a
 * Windows session, before SDMA0 is first started, this module does what
 * the probe V9XRNPS did on M-VEYK4N (docs\decisions\2026-12-06-cezanne-
 * psp-ring.md):
 *
 *   - the PSP's kernel-mode ring, created without Linux's IH reroute
 *     (boot 60);
 *   - SETUP_TMR, 4 MiB at carve-out 64 MiB, and LOAD_IP_FW for all ten
 *     images in psp_load_non_psp_fw's order, from the compiled-in
 *     green_sardine files (boots 63, 64; soc15\psp12.c cuts them);
 *   - the ring destroyed, as the probe left the PSP;
 *   - the SMU's DisableGfxOff and PowerUpSdma on the driver mailbox; SDMA0
 *     never read its ring without PowerUpSdma (boot 62).
 *
 * The outcome goes in the shared block's engine_firmware word, which the
 * 16-bit side zeroes once a session, so a HAL unloaded and loaded again
 * does not load twice; a failure is not retried. Each attempt is recorded
 * in V9XS15FW.TXT.
 *
 * Then, once per mode, as Carrizo's engine (eng_vi.c): SDMA0 halted,
 * sdma_v4_0's golden settings, the ring started as the probe's boot-62
 * run did, and a fence run through it; the engine is claimed only if the
 * fence lands. Fill and copy are Evergreen's plans as SDMA 4.1 packets
 * (soc15\sdma41.c). The 32 KiB ring, the read-pointer writeback and the
 * fence dword sit in the 4 MiB window the mini-VDD maps at BAR0 + 240 MiB
 * (V9XMINI_FN_SOC15_MAP), beside the PSP's ring and the firmware staging
 * area. The probe used carve-out 72-76 MiB for those; the PSP has not
 * yet been given buffers at this window, so the first run is also that
 * measurement.
 *
 * Unlike Carrizo's engine, every wait reads the fence with HDP's read
 * cache invalidated first, as the probe did (hdp_v4_0); Carrizo's reads
 * worked without it, Cezanne's are unmeasured without it.
 *
 * Not yet run on the machine. No flip, no 3D: the 16-bit hook claims
 * fill and copy only.
 */
#include "ddhal_internal.h"
#include "velocity9x/diagpaths.h"
#include "velocity9x/stallwait.h"
#include "velocity9x/eg_dma.h"
#include "velocity9x/vi_sdma.h"
#include "velocity9x/sdma41.h"
#include "velocity9x/psp12.h"
#include "velocity9x/cezanne_microcode.h"
#include "velocity9x/gfx9_cp.h"
#include "velocity9x/gfxhub9.h"
#include "velocity9x/gfx9_zorder.h"
#include "velocity9x/vi_3d.h"
#include "velocity9x/vi_shader.h"
#include "velocity9x/si_shader.h"
#include "velocity9x/vi_ps20.h"
#include "velocity9x/shader9.h"

/* The register window the mini-VDD maps (V9XMINI_FN_SOC15_MAP). */
#define V9X_S15_MMIO_BYTES          0x00080000ul

/* NBIO's RCC_CONFIG_MEMSIZE in MiB, the mini-VDD's identity check too. */
#define V9X_S15_CONFIG_MEMSIZE      0x0000378cul
#define V9X_S15_MEMSIZE_MIN_MIB     256ul
#define V9X_S15_MEMSIZE_MAX_MIB     16384ul

/* MMHUB's MC_VM_FB_LOCATION_BASE and MC_VM_FB_OFFSET (16 MiB units), as
 * the probe read them: F400h and 7F0h on M-VEYK4N. */
#define V9X_S15_FB_LOCATION_BASE    0x0006a0b0ul
#define V9X_S15_FB_OFFSET           0x0006a05cul

/* HDP (hdp_v4_0): the write flush through NBIO's remap register, whose
 * read-back makes it take, and the read-cache invalidate. */
#define V9X_S15_HDP_FLUSH           0x0000385cul
#define V9X_S15_HDP_INVALIDATE      0x00003fc4ul

/* The SMU's driver mailbox (renoir_ppt.c: C2PMSG_66 message, 82
 * parameter, 90 response); response 1 is OK. */
#define V9X_S15_SMU_MESSAGE         0x00058a08ul
#define V9X_S15_SMU_PARAMETER       0x00058a48ul
#define V9X_S15_SMU_RESPONSE        0x00058a68ul
#define V9X_S15_SMU_OK              1ul
#define V9X_S15_SMU_DISABLE_GFXOFF  0x08ul
#define V9X_S15_SMU_POWER_UP_SDMA   0x0eul

/* SDMA0 (sdma0_4_0_offset.h indices in SDMA0_BASE segment 1260h, times
 * four). */
#define V9X_S15_SDMA0_CNTL          0x000049f0ul
#define V9X_S15_SDMA0_SEM_WAIT_FAIL 0x00004a04ul
#define V9X_S15_SDMA0_STATUS_REG    0x00004a14ul
#define V9X_S15_SDMA0_F32_CNTL      0x00004a28ul
#define V9X_S15_SDMA0_RB_CNTL       0x00004b80ul
#define V9X_S15_SDMA0_RB_BASE       0x00004b84ul
#define V9X_S15_SDMA0_RB_BASE_HI    0x00004b88ul
#define V9X_S15_SDMA0_RB_RPTR       0x00004b8cul
#define V9X_S15_SDMA0_RB_RPTR_HI    0x00004b90ul
#define V9X_S15_SDMA0_RB_WPTR       0x00004b94ul
#define V9X_S15_SDMA0_RB_WPTR_HI    0x00004b98ul
#define V9X_S15_SDMA0_WPTR_POLL     0x00004b9cul
#define V9X_S15_SDMA0_RPTR_ADDR_HI  0x00004ba0ul
#define V9X_S15_SDMA0_RPTR_ADDR_LO  0x00004ba4ul
#define V9X_S15_SDMA0_IB_CNTL       0x00004ba8ul
#define V9X_S15_SDMA0_DOORBELL      0x00004bc8ul
#define V9X_S15_SDMA0_MINOR_PTR     0x00004c54ul

/* Fields (sdma0_4_0_sh_mask.h). */
#define V9X_S15_RB_ENABLE           0x00000001ul
#define V9X_S15_RB_SIZE_SHIFT       1
#define V9X_S15_RB_SIZE_MASK        0x0000003eul
#define V9X_S15_RPTR_WRITEBACK      0x00001000ul
#define V9X_S15_IB_ENABLE           0x00000001ul
#define V9X_S15_UTC_L1_ENABLE       0x00000002ul
#define V9X_S15_F32_HALT            0x00000001ul
#define V9X_S15_DOORBELL_ENABLE     0x10000000ul
#define V9X_S15_POLL_ENABLE         0x00000001ul

/* The window (carve-out offset 240 MiB): the PSP's ring, command and
 * fence buffers; SDMA0's ring, writeback and fence (vi_sdma.h's offsets
 * from the ring); the staging area for one image. */
#define V9X_S15_WINDOW_OFFSET       V9X_VI_RING_WINDOW_OFFSET
#define V9X_S15_WINDOW_BYTES        V9X_VI_RING_WINDOW_BYTES
#define V9X_S15_PSP_RING_AT         0x00000000ul
#define V9X_S15_PSP_CMD_AT          0x00001000ul
#define V9X_S15_PSP_FENCE_AT        0x00002000ul
#define V9X_S15_PSP_BUFFER_BYTES    0x00003000ul
#define V9X_S15_SDMA_AT             0x00010000ul
#define V9X_S15_STAGE_AT            0x00100000ul
#define V9X_S15_STAGE_BYTES         0x00100000ul

/* The CP's ring test (Phase 4): the GFXHUB's zeroed page (page table,
 * default and fault page, as the probe used one page for all three), the
 * 8 KiB ring with its read-pointer writeback and write-pointer poll slots
 * after it, and the copy of the clear-state stream the RLC's CSIB names. */
#define V9X_S15_HUB_PAGE_AT         0x00004000ul
#define V9X_S15_CP_RING_AT          0x00020000ul
#define V9X_S15_CP_RPTR_AT          (V9X_S15_CP_RING_AT + 0x2000ul)
#define V9X_S15_CP_WPTR_AT          (V9X_S15_CP_RING_AT + 0x2008ul)
#define V9X_S15_CP_AREA_BYTES       0x00003000ul
#define V9X_S15_CP_CSB_AT           0x00030000ul

/* The first draw (Phase 2 of docs\plans\ati-cezanne-gfx9-3d.md): the
 * solid shaders, the fence, and a 64x16 32 bpp target, 256 bytes a row,
 * whose untouched pixels keep V9X_S15_DRAW_FILL. */
#define V9X_S15_DRAW_VS_AT          0x00040000ul
#define V9X_S15_DRAW_PS_AT          0x00040100ul
#define V9X_S15_DRAW_FENCE_AT       0x00040200ul
#define V9X_S15_DRAW_TARGET_AT      0x00041000ul
#define V9X_S15_DRAW_WIDTH          64ul
#define V9X_S15_DRAW_HEIGHT         16ul
#define V9X_S15_DRAW_FILL           0x5a5a5a5aul
#define V9X_S15_DRAW_FENCE_VALUE    0x0d1a0001ul
#define V9X_S15_FLOAT_ONE           0x3f800000ul

/* Phase 3's first step, after the rectangle: Carrizo's /gouraud check
 * (tools\diag\carrizo_3d_win32.c). Two triangles of Direct3D TL vertices
 * over a second 64x16 target, D3DCOLOR FF008040h on the left edge and
 * FFFF8040h on the right; every pixel's red within 2 of the ramp at its
 * centre, green 80h, blue 40h, alpha FFh. */
#define V9X_S15_GOURAUD_VERTEX_AT   0x00048000ul
#define V9X_S15_GOURAUD_VS_AT       0x00048100ul
#define V9X_S15_GOURAUD_PS_AT       0x00048200ul
#define V9X_S15_GOURAUD_FENCE_AT    0x00048300ul
#define V9X_S15_GOURAUD_TARGET_AT   0x00049000ul
#define V9X_S15_GOURAUD_LEFT        0xff008040ul
#define V9X_S15_GOURAUD_RIGHT       0xffff8040ul
#define V9X_S15_GOURAUD_FENCE_VALUE 0x0d1a0002ul
/* Phase 3's second step, after Gouraud: Carrizo's /texture check. A 64x16
 * A8R8G8B8 texture, linear (GFX9 SW_LINEAR, tile index 0), texel n =
 * seed + n x 9E3779B9h, mapped 1:1 onto a third 64x16 target with point
 * sampling, (u, v) (0, 0) to (1, 1) corner to corner; every pixel the
 * texel under it, exact. */
#define V9X_S15_TEXTURE_VERTEX_AT   0x0004a000ul
#define V9X_S15_TEXTURE_VS_AT       0x0004a100ul
#define V9X_S15_TEXTURE_PS_AT       0x0004a200ul
#define V9X_S15_TEXTURE_FENCE_AT    0x0004a300ul
#define V9X_S15_TEXTURE_TARGET_AT   0x0004b000ul
#define V9X_S15_TEXTURE_AT          0x0004c000ul
#define V9X_S15_TEXTURE_SEED        0x7e57ab1eul
#define V9X_S15_TEXTURE_STEP        0x9e3779b9ul
#define V9X_S15_TEXTURE_WHITE       0xfffffffful
#define V9X_S15_TEXTURE_FENCE_VALUE 0x0d1a0003ul
/* Phase 3's third step, after texture: depth in GFX9's SW_4KB_Z
 * (v9x_s15_draw_depth says what is drawn and checked). A linear depth
 * buffer was measured first and the DB aliases its rows (boots 201-202).
 * Z16, then Z24 in 32-bit cells. */
#define V9X_S15_DEPTH_VERTEX_AT     0x0004d000ul
#define V9X_S15_DEPTH_VS_AT         0x0004d400ul
#define V9X_S15_DEPTH_PS_AT         0x0004d500ul
#define V9X_S15_DEPTH_FENCE_AT      0x0004d600ul
#define V9X_S15_DEPTH_TARGET_AT     0x0004e000ul
#define V9X_S15_DEPTH_AT            0x0004f000ul
/* The span cleared before the draw and checked after it: 16 KiB, more
 * than either surface, so a write past the surface shows. */
#define V9X_S15_DEPTH_MAP_DWORDS    4096ul
/* The slope's numerator at z 0.5 (n/256), and how far a sample may sit
 * from the exact plane: two Z16 steps, 256 Z24 steps (about 2^-16). */
#define V9X_S15_SLOPE_HALF          128ul
#define V9X_S15_Z16_TOLERANCE       2ul
#define V9X_S15_Z24_TOLERANCE       256ul
#define V9X_S15_DEPTH_CLEAR         0xfffffffful
#define V9X_S15_DEPTH_RED           0xffff0000ul
#define V9X_S15_DEPTH_BLUE          0xff0000fful
#define V9X_S15_FLOAT_HALF          0x3f000000ul
#define V9X_S15_Z16_HALF            0x8000ul
#define V9X_S15_Z24_HALF            0x00800000ul
#define V9X_S15_Z24_MASK            0x00fffffful
#define V9X_S15_DEPTH_FENCE_Z16     0x0d1a0004ul
#define V9X_S15_DEPTH_FENCE_Z24     0x0d1a0005ul
#define V9X_S15_FLOAT_64            0x42800000ul
#define V9X_S15_FLOAT_16            0x41800000ul
#define V9X_S15_NEAR                2ul
/*
 * Phase 5b's isolation of the DDI 8/9 hang (docs\decisions\
 * 2026-12-19-cezanne-dx9-device-first-run.md: every draw through a built
 * pixel shader and the wide VS stopped the CP): three solid 64x16 draws
 * after the depth checks, each white whatever its channel order, each
 * stopping the chain at a fence that does not land. 1: si_shader.h's
 * GFX9 wide VS through a strided V# with vi_shader.c's colour PS. 2: the
 * FLAT TL VS with a vi_ps20.c program, mov oC0, v0. 3: the GFX9 wide9 VS
 * with that program, DDI 9's own pairing.
 */
#define V9X_S15_ISO_VERTEX_AT       0x00054000ul
#define V9X_S15_ISO_VS_AT           0x00054800ul
#define V9X_S15_ISO_PS_AT           0x00054a00ul
#define V9X_S15_ISO_PS_BYTES        0x00000c00ul
#define V9X_S15_ISO_FENCE_AT        0x00055700ul
#define V9X_S15_ISO_TARGET_AT       0x00056000ul
#define V9X_S15_ISO_TABLE_AT        0x00057000ul
#define V9X_S15_ISO_WHITE           0xfffffffful
#define V9X_S15_ISO_FENCE_BASE      0x0d1a0010ul
#define V9X_S15_ISO_PROGRAM_ROOM    8u
#define V9X_S15_DRAW_STREAM_DWORDS  512ul
#define V9X_S15_DR_LOG_PATH         V9X_DIAG_PATH("V9XS15DR.TXT")

/* The TMR in the carve-out, outside the heap and the window: right below
 * the window, the heap's ceiling (psp12.h). */
#define V9X_S15_TMR_OFFSET          V9X_PSP12_TMR_CARVEOUT_OFFSET

/* Bounded waits, as register or memory reads. The probe's slowest load
 * (the MEC) fenced in 13,759 polls, ring create and destroy in well under
 * a thousand; Linux's 20 ms settle after a ring command is C2PMSG_81
 * reads, about 1 us each over PCIe. */
#define V9X_S15_SETTLE_READS        20000ul
#define V9X_S15_PSP_POLLS           4000000ul
#define V9X_S15_FENCE_POLLS         2000000ul
#define V9X_S15_SMU_POLLS           4000000ul
#define V9X_S15_WAIT_SPINS          0x00200000ul
#define V9X_S15_QUICK_READS         16ul

/* BAR0 is 256 MiB aligned: a physical address's offset into it, which is
 * its offset into the carve-out (BAR0 maps its first 256 MiB). */
#define V9X_S15_BAR0_OFFSET_MASK    0x0ffffffful

/* Packets staged before they go into the ring at once. */
#define V9X_S15_STAGE_DWORDS        256ul

/* Fault-trace tag: "S15D". */
#define V9X_S15_FAULT_TAG           0x53313544ul

#define V9X_S15_FW_LOG_PATH         V9X_DIAG_PATH("V9XS15FW.TXT")
#define V9X_S15_DMA_LOG_PATH        V9X_DIAG_PATH("V9XS15DM.TXT")
#define V9X_S15_CP_LOG_PATH         V9X_DIAG_PATH("V9XS15CP.TXT")

/* sdma_v4_0's golden_settings_sdma_rv2 and _4 list as the probe applied
 * it (soc15_program_register_sequence: an all-ones mask writes the value,
 * else the masked bits are replaced): register, mask, value. */
#define V9X_S15_GOLDEN_COUNT        10u
static const DWORD v9x_s15_golden[V9X_S15_GOLDEN_COUNT][3] = {
    { 0x000049f4ul, 0xfe931f07ul, 0x02831f07ul },   /* CHICKEN_BITS */
    { 0x000049ecul, 0xfffffffful, 0x3f000100ul },   /* CLK_CTRL */
    { 0x000049f8ul, 0x0018773ful, 0x00000002ul },   /* GB_ADDR_CONFIG */
    { 0x000049fcul, 0x0018773ful, 0x00000002ul },   /* GB_ADDR_CONFIG_READ */
    { 0x00004b9cul, 0xfffffff7ul, 0x00403000ul },   /* GFX_RB_WPTR_POLL_CNTL */
    { 0x000049e8ul, 0x003fff07ul, 0x40000051ul },   /* POWER_CNTL */
    { 0x00004e9cul, 0xfffffff7ul, 0x00403000ul },   /* RLC0_RB_WPTR_POLL_CNTL */
    { 0x0000501cul, 0xfffffff7ul, 0x00403000ul },   /* RLC1_RB_WPTR_POLL_CNTL */
    { 0x00004aa0ul, 0x000003fful, 0x000003e0ul },   /* UTCL1_PAGE */
    { 0x00004a74ul, 0xfc000000ul, 0x03fbe1feul }    /* UTCL1_WATERMK */
};

/* One engine, so one set of statics: V9XHAL's statics are shared by every
 * process, which is what this needs. The write pointer is in dwords. */
static DWORD v9x_s15_wptr;
/* Dwords put since SDMA was last seen idle (V9X_EG_DMA_RING_FULL). SDMA 4's
 * pointers count laps, so it is not fooled by a whole one, but the driver
 * would write over rows not read yet. */
static DWORD v9x_s15_outstanding;
static DWORD v9x_s15_laps;
static DWORD v9x_s15_sequence;
static DWORD v9x_s15_gpu_high;
static DWORD v9x_s15_heap_low;
static DWORD v9x_s15_window_low;
static DWORD v9x_s15_psp_fence;
static int v9x_s15_dirty;

/* The graphics CP, left running after its ring test (Phase 1 of
 * docs\plans\ati-cezanne-gfx9-3d.md): its write pointer in dwords, counting
 * on past the ring's end, and the number of later scratch tests. */
static int v9x_s15_cp_running;
static DWORD v9x_s15_cp_wptr;
static DWORD v9x_s15_cp_checks;

static void v9x_s15_draw_test(void);
static void v9x_s15_draw_gouraud(HANDLE log);
static void v9x_s15_draw_texture(HANDLE log);
static int v9x_s15_draw_depth(HANDLE log, DWORD z24);
static void v9x_s15_draw_isolation(HANDLE log);

static int v9x_s15_ready(void)
{
    return v9x_hal != 0 &&
        (v9x_hal->fb.flags & V9X_DD_FB_VALID) != 0ul &&
        (v9x_hal->engine.flags & V9X_DD_ENGINE_VALID) != 0ul &&
        v9x_hal->engine.engine_type == V9X_DD_ENGINE_TYPE_ATI_SOC15 &&
        v9x_hal->engine.control_linear_base != 0ul &&
        v9x_hal->engine.mapped_aperture_bytes >= V9X_S15_MMIO_BYTES &&
        v9x_hal->engine.ring_linear_base != 0ul &&
        v9x_hal->engine.ring_bytes >= V9X_S15_WINDOW_BYTES &&
        (v9x_hal->engine_firmware & V9X_DD_FIRMWARE_FAILED) == 0ul;
}

static DWORD v9x_s15_read32(DWORD offset)
{
    return *(volatile DWORD *)(v9x_hal->engine.control_linear_base + offset);
}

static void v9x_s15_write32(DWORD offset, DWORD value)
{
    *(volatile DWORD *)(v9x_hal->engine.control_linear_base + offset) = value;
}

static void v9x_s15_modify32(DWORD offset, DWORD clear, DWORD set)
{
    v9x_s15_write32(offset, (v9x_s15_read32(offset) & ~clear) | set);
}

/* A dword of the window, by byte offset. */
static volatile DWORD *v9x_s15_window(DWORD offset)
{
    return (volatile DWORD *)(v9x_hal->engine.ring_linear_base + offset);
}

static volatile DWORD *v9x_s15_ring(void)
{
    return v9x_s15_window(V9X_S15_SDMA_AT);
}

/* hdp_v4_0_flush_hdp by MMIO: the CPU's writes through BAR0 reach memory
 * before an engine is told. */
static void v9x_s15_hdp_flush(void)
{
    v9x_s15_write32(V9X_S15_HDP_FLUSH, 0ul);
    (void)v9x_s15_read32(V9X_S15_HDP_FLUSH);
}

/* amdgpu_device_invalidate_hdp: the CPU reads what an engine wrote, not
 * HDP's stale copy. */
static void v9x_s15_hdp_invalidate(void)
{
    v9x_s15_write32(V9X_S15_HDP_INVALIDATE, 1ul);
}

static DWORD v9x_s15_fence_dword(void)
{
    v9x_s15_hdp_invalidate();
    return v9x_s15_ring()[V9X_VI_SDMA_FENCE_OFFSET / 4ul];
}

/* ---- The once-a-session load ---------------------------------------- */

static void v9x_s15_log_text(HANDLE file, const char *text)
{
    DWORD written;
    DWORD length = 0ul;

    if (file == INVALID_HANDLE_VALUE) {
        return;
    }
    while (text[length] != '\0') {
        ++length;
    }
    (void)WriteFile(file, text, length, &written, 0);
}

static void v9x_s15_log_hex(HANDLE file, const char *key, DWORD value)
{
    static const char digits[] = "0123456789ABCDEF";
    char text[12];
    DWORD index;

    v9x_s15_log_text(file, key);
    for (index = 0ul; index < 8ul; ++index) {
        text[index] = digits[(value >> ((7ul - index) * 4ul)) & 0xful];
    }
    text[8] = '\r';
    text[9] = '\n';
    text[10] = '\0';
    v9x_s15_log_text(file, text);
}

/* Linux's mdelay(20) after a ring command. */
static void v9x_s15_settle(void)
{
    DWORD reads;

    for (reads = 0ul; reads < V9X_S15_SETTLE_READS; ++reads) {
        (void)v9x_s15_read32(V9X_PSP12_C2PMSG_81);
    }
}

/* Polls C2PMSG_64 for the response flag. Returns the reads taken, 0 on a
 * timeout; *value is the last read. */
static DWORD v9x_s15_psp_wait(DWORD *value)
{
    DWORD reads;

    for (reads = 1ul; reads <= V9X_S15_PSP_POLLS; ++reads) {
        *value = v9x_s15_read32(V9X_PSP12_C2PMSG_64);
        if ((*value & V9X_PSP12_CTRL_RESPONSE) != 0ul) {
            return reads;
        }
    }
    return 0ul;
}

/* A ring control command through C2PMSG_64; nonzero if it answered status
 * 0. */
static int v9x_s15_psp_control(HANDLE log, const char *key, DWORD command)
{
    DWORD value = 0ul;
    DWORD reads;

    v9x_s15_write32(V9X_PSP12_C2PMSG_64, command);
    v9x_s15_settle();
    reads = v9x_s15_psp_wait(&value);
    v9x_s15_log_hex(log, key, value);
    return reads != 0ul && v9x_psp12_ctrl_ok(value);
}

/* psp_v12_0_ring_create without psp_v12_0_reroute_ih: Windows 98 has no IH
 * ring, and the PSP took the ring without it at boot 60. */
static int v9x_s15_psp_ring_create(HANDLE log)
{
    struct v9x_soc15_addr ring;
    DWORD offset;

    if (!v9x_psp12_ctrl_ok(v9x_s15_read32(V9X_PSP12_C2PMSG_64))) {
        v9x_s15_log_hex(log, "PspNotReady=",
                        v9x_s15_read32(V9X_PSP12_C2PMSG_64));
        return 0;
    }
    for (offset = 0ul; offset < V9X_S15_PSP_BUFFER_BYTES; offset += 4ul) {
        *v9x_s15_window(V9X_S15_PSP_RING_AT + offset) = 0ul;
    }
    v9x_s15_psp_fence = 0ul;
    v9x_s15_hdp_flush();

    ring.lo = v9x_s15_window_low + V9X_S15_PSP_RING_AT;
    ring.hi = v9x_s15_gpu_high;
    v9x_s15_write32(V9X_PSP12_C2PMSG_69, ring.lo);
    v9x_s15_write32(V9X_PSP12_C2PMSG_70, ring.hi);
    v9x_s15_write32(V9X_PSP12_C2PMSG_71, V9X_PSP12_RING_BYTES);
    return v9x_s15_psp_control(log, "RingCreate=",
                               V9X_PSP12_CTRL_INIT_GPCOM_RING);
}

/* psp_ring_cmd_submit and psp_cmd_submit_buf's wait: one frame at the
 * PSP's write pointer, HDP flushed, the pointer moved, the fence awaited
 * with HDP's read cache invalidated each time, then the response status.
 * Nonzero for status 0. */
static int v9x_s15_psp_submit(HANDLE log, const char *key)
{
    struct v9x_soc15_addr cmd;
    struct v9x_soc15_addr fence;
    v9x_u32 frame[V9X_PSP12_FRAME_DWORDS];
    DWORD wptr;
    DWORD index;
    DWORD polls;
    DWORD status;

    cmd.lo = v9x_s15_window_low + V9X_S15_PSP_CMD_AT;
    cmd.hi = v9x_s15_gpu_high;
    fence.lo = v9x_s15_window_low + V9X_S15_PSP_FENCE_AT;
    fence.hi = v9x_s15_gpu_high;
    ++v9x_s15_psp_fence;
    v9x_psp12_frame(frame, &cmd, &fence, v9x_s15_psp_fence);

    wptr = v9x_s15_read32(V9X_PSP12_C2PMSG_67) &
           (V9X_PSP12_RING_DWORDS - 1ul);
    for (index = 0ul; index < V9X_PSP12_FRAME_DWORDS; ++index) {
        *v9x_s15_window(V9X_S15_PSP_RING_AT + (wptr + index) * 4ul) =
            frame[index];
    }
    v9x_s15_hdp_flush();
    v9x_s15_write32(V9X_PSP12_C2PMSG_67, v9x_psp12_next_wptr(wptr));

    for (polls = 1ul; polls <= V9X_S15_FENCE_POLLS; ++polls) {
        v9x_s15_hdp_invalidate();
        if (*v9x_s15_window(V9X_S15_PSP_FENCE_AT) == v9x_s15_psp_fence) {
            break;
        }
    }
    v9x_s15_log_text(log, key);
    if (polls > V9X_S15_FENCE_POLLS) {
        v9x_s15_log_text(log, "FenceTimeout\r\n");
        return 0;
    }
    status = *v9x_s15_window(V9X_S15_PSP_CMD_AT +
                             V9X_PSP12_RESP_STATUS * 4ul);
    v9x_s15_log_hex(log, "Status=", status);
    v9x_s15_log_hex(log, "Polls=", polls);
    return status == 0ul;
}

/* The command buffer, written through the window. */
static void v9x_s15_psp_put_cmd(const v9x_u32 *cmd)
{
    DWORD index;

    for (index = 0ul; index < V9X_PSP12_CMD_DWORDS; ++index) {
        *v9x_s15_window(V9X_S15_PSP_CMD_AT + index * 4ul) = cmd[index];
    }
}

static int v9x_s15_psp_tmr(HANDLE log, DWORD fb_base, DWORD fb_offset)
{
    struct v9x_soc15_addr tmr;
    struct v9x_soc15_addr tmr_system;
    v9x_u32 cmd[V9X_PSP12_CMD_DWORDS];

    v9x_soc15_vram_mc(fb_base, V9X_S15_TMR_OFFSET, &tmr);
    v9x_soc15_vram_pa(fb_offset, V9X_S15_TMR_OFFSET, &tmr_system);
    v9x_psp12_cmd_setup_tmr(cmd, &tmr, &tmr_system);
    v9x_s15_psp_put_cmd(cmd);
    return v9x_s15_psp_submit(log, "[SetupTmr]\r\n");
}

/* One image: its payload into the staging area, then LOAD_IP_FW. */
static int v9x_s15_psp_load(HANDLE log, const struct v9x_psp12_fw *entry)
{
    struct v9x_soc15_addr fw;
    v9x_u32 cmd[V9X_PSP12_CMD_DWORDS];
    DWORD index;

    if (entry->bytes > V9X_S15_STAGE_BYTES) {
        return 0;
    }
    for (index = 0ul; index < entry->bytes / 4ul; ++index) {
        *v9x_s15_window(V9X_S15_STAGE_AT + index * 4ul) =
            entry->payload[index];
    }
    fw.lo = v9x_s15_window_low + V9X_S15_STAGE_AT;
    fw.hi = v9x_s15_gpu_high;
    v9x_psp12_cmd_load_ip_fw(cmd, &fw, entry->bytes, entry->type);
    v9x_s15_psp_put_cmd(cmd);
    v9x_s15_log_hex(log, "[LoadIpFw]\r\nType=", entry->type);
    v9x_s15_log_hex(log, "Bytes=", entry->bytes);
    return v9x_s15_psp_submit(log, "");
}

/* smu_cmn_send_smc_msg_with_param on the driver mailbox: wait for the
 * previous response, clear it, parameter 0, the message, then its
 * response. Nonzero for PPSMC_Result_OK. */
static int v9x_s15_smu(HANDLE log, const char *key, DWORD message)
{
    DWORD reads;
    DWORD response = 0ul;

    for (reads = 0ul; reads < V9X_S15_SMU_POLLS; ++reads) {
        if (v9x_s15_read32(V9X_S15_SMU_RESPONSE) != 0ul) {
            break;
        }
    }
    if (reads == V9X_S15_SMU_POLLS) {
        v9x_s15_log_text(log, key);
        v9x_s15_log_text(log, "busy\r\n");
        return 0;
    }
    v9x_s15_write32(V9X_S15_SMU_RESPONSE, 0ul);
    v9x_s15_write32(V9X_S15_SMU_PARAMETER, 0ul);
    v9x_s15_write32(V9X_S15_SMU_MESSAGE, message);
    for (reads = 0ul; reads < V9X_S15_SMU_POLLS; ++reads) {
        response = v9x_s15_read32(V9X_S15_SMU_RESPONSE);
        if (response != 0ul) {
            break;
        }
    }
    v9x_s15_log_hex(log, key, response);
    return response == V9X_S15_SMU_OK;
}

static void v9x_s15_images(struct v9x_psp12_image *images)
{
    images[V9X_PSP12_IMAGE_SDMA].dwords = v9x_cezanne_sdma_image;
    images[V9X_PSP12_IMAGE_SDMA].count = V9X_CEZANNE_SDMA_IMAGE_DWORDS;
    images[V9X_PSP12_IMAGE_CE].dwords = v9x_cezanne_ce_image;
    images[V9X_PSP12_IMAGE_CE].count = V9X_CEZANNE_CE_IMAGE_DWORDS;
    images[V9X_PSP12_IMAGE_PFP].dwords = v9x_cezanne_pfp_image;
    images[V9X_PSP12_IMAGE_PFP].count = V9X_CEZANNE_PFP_IMAGE_DWORDS;
    images[V9X_PSP12_IMAGE_ME].dwords = v9x_cezanne_me_image;
    images[V9X_PSP12_IMAGE_ME].count = V9X_CEZANNE_ME_IMAGE_DWORDS;
    images[V9X_PSP12_IMAGE_MEC].dwords = v9x_cezanne_mec_image;
    images[V9X_PSP12_IMAGE_MEC].count = V9X_CEZANNE_MEC_IMAGE_DWORDS;
    images[V9X_PSP12_IMAGE_RLC].dwords = v9x_cezanne_rlc_image;
    images[V9X_PSP12_IMAGE_RLC].count = V9X_CEZANNE_RLC_IMAGE_DWORDS;
}

/* The ring, the TMR, every image, the ring destroyed. Nonzero if every
 * step answered status 0; the ring is destroyed whatever happened after
 * it was created. */
static int v9x_s15_psp_load_all(HANDLE log, DWORD fb_base, DWORD fb_offset)
{
    struct v9x_psp12_image images[V9X_PSP12_IMAGE_COUNT];
    struct v9x_psp12_fw entries[V9X_PSP12_LOAD_COUNT];
    unsigned int count;
    unsigned int index;
    int loaded;

    v9x_s15_images(images);
    count = v9x_psp12_load_list(images, entries);
    if (count != V9X_PSP12_LOAD_COUNT) {
        v9x_s15_log_text(log, "ImagesInconsistent\r\n");
        return 0;
    }
    if (!v9x_s15_psp_ring_create(log)) {
        return 0;
    }

    loaded = v9x_s15_psp_tmr(log, fb_base, fb_offset);
    for (index = 0u; loaded && index < count; ++index) {
        loaded = v9x_s15_psp_load(log, &entries[index]);
    }

    if (!v9x_s15_psp_control(log, "RingDestroy=",
                             V9X_PSP12_CTRL_DESTROY_RINGS)) {
        loaded = 0;
    }
    return loaded;
}

/*
 * Once a session: the PSP load, then the SMU messages. The outcome goes in
 * the shared block whatever it is, so a failure is not retried on every
 * mode set. Nonzero when the firmware is in.
 */
static int v9x_s15_firmware(DWORD fb_base, DWORD fb_offset)
{
    HANDLE log;
    int loaded;

    if ((v9x_hal->engine_firmware & V9X_DD_FIRMWARE_LOADED) != 0ul) {
        return 1;
    }
    if ((v9x_hal->engine_firmware & V9X_DD_FIRMWARE_FAILED) != 0ul) {
        return 0;
    }

    log = v9x_debug_file(V9X_S15_FW_LOG_PATH, FILE_SHARE_READ, CREATE_ALWAYS,
                         FILE_ATTRIBUTE_NORMAL);
    v9x_s15_log_text(log, "[CezanneFirmware]\r\n");
    v9x_s15_log_hex(log, "FbLocationBase=", fb_base);
    v9x_s15_log_hex(log, "FbOffset=", fb_offset);
    v9x_s15_log_hex(log, "WindowLow=", v9x_s15_window_low);
    v9x_s15_log_hex(log, "C2PMSG_64Before=",
                    v9x_s15_read32(V9X_PSP12_C2PMSG_64));
    v9x_s15_log_hex(log, "C2PMSG_81=", v9x_s15_read32(V9X_PSP12_C2PMSG_81));

    loaded = v9x_s15_psp_load_all(log, fb_base, fb_offset) &&
             v9x_s15_smu(log, "DisableGfxOff=",
                         V9X_S15_SMU_DISABLE_GFXOFF) &&
             v9x_s15_smu(log, "PowerUpSdma=", V9X_S15_SMU_POWER_UP_SDMA);

    v9x_hal->engine_firmware |= loaded ? V9X_DD_FIRMWARE_LOADED :
                                         V9X_DD_FIRMWARE_FAILED;
    v9x_s15_log_text(log, loaded ? "Result=LOADED\r\n" : "Result=FAILED\r\n");
    if (log != INVALID_HANDLE_VALUE) {
        CloseHandle(log);
    }
    return loaded;
}

/* ---- The graphics CP's ring test, once a session -------------------- */

/*
 * Phase 4 of docs\plans\ati-cezanne-engine-integration.md: boot 88's
 * sequence (V9XRNPS `cp bcast hub golden consts csb rlc mec`), the only
 * one under which the CP has run a ring here, in its order, then
 * gfx_v9_0_ring_test_ring's scratch write. The CP claims nothing yet: the
 * result goes in V9XS15CP.TXT and the shared block's firmware word, and
 * CE, PFP, ME and the MEC are halted again afterwards, as the probe left
 * them; whether leaving them running is safe is not measured.
 *
 * Once a session, not once a mode: the probe found the CP's read pointer
 * not reset by a second setup in one boot (boots 63-66), and Linux's way
 * of resetting it has not been tried here.
 */
static void v9x_s15_apply_ops(const struct v9x_soc15_reg_op *ops,
                              unsigned int first, unsigned int count)
{
    unsigned int index;

    for (index = first; index < count; ++index) {
        if (ops[index].keep == 0ul) {
            v9x_s15_write32(ops[index].offset, ops[index].set);
        } else {
            v9x_s15_write32(ops[index].offset,
                            (v9x_s15_read32(ops[index].offset) &
                             ops[index].keep) | ops[index].set);
        }
    }
}

/* gfxhub_v1_0_gart_enable for VMID 0 with the zeroed page as page table,
 * then gmc_v9_0_flush_gpu_tlb's invalidation on engine 17. Returns the
 * ACK polls, 0 on a timeout. */
static DWORD v9x_s15_cp_hub(DWORD fb_offset)
{
    struct v9x_soc15_reg_op ops[V9X_GFXHUB9_OP_MAX];
    struct v9x_soc15_addr page;
    unsigned int count;
    DWORD polls;

    v9x_soc15_vram_pa(fb_offset, V9X_S15_WINDOW_OFFSET + V9X_S15_HUB_PAGE_AT,
                      &page);
    count = v9x_gfxhub9_gart_enable(&page, ops);
    v9x_s15_apply_ops(ops, 0u, count);

    v9x_s15_write32(V9X_GFXHUB9_INV_ENG17_REQ, V9X_GFXHUB9_INV_REQ_VMID0);
    for (polls = 1ul; polls <= V9X_S15_PSP_POLLS; ++polls) {
        if ((v9x_s15_read32(V9X_GFXHUB9_INV_ENG17_ACK) &
             V9X_GFXHUB9_INV_ACK_VMID0) != 0ul) {
            return polls;
        }
    }
    return 0ul;
}

static void v9x_s15_cp_test(DWORD fb_offset)
{
    static v9x_u32 program[V9X_GFX9_CP_PROGRAM_DWORDS];
    struct v9x_soc15_reg_op ops[V9X_GFX9_CP_INIT_OP_MAX];
    struct v9x_soc15_addr address;
    HANDLE log;
    DWORD offset;
    DWORD index;
    DWORD polls;
    DWORD mec_before;
    unsigned int count;

    if ((v9x_hal->engine_firmware & V9X_DD_FIRMWARE_CP_TRIED) != 0ul) {
        return;
    }
    v9x_hal->engine_firmware |= V9X_DD_FIRMWARE_CP_TRIED;
    log = v9x_debug_file(V9X_S15_CP_LOG_PATH, FILE_SHARE_READ, CREATE_ALWAYS,
                         FILE_ATTRIBUTE_NORMAL);
    v9x_s15_log_text(log, "[CezanneCp]\r\n");
    v9x_s15_log_hex(log, "GrbmGfxIndexBefore=",
                    v9x_s15_read32(V9X_GFX9_GRBM_GFX_INDEX));
    v9x_s15_log_hex(log, "FaultStatusBefore=",
                    v9x_s15_read32(V9X_GFXHUB9_FAULT_STATUS));
    v9x_s15_log_hex(log, "CpMeCntlBefore=",
                    v9x_s15_read32(V9X_GFX9_CP_ME_CNTL));

    /* The hub page, the ring and its slots, and the clear-state copy
     * zeroed; then the copy written. */
    for (offset = 0ul; offset < V9X_GFXHUB9_PAGE_TABLE_BYTES; offset += 4ul) {
        *v9x_s15_window(V9X_S15_HUB_PAGE_AT + offset) = 0ul;
    }
    for (offset = 0ul; offset < V9X_S15_CP_AREA_BYTES; offset += 4ul) {
        *v9x_s15_window(V9X_S15_CP_RING_AT + offset) = 0ul;
    }
    for (index = 0ul; index < V9X_GFX9_CLEAR_STATE_DWORDS; ++index) {
        *v9x_s15_window(V9X_S15_CP_CSB_AT + index * 4ul) =
            v9x_gfx9_clear_state[index];
    }
    v9x_s15_hdp_flush();

    /* bcast, hub, golden, constants, csb, as the probe's PS_Cp_Steps. */
    address.lo = v9x_s15_window_low + V9X_S15_CP_CSB_AT;
    address.hi = v9x_s15_gpu_high;
    count = v9x_gfx9_cp_init_ops(&address, ops);
    v9x_s15_apply_ops(ops, 0u, 1u);
    v9x_s15_log_hex(log, "HubAckPolls=", v9x_s15_cp_hub(fb_offset));
    v9x_s15_apply_ops(ops, 1u, count);

    /* rlc: RLC stopped, CGCG/CGLS off, started, each with a settle. */
    v9x_s15_modify32(V9X_GFX9_RLC_CNTL, V9X_GFX9_RLC_ENABLE_F32, 0ul);
    v9x_s15_settle();
    v9x_s15_write32(V9X_GFX9_RLC_CGCG_CGLS, 0ul);
    v9x_s15_modify32(V9X_GFX9_RLC_CNTL, 0ul, V9X_GFX9_RLC_ENABLE_F32);
    v9x_s15_settle();

    /* The program into the ring. */
    (void)v9x_gfx9_cp_ring_program(program);
    for (index = 0ul; index < V9X_GFX9_CP_PROGRAM_DWORDS; ++index) {
        *v9x_s15_window(V9X_S15_CP_RING_AT + index * 4ul) = program[index];
    }

    /* gfx_v9_0_cp_gfx_resume. */
    v9x_s15_write32(V9X_GFX9_CP_RB_WPTR_DELAY, 0ul);
    v9x_s15_write32(V9X_GFX9_CP_RB_VMID, 0ul);
    v9x_s15_write32(V9X_GFX9_CP_RB0_CNTL, V9X_GFX9_RB0_CNTL_VALUE);
    v9x_s15_write32(V9X_GFX9_CP_RB0_WPTR, 0ul);
    v9x_s15_write32(V9X_GFX9_CP_RB0_WPTR_HI, 0ul);
    v9x_s15_write32(V9X_GFX9_CP_RB0_RPTR_ADDR,
                    v9x_s15_window_low + V9X_S15_CP_RPTR_AT);
    v9x_s15_write32(V9X_GFX9_CP_RB0_RPTR_ADDR_HI,
                    v9x_s15_gpu_high & V9X_GFX9_RPTR_ADDR_HI_MASK);
    v9x_s15_write32(V9X_GFX9_CP_RB_WPTR_POLL_LO,
                    v9x_s15_window_low + V9X_S15_CP_WPTR_AT);
    v9x_s15_write32(V9X_GFX9_CP_RB_WPTR_POLL_HI, v9x_s15_gpu_high);
    v9x_s15_settle();
    v9x_s15_write32(V9X_GFX9_CP_RB0_CNTL, V9X_GFX9_RB0_CNTL_VALUE);
    v9x_s15_write32(V9X_GFX9_CP_RB0_BASE,
                    ((v9x_s15_window_low + V9X_S15_CP_RING_AT) >> 8) |
                    (v9x_s15_gpu_high << 24));
    v9x_s15_write32(V9X_GFX9_CP_RB0_BASE_HI, v9x_s15_gpu_high >> 8);
    v9x_s15_modify32(V9X_GFX9_CP_RB_DOORBELL, V9X_GFX9_DOORBELL_EN, 0ul);

    /* gfx_v9_0_cp_gfx_start up to the ring's contents, then the MEC
     * unhalted: the PFP did not fetch while it was halted (boot 86). */
    v9x_s15_write32(V9X_GFX9_CP_MAX_CONTEXT, V9X_GFX9_MAX_CONTEXT_VALUE);
    v9x_s15_write32(V9X_GFX9_CP_DEVICE_ID, 1ul);
    v9x_s15_modify32(V9X_GFX9_CP_ME_CNTL, V9X_GFX9_CP_HALTS, 0ul);
    v9x_s15_settle();
    mec_before = v9x_s15_read32(V9X_GFX9_CP_MEC_CNTL);
    v9x_s15_write32(V9X_GFX9_CP_MEC_CNTL, 0ul);
    v9x_s15_settle();

    /* gfx_v9_0_ring_test_ring. */
    v9x_s15_write32(V9X_GFX9_SCRATCH_REG0, V9X_GFX9_SCRATCH_BEFORE);
    v9x_s15_hdp_flush();
    v9x_s15_write32(V9X_GFX9_CP_RB0_WPTR, V9X_GFX9_CP_PROGRAM_DWORDS);
    v9x_s15_write32(V9X_GFX9_CP_RB0_WPTR_HI, 0ul);
    for (polls = 1ul; polls <= V9X_S15_FENCE_POLLS; ++polls) {
        if (v9x_s15_read32(V9X_GFX9_SCRATCH_REG0) ==
            V9X_GFX9_SCRATCH_VALUE) {
            break;
        }
    }

    v9x_s15_hdp_invalidate();
    v9x_s15_log_hex(log, "Polls=", polls);
    v9x_s15_log_hex(log, "ScratchAfter=",
                    v9x_s15_read32(V9X_GFX9_SCRATCH_REG0));
    v9x_s15_log_hex(log, "Rb0Rptr=", v9x_s15_read32(V9X_GFX9_CP_RB0_RPTR));
    v9x_s15_log_hex(log, "RptrWriteback=",
                    *v9x_s15_window(V9X_S15_CP_RPTR_AT));
    v9x_s15_log_hex(log, "GrbmStatus=",
                    v9x_s15_read32(V9X_GFX9_GRBM_STATUS));
    v9x_s15_log_hex(log, "CpStat=", v9x_s15_read32(V9X_GFX9_CP_STAT));
    v9x_s15_log_hex(log, "MecCntlBefore=", mec_before);
    v9x_s15_log_hex(log, "FaultStatus=",
                    v9x_s15_read32(V9X_GFXHUB9_FAULT_STATUS));
    v9x_s15_log_hex(log, "VmL2Status=",
                    v9x_s15_read32(V9X_GFXHUB9_VM_L2_STATUS));

    /* A CP that ran is left running, CE, PFP, ME and the MEC, for the
     * rest of the session: 3D needs it so, and v9x_s15_cp_check tests it
     * again at every later engine start. One that timed out is halted
     * again, the MEC as found, as the probe left it. */
    if (polls <= V9X_S15_FENCE_POLLS) {
        v9x_hal->engine_firmware |= V9X_DD_FIRMWARE_CP_RAN;
        v9x_s15_cp_running = 1;
        v9x_s15_cp_wptr = V9X_GFX9_CP_PROGRAM_DWORDS;
        v9x_s15_cp_checks = 0ul;
        v9x_s15_log_text(log, "Result=CP-RAN\r\n");
        v9x_s15_log_text(log, "Left=running\r\n");
        if (log != INVALID_HANDLE_VALUE) {
            CloseHandle(log);
            log = INVALID_HANDLE_VALUE;
        }
        v9x_s15_draw_test();
    } else {
        v9x_s15_modify32(V9X_GFX9_CP_ME_CNTL, 0ul, V9X_GFX9_CP_HALTS);
        v9x_s15_write32(V9X_GFX9_CP_MEC_CNTL, mec_before);
        v9x_s15_log_text(log, "Result=CP-TIMEOUT\r\n");
    }
    if (log != INVALID_HANDLE_VALUE) {
        CloseHandle(log);
    }
}

/*
 * A later engine start (every mode set, and the return from a DOS box)
 * with the CP left running: one scratch write appended at the write
 * pointer, no ring setup, so the read pointer's reset on a second setup
 * (not solved, boots 63-66) never arises. Each result is appended to
 * V9XS15CP.TXT. A CP that does not answer is halted, and stays halted.
 */
static void v9x_s15_cp_check(void)
{
    static v9x_u32 ring[V9X_GFX9_CP_RING_DWORDS];
    HANDLE log;
    DWORD value;
    DWORD next;
    DWORD index;
    DWORD polls;

    if (!v9x_s15_cp_running) {
        return;
    }
    /* Its three dwords go in without a room check: Direct3D's batches
     * drained first leave the ring empty. */
    (void)v9x_vi_cp_drain(1);
    if (!v9x_s15_cp_running) {
        return;
    }
    ++v9x_s15_cp_checks;
    value = V9X_GFX9_CP_CHECK_BASE | (v9x_s15_cp_checks & 0xfffful);

    /* The three dwords built in a copy, then written to the ring. */
    next = v9x_gfx9_cp_scratch_append(ring, v9x_s15_cp_wptr, value);
    for (index = v9x_s15_cp_wptr; index != next; ++index) {
        DWORD at = index & (V9X_GFX9_CP_RING_DWORDS - 1ul);

        *v9x_s15_window(V9X_S15_CP_RING_AT + at * 4ul) = ring[at];
    }
    v9x_s15_write32(V9X_GFX9_SCRATCH_REG0, V9X_GFX9_SCRATCH_BEFORE);
    v9x_s15_hdp_flush();
    v9x_s15_write32(V9X_GFX9_CP_RB0_WPTR, next);
    v9x_s15_write32(V9X_GFX9_CP_RB0_WPTR_HI, 0ul);
    v9x_s15_cp_wptr = next;
    for (polls = 1ul; polls <= V9X_S15_FENCE_POLLS; ++polls) {
        if (v9x_s15_read32(V9X_GFX9_SCRATCH_REG0) == value) {
            break;
        }
    }

    log = v9x_debug_file(V9X_S15_CP_LOG_PATH, FILE_SHARE_READ, OPEN_ALWAYS,
                         FILE_ATTRIBUTE_NORMAL);
    if (log != INVALID_HANDLE_VALUE) {
        SetFilePointer(log, 0, 0, FILE_END);
    }
    v9x_s15_log_text(log, "[CezanneCpCheck]\r\n");
    v9x_s15_log_hex(log, "Check=", v9x_s15_cp_checks);
    v9x_s15_log_hex(log, "Wptr=", next);
    v9x_s15_log_hex(log, "Rb0Rptr=", v9x_s15_read32(V9X_GFX9_CP_RB0_RPTR));
    v9x_s15_log_hex(log, "Scratch=", v9x_s15_read32(V9X_GFX9_SCRATCH_REG0));
    v9x_s15_log_hex(log, "Polls=", polls);
    v9x_s15_log_hex(log, "CpMeCntl=", v9x_s15_read32(V9X_GFX9_CP_ME_CNTL));
    v9x_s15_log_hex(log, "GrbmStatus=",
                    v9x_s15_read32(V9X_GFX9_GRBM_STATUS));
    if (polls <= V9X_S15_FENCE_POLLS) {
        v9x_s15_log_text(log, "Result=CP-RUNNING\r\n");
    } else {
        v9x_s15_modify32(V9X_GFX9_CP_ME_CNTL, 0ul, V9X_GFX9_CP_HALTS);
        v9x_s15_cp_running = 0;
        v9x_s15_log_text(log, "Result=CP-TIMEOUT-HALTED\r\n");
    }
    if (log != INVALID_HANDLE_VALUE) {
        CloseHandle(log);
    }
}

/*
 * The first draw, once a session, on the CP the ring test left running:
 * vi_3d.c's solid rectangle in GFX9 mode, (8,4)-(40,12) in opaque red,
 * into the window's 64x16 target filled with V9X_S15_DRAW_FILL, through
 * vi_shader.c's solid VS and PS, then a RELEASE_MEM fence. Every pixel is
 * read back: inside the rectangle the colour, outside the fill. The
 * result goes to V9XS15DR.TXT and claims nothing. A draw whose fence
 * never lands halts the CP, as a failed check does.
 */
static void v9x_s15_draw_test(void)
{
    static v9x_u32 shader[V9X_VI_SOLID_VS_DWORDS + V9X_VI_SOLID_PS_DWORDS];
    static v9x_u32 dwords[V9X_S15_DRAW_STREAM_DWORDS];
    struct v9x_vi_pm4 stream;
    struct v9x_vi_solid_rect rect;
    HANDLE log;
    DWORD count;
    DWORD index;
    DWORD polls;
    DWORD x;
    DWORD y;
    DWORD inside_ok = 0ul;
    DWORD inside_bad = 0ul;
    DWORD outside_ok = 0ul;
    DWORD outside_bad = 0ul;
    DWORD first_bad_at = 0xfffffffful;
    DWORD first_bad_value = 0ul;
    v9x_status status;

    if (!v9x_s15_cp_running) {
        return;
    }
    log = v9x_debug_file(V9X_S15_DR_LOG_PATH, FILE_SHARE_READ, CREATE_ALWAYS,
                         FILE_ATTRIBUTE_NORMAL);
    v9x_s15_log_text(log, "[CezanneDraw]\r\n");

    /* The shaders, the fence and the target. */
    count = v9x_vi_shader_solid_vs(shader);
    for (index = 0ul; index < count; ++index) {
        *v9x_s15_window(V9X_S15_DRAW_VS_AT + index * 4ul) = shader[index];
    }
    count = v9x_vi_shader_solid_ps(shader);
    for (index = 0ul; index < count; ++index) {
        *v9x_s15_window(V9X_S15_DRAW_PS_AT + index * 4ul) = shader[index];
    }
    *v9x_s15_window(V9X_S15_DRAW_FENCE_AT) = 0ul;
    for (index = 0ul; index < V9X_S15_DRAW_WIDTH * V9X_S15_DRAW_HEIGHT * 4ul;
         ++index) {
        *v9x_s15_window(V9X_S15_DRAW_TARGET_AT + index * 4ul) =
            V9X_S15_DRAW_FILL;
    }

    for (index = 0ul; index < sizeof(rect) / sizeof(DWORD); ++index) {
        ((DWORD *)&rect)[index] = 0ul;
    }
    rect.target_low = v9x_s15_window_low + V9X_S15_DRAW_TARGET_AT;
    rect.target_high = v9x_s15_gpu_high;
    rect.pitch_pixels = V9X_S15_DRAW_WIDTH;
    rect.height = V9X_S15_DRAW_HEIGHT;
    rect.format = V9X_VI_CB_FORMAT_8_8_8_8;
    rect.vs_low = v9x_s15_window_low + V9X_S15_DRAW_VS_AT;
    rect.ps_low = v9x_s15_window_low + V9X_S15_DRAW_PS_AT;
    rect.shader_high = v9x_s15_gpu_high;
    rect.left = 8ul;
    rect.top = 4ul;
    rect.right = 40ul;
    rect.bottom = 12ul;
    rect.color[0] = V9X_S15_FLOAT_ONE;
    rect.color[3] = V9X_S15_FLOAT_ONE;
    rect.fence_low = v9x_s15_window_low + V9X_S15_DRAW_FENCE_AT;
    rect.fence_high = v9x_s15_gpu_high;
    rect.fence_value = V9X_S15_DRAW_FENCE_VALUE;
    v9x_vi_pm4_init(&stream, dwords, V9X_S15_DRAW_STREAM_DWORDS);
    stream.gfx9 = 1ul;
    status = v9x_vi_3d_solid_rect(&stream, &rect);
    v9x_s15_log_hex(log, "StreamDwords=", stream.count);
    if (status != V9X_STATUS_OK) {
        v9x_s15_log_text(log, "Result=DRAW-NOT-BUILT\r\n");
        if (log != INVALID_HANDLE_VALUE) {
            CloseHandle(log);
        }
        return;
    }

    /* Into the ring at the write pointer, then the kick. */
    for (index = 0ul; index < stream.count; ++index) {
        DWORD at = (v9x_s15_cp_wptr + index) &
                   (V9X_GFX9_CP_RING_DWORDS - 1ul);

        *v9x_s15_window(V9X_S15_CP_RING_AT + at * 4ul) = dwords[index];
    }
    v9x_s15_hdp_flush();
    v9x_s15_cp_wptr += stream.count;
    v9x_s15_write32(V9X_GFX9_CP_RB0_WPTR, v9x_s15_cp_wptr);
    v9x_s15_write32(V9X_GFX9_CP_RB0_WPTR_HI, 0ul);
    for (polls = 1ul; polls <= V9X_S15_FENCE_POLLS; ++polls) {
        if (*v9x_s15_window(V9X_S15_DRAW_FENCE_AT) ==
            V9X_S15_DRAW_FENCE_VALUE) {
            break;
        }
    }
    v9x_s15_hdp_invalidate();

    v9x_s15_log_hex(log, "Polls=", polls);
    v9x_s15_log_hex(log, "Fence=", *v9x_s15_window(V9X_S15_DRAW_FENCE_AT));
    v9x_s15_log_hex(log, "Wptr=", v9x_s15_cp_wptr);
    v9x_s15_log_hex(log, "Rb0Rptr=", v9x_s15_read32(V9X_GFX9_CP_RB0_RPTR));
    v9x_s15_log_hex(log, "GrbmStatus=",
                    v9x_s15_read32(V9X_GFX9_GRBM_STATUS));
    v9x_s15_log_hex(log, "CpStat=", v9x_s15_read32(V9X_GFX9_CP_STAT));
    v9x_s15_log_hex(log, "FaultStatus=",
                    v9x_s15_read32(V9X_GFXHUB9_FAULT_STATUS));
    v9x_s15_log_hex(log, "PixelInside=",
                    *v9x_s15_window(V9X_S15_DRAW_TARGET_AT +
                                    (4ul * V9X_S15_DRAW_WIDTH + 8ul) * 4ul));
    v9x_s15_log_hex(log, "PixelOutside=",
                    *v9x_s15_window(V9X_S15_DRAW_TARGET_AT));

    /* Every pixel: inside, all one value, the first inside pixel's; that
     * value not the fill; outside, the fill. */
    {
        DWORD colour = *v9x_s15_window(V9X_S15_DRAW_TARGET_AT +
                                       (4ul * V9X_S15_DRAW_WIDTH + 8ul) *
                                       4ul);

        for (y = 0ul; y < V9X_S15_DRAW_HEIGHT; ++y) {
            for (x = 0ul; x < V9X_S15_DRAW_WIDTH; ++x) {
                DWORD pixel = *v9x_s15_window(V9X_S15_DRAW_TARGET_AT +
                                              (y * V9X_S15_DRAW_WIDTH + x) *
                                              4ul);
                int inside = x >= 8ul && x < 40ul && y >= 4ul && y < 12ul;

                if (inside ? (pixel == colour && colour != V9X_S15_DRAW_FILL)
                           : pixel == V9X_S15_DRAW_FILL) {
                    if (inside) {
                        ++inside_ok;
                    } else {
                        ++outside_ok;
                    }
                    continue;
                }
                if (inside) {
                    ++inside_bad;
                } else {
                    ++outside_bad;
                }
                if (first_bad_at == 0xfffffffful) {
                    first_bad_at = (y << 16) | x;
                    first_bad_value = pixel;
                }
            }
        }
    }
    /* The whole target as a map, a row a line: '.' the fill, 'R' the
     * inside pixel's colour, 'x' anything else. Boot 157's first draw put
     * 32 pixels outside the rectangle and none in it. */
    {
        DWORD colour = *v9x_s15_window(V9X_S15_DRAW_TARGET_AT +
                                       (4ul * V9X_S15_DRAW_WIDTH + 8ul) *
                                       4ul);
        char line[V9X_S15_DRAW_WIDTH + 8];

        if (colour == V9X_S15_DRAW_FILL) {
            colour = 0xff0000fful;
        }
        for (y = 0ul; y < V9X_S15_DRAW_HEIGHT; ++y) {
            line[0] = 'R';
            line[1] = 'o';
            line[2] = 'w';
            line[3] = (char)('A' + y);
            line[4] = '=';
            for (x = 0ul; x < V9X_S15_DRAW_WIDTH; ++x) {
                DWORD pixel = *v9x_s15_window(V9X_S15_DRAW_TARGET_AT +
                                              (y * V9X_S15_DRAW_WIDTH + x) *
                                              4ul);

                line[5ul + x] = pixel == V9X_S15_DRAW_FILL ? '.' :
                                pixel == colour ? 'R' : 'x';
            }
            line[5ul + V9X_S15_DRAW_WIDTH] = '\r';
            line[6ul + V9X_S15_DRAW_WIDTH] = '\n';
            line[7ul + V9X_S15_DRAW_WIDTH] = '\0';
            v9x_s15_log_text(log, line);
        }
        /* And past the target, in case rows landed beyond it. */
        for (y = V9X_S15_DRAW_HEIGHT; y < 4ul * V9X_S15_DRAW_HEIGHT; ++y) {
            for (x = 0ul; x < V9X_S15_DRAW_WIDTH; ++x) {
                if (*v9x_s15_window(V9X_S15_DRAW_TARGET_AT +
                                    (y * V9X_S15_DRAW_WIDTH + x) * 4ul) ==
                    colour) {
                    ++outside_bad;
                    v9x_s15_log_hex(log, "BeyondYX=", (y << 16) | x);
                    x = V9X_S15_DRAW_WIDTH;
                }
            }
        }
    }
    v9x_s15_log_hex(log, "InsideOk=", inside_ok);
    v9x_s15_log_hex(log, "InsideBad=", inside_bad);
    v9x_s15_log_hex(log, "OutsideOk=", outside_ok);
    v9x_s15_log_hex(log, "OutsideBad=", outside_bad);
    v9x_s15_log_hex(log, "FirstBadYX=", first_bad_at);
    v9x_s15_log_hex(log, "FirstBadValue=", first_bad_value);

    if (polls > V9X_S15_FENCE_POLLS) {
        v9x_s15_modify32(V9X_GFX9_CP_ME_CNTL, 0ul, V9X_GFX9_CP_HALTS);
        v9x_s15_cp_running = 0;
        v9x_s15_log_text(log, "Result=DRAW-TIMEOUT-HALTED\r\n");
    } else if (inside_bad == 0ul && outside_bad == 0ul) {
        v9x_s15_log_text(log, "Result=DRAW-OK\r\n");
        v9x_s15_draw_gouraud(log);
    } else {
        v9x_s15_log_text(log, "Result=DRAW-WRONG\r\n");
    }
    if (log != INVALID_HANDLE_VALUE) {
        CloseHandle(log);
    }
}

static int v9x_s15_near(DWORD value, DWORD want)
{
    return value + V9X_S15_NEAR >= want && value <= want + V9X_S15_NEAR;
}

/* One TL vertex: sx, sy, sz, rhw, D3DCOLOR, specular, tu, tv. */
static void v9x_s15_tl_vertex(DWORD at, DWORD x, DWORD y, DWORD colour)
{
    *v9x_s15_window(at) = x;
    *v9x_s15_window(at + 4ul) = y;
    *v9x_s15_window(at + 8ul) = 0ul;
    *v9x_s15_window(at + 12ul) = V9X_S15_FLOAT_ONE;
    *v9x_s15_window(at + 16ul) = colour;
    *v9x_s15_window(at + 20ul) = 0ul;
    *v9x_s15_window(at + 24ul) = 0ul;
    *v9x_s15_window(at + 28ul) = 0ul;
}

/*
 * The Gouraud draw, after the rectangle passed, on the same running CP:
 * vi_3d.c's TL draw in GFX9 mode with vi_shader.c's TL VS (GFX9 FLAT) and
 * Gouraud PS. Appended to the rectangle's log.
 */
static void v9x_s15_draw_gouraud(HANDLE log)
{
    static v9x_u32 shader[V9X_VI_TL_VS_DWORDS + V9X_VI_GOURAUD_PS_DWORDS];
    static v9x_u32 dwords[V9X_S15_DRAW_STREAM_DWORDS];
    struct v9x_vi_pm4 stream;
    struct v9x_vi_tl_draw draw;
    DWORD count;
    DWORD index;
    DWORD polls;
    DWORD x;
    DWORD y;
    DWORD bad = 0ul;
    DWORD first_bad = 0xfffffffful;
    DWORD first_bad_value = 0ul;
    char line[V9X_S15_DRAW_WIDTH + 8];

    v9x_s15_log_text(log, "[CezanneGouraud]\r\n");
    count = v9x_vi_shader_tl_vs_gfx9(shader);
    for (index = 0ul; index < count; ++index) {
        *v9x_s15_window(V9X_S15_GOURAUD_VS_AT + index * 4ul) = shader[index];
    }
    count = v9x_vi_shader_gouraud_ps(shader);
    for (index = 0ul; index < count; ++index) {
        *v9x_s15_window(V9X_S15_GOURAUD_PS_AT + index * 4ul) = shader[index];
    }
    /* Top-left, top-right, bottom-left; top-right, bottom-right,
     * bottom-left: the target covered. */
    v9x_s15_tl_vertex(V9X_S15_GOURAUD_VERTEX_AT + 0ul, 0ul, 0ul,
                      V9X_S15_GOURAUD_LEFT);
    v9x_s15_tl_vertex(V9X_S15_GOURAUD_VERTEX_AT + 32ul, V9X_S15_FLOAT_64, 0ul,
                      V9X_S15_GOURAUD_RIGHT);
    v9x_s15_tl_vertex(V9X_S15_GOURAUD_VERTEX_AT + 64ul, 0ul, V9X_S15_FLOAT_16,
                      V9X_S15_GOURAUD_LEFT);
    v9x_s15_tl_vertex(V9X_S15_GOURAUD_VERTEX_AT + 96ul, V9X_S15_FLOAT_64, 0ul,
                      V9X_S15_GOURAUD_RIGHT);
    v9x_s15_tl_vertex(V9X_S15_GOURAUD_VERTEX_AT + 128ul, V9X_S15_FLOAT_64,
                      V9X_S15_FLOAT_16, V9X_S15_GOURAUD_RIGHT);
    v9x_s15_tl_vertex(V9X_S15_GOURAUD_VERTEX_AT + 160ul, 0ul, V9X_S15_FLOAT_16,
                      V9X_S15_GOURAUD_LEFT);
    *v9x_s15_window(V9X_S15_GOURAUD_FENCE_AT) = 0ul;
    for (index = 0ul; index < V9X_S15_DRAW_WIDTH * V9X_S15_DRAW_HEIGHT;
         ++index) {
        *v9x_s15_window(V9X_S15_GOURAUD_TARGET_AT + index * 4ul) =
            V9X_S15_DRAW_FILL;
    }

    for (index = 0ul; index < sizeof(draw) / sizeof(DWORD); ++index) {
        ((DWORD *)&draw)[index] = 0ul;
    }
    draw.target_low = v9x_s15_window_low + V9X_S15_GOURAUD_TARGET_AT;
    draw.target_high = v9x_s15_gpu_high;
    draw.pitch_pixels = V9X_S15_DRAW_WIDTH;
    draw.height = V9X_S15_DRAW_HEIGHT;
    draw.format = V9X_VI_CB_FORMAT_8_8_8_8;
    draw.vs_low = v9x_s15_window_low + V9X_S15_GOURAUD_VS_AT;
    draw.ps_low = v9x_s15_window_low + V9X_S15_GOURAUD_PS_AT;
    draw.shader_high = v9x_s15_gpu_high;
    draw.vertex_low = v9x_s15_window_low + V9X_S15_GOURAUD_VERTEX_AT;
    draw.vertex_high = v9x_s15_gpu_high;
    draw.vertex_count = 6ul;
    draw.fence_low = v9x_s15_window_low + V9X_S15_GOURAUD_FENCE_AT;
    draw.fence_high = v9x_s15_gpu_high;
    draw.fence_value = V9X_S15_GOURAUD_FENCE_VALUE;
    v9x_vi_pm4_init(&stream, dwords, V9X_S15_DRAW_STREAM_DWORDS);
    stream.gfx9 = 1ul;
    if (v9x_vi_3d_tl_draw(&stream, &draw) != V9X_STATUS_OK) {
        v9x_s15_log_text(log, "Result=GOURAUD-NOT-BUILT\r\n");
        return;
    }
    v9x_s15_log_hex(log, "StreamDwords=", stream.count);

    for (index = 0ul; index < stream.count; ++index) {
        DWORD at = (v9x_s15_cp_wptr + index) &
                   (V9X_GFX9_CP_RING_DWORDS - 1ul);

        *v9x_s15_window(V9X_S15_CP_RING_AT + at * 4ul) = dwords[index];
    }
    v9x_s15_hdp_flush();
    v9x_s15_cp_wptr += stream.count;
    v9x_s15_write32(V9X_GFX9_CP_RB0_WPTR, v9x_s15_cp_wptr);
    v9x_s15_write32(V9X_GFX9_CP_RB0_WPTR_HI, 0ul);
    for (polls = 1ul; polls <= V9X_S15_FENCE_POLLS; ++polls) {
        if (*v9x_s15_window(V9X_S15_GOURAUD_FENCE_AT) ==
            V9X_S15_GOURAUD_FENCE_VALUE) {
            break;
        }
    }
    v9x_s15_hdp_invalidate();
    v9x_s15_log_hex(log, "Polls=", polls);
    v9x_s15_log_hex(log, "Fence=",
                    *v9x_s15_window(V9X_S15_GOURAUD_FENCE_AT));
    v9x_s15_log_hex(log, "FaultStatus=",
                    v9x_s15_read32(V9X_GFXHUB9_FAULT_STATUS));
    v9x_s15_log_hex(log, "Row0X0=", *v9x_s15_window(V9X_S15_GOURAUD_TARGET_AT));
    v9x_s15_log_hex(log, "Row0X63=",
                    *v9x_s15_window(V9X_S15_GOURAUD_TARGET_AT + 63ul * 4ul));

    /* '#' within the ramp, '.' the fill, '?' anything else. */
    for (y = 0ul; y < V9X_S15_DRAW_HEIGHT; ++y) {
        line[0] = 'R';
        line[1] = 'o';
        line[2] = 'w';
        line[3] = (char)('A' + y);
        line[4] = '=';
        for (x = 0ul; x < V9X_S15_DRAW_WIDTH; ++x) {
            DWORD pixel = *v9x_s15_window(V9X_S15_GOURAUD_TARGET_AT +
                                          (y * V9X_S15_DRAW_WIDTH + x) * 4ul);
            DWORD red = ((2ul * x + 1ul) * 255ul + V9X_S15_DRAW_WIDTH) /
                        (2ul * V9X_S15_DRAW_WIDTH);

            if (v9x_s15_near((pixel >> 16) & 0xfful, red) &&
                v9x_s15_near((pixel >> 8) & 0xfful, 0x80ul) &&
                v9x_s15_near(pixel & 0xfful, 0x40ul) &&
                v9x_s15_near(pixel >> 24, 0xfful)) {
                line[5ul + x] = '#';
                continue;
            }
            line[5ul + x] = pixel == V9X_S15_DRAW_FILL ? '.' : '?';
            if (bad++ == 0ul) {
                first_bad = (y << 16) | x;
                first_bad_value = pixel;
            }
        }
        line[5ul + V9X_S15_DRAW_WIDTH] = '\r';
        line[6ul + V9X_S15_DRAW_WIDTH] = '\n';
        line[7ul + V9X_S15_DRAW_WIDTH] = '\0';
        v9x_s15_log_text(log, line);
    }
    v9x_s15_log_hex(log, "Bad=", bad);
    v9x_s15_log_hex(log, "FirstBadYX=", first_bad);
    v9x_s15_log_hex(log, "FirstBadValue=", first_bad_value);
    if (polls > V9X_S15_FENCE_POLLS) {
        v9x_s15_modify32(V9X_GFX9_CP_ME_CNTL, 0ul, V9X_GFX9_CP_HALTS);
        v9x_s15_cp_running = 0;
        v9x_s15_log_text(log, "Result=GOURAUD-TIMEOUT-HALTED\r\n");
    } else if (bad == 0ul) {
        v9x_s15_log_text(log, "Result=GOURAUD-OK\r\n");
        v9x_s15_draw_texture(log);
    } else {
        v9x_s15_log_text(log, "Result=GOURAUD-WRONG\r\n");
    }
}

/* A TL vertex with texture coordinates: v9x_s15_tl_vertex's, then tu, tv. */
static void v9x_s15_tl_vertex_uv(DWORD at, DWORD x, DWORD y, DWORD u, DWORD v)
{
    v9x_s15_tl_vertex(at, x, y, V9X_S15_TEXTURE_WHITE);
    *v9x_s15_window(at + 24ul) = u;
    *v9x_s15_window(at + 28ul) = v;
}

/*
 * The textured draw, after Gouraud passed, on the same running CP: the TL
 * VS (GFX9 FLAT) and vi_shader.c's texture PS, which exports the texel
 * unchanged, with v9x_vi_3d_tl_draw's GFX9 linear one-level texture
 * (20035ba6). Appended to the rectangle's log.
 */
static void v9x_s15_draw_texture(HANDLE log)
{
    static v9x_u32 shader[V9X_VI_TL_VS_DWORDS + V9X_VI_TEXTURE_PS_DWORDS];
    static v9x_u32 dwords[V9X_S15_DRAW_STREAM_DWORDS];
    struct v9x_vi_pm4 stream;
    struct v9x_vi_tl_draw draw;
    DWORD count;
    DWORD index;
    DWORD polls;
    DWORD x;
    DWORD y;
    DWORD bad = 0ul;
    DWORD first_bad = 0xfffffffful;
    DWORD first_bad_value = 0ul;
    char line[V9X_S15_DRAW_WIDTH + 8];

    v9x_s15_log_text(log, "[CezanneTexture]\r\n");
    count = v9x_vi_shader_tl_vs_gfx9(shader);
    for (index = 0ul; index < count; ++index) {
        *v9x_s15_window(V9X_S15_TEXTURE_VS_AT + index * 4ul) = shader[index];
    }
    count = v9x_vi_shader_texture_ps(shader);
    for (index = 0ul; index < count; ++index) {
        *v9x_s15_window(V9X_S15_TEXTURE_PS_AT + index * 4ul) = shader[index];
    }
    /* Top-left, top-right, bottom-left; top-right, bottom-right,
     * bottom-left, as Carrizo's v9x_tl_rect. */
    v9x_s15_tl_vertex_uv(V9X_S15_TEXTURE_VERTEX_AT + 0ul, 0ul, 0ul, 0ul, 0ul);
    v9x_s15_tl_vertex_uv(V9X_S15_TEXTURE_VERTEX_AT + 32ul, V9X_S15_FLOAT_64,
                         0ul, V9X_S15_FLOAT_ONE, 0ul);
    v9x_s15_tl_vertex_uv(V9X_S15_TEXTURE_VERTEX_AT + 64ul, 0ul,
                         V9X_S15_FLOAT_16, 0ul, V9X_S15_FLOAT_ONE);
    v9x_s15_tl_vertex_uv(V9X_S15_TEXTURE_VERTEX_AT + 96ul, V9X_S15_FLOAT_64,
                         0ul, V9X_S15_FLOAT_ONE, 0ul);
    v9x_s15_tl_vertex_uv(V9X_S15_TEXTURE_VERTEX_AT + 128ul, V9X_S15_FLOAT_64,
                         V9X_S15_FLOAT_16, V9X_S15_FLOAT_ONE,
                         V9X_S15_FLOAT_ONE);
    v9x_s15_tl_vertex_uv(V9X_S15_TEXTURE_VERTEX_AT + 160ul, 0ul,
                         V9X_S15_FLOAT_16, 0ul, V9X_S15_FLOAT_ONE);
    *v9x_s15_window(V9X_S15_TEXTURE_FENCE_AT) = 0ul;
    for (index = 0ul; index < V9X_S15_DRAW_WIDTH * V9X_S15_DRAW_HEIGHT;
         ++index) {
        *v9x_s15_window(V9X_S15_TEXTURE_TARGET_AT + index * 4ul) =
            V9X_S15_DRAW_FILL;
        *v9x_s15_window(V9X_S15_TEXTURE_AT + index * 4ul) =
            V9X_S15_TEXTURE_SEED + index * V9X_S15_TEXTURE_STEP;
    }

    for (index = 0ul; index < sizeof(draw) / sizeof(DWORD); ++index) {
        ((DWORD *)&draw)[index] = 0ul;
    }
    draw.target_low = v9x_s15_window_low + V9X_S15_TEXTURE_TARGET_AT;
    draw.target_high = v9x_s15_gpu_high;
    draw.pitch_pixels = V9X_S15_DRAW_WIDTH;
    draw.height = V9X_S15_DRAW_HEIGHT;
    draw.format = V9X_VI_CB_FORMAT_8_8_8_8;
    draw.vs_low = v9x_s15_window_low + V9X_S15_TEXTURE_VS_AT;
    draw.ps_low = v9x_s15_window_low + V9X_S15_TEXTURE_PS_AT;
    draw.shader_high = v9x_s15_gpu_high;
    draw.vertex_low = v9x_s15_window_low + V9X_S15_TEXTURE_VERTEX_AT;
    draw.vertex_high = v9x_s15_gpu_high;
    draw.vertex_count = 6ul;
    draw.fence_low = v9x_s15_window_low + V9X_S15_TEXTURE_FENCE_AT;
    draw.fence_high = v9x_s15_gpu_high;
    draw.fence_value = V9X_S15_TEXTURE_FENCE_VALUE;
    draw.texture_low = v9x_s15_window_low + V9X_S15_TEXTURE_AT;
    draw.texture_high = v9x_s15_gpu_high;
    draw.texture_width = V9X_S15_DRAW_WIDTH;
    draw.texture_height = V9X_S15_DRAW_HEIGHT;
    draw.texture_pitch = V9X_S15_DRAW_WIDTH;
    draw.ps_vgprs = V9X_VI_TEXTURE_PS_VGPRS;
    v9x_vi_pm4_init(&stream, dwords, V9X_S15_DRAW_STREAM_DWORDS);
    stream.gfx9 = 1ul;
    if (v9x_vi_3d_tl_draw(&stream, &draw) != V9X_STATUS_OK) {
        v9x_s15_log_text(log, "Result=TEXTURE-NOT-BUILT\r\n");
        return;
    }
    v9x_s15_log_hex(log, "StreamDwords=", stream.count);

    for (index = 0ul; index < stream.count; ++index) {
        DWORD at = (v9x_s15_cp_wptr + index) &
                   (V9X_GFX9_CP_RING_DWORDS - 1ul);

        *v9x_s15_window(V9X_S15_CP_RING_AT + at * 4ul) = dwords[index];
    }
    v9x_s15_hdp_flush();
    v9x_s15_cp_wptr += stream.count;
    v9x_s15_write32(V9X_GFX9_CP_RB0_WPTR, v9x_s15_cp_wptr);
    v9x_s15_write32(V9X_GFX9_CP_RB0_WPTR_HI, 0ul);
    for (polls = 1ul; polls <= V9X_S15_FENCE_POLLS; ++polls) {
        if (*v9x_s15_window(V9X_S15_TEXTURE_FENCE_AT) ==
            V9X_S15_TEXTURE_FENCE_VALUE) {
            break;
        }
    }
    v9x_s15_hdp_invalidate();
    v9x_s15_log_hex(log, "Polls=", polls);
    v9x_s15_log_hex(log, "Fence=",
                    *v9x_s15_window(V9X_S15_TEXTURE_FENCE_AT));
    v9x_s15_log_hex(log, "FaultStatus=",
                    v9x_s15_read32(V9X_GFXHUB9_FAULT_STATUS));
    v9x_s15_log_hex(log, "Row0X0=", *v9x_s15_window(V9X_S15_TEXTURE_TARGET_AT));
    v9x_s15_log_hex(log, "Texel0=", V9X_S15_TEXTURE_SEED);

    /* '#' the texel exactly, '.' the fill, '?' anything else. */
    for (y = 0ul; y < V9X_S15_DRAW_HEIGHT; ++y) {
        line[0] = 'R';
        line[1] = 'o';
        line[2] = 'w';
        line[3] = (char)('A' + y);
        line[4] = '=';
        for (x = 0ul; x < V9X_S15_DRAW_WIDTH; ++x) {
            DWORD at = y * V9X_S15_DRAW_WIDTH + x;
            DWORD pixel = *v9x_s15_window(V9X_S15_TEXTURE_TARGET_AT +
                                          at * 4ul);

            if (pixel == V9X_S15_TEXTURE_SEED + at * V9X_S15_TEXTURE_STEP) {
                line[5ul + x] = '#';
                continue;
            }
            line[5ul + x] = pixel == V9X_S15_DRAW_FILL ? '.' : '?';
            if (bad++ == 0ul) {
                first_bad = (y << 16) | x;
                first_bad_value = pixel;
            }
        }
        line[5ul + V9X_S15_DRAW_WIDTH] = '\r';
        line[6ul + V9X_S15_DRAW_WIDTH] = '\n';
        line[7ul + V9X_S15_DRAW_WIDTH] = '\0';
        v9x_s15_log_text(log, line);
    }
    v9x_s15_log_hex(log, "Bad=", bad);
    v9x_s15_log_hex(log, "FirstBadYX=", first_bad);
    v9x_s15_log_hex(log, "FirstBadValue=", first_bad_value);
    if (polls > V9X_S15_FENCE_POLLS) {
        v9x_s15_modify32(V9X_GFX9_CP_ME_CNTL, 0ul, V9X_GFX9_CP_HALTS);
        v9x_s15_cp_running = 0;
        v9x_s15_log_text(log, "Result=TEXTURE-TIMEOUT-HALTED\r\n");
    } else if (bad == 0ul) {
        v9x_s15_log_text(log, "Result=TEXTURE-OK\r\n");
        /* Z24 whatever Z16's buffer showed, unless Z16 halted the CP. */
        v9x_s15_draw_depth(log, 0ul);
        if (v9x_s15_cp_running) {
            v9x_s15_draw_depth(log, 1ul);
        }
        if (v9x_s15_cp_running) {
            v9x_s15_draw_isolation(log);
        }
    } else {
        v9x_s15_log_text(log, "Result=TEXTURE-WRONG\r\n");
    }
}

/* One TL vertex at depth z (float bits), colour flat. */
static void v9x_s15_tl_vertex_z(DWORD at, DWORD x, DWORD y, DWORD z,
                                DWORD colour)
{
    v9x_s15_tl_vertex(at, x, y, colour);
    *v9x_s15_window(at + 8ul) = z;
}

/* A rectangle as two triangles at depth z, six vertices from at, in
 * v9x_s15_draw_texture's order. */
static void v9x_s15_depth_rect(DWORD at, DWORD x0, DWORD x1, DWORD z,
                               DWORD colour)
{
    v9x_s15_tl_vertex_z(at + 0ul, x0, 0ul, z, colour);
    v9x_s15_tl_vertex_z(at + 32ul, x1, 0ul, z, colour);
    v9x_s15_tl_vertex_z(at + 64ul, x0, V9X_S15_FLOAT_16, z, colour);
    v9x_s15_tl_vertex_z(at + 96ul, x1, 0ul, z, colour);
    v9x_s15_tl_vertex_z(at + 128ul, x1, V9X_S15_FLOAT_16, z, colour);
    v9x_s15_tl_vertex_z(at + 160ul, x0, V9X_S15_FLOAT_16, z, colour);
}

/* The sloped rectangle: z 0 at the top left, 0.5 at the top right and
 * the bottom left, 1.0 at the bottom right, one plane; red. */
static void v9x_s15_depth_slope(DWORD at)
{
    v9x_s15_tl_vertex_z(at + 0ul, 0ul, 0ul, 0ul, V9X_S15_DEPTH_RED);
    v9x_s15_tl_vertex_z(at + 32ul, V9X_S15_FLOAT_64, 0ul, V9X_S15_FLOAT_HALF,
                        V9X_S15_DEPTH_RED);
    v9x_s15_tl_vertex_z(at + 64ul, 0ul, V9X_S15_FLOAT_16, V9X_S15_FLOAT_HALF,
                        V9X_S15_DEPTH_RED);
    v9x_s15_tl_vertex_z(at + 96ul, V9X_S15_FLOAT_64, 0ul, V9X_S15_FLOAT_HALF,
                        V9X_S15_DEPTH_RED);
    v9x_s15_tl_vertex_z(at + 128ul, V9X_S15_FLOAT_64, V9X_S15_FLOAT_16,
                        V9X_S15_FLOAT_ONE, V9X_S15_DEPTH_RED);
    v9x_s15_tl_vertex_z(at + 160ul, 0ul, V9X_S15_FLOAT_16, V9X_S15_FLOAT_HALF,
                        V9X_S15_DEPTH_RED);
}

/*
 * One element of the SW_4KB_Z depth surface at DEPTH_AT: the 16-bit
 * sample, or the 32-bit cell's low 24 bits.
 */
static DWORD v9x_s15_depth_sample(DWORD z24, DWORD pitch, DWORD x, DWORD y)
{
    DWORD offset = v9x_gfx9_zorder_offset(z24 != 0ul ? 2ul : 1ul, pitch, x,
                                          y);
    DWORD cell = *v9x_s15_window(V9X_S15_DEPTH_AT + (offset & ~3ul));

    if (z24 != 0ul) {
        return cell & V9X_S15_Z24_MASK;
    }
    return (cell >> ((offset & 2ul) * 8ul)) & 0xfffful;
}

/*
 * The depth draw (z24 0: Z16, else Z24 in 32-bit cells), after texture
 * passed: the TL VS and Gouraud PS with v9x_vi_3d_tl_draw's GFX9 depth in
 * SW_4KB_Z (gfx9_zorder.h, ported from addrlib). Z cleared to 1.0, then in
 * one draw, LESS with writes, the sloped red rectangle and a blue one over
 * the target at 0.5. At pixel centres the slope is n/256 with
 * n = 2x + 8y + 5, always odd, so red holds where n < 128 and blue
 * elsewhere, and the buffer holds min(n/256, 0.5): no row has a depth
 * like another's, so a row the layout puts in the wrong place shows. Every
 * element of the aligned surface is read through the equation (rows 16-31
 * must keep the clear), and the rest of the cleared span must too.
 * Returns nonzero when colour and depth are right.
 */
static int v9x_s15_draw_depth(HANDLE log, DWORD z24)
{
    static v9x_u32 shader[V9X_VI_TL_VS_DWORDS + V9X_VI_GOURAUD_PS_DWORDS];
    static v9x_u32 dwords[V9X_S15_DRAW_STREAM_DWORDS];
    struct v9x_vi_pm4 stream;
    struct v9x_vi_tl_draw draw;
    DWORD count;
    DWORD index;
    DWORD polls;
    DWORD x;
    DWORD y;
    DWORD fence = z24 != 0ul ? V9X_S15_DEPTH_FENCE_Z24
                             : V9X_S15_DEPTH_FENCE_Z16;
    DWORD pitch = 0ul;
    DWORD aligned_height = 0ul;
    DWORD surface_bytes = 0ul;
    DWORD colour_bad = 0ul;
    DWORD depth_bad = 0ul;
    DWORD outside_bad = 0ul;
    DWORD worst = 0ul;
    DWORD first_depth_bad = 0xfffffffful;
    DWORD first_depth_value = 0ul;
    char line[V9X_S15_DRAW_WIDTH + 8];

    v9x_s15_log_text(log, z24 != 0ul ? "[CezanneDepthZ24]\r\n"
                                     : "[CezanneDepthZ16]\r\n");
    count = v9x_vi_shader_tl_vs_gfx9(shader);
    for (index = 0ul; index < count; ++index) {
        *v9x_s15_window(V9X_S15_DEPTH_VS_AT + index * 4ul) = shader[index];
    }
    count = v9x_vi_shader_gouraud_ps(shader);
    for (index = 0ul; index < count; ++index) {
        *v9x_s15_window(V9X_S15_DEPTH_PS_AT + index * 4ul) = shader[index];
    }
    if (v9x_gfx9_zorder_surface(z24 != 0ul ? 2ul : 1ul, V9X_S15_DRAW_WIDTH,
                                V9X_S15_DRAW_HEIGHT, &pitch, &aligned_height,
                                &surface_bytes) == V9X_FALSE ||
        surface_bytes > V9X_S15_DEPTH_MAP_DWORDS * 4ul) {
        v9x_s15_log_text(log, "Result=DEPTH-NO-SURFACE\r\n");
        return 0;
    }
    v9x_s15_log_hex(log, "Pitch=", pitch);
    v9x_s15_log_hex(log, "AlignedHeight=", aligned_height);
    v9x_s15_log_hex(log, "SurfaceBytes=", surface_bytes);
    v9x_s15_depth_slope(V9X_S15_DEPTH_VERTEX_AT);
    v9x_s15_depth_rect(V9X_S15_DEPTH_VERTEX_AT + 192ul, 0ul,
                       V9X_S15_FLOAT_64, V9X_S15_FLOAT_HALF,
                       V9X_S15_DEPTH_BLUE);
    *v9x_s15_window(V9X_S15_DEPTH_FENCE_AT) = 0ul;
    for (index = 0ul; index < V9X_S15_DRAW_WIDTH * V9X_S15_DRAW_HEIGHT;
         ++index) {
        *v9x_s15_window(V9X_S15_DEPTH_TARGET_AT + index * 4ul) =
            V9X_S15_DRAW_FILL;
    }
    for (index = 0ul; index < V9X_S15_DEPTH_MAP_DWORDS; ++index) {
        *v9x_s15_window(V9X_S15_DEPTH_AT + index * 4ul) =
            V9X_S15_DEPTH_CLEAR;
    }

    for (index = 0ul; index < sizeof(draw) / sizeof(DWORD); ++index) {
        ((DWORD *)&draw)[index] = 0ul;
    }
    draw.target_low = v9x_s15_window_low + V9X_S15_DEPTH_TARGET_AT;
    draw.target_high = v9x_s15_gpu_high;
    draw.pitch_pixels = V9X_S15_DRAW_WIDTH;
    draw.height = V9X_S15_DRAW_HEIGHT;
    draw.format = V9X_VI_CB_FORMAT_8_8_8_8;
    draw.vs_low = v9x_s15_window_low + V9X_S15_DEPTH_VS_AT;
    draw.ps_low = v9x_s15_window_low + V9X_S15_DEPTH_PS_AT;
    draw.shader_high = v9x_s15_gpu_high;
    draw.vertex_low = v9x_s15_window_low + V9X_S15_DEPTH_VERTEX_AT;
    draw.vertex_high = v9x_s15_gpu_high;
    draw.vertex_count = 12ul;
    draw.fence_low = v9x_s15_window_low + V9X_S15_DEPTH_FENCE_AT;
    draw.fence_high = v9x_s15_gpu_high;
    draw.fence_value = fence;
    draw.depth_low = v9x_s15_window_low + V9X_S15_DEPTH_AT;
    draw.depth_high = v9x_s15_gpu_high;
    draw.depth_func = V9X_VI_ZFUNC_LESS;
    draw.depth_write = 1ul;
    draw.depth_pitch = pitch;
    draw.depth_height = aligned_height;
    draw.depth_32 = z24;
    v9x_vi_pm4_init(&stream, dwords, V9X_S15_DRAW_STREAM_DWORDS);
    stream.gfx9 = 1ul;
    if (v9x_vi_3d_tl_draw(&stream, &draw) != V9X_STATUS_OK) {
        v9x_s15_log_text(log, "Result=DEPTH-NOT-BUILT\r\n");
        return 0;
    }
    v9x_s15_log_hex(log, "StreamDwords=", stream.count);

    for (index = 0ul; index < stream.count; ++index) {
        DWORD at = (v9x_s15_cp_wptr + index) &
                   (V9X_GFX9_CP_RING_DWORDS - 1ul);

        *v9x_s15_window(V9X_S15_CP_RING_AT + at * 4ul) = dwords[index];
    }
    v9x_s15_hdp_flush();
    v9x_s15_cp_wptr += stream.count;
    v9x_s15_write32(V9X_GFX9_CP_RB0_WPTR, v9x_s15_cp_wptr);
    v9x_s15_write32(V9X_GFX9_CP_RB0_WPTR_HI, 0ul);
    for (polls = 1ul; polls <= V9X_S15_FENCE_POLLS; ++polls) {
        if (*v9x_s15_window(V9X_S15_DEPTH_FENCE_AT) == fence) {
            break;
        }
    }
    v9x_s15_hdp_invalidate();
    v9x_s15_log_hex(log, "Polls=", polls);
    v9x_s15_log_hex(log, "Fence=", *v9x_s15_window(V9X_S15_DEPTH_FENCE_AT));
    v9x_s15_log_hex(log, "FaultStatus=",
                    v9x_s15_read32(V9X_GFXHUB9_FAULT_STATUS));

    /* 'R' red where n < 128, 'B' blue elsewhere, '.' the fill, '?'
     * anything else. Exact: flat colours. */
    for (y = 0ul; y < V9X_S15_DRAW_HEIGHT; ++y) {
        line[0] = 'R';
        line[1] = 'o';
        line[2] = 'w';
        line[3] = (char)('A' + y);
        line[4] = '=';
        for (x = 0ul; x < V9X_S15_DRAW_WIDTH; ++x) {
            DWORD pixel = *v9x_s15_window(V9X_S15_DEPTH_TARGET_AT +
                                          (y * V9X_S15_DRAW_WIDTH + x) * 4ul);
            int red = 2ul * x + 8ul * y + 5ul < V9X_S15_SLOPE_HALF;

            if (pixel == (red ? V9X_S15_DEPTH_RED : V9X_S15_DEPTH_BLUE)) {
                line[5ul + x] = red ? 'R' : 'B';
                continue;
            }
            line[5ul + x] = pixel == V9X_S15_DRAW_FILL ? '.' : '?';
            ++colour_bad;
        }
        line[5ul + V9X_S15_DRAW_WIDTH] = '\r';
        line[6ul + V9X_S15_DRAW_WIDTH] = '\n';
        line[7ul + V9X_S15_DRAW_WIDTH] = '\0';
        v9x_s15_log_text(log, line);
    }

    /* Every element of the aligned surface through the equation: drawn
     * rows within the tolerance of min(n/256, 0.5), the rest the clear. */
    for (y = 0ul; y < aligned_height; ++y) {
        for (x = 0ul; x < pitch; ++x) {
            DWORD got = v9x_s15_depth_sample(z24, pitch, x, y);
            DWORD n = 2ul * x + 8ul * y + 5ul;
            DWORD want;
            DWORD error;

            if (y >= V9X_S15_DRAW_HEIGHT || x >= V9X_S15_DRAW_WIDTH) {
                want = z24 != 0ul ? V9X_S15_Z24_MASK : 0xfffful;
            } else if (n > V9X_S15_SLOPE_HALF) {
                want = z24 != 0ul ? V9X_S15_Z24_HALF : V9X_S15_Z16_HALF;
            } else if (z24 != 0ul) {
                want = (n * V9X_S15_Z24_MASK + 128ul) / 256ul;
            } else {
                want = (n * 0xfffful + 128ul) / 256ul;
            }
            error = got > want ? got - want : want - got;
            if (y < V9X_S15_DRAW_HEIGHT && x < V9X_S15_DRAW_WIDTH &&
                error > worst) {
                worst = error;
            }
            if (error > (z24 != 0ul ? V9X_S15_Z24_TOLERANCE
                                    : V9X_S15_Z16_TOLERANCE) &&
                depth_bad++ == 0ul) {
                first_depth_bad = (y << 16) | x;
                first_depth_value = got;
            }
        }
    }
    /* Past the surface, the cleared span must be untouched. */
    for (index = surface_bytes / 4ul; index < V9X_S15_DEPTH_MAP_DWORDS;
         ++index) {
        if (*v9x_s15_window(V9X_S15_DEPTH_AT + index * 4ul) !=
            V9X_S15_DEPTH_CLEAR) {
            ++outside_bad;
        }
    }
    v9x_s15_log_hex(log, "DepthX0Y0=", v9x_s15_depth_sample(z24, pitch, 0ul,
                                                            0ul));
    v9x_s15_log_hex(log, "DepthX0Y15=", v9x_s15_depth_sample(z24, pitch, 0ul,
                                                             15ul));
    v9x_s15_log_hex(log, "DepthX63Y0=", v9x_s15_depth_sample(z24, pitch,
                                                             63ul, 0ul));
    v9x_s15_log_hex(log, "WorstError=", worst);
    v9x_s15_log_hex(log, "ColourBad=", colour_bad);
    v9x_s15_log_hex(log, "DepthBad=", depth_bad);
    v9x_s15_log_hex(log, "FirstDepthBadYX=", first_depth_bad);
    v9x_s15_log_hex(log, "FirstDepthBadValue=", first_depth_value);
    v9x_s15_log_hex(log, "OutsideBad=", outside_bad);
    depth_bad += outside_bad;
    if (polls > V9X_S15_FENCE_POLLS) {
        v9x_s15_modify32(V9X_GFX9_CP_ME_CNTL, 0ul, V9X_GFX9_CP_HALTS);
        v9x_s15_cp_running = 0;
        v9x_s15_log_text(log, "Result=DEPTH-TIMEOUT-HALTED\r\n");
        return 0;
    }
    if (colour_bad == 0ul && depth_bad == 0ul) {
        v9x_s15_log_text(log, "Result=DEPTH-OK\r\n");
        return 1;
    }
    v9x_s15_log_text(log, colour_bad == 0ul
                              ? "Result=DEPTH-COLOUR-OK-BUFFER-WRONG\r\n"
                              : "Result=DEPTH-WRONG\r\n");
    return 0;
}

/* ---- SDMA0 ---------------------------------------------------------- */

/* The write pointer as SDMA 4 takes it: bytes since the ring was started,
 * never wrapped (v9x_sdma41_wptr says why). */
static void v9x_s15_kick(void)
{
    v9x_u32 low;
    v9x_u32 high;

    v9x_wc_drain();
    v9x_s15_hdp_flush();
    v9x_sdma41_wptr(v9x_s15_laps, v9x_s15_wptr, &low, &high);
    v9x_s15_write32(V9X_S15_SDMA0_RB_WPTR, low);
    v9x_s15_write32(V9X_S15_SDMA0_RB_WPTR_HI, high);
}

static int v9x_s15_poll_idle(DWORD reads)
{
    while (reads-- != 0ul) {
        if (v9x_s15_fence_dword() == v9x_s15_sequence) {
            v9x_s15_outstanding = 0ul;
            return 1;
        }
    }
    return 0;
}

/* eng_vi.c's submission: count dwords, a fence with the next sequence
 * number, NOPs to the 16-dword boundary (SDMA 4 needs 8); at the ring's
 * end the rest is NOPs and the position goes back to 0, but the pointer
 * the engine is given keeps counting: one more lap. Nonzero on success. */
static int v9x_s15_submit(const v9x_u32 *dwords, DWORD count)
{
    volatile DWORD *ring = v9x_s15_ring();
    v9x_u32 fence[V9X_VI_SDMA_FENCE_DWORDS];
    DWORD total;
    DWORD needed;
    DWORD tail;
    DWORD index;

    if (count > V9X_S15_STAGE_DWORDS) {
        return 0;
    }
    total = count + V9X_VI_SDMA_FENCE_DWORDS;
    needed = total + v9x_vi_sdma_pad(total);
    tail = v9x_s15_wptr + needed > V9X_VI_SDMA_RING_DWORDS ?
           V9X_VI_SDMA_RING_DWORDS - v9x_s15_wptr : 0ul;
    /* Never a whole lap the engine has not read: its pointers would be
     * equal again, which says empty (V9X_EG_DMA_RING_FULL). */
    if (V9X_EG_DMA_RING_FULL(v9x_s15_outstanding, tail + needed,
                             V9X_VI_SDMA_RING_DWORDS) &&
        !v9x_s15_poll_idle(V9X_S15_WAIT_SPINS)) {
        return 0;
    }
    if (tail != 0ul) {
        if (!v9x_s15_poll_idle(V9X_S15_WAIT_SPINS)) {
            return 0;
        }
        while (v9x_s15_wptr < V9X_VI_SDMA_RING_DWORDS) {
            ring[v9x_s15_wptr++] = V9X_VI_SDMA_NOP;
        }
        v9x_s15_wptr = 0ul;
        v9x_s15_outstanding += tail;
        ++v9x_s15_laps;
        v9x_s15_kick();
    }
    for (index = 0ul; index < count; ++index) {
        ring[v9x_s15_wptr + index] = dwords[index];
    }
    (void)v9x_vi_sdma_fence(v9x_s15_window_low + V9X_S15_SDMA_AT +
                            V9X_VI_SDMA_FENCE_OFFSET,
                            v9x_s15_gpu_high, v9x_s15_sequence + 1ul, fence);
    for (index = 0ul; index < V9X_VI_SDMA_FENCE_DWORDS; ++index) {
        ring[v9x_s15_wptr + count + index] = fence[index];
    }
    for (index = v9x_s15_wptr + total;
         (index % V9X_VI_SDMA_ALIGN_DWORDS) != 0ul; ++index) {
        ring[index] = V9X_VI_SDMA_NOP;
    }
    ++v9x_s15_sequence;
    v9x_s15_wptr = v9x_vi_sdma_ring_advance(v9x_s15_wptr, total);
    v9x_s15_outstanding += needed;
    /* Ending exactly at the ring's end leaves the position at 0. */
    if (v9x_s15_wptr == 0ul) {
        ++v9x_s15_laps;
    }
    v9x_s15_kick();
    if (v9x_s15_wptr == 0ul && !v9x_s15_poll_idle(V9X_S15_WAIT_SPINS)) {
        return 0;
    }
    return 1;
}

static int v9x_s15_validated(void)
{
    return v9x_s15_ready() &&
        (v9x_hal->engine.flags & V9X_DD_ENGINE_STATUS_VALIDATED) != 0ul;
}

/* sdma_v4_0_gfx_stop and sdma_v4_0_enable(false): ring and IBs off, then
 * halted. */
static void v9x_s15_halt(void)
{
    v9x_s15_modify32(V9X_S15_SDMA0_RB_CNTL, V9X_S15_RB_ENABLE, 0ul);
    v9x_s15_modify32(V9X_S15_SDMA0_IB_CNTL, V9X_S15_IB_ENABLE, 0ul);
    v9x_s15_modify32(V9X_S15_SDMA0_F32_CNTL, 0ul, V9X_S15_F32_HALT);
}

/* The golden settings, then sdma_v4_0_gfx_resume for the gfx ring with
 * the PSP's microcode loaded, in the order the probe ran at boot 62: no
 * doorbell, no write-pointer polling, the read pointer written back, then
 * ring and IBs on, UTC L1 on and the unhalt. */
static void v9x_s15_start(void)
{
    DWORD ring_low;
    DWORD rb_cntl;
    unsigned int index;

    v9x_s15_halt();
    for (index = 0u; index < V9X_S15_GOLDEN_COUNT; ++index) {
        if (v9x_s15_golden[index][1] == 0xfffffffful) {
            v9x_s15_write32(v9x_s15_golden[index][0],
                            v9x_s15_golden[index][2]);
        } else {
            v9x_s15_modify32(v9x_s15_golden[index][0],
                             v9x_s15_golden[index][1],
                             v9x_s15_golden[index][2] &
                                 v9x_s15_golden[index][1]);
        }
    }

    ring_low = v9x_s15_window_low + V9X_S15_SDMA_AT;
    v9x_s15_write32(V9X_S15_SDMA0_SEM_WAIT_FAIL, 0ul);
    rb_cntl = (v9x_s15_read32(V9X_S15_SDMA0_RB_CNTL) &
               ~(V9X_S15_RB_SIZE_MASK | V9X_S15_RB_ENABLE)) |
              (V9X_VI_SDMA_RING_LOG2_DWORDS << V9X_S15_RB_SIZE_SHIFT) |
              V9X_S15_RPTR_WRITEBACK;
    v9x_s15_write32(V9X_S15_SDMA0_RB_CNTL, rb_cntl);
    v9x_s15_write32(V9X_S15_SDMA0_RB_RPTR, 0ul);
    v9x_s15_write32(V9X_S15_SDMA0_RB_RPTR_HI, 0ul);
    v9x_s15_write32(V9X_S15_SDMA0_RB_WPTR, 0ul);
    v9x_s15_write32(V9X_S15_SDMA0_RB_WPTR_HI, 0ul);
    v9x_s15_write32(V9X_S15_SDMA0_RPTR_ADDR_HI, v9x_s15_gpu_high);
    v9x_s15_write32(V9X_S15_SDMA0_RPTR_ADDR_LO,
                    (ring_low + V9X_VI_SDMA_WRITEBACK_OFFSET) & ~3ul);
    /* RB_BASE is the ring's address >> 8, RB_BASE_HI the rest >> 40. */
    v9x_s15_write32(V9X_S15_SDMA0_RB_BASE,
                    (ring_low >> 8) | (v9x_s15_gpu_high << 24));
    v9x_s15_write32(V9X_S15_SDMA0_RB_BASE_HI, v9x_s15_gpu_high >> 8);
    v9x_s15_write32(V9X_S15_SDMA0_MINOR_PTR, 1ul);
    v9x_s15_modify32(V9X_S15_SDMA0_DOORBELL, V9X_S15_DOORBELL_ENABLE, 0ul);
    v9x_s15_write32(V9X_S15_SDMA0_RB_WPTR, 0ul);
    v9x_s15_write32(V9X_S15_SDMA0_RB_WPTR_HI, 0ul);
    v9x_s15_write32(V9X_S15_SDMA0_MINOR_PTR, 0ul);
    v9x_s15_modify32(V9X_S15_SDMA0_WPTR_POLL, V9X_S15_POLL_ENABLE, 0ul);
    v9x_s15_hdp_flush();
    v9x_s15_write32(V9X_S15_SDMA0_RB_CNTL, rb_cntl | V9X_S15_RB_ENABLE);
    v9x_s15_modify32(V9X_S15_SDMA0_IB_CNTL, 0ul, V9X_S15_IB_ENABLE);
    v9x_s15_modify32(V9X_S15_SDMA0_CNTL, 0ul, V9X_S15_UTC_L1_ENABLE);
    v9x_s15_modify32(V9X_S15_SDMA0_F32_CNTL, V9X_S15_F32_HALT, 0ul);
}

/*
 * Once per mode: the window must be this chip's and lie where the layout
 * expects, the firmware in (once a session), SDMA0 started and a fence
 * run through its ring. Any refusal leaves the engine unclaimed and
 * DirectDraw on the CPU.
 */
static int v9x_s15_validate(void)
{
    struct v9x_soc15_addr base;
    DWORD memsize;
    DWORD fb_base;
    DWORD fb_offset;
    DWORD heap_offset;

    if (!v9x_s15_ready()) {
        return 0;
    }
    if ((v9x_hal->engine.flags & V9X_DD_ENGINE_STATUS_VALIDATED) != 0ul) {
        return 1;
    }
    memsize = v9x_s15_read32(V9X_S15_CONFIG_MEMSIZE);
    if (memsize < V9X_S15_MEMSIZE_MIN_MIB ||
        memsize > V9X_S15_MEMSIZE_MAX_MIB) {
        return 0;
    }

    /* The heap must end below the TMR, which the PSP owns from SETUP_TMR
     * on, and the window above both: 240 MiB plus 4 MiB is inside BAR0's
     * 256 MiB and inside a carve-out of at least 256 MiB. */
    heap_offset = v9x_hal->fb.physical_base & V9X_S15_BAR0_OFFSET_MASK;
    if (heap_offset > V9X_S15_TMR_OFFSET ||
        v9x_hal->fb.vram_bytes > V9X_S15_TMR_OFFSET - heap_offset) {
        return 0;
    }

    /* The carve-out's GPU address: the window's must not carry into the
     * high half, so one high half serves the heap and the window. */
    fb_base = v9x_s15_read32(V9X_S15_FB_LOCATION_BASE);
    fb_offset = v9x_s15_read32(V9X_S15_FB_OFFSET);
    if (fb_base == 0ul || fb_base == 0xfffffffful || fb_offset == 0ul ||
        fb_offset == 0xfffffffful) {
        return 0;
    }
    v9x_soc15_vram_mc(fb_base, V9X_S15_WINDOW_OFFSET + V9X_S15_WINDOW_BYTES,
                      &base);
    v9x_s15_gpu_high = base.hi;
    v9x_soc15_vram_mc(fb_base, 0ul, &base);
    if (base.hi != v9x_s15_gpu_high) {
        return 0;
    }
    v9x_s15_heap_low = base.lo + heap_offset;
    v9x_s15_window_low = base.lo + V9X_S15_WINDOW_OFFSET;

    if (!v9x_s15_firmware(fb_base, fb_offset)) {
        return 0;
    }

    /* The fence dword starts unlike the sequence number, so a fence the
     * engine never writes cannot read as landed. */
    v9x_s15_wptr = 0ul;
    v9x_s15_outstanding = 0ul;
    v9x_s15_laps = 0ul;
    v9x_s15_sequence = 0ul;
    v9x_s15_ring()[V9X_VI_SDMA_FENCE_OFFSET / 4ul] = 0xfffffffful;
    v9x_s15_start();

    if (!v9x_s15_submit(0, 0ul) || !v9x_s15_poll_idle(V9X_S15_WAIT_SPINS)) {
        v9x_s15_halt();
        return 0;
    }
    v9x_s15_dirty = 0;
    v9x_hal->engine.flags |= V9X_DD_ENGINE_STATUS_VALIDATED;

    /* The CP's ring test, once a session, with SDMA0 idle; at every later
     * start, the check of the CP it left running. Neither changes what the
     * engine claims. */
    if ((v9x_hal->engine_firmware & V9X_DD_FIRMWARE_CP_TRIED) != 0ul) {
        v9x_s15_cp_check();
    } else {
        v9x_s15_cp_test(fb_offset);
    }
    return 1;
}

/* The first timeout's state, beside the fault trace: SDMA0's registers. */
static void v9x_s15_write_record(void)
{
    HANDLE file;

    file = v9x_debug_file(V9X_S15_DMA_LOG_PATH, FILE_SHARE_READ, CREATE_ALWAYS,
                          FILE_ATTRIBUTE_NORMAL);
    if (file == INVALID_HANDLE_VALUE) {
        return;
    }
    v9x_s15_log_text(file, "[CezanneSdma]\r\n");
    v9x_s15_log_hex(file, "WptrBytes=", v9x_s15_wptr * 4ul);
    v9x_s15_log_hex(file, "Laps=", v9x_s15_laps);
    v9x_s15_log_hex(file, "Sequence=", v9x_s15_sequence);
    v9x_s15_log_hex(file, "FenceDword=", v9x_s15_fence_dword());
    v9x_s15_log_hex(file, "WritebackRptr=",
                    v9x_s15_ring()[V9X_VI_SDMA_WRITEBACK_OFFSET / 4ul]);
    v9x_s15_log_hex(file, "SDMA0_GFX_RB_RPTR=",
                    v9x_s15_read32(V9X_S15_SDMA0_RB_RPTR));
    v9x_s15_log_hex(file, "SDMA0_GFX_RB_WPTR=",
                    v9x_s15_read32(V9X_S15_SDMA0_RB_WPTR));
    v9x_s15_log_hex(file, "SDMA0_GFX_RB_CNTL=",
                    v9x_s15_read32(V9X_S15_SDMA0_RB_CNTL));
    v9x_s15_log_hex(file, "SDMA0_GFX_RB_BASE=",
                    v9x_s15_read32(V9X_S15_SDMA0_RB_BASE));
    v9x_s15_log_hex(file, "SDMA0_F32_CNTL=",
                    v9x_s15_read32(V9X_S15_SDMA0_F32_CNTL));
    v9x_s15_log_hex(file, "SDMA0_STATUS_REG=",
                    v9x_s15_read32(V9X_S15_SDMA0_STATUS_REG));
    v9x_s15_log_hex(file, "SDMA0_CNTL=", v9x_s15_read32(V9X_S15_SDMA0_CNTL));
    v9x_s15_log_hex(file, "GpuHigh=", v9x_s15_gpu_high);
    v9x_s15_log_hex(file, "HeapLow=", v9x_s15_heap_low);
    v9x_s15_log_hex(file, "WindowLow=", v9x_s15_window_low);
    CloseHandle(file);
}

/* A timeout gives the engine up for the rest of the mode, as Carrizo's
 * does: the descriptor is invalidated and DirectDraw falls to the CPU. */
static void v9x_s15_give_up(void)
{
    if (v9x_hal->engine.idle_timeouts++ == 0ul) {
        v9x_s15_write_record();
        v9x_trace_flush_fault(V9X_S15_FAULT_TAG, V9X_S15_SDMA0_RB_RPTR);
    }
    v9x_hal->engine.flags &= ~V9X_DD_ENGINE_VALID;
}

/* SDMA alone idle: vi_cp.c's settle before a CP batch, which must not
 * drain the CP it is submitting to. */
static int v9x_s15_sdma_idle(int wait)
{
    DWORD reads;

    if (!v9x_s15_validate()) {
        return 0;
    }
    if (wait && v9x_fault_injected()) {
        ++v9x_hal->engine.idle_timeouts;
        v9x_trace_flush_fault(V9X_S15_FAULT_TAG, V9X_S15_SDMA0_RB_RPTR);
        return 0;
    }
    reads = wait ? V9X_S15_WAIT_SPINS : V9X_S15_QUICK_READS;
    if (v9x_s15_poll_idle(reads)) {
        if (v9x_s15_dirty) {
            v9x_s15_hdp_flush();
            v9x_s15_hdp_invalidate();
            v9x_s15_dirty = 0;
        }
        return 1;
    }
    if (!wait) {
        return 0;
    }
    v9x_s15_give_up();
    return 0;
}

/*
 * Both engines idle: the graphics CP's batches (vi_cp.c, Direct3D) and
 * SDMA's. A Lock, and DirectDraw's idle poll, must see what either drew.
 * A CP drain that runs out gives the CP up (vi_cp.c), not the engine:
 * DirectDraw goes on on SDMA.
 */
static int v9x_s15_wait_idle(int wait)
{
    if (!v9x_vi_cp_drain(wait) && !wait) {
        return 0;
    }
    return v9x_s15_sdma_idle(wait);
}

/* Every row of a plan into the ring, a stage at a time. The CP's batches
 * are drained first, as eng_vi.c's v9x_vi_after_cp: the copy or fill may
 * read or overwrite what they draw. The next CP batch then syncs its
 * caches, which may hold what SDMA wrote. */
static int v9x_s15_emit(const struct v9x_eg_dma_plan *plan)
{
    v9x_u32 stage[V9X_S15_STAGE_DWORDS];
    DWORD used;
    DWORD row;

    (void)v9x_vi_cp_drain(1);
    v9x_vi_cp_note_dma();
    used = 0ul;
    for (row = 0ul; row < plan->rows; ++row) {
        if (used + V9X_VI_SDMA_ROW_DWORDS_MAX > V9X_S15_STAGE_DWORDS) {
            if (!v9x_s15_submit(stage, used)) {
                return 0;
            }
            used = 0ul;
        }
        used += v9x_sdma41_plan_row(plan, row, v9x_s15_gpu_high,
                                    stage + used);
    }
    if (used != 0ul && !v9x_s15_submit(stage, used)) {
        return 0;
    }
    v9x_s15_dirty = 1;
    v9x_present_note_submission();
    return 1;
}

static int v9x_s15_emit_or_give_up(const struct v9x_eg_dma_plan *plan)
{
    if (v9x_s15_emit(plan)) {
        return V9X_BLT_DONE;
    }
    v9x_s15_give_up();
    return V9X_BLT_BUSY;
}

static int v9x_s15_fill(V9X_DDHAL_BLTDATA *data, DWORD offset,
                        DWORD bytes_per_pixel, int wait)
{
    struct v9x_eg_dma_fill fill;
    struct v9x_eg_dma_plan plan;

    if (!v9x_s15_validate() || data == 0 || data->lpDDDestSurface == 0 ||
        data->lpDDDestSurface->lpGbl == 0 ||
        data->lpDDDestSurface->lpGbl->lPitch <= 0l ||
        data->rDest[2] <= data->rDest[0] ||
        data->rDest[3] <= data->rDest[1] ||
        data->rDest[0] < 0l || data->rDest[1] < 0l) {
        return V9X_BLT_DECLINED;
    }
    fill.gpu_base = v9x_s15_heap_low;
    fill.vram_bytes = v9x_hal->fb.vram_bytes;
    fill.target_offset = offset;
    fill.pitch_bytes = (DWORD)data->lpDDDestSurface->lpGbl->lPitch;
    fill.bytes_per_pixel = bytes_per_pixel;
    fill.left = (DWORD)data->rDest[0];
    fill.top = (DWORD)data->rDest[1];
    fill.width = (DWORD)(data->rDest[2] - data->rDest[0]);
    fill.height = (DWORD)(data->rDest[3] - data->rDest[1]);
    fill.color = data->bltFX.dwFillColor;
    /*
     * A Z buffer is SW_4KB_Z (d3d_vi.c, gfx9_zorder.h): a fill of part of
     * it as rows of bytes would land on the wrong samples. Every depth
     * fill is drawn on the CP, as eng_vi.c's are (v9x_d3d_vi_depth_fill).
     * What that declines comes here only as a fill of the whole of a Z
     * buffer without a stencil plane, every byte of its blocks: the pitch
     * across and the height on the block (a D24S8's plane would be
     * missed). V9XD32's T24 found the masked case missing (boot 213).
     */
    if ((data->lpDDDestSurface->ddsCaps & V9X_DDSCAPS_ZBUFFER) != 0ul) {
        int drawn = v9x_d3d_vi_depth_fill(data->lpDDDestSurface,
                                          data->rDest,
                                          data->bltFX.dwFillColor, 0ul,
                                          wait);
        v9x_u32 z_pitch;
        v9x_u32 z_height;
        v9x_u32 z_bytes;

        if (drawn != V9X_BLT_DECLINED ||
            v9x_d3d_depth_has_stencil(data->lpDDDestSurface) ||
            fill.left != 0ul || fill.top != 0ul ||
            fill.width != (DWORD)data->lpDDDestSurface->lpGbl->wWidth ||
            fill.height != (DWORD)data->lpDDDestSurface->lpGbl->wHeight ||
            v9x_gfx9_zorder_surface(bytes_per_pixel == 4ul ? 2ul : 1ul,
                                    fill.width, fill.height, &z_pitch,
                                    &z_height, &z_bytes) == V9X_FALSE) {
            return drawn;
        }
        fill.width = fill.pitch_bytes / bytes_per_pixel;
        fill.height = z_height;
    }
    if (v9x_eg_dma_plan_fill(&fill, &plan) != V9X_STATUS_OK ||
        v9x_vi_sdma_plan_check(&plan) != V9X_STATUS_OK) {
        return V9X_BLT_DECLINED;
    }
    return v9x_s15_emit_or_give_up(&plan);
}

static int v9x_s15_copy(V9X_DDHAL_BLTDATA *data, DWORD source_offset,
                        DWORD destination_offset, DWORD bytes_per_pixel,
                        int wait)
{
    struct v9x_eg_dma_copy copy;
    struct v9x_eg_dma_plan plan;

    (void)wait;
    if (!v9x_s15_validate() || data == 0 ||
        data->lpDDSrcSurface == 0 || data->lpDDSrcSurface->lpGbl == 0 ||
        data->lpDDDestSurface == 0 || data->lpDDDestSurface->lpGbl == 0 ||
        data->lpDDSrcSurface->lpGbl->lPitch <= 0l ||
        data->lpDDDestSurface->lpGbl->lPitch <= 0l ||
        data->rSrc[2] <= data->rSrc[0] || data->rSrc[3] <= data->rSrc[1] ||
        data->rSrc[0] < 0l || data->rSrc[1] < 0l ||
        data->rDest[0] < 0l || data->rDest[1] < 0l) {
        return V9X_BLT_DECLINED;
    }
    copy.gpu_base = v9x_s15_heap_low;
    copy.vram_bytes = v9x_hal->fb.vram_bytes;
    copy.source_offset = source_offset;
    copy.source_pitch_bytes = (DWORD)data->lpDDSrcSurface->lpGbl->lPitch;
    copy.destination_offset = destination_offset;
    copy.destination_pitch_bytes =
        (DWORD)data->lpDDDestSurface->lpGbl->lPitch;
    copy.bytes_per_pixel = bytes_per_pixel;
    copy.source_left = (DWORD)data->rSrc[0];
    copy.source_top = (DWORD)data->rSrc[1];
    copy.destination_left = (DWORD)data->rDest[0];
    copy.destination_top = (DWORD)data->rDest[1];
    copy.width = (DWORD)(data->rSrc[2] - data->rSrc[0]);
    copy.height = (DWORD)(data->rSrc[3] - data->rSrc[1]);
    if (v9x_eg_dma_plan_copy(&copy, &plan) != V9X_STATUS_OK ||
        v9x_vi_sdma_plan_check(&plan) != V9X_STATUS_OK) {
        return V9X_BLT_DECLINED;
    }
    return v9x_s15_emit_or_give_up(&plan);
}

/* For dcn21_scanout.c: the heap's GPU address and size once the engine is
 * validated and idle, so the frame a flip shows is the frame drawn.
 * Nonzero on success. */
int v9x_soc15_flip_heap(struct v9x_soc15_addr *heap, DWORD *bytes)
{
    if (!v9x_s15_validate()) {
        return 0;
    }
    /* A frame Direct3D drew is the CP's until its fence. */
    (void)v9x_vi_cp_drain(1);
    if (v9x_s15_dirty && !v9x_s15_sdma_idle(1)) {
        return 0;
    }
    heap->lo = v9x_s15_heap_low;
    heap->hi = v9x_s15_gpu_high;
    *bytes = v9x_hal->fb.vram_bytes;
    return 1;
}

/* ---- Phase 5b's isolation draws ------------------------------------ */

/* A vertex of si_shader.h's wide (stride 112) or wide9 (192) layout:
 * sx sy, z 0, rhw 1, then the first colour (diffuse, v0) white, the rest
 * zero. */
static void v9x_s15_wide_vertex(DWORD at, DWORD stride, DWORD x, DWORD y)
{
    DWORD index;

    for (index = 0ul; index < stride; index += 4ul) {
        *v9x_s15_window(at + index) = 0ul;
    }
    *v9x_s15_window(at) = x;
    *v9x_s15_window(at + 4ul) = y;
    *v9x_s15_window(at + 12ul) = V9X_S15_FLOAT_ONE;
    for (index = 16ul; index < 32ul; index += 4ul) {
        *v9x_s15_window(at + index) = V9X_S15_FLOAT_ONE;
    }
}

/* The 64x16 rectangle's six vertices in v9x_s15_draw_texture's order. */
static void v9x_s15_iso_vertices(DWORD stride)
{
    static const DWORD xs[6] = { 0ul, V9X_S15_FLOAT_64, 0ul,
                                 V9X_S15_FLOAT_64, V9X_S15_FLOAT_64, 0ul };
    static const DWORD ys[6] = { 0ul, 0ul, V9X_S15_FLOAT_16,
                                 0ul, V9X_S15_FLOAT_16, V9X_S15_FLOAT_16 };
    DWORD index;

    for (index = 0ul; index < 6ul; ++index) {
        if (stride == V9X_VI_TL_VERTEX_BYTES) {
            v9x_s15_tl_vertex(V9X_S15_ISO_VERTEX_AT + index * stride,
                              xs[index], ys[index], V9X_S15_ISO_WHITE);
        } else {
            v9x_s15_wide_vertex(V9X_S15_ISO_VERTEX_AT + index * stride,
                                stride, xs[index], ys[index]);
        }
    }
}

/*
 * One isolation draw: draw into the 64x16 target filled first, through
 * the ring as the other checks go, its fence polled; logged under
 * section, '#' white, '.' the fill, '?' anything else. Non-zero when
 * every pixel is white; a fence that never lands halts the CP for the
 * session, as the other checks' do.
 */
static int v9x_s15_iso_run(HANDLE log, const char *section,
                           struct v9x_vi_tl_draw *draw, DWORD fence_value)
{
    static v9x_u32 dwords[V9X_S15_DRAW_STREAM_DWORDS];
    struct v9x_vi_pm4 stream;
    DWORD index;
    DWORD polls;
    DWORD x;
    DWORD y;
    DWORD bad = 0ul;
    DWORD first_bad = 0xfffffffful;
    DWORD first_bad_value = 0ul;
    char line[V9X_S15_DRAW_WIDTH + 8];

    v9x_s15_log_text(log, section);
    *v9x_s15_window(V9X_S15_ISO_FENCE_AT) = 0ul;
    for (index = 0ul; index < V9X_S15_DRAW_WIDTH * V9X_S15_DRAW_HEIGHT;
         ++index) {
        *v9x_s15_window(V9X_S15_ISO_TARGET_AT + index * 4ul) =
            V9X_S15_DRAW_FILL;
    }
    draw->target_low = v9x_s15_window_low + V9X_S15_ISO_TARGET_AT;
    draw->target_high = v9x_s15_gpu_high;
    draw->pitch_pixels = V9X_S15_DRAW_WIDTH;
    draw->height = V9X_S15_DRAW_HEIGHT;
    draw->format = V9X_VI_CB_FORMAT_8_8_8_8;
    draw->shader_high = v9x_s15_gpu_high;
    draw->vertex_low = v9x_s15_window_low + V9X_S15_ISO_VERTEX_AT;
    draw->vertex_high = v9x_s15_gpu_high;
    draw->vertex_count = 6ul;
    draw->fence_low = v9x_s15_window_low + V9X_S15_ISO_FENCE_AT;
    draw->fence_high = v9x_s15_gpu_high;
    draw->fence_value = fence_value;
    v9x_vi_pm4_init(&stream, dwords, V9X_S15_DRAW_STREAM_DWORDS);
    stream.gfx9 = 1ul;
    if (v9x_vi_3d_tl_draw(&stream, draw) != V9X_STATUS_OK) {
        v9x_s15_log_text(log, "Result=NOT-BUILT\r\n");
        return 0;
    }
    v9x_s15_log_hex(log, "StreamDwords=", stream.count);
    for (index = 0ul; index < stream.count; ++index) {
        DWORD at = (v9x_s15_cp_wptr + index) &
                   (V9X_GFX9_CP_RING_DWORDS - 1ul);

        *v9x_s15_window(V9X_S15_CP_RING_AT + at * 4ul) = dwords[index];
    }
    v9x_s15_hdp_flush();
    v9x_s15_cp_wptr += stream.count;
    v9x_s15_write32(V9X_GFX9_CP_RB0_WPTR, v9x_s15_cp_wptr);
    v9x_s15_write32(V9X_GFX9_CP_RB0_WPTR_HI, 0ul);
    for (polls = 1ul; polls <= V9X_S15_FENCE_POLLS; ++polls) {
        if (*v9x_s15_window(V9X_S15_ISO_FENCE_AT) == fence_value) {
            break;
        }
    }
    v9x_s15_hdp_invalidate();
    v9x_s15_log_hex(log, "Polls=", polls);
    v9x_s15_log_hex(log, "Fence=", *v9x_s15_window(V9X_S15_ISO_FENCE_AT));
    v9x_s15_log_hex(log, "FaultStatus=",
                    v9x_s15_read32(V9X_GFXHUB9_FAULT_STATUS));
    v9x_s15_log_hex(log, "GrbmStatus=",
                    v9x_s15_read32(V9X_GFX9_GRBM_STATUS));
    v9x_s15_log_hex(log, "CpStat=", v9x_s15_read32(V9X_GFX9_CP_STAT));
    for (y = 0ul; y < V9X_S15_DRAW_HEIGHT; ++y) {
        line[0] = 'R';
        line[1] = 'o';
        line[2] = 'w';
        line[3] = (char)('A' + y);
        line[4] = '=';
        for (x = 0ul; x < V9X_S15_DRAW_WIDTH; ++x) {
            DWORD pixel = *v9x_s15_window(V9X_S15_ISO_TARGET_AT +
                                          (y * V9X_S15_DRAW_WIDTH + x) * 4ul);

            if (pixel == V9X_S15_ISO_WHITE) {
                line[5ul + x] = '#';
                continue;
            }
            line[5ul + x] = pixel == V9X_S15_DRAW_FILL ? '.' : '?';
            if (bad++ == 0ul) {
                first_bad = (y << 16) | x;
                first_bad_value = pixel;
            }
        }
        line[5ul + V9X_S15_DRAW_WIDTH] = '\r';
        line[6ul + V9X_S15_DRAW_WIDTH] = '\n';
        line[7ul + V9X_S15_DRAW_WIDTH] = '\0';
        v9x_s15_log_text(log, line);
    }
    v9x_s15_log_hex(log, "Bad=", bad);
    v9x_s15_log_hex(log, "FirstBadYX=", first_bad);
    v9x_s15_log_hex(log, "FirstBadValue=", first_bad_value);
    if (polls > V9X_S15_FENCE_POLLS) {
        v9x_s15_modify32(V9X_GFX9_CP_ME_CNTL, 0ul, V9X_GFX9_CP_HALTS);
        v9x_s15_cp_running = 0;
        v9x_s15_log_text(log, "Result=TIMEOUT-HALTED\r\n");
        return 0;
    }
    v9x_s15_log_text(log, bad == 0ul ? "Result=OK\r\n" : "Result=WRONG\r\n");
    return 1;
}

/* A draw with nothing set, for the caller to fill. */
static void v9x_s15_iso_clear(struct v9x_vi_tl_draw *draw)
{
    DWORD index;

    for (index = 0ul; index < sizeof(*draw) / sizeof(DWORD); ++index) {
        ((DWORD *)draw)[index] = 0ul;
    }
}

/* Words into the window at, the rest of bytes left zero (past the SQ's
 * prefetch, V9X_VI_CP_SHADER_PAD). */
static void v9x_s15_iso_put(DWORD at, DWORD bytes, const v9x_u32 *words,
                            DWORD count)
{
    DWORD index;

    for (index = 0ul; index < bytes / 4ul; ++index) {
        *v9x_s15_window(at + index * 4ul) = index < count ? words[index] : 0ul;
    }
}

/*
 * The three isolation draws, each only while the last left the CP running
 * (a WRONG result goes on: only a hang ends the chain). ps_2_0's tokens,
 * as test_vi_ps20.c writes them: dcl v0; mov oC0, v0.
 */
static void v9x_s15_draw_isolation(HANDLE log)
{
    static const v9x_u32 tokens[] = {
        0xffff0200ul,
        0x0200001ful, 0x80000000ul, 0x900f0000ul,
        0x02000001ul, 0x800f0800ul, 0x90e40000ul,
        0x0000fffful
    };
    static V9X_SM_INST room[V9X_S15_ISO_PROGRAM_ROOM];
    static v9x_u32 words[V9X_S15_ISO_PS_BYTES / 4ul];
    V9X_SM_PROGRAM program;
    struct v9x_vi_ps20_desc desc;
    struct v9x_vi_ps20_info info;
    struct v9x_vi_tl_draw draw;
    v9x_u32 count = 0ul;
    v9x_u32 where = 0ul;
    DWORD index;

    /* 1: the wide VS, the colour PS. */
    if (v9x_si_shader_wide_vs_gfx9(words, &count) != V9X_STATUS_OK) {
        v9x_s15_log_text(log, "[CezanneWideVs]\r\nResult=VS-NOT-BUILT\r\n");
        return;
    }
    v9x_s15_iso_put(V9X_S15_ISO_VS_AT, 0x200ul, words, count);
    count = v9x_vi_shader_d3d_ps(V9X_VI_PS_COLOUR, 0, words);
    v9x_s15_iso_put(V9X_S15_ISO_PS_AT, V9X_S15_ISO_PS_BYTES, words, count);
    v9x_s15_iso_vertices(V9X_SI_WIDE_VERTEX_BYTES);
    v9x_s15_iso_clear(&draw);
    draw.vs_low = v9x_s15_window_low + V9X_S15_ISO_VS_AT;
    draw.ps_low = v9x_s15_window_low + V9X_S15_ISO_PS_AT;
    draw.vertex_resource = 1ul;
    draw.vertex_stride = V9X_SI_WIDE_VERTEX_BYTES;
    draw.vs_vgprs = V9X_SI_WIDE_VS_VGPRS;
    draw.params = V9X_SI_WIDE_PARAMS;
    if (!v9x_s15_iso_run(log, "[CezanneWideVs]\r\n", &draw,
                         V9X_S15_ISO_FENCE_BASE)) {
        return;
    }

    /* 2: the TL VS, a vi_ps20.c program over a zeroed table. */
    program.inst = room;
    program.room = V9X_S15_ISO_PROGRAM_ROOM;
    if (v9x_sm_parse(tokens, (v9x_u32)(sizeof(tokens) / sizeof(tokens[0])),
                     &program, &where) != V9X_SM_OK) {
        v9x_s15_log_text(log, "[CezannePs20]\r\nResult=NOT-PARSED\r\n");
        return;
    }
    for (index = 0ul; index < sizeof(desc) / sizeof(DWORD); ++index) {
        ((DWORD *)&desc)[index] = 0ul;
    }
    desc.gfx9 = 1ul;
    if (v9x_vi_ps20_build(words, V9X_S15_ISO_PS_BYTES / 4ul -
                                     V9X_VI_CP_SHADER_PAD / 4ul,
                          &program, &desc, &info) != V9X_STATUS_OK) {
        v9x_s15_log_text(log, "[CezannePs20]\r\nResult=PS-NOT-BUILT\r\n");
        return;
    }
    v9x_s15_iso_put(V9X_S15_ISO_PS_AT, V9X_S15_ISO_PS_BYTES, words,
                    info.words);
    for (index = 0ul; index < V9X_VI_PS20_TABLE_DWORDS; ++index) {
        *v9x_s15_window(V9X_S15_ISO_TABLE_AT + index * 4ul) = 0ul;
    }
    count = v9x_vi_shader_tl_vs_gfx9(words);
    v9x_s15_iso_put(V9X_S15_ISO_VS_AT, 0x200ul, words, count);
    v9x_s15_iso_vertices(V9X_VI_TL_VERTEX_BYTES);
    v9x_s15_iso_clear(&draw);
    draw.vs_low = v9x_s15_window_low + V9X_S15_ISO_VS_AT;
    draw.ps_low = v9x_s15_window_low + V9X_S15_ISO_PS_AT;
    draw.ps_vgprs = info.vgprs;
    draw.ps_sgprs = info.sgprs;
    draw.ps_kill = info.kills;
    draw.ps_table_low = v9x_s15_window_low + V9X_S15_ISO_TABLE_AT;
    draw.ps_table_high = v9x_s15_gpu_high;
    v9x_s15_log_hex(log, "Ps20Words=", info.words);
    v9x_s15_log_hex(log, "Ps20Vgprs=", info.vgprs);
    v9x_s15_log_hex(log, "Ps20Sgprs=", info.sgprs);
    v9x_s15_log_hex(log, "Ps20Params=", info.params);
    if (!v9x_s15_iso_run(log, "[CezannePs20]\r\n", &draw,
                         V9X_S15_ISO_FENCE_BASE + 1ul)) {
        return;
    }

    /* 3: the wide9 VS with the same program. */
    if (v9x_si_shader_wide9_vs_gfx9(words, &count) != V9X_STATUS_OK) {
        v9x_s15_log_text(log,
                         "[CezanneWide9Ps20]\r\nResult=VS-NOT-BUILT\r\n");
        return;
    }
    v9x_s15_iso_put(V9X_S15_ISO_VS_AT, 0x200ul, words, count);
    v9x_s15_iso_vertices(V9X_SI_WIDE9_VERTEX_BYTES);
    draw.vs_low = v9x_s15_window_low + V9X_S15_ISO_VS_AT;
    draw.vertex_resource = 1ul;
    draw.vertex_stride = V9X_SI_WIDE9_VERTEX_BYTES;
    draw.vs_vgprs = V9X_SI_WIDE9_VS_VGPRS;
    draw.params = V9X_SI_WIDE9_PARAMS;
    (void)v9x_s15_iso_run(log, "[CezanneWide9Ps20]\r\n", &draw,
                          V9X_S15_ISO_FENCE_BASE + 2ul);
}

/* ---- The graphics CP for vi_cp.c's SOC15 mode (Phase 5) ----------- */

/*
 * The CP's ring is the one the ring test set up and left running: 8 KiB,
 * the write pointer counting on past the ring's end as Linux's 64-bit
 * pointers do on GFX9 (support_64bit_ptrs), the read pointer written back
 * to V9X_S15_CP_RPTR_AT. It is not set up again: a second setup's read
 * pointer reset is unsolved (boots 63-66). vi_cp.c's batches go in through
 * v9x_soc15_cp_put alone; the once-a-session checks above write it before
 * any batch can exist, and the scratch check drains vi_cp.c first.
 */

/* Dwords the CP has not read yet: our write pointer less the written-back
 * read pointer, in the ring's size whichever way the CP counts it. */
static DWORD v9x_s15_cp_pending(void)
{
    v9x_s15_hdp_invalidate();
    return (v9x_s15_cp_wptr - *v9x_s15_window(V9X_S15_CP_RPTR_AT)) &
           (V9X_GFX9_CP_RING_DWORDS - 1ul);
}

/*
 * The CP starts with the engine, and the engine at its first use in a
 * session. Direct3D can be that use: a batch that arrives before any fill,
 * copy or lock starts it here. A passive test refused those batches, and a
 * DirectX 9 program's first one creates its shaders, so they were lost for
 * the program's life (docs\issues\
 * 2026-12-23-cezanne-first-shader-draws-after-boot-missing.md).
 *
 * Only while the CP has not been tried: afterwards the answer is what the
 * trial left, and a mode set's restart stays v9x_s15_validate's callers',
 * whose check writes the ring.
 */
int v9x_soc15_cp_ready(void)
{
    if (!v9x_s15_ready()) {
        return 0;
    }
    if (!v9x_s15_cp_running &&
        (v9x_hal->engine_firmware & V9X_DD_FIRMWARE_CP_TRIED) == 0ul) {
        (void)v9x_s15_validate();
    }
    return v9x_s15_cp_running;
}

/* The heap's and the window's GPU address once the engine is validated
 * with the CP running; zero otherwise. */
int v9x_soc15_cp_addresses(DWORD *high, DWORD *window_low, DWORD *heap_low)
{
    if (!v9x_s15_validate() || !v9x_s15_cp_running) {
        return 0;
    }
    *high = v9x_s15_gpu_high;
    *window_low = v9x_s15_window_low;
    *heap_low = v9x_s15_heap_low;
    return 1;
}

/*
 * count dwords into the ring once there is room, then HDP's flush (the
 * CPU's writes, the batch's vertices and textures among them, reach memory
 * first) and the write pointer. Zero when the CP is not running, the
 * batch is half the ring or more, or no room came within the wait.
 */
int v9x_soc15_cp_put(const v9x_u32 *dwords, DWORD count)
{
    struct v9x_stall_wait stall;
    DWORD pending;
    DWORD index;

    if (!v9x_s15_cp_running || dwords == 0 || count == 0ul ||
        count >= V9X_GFX9_CP_RING_DWORDS / 2ul) {
        return 0;
    }
    /* A CP that still makes room is waited for (stallwait.h). */
    pending = v9x_s15_cp_pending();
    v9x_stall_wait_begin(&stall, pending, V9X_S15_WAIT_SPINS);
    while (V9X_GFX9_CP_RING_DWORDS - 1ul - pending < count) {
        if (!v9x_stall_wait_go_on(&stall, pending)) {
            return 0;
        }
        pending = v9x_s15_cp_pending();
    }
    v9x_wc_drain();
    for (index = 0ul; index < count; ++index) {
        DWORD at = (v9x_s15_cp_wptr + index) &
                   (V9X_GFX9_CP_RING_DWORDS - 1ul);

        *v9x_s15_window(V9X_S15_CP_RING_AT + at * 4ul) = dwords[index];
    }
    v9x_s15_cp_wptr += count;
    v9x_s15_hdp_flush();
    v9x_s15_write32(V9X_GFX9_CP_RB0_WPTR, v9x_s15_cp_wptr);
    v9x_s15_write32(V9X_GFX9_CP_RB0_WPTR_HI, 0ul);
    return 1;
}

/* Before the CPU reads what the CP wrote (a fence): HDP's read cache. */
void v9x_soc15_hdp_invalidate(void)
{
    v9x_s15_hdp_invalidate();
}

/* vi_cp.c gave the CP up: halted, as a failed scratch check leaves it, and
 * no later batch or check goes to it. */
void v9x_soc15_cp_give_up(void)
{
    if (!v9x_s15_ready()) {
        return;
    }
    v9x_s15_modify32(V9X_GFX9_CP_ME_CNTL, 0ul, V9X_GFX9_CP_HALTS);
    v9x_s15_cp_running = 0;
}

/* SDMA's queued work done before a CP batch reads what it wrote, as
 * eng_vi.c's v9x_vi_dma_settle; non-zero also when nothing is queued. */
int v9x_soc15_dma_settle(void)
{
    if (!v9x_s15_dirty) {
        return 1;
    }
    return v9x_s15_sdma_idle(1);
}

/* CANBLT is the non-blocking idle poll. */
static int v9x_s15_can_blt(void)
{
    return v9x_s15_wait_idle(0);
}

/* A D24S8's depth or stencil alone, drawn on the CP as eng_vi.c's are
 * (v9x_d3d_vi_depth_fill); neither SDMA nor the CPU can serve it, the
 * buffer being in Z order. */
static int v9x_s15_fill_masked(V9X_DDHAL_BLTDATA *data, DWORD offset,
                               DWORD mask, int wait)
{
    (void)offset;
    if (!v9x_s15_validate() || data == 0 || data->lpDDDestSurface == 0 ||
        (data->lpDDDestSurface->ddsCaps & V9X_DDSCAPS_ZBUFFER) == 0ul) {
        return V9X_BLT_DECLINED;
    }
    return v9x_d3d_vi_depth_fill(data->lpDDDestSurface, data->rDest,
                                 data->bltFX.dwFillColor, mask, wait);
}

const V9X_ENGINE32_OPS v9x_engine32_soc15 = {
    v9x_s15_ready,
    v9x_s15_validate,
    v9x_s15_validated,
    v9x_s15_can_blt,
    v9x_s15_wait_idle,
    v9x_s15_fill,
    v9x_s15_copy,
    0ul,                    /* surface_align */
    v9x_s15_fill_masked     /* fill_masked: a D24S8's depth or stencil */
};
