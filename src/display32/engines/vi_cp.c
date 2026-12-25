/*
 * The AMD Carrizo (GFX8) graphics command processor for V9XHAL.DLL:
 * started for the first Direct3D batch, left running, and drained by
 * whatever needs what it drew.
 *
 * Bring-up repeats V9XCZ3D's sequence, which ran on M-XP7053's R7E
 * (docs\decisions\2026-10-28-carrizo-cp-ring-test.md, -gpu-init.md and the
 * 3D records after it), in Linux v4.9 gfx_v8_0_hw_init's order with
 * smc_load_fw=0: the golden registers and gpu_init (vi_gpu_init.c),
 * rlc_resume (the RLC stopped with its GUI-idle interrupts off, clock and
 * power gating off, an RLC soft reset, its microcode, started),
 * cp_gfx_load_microcode (halted, PFP, CE, ME; vi_gfx_microcode.c, the
 * licence in NOTICES.TXT), cp_gfx_resume's ring registers, cp_gfx_start's
 * CP registers and unhalt, Linux's ring test, then cp_gfx_start's clear
 * state (vi_3d.c, v9x_vi_3d_start). A failed step halts the CP and the RLC
 * and refuses Direct3D for the rest of the HAL's life; DirectDraw on SDMA
 * does not depend on it.
 *
 * The ring, its write-back, the fence, the shaders and the vertex arena
 * live in the window the mini-VDD maps at BAR0 + 240 MiB beside SDMA's
 * ring (eng_vi.c). The CPU writes all of them through BAR0, so HDP is
 * flushed before the write pointer moves, and once the CP has drawn, HDP is
 * flushed and its read cache invalidated before the CPU reads (SDMA's
 * rule). A batch, or a group of open batches (v9x_vi_cp_submit_open), ends
 * with v9x_vi_3d_tl_draw's or v9x_vi_3d_fence's end-of-pipe event, which
 * flushes the colour and depth caches and writes a sequence number to the
 * fence: idle is that number landing, as for SDMA.
 *
 * The two engines share VRAM and run independently, so each waits for the
 * other: a batch waits for queued SDMA work (v9x_vi_dma_settle), and
 * eng_vi.c drains the CP before its fills and copies and in its wait_idle,
 * which Flip and Lock reach.
 */
#include "ddhal_internal.h"
#include "velocity9x/diagpaths.h"
#include "velocity9x/stallwait.h"
#include "velocity9x/vi_3d.h"
#include "velocity9x/vi_gfx_microcode.h"
#include "velocity9x/vi_gpu_init.h"
#include "velocity9x/vi_sdma.h"
#include "velocity9x/vi_shader.h"
#include "velocity9x/cik_3d.h"
#include "velocity9x/cik_gfx_microcode.h"
#include "velocity9x/cik_gpu_init.h"
#include "velocity9x/cik_shader.h"
#include "velocity9x/si_3d.h"
#include "velocity9x/si_gfx_microcode.h"
#include "velocity9x/si_gpu_init.h"
#include "velocity9x/si_shader.h"

/*
 * The window's layout, from its start (vi_sdma.h: SDMA's ring and slots
 * take the first 33 KiB). The shader slots 256 bytes each; the vertex
 * arena the window's top 2 MiB; the ring 256 KiB at 1 MiB, in space no
 * one used. It was the probe's 16 KiB at 64 KiB: about fifteen batches,
 * and with the clears on the CP the Oland's CPU spent 11.5 % of a
 * 3DMark 2001 SE run waiting for room in it (docs\decisions\
 * 2026-11-18-gcn-batch-cost.md). amdgpu's GFX ring is 1 MiB.
 */
#define V9X_VI_CP_WINDOW_RING       0x00100000ul
#define V9X_VI_CP_RING_BYTES        0x00040000ul
#define V9X_VI_CP_RING_DWORDS       (V9X_VI_CP_RING_BYTES / 4ul)
#define V9X_VI_CP_RING_LOG2_QWORDS  15ul
/* The ring dwords a hang record keeps: those just before the write
 * pointer. */
#define V9X_VI_CP_RECORD_RING_DWORDS 4096ul
#define V9X_VI_CP_WINDOW_WRITEBACK  0x00014000ul
#define V9X_VI_CP_WINDOW_FENCE      0x00014100ul
#define V9X_VI_CP_WINDOW_SHADERS    0x00015000ul
#define V9X_VI_CP_SHADER_BYTES      0x00000100ul
/* The Cezanne (ATI_SOC15): the CP's ring is eng_soc15.c's, and its window
 * holds SDMA's ring at 10000h and the firmware staging at 100000h, so the
 * fence and the shader slots sit past its once-a-session checks
 * (40000h-53000h); the vertex arena's 200000h is free there too. */
#define V9X_VI_CP_SOC15_FENCE       0x00060100ul
#define V9X_VI_CP_SOC15_SHADERS     0x00061000ul
#define V9X_VI_CP_WINDOW_VERTICES   0x00200000ul
#define V9X_VI_CP_VERTEX_BYTES      0x00200000ul
/* The arena reused a quarter at a time (v9x_vi_cp_vertex_space). */
#define V9X_VI_CP_VERTEX_PARTS      4ul
#define V9X_VI_CP_VERTEX_PART_BYTES \
    (V9X_VI_CP_VERTEX_BYTES / V9X_VI_CP_VERTEX_PARTS)

/* Bounded waits, as eng_vi.c's: the probe's fences landed within a few
 * dozen polls. The waits for the CP's fence and for ring space spend it on
 * reads that see no movement (stallwait.h): a full ring of long draws takes
 * the R3E longer than this in all. */
#define V9X_VI_CP_SPINS       0x00200000ul
#define V9X_VI_CP_QUICK_READS 16ul
/* SRBM_STATUS reads standing in for Linux's udelay(50): an uncached read
 * takes about a microsecond. The probe used 2000. */
#define V9X_VI_CP_DELAY_READS 2000ul

/* Registers: gfx_8_0_d.h, oss_3_0_d.h, bif_5_0_d.h, dword indices times
 * four, as V9XCZ3D's. */
#define V9X_VI_CP_SRBM_STATUS         0x00e50ul
#define V9X_VI_CP_HDP_DEBUG0          0x02f30ul
#define V9X_VI_CP_HDP_MEM_FLUSH       0x05480ul
#define V9X_VI_CP_GRBM_STATUS         0x08010ul
#define V9X_VI_CP_GRBM_SOFT_RESET     0x08020ul
#define V9X_VI_CP_CP_STAT             0x08680ul
#define V9X_VI_CP_ME_CNTL             0x086d8ul
#define V9X_VI_CP_RB0_RPTR            0x08700ul
/* What the PFP, ME and CE wait on, and the CP's coherency state, for the
 * fault record (gfx_6_0_d.h / Mesa's gfx6.json; the same offsets on
 * GFX8). Read only. */
#define V9X_VI_CP_STALLED_STAT3       0x08670ul
#define V9X_VI_CP_STALLED_STAT1       0x08674ul
#define V9X_VI_CP_STALLED_STAT2       0x08678ul
#define V9X_VI_CP_BUSY_STAT           0x0867cul
#define V9X_VI_CP_COHER_STATUS        0x085fcul
/* The read pointer read this many times in the record, to see whether it
 * moves. */
#define V9X_VI_CP_RECORD_RPTR_READS   4ul
#define V9X_VI_CP_RB_WPTR_DELAY       0x08704ul
#define V9X_VI_CP_RB0_BASE            0x0c100ul
#define V9X_VI_CP_RB0_CNTL            0x0c104ul
#define V9X_VI_CP_RB0_RPTR_ADDR       0x0c10cul
#define V9X_VI_CP_RB0_RPTR_ADDR_HI    0x0c110ul
#define V9X_VI_CP_RB0_WPTR            0x0c114ul
#define V9X_VI_CP_DEVICE_ID           0x0c12cul
#define V9X_VI_CP_ENDIAN_SWAP         0x0c140ul
#define V9X_VI_CP_RB_VMID             0x0c144ul
#define V9X_VI_CP_RB_DOORBELL         0x0c164ul
#define V9X_VI_CP_INT_CNTL_RING0      0x0c1a8ul
#define V9X_VI_CP_MAX_CONTEXT         0x0c2b8ul
#define V9X_VI_CP_RB0_BASE_HI         0x0c2c4ul
#define V9X_VI_CP_SCRATCH_REG0        0x30100ul
#define V9X_VI_CP_RLC_CNTL            0x3b000ul
#define V9X_VI_CP_RLC_PG_CNTL         0x3b10cul
#define V9X_VI_CP_RLC_CGCG_CGLS_CTRL  0x3b124ul
#define V9X_VI_CP_RLC_SERDES_CU_BUSY  0x3b184ul
#define V9X_VI_CP_RLC_SERDES_NONCU    0x3b188ul
#define V9X_VI_CP_PFP_UCODE_ADDR      0x3e050ul
#define V9X_VI_CP_PFP_UCODE_DATA      0x3e054ul
#define V9X_VI_CP_ME_RAM_WADDR        0x3e058ul
#define V9X_VI_CP_ME_RAM_DATA         0x3e05cul
#define V9X_VI_CP_CE_UCODE_ADDR       0x3e060ul
#define V9X_VI_CP_CE_UCODE_DATA       0x3e064ul
#define V9X_VI_CP_RLC_GPM_UCODE_ADDR  0x3e0f0ul
#define V9X_VI_CP_RLC_GPM_UCODE_DATA  0x3e0f4ul

/* Fields: gfx_8_0_sh_mask.h, as V9XCZ3D's. */
#define V9X_VI_CP_HALTS             0x15000000ul
#define V9X_VI_CP_RLC_ENABLE        0x00000001ul
#define V9X_VI_CP_CGCG_CGLS         0x00000003ul
#define V9X_VI_CP_SOFT_RESET_RLC    0x00000004ul
#define V9X_VI_CP_GUI_IDLE_INTS     0x003c0000ul
#define V9X_VI_CP_NONCU_BUSY        0x000dfffful
#define V9X_VI_CP_RB_RPTR_WR_ENA    0x80000000ul
#define V9X_VI_CP_DOORBELL_EN       0x40000000ul
/* gfx_v8_0_gpu_init: max_hw_contexts 8 for Carrizo; cp_gfx_start writes
 * one less. */
#define V9X_VI_CP_MAX_CONTEXT_VALUE 7ul
/* cp_gfx_resume's CP_RB0_CNTL for the ring: RB_BUFSZ, RB_BLKSZ two less,
 * MTYPE 3, MIN_IB_AVAILSZ 1. */
#define V9X_VI_CP_RB_CNTL_VALUE \
    (V9X_VI_CP_RING_LOG2_QWORDS | ((V9X_VI_CP_RING_LOG2_QWORDS - 2ul) << 8) | \
     (3ul << 15) | (1ul << 22))

/* What differs between Carrizo's GFX8 bring-up and Mullins' GFX7 one
 * (V9X_DD_ENGINE_CAP_VI_MULLINS). Mullins' offsets are gfx_7_2_d.h's (its
 * RLC block keeps VI's internal layout from C300h; its CP microcode ports
 * are laid out differently), its masks gfx_7_2_sh_mask.h's, its values
 * gfx_v7_0.c's, as V9XCKCP and V9XCK3D ran them on M-JJN1ZZ
 * (docs\decisions\2026-11-08-mullins-first-3d-draws.md). Everything else
 * here, and every draw, is the same on both. */
struct v9x_vi_cp_chip {
    DWORD rlc_cntl;
    DWORD rlc_pg_cntl;
    DWORD rlc_cgcg_cgls;
    DWORD serdes_cu;
    DWORD serdes_noncu;
    DWORD pfp_addr;
    DWORD pfp_data;
    DWORD me_addr;
    DWORD me_data;
    DWORD ce_addr;
    DWORD ce_data;
    DWORD rlc_addr;
    DWORD rlc_data;
    DWORD gui_idle_ints;
    DWORD noncu_busy;
    DWORD rb_cntl;
    int doorbell;
    int gcn2_shaders;
    const v9x_u32 *rlc;
    DWORD rlc_dwords;
    const v9x_u32 *rlc_version;
    const v9x_u32 *pfp;
    DWORD pfp_dwords;
    const v9x_u32 *pfp_version;
    const v9x_u32 *ce;
    DWORD ce_dwords;
    const v9x_u32 *ce_version;
    const v9x_u32 *me;
    DWORD me_dwords;
    const v9x_u32 *me_version;
    v9x_u32 (*gpu_init_ops)(struct v9x_vi_reg_seq *ops, v9x_u32 capacity);
    void (*start)(struct v9x_vi_pm4 *stream);
    /* Oland (GFX6): the steps differ, not only the offsets; see
     * v9x_vi_cp_oland. Zero for the others. */
    int gfx6;
};

static const struct v9x_vi_cp_chip v9x_vi_cp_carrizo = {
    V9X_VI_CP_RLC_CNTL, V9X_VI_CP_RLC_PG_CNTL, V9X_VI_CP_RLC_CGCG_CGLS_CTRL,
    V9X_VI_CP_RLC_SERDES_CU_BUSY, V9X_VI_CP_RLC_SERDES_NONCU,
    V9X_VI_CP_PFP_UCODE_ADDR, V9X_VI_CP_PFP_UCODE_DATA,
    V9X_VI_CP_ME_RAM_WADDR, V9X_VI_CP_ME_RAM_DATA,
    V9X_VI_CP_CE_UCODE_ADDR, V9X_VI_CP_CE_UCODE_DATA,
    V9X_VI_CP_RLC_GPM_UCODE_ADDR, V9X_VI_CP_RLC_GPM_UCODE_DATA,
    V9X_VI_CP_GUI_IDLE_INTS, V9X_VI_CP_NONCU_BUSY, V9X_VI_CP_RB_CNTL_VALUE,
    1, 0,
    v9x_vi_rlc_microcode, V9X_VI_RLC_MICROCODE_DWORDS,
    &v9x_vi_rlc_microcode_version,
    v9x_vi_pfp_microcode, V9X_VI_PFP_MICROCODE_DWORDS,
    &v9x_vi_pfp_microcode_version,
    v9x_vi_ce_microcode, V9X_VI_CE_MICROCODE_DWORDS,
    &v9x_vi_ce_microcode_version,
    v9x_vi_me_microcode, V9X_VI_ME_MICROCODE_DWORDS,
    &v9x_vi_me_microcode_version,
    v9x_vi_gpu_init_ops,
    v9x_vi_3d_start
};

/* gfx_v7_0_cp_gfx_resume's CP_RB0_CNTL: RB_BUFSZ and RB_BLKSZ 9 (a 4 KiB
 * GPU page in quadwords), nothing else. GUI-idle enables CNTX_BUSY and
 * CNTX_EMPTY only; the non-CU SERDES busy bits 7FFFFh. */
static const struct v9x_vi_cp_chip v9x_vi_cp_mullins = {
    0x0c300ul, 0x0c40cul, 0x0c424ul, 0x0c484ul, 0x0c488ul,
    0x0c150ul, 0x0c154ul,
    0x0c15cul, 0x0c160ul,
    0x0c168ul, 0x0c16cul,
    0x0c388ul, 0x0c38cul,
    0x00180000ul, 0x0007fffful, V9X_VI_CP_RING_LOG2_QWORDS | (9ul << 8),
    0, 1,
    v9x_cik_rlc_microcode, V9X_CIK_RLC_MICROCODE_DWORDS,
    &v9x_cik_rlc_microcode_version,
    v9x_cik_pfp_microcode, V9X_CIK_PFP_MICROCODE_DWORDS,
    &v9x_cik_pfp_microcode_version,
    v9x_cik_ce_microcode, V9X_CIK_CE_MICROCODE_DWORDS,
    &v9x_cik_ce_microcode_version,
    v9x_cik_me_microcode, V9X_CIK_ME_MICROCODE_DWORDS,
    &v9x_cik_me_microcode_version,
    v9x_cik_gpu_init_ops,
    v9x_cik_3d_start
};

/* Oland (V9X_DD_ENGINE_CAP_VI_OLAND, GFX6), as V9XSICP brought it up on
 * W9QI0DAD (docs\decisions\2026-11-16-oland-cp-ring-test.md, -gpu-init.md
 * and the draws after them), after amdgpu gfx_v6_0.c. Offsets are radeon
 * sid.h's. What the table cannot say, the gfx6 flag switches:
 * - rlc_resume: RLC_CNTL 0 and the SERDES pair (C464h, C468h) idle, the
 *   RLC reset, Linux's RL/LB/MC/UCODE_CNTL values, the microcode through
 *   SI's indexed port (RLC_UCODE_ADDR written before every dword), start;
 *   coarse-grain clock gating and power gating left as gpu_init's golden
 *   list sets them, as gfx_v6_0 leaves them;
 * - each CP image's address register back to 0 after its load, not the
 *   version;
 * - cp_gfx_resume's ring 0 writes (semaphore timers, CP_DEBUG,
 *   SCRATCH_ADDR, SCRATCH_UMSK, CP_RB0_RPTR) and none of CI's
 *   CP_RB0_BASE_HI, CP_MAX_CONTEXT, CP_ENDIAN_SWAP or CP_DEVICE_ID, which
 *   SI's ME_INITIALIZE packet carries instead, sent first after the
 *   unhalt with the CE partitions at C000h and E000h;
 * - SCRATCH_REG0 at 8500h, written by SET_CONFIG_REG;
 * - the ring padded with type-2 NOPs, every stream built with the
 *   builders' GFX6 mode;
 * - the TL VS from si_shader.c (MUBUF, not FLAT), the pixel shaders
 *   through v9x_si_shader_from_vi. */
static const struct v9x_vi_cp_chip v9x_vi_cp_oland = {
    0x0c300ul, 0x0c35cul, 0x0c404ul, 0x0c464ul, 0x0c468ul,
    0x0c150ul, 0x0c154ul,
    0x0c15cul, 0x0c160ul,
    0x0c168ul, 0x0c16cul,
    0x0c32cul, 0x0c330ul,
    0x00180000ul, 0xfffffffful, V9X_VI_CP_RING_LOG2_QWORDS | (9ul << 8),
    0, 0,
    v9x_si_rlc_microcode, V9X_SI_RLC_MICROCODE_DWORDS,
    &v9x_si_rlc_microcode_version,
    v9x_si_pfp_microcode, V9X_SI_PFP_MICROCODE_DWORDS,
    &v9x_si_pfp_microcode_version,
    v9x_si_ce_microcode, V9X_SI_CE_MICROCODE_DWORDS,
    &v9x_si_ce_microcode_version,
    v9x_si_me_microcode, V9X_SI_ME_MICROCODE_DWORDS,
    &v9x_si_me_microcode_version,
    v9x_si_gpu_init_ops,
    v9x_si_3d_start,
    1
};

/* Cape Verde, Pitcairn and Tahiti (FirePro W4100, W7000, W9000), which
 * carry the Oland's identity bit and are told apart by the PCI device id:
 * the Oland's bring-up with each chip's own microcode where it differs
 * (si_gfx_microcode.h: every CE, and Pitcairn's and Tahiti's ME, are the
 * Oland's), and a gpu_init list built from what the card reads
 * (v9x_vi_cp_si_read_ops). Linux's gfx_v6_0 brings all four up with the
 * same steps. None has run (docs\decisions\
 * 2026-11-28-si-cape-verde-pitcairn-tahiti-from-surveys.md). */
static v9x_u32 v9x_vi_cp_si_read_ops(struct v9x_vi_reg_seq *ops,
                                     v9x_u32 capacity);

static const struct v9x_vi_cp_chip v9x_vi_cp_verde = {
    0x0c300ul, 0x0c35cul, 0x0c404ul, 0x0c464ul, 0x0c468ul,
    0x0c150ul, 0x0c154ul,
    0x0c15cul, 0x0c160ul,
    0x0c168ul, 0x0c16cul,
    0x0c32cul, 0x0c330ul,
    0x00180000ul, 0xfffffffful, V9X_VI_CP_RING_LOG2_QWORDS | (9ul << 8),
    0, 0,
    v9x_si_verde_rlc_microcode, V9X_SI_RLC_MICROCODE_DWORDS,
    &v9x_si_verde_rlc_microcode_version,
    v9x_si_verde_pfp_microcode, V9X_SI_PFP_MICROCODE_DWORDS,
    &v9x_si_verde_pfp_microcode_version,
    v9x_si_ce_microcode, V9X_SI_CE_MICROCODE_DWORDS,
    &v9x_si_ce_microcode_version,
    v9x_si_verde_me_microcode, V9X_SI_ME_MICROCODE_DWORDS,
    &v9x_si_verde_me_microcode_version,
    v9x_vi_cp_si_read_ops,
    v9x_si_3d_start,
    1
};

static const struct v9x_vi_cp_chip v9x_vi_cp_pitcairn = {
    0x0c300ul, 0x0c35cul, 0x0c404ul, 0x0c464ul, 0x0c468ul,
    0x0c150ul, 0x0c154ul,
    0x0c15cul, 0x0c160ul,
    0x0c168ul, 0x0c16cul,
    0x0c32cul, 0x0c330ul,
    0x00180000ul, 0xfffffffful, V9X_VI_CP_RING_LOG2_QWORDS | (9ul << 8),
    0, 0,
    v9x_si_pitcairn_rlc_microcode, V9X_SI_RLC_MICROCODE_DWORDS,
    &v9x_si_pitcairn_rlc_microcode_version,
    v9x_si_pitcairn_pfp_microcode, V9X_SI_PFP_MICROCODE_DWORDS,
    &v9x_si_pitcairn_pfp_microcode_version,
    v9x_si_ce_microcode, V9X_SI_CE_MICROCODE_DWORDS,
    &v9x_si_ce_microcode_version,
    v9x_si_me_microcode, V9X_SI_ME_MICROCODE_DWORDS,
    &v9x_si_me_microcode_version,
    v9x_vi_cp_si_read_ops,
    v9x_si_3d_start,
    1
};

static const struct v9x_vi_cp_chip v9x_vi_cp_tahiti = {
    0x0c300ul, 0x0c35cul, 0x0c404ul, 0x0c464ul, 0x0c468ul,
    0x0c150ul, 0x0c154ul,
    0x0c15cul, 0x0c160ul,
    0x0c168ul, 0x0c16cul,
    0x0c32cul, 0x0c330ul,
    0x00180000ul, 0xfffffffful, V9X_VI_CP_RING_LOG2_QWORDS | (9ul << 8),
    0, 0,
    v9x_si_tahiti_rlc_microcode, V9X_SI_RLC_MICROCODE_DWORDS,
    &v9x_si_tahiti_rlc_microcode_version,
    v9x_si_pitcairn_pfp_microcode, V9X_SI_PFP_MICROCODE_DWORDS,
    &v9x_si_pitcairn_pfp_microcode_version,
    v9x_si_ce_microcode, V9X_SI_CE_MICROCODE_DWORDS,
    &v9x_si_ce_microcode_version,
    v9x_si_me_microcode, V9X_SI_ME_MICROCODE_DWORDS,
    &v9x_si_me_microcode_version,
    v9x_vi_cp_si_read_ops,
    v9x_si_3d_start,
    1
};

/* GFX6 registers and values (radeon sid.h, gfx_v6_0.c). */
#define V9X_VI_CP_SI_SCRATCH_REG0      0x08500ul
#define V9X_VI_CP_SI_SCRATCH_UMSK      0x08540ul
#define V9X_VI_CP_SI_SCRATCH_ADDR      0x08544ul
#define V9X_VI_CP_SI_SEM_WAIT_TIMER    0x085bcul
#define V9X_VI_CP_SI_SEM_INCOMPLETE    0x085c8ul
#define V9X_VI_CP_SI_CP_DEBUG          0x0c1fcul
#define V9X_VI_CP_SI_ME_RAM_RADDR      0x0c158ul
#define V9X_VI_CP_SI_RLC_RL_BASE       0x0c304ul
#define V9X_VI_CP_SI_RLC_RL_SIZE       0x0c308ul
#define V9X_VI_CP_SI_RLC_LB_CNTL       0x0c30cul
#define V9X_VI_CP_SI_RLC_LB_CNTR_MAX   0x0c314ul
#define V9X_VI_CP_SI_RLC_LB_CNTR_INIT  0x0c318ul
#define V9X_VI_CP_SI_RLC_MC_CNTL       0x0c344ul
#define V9X_VI_CP_SI_RLC_UCODE_CNTL    0x0c348ul
#define V9X_VI_CP_SI_RLC_LB_INIT_CU    0x0c41cul
/* mmSCRATCH_REG0's dword index, which SET_CONFIG_REG names. */
#define V9X_VI_CP_SI_SCRATCH_INDEX     0x2140ul
/* SET_BASE CE_PARTITION_BASE, its two partitions; ME_INITIALIZE's
 * contexts less one (max_hw_contexts 8) and device id 1 (bits 31:16). */
#define V9X_VI_CP_SI_P3_SET_BASE       0x11ul
#define V9X_VI_CP_SI_P3_ME_INITIALIZE  0x44ul
#define V9X_VI_CP_SI_CE_PARTITION_BASE 3ul
#define V9X_VI_CP_SI_MAX_CONTEXT       7ul
#define V9X_VI_CP_SI_DEVICE_ID_1       0x00010000ul

/* The ring test's values, as V9XCZ3D's. */
#define V9X_VI_CP_SCRATCH_SEED  0xcafedeadul
#define V9X_VI_CP_SCRATCH_TEST  0xdeadbeeful
#define V9X_VI_CP_SCRATCH_START 0x600dcafeul
/* mmSCRATCH_REG0's dword index, which SET_UCONFIG_REG names. */
#define V9X_VI_CP_SCRATCH_INDEX 0xc040ul

/* Fault-trace tags, "VI3" and where the CP was given up: S at start-up,
 * P waiting for ring space, D draining. The address is the CP's read
 * pointer in the high half and ours in the low. */
#define V9X_VI_CP_FAULT_START 0x56493353ul
#define V9X_VI_CP_FAULT_PUT   0x56493350ul
#define V9X_VI_CP_FAULT_DRAIN 0x56493344ul
#define V9X_VI_CP_LOG_PATH V9X_DIAG_PATH("V9XCZCP.TXT")
/* A ring-space wait past a sixteenth of V9X_VI_CP_SPINS that still got
 * its space: written once a HAL life, flushed, in its own file, because
 * the machine has reset outright after waits like it with no quarantine
 * record (Michael's recording of boot 64: the game clock held for 1.5-2 s
 * twice, then the signal went). "VI3" and W for wait. */
#define V9X_VI_CP_SLOW_SPINS   (V9X_VI_CP_SPINS / 16ul)
#define V9X_VI_CP_FAULT_SLOW   0x56493357ul
#define V9X_VI_CP_SLOW_PATH    V9X_DIAG_PATH("V9XCPSLW.TXT")
/* The hardware write pointer found different from the HAL's at a put:
 * another writer, or a lost write. Written once a HAL life, flushed. In
 * every stall record so far the read pointer stood ahead of the write
 * pointer (by E0h, E0h, B8h and 20h), which a CP cannot do unless the
 * write pointer once stood further on. "VI3" and X. */
#define V9X_VI_CP_FAULT_WPTR   0x56493358ul
#define V9X_VI_CP_WPTR_PATH    V9X_DIAG_PATH("V9XCPWPT.TXT")

#define V9X_VI_CP_NOT_TRIED 0
#define V9X_VI_CP_RUNNING   1
#define V9X_VI_CP_FAILED    2

/* One CP, so one set of statics: V9XHAL's statics are shared by every
 * process, which is what these need. The write pointer is in dwords. */
static int v9x_vi_cp_state = V9X_VI_CP_NOT_TRIED;
/* The chip's bring-up table, chosen when the CP starts. */
static const struct v9x_vi_cp_chip *v9x_vi_cp_chip = &v9x_vi_cp_carrizo;
static DWORD v9x_vi_cp_wptr;
static DWORD v9x_vi_cp_high;
static DWORD v9x_vi_cp_heap_low;
static DWORD v9x_vi_cp_window_low;
static DWORD v9x_vi_cp_vertex_at;
static DWORD v9x_vi_cp_sequence;
/* Counts the CP's starts: the sequence begins again at each, so stamps
 * taken before one mean nothing after it (v9x_vi_cp_starts_count). */
static DWORD v9x_vi_cp_starts;
static int v9x_vi_cp_dirty;
static v9x_u32 v9x_vi_cp_stream[V9X_VI_START_DWORDS + 64ul];
/* The arena's quarters (v9x_vi_cp_vertex_space): the one being written,
 * the fence each was left with, and those left since the last submission,
 * which takes their fence. */
static DWORD v9x_vi_cp_part_current;
static DWORD v9x_vi_cp_part_fence[V9X_VI_CP_VERTEX_PARTS];
static int v9x_vi_cp_part_fenced[V9X_VI_CP_VERTEX_PARTS];
static DWORD v9x_vi_cp_parts_closing;
/* Counts every change of the quarter being written, and every reset:
 * an arena copy made under one count is intact, and read only by
 * batches the quarter's fence will cover, while the count is unchanged
 * (v9x_vi_cp_vertex_epoch). */
static DWORD v9x_vi_cp_epoch;
/* The registers the open batches' streams left (vi_3d.h's shadow),
 * forgotten whenever the CP starts. Every other ring writer runs before
 * that (the start streams, eng_soc15.c's once-a-session checks) or writes
 * no register (a group's closing fence). attached: a stream was built
 * against it and has not reached v9x_vi_cp_submit_open yet. */
static struct v9x_vi_pm4_shadow v9x_vi_cp_shadow;
static int v9x_vi_cp_shadow_attached;
/* Puts, for sampling the write pointer's readback (v9x_vi_cp_put). */
#define V9X_VI_CP_WPTR_CHECK_EVERY 16ul
static DWORD v9x_vi_cp_puts;
/*
 * Open batches (v9x_vi_cp_submit_open): submitted with no fence of their
 * own, and fenced together by the next one written (v9x_vi_cp_close).
 * Every batch used to end in an end-of-pipe event that flushed and
 * invalidated the colour, depth and texture caches, and began with a
 * shader-cache SURFACE_SYNC: on the Oland's 3DMark 2000 run 2.65 M of
 * each, a batch of about 50 triangles apiece (docs\decisions\
 * 2026-11-18-gcn-batch-cost.md). The CP and the caches give batches in
 * between the same order and the same data without them; what needs the
 * flush is whatever reads the memory afterwards from outside the pipe -
 * the CPU, SDMA, scanout, or a later batch's texture unit - and each of
 * those closes the group first: a drain (Lock, flips' and SDMA's waits),
 * the frame mark, a batch sampling a surface drawn into since the last
 * fence (v9x_vi_cp_before_read), and a quarter of the arena left, whose
 * fence its next writer waits for. A group is also closed after
 * V9X_VI_CP_OPEN_MAX batches, so a fence never stands far behind.
 */
#define V9X_VI_CP_OPEN_MAX      16ul
#define V9X_VI_CP_OPEN_SURFACES 4ul
static DWORD v9x_vi_cp_open;
static DWORD v9x_vi_cp_open_surface[V9X_VI_CP_OPEN_SURFACES];
static DWORD v9x_vi_cp_open_surfaces;
/*
 * Surfaces a closed group drew into, whose flush the ring has not waited
 * for: the fence is written end of pipe, and the batches behind it start
 * without it. One of them sampling such a surface read it before the
 * flush: GTA San Andreas's character shadows on the Cezanne, small copies
 * from one texture to the next, came out as squares (docs\issues\2026-12-
 * 23-cezanne-gta-sa-shadows-squares.md). any: more than the list holds, so
 * every sampled surface counts as one.
 */
#define V9X_VI_CP_UNWAITED_SURFACES 8ul
static DWORD v9x_vi_cp_unwaited_surface[V9X_VI_CP_UNWAITED_SURFACES];
static DWORD v9x_vi_cp_unwaited_surfaces;
static int v9x_vi_cp_unwaited_any;
/*
 * The shader-cache SURFACE_SYNC a batch begins with is due (v9x_vi_cp_
 * sync_due) only after the CP starts and when the arena enters another
 * quarter: the SQ's instruction and constant caches, and TC, can hold
 * only what was at an arena address on an earlier lap, and every address
 * of the quarter is written before a batch reads it. Shader code in the
 * arena is followed by V9X_VI_CP_SHADER_PAD bytes nothing writes until the
 * next lap, so the SQ's prefetch past a program's end cannot cache a line
 * a later program is then written into (d3d_vi.c).
 */
static int v9x_vi_cp_sync;

static DWORD v9x_vi_cp_scratch_reg(void);

/* Nothing is left to wait for: the ring waited, or the CP is idle. */
static void v9x_vi_cp_unwaited_reset(void)
{
    v9x_vi_cp_unwaited_surfaces = 0ul;
    v9x_vi_cp_unwaited_any = 0;
}

/* The group is fenced: its surfaces go from open to unwaited. */
static void v9x_vi_cp_group_fenced(void)
{
    DWORD from;
    DWORD index;

    for (from = 0ul; from < v9x_vi_cp_open_surfaces; ++from) {
        for (index = 0ul; index < v9x_vi_cp_unwaited_surfaces; ++index) {
            if (v9x_vi_cp_unwaited_surface[index] ==
                v9x_vi_cp_open_surface[from]) {
                break;
            }
        }
        if (index < v9x_vi_cp_unwaited_surfaces) {
            continue;
        }
        if (index == V9X_VI_CP_UNWAITED_SURFACES) {
            v9x_vi_cp_unwaited_any = 1;
            break;
        }
        v9x_vi_cp_unwaited_surface[v9x_vi_cp_unwaited_surfaces++] =
            v9x_vi_cp_open_surface[from];
    }
    v9x_vi_cp_open = 0ul;
    v9x_vi_cp_open_surfaces = 0ul;
}

static void v9x_vi_cp_parts_reset(void)
{
    DWORD part;

    v9x_vi_cp_part_current = 0ul;
    ++v9x_vi_cp_epoch;
    v9x_vi_pm4_shadow_forget(&v9x_vi_cp_shadow);
    v9x_vi_cp_parts_closing = 0ul;
    for (part = 0ul; part < V9X_VI_CP_VERTEX_PARTS; ++part) {
        v9x_vi_cp_part_fenced[part] = 0;
    }
}

/* The parts left since the last submission are free once this batch,
 * submitted after every batch that read them, has passed. */
static void v9x_vi_cp_close_parts(DWORD fence)
{
    DWORD part;

    if (v9x_vi_cp_parts_closing == 0ul) {
        return;
    }
    for (part = 0ul; part < V9X_VI_CP_VERTEX_PARTS; ++part) {
        if ((v9x_vi_cp_parts_closing & (1ul << part)) != 0ul) {
            v9x_vi_cp_part_fence[part] = fence;
            v9x_vi_cp_part_fenced[part] = 1;
        }
    }
    v9x_vi_cp_parts_closing = 0ul;
}

static DWORD v9x_vi_cp_read32(DWORD offset)
{
    return *(volatile DWORD *)(v9x_hal->engine.control_linear_base + offset);
}

static void v9x_vi_cp_write32(DWORD offset, DWORD value)
{
    *(volatile DWORD *)(v9x_hal->engine.control_linear_base + offset) = value;
}

static void v9x_vi_cp_modify32(DWORD offset, DWORD clear, DWORD set)
{
    v9x_vi_cp_write32(offset, (v9x_vi_cp_read32(offset) & ~clear) | set);
}

static volatile DWORD *v9x_vi_cp_window(DWORD offset)
{
    return (volatile DWORD *)(v9x_hal->engine.ring_linear_base + offset);
}

static void v9x_vi_cp_delay(void)
{
    DWORD reads = V9X_VI_CP_DELAY_READS;

    while (reads-- != 0ul) {
        (void)v9x_vi_cp_read32(V9X_VI_CP_SRBM_STATUS);
    }
}

/* Waits for a register to hold value under mask; non-zero when it did. */
static int v9x_vi_cp_wait(DWORD offset, DWORD mask, DWORD value)
{
    DWORD spins;

    for (spins = 0ul; spins < V9X_VI_CP_SPINS; ++spins) {
        if ((v9x_vi_cp_read32(offset) & mask) == value) {
            return 1;
        }
    }
    return 0;
}

/*
 * The Cezanne (GFX9): eng_soc15.c brought the CP up and owns its ring, so
 * this file adds the batches, fences, groups, arena and shader slots over
 * it (v9x_soc15_cp_*) and touches no register; every VI register offset
 * below would be another register there.
 */
static int v9x_vi_cp_soc15(void)
{
    return v9x_hal != 0 &&
           v9x_hal->engine.engine_type == V9X_DD_ENGINE_TYPE_ATI_SOC15;
}

static DWORD v9x_vi_cp_fence_at(void)
{
    return v9x_vi_cp_soc15() ? V9X_VI_CP_SOC15_FENCE
                             : V9X_VI_CP_WINDOW_FENCE;
}

static DWORD v9x_vi_cp_shaders_at(void)
{
    return v9x_vi_cp_soc15() ? V9X_VI_CP_SOC15_SHADERS
                             : V9X_VI_CP_WINDOW_SHADERS;
}

/* The fence dword; on the Cezanne through HDP's invalidate, as its own
 * checks read a fence (eng_soc15.c). */
static DWORD v9x_vi_cp_fence_dword(void)
{
    if (v9x_vi_cp_soc15()) {
        v9x_soc15_hdp_invalidate();
    }
    return v9x_vi_cp_window(v9x_vi_cp_fence_at())[0];
}

/* The window mapped, on this chip's engine, with the CP claimed. */
static int v9x_vi_cp_mapped(void)
{
    if (v9x_vi_cp_soc15()) {
        return (v9x_hal->engine.engine_caps & V9X_DD_ENGINE_CAP_D3D) != 0ul &&
               v9x_soc15_cp_ready();
    }
    return v9x_hal != 0 &&
        (v9x_hal->fb.flags & V9X_DD_FB_VALID) != 0ul &&
        (v9x_hal->engine.flags & V9X_DD_ENGINE_VALID) != 0ul &&
        v9x_hal->engine.engine_type == V9X_DD_ENGINE_TYPE_ATI_VI &&
        (v9x_hal->engine.engine_caps & V9X_DD_ENGINE_CAP_D3D) != 0ul &&
        v9x_hal->engine.control_linear_base != 0ul &&
        v9x_hal->engine.mapped_aperture_bytes >= V9X_VI_MMIO_BYTES &&
        v9x_hal->engine.ring_linear_base != 0ul &&
        v9x_hal->engine.ring_bytes >= V9X_VI_RING_WINDOW_BYTES;
}

static void v9x_vi_cp_log_text(HANDLE file, const char *text)
{
    DWORD written;
    DWORD length = 0ul;

    while (text[length] != '\0') {
        ++length;
    }
    (void)WriteFile(file, text, length, &written, 0);
}

static void v9x_vi_cp_log_hex(HANDLE file, const char *key, DWORD value)
{
    static const char digits[] = "0123456789ABCDEF";
    char text[12];
    DWORD index;

    v9x_vi_cp_log_text(file, key);
    for (index = 0ul; index < 8ul; ++index) {
        text[index] = digits[(value >> ((7ul - index) * 4ul)) & 0xful];
    }
    text[8] = '\r';
    text[9] = '\n';
    text[10] = '\0';
    v9x_vi_cp_log_text(file, text);
}

/* The CP's registers and the ring, once, at the first quarantine. */
/*
 * The last batches submitted, for the fault record: a CP stall leaves the
 * fence some batches behind the CP's read pointer, and by the time the
 * ring is full the batch that stopped it has been overwritten (docs\issues\
 * 2026-11-17-oland-3dmark2001se-cp-stall-hang.md, three records without
 * it). Each copy keeps its fence, and the span of the vertex arena handed
 * out since the batch before it (the vertices, table and built PS it
 * reads), so the record can show the first batches whose fences never
 * landed and what they read. HAL statics are shared by every process, as
 * the ring is.
 */
#define V9X_VI_CP_HISTORY        64ul
#define V9X_VI_CP_HISTORY_DWORDS 512ul
/* Batches dumped in the record: the last two that completed, then the
 * first that did not and the ones after it. */
#define V9X_VI_CP_RECORD_DONE    2ul
#define V9X_VI_CP_RECORD_PENDING 4ul
/* The arena dumped for one batch, at most. */
#define V9X_VI_CP_RECORD_ARENA_DWORDS 8192ul

typedef struct v9x_vi_cp_submitted {
    DWORD fence;                /* 0: an empty slot */
    DWORD count;
    DWORD arena_from;           /* arena offsets, bytes */
    DWORD arena_to;
    v9x_u32 dwords[V9X_VI_CP_HISTORY_DWORDS];
} V9X_VI_CP_SUBMITTED;

static V9X_VI_CP_SUBMITTED v9x_vi_cp_history[V9X_VI_CP_HISTORY];
static DWORD v9x_vi_cp_history_next;
static DWORD v9x_vi_cp_arena_mark;
static int v9x_vi_cp_slow_written;
static int v9x_vi_cp_wptr_written;

static void v9x_vi_cp_remember(const v9x_u32 *dwords, DWORD count,
                               DWORD fence, DWORD arena_at)
{
    V9X_VI_CP_SUBMITTED *slot =
        &v9x_vi_cp_history[v9x_vi_cp_history_next % V9X_VI_CP_HISTORY];
    DWORD index;

    ++v9x_vi_cp_history_next;
    slot->fence = fence;
    slot->count = count;
    /* An arena that wrapped since the last batch restarted at 0. */
    slot->arena_from = arena_at >= v9x_vi_cp_arena_mark
                           ? v9x_vi_cp_arena_mark : 0ul;
    slot->arena_to = arena_at;
    v9x_vi_cp_arena_mark = arena_at;
    for (index = 0ul; index < count && index < V9X_VI_CP_HISTORY_DWORDS;
         ++index) {
        slot->dwords[index] = dwords[index];
    }
}

static void v9x_vi_cp_log_batch(HANDLE file,
                                const V9X_VI_CP_SUBMITTED *slot)
{
    volatile DWORD *arena = v9x_vi_cp_window(V9X_VI_CP_WINDOW_VERTICES);
    DWORD from = slot->arena_from / 4ul;
    DWORD to = slot->arena_to / 4ul;
    DWORD index;

    v9x_vi_cp_log_text(file, "[Batch]\r\n");
    v9x_vi_cp_log_hex(file, "Fence=", slot->fence);
    v9x_vi_cp_log_hex(file, "Count=", slot->count);
    v9x_vi_cp_log_hex(file, "ArenaFrom=", slot->arena_from);
    v9x_vi_cp_log_hex(file, "ArenaTo=", slot->arena_to);
    for (index = 0ul; index < slot->count &&
                      index < V9X_VI_CP_HISTORY_DWORDS; ++index) {
        v9x_vi_cp_log_hex(file, "", slot->dwords[index]);
    }
    v9x_vi_cp_log_text(file, "[Arena]\r\n");
    if (to > from + V9X_VI_CP_RECORD_ARENA_DWORDS) {
        to = from + V9X_VI_CP_RECORD_ARENA_DWORDS;
    }
    for (index = from; index < to; ++index) {
        v9x_vi_cp_log_hex(file, "", arena[index]);
    }
}

/* The batches around the stall, oldest first: the last
 * V9X_VI_CP_RECORD_DONE whose fences landed and the first
 * V9X_VI_CP_RECORD_PENDING that did not. */
static void v9x_vi_cp_log_history(HANDLE file, DWORD completed)
{
    DWORD start = v9x_vi_cp_history_next > V9X_VI_CP_HISTORY
                      ? v9x_vi_cp_history_next - V9X_VI_CP_HISTORY : 0ul;
    DWORD first_pending = v9x_vi_cp_history_next;
    DWORD n;

    for (n = start; n < v9x_vi_cp_history_next; ++n) {
        const V9X_VI_CP_SUBMITTED *slot =
            &v9x_vi_cp_history[n % V9X_VI_CP_HISTORY];

        /* Pending: its fence after the last one written, allowing for
         * the counter's wrap. */
        if (slot->fence != 0ul &&
            (long)(slot->fence - completed) > 0l) {
            first_pending = n;
            break;
        }
    }
    v9x_vi_cp_log_hex(file, "HistoryBatches=", v9x_vi_cp_history_next);
    for (n = first_pending >= start + V9X_VI_CP_RECORD_DONE
                 ? first_pending - V9X_VI_CP_RECORD_DONE : start;
         n < v9x_vi_cp_history_next &&
         n < first_pending + V9X_VI_CP_RECORD_PENDING;
         ++n) {
        v9x_vi_cp_log_batch(file, &v9x_vi_cp_history[n % V9X_VI_CP_HISTORY]);
    }
}

/* The record, to path: the CP's state, the batches around the last fence
 * written (v9x_vi_cp_log_history), and the ring. spins is the wait that
 * prompted it, 0 for none. Flushed, so a reset after it keeps it. */
static void v9x_vi_cp_write_record(DWORD tag, const char *path, DWORD spins)
{
    HANDLE file;
    DWORD index;
    DWORD completed = v9x_vi_cp_window(V9X_VI_CP_WINDOW_FENCE)[0];

    file = v9x_debug_file(path, FILE_SHARE_READ, CREATE_ALWAYS,
                          FILE_ATTRIBUTE_NORMAL);
    if (file == INVALID_HANDLE_VALUE) {
        return;
    }
    /* The Cezanne: no register here is VI's (eng_soc15.c owns the CP),
     * so the record is the batches alone, the last ones the CP was given
     * before its fence stopped landing (Phase 5b's DDI 8 hang, docs\
     * decisions\2026-12-19-cezanne-dx9-device-first-run.md). */
    if (v9x_vi_cp_soc15()) {
        v9x_vi_cp_log_text(file, "[CezanneCpBatches]\r\n");
        v9x_vi_cp_log_hex(file, "Tag=", tag);
        v9x_vi_cp_log_hex(file, "Spins=", spins);
        v9x_vi_cp_log_hex(file, "Sequence=", v9x_vi_cp_sequence);
        v9x_vi_cp_log_hex(file, "Fence=", v9x_vi_cp_fence_dword());
        v9x_vi_cp_log_history(file, v9x_vi_cp_fence_dword());
        (void)FlushFileBuffers(file);
        CloseHandle(file);
        return;
    }
    v9x_vi_cp_log_text(file, "[CarrizoCp]\r\n");
    v9x_vi_cp_log_hex(file, "Tag=", tag);
    v9x_vi_cp_log_hex(file, "Spins=", spins);
    v9x_vi_cp_log_hex(file, "Wptr=", v9x_vi_cp_wptr);
    v9x_vi_cp_log_hex(file, "Sequence=", v9x_vi_cp_sequence);
    v9x_vi_cp_log_hex(file, "Fence=",
                      v9x_vi_cp_window(V9X_VI_CP_WINDOW_FENCE)[0]);
    v9x_vi_cp_log_hex(file, "CP_RB0_RPTR=",
                      v9x_vi_cp_read32(V9X_VI_CP_RB0_RPTR));
    v9x_vi_cp_log_hex(file, "CP_RB0_WPTR=",
                      v9x_vi_cp_read32(V9X_VI_CP_RB0_WPTR));
    v9x_vi_cp_log_hex(file, "CP_ME_CNTL=", v9x_vi_cp_read32(V9X_VI_CP_ME_CNTL));
    v9x_vi_cp_log_hex(file, "CP_STAT=", v9x_vi_cp_read32(V9X_VI_CP_CP_STAT));
    v9x_vi_cp_log_hex(file, "GRBM_STATUS=",
                      v9x_vi_cp_read32(V9X_VI_CP_GRBM_STATUS));
    v9x_vi_cp_log_hex(file, "RLC_CNTL=",
                      v9x_vi_cp_read32(v9x_vi_cp_chip->rlc_cntl));
    v9x_vi_cp_log_hex(file, "SCRATCH_REG0=",
                      v9x_vi_cp_read32(v9x_vi_cp_scratch_reg()));
    v9x_vi_cp_log_hex(file, "CP_STALLED_STAT1=",
                      v9x_vi_cp_read32(V9X_VI_CP_STALLED_STAT1));
    v9x_vi_cp_log_hex(file, "CP_STALLED_STAT2=",
                      v9x_vi_cp_read32(V9X_VI_CP_STALLED_STAT2));
    v9x_vi_cp_log_hex(file, "CP_STALLED_STAT3=",
                      v9x_vi_cp_read32(V9X_VI_CP_STALLED_STAT3));
    v9x_vi_cp_log_hex(file, "CP_BUSY_STAT=",
                      v9x_vi_cp_read32(V9X_VI_CP_BUSY_STAT));
    v9x_vi_cp_log_hex(file, "CP_COHER_STATUS=",
                      v9x_vi_cp_read32(V9X_VI_CP_COHER_STATUS));
    /* The read pointer the CP writes back to memory, beside the
     * register; and the register again a few times, whether it moves. */
    v9x_vi_cp_log_hex(file, "RptrWriteback=",
                      v9x_vi_cp_window(V9X_VI_CP_WINDOW_WRITEBACK)[0]);
    for (index = 0ul; index < V9X_VI_CP_RECORD_RPTR_READS; ++index) {
        v9x_vi_cp_delay();
        v9x_vi_cp_log_hex(file, "CP_RB0_RPTR_again=",
                          v9x_vi_cp_read32(V9X_VI_CP_RB0_RPTR));
    }
    v9x_vi_cp_log_history(file, completed);
    v9x_vi_cp_log_text(file, "[Ring]\r\n");
    v9x_vi_cp_log_hex(file, "RingFirst=",
                      (v9x_vi_cp_wptr - V9X_VI_CP_RECORD_RING_DWORDS) &
                      (V9X_VI_CP_RING_DWORDS - 1ul));
    for (index = 0ul; index < V9X_VI_CP_RECORD_RING_DWORDS; ++index) {
        v9x_vi_cp_log_hex(file, "",
                          v9x_vi_cp_window(V9X_VI_CP_WINDOW_RING)[
                              (v9x_vi_cp_wptr -
                               V9X_VI_CP_RECORD_RING_DWORDS + index) &
                              (V9X_VI_CP_RING_DWORDS - 1ul)]);
    }
    (void)FlushFileBuffers(file);
    CloseHandle(file);
}

/* The CP halted and the RLC stopped: what the BIOS left and what the probe
 * put back after each run. */
static void v9x_vi_cp_halt(void)
{
    v9x_vi_cp_modify32(V9X_VI_CP_ME_CNTL, 0ul, V9X_VI_CP_HALTS);
    v9x_vi_cp_delay();
    v9x_vi_cp_modify32(v9x_vi_cp_chip->rlc_cntl, V9X_VI_CP_RLC_ENABLE, 0ul);
}

/* Gives the CP up for the HAL's life, the fault traced once with the
 * pointers as they stood. */
static void v9x_vi_cp_quarantine(DWORD tag)
{
    DWORD address;

    /* The Cezanne: eng_soc15.c halts its own CP. The record reads VI
     * registers, so there is none; the trace keeps the tag. */
    if (v9x_vi_cp_soc15()) {
        if (v9x_hal->engine.idle_timeouts == 0ul) {
            v9x_vi_cp_write_record(tag, V9X_VI_CP_LOG_PATH, 0ul);
        }
        v9x_soc15_cp_give_up();
        if (v9x_hal->engine.idle_timeouts++ == 0ul) {
            v9x_trace_flush_fault(tag, 0ul);
        }
        v9x_vi_cp_state = V9X_VI_CP_FAILED;
        v9x_vi_cp_dirty = 0;
        return;
    }
    address = ((v9x_vi_cp_read32(V9X_VI_CP_RB0_RPTR) & 0xfffful) << 16) |
              (v9x_vi_cp_wptr & 0xfffful);
    if (v9x_hal->engine.idle_timeouts == 0ul) {
        v9x_vi_cp_write_record(tag, V9X_VI_CP_LOG_PATH, 0ul);
    }
    v9x_vi_cp_halt();
    if (v9x_hal->engine.idle_timeouts++ == 0ul) {
        v9x_trace_flush_fault(tag, address);
    }
    v9x_vi_cp_state = V9X_VI_CP_FAILED;
    v9x_vi_cp_dirty = 0;
}

/* Moves the write pointer after the CPU's writes are out of the
 * write-combining buffers and through HDP. */
static void v9x_vi_cp_kick(void)
{
    v9x_wc_drain();
    v9x_vi_cp_write32(V9X_VI_CP_HDP_MEM_FLUSH, 1ul);
    v9x_vi_cp_write32(V9X_VI_CP_RB0_WPTR, v9x_vi_cp_wptr);
}

/*
 * Dwords the CP has not yet read, between its read pointer and ours.
 *
 * The read pointer is the one the CP writes back to memory (RB0_RPTR_ADDR,
 * the window's WRITEBACK), as Linux radeon reads it on these chips, not
 * the CP_RB0_RPTR register. On the Oland, in 3DMark 2001 SE, the register
 * read 480h four times over while the write-back said 400h and our write
 * pointer stood at 410h: a register value past the write pointer, which
 * read as a ring 0F90h dwords full. The ring-space wait then spun its
 * whole budget on that register, the ME stood waiting on a register read
 * of its own (CP_STALLED_STAT1 ME_WAITING_ON_REG_READ_DATA,
 * RCIU_STALLED_ON_ME_READ; GRBM_STATUS SRBM_RQ_PENDING), and the CP was
 * given up (docs\issues\2026-11-17-oland-3dmark2001se-cp-stall-hang.md).
 * Every earlier stall record had the register past the write pointer too.
 * Polling memory also keeps this wait off the register bus.
 */
static DWORD v9x_vi_cp_pending(void)
{
    DWORD rptr = v9x_vi_cp_window(V9X_VI_CP_WINDOW_WRITEBACK)[0] &
                 (V9X_VI_CP_RING_DWORDS - 1ul);

    return (v9x_vi_cp_wptr - rptr) & (V9X_VI_CP_RING_DWORDS - 1ul);
}

/*
 * count dwords into the ring, which the caller has padded to the CP's
 * 16-dword fetch, then the write pointer. A stream that would cross the
 * ring's end is put after NOP padding to it, from the start; the room is
 * waited for, as the read pointer leaves it. Non-zero on success.
 */
static int v9x_vi_cp_put(const v9x_u32 *dwords, DWORD count)
{
    volatile DWORD *ring = v9x_vi_cp_window(V9X_VI_CP_WINDOW_RING);
    DWORD needed = count;
    DWORD pending;
    DWORD spins;
    struct v9x_stall_wait stall;
    DWORD index;

    if (count == 0ul || count >= V9X_VI_CP_RING_DWORDS / 2ul ||
        (count % V9X_VI_RING_ALIGN_DWORDS) != 0ul) {
        return 0;
    }
    if (v9x_vi_cp_soc15()) {
        return v9x_soc15_cp_put(dwords, count);
    }
    /* The write pointer read back, against ours: a record the first time
     * they differ. One put in V9X_VI_CP_WPTR_CHECK_EVERY: it is an
     * uncached register read, 0.8 % of the Oland's 3DMark 2000 samples
     * when every batch paid it; the Oland has no V9XCPWPT.TXT, so it has
     * not fired there. */
    if (!v9x_vi_cp_wptr_written &&
        (++v9x_vi_cp_puts % V9X_VI_CP_WPTR_CHECK_EVERY) == 0ul &&
        (v9x_vi_cp_read32(V9X_VI_CP_RB0_WPTR) &
         (V9X_VI_CP_RING_DWORDS - 1ul)) != v9x_vi_cp_wptr) {
        v9x_vi_cp_wptr_written = 1;
        v9x_vi_cp_write_record(V9X_VI_CP_FAULT_WPTR, V9X_VI_CP_WPTR_PATH,
                               v9x_vi_cp_read32(V9X_VI_CP_RB0_WPTR));
    }
    if (v9x_vi_cp_wptr + count > V9X_VI_CP_RING_DWORDS) {
        needed += V9X_VI_CP_RING_DWORDS - v9x_vi_cp_wptr;
    }
    pending = v9x_vi_cp_pending();
    v9x_stall_wait_begin(&stall, pending, V9X_VI_CP_SPINS);
    for (spins = 0ul; V9X_VI_CP_RING_DWORDS - 1ul - pending < needed;
         ++spins) {
        if (!v9x_stall_wait_go_on(&stall, pending)) {
            return 0;
        }
        pending = v9x_vi_cp_pending();
    }
    if (spins >= V9X_VI_CP_SLOW_SPINS && !v9x_vi_cp_slow_written) {
        v9x_vi_cp_slow_written = 1;
        v9x_vi_cp_write_record(V9X_VI_CP_FAULT_SLOW, V9X_VI_CP_SLOW_PATH,
                               spins);
    }
    if (v9x_vi_cp_wptr + count > V9X_VI_CP_RING_DWORDS) {
        while (v9x_vi_cp_wptr < V9X_VI_CP_RING_DWORDS) {
            ring[v9x_vi_cp_wptr++] = v9x_vi_cp_chip->gfx6 ?
                                     V9X_VI_RING_NOP_GFX6 : V9X_VI_RING_NOP;
        }
        v9x_vi_cp_wptr = 0ul;
    }
    for (index = 0ul; index < count; ++index) {
        ring[v9x_vi_cp_wptr++] = dwords[index];
    }
    v9x_vi_cp_wptr &= V9X_VI_CP_RING_DWORDS - 1ul;
    v9x_vi_cp_kick();
    return 1;
}

/* The last batch's fence landed, within the given reads. */
static int v9x_vi_cp_poll_fence(DWORD reads)
{
    while (reads-- != 0ul) {
        if (v9x_vi_cp_fence_dword() == v9x_vi_cp_sequence) {
            return 1;
        }
    }
    return 0;
}

/* The CP waited for until it passes fence. Zero once the fence dword has
 * stood still for V9X_VI_CP_SPINS reads: a CP that still writes fences is
 * working, however long all of it takes. */
static int v9x_vi_cp_outwait_fence(DWORD fence)
{
    struct v9x_stall_wait stall;
    DWORD seen = v9x_vi_cp_fence_dword();

    v9x_stall_wait_begin(&stall, seen, V9X_VI_CP_SPINS);
    while ((long)(seen - fence) < 0l) {
        if (!v9x_stall_wait_go_on(&stall, seen)) {
            return 0;
        }
        seen = v9x_vi_cp_fence_dword();
    }
    return 1;
}

/* SCRATCH_REG0's byte offset: a uconfig register on CI and VI, a config
 * one at 8500h on SI. */
static DWORD v9x_vi_cp_scratch_reg(void)
{
    return v9x_vi_cp_chip->gfx6 ? V9X_VI_CP_SI_SCRATCH_REG0
                                : V9X_VI_CP_SCRATCH_REG0;
}

/* A stream for the ring, in the builders' GFX6 mode on Oland and GFX9
 * mode on the Cezanne (its fence a RELEASE_MEM, vi_3d.c). */
static void v9x_vi_cp_stream_init(struct v9x_vi_pm4 *stream)
{
    v9x_vi_pm4_init(stream, v9x_vi_cp_stream,
                    sizeof(v9x_vi_cp_stream) / sizeof(v9x_vi_cp_stream[0]));
    stream->gfx6 = v9x_vi_cp_chip->gfx6 ? 1ul : 0ul;
    stream->gfx7 = v9x_vi_cp_chip->gcn2_shaders ? 1ul : 0ul;
    stream->gfx9 = v9x_vi_cp_soc15() ? 1ul : 0ul;
}

/* A stream padded and through the ring, then SCRATCH_REG0 waited for. */
static int v9x_vi_cp_run_scratch(struct v9x_vi_pm4 *stream, DWORD value)
{
    if (v9x_vi_cp_chip->gfx6) {
        v9x_vi_pm4_set_config(stream, V9X_VI_CP_SI_SCRATCH_INDEX, value);
    } else {
        v9x_vi_pm4_set_uconfig(stream, V9X_VI_CP_SCRATCH_INDEX, value);
    }
    v9x_vi_pm4_pad(stream);
    return stream->overflow == 0ul &&
           v9x_vi_cp_put(stream->dwords, stream->count) &&
           v9x_vi_cp_wait(v9x_vi_cp_scratch_reg(), 0xfffffffful, value);
}

/* The golden registers and gpu_init's writes (vi_gpu_init.c), as
 * amdgpu_program_register_sequence applies them. The list is 3 KiB, past
 * the HAL's stack-frame limit, so it is a static, built when the CP
 * starts. */
static struct v9x_vi_reg_seq v9x_vi_cp_init_ops[V9X_VI_GPU_INIT_OPS_MAX];

/*
 * Cape Verde's, Pitcairn's and Tahiti's list: what gfx_v6_0_constants_init
 * reads, read here, and si_gpu_init.c's list from it. For each shader
 * engine and array, selected through GRBM_GFX_INDEX as select_se_sh does,
 * the RB and CU disable registers (fuse | user), then broadcast again; and
 * MC_ARB_RAMCFG and the TCC disables, which are not per engine. Linux
 * reads them after the golden lists, which write none of them
 * (test_si_gpu.c holds every chip's list to that), so reading them first
 * reads the same. The Oland's list stays the measured constant one
 * (v9x_si_gpu_init_ops). 0 for a device id that is none of the three.
 */
static v9x_u32 v9x_vi_cp_si_read_ops(struct v9x_vi_reg_seq *ops,
                                     v9x_u32 capacity)
{
    struct v9x_si_gpu_config config;
    v9x_u32 engines;
    v9x_u32 arrays;
    v9x_u32 se;
    v9x_u32 sh;

    config.chip = v9x_si_chip_for_device(v9x_hal->engine.pci_device);
    if (config.chip == V9X_SI_CHIP_OLAND ||
        v9x_si_chip_shape(config.chip, &engines, &arrays) != V9X_STATUS_OK ||
        engines > V9X_SI_MAX_SE || arrays > V9X_SI_MAX_SH) {
        return 0ul;
    }
    for (se = 0ul; se < V9X_SI_MAX_SE; ++se) {
        for (sh = 0ul; sh < V9X_SI_MAX_SH; ++sh) {
            config.rb_disable[se][sh] = 0ul;
            config.cu_disable[se][sh] = 0ul;
        }
    }
    for (se = 0ul; se < engines; ++se) {
        for (sh = 0ul; sh < arrays; ++sh) {
            v9x_vi_cp_write32(V9X_SI_GRBM_GFX_INDEX,
                              v9x_si_grbm_select(se, sh));
            config.rb_disable[se][sh] =
                v9x_vi_cp_read32(V9X_SI_CC_RB_BACKEND_DISABLE) |
                v9x_vi_cp_read32(V9X_SI_GC_USER_RB_BACKEND_DISABLE);
            config.cu_disable[se][sh] =
                v9x_vi_cp_read32(V9X_SI_CC_GC_SHADER_ARRAY_CONFIG) |
                v9x_vi_cp_read32(V9X_SI_GC_USER_SHADER_ARRAY_CONFIG);
        }
    }
    v9x_vi_cp_write32(V9X_SI_GRBM_GFX_INDEX, V9X_SI_GRBM_BROADCAST);
    config.mc_arb_ramcfg = v9x_vi_cp_read32(V9X_SI_MC_ARB_RAMCFG);
    config.tcc_disable = v9x_vi_cp_read32(V9X_SI_CGTS_TCC_DISABLE) |
                         v9x_vi_cp_read32(V9X_SI_CGTS_USER_TCC_DISABLE);
    return v9x_si_gpu_init_ops_for(&config, ops, capacity);
}

/* The chip's list, applied. 0 if it built none: the bring-up stops there
 * rather than start a CP on an engine left unconfigured. */
static int v9x_vi_cp_gpu_init(void)
{
    struct v9x_vi_reg_seq *ops = v9x_vi_cp_init_ops;
    DWORD count;
    DWORD index;

    count = v9x_vi_cp_chip->gpu_init_ops(ops, V9X_VI_GPU_INIT_OPS_MAX);
    if (count == 0ul) {
        return 0;
    }
    for (index = 0ul; index < count; ++index) {
        if (ops[index].clear == 0xfffffffful) {
            v9x_vi_cp_write32(ops[index].offset, ops[index].set);
        } else {
            v9x_vi_cp_modify32(ops[index].offset, ops[index].clear,
                               ops[index].set);
        }
        (void)v9x_vi_cp_read32(V9X_VI_CP_SRBM_STATUS);
    }
    return 1;
}

/* An image through its port: address 0, the data, then the version in the
 * address register, as Linux does for each. GFX6 puts 0 back instead, as
 * gfx_v6_0_cp_gfx_load_microcode does. */
static void v9x_vi_cp_load(DWORD address, DWORD data, const v9x_u32 *image,
                           DWORD dwords, DWORD version)
{
    DWORD index;

    v9x_vi_cp_write32(address, 0ul);
    for (index = 0ul; index < dwords; ++index) {
        v9x_vi_cp_write32(data, image[index]);
    }
    v9x_vi_cp_write32(address, v9x_vi_cp_chip->gfx6 ? 0ul : version);
}

/* GFX6's rlc_resume (gfx_v6_0.c), as V9XSICP ran it: stop, the GUI-idle
 * interrupts off, the SERDES pair idle, reset, Linux's RL/LB/MC/UCODE
 * values, the microcode through the indexed port, start. Load balancing
 * stays off. Linux's wait for RLC_STAT to settle before the reset is not
 * made: on W9QI0DAD its busy bit stays set from a previous run until the
 * reset, and Linux carries on after the timeout anyway
 * (docs\decisions\2026-11-16-oland-gpu-init.md). */
static int v9x_vi_cp_rlc_resume_gfx6(void)
{
    DWORD index;

    v9x_vi_cp_write32(v9x_vi_cp_chip->rlc_cntl, 0ul);
    v9x_vi_cp_modify32(V9X_VI_CP_INT_CNTL_RING0,
                       v9x_vi_cp_chip->gui_idle_ints, 0ul);
    if (!v9x_vi_cp_wait(v9x_vi_cp_chip->serdes_cu, 0xfffffffful, 0ul) ||
        !v9x_vi_cp_wait(v9x_vi_cp_chip->serdes_noncu, 0xfffffffful, 0ul)) {
        return 0;
    }
    v9x_vi_cp_write32(V9X_VI_CP_GRBM_SOFT_RESET, V9X_VI_CP_SOFT_RESET_RLC);
    v9x_vi_cp_delay();
    v9x_vi_cp_write32(V9X_VI_CP_GRBM_SOFT_RESET, 0ul);
    v9x_vi_cp_delay();
    v9x_vi_cp_write32(V9X_VI_CP_SI_RLC_RL_BASE, 0ul);
    v9x_vi_cp_write32(V9X_VI_CP_SI_RLC_RL_SIZE, 0ul);
    v9x_vi_cp_write32(V9X_VI_CP_SI_RLC_LB_CNTL, 0ul);
    v9x_vi_cp_write32(V9X_VI_CP_SI_RLC_LB_CNTR_MAX, 0xfffffffful);
    v9x_vi_cp_write32(V9X_VI_CP_SI_RLC_LB_CNTR_INIT, 0ul);
    v9x_vi_cp_write32(V9X_VI_CP_SI_RLC_LB_INIT_CU, 0xfffffffful);
    v9x_vi_cp_write32(V9X_VI_CP_SI_RLC_MC_CNTL, 0ul);
    v9x_vi_cp_write32(V9X_VI_CP_SI_RLC_UCODE_CNTL, 0ul);
    for (index = 0ul; index < v9x_vi_cp_chip->rlc_dwords; ++index) {
        v9x_vi_cp_write32(v9x_vi_cp_chip->rlc_addr, index);
        v9x_vi_cp_write32(v9x_vi_cp_chip->rlc_data,
                          v9x_vi_cp_chip->rlc[index]);
    }
    v9x_vi_cp_write32(v9x_vi_cp_chip->rlc_addr, 0ul);
    v9x_vi_cp_write32(v9x_vi_cp_chip->rlc_cntl, V9X_VI_CP_RLC_ENABLE);
    v9x_vi_cp_delay();
    return 1;
}

/* GFX6's cp_gfx_load_microcode and cp_gfx_resume for ring 0, then the
 * unhalt; cp_gfx_start's ME_INITIALIZE follows from v9x_vi_cp_start. */
static void v9x_vi_cp_ring_resume_gfx6(void)
{
    DWORD ring_low = v9x_vi_cp_window_low + V9X_VI_CP_WINDOW_RING;

    v9x_vi_cp_write32(V9X_VI_CP_ME_CNTL, V9X_VI_CP_HALTS);
    v9x_vi_cp_write32(V9X_VI_CP_SI_SCRATCH_UMSK, 0ul);
    v9x_vi_cp_delay();
    v9x_vi_cp_load(v9x_vi_cp_chip->pfp_addr, v9x_vi_cp_chip->pfp_data,
                   v9x_vi_cp_chip->pfp, v9x_vi_cp_chip->pfp_dwords, 0ul);
    v9x_vi_cp_load(v9x_vi_cp_chip->ce_addr, v9x_vi_cp_chip->ce_data,
                   v9x_vi_cp_chip->ce, v9x_vi_cp_chip->ce_dwords, 0ul);
    v9x_vi_cp_load(v9x_vi_cp_chip->me_addr, v9x_vi_cp_chip->me_data,
                   v9x_vi_cp_chip->me, v9x_vi_cp_chip->me_dwords, 0ul);
    v9x_vi_cp_write32(V9X_VI_CP_SI_ME_RAM_RADDR, 0ul);

    v9x_vi_cp_write32(V9X_VI_CP_SI_SEM_WAIT_TIMER, 0ul);
    v9x_vi_cp_write32(V9X_VI_CP_SI_SEM_INCOMPLETE, 0ul);
    v9x_vi_cp_write32(V9X_VI_CP_RB_WPTR_DELAY, 0ul);
    v9x_vi_cp_write32(V9X_VI_CP_SI_CP_DEBUG, 0ul);
    v9x_vi_cp_write32(V9X_VI_CP_SI_SCRATCH_ADDR, 0ul);
    v9x_vi_cp_write32(V9X_VI_CP_RB0_CNTL, v9x_vi_cp_chip->rb_cntl);
    v9x_vi_cp_write32(V9X_VI_CP_RB0_CNTL,
                      v9x_vi_cp_chip->rb_cntl | V9X_VI_CP_RB_RPTR_WR_ENA);
    v9x_vi_cp_write32(V9X_VI_CP_RB0_WPTR, 0ul);
    v9x_vi_cp_write32(V9X_VI_CP_RB0_RPTR, 0ul);
    v9x_vi_cp_write32(V9X_VI_CP_RB0_RPTR_ADDR,
                      v9x_vi_cp_window_low + V9X_VI_CP_WINDOW_WRITEBACK);
    v9x_vi_cp_write32(V9X_VI_CP_RB0_RPTR_ADDR_HI, v9x_vi_cp_high & 0xfful);
    v9x_vi_cp_write32(V9X_VI_CP_SI_SCRATCH_UMSK, 0ul);
    v9x_vi_cp_delay();
    v9x_vi_cp_write32(V9X_VI_CP_RB0_CNTL, v9x_vi_cp_chip->rb_cntl);
    v9x_vi_cp_write32(V9X_VI_CP_RB0_BASE,
                      (ring_low >> 8) | ((v9x_vi_cp_high & 0xfful) << 24));
    v9x_vi_cp_write32(V9X_VI_CP_HDP_MEM_FLUSH, 1ul);
    v9x_vi_cp_write32(V9X_VI_CP_ME_CNTL, 0ul);
    v9x_vi_cp_delay();
    v9x_vi_cp_wptr = 0ul;
}

/* cp_gfx_start's first submission on GFX6: ME_INITIALIZE, then the CE
 * partitions. Non-zero once it is through the ring; the ring test that
 * follows is what shows the ME took it. */
static int v9x_vi_cp_me_initialize(void)
{
    struct v9x_vi_pm4 stream;

    v9x_vi_cp_stream_init(&stream);
    v9x_vi_pm4_put(&stream,
                   V9X_VI_PACKET3(V9X_VI_CP_SI_P3_ME_INITIALIZE, 5ul));
    v9x_vi_pm4_put(&stream, 1ul);
    v9x_vi_pm4_put(&stream, 0ul);
    v9x_vi_pm4_put(&stream, V9X_VI_CP_SI_MAX_CONTEXT);
    v9x_vi_pm4_put(&stream, V9X_VI_CP_SI_DEVICE_ID_1);
    v9x_vi_pm4_put(&stream, 0ul);
    v9x_vi_pm4_put(&stream, 0ul);
    v9x_vi_pm4_put(&stream, V9X_VI_PACKET3(V9X_VI_CP_SI_P3_SET_BASE, 2ul));
    v9x_vi_pm4_put(&stream, V9X_VI_CP_SI_CE_PARTITION_BASE);
    v9x_vi_pm4_put(&stream, 0xc000ul);
    v9x_vi_pm4_put(&stream, 0xe000ul);
    v9x_vi_pm4_pad(&stream);
    return stream.overflow == 0ul &&
           v9x_vi_cp_put(stream.dwords, stream.count);
}

/* rlc_resume: rlc_stop, CG off, PG off, rlc_reset, the microcode,
 * rlc_start. The SERDES waits are wait_for_rlc_serdes's. */
static int v9x_vi_cp_rlc_resume(void)
{
    v9x_vi_cp_modify32(v9x_vi_cp_chip->rlc_cntl, V9X_VI_CP_RLC_ENABLE, 0ul);
    v9x_vi_cp_modify32(V9X_VI_CP_INT_CNTL_RING0,
                       v9x_vi_cp_chip->gui_idle_ints, 0ul);
    if (!v9x_vi_cp_wait(v9x_vi_cp_chip->serdes_cu, 0xfffffffful, 0ul) ||
        !v9x_vi_cp_wait(v9x_vi_cp_chip->serdes_noncu,
                        v9x_vi_cp_chip->noncu_busy,
                        0ul)) {
        return 0;
    }
    v9x_vi_cp_modify32(v9x_vi_cp_chip->rlc_cgcg_cgls, V9X_VI_CP_CGCG_CGLS, 0ul);
    v9x_vi_cp_write32(v9x_vi_cp_chip->rlc_pg_cntl, 0ul);
    v9x_vi_cp_write32(V9X_VI_CP_GRBM_SOFT_RESET, V9X_VI_CP_SOFT_RESET_RLC);
    v9x_vi_cp_delay();
    v9x_vi_cp_write32(V9X_VI_CP_GRBM_SOFT_RESET, 0ul);
    v9x_vi_cp_delay();
    v9x_vi_cp_load(v9x_vi_cp_chip->rlc_addr, v9x_vi_cp_chip->rlc_data,
                   v9x_vi_cp_chip->rlc, v9x_vi_cp_chip->rlc_dwords,
                   *v9x_vi_cp_chip->rlc_version);
    v9x_vi_cp_modify32(v9x_vi_cp_chip->rlc_cntl, 0ul, V9X_VI_CP_RLC_ENABLE);
    v9x_vi_cp_delay();
    return 1;
}

/* cp_gfx_load_microcode, cp_gfx_resume's ring registers and cp_gfx_start's
 * CP registers and unhalt. The ring's 40-bit address >> 8: bits 39:32 land
 * in RB0_BASE 31:24, and RB0_BASE_HI takes what is above, nothing. */
static void v9x_vi_cp_ring_resume(void)
{
    DWORD ring_low = v9x_vi_cp_window_low + V9X_VI_CP_WINDOW_RING;

    v9x_vi_cp_modify32(V9X_VI_CP_ME_CNTL, 0ul, V9X_VI_CP_HALTS);
    v9x_vi_cp_delay();
    v9x_vi_cp_load(v9x_vi_cp_chip->pfp_addr, v9x_vi_cp_chip->pfp_data,
                   v9x_vi_cp_chip->pfp, v9x_vi_cp_chip->pfp_dwords,
                   *v9x_vi_cp_chip->pfp_version);
    v9x_vi_cp_load(v9x_vi_cp_chip->ce_addr, v9x_vi_cp_chip->ce_data,
                   v9x_vi_cp_chip->ce, v9x_vi_cp_chip->ce_dwords,
                   *v9x_vi_cp_chip->ce_version);
    v9x_vi_cp_load(v9x_vi_cp_chip->me_addr, v9x_vi_cp_chip->me_data,
                   v9x_vi_cp_chip->me, v9x_vi_cp_chip->me_dwords,
                   *v9x_vi_cp_chip->me_version);

    v9x_vi_cp_write32(V9X_VI_CP_RB_WPTR_DELAY, 0ul);
    v9x_vi_cp_write32(V9X_VI_CP_RB_VMID, 0ul);
    v9x_vi_cp_write32(V9X_VI_CP_RB0_CNTL, v9x_vi_cp_chip->rb_cntl);
    v9x_vi_cp_write32(V9X_VI_CP_RB0_CNTL,
                      v9x_vi_cp_chip->rb_cntl | V9X_VI_CP_RB_RPTR_WR_ENA);
    v9x_vi_cp_write32(V9X_VI_CP_RB0_WPTR, 0ul);
    v9x_vi_cp_write32(V9X_VI_CP_RB0_RPTR_ADDR,
                      v9x_vi_cp_window_low + V9X_VI_CP_WINDOW_WRITEBACK);
    v9x_vi_cp_write32(V9X_VI_CP_RB0_RPTR_ADDR_HI, v9x_vi_cp_high & 0xfful);
    v9x_vi_cp_delay();
    v9x_vi_cp_write32(V9X_VI_CP_RB0_CNTL, v9x_vi_cp_chip->rb_cntl);
    v9x_vi_cp_write32(V9X_VI_CP_RB0_BASE,
                      (ring_low >> 8) | ((v9x_vi_cp_high & 0xfful) << 24));
    v9x_vi_cp_write32(V9X_VI_CP_RB0_BASE_HI, 0ul);
    if (v9x_vi_cp_chip->doorbell) {
        v9x_vi_cp_modify32(V9X_VI_CP_RB_DOORBELL, V9X_VI_CP_DOORBELL_EN, 0ul);
    }

    v9x_vi_cp_write32(V9X_VI_CP_MAX_CONTEXT, V9X_VI_CP_MAX_CONTEXT_VALUE);
    v9x_vi_cp_write32(V9X_VI_CP_ENDIAN_SWAP, 0ul);
    v9x_vi_cp_write32(V9X_VI_CP_DEVICE_ID, 1ul);
    v9x_vi_cp_write32(V9X_VI_CP_HDP_MEM_FLUSH, 1ul);
    v9x_vi_cp_modify32(V9X_VI_CP_ME_CNTL, V9X_VI_CP_HALTS, 0ul);
    v9x_vi_cp_delay();
    v9x_vi_cp_wptr = 0ul;
}

/* The Direct3D shaders into their slots (V9X_VI_CP_SLOT_*); each fits its
 * 64 dwords. On Mullins each is rewritten as GCN 2 first; one the
 * translation refuses fails the bring-up rather than reach the chip. */
static int v9x_vi_cp_upload_shaders(void)
{
    v9x_u32 words[V9X_VI_CP_SHADER_BYTES / 4ul];
    volatile DWORD *slot;
    DWORD count;
    DWORD which;
    DWORD index;

    for (which = 0ul; which < V9X_VI_CP_SLOT_COUNT; ++which) {
        /* The TL2 and wide VSs, for two units and pixel shaders: SI's
         * words on the Oland and on Mullins, whose MUBUF, EXP and other
         * encodings here are the same (LLVM's gfx6_gfx7 tables). */
        if (which == V9X_VI_CP_SLOT_VS2 || which == V9X_VI_CP_SLOT_VS_WIDE ||
            which == V9X_VI_CP_SLOT_VS_WIDE9) {
            /* The Cezanne and the Carrizo: the same three in GFX9 MUBUF
             * words (si_shader.h), over vi_3d.c's V# (vertex_resource).
             * GCN 3 encodes them alike: LLVM's gfx8_asm_mubuf.s gives
             * "buffer_load_dwordx4 v[5:8], v0, s[8:11], s3 idxen
             * offset:4095" as E05C2FFF 03020500, as gfx9_asm_mubuf.s
             * does, and the rest of each program is GCN 3's words. */
            if (v9x_vi_cp_soc15() ||
                (!v9x_vi_cp_chip->gfx6 && !v9x_vi_cp_chip->gcn2_shaders)) {
                if ((which == V9X_VI_CP_SLOT_VS2 &&
                     v9x_si_shader_tl2_vs_gfx9(words, &count) !=
                         V9X_STATUS_OK) ||
                    (which == V9X_VI_CP_SLOT_VS_WIDE &&
                     v9x_si_shader_wide_vs_gfx9(words, &count) !=
                         V9X_STATUS_OK) ||
                    (which == V9X_VI_CP_SLOT_VS_WIDE9 &&
                     v9x_si_shader_wide9_vs_gfx9(words, &count) !=
                         V9X_STATUS_OK)) {
                    return 0;
                }
                slot = v9x_vi_cp_window(v9x_vi_cp_shaders_at() +
                                        which * V9X_VI_CP_SHADER_BYTES);
                for (index = 0ul; index < count; ++index) {
                    slot[index] = words[index];
                }
                continue;
            }
            if (which == V9X_VI_CP_SLOT_VS2 &&
                (V9X_SI_TL2_VS_DWORDS > V9X_VI_CP_SHADER_BYTES / 4ul ||
                 v9x_si_shader_tl2_vs(words, &count) != V9X_STATUS_OK)) {
                return 0;
            }
            if (which == V9X_VI_CP_SLOT_VS_WIDE &&
                (V9X_SI_WIDE_VS_DWORDS > V9X_VI_CP_SHADER_BYTES / 4ul ||
                 v9x_si_shader_wide_vs(words, &count) != V9X_STATUS_OK)) {
                return 0;
            }
            if (which == V9X_VI_CP_SLOT_VS_WIDE9 &&
                (V9X_SI_WIDE9_VS_DWORDS > V9X_VI_CP_SHADER_BYTES / 4ul ||
                 v9x_si_shader_wide9_vs(words, &count) != V9X_STATUS_OK)) {
                return 0;
            }
            slot = v9x_vi_cp_window(v9x_vi_cp_shaders_at() +
                                    which * V9X_VI_CP_SHADER_BYTES);
            for (index = 0ul; index < count; ++index) {
                slot[index] = words[index];
            }
            continue;
        }
        /* GFX6's TL VS is si_shader.c's (MUBUF, SI words already). */
        if (which == V9X_VI_CP_SLOT_VS && v9x_vi_cp_chip->gfx6) {
            if (V9X_SI_TL_VS_DWORDS > V9X_VI_CP_SHADER_BYTES / 4ul ||
                v9x_si_shader_tl_vs(words, &count) != V9X_STATUS_OK) {
                return 0;
            }
        } else if (which == V9X_VI_CP_SLOT_VS && v9x_vi_cp_soc15()) {
            /* GFX9's FLAT loads carry SADDR "off" (vi_shader.h); the
             * pixel shaders' words are GCN 3's (docs\decisions\
             * 2026-12-19-gfx9-shader-words.md). */
            count = v9x_vi_shader_tl_vs_gfx9(words);
        } else if (which == V9X_VI_CP_SLOT_VS) {
            count = v9x_vi_shader_tl_vs(words);
        } else if (which < V9X_VI_CP_SLOT_PS_SPECULAR_FIRST) {
            count = v9x_vi_shader_d3d_ps(which - V9X_VI_CP_SLOT_PS_FIRST, 0,
                                         words);
        } else {
            count = v9x_vi_shader_d3d_ps(
                which - V9X_VI_CP_SLOT_PS_SPECULAR_FIRST, 1, words);
        }
        if (v9x_vi_cp_chip->gcn2_shaders &&
            v9x_cik_shader_from_vi(words, count, 0) != V9X_STATUS_OK) {
            return 0;
        }
        if (v9x_vi_cp_chip->gfx6 && which != V9X_VI_CP_SLOT_VS &&
            v9x_si_shader_from_vi(words, count, 0) != V9X_STATUS_OK) {
            return 0;
        }
        slot = v9x_vi_cp_window(v9x_vi_cp_shaders_at() +
                                which * V9X_VI_CP_SHADER_BYTES);
        for (index = 0ul; index < count; ++index) {
            slot[index] = words[index];
        }
    }
    return 1;
}

/*
 * The Cezanne's start: no bring-up (eng_soc15.c's ring test did it and
 * left the CP running, with the clear state its CSIB names), only this
 * file's own state: the fence, the shader slots, the arena.
 */
static int v9x_vi_cp_start_soc15(void)
{
    if (!v9x_soc15_cp_addresses(&v9x_vi_cp_high, &v9x_vi_cp_window_low,
                                &v9x_vi_cp_heap_low)) {
        return 0;
    }
    v9x_vi_cp_state = V9X_VI_CP_FAILED;
    v9x_vi_cp_chip = &v9x_vi_cp_carrizo;
    v9x_vi_cp_sequence = 0ul;
    ++v9x_vi_cp_starts;
    v9x_vi_cp_window(V9X_VI_CP_SOC15_FENCE)[0] = 0xfffffffful;
    if (!v9x_vi_cp_upload_shaders()) {
        return 0;
    }
    v9x_vi_cp_vertex_at = 0ul;
    v9x_vi_cp_parts_reset();
    v9x_vi_cp_open = 0ul;
    v9x_vi_cp_open_surfaces = 0ul;
    v9x_vi_cp_unwaited_reset();
    v9x_vi_cp_sync = 1;
    v9x_vi_cp_dirty = 0;
    v9x_vi_cp_state = V9X_VI_CP_RUNNING;
    return 1;
}

/* The bring-up table of a chip with the Oland's identity bit, by the PCI
 * device id the 16-bit side matched (V9X_DD_ENGINE.pci_device): every cap
 * bit is taken, so the id is what tells Cape Verde, Pitcairn and Tahiti
 * from the Oland. The Oland's ids, and a zero id, keep the Oland's. */
static const struct v9x_vi_cp_chip *v9x_vi_cp_si_chip(void)
{
    DWORD chip = v9x_si_chip_for_device(v9x_hal->engine.pci_device);

    if (chip == V9X_SI_CHIP_VERDE) {
        return &v9x_vi_cp_verde;
    }
    if (chip == V9X_SI_CHIP_PITCAIRN) {
        return &v9x_vi_cp_pitcairn;
    }
    if (chip == V9X_SI_CHIP_TAHITI) {
        return &v9x_vi_cp_tahiti;
    }
    return &v9x_vi_cp_oland;
}

/* The bring-up, once. */
static int v9x_vi_cp_start(void)
{
    struct v9x_vi_pm4 stream;

    if (v9x_vi_cp_state == V9X_VI_CP_RUNNING) {
        return 1;
    }
    if (v9x_vi_cp_state != V9X_VI_CP_FAILED && v9x_vi_cp_soc15() &&
        v9x_vi_cp_mapped()) {
        return v9x_vi_cp_start_soc15();
    }
    if (v9x_vi_cp_state == V9X_VI_CP_FAILED || !v9x_vi_cp_mapped() ||
        !v9x_vi_window_address(&v9x_vi_cp_high, &v9x_vi_cp_window_low) ||
        !v9x_vi_heap_address(&v9x_vi_cp_high, &v9x_vi_cp_heap_low)) {
        return 0;
    }
    v9x_vi_cp_state = V9X_VI_CP_FAILED;
    if ((v9x_hal->engine.engine_caps & V9X_DD_ENGINE_CAP_VI_OLAND) != 0ul) {
        v9x_vi_cp_chip = v9x_vi_cp_si_chip();
    } else if ((v9x_hal->engine.engine_caps &
                V9X_DD_ENGINE_CAP_VI_MULLINS) != 0ul) {
        v9x_vi_cp_chip = &v9x_vi_cp_mullins;
    } else {
        v9x_vi_cp_chip = &v9x_vi_cp_carrizo;
    }

    /* The fence starts at a value no batch writes, so a fence the CP never
     * writes cannot read as landed. */
    v9x_vi_cp_sequence = 0ul;
    ++v9x_vi_cp_starts;
    v9x_vi_cp_window(V9X_VI_CP_WINDOW_FENCE)[0] = 0xfffffffful;
    if (!v9x_vi_cp_upload_shaders()) {
        return 0;
    }
    v9x_vi_cp_write32(v9x_vi_cp_scratch_reg(), V9X_VI_CP_SCRATCH_SEED);

    if (!v9x_vi_cp_gpu_init()) {
        v9x_vi_cp_quarantine(V9X_VI_CP_FAULT_START);
        return 0;
    }
    if (v9x_vi_cp_chip->gfx6) {
        if (!v9x_vi_cp_rlc_resume_gfx6()) {
            v9x_vi_cp_quarantine(V9X_VI_CP_FAULT_START);
            return 0;
        }
        v9x_vi_cp_ring_resume_gfx6();
        if (!v9x_vi_cp_me_initialize()) {
            v9x_vi_cp_quarantine(V9X_VI_CP_FAULT_START);
            return 0;
        }
    } else {
        if (!v9x_vi_cp_rlc_resume()) {
            v9x_vi_cp_quarantine(V9X_VI_CP_FAULT_START);
            return 0;
        }
        v9x_vi_cp_ring_resume();
    }

    /* Linux's ring test, then cp_gfx_start's whole stream with a second
     * scratch write behind it. */
    v9x_vi_cp_stream_init(&stream);
    if (!v9x_vi_cp_run_scratch(&stream, V9X_VI_CP_SCRATCH_TEST)) {
        v9x_vi_cp_quarantine(V9X_VI_CP_FAULT_START);
        return 0;
    }
    v9x_vi_cp_stream_init(&stream);
    v9x_vi_cp_chip->start(&stream);
    if (!v9x_vi_cp_run_scratch(&stream, V9X_VI_CP_SCRATCH_START)) {
        v9x_vi_cp_quarantine(V9X_VI_CP_FAULT_START);
        return 0;
    }
    v9x_vi_cp_vertex_at = 0ul;
    v9x_vi_cp_parts_reset();
    v9x_vi_cp_open = 0ul;
    v9x_vi_cp_open_surfaces = 0ul;
    v9x_vi_cp_unwaited_reset();
    v9x_vi_cp_sync = 1;
    v9x_vi_cp_dirty = 0;
    v9x_vi_cp_state = V9X_VI_CP_RUNNING;
    return 1;
}

int v9x_vi_cp_ready(void)
{
    return v9x_vi_cp_mapped() && v9x_vi_cp_state != V9X_VI_CP_FAILED;
}

/* Whether the CP was brought up and runs: si_clock_apply.c sets no clock
 * under it. */
int v9x_vi_cp_running(void)
{
    return v9x_vi_cp_state == V9X_VI_CP_RUNNING;
}

/* The DMA engine was given work: the next batch syncs the shader and
 * texture caches, which may hold what it overwrites. */
void v9x_vi_cp_note_dma(void)
{
    v9x_vi_cp_sync = 1;
}

/* The CPU wrote a resident vertex or index buffer (d3d_vbres.c): the next
 * batch syncs the caches, which may hold the block's old contents from a
 * draw that read it before. The write itself reaches memory at the next
 * kick (write-combining drained, HDP flushed). */
void v9x_vi_cp_note_cpu_write(void)
{
    v9x_vi_cp_sync = 1;
}

/* SDMA's queued work done before a batch: eng_vi.c's settle, or on the
 * Cezanne eng_soc15.c's. */
static int v9x_vi_cp_dma_settle(void)
{
    if (v9x_vi_cp_soc15()) {
        return v9x_soc15_dma_settle();
    }
    return v9x_vi_dma_settle();
}

int v9x_vi_cp_submit(const v9x_u32 *dwords, DWORD count, DWORD fence)
{
    if (dwords == 0 || !v9x_vi_cp_start()) {
        return 0;
    }
    if (!v9x_vi_cp_dma_settle()) {
        return 0;
    }
    if (!v9x_vi_cp_put(dwords, count)) {
        v9x_vi_cp_quarantine(V9X_VI_CP_FAULT_PUT);
        return 0;
    }
    v9x_vi_cp_remember(dwords, count, fence, v9x_vi_cp_vertex_at);
    v9x_vi_cp_sequence = fence;
    v9x_vi_cp_dirty = 1;
    v9x_vi_cp_close_parts(fence);
    /* Its stream began with the shader-cache sync (no caller of this sets
     * no_cache_sync), and its fence covers the open batches before it. */
    v9x_vi_cp_sync = 0;
    v9x_vi_cp_group_fenced();
    return 1;
}

/* The open batches' fence, on its own (v9x_vi_3d_fence); none open, nothing
 * to do. A fence that cannot be put gives the CP up, as a batch's would. */
int v9x_vi_cp_close(void)
{
    struct v9x_vi_pm4 stream;
    DWORD fence;

    if (v9x_vi_cp_open == 0ul || v9x_vi_cp_state != V9X_VI_CP_RUNNING) {
        return 1;
    }
    fence = v9x_vi_cp_fence_next();
    v9x_vi_cp_stream_init(&stream);
    if (v9x_vi_3d_fence(&stream, v9x_vi_cp_fence_low(), v9x_vi_cp_high,
                        fence) != V9X_STATUS_OK) {
        return 0;
    }
    v9x_vi_pm4_pad(&stream);
    if (stream.overflow != 0ul) {
        return 0;
    }
    if (!v9x_vi_cp_put(stream.dwords, stream.count)) {
        v9x_vi_cp_quarantine(V9X_VI_CP_FAULT_PUT);
        return 0;
    }
    v9x_vi_cp_remember(stream.dwords, stream.count, fence,
                       v9x_vi_cp_vertex_at);
    v9x_vi_cp_sequence = fence;
    v9x_vi_cp_close_parts(fence);
    v9x_vi_cp_group_fenced();
    return 1;
}

/*
 * A batch with no fence of its own (vi_3d.h's no_fence), drawing into the
 * colour target at target and the depth buffer at depth (0 for none), the
 * GPU addresses' low halves. The group is closed at once when it is
 * V9X_VI_CP_OPEN_MAX long, when an arena quarter was left since the last
 * fence (its next writer waits for the fence), or when the surfaces it
 * drew into no longer fit the list v9x_vi_cp_before_read checks. synced:
 * the batch begins with the shader-cache sync (v9x_vi_cp_sync_due).
 */
int v9x_vi_cp_submit_open(const v9x_u32 *dwords, DWORD count, DWORD target,
                          DWORD depth, int synced)
{
    DWORD drawn[2];
    DWORD which;
    DWORD index;
    int close = 0;

    /* A stream not built against the shadow wrote registers it does not
     * know. */
    if (!v9x_vi_cp_shadow_attached) {
        v9x_vi_pm4_shadow_forget(&v9x_vi_cp_shadow);
    }
    v9x_vi_cp_shadow_attached = 0;
    if (dwords == 0 || !v9x_vi_cp_start()) {
        v9x_vi_pm4_shadow_forget(&v9x_vi_cp_shadow);
        return 0;
    }
    if (!v9x_vi_cp_dma_settle()) {
        v9x_vi_pm4_shadow_forget(&v9x_vi_cp_shadow);
        return 0;
    }
    if (!v9x_vi_cp_put(dwords, count)) {
        v9x_vi_cp_quarantine(V9X_VI_CP_FAULT_PUT);
        return 0;
    }
    /* Logged under the fence that will cover it. */
    v9x_vi_cp_remember(dwords, count, v9x_vi_cp_fence_next(),
                       v9x_vi_cp_vertex_at);
    v9x_vi_cp_dirty = 1;
    ++v9x_vi_cp_open;
    if (synced) {
        v9x_vi_cp_sync = 0;
    }

    drawn[0] = target;
    drawn[1] = depth;
    for (which = 0ul; which < 2ul; ++which) {
        if (drawn[which] == 0ul) {
            continue;
        }
        for (index = 0ul; index < v9x_vi_cp_open_surfaces; ++index) {
            if (v9x_vi_cp_open_surface[index] == drawn[which]) {
                break;
            }
        }
        if (index < v9x_vi_cp_open_surfaces) {
            continue;
        }
        if (v9x_vi_cp_open_surfaces == V9X_VI_CP_OPEN_SURFACES) {
            /* Fenced by the close below, but in no list. */
            v9x_vi_cp_unwaited_any = 1;
            close = 1;
            continue;
        }
        v9x_vi_cp_open_surface[v9x_vi_cp_open_surfaces++] = drawn[which];
    }
    if (close || v9x_vi_cp_open >= V9X_VI_CP_OPEN_MAX ||
        v9x_vi_cp_parts_closing != 0ul) {
        return v9x_vi_cp_close();
    }
    return 1;
}

/* The ring held until the last fence put in it is written, so that what
 * follows reads what the fence flushed. The CPU does not wait. */
static int v9x_vi_cp_ring_wait(void)
{
    struct v9x_vi_pm4 stream;

    v9x_vi_cp_stream_init(&stream);
    if (v9x_vi_3d_fence_wait(&stream, v9x_vi_cp_fence_low(), v9x_vi_cp_high,
                             v9x_vi_cp_sequence) != V9X_STATUS_OK) {
        return 0;
    }
    v9x_vi_pm4_pad(&stream);
    if (stream.overflow != 0ul) {
        return 0;
    }
    if (!v9x_vi_cp_put(stream.dwords, stream.count)) {
        v9x_vi_cp_quarantine(V9X_VI_CP_FAULT_PUT);
        return 0;
    }
    v9x_vi_cp_remember(stream.dwords, stream.count, v9x_vi_cp_sequence,
                       v9x_vi_cp_vertex_at);
    v9x_vi_cp_unwaited_reset();
    return 1;
}

/* Before a batch that samples the surface at low: when an open batch drew
 * into it the group is closed, and when its flush has not been waited for
 * the ring waits. The end-of-pipe event is what flushes the colour and
 * depth caches to memory and invalidates the texture caches that would
 * read it. */
int v9x_vi_cp_before_read(DWORD low)
{
    DWORD index;

    if (low == 0ul || v9x_vi_cp_state != V9X_VI_CP_RUNNING) {
        return 1;
    }
    for (index = 0ul; index < v9x_vi_cp_open_surfaces; ++index) {
        if (v9x_vi_cp_open_surface[index] == low) {
            return v9x_vi_cp_close() && v9x_vi_cp_ring_wait();
        }
    }
    for (index = 0ul; index < v9x_vi_cp_unwaited_surfaces; ++index) {
        if (v9x_vi_cp_unwaited_surface[index] == low) {
            return v9x_vi_cp_ring_wait();
        }
    }
    return v9x_vi_cp_unwaited_any ? v9x_vi_cp_ring_wait() : 1;
}

/* Non-zero: the next batch must begin with the shader-cache sync. Asked
 * after the batch's arena space is taken, which is what can make it due;
 * cleared by the submission of a batch that carries one. */
int v9x_vi_cp_sync_due(void)
{
    return v9x_vi_cp_sync;
}

int v9x_vi_cp_drain(int wait)
{
    if (v9x_vi_cp_state != V9X_VI_CP_RUNNING || !v9x_vi_cp_dirty ||
        !v9x_vi_cp_mapped()) {
        return 1;
    }
    if (!v9x_vi_cp_close()) {
        return 0;
    }
    if (!(wait ? v9x_vi_cp_outwait_fence(v9x_vi_cp_sequence)
               : v9x_vi_cp_poll_fence(V9X_VI_CP_QUICK_READS))) {
        if (wait) {
            v9x_vi_cp_quarantine(V9X_VI_CP_FAULT_DRAIN);
        }
        return 0;
    }
    /* The fence read above went through HDP's invalidate on the Cezanne,
     * which is what these two do here. */
    if (!v9x_vi_cp_soc15()) {
        v9x_vi_cp_write32(V9X_VI_CP_HDP_MEM_FLUSH, 1ul);
        v9x_vi_cp_write32(V9X_VI_CP_HDP_DEBUG0, 1ul);
    }
    v9x_vi_cp_dirty = 0;
    v9x_vi_cp_unwaited_reset();
    return 1;
}

/* The fence the last batch submitted carries: what a flip queued behind
 * this frame waits for (eng_vi.c, v9x_vi_frame_mark). */
DWORD v9x_vi_cp_last_fence(void)
{
    /* Open batches are fenced first: the mark must cover them. A close
     * that fails has given the CP up, and every fence then reads as
     * passed (v9x_vi_cp_fence_passed). */
    (void)v9x_vi_cp_close();
    return v9x_vi_cp_sequence;
}

/*
 * Non-zero once the CP has written fence, or a later one, with one read of
 * the fence dword and no wait. A CP that is not running, or has nothing
 * outstanding since its last drain, has passed every fence; so has one
 * given up, whose work was dropped with it. Fences are written end of
 * pipe in submission order, so the dword only moves forward; the compare
 * allows for the counter's wrap.
 */
int v9x_vi_cp_fence_passed(DWORD fence)
{
    if (v9x_vi_cp_state != V9X_VI_CP_RUNNING || !v9x_vi_cp_dirty ||
        !v9x_vi_cp_mapped()) {
        return 1;
    }
    return (long)(v9x_vi_cp_fence_dword() - fence) >= 0l;
}

/* Waits, within the drain's budget, for the CP to pass fence; a CP that
 * does not is given up, as a drain that runs out is. */
static int v9x_vi_cp_wait_fence(DWORD fence)
{
    if (v9x_vi_cp_fence_passed(fence) || v9x_vi_cp_outwait_fence(fence)) {
        return 1;
    }
    v9x_vi_cp_quarantine(V9X_VI_CP_FAULT_DRAIN);
    return 0;
}

/*
 * The arena's part about to be written again is free: the batch that last
 * read it has passed its fence. A part whose closing fence is still to be
 * assigned (no batch submitted since it was left) is drained instead, as
 * every wrap used to be.
 */
static int v9x_vi_cp_part_free(DWORD part)
{
    if ((v9x_vi_cp_parts_closing & (1ul << part)) != 0ul) {
        if (!v9x_vi_cp_drain(1)) {
            return 0;
        }
        v9x_vi_cp_parts_closing &= ~(1ul << part);
        v9x_vi_cp_part_fenced[part] = 0;
        return 1;
    }
    if (!v9x_vi_cp_part_fenced[part]) {
        return 1;
    }
    if (!v9x_vi_cp_wait_fence(v9x_vi_cp_part_fence[part])) {
        return 0;
    }
    v9x_vi_cp_part_fenced[part] = 0;
    return 1;
}

int v9x_vi_cp_vertex_space(DWORD bytes, volatile DWORD **linear,
                           DWORD *gpu_low)
{
    DWORD rounded = (bytes + 0xfful) & ~0xfful;
    DWORD at;
    DWORD last;

    if (bytes == 0ul || rounded > V9X_VI_CP_VERTEX_PART_BYTES ||
        !v9x_vi_cp_start()) {
        return 0;
    }
    /*
     * The arena is used in order and wraps at its end. It used to drain
     * the whole CP at every wrap: the CPU waited for everything queued, on
     * the Oland 7.5 % of 3DMark 2000's samples with flips queued (docs\
     * decisions\2026-11-17-oland-queued-flips.md). Now each quarter keeps
     * the fence of the first batch submitted after it was left, which is
     * at or after every batch that read it, and writing into a quarter
     * again waits only for that fence: three quarters of the arena ago.
     * An allocation is at most a quarter, so it touches at most the part
     * it starts in and the next.
     */
    at = v9x_vi_cp_vertex_at;
    if (at + rounded > V9X_VI_CP_VERTEX_BYTES) {
        at = 0ul;
    }
    last = (at + rounded - 1ul) / V9X_VI_CP_VERTEX_PART_BYTES;
    while (v9x_vi_cp_part_current != last) {
        DWORD next = (v9x_vi_cp_part_current + 1ul) % V9X_VI_CP_VERTEX_PARTS;

        if (!v9x_vi_cp_part_free(next)) {
            return 0;
        }
        v9x_vi_cp_parts_closing |= 1ul << v9x_vi_cp_part_current;
        v9x_vi_cp_part_current = next;
        ++v9x_vi_cp_epoch;
        /* A quarter written on an earlier lap: the next batch syncs the
         * shader caches (v9x_vi_cp_sync). */
        v9x_vi_cp_sync = 1;
    }
    v9x_vi_cp_vertex_at = at;
    *linear = v9x_vi_cp_window(V9X_VI_CP_WINDOW_VERTICES + v9x_vi_cp_vertex_at);
    *gpu_low = v9x_vi_cp_window_low + V9X_VI_CP_WINDOW_VERTICES +
               v9x_vi_cp_vertex_at;
    v9x_vi_cp_vertex_at += rounded;
    return 1;
}

/*
 * The arena's epoch: what was copied into it under one value may be
 * read again by later batches while the value is unchanged. Not
 * after: a quarter waits, before it is written again, only for the
 * fence of the first batch submitted after it was left, which a later
 * batch reading an old copy there would outlive.
 */
DWORD v9x_vi_cp_vertex_epoch(void)
{
    return v9x_vi_cp_epoch;
}

/*
 * The shadow for a stream about to be built for v9x_vi_cp_submit_open:
 * its SET packets that would change nothing are left out. A stream built
 * against it that never reached the ring (refused after it was built) may
 * have taught it values the GPU never got, so it is forgotten first.
 */
struct v9x_vi_pm4_shadow *v9x_vi_cp_shadow_attach(void)
{
    if (v9x_vi_cp_shadow_attached || v9x_vi_cp_shadow.epoch == 0ul) {
        v9x_vi_pm4_shadow_forget(&v9x_vi_cp_shadow);
    }
    v9x_vi_cp_shadow_attached = 1;
    return &v9x_vi_cp_shadow;
}

/* The heap's and the window's GPU address, from the SDMA engine's
 * validation (eng_vi.c), which reads MC_VM_FB_LOCATION: located before any
 * batch is mapped, which Cedar's first draw needed (docs\decisions\
 * 2026-10-27-cedar-d3d-hal-first-light.md). */
int v9x_vi_cp_addresses(DWORD *high, DWORD *heap_low)
{
    if (v9x_vi_cp_soc15()) {
        if (!v9x_vi_cp_mapped() ||
            !v9x_soc15_cp_addresses(&v9x_vi_cp_high, &v9x_vi_cp_window_low,
                                    &v9x_vi_cp_heap_low)) {
            return 0;
        }
        *high = v9x_vi_cp_high;
        *heap_low = v9x_vi_cp_heap_low;
        return 1;
    }
    if (!v9x_vi_cp_mapped() ||
        !v9x_vi_window_address(&v9x_vi_cp_high, &v9x_vi_cp_window_low) ||
        !v9x_vi_heap_address(&v9x_vi_cp_high, &v9x_vi_cp_heap_low)) {
        return 0;
    }
    *high = v9x_vi_cp_high;
    *heap_low = v9x_vi_cp_heap_low;
    return 1;
}

DWORD v9x_vi_cp_shader_low(DWORD which)
{
    return v9x_vi_cp_window_low + v9x_vi_cp_shaders_at() +
           which * V9X_VI_CP_SHADER_BYTES;
}

DWORD v9x_vi_cp_fence_low(void)
{
    return v9x_vi_cp_window_low + v9x_vi_cp_fence_at();
}

/*
 * The resident buffer pool's stamps (d3d_vbres.c): a draw that reads a
 * buffer is stamped with v9x_vi_cp_fence_next taken after its submission:
 * the fence that will close its group if it is open, one past it if the
 * group was closed already. Taken before, it could be passed while the
 * draw was still to run: the draw's own arena space may close the groups
 * before it (v9x_vi_cp_vertex_space).
 *
 * Completed: the newest fence passed, or, with nothing outstanding, the
 * last one assigned. Starts: changes whenever the sequence begins again.
 */
DWORD v9x_vi_cp_completed(void)
{
    if (v9x_vi_cp_state != V9X_VI_CP_RUNNING || !v9x_vi_cp_dirty ||
        !v9x_vi_cp_mapped()) {
        return v9x_vi_cp_sequence;
    }
    return v9x_vi_cp_fence_dword();
}

DWORD v9x_vi_cp_starts_count(void)
{
    return v9x_vi_cp_starts;
}

/*
 * Waits until the GPU has passed stamp: the open group closed first, since
 * the stamp may be its fence. A stamp past every fence assigned (taken
 * after its draw's group was already closed, which over-covers it) waits
 * for the last one assigned, which covers everything submitted; waiting
 * for one never written would time out and give the CP up. Zero when the
 * wait gave the CP up.
 */
int v9x_vi_cp_wait_stamp(DWORD stamp)
{
    if (v9x_vi_cp_fence_passed(stamp)) {
        return 1;
    }
    if (!v9x_vi_cp_close()) {
        return 0;
    }
    if ((long)(stamp - v9x_vi_cp_sequence) > 0l) {
        stamp = v9x_vi_cp_sequence;
    }
    return v9x_vi_cp_wait_fence(stamp);
}

/* The sequence the next batch's fence carries; never the 0xFFFFFFFF the
 * fence starts at. */
DWORD v9x_vi_cp_fence_next(void)
{
    DWORD next = v9x_vi_cp_sequence + 1ul;

    return next == 0xfffffffful ? 1ul : next;
}
