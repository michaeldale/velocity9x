/*
 * V9XHSWMM.EXE: Haswell (Gen7.5) read-only MMIO and GTT snapshot.
 *
 * Phase 2 of docs\plans\intel-haswell-bringup.md. Reads GTTMMADR from the
 * IGD's config space, loads HSWMM.VXD, and asks it for a fixed list of
 * register offsets (each read twice) and the head of the GTT. Writes
 * C:\V9XDIAG\V9XHSWMM.INI:
 *
 *   [Report]  build, status, base, valid GTT entries in the whole table;
 *   [Mmio]    every offset read, as R<offset>=first[,second if it moved],
 *             with Name.<offset> where the PRM gives the register a name;
 *   [Gtt]     the head of the table decoded with v9x_intel_hsw_decode_pte:
 *             the first entries raw, the run of valid entries from 0 and
 *             whether it maps contiguous stolen memory from BDSM.
 *
 * Without arguments nothing on the device is written; see
 * tools\diag\hsw_mmio_probe.asm for the windows the VxD accepts. The only
 * config access here is mechanism #1 reads, as in V9XHSW.EXE.
 *
 * /forcewake is Phase A of docs\plans\intel-haswell-direct3d.md: the VxD
 * requests forcewake, takes the second snapshot while it is held, and
 * releases it (two writes to A188h; the sequence is in the VxD's header).
 * Each R<offset> is then asleep[,awake if it moved], and [Forcewake] records
 * the handshake.
 *
 * Names are the ShortNames of HSW PRM Vol 2c where its register list gives
 * an address. A name marked "(i915)" is not in the public PRM's register
 * list - the PRM refers to it only by name - and the address comes from the
 * Linux i915 driver; treat its reading accordingly.
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stddef.h>

#include "velocity9x/diagpaths.h"
#include "velocity9x/intel_hsw.h"
#include "velocity9x/intel_hsw_3d.h"
#include "velocity9x/intel_hsw_display.h"
#include "velocity9x/intel_hsw_eu.h"
#include "velocity9x/intel_hsw_ps11.h"
#include "velocity9x/ps11.h"

#ifndef V9X_BUILD_ID
#define V9X_BUILD_ID "local"
#endif

#define V9X_HSWMM_PATH       V9X_DIAG_PATH("V9XHSWMM.INI")
#define V9X_HSWMM_VXD        "\\\\.\\HSWMM.VXD"
#define V9X_HSWMM_MAGIC      0x4d4d5348ul
#define V9X_HSWMM_CAPTURE    1u
#define V9X_HSWMM_OFFSET_MAX 256u
#define V9X_HSWMM_GTT_COPY   4096u
#define V9X_HSWMM_HEADER     16u
#define V9X_HSWMM_FORCEWAKE  0x00000001ul
#define V9X_HSWMM_GTT_RAW    16u
#define V9X_PCI_ADDRESS      ((WORD)0x0cf8u)
#define V9X_PCI_DATA         ((WORD)0x0cfcu)
#define V9X_IGD_CONFIG       0x80001000ul

/* Status bits, as hsw_mmio_probe.asm defines them. */
#define V9X_HSWMM_ST_IGD_INTEL       0x00000001ul
#define V9X_HSWMM_ST_BASE_INVALID    0x00000002ul
#define V9X_HSWMM_ST_MMIO_MAPPED     0x00000004ul
#define V9X_HSWMM_ST_GTT_MAPPED      0x00000008ul
#define V9X_HSWMM_ST_OFFSETS_REFUSED 0x00000010ul
#define V9X_HSWMM_ST_SNAPSHOT_TAKEN  0x00000020ul
#define V9X_HSWMM_ST_GTT_READ        0x00000040ul
#define V9X_HSWMM_ST_FW_ALREADY_HELD 0x00000100ul
#define V9X_HSWMM_ST_FW_REQUESTED    0x00000200ul
#define V9X_HSWMM_ST_FW_ACKED        0x00000400ul
#define V9X_HSWMM_ST_FW_ACK_TIMEOUT  0x00000800ul
#define V9X_HSWMM_ST_FW_RELEASED     0x00001000ul
#define V9X_HSWMM_ST_FW_RELEASE_TIMEOUT 0x00002000ul

static DWORD v9x_inpd(WORD port);
#pragma aux v9x_inpd = "in eax,dx" parm [dx] value [eax] modify exact [eax]
static void v9x_outpd(WORD port, DWORD value);
#pragma aux v9x_outpd = "out dx,eax" parm [dx] [eax] modify exact []

struct v9x_hswmm_register {
    DWORD offset;
    const char *name;
};

/*
 * Whole blocks where the question is "what is there": the render command
 * streamer's first 256 bytes (ring, ACTHD, error and mode registers), and
 * the four blitter ring registers. Single registers elsewhere.
 */
static const struct v9x_hswmm_register v9x_named[] = {
    { 0x02030ul, "RCS_RING_BUFFER_TAIL" },
    { 0x02034ul, "RCS_RING_BUFFER_HEAD" },
    { 0x02038ul, "RCS_RING_BUFFER_START" },
    { 0x0203cul, "RCS_RING_BUFFER_CTL" },
    { 0x02074ul, "ACTHD (i915; intel_gma.h: gen4+)" },
    { 0x020b0ul, "EIR (i915)" },
    { 0x020b4ul, "EMR (i915)" },
    { 0x020b8ul, "ESR (i915)" },
    { 0x22030ul, "BCS_RING_BUFFER_TAIL" },
    { 0x22034ul, "BCS_RING_BUFFER_HEAD" },
    { 0x22038ul, "BCS_RING_BUFFER_START" },
    { 0x2203cul, "BCS_RING_BUFFER_CTL" },
    { 0x0a090ul, "RC_CONTROL (i915)" },
    { 0x0a094ul, "RC_STATE (i915)" },
    { 0x0a188ul, "MULTIFORCEWAKE (named in Vol 12)" },
    { 0x130040ul, "LCPLL_CTL" },
    { 0x130044ul, "forcewake acknowledge (Vol 12)" },
    { 0x41000ul, "VGA_CONTROL" },
    { 0x44050ul, "DE_RRMR" },
    { 0x45400ul, "PWR_WELL_CTL1" },
    { 0x45404ul, "PWR_WELL_CTL2" },
    { 0x45408ul, "PWR_WELL_CTL3 (i915)" },
    { 0x4540cul, "PWR_WELL_CTL4 (i915)" },
    { 0x4a480ul, "GAMMA_MODE_A (i915)" },
    { 0x60000ul, "PIPE_HTOTAL_A" },
    { 0x60004ul, "PIPE_HBLANK_A" },
    { 0x60008ul, "PIPE_HSYNC_A" },
    { 0x6000cul, "PIPE_VTOTAL_A" },
    { 0x6001cul, "PIPE_SRCSZ_A" },
    { 0x60400ul, "TRANS_DDI_FUNC_CTL_A (i915)" },
    { 0x68070ul, "PF_WIN_POS_A (i915)" },
    { 0x68074ul, "PF_WIN_SZ_A (i915)" },
    { 0x68080ul, "PF_CTL_A (i915)" },
    { 0x70008ul, "PIPE_CONF_A" },
    { 0x70030ul, "PIPE_MISC_A (i915)" },
    { 0x70180ul, "PRI_CTL_A" },
    { 0x70188ul, "PRI_STRIDE_A" },
    { 0x7019cul, "PRI_SURF_A" },
    { 0x701a4ul, "PRI_OFFSET_A" },
    { 0x701acul, "PRI_SURFLIVE_A" },
    { 0xe0000ul, "TRANS_HTOTAL_A" },
    { 0xe0004ul, "TRANS_HBLANK_A" },
    { 0xe0008ul, "TRANS_HSYNC_A" },
    { 0xe000cul, "TRANS_VTOTAL_A" },
    { 0xe1100ul, "DAC_CTL" }
};

#define V9X_RCS_BLOCK_BASE  0x02000ul
#define V9X_RCS_BLOCK_BYTES 0x100ul

/* Pipe A's colour table (i915 LGC_PALETTE), one entry in four: 256 dwords
 * of 00RRGGBB, which a high-colour desktop goes through too. Whether the
 * BIOS puts it back after a 256-colour mode is GitHub issue 99. */
#define V9X_PALETTE_BASE    0x4a000ul
#define V9X_PALETTE_BYTES   0x400ul
#define V9X_PALETTE_STEP    0x10ul

struct v9x_hswmm_request {
    DWORD base;
    DWORD flags;
    DWORD count;
    DWORD offsets[V9X_HSWMM_OFFSET_MAX];
};

struct v9x_hswmm_result {
    DWORD magic;
    DWORD status;
    DWORD igd_id;
    DWORD base;
    DWORD accepted;
    DWORD gtt_valid;
    DWORD cf8;
    DWORD refused_offset;
    DWORD flags;
    DWORD fw_ack_before;
    DWORD fw_polls_to_ack;
    DWORD fw_ack_awake;
    DWORD fw_request_awake;
    DWORD fw_polls_to_release;
    DWORD fw_ack_after;
    DWORD reserved;
    DWORD offsets[V9X_HSWMM_OFFSET_MAX];
    DWORD first[V9X_HSWMM_OFFSET_MAX];
    DWORD second[V9X_HSWMM_OFFSET_MAX];
    DWORD gtt[V9X_HSWMM_GTT_COPY];
};

/* The header must be the VxD's HSW_HEADER_DWORDS long. */
typedef char v9x_hswmm_header_matches[
    offsetof(struct v9x_hswmm_result, offsets) ==
    sizeof(DWORD) * V9X_HSWMM_HEADER ? 1 : -1];

static struct v9x_hswmm_request v9x_request;
static struct v9x_hswmm_result v9x_result;

/*
 * Phase B1 (/bcs): docs\plans\intel-haswell-direct3d.md. The ring, status
 * page and scratch at aperture offset 1800000h; the VxD runs the stages and
 * this side builds the commands (hsw_3d.c, host-tested) and judges the
 * scratch. Layouts match hsw_mmio_probe.asm's HSW_BCS_* definitions.
 *
 * Not 1F00000h, the first placement: the top megabyte of stolen memory
 * would not take a CPU write through the aperture (run 1, stage 2;
 * docs\decisions\2026-10-17-haswell-phase-b1-bcs-ring.md).
 */
#define V9X_BCS_DIOC         2u
#define V9X_BCS_MAGIC        0x43425348ul
#define V9X_BCS_OFFSET       0x01800000ul
#define V9X_BCS_STATUS       (V9X_BCS_OFFSET + 0x1000ul)
#define V9X_BCS_SCRATCH      (V9X_BCS_OFFSET + 0x2000ul)
#define V9X_BCS_SCRATCH_DW   0x4000ul
#define V9X_BCS_GUARD        0xa5a5a5a5ul
#define V9X_BCS_COLOR        0x11223344ul
#define V9X_BCS_PITCH_FIELD  256u
#define V9X_BCS_FILL         16u /* 16x16 pixels */
#define V9X_BCS_PAGES        18u

struct v9x_bcs_request {
    DWORD base;
    DWORD aperture;
    DWORD bdsm;
    DWORD offset;
    DWORD n1;
    DWORD n2;
    DWORD cmd1[8];
    DWORD cmd2[16];
};

struct v9x_bcs_result {
    DWORD magic;
    DWORD status;
    DWORD stage;
    DWORD ack_before;
    DWORD polls_ack;
    DWORD ack_after;
    DWORD polls_release;
    DWORD ctl_before;
    DWORD start_rb;
    DWORD ctl_rb;
    DWORD head_rb;
    DWORD tail_rb;
    DWORD polls1;
    DWORD head1;
    DWORD status0;
    DWORD polls2;
    DWORD head2;
    DWORD status1;
    DWORD acthd;
    DWORD eir;
    DWORD ctl_after;
    DWORD start_after;
    DWORD head_after;
    DWORD tail_after;
    DWORD cpu_readback;
    DWORD bad_pte;
    DWORD ptes[V9X_BCS_PAGES];
    DWORD reserved[64 - 26 - V9X_BCS_PAGES];
    DWORD scratch[V9X_BCS_SCRATCH_DW];
};

typedef char v9x_bcs_header_matches[
    offsetof(struct v9x_bcs_result, scratch) == 64u * sizeof(DWORD) &&
    offsetof(struct v9x_bcs_result, ptes) == 104u &&
    sizeof(struct v9x_bcs_request) == 120u ? 1 : -1];

static struct v9x_bcs_request v9x_bcs_in;
static struct v9x_bcs_result v9x_bcs_out;

static DWORD v9x_config_read(DWORD offset);
static void v9x_hex(char *text, DWORD value, int digits);
static void v9x_add(DWORD offset);

/*
 * The driver's live engine reserve: the BCS ring's START when that ring is
 * on, which the mini-VDD set to the reserve, else 0. One read-only capture
 * of the two ring registers. Since 2026-10-20 the reserve's place is decided
 * per boot (docs\plans\intel-haswell-heap-beyond-16-mib.md), so a probe
 * that writes stolen memory asks first rather than assume 1800000h.
 */
static DWORD v9x_live_reserve(void)
{
    HANDLE device;
    DWORD returned;
    DWORD index;
    DWORD start = 0ul;
    DWORD ctl = 0ul;
    BOOL ok;

    v9x_request.base = v9x_config_read(0x10ul) & V9X_INTEL_HSW_GTTMMADR_MASK;
    v9x_request.flags = 0ul;
    v9x_request.count = 0ul;
    v9x_add(V9X_INTEL_HSW_BCS_START);
    v9x_add(V9X_INTEL_HSW_BCS_CTL);
    device = CreateFileA(V9X_HSWMM_VXD, 0, 0, 0, CREATE_NEW,
                         FILE_FLAG_DELETE_ON_CLOSE, 0);
    if (device == INVALID_HANDLE_VALUE) {
        return 0ul;
    }
    ok = DeviceIoControl(device, V9X_HSWMM_CAPTURE, &v9x_request,
                         sizeof(v9x_request), &v9x_result,
                         sizeof(v9x_result), &returned, 0);
    CloseHandle(device);
    if (!ok || returned != sizeof(v9x_result) ||
        v9x_result.magic != V9X_HSWMM_MAGIC ||
        (v9x_result.status & V9X_HSWMM_ST_SNAPSHOT_TAKEN) == 0ul) {
        return 0ul;
    }
    for (index = 0ul; index < v9x_result.accepted; ++index) {
        if (v9x_result.offsets[index] == V9X_INTEL_HSW_BCS_START) {
            start = v9x_result.first[index];
        } else if (v9x_result.offsets[index] == V9X_INTEL_HSW_BCS_CTL) {
            ctl = v9x_result.first[index];
        }
    }
    if ((ctl & V9X_INTEL_HSW_CTL_ENABLE) == 0ul) {
        return 0ul;
    }
    return start & 0xfffff000ul;
}

/* Does the scratch hold exactly the 16x16 fill at this byte stride, with
 * every other dword still the guard? */
static int v9x_bcs_stride_matches(DWORD stride)
{
    DWORD index;
    DWORD row;
    DWORD column;
    DWORD expected;

    for (index = 0ul; index < V9X_BCS_SCRATCH_DW; ++index) {
        row = (index * 4ul) / stride;
        column = ((index * 4ul) % stride) / 4ul;
        expected = (row < V9X_BCS_FILL && column < V9X_BCS_FILL) ?
                   V9X_BCS_COLOR : V9X_BCS_GUARD;
        if (v9x_bcs_out.scratch[index] != expected) {
            return 0;
        }
    }
    return 1;
}

static void v9x_bcs_key(const char *key, DWORD value)
{
    char text[12];

    v9x_hex(text, value, 8);
    WritePrivateProfileStringA("Bcs", key, text, V9X_HSWMM_PATH);
}

static void v9x_bcs_publish(void)
{
    char key[16];
    DWORD index;
    DWORD filled;
    DWORD guards;
    const char *verdict;

    v9x_bcs_key("Status", v9x_bcs_out.status);
    v9x_bcs_key("Stage", v9x_bcs_out.stage);
    v9x_bcs_key("BadPte", v9x_bcs_out.bad_pte);
    v9x_bcs_key("CpuReadback", v9x_bcs_out.cpu_readback);
    v9x_bcs_key("AckBefore", v9x_bcs_out.ack_before);
    v9x_bcs_key("PollsToAck", v9x_bcs_out.polls_ack);
    v9x_bcs_key("CtlBefore", v9x_bcs_out.ctl_before);
    v9x_bcs_key("StartReadback", v9x_bcs_out.start_rb);
    v9x_bcs_key("CtlReadback", v9x_bcs_out.ctl_rb);
    v9x_bcs_key("HeadReadback", v9x_bcs_out.head_rb);
    v9x_bcs_key("TailReadback", v9x_bcs_out.tail_rb);
    v9x_bcs_key("Polls1", v9x_bcs_out.polls1);
    v9x_bcs_key("Head1", v9x_bcs_out.head1);
    v9x_bcs_key("Status0", v9x_bcs_out.status0);
    v9x_bcs_key("Polls2", v9x_bcs_out.polls2);
    v9x_bcs_key("Head2", v9x_bcs_out.head2);
    v9x_bcs_key("Status1", v9x_bcs_out.status1);
    v9x_bcs_key("Acthd", v9x_bcs_out.acthd);
    v9x_bcs_key("Eir", v9x_bcs_out.eir);
    v9x_bcs_key("CtlAfter", v9x_bcs_out.ctl_after);
    v9x_bcs_key("StartAfter", v9x_bcs_out.start_after);
    v9x_bcs_key("HeadAfter", v9x_bcs_out.head_after);
    v9x_bcs_key("TailAfter", v9x_bcs_out.tail_after);
    v9x_bcs_key("PollsToRelease", v9x_bcs_out.polls_release);
    v9x_bcs_key("AckAfter", v9x_bcs_out.ack_after);
    for (index = 0ul; index < V9X_BCS_PAGES; ++index) {
        lstrcpyA(key, "Pte");
        v9x_hex(key + 3, index, 2);
        v9x_bcs_key(key, v9x_bcs_out.ptes[index]);
    }

    filled = 0ul;
    guards = 0ul;
    for (index = 0ul; index < V9X_BCS_SCRATCH_DW; ++index) {
        if (v9x_bcs_out.scratch[index] == V9X_BCS_COLOR) {
            ++filled;
        } else if (v9x_bcs_out.scratch[index] == V9X_BCS_GUARD) {
            ++guards;
        }
    }
    v9x_bcs_key("ScratchColourDwords", filled);
    v9x_bcs_key("ScratchGuardDwords", guards);
    v9x_bcs_key("ScratchOtherDwords", V9X_BCS_SCRATCH_DW - filled - guards);
    for (index = 0ul; index < 8ul; ++index) {
        lstrcpyA(key, "Scratch");
        v9x_hex(key + 7, index, 2);
        v9x_bcs_key(key, v9x_bcs_out.scratch[index]);
    }

    if (v9x_bcs_stride_matches((DWORD)V9X_BCS_PITCH_FIELD)) {
        verdict = "bytes";
    } else if (v9x_bcs_stride_matches((DWORD)V9X_BCS_PITCH_FIELD * 4ul)) {
        verdict = "dwords";
    } else if (filled == 0ul) {
        verdict = "no-fill";
    } else {
        verdict = "neither";
    }
    WritePrivateProfileStringA("Bcs", "PitchUnit", verdict, V9X_HSWMM_PATH);
}

/* Build both command streams with the host-tested builders and check
 * them; returns 0 if either fails, which stops the run before the VxD. */
static int v9x_bcs_build(void)
{
    struct v9x_hsw_batch batch;
    struct v9x_hsw_check check;
    DWORD probe[28];
    DWORD index;

    v9x_intel_hsw_batch_init(&batch, (v9x_u32 *)v9x_bcs_in.cmd1, 8ul);
    if (v9x_intel_hsw_mi_store_data_imm(&batch, V9X_BCS_STATUS,
                                        0xc0de0001ul) != V9X_STATUS_OK) {
        return 0;
    }
    v9x_bcs_in.n1 = batch.used;

    v9x_intel_hsw_batch_init(&batch, (v9x_u32 *)v9x_bcs_in.cmd2, 16ul);
    if (v9x_intel_hsw_xy_color_blt(&batch, 4u, V9X_BCS_PITCH_FIELD, 0u, 0u,
                                   V9X_BCS_FILL, V9X_BCS_FILL,
                                   V9X_BCS_SCRATCH, V9X_BCS_COLOR) !=
            V9X_STATUS_OK ||
        v9x_intel_hsw_mi_store_data_imm(&batch, V9X_BCS_STATUS + 4ul,
                                        0xc0de0002ul) != V9X_STATUS_OK) {
        return 0;
    }
    while ((batch.used & 1ul) != 0ul) {
        v9x_intel_hsw_mi_noop(&batch);
    }
    v9x_bcs_in.n2 = batch.used;
    if (batch.overflow != 0u) {
        return 0;
    }

    /* The checker sees both streams as one batch with an end appended. */
    for (index = 0ul; index < v9x_bcs_in.n1; ++index) {
        probe[index] = v9x_bcs_in.cmd1[index];
    }
    for (index = 0ul; index < v9x_bcs_in.n2; ++index) {
        probe[v9x_bcs_in.n1 + index] = v9x_bcs_in.cmd2[index];
    }
    v9x_intel_hsw_batch_init(&batch, (v9x_u32 *)probe, 28ul);
    batch.used = v9x_bcs_in.n1 + v9x_bcs_in.n2;
    v9x_intel_hsw_mi_batch_buffer_end(&batch);
    v9x_intel_hsw_mi_noop(&batch);
    return v9x_intel_hsw_3d_check((v9x_u32 *)probe, batch.used, &check) ==
           V9X_STATUS_OK;
}

static void v9x_bcs_run(void)
{
    HANDLE device;
    DWORD returned;
    BOOL ok;

    WritePrivateProfileStringA("Bcs", 0, 0, V9X_HSWMM_PATH);
    /* B1 needs the blitter ring off, and its stage 2 writes before the
     * VxD looks: with the driver's ring on, 1800000h is the driver's heap
     * or reserve. */
    if (v9x_live_reserve() != 0ul) {
        WritePrivateProfileStringA("Bcs", "Result", "ENGINE-OPEN",
                                   V9X_HSWMM_PATH);
        return;
    }
    v9x_bcs_in.base = v9x_config_read(0x10ul) & V9X_INTEL_HSW_GTTMMADR_MASK;
    v9x_bcs_in.aperture = v9x_config_read(0x18ul) & 0xfffffff0ul;
    v9x_bcs_in.bdsm = v9x_config_read(V9X_INTEL_HSW_CFG_BDSM);
    v9x_bcs_in.offset = V9X_BCS_OFFSET;
    v9x_bcs_key("Aperture", v9x_bcs_in.aperture);
    v9x_bcs_key("Offset", v9x_bcs_in.offset);
    if (!v9x_bcs_build()) {
        WritePrivateProfileStringA("Bcs", "Result", "COMMANDS-REFUSED",
                                   V9X_HSWMM_PATH);
        return;
    }
    v9x_bcs_key("Commands1", v9x_bcs_in.n1);
    v9x_bcs_key("Commands2", v9x_bcs_in.n2);

    device = CreateFileA(V9X_HSWMM_VXD, 0, 0, 0, CREATE_NEW,
                         FILE_FLAG_DELETE_ON_CLOSE, 0);
    if (device == INVALID_HANDLE_VALUE) {
        WritePrivateProfileStringA("Bcs", "Result", "VXD-LOAD-FAILED",
                                   V9X_HSWMM_PATH);
        return;
    }
    ok = DeviceIoControl(device, V9X_BCS_DIOC, &v9x_bcs_in,
                         sizeof(v9x_bcs_in), &v9x_bcs_out,
                         sizeof(v9x_bcs_out), &returned, 0);
    CloseHandle(device);
    if (!ok || returned != sizeof(v9x_bcs_out) ||
        v9x_bcs_out.magic != V9X_BCS_MAGIC) {
        WritePrivateProfileStringA("Bcs", "Result", "DIOC-FAILED",
                                   V9X_HSWMM_PATH);
        return;
    }
    v9x_bcs_publish();
    WritePrivateProfileStringA("Bcs", "Result", "COMPLETE", V9X_HSWMM_PATH);
}

/*
 * Phase F3 (/flip:N, N the desktop's bytes per pixel):
 * docs\plans\intel-haswell-direct3d.md. Three DIOC 4 calls:
 *   1. read the plane;
 *   2. move it to row 383 of the desktop, which is not page-aligned, as a
 *      DSPASURF page and a DSPAOFFSET x from v9x_intel_hsw_plane_split;
 *      hold V9X_FLIP_HOLD_MS for the eye or the capture;
 *   3. write back the DSPASURF and DSPAOFFSET read in 1.
 * Layouts match hsw_mmio_probe.asm's HSW_FLIP_* definitions.
 */
#define V9X_FLIP_DIOC        4u
#define V9X_FLIP_MAGIC       0x4c465348ul
#define V9X_FLIP_WRITE       0x00000001ul
/* /flipasync:N: the same move with DSPACNTR's DISP_ASYNC_FLIP set around
 * it (hsw_mmio_probe.asm, HSW_FLIP_FLAG_ASYNC). */
#define V9X_FLIP_ASYNC       0x00000002ul
#define V9X_FLIP_ROW         383ul
#define V9X_FLIP_HOLD_MS     5000ul
#define V9X_FLIP_ST_WRITTEN  0x00000008ul
#define V9X_FLIP_ST_LATCHED  0x00000010ul
#define V9X_FLIP_ST_LIVE     0x00000004ul

static struct v9x_flip_in {
    DWORD base;
    DWORD flags;
    DWORD surf;
    DWORD offset;
} v9x_flip_in;

static struct v9x_flip_result {
    DWORD magic;
    DWORD status;
    DWORD pipeconf;
    DWORD dspcntr;
    DWORD stride;
    DWORD surf_before;
    DWORD offset_before;
    DWORD live_before;
    DWORD vtotal;
    DWORD dsl_write;
    DWORD polls;
    DWORD dsl_before_latch;
    DWORD dsl_latch;
    DWORD surf_after;
    DWORD offset_after;
    DWORD live_after;
    DWORD dsl_min;
    DWORD dsl_max;
    DWORD wraps;
    DWORD flags;
    DWORD cntr_async;
    DWORD arm_wraps;
    DWORD cntr_restored;
    DWORD reserved;
} v9x_flip_out;

static void v9x_key(const char *section, const char *key, DWORD value);

/* One DIOC 4 call, published under section `section`; 1 when it ran. */
static int v9x_flip_call(const char *section, DWORD flags, DWORD surf,
                         DWORD offset)
{
    HANDLE device;
    DWORD returned = 0ul;
    BOOL ok;

    WritePrivateProfileStringA(section, 0, 0, V9X_HSWMM_PATH);
    v9x_flip_in.base = v9x_config_read(0x10ul) & V9X_INTEL_HSW_GTTMMADR_MASK;
    v9x_flip_in.flags = flags;
    v9x_flip_in.surf = surf;
    v9x_flip_in.offset = offset;
    device = CreateFileA(V9X_HSWMM_VXD, 0, 0, 0, CREATE_NEW,
                         FILE_FLAG_DELETE_ON_CLOSE, 0);
    if (device == INVALID_HANDLE_VALUE) {
        WritePrivateProfileStringA(section, "Result", "VXD-LOAD-FAILED",
                                   V9X_HSWMM_PATH);
        return 0;
    }
    ok = DeviceIoControl(device, V9X_FLIP_DIOC, &v9x_flip_in,
                         sizeof(v9x_flip_in), &v9x_flip_out,
                         sizeof(v9x_flip_out), &returned, 0);
    CloseHandle(device);
    if (!ok || returned != sizeof(v9x_flip_out) ||
        v9x_flip_out.magic != V9X_FLIP_MAGIC) {
        WritePrivateProfileStringA(section, "Result", "DIOC-FAILED",
                                   V9X_HSWMM_PATH);
        return 0;
    }
    v9x_key(section, "Status", v9x_flip_out.status);
    v9x_key(section, "PipeAConf", v9x_flip_out.pipeconf);
    v9x_key(section, "DspACntr", v9x_flip_out.dspcntr);
    v9x_key(section, "DspAStride", v9x_flip_out.stride);
    v9x_key(section, "DspASurfBefore", v9x_flip_out.surf_before);
    v9x_key(section, "DspAOffsetBefore", v9x_flip_out.offset_before);
    v9x_key(section, "DspASurfLiveBefore", v9x_flip_out.live_before);
    v9x_key(section, "TransVtotalA", v9x_flip_out.vtotal);
    if ((flags & V9X_FLIP_WRITE) != 0ul) {
        v9x_key(section, "SurfWritten", surf);
        v9x_key(section, "OffsetWritten", offset);
        v9x_key(section, "LineAtWrite", v9x_flip_out.dsl_write);
        v9x_key(section, "Polls", v9x_flip_out.polls);
        v9x_key(section, "LineBeforeLatch", v9x_flip_out.dsl_before_latch);
        v9x_key(section, "LineAtLatch", v9x_flip_out.dsl_latch);
        v9x_key(section, "FramesBegun", v9x_flip_out.wraps);
        v9x_key(section, "LineMin", v9x_flip_out.dsl_min);
        v9x_key(section, "LineMax", v9x_flip_out.dsl_max);
        v9x_key(section, "DspASurfAfter", v9x_flip_out.surf_after);
        v9x_key(section, "DspAOffsetAfter", v9x_flip_out.offset_after);
        v9x_key(section, "DspASurfLiveAfter", v9x_flip_out.live_after);
        if ((flags & V9X_FLIP_ASYNC) != 0ul) {
            v9x_key(section, "DspACntrAsync", v9x_flip_out.cntr_async);
            v9x_key(section, "ArmFramesBegun", v9x_flip_out.arm_wraps);
            v9x_key(section, "DspACntrRestored", v9x_flip_out.cntr_restored);
        }
        WritePrivateProfileStringA(
            section, "LatchedInBlank",
            (v9x_flip_out.status & V9X_FLIP_ST_LATCHED) != 0ul &&
                    v9x_intel_hsw_in_vblank(v9x_flip_out.dsl_latch,
                                            v9x_flip_out.vtotal)
                ? "1" : "0",
            V9X_HSWMM_PATH);
    }
    WritePrivateProfileStringA(section, "Result", "COMPLETE", V9X_HSWMM_PATH);
    return 1;
}

static int v9x_flip_latched(void)
{
    return (v9x_flip_out.status & (V9X_FLIP_ST_WRITTEN | V9X_FLIP_ST_LATCHED)) ==
               (V9X_FLIP_ST_WRITTEN | V9X_FLIP_ST_LATCHED) &&
           v9x_flip_out.wraps <= 1ul;
}

static void v9x_flip_run(DWORD bytes_per_pixel, DWORD async)
{
    DWORD surf_before;
    DWORD offset_before;
    v9x_u32 surf = 0ul;
    v9x_u32 offset = 0ul;
    int moved;

    if (!v9x_flip_call("FlipRead", 0ul, 0ul, 0ul)) {
        return;
    }
    if ((v9x_flip_out.status & V9X_FLIP_ST_LIVE) == 0ul) {
        WritePrivateProfileStringA("FlipRead", "Verdict", "plane-not-live",
                                   V9X_HSWMM_PATH);
        return;
    }
    surf_before = v9x_flip_out.surf_before;
    offset_before = v9x_flip_out.offset_before;
    if (v9x_intel_hsw_plane_split(v9x_flip_out.stride * V9X_FLIP_ROW,
                                  bytes_per_pixel, &surf, &offset) !=
        V9X_STATUS_OK) {
        WritePrivateProfileStringA("FlipRead", "Verdict", "offset-refused",
                                   V9X_HSWMM_PATH);
        return;
    }
    v9x_key("FlipRead", "Row", V9X_FLIP_ROW);
    v9x_key("FlipRead", "TargetOffset", v9x_flip_out.stride * V9X_FLIP_ROW);

    if (!v9x_flip_call("Flip", V9X_FLIP_WRITE | async, surf, offset)) {
        return;
    }
    moved = v9x_flip_latched();
    WritePrivateProfileStringA(0, 0, 0, V9X_HSWMM_PATH);
    Sleep(V9X_FLIP_HOLD_MS);

    /* Back to what was read, whatever the flip did. */
    if (!v9x_flip_call("FlipRestore", V9X_FLIP_WRITE, surf_before,
                       offset_before)) {
        return;
    }
    WritePrivateProfileStringA("Flip", "Verdict",
                               moved && v9x_flip_latched()
                                   ? "both-latched" : "not-latched",
                               V9X_HSWMM_PATH);
}

/*
 * Phases C (/rcs) and D (/draw): docs\plans\intel-haswell-direct3d.md.
 * Layouts match hsw_mmio_probe.asm's HSW_RCS_* definitions. The region is
 * the probe region the heap plan keeps after the driver's live reserve
 * (docs\plans\intel-haswell-heap-beyond-16-mib.md), found from the BCS
 * ring's START; with that ring off it is 1820000h, after the fallback
 * reserve, where every run before 2026-10-20 put it.
 */
#define V9X_RCS_DIOC         3u
#define V9X_RCS_MAGIC        0x43525348ul
#define V9X_RCS_LEGACY       0x01820000ul
#define V9X_RCS_OFFSET       v9x_rcs_region

static DWORD v9x_rcs_region = V9X_RCS_LEGACY;
#define V9X_RCS_STATUS       (V9X_RCS_OFFSET + 0x1000ul)
#define V9X_RCS_IMAGE        (V9X_RCS_OFFSET + 0x2000ul)
#define V9X_RCS_STATE        (V9X_RCS_OFFSET + 0x4000ul)
#define V9X_RCS_STATE_BYTES  0x2000ul
#define V9X_RCS_RT0          (V9X_RCS_OFFSET + 0x6000ul)
#define V9X_RCS_RT1          (V9X_RCS_OFFSET + 0xa000ul)
#define V9X_RCS_BATCH_B      (V9X_RCS_IMAGE + 0x40ul)
#define V9X_RCS_BATCH_D1     (V9X_RCS_IMAGE + 0x400ul)
#define V9X_RCS_BATCH_D2     (V9X_RCS_IMAGE + 0xc00ul)
#define V9X_RCS_BATCH_BYTES  0x800ul
#define V9X_RCS_IMAGE_DW     4096ul
#define V9X_RCS_RING_DW      64ul
#define V9X_RCS_PAGES        15u
#define V9X_RCS_SEGS         4u
#define V9X_RCS_RT_SIDE      64u
#define V9X_RCS_RT_PITCH     256ul
#define V9X_RCS_RT_PIXELS    (V9X_RCS_RT_SIDE * V9X_RCS_RT_SIDE)
#define V9X_RCS_GUARD        0xa5a5a5a5ul
#define V9X_RCS_STORE_RING   0xc0de0011ul
#define V9X_RCS_STORE_BATCH  0xc0de0021ul
#define V9X_RCS_STORE_RETURN 0xc0de0022ul
#define V9X_RCS_BREADCRUMB   0xc0de0031ul
#define V9X_RCS_STORE_AFTER  0xc0de0032ul
#define V9X_RCS_D1_CRUMB     0xc0de0041ul
#define V9X_RCS_D1_AFTER     0xc0de0042ul
#define V9X_RCS_D2_CRUMB     0xc0de0051ul
#define V9X_RCS_D2_AFTER     0xc0de0052ul
#define V9X_RCS_ST_BORROWED  0x00000400ul
#define V9X_RCS_ST_REQUESTED 0x00008000ul

struct v9x_rcs_request {
    DWORD base;
    DWORD aperture;
    DWORD bdsm;
    DWORD offset;
    DWORD segments;
    DWORD seg_dwords[V9X_RCS_SEGS];
    DWORD seg_wait[V9X_RCS_SEGS];
    DWORD seg_value[V9X_RCS_SEGS];
    DWORD image_dwords;
    DWORD ring[V9X_RCS_RING_DW];
    DWORD image[V9X_RCS_IMAGE_DW];
};

struct v9x_rcs_result {
    DWORD magic;
    DWORD status;
    DWORD stage;
    DWORD ack_before;
    DWORD polls_ack;
    DWORD ack_after;
    DWORD polls_release;
    DWORD ctl_before;
    DWORD gfx_mode;
    DWORD mi_mode;
    DWORD instpm;
    DWORD start_rb;
    DWORD ctl_rb;
    DWORD head_rb;
    DWORD tail_rb;
    DWORD polls[V9X_RCS_SEGS];
    DWORD heads[V9X_RCS_SEGS];
    DWORD acthd;
    DWORD ipeir;
    DWORD ipehr;
    DWORD instdone;
    DWORD bbaddr;
    DWORD eir;
    DWORD ctl_after;
    DWORD start_after;
    DWORD head_after;
    DWORD tail_after;
    DWORD cpu_readback;
    DWORD bad_pte;
    DWORD ptes[V9X_RCS_PAGES];
    DWORD status_page[16];
    DWORD segs_done;
    DWORD reserved[96 - 67];
    DWORD rt[2][V9X_RCS_RT_PIXELS];
};

typedef char v9x_rcs_layout_matches[
    offsetof(struct v9x_rcs_request, ring) == 72u &&
    offsetof(struct v9x_rcs_request, image) == 328u &&
    offsetof(struct v9x_rcs_result, polls) == 60u &&
    offsetof(struct v9x_rcs_result, heads) == 76u &&
    offsetof(struct v9x_rcs_result, acthd) == 92u &&
    offsetof(struct v9x_rcs_result, ptes) == 140u &&
    offsetof(struct v9x_rcs_result, status_page) == 200u &&
    offsetof(struct v9x_rcs_result, segs_done) == 264u &&
    offsetof(struct v9x_rcs_result, rt) == 384u ? 1 : -1];

static struct v9x_rcs_request v9x_rcs_in;
static struct v9x_rcs_result v9x_rcs_out;
static const char *v9x_rcs_section = "Rcs";

static void v9x_key(const char *section, const char *key, DWORD value);

static void v9x_rcs_key(const char *key, DWORD value)
{
    v9x_key(v9x_rcs_section, key, value);
}

static void v9x_rcs_text(const char *key, const char *value)
{
    WritePrivateProfileStringA(v9x_rcs_section, key, value, V9X_HSWMM_PATH);
}

/* A ring segment passes the checker as a batch once an end is appended. */
static int v9x_rcs_check_segment(const DWORD *dw, DWORD count)
{
    DWORD probe[V9X_RCS_RING_DW + 2u];
    struct v9x_hsw_batch batch;
    struct v9x_hsw_check check;
    DWORD index;

    for (index = 0ul; index < count; ++index) {
        probe[index] = dw[index];
    }
    v9x_intel_hsw_batch_init(&batch, (v9x_u32 *)probe, V9X_RCS_RING_DW + 2u);
    batch.used = count;
    v9x_intel_hsw_mi_batch_buffer_end(&batch);
    v9x_intel_hsw_mi_noop(&batch);
    return v9x_intel_hsw_3d_check((v9x_u32 *)probe, batch.used, &check) ==
           V9X_STATUS_OK;
}

static v9x_u32 *v9x_rcs_image_at(DWORD graphics)
{
    return (v9x_u32 *)(v9x_rcs_in.image + (graphics - V9X_RCS_IMAGE) / 4ul);
}

/* One ring segment: a batch start (or nothing), then a store the VxD
 * waits for. */
static void v9x_rcs_segment(struct v9x_hsw_batch *ring, DWORD seg,
                            DWORD batch, DWORD wait, DWORD value)
{
    DWORD at;

    at = ring->used;
    if (batch != 0ul) {
        v9x_intel_hsw_mi_batch_buffer_start(ring, batch);
    }
    v9x_intel_hsw_mi_store_data_imm(ring, V9X_RCS_STATUS + wait, value);
    v9x_rcs_in.seg_dwords[seg] = ring->used - at;
    v9x_rcs_in.seg_wait[seg] = wait;
    v9x_rcs_in.seg_value[seg] = value;
}

/*
 * The draw triangle in quarter pixels, so the reference below stays in
 * integers: (8.25, 8.25), (55.75, 10.25), (10.25, 55.75); red, green,
 * blue. The vertex buffer carries the same values as floats.
 */
static const long v9x_tri_x[3] = { 33l, 223l, 41l };
static const long v9x_tri_y[3] = { 33l, 41l, 223l };
static const DWORD v9x_tri_vertices[18] = {
    0x41040000ul, 0x41040000ul, 0x3f800000ul, 0ul, 0ul, 0x3f800000ul,
    0x425f0000ul, 0x41240000ul, 0ul, 0x3f800000ul, 0ul, 0x3f800000ul,
    0x41240000ul, 0x425f0000ul, 0ul, 0ul, 0x3f800000ul, 0x3f800000ul
};
/* D1's colour: R 1.0, G 0.2, B 0.6, A 1.0, which is FFFF3399h. */
static const DWORD v9x_d1_rgba[4] = {
    0x3f800000ul, 0x3e4ccccdul, 0x3f19999aul, 0x3f800000ul
};
#define V9X_D1_PIXEL 0xffff3399ul

/*
 * The image: batch A (one store) at its base, the init batch at +40h,
 * the two draw batches at +400h and +C00h (draw only), the state at
 * +2000h (graphics V9X_RCS_STATE) with the kernels and vertices inside
 * it. The ring: a store; batch A then a store; the init batch then a
 * store; for /draw, each draw then a store. Each piece is built with the
 * host-tested builders and checked before the VxD sees it.
 */
static int v9x_shade_build(DWORD pair);
static int v9x_depth_build(void);
static int v9x_depth16_build(void);
static int v9x_ps11_build(DWORD run);
#define V9X_DEPTH_MODE      8
#define V9X_DEPTH16_MODE    9
#define V9X_PS11_MODE       10
#define V9X_PS11_RUNS       4

/* mode: 0 /rcs, 1 /draw, 2-7 /shade:0-5, 8 /depth, 9 /depth16, 10-13
 * /ps11:0-3. */
static int v9x_rcs_build(int draw)
{
    struct v9x_hsw_batch batch;
    struct v9x_hsw_check check;
    struct v9x_hsw_draw d;
    v9x_u32 rt[2];
    v9x_u32 used;
    DWORD at;
    DWORD seg;
    DWORD n;

    v9x_intel_hsw_batch_init(&batch, (v9x_u32 *)v9x_rcs_in.image, 16ul);
    if (v9x_intel_hsw_mi_store_data_imm(&batch, V9X_RCS_STATUS + 8ul,
                                        V9X_RCS_STORE_BATCH) !=
            V9X_STATUS_OK ||
        v9x_intel_hsw_mi_batch_buffer_end(&batch) != V9X_STATUS_OK ||
        v9x_intel_hsw_mi_noop(&batch) != V9X_STATUS_OK ||
        v9x_intel_hsw_3d_check((v9x_u32 *)v9x_rcs_in.image, batch.used,
                               &check) != V9X_STATUS_OK) {
        return 0;
    }

    v9x_intel_hsw_batch_init(&batch, v9x_rcs_image_at(V9X_RCS_BATCH_B),
                             (V9X_RCS_BATCH_D1 - V9X_RCS_BATCH_B) / 4ul);
    if (v9x_intel_hsw_init_workload(&batch, V9X_RCS_STATE,
                                    V9X_RCS_STATE_BYTES,
                                    V9X_RCS_STATUS + 16ul,
                                    V9X_RCS_BREADCRUMB) != V9X_STATUS_OK ||
        v9x_intel_hsw_3d_check(batch.dw, batch.used, &check) !=
            V9X_STATUS_OK) {
        return 0;
    }
    v9x_rcs_key("InitBatchDwords", batch.used);

    if (v9x_intel_hsw_init_state(v9x_rcs_image_at(V9X_RCS_STATE),
                                 V9X_RCS_STATE_BYTES / 4ul) !=
        V9X_STATUS_OK) {
        return 0;
    }

    if (draw == V9X_DEPTH_MODE && !v9x_depth_build()) {
        return 0;
    }
    if (draw == V9X_DEPTH16_MODE && !v9x_depth16_build()) {
        return 0;
    }
    if (draw >= 2 && draw < V9X_DEPTH_MODE &&
        !v9x_shade_build((DWORD)(draw - 2))) {
        return 0;
    }
    if (draw >= V9X_PS11_MODE &&
        !v9x_ps11_build((DWORD)(draw - V9X_PS11_MODE))) {
        return 0;
    }
    if (draw == 1) {
        rt[0] = V9X_RCS_RT0;
        rt[1] = V9X_RCS_RT1;
        if (v9x_intel_hsw_draw_state(v9x_rcs_image_at(V9X_RCS_STATE),
                                     V9X_RCS_STATE_BYTES / 4ul, rt,
                                     V9X_RCS_RT_SIDE, V9X_RCS_RT_SIDE,
                                     V9X_RCS_RT_PITCH,
                                     (const v9x_u32 *)v9x_tri_vertices) !=
                V9X_STATUS_OK ||
            v9x_intel_hsw_ps_kernel_constant(
                v9x_rcs_image_at(V9X_RCS_STATE + V9X_HSW_DRAW_KERNEL(0)),
                V9X_HSW_DRAW_KERNEL_BYTES / 4ul,
                (const v9x_u32 *)v9x_d1_rgba, &used) != V9X_STATUS_OK ||
            v9x_intel_hsw_ps_kernel_interpolated(
                v9x_rcs_image_at(V9X_RCS_STATE + V9X_HSW_DRAW_KERNEL(1)),
                V9X_HSW_DRAW_KERNEL_BYTES / 4ul, 4u, &used) !=
                V9X_STATUS_OK) {
            return 0;
        }
        for (n = 0ul; n < 2ul; ++n) {
            d.binding_table = V9X_HSW_DRAW_BINDING_TABLE(n);
            d.kernel = V9X_HSW_DRAW_KERNEL(n);
            d.vertices = V9X_RCS_STATE + V9X_HSW_DRAW_VERTICES;
            d.width = V9X_RCS_RT_SIDE;
            d.height = V9X_RCS_RT_SIDE;
            d.attributes = 1u;
            d.blend = 0ul;
            d.cc = 0ul;
            d.sampler = 0ul;
            d.depth_buffer = 0ul;
            d.depth_clear = 0ul;
            d.depth_test = 0ul;
            d.tl_vertices = 0u;
            d.vertex_count = 0ul;
            d.flat = 0u;
            d.depth_format = 0u;
            d.depth_pitch = 0ul;
            d.depth_only = 0u;
            d.scissor = 0u;
            d.tl_uv1 = 0u;
            d.indices = 0ul;
            d.index_count = 0ul;
            d.strip = 0u;
            d.cull = V9X_HSW_DRAW_CULL_NONE;
            d.alpha_test = 0u;
            v9x_intel_hsw_batch_init(
                &batch,
                v9x_rcs_image_at(n == 0ul ? V9X_RCS_BATCH_D1 :
                                            V9X_RCS_BATCH_D2),
                V9X_RCS_BATCH_BYTES / 4ul);
            if (v9x_intel_hsw_draw_workload(
                    &batch, V9X_RCS_STATE, V9X_RCS_STATE_BYTES, &d,
                    V9X_RCS_STATUS + (n == 0ul ? 32ul : 48ul),
                    n == 0ul ? V9X_RCS_D1_CRUMB : V9X_RCS_D2_CRUMB) !=
                    V9X_STATUS_OK ||
                v9x_intel_hsw_3d_check(batch.dw, batch.used, &check) !=
                    V9X_STATUS_OK) {
                return 0;
            }
            v9x_rcs_key(n == 0ul ? "Draw1BatchDwords" : "Draw2BatchDwords",
                        batch.used);
        }
    }
    v9x_rcs_in.image_dwords = V9X_RCS_IMAGE_DW;

    v9x_intel_hsw_batch_init(&batch, (v9x_u32 *)v9x_rcs_in.ring,
                             V9X_RCS_RING_DW);
    v9x_rcs_segment(&batch, 0ul, 0ul, 0ul, V9X_RCS_STORE_RING);
    v9x_rcs_segment(&batch, 1ul, V9X_RCS_IMAGE, 12ul, V9X_RCS_STORE_RETURN);
    v9x_rcs_segment(&batch, 2ul, V9X_RCS_BATCH_B, 24ul, V9X_RCS_STORE_AFTER);
    v9x_rcs_in.segments = 3ul;
    if (draw) {
        v9x_rcs_segment(&batch, 3ul, V9X_RCS_BATCH_D1, 40ul,
                        V9X_RCS_D1_AFTER);
        /* D2 rides in the same last segment: the VxD has four. The depth
         * run has one draw. */
        at = batch.used;
        if (draw != V9X_DEPTH_MODE) {
            v9x_intel_hsw_mi_batch_buffer_start(&batch, V9X_RCS_BATCH_D2);
            v9x_intel_hsw_mi_store_data_imm(&batch, V9X_RCS_STATUS + 56ul,
                                            V9X_RCS_D2_AFTER);
            v9x_rcs_in.seg_dwords[3] += batch.used - at;
            v9x_rcs_in.seg_wait[3] = 56ul;
            v9x_rcs_in.seg_value[3] = V9X_RCS_D2_AFTER;
        }
        v9x_rcs_in.segments = 4ul;
    }
    if (batch.overflow != 0u) {
        return 0;
    }
    at = 0ul;
    for (seg = 0ul; seg < v9x_rcs_in.segments; ++seg) {
        if ((v9x_rcs_in.seg_dwords[seg] & 1ul) != 0ul ||
            !v9x_rcs_check_segment(v9x_rcs_in.ring + at,
                                   v9x_rcs_in.seg_dwords[seg])) {
            return 0;
        }
        at += v9x_rcs_in.seg_dwords[seg];
    }
    return 1;
}

static char v9x_hex_digit(DWORD value)
{
    return "0123456789ABCDEF"[value & 15ul];
}

static long v9x_edge(DWORD a, DWORD b, long px, long py)
{
    return (v9x_tri_x[b] - v9x_tri_x[a]) * (py - v9x_tri_y[a]) -
           (v9x_tri_y[b] - v9x_tri_y[a]) * (px - v9x_tri_x[a]);
}

static long v9x_isqrt(long value)
{
    long root = 0l;

    while ((root + 1l) * (root + 1l) <= value) {
        ++root;
    }
    return root;
}

static DWORD v9x_channel(DWORD pixel, DWORD shift)
{
    return (pixel >> shift) & 0xfful;
}

/*
 * The reference: pixel centres (x + 0.5, y + 0.5), Pixel Location 0 of
 * 3DSTATE_MULTISAMPLE. A centre inside all three edges is covered; one
 * within 1/64 pixel of an edge is counted apart and not judged, so the
 * fill convention on edges is not what this measures. Colour by
 * barycentric weight, rounded to UNORM8.
 */
static void v9x_rcs_judge(DWORD target, int interpolated)
{
    const DWORD *pixels = v9x_rcs_out.rt[target];
    char prefix[8];
    char key[32];
    long area;
    long len[3];
    long e[3];
    long px;
    long py;
    DWORD x;
    DWORD y;
    DWORD i;
    DWORD got;
    DWORD want;
    DWORD inside = 0ul;
    DWORD outside = 0ul;
    DWORD edge = 0ul;
    DWORD coverage_bad = 0ul;
    DWORD inside_guard = 0ul;
    DWORD colour_bad = 0ul;
    DWORD max_error = 0ul;
    DWORD error;
    DWORD first_bad = 0xfffffffful;
    DWORD first_got = 0ul;
    int on_edge;
    int in;

    lstrcpyA(prefix, interpolated ? "D2" : "D1");
    area = v9x_edge(0ul, 1ul, v9x_tri_x[2], v9x_tri_y[2]);
    for (i = 0ul; i < 3ul; ++i) {
        DWORD j = (i + 1ul) % 3ul;
        long dx = v9x_tri_x[j] - v9x_tri_x[i];
        long dy = v9x_tri_y[j] - v9x_tri_y[i];

        len[i] = v9x_isqrt(dx * dx + dy * dy);
    }
    for (y = 0ul; y < V9X_RCS_RT_SIDE; ++y) {
        for (x = 0ul; x < V9X_RCS_RT_SIDE; ++x) {
            px = (long)x * 4l + 2l;
            py = (long)y * 4l + 2l;
            on_edge = 0;
            in = 1;
            for (i = 0ul; i < 3ul; ++i) {
                e[i] = v9x_edge(i, (i + 1ul) % 3ul, px, py);
                if ((e[i] < 0l ? -e[i] : e[i]) * 16l < len[i]) {
                    on_edge = 1;
                }
                if ((area > 0l && e[i] < 0l) || (area < 0l && e[i] > 0l)) {
                    in = 0;
                }
            }
            got = pixels[y * V9X_RCS_RT_SIDE + x];
            if (on_edge) {
                ++edge;
                continue;
            }
            if (!in) {
                ++outside;
                if (got != V9X_RCS_GUARD) {
                    ++coverage_bad;
                    if (first_bad == 0xfffffffful) {
                        first_bad = (y << 16) | x;
                        first_got = got;
                    }
                }
                continue;
            }
            ++inside;
            if (got == V9X_RCS_GUARD) {
                ++coverage_bad;
                ++inside_guard;
                if (first_bad == 0xfffffffful) {
                    first_bad = (y << 16) | x;
                    first_got = got;
                }
                continue;
            }
            if (!interpolated) {
                want = V9X_D1_PIXEL;
            } else {
                /* Weight of vertex k is the edge opposite it over the
                 * area: e[1] for vertex 0, e[2] for 1, e[0] for 2. */
                want = 0xff000000ul |
                       ((DWORD)((510l * e[1] + area) / (2l * area)) << 16) |
                       ((DWORD)((510l * e[2] + area) / (2l * area)) << 8) |
                       (DWORD)((510l * e[0] + area) / (2l * area));
            }
            error = 0ul;
            for (i = 0ul; i < 32ul; i += 8ul) {
                DWORD a = v9x_channel(got, i);
                DWORD b = v9x_channel(want, i);
                DWORD diff = a > b ? a - b : b - a;

                if (diff > error) {
                    error = diff;
                }
            }
            if (error > max_error) {
                max_error = error;
            }
            if (error > (interpolated ? 2ul : 0ul)) {
                ++colour_bad;
                if (first_bad == 0xfffffffful) {
                    first_bad = (y << 16) | x;
                    first_got = got;
                }
            }
        }
    }

    lstrcpyA(key, prefix);
    lstrcatA(key, "Inside");
    v9x_rcs_key(key, inside);
    lstrcpyA(key, prefix);
    lstrcatA(key, "Outside");
    v9x_rcs_key(key, outside);
    lstrcpyA(key, prefix);
    lstrcatA(key, "EdgeNotJudged");
    v9x_rcs_key(key, edge);
    lstrcpyA(key, prefix);
    lstrcatA(key, "CoverageMismatches");
    v9x_rcs_key(key, coverage_bad);
    lstrcpyA(key, prefix);
    lstrcatA(key, "ColourMismatches");
    v9x_rcs_key(key, colour_bad);
    lstrcpyA(key, prefix);
    lstrcatA(key, "MaxChannelError");
    v9x_rcs_key(key, max_error);
    lstrcpyA(key, prefix);
    lstrcatA(key, "FirstBadYX");
    v9x_rcs_key(key, first_bad);
    lstrcpyA(key, prefix);
    lstrcatA(key, "FirstBadPixel");
    v9x_rcs_key(key, first_got);
    /* Three sample pixels: near each vertex, and the centre of mass. */
    lstrcpyA(key, prefix);
    lstrcatA(key, "Pixel_12_12");
    v9x_rcs_key(key, pixels[12ul * V9X_RCS_RT_SIDE + 12ul]);
    lstrcpyA(key, prefix);
    lstrcatA(key, "Pixel_48_14");
    v9x_rcs_key(key, pixels[14ul * V9X_RCS_RT_SIDE + 48ul]);
    lstrcpyA(key, prefix);
    lstrcatA(key, "Pixel_14_48");
    v9x_rcs_key(key, pixels[48ul * V9X_RCS_RT_SIDE + 14ul]);
    lstrcpyA(key, prefix);
    lstrcatA(key, "Pixel_24_24");
    v9x_rcs_key(key, pixels[24ul * V9X_RCS_RT_SIDE + 24ul]);
    lstrcpyA(key, prefix);
    lstrcatA(key, "Verdict");
    v9x_rcs_text(key,
        inside == 0ul ? "no-pixels-judged" :
        inside_guard == inside && coverage_bad == inside ? "nothing-drawn" :
        coverage_bad == 0ul && colour_bad == 0ul ? "pass" :
        coverage_bad == 0ul ? "coverage-ok-colour-wrong" : "coverage-wrong");
}

/*
 * Phase E (/shade:N): two variants per run in D's layout, eight in all.
 * Same triangle as D. Per vertex, as 0/1 values so the reference stays in
 * integers: diffuse white / red / blue, all alpha 1; specular alpha (the
 * fog factor) 1 / 0 / 1; texture coordinates 0 (0,0) / (1,0) / (0,1) and
 * 1 (0,1) / (0,0) / (1,0).
 */
#define V9X_SHADE_VARIANTS   12u
/* Sampler kinds (Phase F1a); 0 is E's nearest CLAMP. */
#define V9X_SHADE_NEAREST    0u
#define V9X_SHADE_BILINEAR   1u
#define V9X_SHADE_WRAP       2u
#define V9X_SHADE_MIRROR     3u
#define V9X_SHADE_GUARD_BYTE 0xa5ul
#define V9X_SHADE_FLOAT_ONE  0x3f800000ul
#define V9X_SHADE_ALPHA_REF  0x80u
#define V9X_SHADE_TEX_SIDE   8l

struct v9x_shade_variant {
    const char *name;
    v9x_u8 stage0;
    v9x_u8 stage1;
    v9x_u8 fog;
    v9x_u8 alpha_test;
    v9x_u8 sampler_kind; /* V9X_SHADE_NEAREST.. */
    v9x_u8 blend_alpha;  /* SRC_ALPHA / INV_SRC_ALPHA over the guard */
    v9x_u8 uv_scale;     /* texture coordinates 0..uv_scale; 0 means 1 */
};

static const struct v9x_shade_variant v9x_shade_variants[V9X_SHADE_VARIANTS] = {
    { "Texture", V9X_HSW_PS_TEXTURE, V9X_HSW_PS_STAGE1_NONE, 0u, 0u },
    { "Modulate", V9X_HSW_PS_MODULATE, V9X_HSW_PS_STAGE1_NONE, 0u, 0u },
    { "Add", V9X_HSW_PS_ADD, V9X_HSW_PS_STAGE1_NONE, 0u, 0u },
    { "Decal", V9X_HSW_PS_DECAL, V9X_HSW_PS_STAGE1_NONE, 0u, 0u },
    { "AlphaTest", V9X_HSW_PS_MODULATE, V9X_HSW_PS_STAGE1_NONE, 0u, 1u },
    { "Fog", V9X_HSW_PS_DIFFUSE, V9X_HSW_PS_STAGE1_NONE, 1u, 0u },
    { "TwoStage", V9X_HSW_PS_MODULATE, V9X_HSW_PS_MODULATE_TEX1, 0u, 0u },
    { "Diffuse", V9X_HSW_PS_DIFFUSE, V9X_HSW_PS_STAGE1_NONE, 0u, 0u },
    /* Phase F1a. Pairs share vertices, so the 0..2 coordinates pair. */
    { "Wrap", V9X_HSW_PS_TEXTURE, V9X_HSW_PS_STAGE1_NONE, 0u, 0u,
      V9X_SHADE_WRAP, 0u, 2u },
    { "Mirror", V9X_HSW_PS_TEXTURE, V9X_HSW_PS_STAGE1_NONE, 0u, 0u,
      V9X_SHADE_MIRROR, 0u, 2u },
    { "Bilinear", V9X_HSW_PS_TEXTURE, V9X_HSW_PS_STAGE1_NONE, 0u, 0u,
      V9X_SHADE_BILINEAR, 0u, 1u },
    { "Blend", V9X_HSW_PS_TEXTURE, V9X_HSW_PS_STAGE1_NONE, 0u, 0u,
      V9X_SHADE_NEAREST, 1u, 1u }
};

static long v9x_shade_scale(const struct v9x_shade_variant *v)
{
    return v->uv_scale != 0u ? (long)v->uv_scale : 1l;
}

/* 0, 1.0 or 2.0 as a float. */
static DWORD v9x_shade_coord(v9x_u8 bit, long scale)
{
    if (bit == 0u) {
        return 0ul;
    }
    return scale == 2l ? 0x40000000ul : 0x3f800000ul;
}

/* Per vertex: diffuse R G B A, specular A, u0 v0, u1 v1, all 0 or 1. */
static const v9x_u8 v9x_shade_diffuse[3][4] = {
    { 1u, 1u, 1u, 1u }, { 1u, 0u, 0u, 1u }, { 0u, 0u, 1u, 1u }
};
static const v9x_u8 v9x_shade_fog_factor[3] = { 1u, 0u, 1u };
static const v9x_u8 v9x_shade_uv[2][3][2] = {
    { { 0u, 0u }, { 1u, 0u }, { 0u, 1u } },
    { { 0u, 1u }, { 0u, 0u }, { 1u, 0u } }
};
/* Fog colour 0.2, 0.4, 0.6: 51, 102, 153 as UNORM8. */
static const DWORD v9x_shade_fog_rgb[3] = {
    0x3e4ccccdul, 0x3ecccccdul, 0x3f19999aul
};
static const DWORD v9x_shade_fog_255[3] = { 51ul, 102ul, 153ul };

static DWORD v9x_shade_bit(v9x_u8 value)
{
    return value != 0u ? V9X_SHADE_FLOAT_ONE : 0ul;
}

/* Texture 0: B by column, G by row, R falling along the diagonal, alpha
 * C0h or 40h in a checkerboard so the alpha test passes half. Texture 1:
 * pale, alpha FFh. */
static DWORD v9x_shade_texel(DWORD t, long x, long y)
{
    if (t == 0ul) {
        return (((x ^ y) & 1l) != 0l ? 0xc0000000ul : 0x40000000ul) |
               ((DWORD)(0xff - (x + y) * 16) << 16) |
               ((DWORD)(y * 32 + 16) << 8) | (DWORD)(x * 32 + 16);
    }
    return 0xff000000ul | ((DWORD)(0x80 + x * 16) << 16) | 0x0000ff00ul |
           (DWORD)(0x80 + y * 16);
}

static int v9x_shade_build(DWORD pair)
{
    struct v9x_hsw_batch batch;
    struct v9x_hsw_check check;
    struct v9x_hsw_draw d;
    struct v9x_hsw_ps_desc desc;
    const struct v9x_shade_variant *v;
    v9x_u32 rt[2];
    v9x_u32 used;
    v9x_u32 *at;
    DWORD n;
    DWORD k;
    long x;
    long y;

    rt[0] = V9X_RCS_RT0;
    rt[1] = V9X_RCS_RT1;
    if (v9x_intel_hsw_shade_state(v9x_rcs_image_at(V9X_RCS_STATE),
                                  V9X_RCS_STATE_BYTES / 4ul, V9X_RCS_STATE,
                                  rt, V9X_RCS_RT_SIDE, V9X_RCS_RT_SIDE,
                                  V9X_RCS_RT_PITCH, V9X_SHADE_ALPHA_REF) !=
        V9X_STATUS_OK) {
        return 0;
    }
    for (n = 0ul; n < 2ul; ++n) {
        at = v9x_rcs_image_at(V9X_RCS_STATE + V9X_HSW_SHADE_TEXTURE(n));
        for (y = 0l; y < V9X_SHADE_TEX_SIDE; ++y) {
            for (x = 0l; x < V9X_SHADE_TEX_SIDE; ++x) {
                at[y * V9X_SHADE_TEX_SIDE + x] = v9x_shade_texel(n, x, y);
            }
        }
    }
    at = v9x_rcs_image_at(V9X_RCS_STATE + V9X_HSW_SHADE_VERTICES);
    for (k = 0ul; k < 3ul; ++k) {
        at[0] = v9x_tri_vertices[k * 6ul];
        at[1] = v9x_tri_vertices[k * 6ul + 1ul];
        for (n = 0ul; n < 4ul; ++n) {
            at[2ul + n] = v9x_shade_bit(v9x_shade_diffuse[k][n]);
        }
        at[6] = 0ul;
        at[7] = 0ul;
        at[8] = 0ul;
        at[9] = v9x_shade_bit(v9x_shade_fog_factor[k]);
        n = (DWORD)v9x_shade_scale(&v9x_shade_variants[pair * 2ul]);
        at[10] = v9x_shade_coord(v9x_shade_uv[0][k][0], (long)n);
        at[11] = v9x_shade_coord(v9x_shade_uv[0][k][1], (long)n);
        at[12] = v9x_shade_coord(v9x_shade_uv[1][k][0], (long)n);
        at[13] = v9x_shade_coord(v9x_shade_uv[1][k][1], (long)n);
        at += V9X_HSW_SHADE_VERTEX_BYTES / 4u;
    }
    at = v9x_rcs_image_at(V9X_RCS_STATE + V9X_HSW_SHADE_VERTICES);
    v9x_rcs_key("Vertex1U0", at[14ul + 10ul]);
    v9x_rcs_key("Vertex2V0", at[28ul + 11ul]);

    for (n = 0ul; n < 2ul; ++n) {
        v = &v9x_shade_variants[pair * 2ul + n];
        desc.stage0 = v->stage0;
        desc.stage1 = v->stage1;
        desc.fog = v->fog;
        desc.specular = 0u;
        desc.color_key = 0ul;
        desc.kill_by_mask = 0u;
        desc.fog_rgb[0] = v9x_shade_fog_rgb[0];
        desc.fog_rgb[1] = v9x_shade_fog_rgb[1];
        desc.fog_rgb[2] = v9x_shade_fog_rgb[2];
        if (v9x_intel_hsw_ps_kernel_build(
                v9x_rcs_image_at(V9X_RCS_STATE + V9X_HSW_SHADE_KERNEL(n)),
                V9X_HSW_SHADE_KERNEL_BYTES / 4ul - 32ul, &desc, &used) !=
            V9X_STATUS_OK) {
            return 0;
        }
        d.binding_table = V9X_HSW_SHADE_BINDING_TABLE(n);
        d.kernel = V9X_HSW_SHADE_KERNEL(n);
        d.vertices = V9X_RCS_STATE + V9X_HSW_SHADE_VERTICES;
        d.width = V9X_RCS_RT_SIDE;
        d.height = V9X_RCS_RT_SIDE;
        d.attributes = V9X_HSW_SHADE_ATTRIBUTES;
        d.blend = v->alpha_test ? V9X_HSW_SHADE_BLEND_ALPHA_TEST :
                  v->blend_alpha ? V9X_HSW_SHADE_BLEND_ALPHA : 0ul;
        d.cc = v->alpha_test ? V9X_HSW_SHADE_CC : 0ul;
        d.sampler = v->sampler_kind == V9X_SHADE_BILINEAR ?
                        V9X_HSW_SHADE_SAMPLER_LINEAR :
                    v->sampler_kind == V9X_SHADE_WRAP ?
                        V9X_HSW_SHADE_SAMPLER_WRAP :
                    v->sampler_kind == V9X_SHADE_MIRROR ?
                        V9X_HSW_SHADE_SAMPLER_MIRROR :
                        V9X_HSW_SHADE_SAMPLER;
        d.depth_buffer = 0ul;
        d.depth_clear = 0ul;
        d.depth_test = 0ul;
        d.tl_vertices = 0u;
        d.vertex_count = 0ul;
        d.flat = 0u;
        d.depth_format = 0u;
        d.depth_pitch = 0ul;
        d.depth_only = 0u;
        d.scissor = 0u;
        d.tl_uv1 = 0u;
        d.indices = 0ul;
        d.index_count = 0ul;
        d.strip = 0u;
        d.cull = V9X_HSW_DRAW_CULL_NONE;
        d.alpha_test = 0u;
        v9x_intel_hsw_batch_init(
            &batch,
            v9x_rcs_image_at(n == 0ul ? V9X_RCS_BATCH_D1 : V9X_RCS_BATCH_D2),
            V9X_RCS_BATCH_BYTES / 4ul);
        if (v9x_intel_hsw_draw_workload(
                &batch, V9X_RCS_STATE, V9X_RCS_STATE_BYTES, &d,
                V9X_RCS_STATUS + (n == 0ul ? 32ul : 48ul),
                n == 0ul ? V9X_RCS_D1_CRUMB : V9X_RCS_D2_CRUMB) !=
                V9X_STATUS_OK ||
            v9x_intel_hsw_3d_check(batch.dw, batch.used, &check) !=
                V9X_STATUS_OK) {
            return 0;
        }
        v9x_rcs_key(n == 0ul ? "Kernel1Dwords" : "Kernel2Dwords", used);
    }
    return 1;
}

/* round(255 * num / den) for 0 <= num <= den. */
static DWORD v9x_shade_unorm(long num, long den)
{
    return (DWORD)((510l * num + den) / (2l * den));
}

/* A nearest-texel index along one axis, or -1 when the coordinate lies
 * within 1/64 texel of a boundary (not judged). coord = num / den, at
 * least 0. CLAMP holds the last texel; WRAP repeats every texture width;
 * MIRROR reflects every other repeat (Vol 2a Texture Coordinate Mode). */
static long v9x_shade_texel_index(long num, long den, v9x_u8 kind)
{
    long scaled = num * V9X_SHADE_TEX_SIDE;
    long index = scaled / den;
    long frac = scaled - index * den;
    long period;

    if (frac * 64l < den || frac * 64l > den * 63l) {
        return -1l;
    }
    if (kind == V9X_SHADE_WRAP) {
        return index % V9X_SHADE_TEX_SIDE;
    }
    if (kind == V9X_SHADE_MIRROR) {
        period = index % (2l * V9X_SHADE_TEX_SIDE);
        return period < V9X_SHADE_TEX_SIDE ? period :
                                             2l * V9X_SHADE_TEX_SIDE - 1l -
                                                 period;
    }
    return index >= V9X_SHADE_TEX_SIDE ? V9X_SHADE_TEX_SIDE - 1l : index;
}

static long v9x_shade_clamp_texel(long index)
{
    if (index < 0l) {
        return 0l;
    }
    return index >= V9X_SHADE_TEX_SIDE ? V9X_SHADE_TEX_SIDE - 1l : index;
}

/* Bilinear under CLAMP: sample point coord * 8 - 0.5, weights as 8-bit
 * fractions, rounded. */
static DWORD v9x_shade_bilinear(DWORD t, const long uv[2], long den)
{
    long i0[2];
    long f8[2];
    long s;
    long fl;
    DWORD c;
    DWORD out = 0ul;
    DWORD t00;
    DWORD t10;
    DWORD t01;
    DWORD t11;
    long a;
    DWORD axis;

    for (axis = 0ul; axis < 2ul; ++axis) {
        s = uv[axis] * V9X_SHADE_TEX_SIDE * 2l - den;  /* 2 * den * point */
        fl = s >= 0l ? s / (2l * den) : -((-s + 2l * den - 1l) / (2l * den));
        i0[axis] = fl;
        f8[axis] = ((s - fl * 2l * den) * 256l + den) / (2l * den);
    }
    t00 = v9x_shade_texel(t, v9x_shade_clamp_texel(i0[0]),
                          v9x_shade_clamp_texel(i0[1]));
    t10 = v9x_shade_texel(t, v9x_shade_clamp_texel(i0[0] + 1l),
                          v9x_shade_clamp_texel(i0[1]));
    t01 = v9x_shade_texel(t, v9x_shade_clamp_texel(i0[0]),
                          v9x_shade_clamp_texel(i0[1] + 1l));
    t11 = v9x_shade_texel(t, v9x_shade_clamp_texel(i0[0] + 1l),
                          v9x_shade_clamp_texel(i0[1] + 1l));
    for (c = 0ul; c < 32ul; c += 8ul) {
        a = ((long)((t00 >> c) & 0xfful) * (256l - f8[0]) +
             (long)((t10 >> c) & 0xfful) * f8[0]) * (256l - f8[1]) +
            ((long)((t01 >> c) & 0xfful) * (256l - f8[0]) +
             (long)((t11 >> c) & 0xfful) * f8[0]) * f8[1];
        out |= (DWORD)((a + 32768l) / 65536l) << c;
    }
    return out;
}

/*
 * The reference for one variant at one covered pixel centre, weights w[k]
 * for vertex k over area. Returns 0 if a texel boundary makes it
 * unjudged; *write is 0 when the alpha test should discard the pixel.
 */
static int v9x_shade_expect(const struct v9x_shade_variant *v,
                            const long w[3], long area, DWORD *want,
                            int *write)
{
    long d[4];
    long uv[2][2];
    long tex_index[2][2];
    DWORD texel[2];
    DWORD c;
    DWORD k;
    DWORD t;
    DWORD out[4];
    DWORD tc;
    DWORD dc;
    DWORD m;
    long f;
    long f256;

    for (c = 0ul; c < 4ul; ++c) {
        d[c] = 0l;
        for (k = 0ul; k < 3ul; ++k) {
            d[c] += w[k] * (long)v9x_shade_diffuse[k][c];
        }
    }
    for (t = 0ul; t < 2ul; ++t) {
        for (c = 0ul; c < 2ul; ++c) {
            uv[t][c] = 0l;
            for (k = 0ul; k < 3ul; ++k) {
                uv[t][c] += w[k] * (long)v9x_shade_uv[t][k][c] *
                            v9x_shade_scale(v);
            }
            tex_index[t][c] = v9x_shade_texel_index(uv[t][c], area,
                                                    v->sampler_kind);
        }
        texel[t] = 0ul;
        if (t == 0ul && v->sampler_kind == V9X_SHADE_BILINEAR) {
            tex_index[t][0] = 0l;
            tex_index[t][1] = 0l;
            texel[t] = v9x_shade_bilinear(t, uv[t], area);
        } else if (tex_index[t][0] >= 0l && tex_index[t][1] >= 0l) {
            texel[t] = v9x_shade_texel(t, tex_index[t][0], tex_index[t][1]);
        }
    }
    if (v->stage0 != V9X_HSW_PS_DIFFUSE &&
        (tex_index[0][0] < 0l || tex_index[0][1] < 0l)) {
        return 0;
    }
    if (v->stage1 == V9X_HSW_PS_MODULATE_TEX1 &&
        (tex_index[1][0] < 0l || tex_index[1][1] < 0l)) {
        return 0;
    }

    /* Channels in B8G8R8A8 order of significance: c = 0 R, 1 G, 2 B, 3 A;
     * the texel's R is bits 23:16. */
    for (c = 0ul; c < 4ul; ++c) {
        DWORD shift = c == 3ul ? 24ul : 16ul - 8ul * c;

        tc = (texel[0] >> shift) & 0xfful;
        dc = v9x_shade_unorm(d[c], area);
        switch (v->stage0) {
        case V9X_HSW_PS_DIFFUSE:
            m = dc;
            break;
        case V9X_HSW_PS_TEXTURE:
            m = tc;
            break;
        case V9X_HSW_PS_MODULATE:
            m = (DWORD)(((long)tc * d[c] * 2l + area) / (2l * area));
            break;
        case V9X_HSW_PS_ADD:
            if (c == 3ul) {
                m = (DWORD)(((long)tc * d[c] * 2l + area) / (2l * area));
            } else {
                m = tc + dc > 255ul ? 255ul : tc + dc;
            }
            break;
        default:
            m = c == 3ul ? dc : tc;
            break;
        }
        if (v->stage1 == V9X_HSW_PS_MODULATE_TEX1) {
            m = (m * ((texel[1] >> shift) & 0xfful) + 127ul) / 255ul;
        }
        if (v->fog && c < 3ul) {
            f = 0l;
            for (k = 0ul; k < 3ul; ++k) {
                f += w[k] * (long)v9x_shade_fog_factor[k];
            }
            f256 = (256l * f + area / 2l) / area;
            m = (DWORD)(((long)m * f256 +
                         (long)v9x_shade_fog_255[c] * (256l - f256) + 128l) /
                        256l);
        }
        out[c] = m;
    }
    /* SRC_ALPHA / INV_SRC_ALPHA, ADD, over the guard byte, alpha with the
     * same factors. The alpha factor is the source alpha before
     * blending. */
    if (v->blend_alpha) {
        m = out[3];
        for (c = 0ul; c < 4ul; ++c) {
            out[c] = (out[c] * m + V9X_SHADE_GUARD_BYTE * (255ul - m) +
                      127ul) / 255ul;
        }
    }
    *want = (out[3] << 24) | (out[0] << 16) | (out[1] << 8) | out[2];
    *write = !v->alpha_test || out[3] > (DWORD)V9X_SHADE_ALPHA_REF;
    return 1;
}

static void v9x_shade_judge(DWORD target, DWORD variant)
{
    const struct v9x_shade_variant *v = &v9x_shade_variants[variant];
    const DWORD *pixels = v9x_rcs_out.rt[target];
    char key[40];
    long area;
    long len[3];
    long e[3];
    long w[3];
    long px;
    long py;
    DWORD x;
    DWORD y;
    DWORD i;
    DWORD got;
    DWORD want;
    DWORD inside = 0ul;
    DWORD outside = 0ul;
    DWORD unjudged = 0ul;
    DWORD discarded = 0ul;
    DWORD bad = 0ul;
    DWORD max_error = 0ul;
    DWORD error;
    DWORD first_bad = 0xfffffffful;
    DWORD first_got = 0ul;
    DWORD first_want = 0ul;
    int on_edge;
    int in;
    int write;

    area = v9x_edge(0ul, 1ul, v9x_tri_x[2], v9x_tri_y[2]);
    for (i = 0ul; i < 3ul; ++i) {
        DWORD j = (i + 1ul) % 3ul;
        long dx = v9x_tri_x[j] - v9x_tri_x[i];
        long dy = v9x_tri_y[j] - v9x_tri_y[i];

        len[i] = v9x_isqrt(dx * dx + dy * dy);
    }
    for (y = 0ul; y < V9X_RCS_RT_SIDE; ++y) {
        for (x = 0ul; x < V9X_RCS_RT_SIDE; ++x) {
            px = (long)x * 4l + 2l;
            py = (long)y * 4l + 2l;
            on_edge = 0;
            in = 1;
            for (i = 0ul; i < 3ul; ++i) {
                e[i] = v9x_edge(i, (i + 1ul) % 3ul, px, py);
                if ((e[i] < 0l ? -e[i] : e[i]) * 16l < len[i]) {
                    on_edge = 1;
                }
                if (e[i] < 0l) {
                    in = 0;
                }
            }
            got = pixels[y * V9X_RCS_RT_SIDE + x];
            if (on_edge) {
                ++unjudged;
                continue;
            }
            want = V9X_RCS_GUARD;
            write = 0;
            if (in) {
                /* The weight of vertex k is the edge opposite it. */
                w[0] = e[1];
                w[1] = e[2];
                w[2] = e[0];
                if (!v9x_shade_expect(v, w, area, &want, &write)) {
                    ++unjudged;
                    continue;
                }
                ++inside;
                if (!write) {
                    ++discarded;
                    want = V9X_RCS_GUARD;
                }
            } else {
                ++outside;
            }
            error = 0ul;
            if (want == V9X_RCS_GUARD || got == V9X_RCS_GUARD) {
                error = want == got ? 0ul : 256ul;
            } else {
                for (i = 0ul; i < 32ul; i += 8ul) {
                    DWORD a = (got >> i) & 0xfful;
                    DWORD b = (want >> i) & 0xfful;
                    DWORD diff = a > b ? a - b : b - a;

                    if (diff > error) {
                        error = diff;
                    }
                }
            }
            if (error > max_error && error != 256ul) {
                max_error = error;
            }
            if (error > 2ul) {
                ++bad;
                if (first_bad == 0xfffffffful) {
                    first_bad = (y << 16) | x;
                    first_got = got;
                    first_want = want;
                }
            }
        }
    }

#define V9X_SHADE_KEY(suffix, value) \
    do { lstrcpyA(key, v->name); lstrcatA(key, suffix); \
         v9x_rcs_key(key, value); } while (0)
    V9X_SHADE_KEY("Inside", inside);
    V9X_SHADE_KEY("Outside", outside);
    V9X_SHADE_KEY("NotJudged", unjudged);
    V9X_SHADE_KEY("AlphaDiscarded", discarded);
    V9X_SHADE_KEY("Mismatches", bad);
    V9X_SHADE_KEY("MaxChannelError", max_error);
    V9X_SHADE_KEY("FirstBadYX", first_bad);
    V9X_SHADE_KEY("FirstBadGot", first_got);
    V9X_SHADE_KEY("FirstBadWant", first_want);
    V9X_SHADE_KEY("Pixel_12_12", pixels[12ul * V9X_RCS_RT_SIDE + 12ul]);
    V9X_SHADE_KEY("Pixel_24_24", pixels[24ul * V9X_RCS_RT_SIDE + 24ul]);
#undef V9X_SHADE_KEY
    lstrcpyA(key, v->name);
    lstrcatA(key, "Verdict");
    v9x_rcs_text(key, inside == 0ul ? "no-pixels-judged" :
                      bad == 0ul ? "pass" : "mismatch");
}

/*
 * Pixel shaders, step 5a of docs\plans\haswell-ddi8-pixel-shaders.md
 * (/ps11:N): two PS 1.1 programs a run, four runs (run 3 is step 5c's,
 * below), each built by the
 * step 4 translator and drawn over D's triangle into its own target by
 * v9x_intel_hsw_draw_workload_ps11. Every covered pixel is judged against
 * the reference interpreter (d3d_ps11_ref.c, linked here) given the same
 * interpolated inputs and nearest samples of the same texels. Between them
 * the six settle the plan's open questions: push constants ahead of the
 * setup data (c0-c7, a bump matrix), six attributes through the SBE, four
 * samplers and binding entries, a cube's three-coordinate sample, and a
 * texkill kernel's predicated write under Kill Pixel, dispatches with
 * every pixel killed among them.
 *
 * Layout, beside shade_state's targets, blend and border colour (offsets
 * from the state base): kernel 0 at 400h and kernel 1 at 1580h, each
 * leaving the EU's 128-byte prefetch clearance inside the state; four
 * samplers at C00h; the four 2D textures' surfaces at C40h and the cube's
 * at CC0h; each target's five-entry binding table at CE0h and D00h; each
 * draw's seven push-constant GRFs at D20h and E00h, and its three
 * vertices at 1000h and 1160h. The texels follow D2's batch in the image:
 * four 8x8 2D textures, then the cube's six 8x8 faces.
 */
#define V9X_PS11_VARIANTS        (2ul * (DWORD)V9X_PS11_RUNS)
#define V9X_PS11_KERNEL(n)       ((n) == 0ul ? 0x400ul : 0x1580ul)
#define V9X_PS11_KERNEL_BYTES(n) ((n) == 0ul ? 0x780ul : 0xa00ul)
#define V9X_PS11_SAMPLERS        0xc00ul
#define V9X_PS11_TEX_SURFACE(s)  (0xc40ul + 0x20ul * (s))
#define V9X_PS11_CUBE_SURFACE    0xcc0ul
#define V9X_PS11_BINDING(n)      (0xce0ul + 0x20ul * (n))
#define V9X_PS11_CONSTANTS(n)    (0xd20ul + 0xe0ul * (n))
#define V9X_PS11_VERTICES(n)     (0x1000ul + 0x160ul * (n))
#define V9X_PS11_TEXTURE(s)      (V9X_RCS_IMAGE + 0x1400ul + 0x100ul * (s))
#define V9X_PS11_CUBE            (V9X_RCS_IMAGE + 0x1800ul)
#define V9X_PS11_FACE_BYTES      0x100ul
#define V9X_PS11_SIDE            8l
#define V9X_PS11_STAGES          4ul
#define V9X_PS11_CONST_GRF       ((v9x_u8)4u)
#define V9X_PS11_SETUP_GRF       ((v9x_u8)(4u + V9X_HSW_PS11_CONST_GRFS))
#define V9X_PS11_VERTEX_FLOATS   28ul
/* SAMPLER_STATE DW3: TEXCOORDMODE_CLAMP (2) at TCX 8:6, TCY 5:3, TCZ 2:0
 * (Vol 2d, Vol 2a). */
#define V9X_PS11_CLAMP_ALL       0x92ul
/* A coordinate this close to a texel's edge, in texels, is not judged;
 * nor is a texkill coordinate this close to zero. */
#define V9X_PS11_MARGIN          (1.0f / 64.0f)
#define V9X_PS11_KILL_MARGIN     0.001f

/*
 * Run 3, step 5c: Gen7's QPitch for a cube with mips, which it computes
 * and has no field for (intel_hsw_3d.h). The Cube program from a 2x2 cube
 * of two levels laid out at v9x_intel_hsw_cube_qpitch's rows, FULL
 * spacing, MIP Count 1: target 0 with stage 1's sampler held to LOD 0,
 * target 1 to LOD 1 (min = max LOD, mip filter nearest). The surface
 * state is the HAL's; the pitch is 16 bytes rather than its 64, which
 * QPitch, counted in rows, does not depend on, so the cube fits where the
 * 2D textures and run 1's cube were. Every texel names its face, level
 * and place, and every padding row its row, so a misplaced read says
 * where the sampler went.
 */
#define V9X_PS11_MIP_RUN         3ul
#define V9X_PS11_MIP_SIDE        2u
#define V9X_PS11_MIP_LEVELS      2u
#define V9X_PS11_MIP_PITCH       16ul
#define V9X_PS11_MIP_CUBE        V9X_PS11_TEXTURE(0)
#define V9X_PS11_MIP_ROOM        0xc00ul       /* to the image's state */
#define V9X_PS11_MIP_SAMPLERS1   0x12c0ul      /* target 1's group */
#define V9X_PS11_MIPFILTER_NEAREST 1u
#define V9X_PS11_LOD_ONE         0x100u        /* U4.8 */

/* Shader tokens (ddi8-on-win9x.md section 6), as the host tests build
 * them: every source unswizzled. */
#define V9X_PT_VER11             0xffff0101ul
#define V9X_PT_END               0x0000fffful
#define V9X_PT_DST(file, reg) \
    (0x80000000ul | ((DWORD)(file) << 28) | (0xful << 16) | (DWORD)(reg))
#define V9X_PT_SRC(file, reg, mod) \
    (0x80000000ul | ((DWORD)(file) << 28) | ((DWORD)(mod) << 24) | \
     (0xe4ul << 16) | (DWORD)(reg))
#define V9X_PT_R(n)              V9X_PT_SRC(V9X_PS11_FILE_TEMP, n, 0u)
#define V9X_PT_V(n)              V9X_PT_SRC(V9X_PS11_FILE_INPUT, n, 0u)
#define V9X_PT_C(n)              V9X_PT_SRC(V9X_PS11_FILE_CONST, n, 0u)
#define V9X_PT_T(n)              V9X_PT_SRC(V9X_PS11_FILE_TEXTURE, n, 0u)
#define V9X_PT_T_BX2(n)          V9X_PT_SRC(V9X_PS11_FILE_TEXTURE, n, \
                                            V9X_PS11_SRC_SIGN)
#define V9X_PT_TO_R(n)           V9X_PT_DST(V9X_PS11_FILE_TEMP, n)
#define V9X_PT_TO_T(n)           V9X_PT_DST(V9X_PS11_FILE_TEXTURE, n)
#define V9X_PT_MOV               1ul
#define V9X_PT_MAD               4ul
#define V9X_PT_MUL               5ul
#define V9X_PT_LRP               18ul
#define V9X_PT_TEXKILL           65ul
#define V9X_PT_TEX               66ul
#define V9X_PT_TEXBEM            67ul
#define V9X_PT_TEXM3X3PAD        73ul
#define V9X_PT_TEXM3X3VSPEC      77ul

struct v9x_ps11_variant {
    const char *name;
    DWORD cube;          /* bit N: stage N samples the cube */
    DWORD kill_set;      /* 1 + the coordinate set texkill reads, or 0 */
    DWORD tokens[24];
};

static const struct v9x_ps11_variant v9x_ps11_variants[V9X_PS11_VARIANTS] = {
    /* Run 0. Push: mad r1, v0, c0, c7; mad r0, v1, c5, r1 - constants from
     * both halves of three push registers, and both colours. */
    { "Push", 0ul, 0ul, {
        V9X_PT_VER11,
        V9X_PT_MAD, V9X_PT_TO_R(1), V9X_PT_V(0), V9X_PT_C(0), V9X_PT_C(7),
        V9X_PT_MAD, V9X_PT_TO_R(0), V9X_PT_V(1), V9X_PT_C(5), V9X_PT_R(1),
        V9X_PT_END } },
    /* FourTex: tex t0-t3; mul r1, t0, t1; mul r0, t2, t3;
     * lrp r0, c0, r1, r0 - four samplers, four binding entries. */
    { "FourTex", 0ul, 0ul, {
        V9X_PT_VER11,
        V9X_PT_TEX, V9X_PT_TO_T(0), V9X_PT_TEX, V9X_PT_TO_T(1),
        V9X_PT_TEX, V9X_PT_TO_T(2), V9X_PT_TEX, V9X_PT_TO_T(3),
        V9X_PT_MUL, V9X_PT_TO_R(1), V9X_PT_T(0), V9X_PT_T(1),
        V9X_PT_MUL, V9X_PT_TO_R(0), V9X_PT_T(2), V9X_PT_T(3),
        V9X_PT_LRP, V9X_PT_TO_R(0), V9X_PT_C(0), V9X_PT_R(1), V9X_PT_R(0),
        V9X_PT_END } },
    /* Run 1. Cube: tex t1 from a cube over all six faces; mov r0, t1. */
    { "Cube", 0x2ul, 0ul, {
        V9X_PT_VER11,
        V9X_PT_TEX, V9X_PT_TO_T(1),
        V9X_PT_MOV, V9X_PT_TO_R(0), V9X_PT_T(1),
        V9X_PT_END } },
    /* Kill: tex t0; texkill t1; mov r0, t0 - about a third of the
     * triangle killed, in whole dispatches as well as part ones. */
    { "Kill", 0ul, 2ul, {
        V9X_PT_VER11,
        V9X_PT_TEX, V9X_PT_TO_T(0), V9X_PT_TEXKILL, V9X_PT_TO_T(1),
        V9X_PT_MOV, V9X_PT_TO_R(0), V9X_PT_T(0),
        V9X_PT_END } },
    /* Run 2. Vspec: tex t0; texm3x3pad t1, t0_bx2; texm3x3pad t2,
     * t0_bx2; texm3x3vspec t3, t0_bx2 from a cube; mov r0, t3 - Nature's
     * water, every attribute's w. */
    { "Vspec", 0x8ul, 0ul, {
        V9X_PT_VER11,
        V9X_PT_TEX, V9X_PT_TO_T(0),
        V9X_PT_TEXM3X3PAD, V9X_PT_TO_T(1), V9X_PT_T_BX2(0),
        V9X_PT_TEXM3X3PAD, V9X_PT_TO_T(2), V9X_PT_T_BX2(0),
        V9X_PT_TEXM3X3VSPEC, V9X_PT_TO_T(3), V9X_PT_T_BX2(0),
        V9X_PT_MOV, V9X_PT_TO_R(0), V9X_PT_T(3),
        V9X_PT_END } },
    /* Bem: tex t0; texbem t1, t0; mov r0, t1 - stage 1's bump matrix in
     * the push block's fifth register. */
    { "Bem", 0ul, 0ul, {
        V9X_PT_VER11,
        V9X_PT_TEX, V9X_PT_TO_T(0),
        V9X_PT_TEXBEM, V9X_PT_TO_T(1), V9X_PT_T(0),
        V9X_PT_MOV, V9X_PT_TO_R(0), V9X_PT_T(1),
        V9X_PT_END } },
    /* Run 3. CubeL0, CubeL1: Cube from the two-level cube, each level. */
    { "CubeL0", 0x2ul, 0ul, {
        V9X_PT_VER11,
        V9X_PT_TEX, V9X_PT_TO_T(1),
        V9X_PT_MOV, V9X_PT_TO_R(0), V9X_PT_T(1),
        V9X_PT_END } },
    { "CubeL1", 0x2ul, 0ul, {
        V9X_PT_VER11,
        V9X_PT_TEX, V9X_PT_TO_T(1),
        V9X_PT_MOV, V9X_PT_TO_R(0), V9X_PT_T(1),
        V9X_PT_END } }
};

/* The programs of the run being drawn, one a target, for the judge. */
static V9X_PS11_PROGRAM v9x_ps11_programs[2];

#ifdef __WATCOMC__
/* Float to long by fistp, rounding to nearest: a cast would call
 * Watcom's __CHP, from the C runtime the probe does not link. */
static long v9x_ps11_to_long(float value);
#pragma aux v9x_ps11_to_long = \
    "sub esp,4" \
    "fistp dword ptr [esp]" \
    "pop eax" \
    parm [8087] value [eax] modify exact [eax];
#else
static long v9x_ps11_to_long(float value)
{
    return (long)(value < 0.0f ? value - 0.5f : value + 0.5f);
}
#endif

static DWORD v9x_ps11_bits(float value)
{
    union {
        float value;
        DWORD bits;
    } convert;

    convert.value = value;
    return convert.bits;
}

static void v9x_ps11_env(DWORD variant, V9X_PS11_ENV *env)
{
    DWORD k;
    DWORD c;

    for (k = 0ul; k < 8ul; ++k) {
        for (c = 0ul; c < 4ul; ++c) {
            /* Every constant distinct, so a misplaced register shows. */
            env->c[k][c] = 0.1f * (float)k - 0.05f * (float)c - 0.3f;
        }
    }
    for (k = 0ul; k < 4ul; ++k) {
        for (c = 0ul; c < 4ul; ++c) {
            env->bump[k][c] = 0.0f;
        }
        env->luminance[k][0] = 0.0f;
        env->luminance[k][1] = 0.0f;
    }
    env->cube = v9x_ps11_variants[variant].cube;
    env->projected = 0ul;
    if (variant == 0ul) {
        env->c[0][0] = 0.8f; env->c[0][1] = 0.6f;
        env->c[0][2] = 0.4f; env->c[0][3] = 0.9f;
        env->c[5][0] = 0.3f; env->c[5][1] = 0.7f;
        env->c[5][2] = -0.5f; env->c[5][3] = 0.2f;
        env->c[7][0] = 0.05f; env->c[7][1] = -0.1f;
        env->c[7][2] = 0.2f; env->c[7][3] = 0.1f;
    } else if (variant == 1ul) {
        env->c[0][0] = 0.5f; env->c[0][1] = 0.25f;
        env->c[0][2] = 0.75f; env->c[0][3] = 0.5f;
    } else if (variant == 5ul) {
        env->bump[1][0] = 0.25f; env->bump[1][1] = -0.1f;
        env->bump[1][2] = 0.05f; env->bump[1][3] = 0.3f;
    }
}

/* Per vertex: diffuse, specular; the cube directions (their plane passes
 * near the origin, so all six faces are reached); the eye vector. */
static const float v9x_ps11_diffuse[3][4] = {
    { 0.9f, 0.2f, 0.1f, 1.0f }, { 0.1f, 0.8f, 0.3f, 0.6f },
    { 0.2f, 0.3f, 0.9f, 0.3f }
};
static const float v9x_ps11_specular[3][4] = {
    { 0.1f, 0.5f, 0.9f, 0.2f }, { 0.7f, 0.1f, 0.4f, 0.9f },
    { 0.4f, 0.9f, 0.2f, 0.5f }
};
static const float v9x_ps11_direction[3][3] = {
    { 1.0f, -0.6f, -0.6f }, { -0.6f, 1.0f, -0.6f }, { -0.6f, -0.6f, 1.0f }
};
static const float v9x_ps11_eye[3][3] = {
    { 0.2f, 0.3f, 1.0f }, { -0.5f, 0.4f, 0.8f }, { 0.3f, -0.6f, 0.7f }
};
static const float v9x_ps11_kill_x[3] = { 0.6f, -0.6f, 0.3f };

/* Attribute a (0 diffuse, 1 specular, 2 + s coordinate set s) of vertex
 * k for a variant. A set's u v run over the corners (0,0), (1,0), (0,1),
 * turned one vertex per set so each stage's mapping differs. */
static void v9x_ps11_attribute(DWORD variant, DWORD k, DWORD a, float out[4])
{
    static const float corner[3][2] = {
        { 0.0f, 0.0f }, { 1.0f, 0.0f }, { 0.0f, 1.0f }
    };
    DWORD c;
    DWORD set;

    if (a < 2ul) {
        for (c = 0ul; c < 4ul; ++c) {
            out[c] = a == 0ul ? v9x_ps11_diffuse[k][c] :
                                v9x_ps11_specular[k][c];
        }
        return;
    }
    set = a - 2ul;
    out[0] = corner[(k + set) % 3ul][0];
    out[1] = corner[(k + set) % 3ul][1];
    out[2] = 0.25f + 0.25f * (float)k;
    out[3] = 1.0f;
    if ((variant == 2ul || variant / 2ul == V9X_PS11_MIP_RUN) &&
        set == 1ul) {
        for (c = 0ul; c < 3ul; ++c) {
            out[c] = v9x_ps11_direction[k][c];
        }
    } else if (variant == 3ul && set == 1ul) {
        out[0] = v9x_ps11_kill_x[k];
        out[1] = 0.4f;
        out[2] = 0.5f;
    } else if (variant == 4ul && set >= 1ul) {
        /* Rows of the identity, the eye vector in their w. */
        for (c = 0ul; c < 3ul; ++c) {
            out[c] = c == set - 1ul ? 1.0f : 0.0f;
        }
        out[3] = v9x_ps11_eye[k][set - 1ul];
    }
}

/* Stage s's 8x8 texels, B8G8R8A8: every channel moves with x or y, and no
 * two stages alike. Stage 0 doubles as Vspec's normal map (mostly +z
 * after _bx2) and Bem's du dv. */
static DWORD v9x_ps11_texel(DWORD stage, long x, long y)
{
    DWORD a;
    DWORD r;
    DWORD g;
    DWORD b;

    if (stage == 0ul) {
        a = 0xfful - (DWORD)x * 8ul;
        r = 0x58ul + (DWORD)x * 12ul;
        g = 0x58ul + (DWORD)y * 12ul;
        b = 0xe0ul - (DWORD)(x + y) * 4ul;
    } else if (stage == 1ul) {
        a = 0x90ul + (DWORD)y * 8ul;
        r = (DWORD)x * 32ul + 16ul;
        g = 0xfful - (DWORD)y * 32ul;
        b = 0x40ul + (DWORD)((x + y) & 1l) * 0x80ul;
    } else if (stage == 2ul) {
        a = 0x70ul + (DWORD)x * 16ul;
        r = 0x20ul + (DWORD)y * 28ul;
        g = 0x30ul + (DWORD)x * 20ul;
        b = 0xc0ul - (DWORD)y * 16ul;
    } else {
        a = 0xd0ul - (DWORD)(x + y) * 4ul;
        r = 0xf0ul - (DWORD)x * 16ul;
        g = 0x10ul + (DWORD)(x * y) * 3ul;
        b = (DWORD)y * 32ul + 8ul;
    }
    return (a << 24) | (r << 16) | (g << 8) | b;
}

/* A cube face's texels: red names the face, green and blue the column
 * and row. */
static DWORD v9x_ps11_face_texel(DWORD face, long x, long y)
{
    return ((0xfful - face * 16ul) << 24) | ((face * 40ul + 20ul) << 16) |
           (((DWORD)x * 32ul + 16ul) << 8) | ((DWORD)y * 32ul + 16ul);
}

/* Run 3's cube: alpha FF, red the face, green the level, blue the texel
 * within it. A padding texel has alpha 0 and its row of the block in
 * blue and green, so a read between faces names the row it came from. */
static DWORD v9x_ps11_mip_texel(DWORD face, DWORD level, long x, long y)
{
    return 0xff000000ul | ((0x20ul + face * 0x20ul) << 16) |
           ((0x40ul + level * 0x40ul) << 8) |
           (0x10ul + (DWORD)(y * 2l + x) * 0x30ul);
}

static DWORD v9x_ps11_mip_padding(DWORD row)
{
    return row & 0xfffful;
}

struct v9x_ps11_lookup {
    DWORD cube;
    DWORD mip;          /* 1 + the level run 3 samples, or 0 */
    int unjudged;
};

/* A nearest texel index under CLAMP over side texels; near a texel edge it
 * is marked not judged. floor() as round(x - 0.5), exact away from
 * integers, which are the ones not judged. */
static long v9x_ps11_index(float coord, long side, int *unjudged)
{
    float scaled = coord * (float)side;
    long index;
    float frac;

    if (scaled <= 0.0f) {
        if (scaled > -V9X_PS11_MARGIN) {
            *unjudged = 1;
        }
        return 0l;
    }
    if (scaled >= (float)side) {
        if (scaled < (float)side + V9X_PS11_MARGIN) {
            *unjudged = 1;
        }
        return side - 1l;
    }
    index = v9x_ps11_to_long(scaled - 0.5f);
    frac = scaled - (float)index;
    if (frac < V9X_PS11_MARGIN || frac > 1.0f - V9X_PS11_MARGIN) {
        *unjudged = 1;
    }
    return index;
}

/*
 * The face and face coordinates of a direction, by the table Direct3D
 * and OpenGL share: +X -X +Y -Y +Z -Z are faces 0-5; s = (sc / |ma| + 1)
 * / 2 across, t = (tc / |ma| + 1) / 2 down. A direction near an edge
 * between faces lands near s or t of 0 or 1, which the index marks.
 */
static DWORD v9x_ps11_face(const float *d, float *s, float *t)
{
    float ax = d[0] < 0.0f ? -d[0] : d[0];
    float ay = d[1] < 0.0f ? -d[1] : d[1];
    float az = d[2] < 0.0f ? -d[2] : d[2];
    float sc;
    float tc;
    float ma;
    DWORD face;

    if (ax >= ay && ax >= az) {
        ma = ax;
        face = d[0] >= 0.0f ? 0ul : 1ul;
        sc = d[0] >= 0.0f ? -d[2] : d[2];
        tc = -d[1];
    } else if (ay >= az) {
        ma = ay;
        face = d[1] >= 0.0f ? 2ul : 3ul;
        sc = d[0];
        tc = d[1] >= 0.0f ? d[2] : -d[2];
    } else {
        ma = az;
        face = d[2] >= 0.0f ? 4ul : 5ul;
        sc = d[2] >= 0.0f ? d[0] : -d[0];
        tc = -d[1];
    }
    if (ma <= 0.0f) {
        *s = 0.0f;
        *t = 0.0f;
        return face;
    }
    *s = (sc / ma + 1.0f) * 0.5f;
    *t = (tc / ma + 1.0f) * 0.5f;
    return face;
}

static void v9x_ps11_sample(void *user, v9x_u32 stage, v9x_u32 count,
                            const float *coords, float rgba[4])
{
    struct v9x_ps11_lookup *lookup = (struct v9x_ps11_lookup *)user;
    DWORD texel;
    DWORD face;
    float s;
    float t;

    if ((lookup->cube & (1ul << stage)) != 0ul && count >= 3ul &&
        lookup->mip != 0ul) {
        long side = (long)(V9X_PS11_MIP_SIDE >> (lookup->mip - 1ul));

        face = v9x_ps11_face(coords, &s, &t);
        texel = v9x_ps11_mip_texel(
            face, lookup->mip - 1ul,
            v9x_ps11_index(s, side, &lookup->unjudged),
            v9x_ps11_index(t, side, &lookup->unjudged));
    } else if ((lookup->cube & (1ul << stage)) != 0ul && count >= 3ul) {
        face = v9x_ps11_face(coords, &s, &t);
        texel = v9x_ps11_face_texel(
            face, v9x_ps11_index(s, V9X_PS11_SIDE, &lookup->unjudged),
            v9x_ps11_index(t, V9X_PS11_SIDE, &lookup->unjudged));
    } else {
        texel = v9x_ps11_texel(
            stage,
            v9x_ps11_index(coords[0], V9X_PS11_SIDE, &lookup->unjudged),
            v9x_ps11_index(coords[1], V9X_PS11_SIDE, &lookup->unjudged));
    }
    rgba[0] = (float)((texel >> 16) & 0xfful) / 255.0f;
    rgba[1] = (float)((texel >> 8) & 0xfful) / 255.0f;
    rgba[2] = (float)(texel & 0xfful) / 255.0f;
    rgba[3] = (float)(texel >> 24) / 255.0f;
}

static DWORD v9x_ps11_unorm(float value)
{
    if (value <= 0.0f) {
        return 0ul;
    }
    if (value >= 1.0f) {
        return 255ul;
    }
    return (DWORD)v9x_ps11_to_long(value * 255.0f);
}

/* Run 3's cube in place of the 2D textures and run 1's cube: padding
 * everywhere, then each face's levels where v9x_intel_hsw_cubetree puts
 * them, at this pitch; its surface state in run 1's cube's place; and
 * target 1's samplers, the same but stage 1 held to LOD 1. */
static int v9x_ps11_mip_cube(void)
{
    struct v9x_hsw_cubetree tree;
    struct v9x_hsw_sampler sampler;
    v9x_u32 *at = v9x_rcs_image_at(V9X_PS11_MIP_CUBE);
    DWORD row;
    DWORD face;
    DWORD level;
    DWORD offset;
    DWORD s;
    DWORD side;
    long x;
    long y;

    if (v9x_intel_hsw_cubetree((v9x_u16)V9X_PS11_MIP_SIDE,
                               (v9x_u8)V9X_PS11_MIP_LEVELS, 4u, &tree) !=
            V9X_STATUS_OK ||
        tree.rows * V9X_PS11_MIP_PITCH > V9X_PS11_MIP_ROOM) {
        return 0;
    }
    v9x_rcs_key("MipQPitch", tree.qpitch);
    v9x_rcs_key("MipRows", tree.rows);
    for (row = 0ul; row < tree.rows; ++row) {
        for (s = 0ul; s < V9X_PS11_MIP_PITCH / 4ul; ++s) {
            at[row * (V9X_PS11_MIP_PITCH / 4ul) + s] =
                v9x_ps11_mip_padding(row);
        }
    }
    for (face = 0ul; face < V9X_HSW_CUBE_FACES; ++face) {
        for (level = 0ul; level < V9X_PS11_MIP_LEVELS; ++level) {
            /* The tree's place at its pitch, moved to this one. */
            offset = face * tree.qpitch * V9X_PS11_MIP_PITCH +
                     (tree.level_offset[level] / tree.pitch) *
                         V9X_PS11_MIP_PITCH +
                     tree.level_offset[level] % tree.pitch;
            side = V9X_PS11_MIP_SIDE >> level;
            for (y = 0l; y < (long)side; ++y) {
                for (x = 0l; x < (long)side; ++x) {
                    at[(offset + (DWORD)y * V9X_PS11_MIP_PITCH) / 4ul +
                       (DWORD)x] = v9x_ps11_mip_texel(face, level, x, y);
                }
            }
        }
    }
    if (v9x_intel_hsw_surface_cube_mips(
            v9x_rcs_image_at(V9X_RCS_STATE + V9X_PS11_CUBE_SURFACE),
            V9X_HSW_FMT_B8G8R8A8_UNORM, V9X_PS11_MIP_CUBE,
            (v9x_u16)V9X_PS11_MIP_SIDE, V9X_PS11_MIP_PITCH,
            (v9x_u8)V9X_PS11_MIP_LEVELS) != V9X_STATUS_OK) {
        return 0;
    }
    for (s = 0ul; s < V9X_PS11_STAGES; ++s) {
        sampler.mip_filter = 0u;
        sampler.mag_filter = 0u;
        sampler.min_filter = 0u;
        sampler.min_lod = 0u;
        sampler.max_lod = 0u;
        sampler.border_color_pointer = V9X_HSW_SHADE_BORDER_COLOR;
        sampler.dw3 = V9X_PS11_CLAMP_ALL;
        if (s == 1ul) {
            sampler.mip_filter = V9X_PS11_MIPFILTER_NEAREST;
            sampler.min_lod = V9X_PS11_LOD_ONE;
            sampler.max_lod = V9X_PS11_LOD_ONE;
        }
        if (v9x_intel_hsw_sampler(
                v9x_rcs_image_at(V9X_RCS_STATE + V9X_PS11_MIP_SAMPLERS1 +
                                 V9X_HSW_SAMPLER_BYTES * s),
                &sampler) != V9X_STATUS_OK) {
            return 0;
        }
    }
    return 1;
}

static int v9x_ps11_build(DWORD run)
{
    struct v9x_hsw_batch batch;
    struct v9x_hsw_check check;
    struct v9x_hsw_draw d;
    struct v9x_hsw_ps11_draw ps;
    struct v9x_hsw_ps11_desc desc;
    struct v9x_hsw_sampler sampler;
    const struct v9x_ps11_variant *v;
    V9X_PS11_ENV env;
    v9x_u32 rt[2];
    v9x_u32 used;
    v9x_u32 where;
    v9x_u32 *at;
    char key[40];
    DWORD variant;
    DWORD n;
    DWORD s;
    DWORD k;
    DWORD a;
    DWORD c;
    float value[4];
    long x;
    long y;

    rt[0] = V9X_RCS_RT0;
    rt[1] = V9X_RCS_RT1;
    if (v9x_intel_hsw_shade_state(v9x_rcs_image_at(V9X_RCS_STATE),
                                  V9X_RCS_STATE_BYTES / 4ul, V9X_RCS_STATE,
                                  rt, V9X_RCS_RT_SIDE, V9X_RCS_RT_SIDE,
                                  V9X_RCS_RT_PITCH, 0u) != V9X_STATUS_OK) {
        return 0;
    }

    /* Texels, then their surfaces and the samplers, all nearest CLAMP. */
    for (s = 0ul; s < V9X_PS11_STAGES; ++s) {
        at = v9x_rcs_image_at(V9X_PS11_TEXTURE(s));
        for (y = 0l; y < V9X_PS11_SIDE; ++y) {
            for (x = 0l; x < V9X_PS11_SIDE; ++x) {
                at[y * V9X_PS11_SIDE + x] = v9x_ps11_texel(s, x, y);
            }
        }
        if (v9x_intel_hsw_surface_2d(
                v9x_rcs_image_at(V9X_RCS_STATE + V9X_PS11_TEX_SURFACE(s)),
                V9X_HSW_FMT_B8G8R8A8_UNORM, V9X_PS11_TEXTURE(s),
                (v9x_u16)V9X_PS11_SIDE, (v9x_u16)V9X_PS11_SIDE,
                (v9x_u32)V9X_PS11_SIDE * 4ul) != V9X_STATUS_OK) {
            return 0;
        }
        sampler.mip_filter = 0u;
        sampler.mag_filter = 0u;
        sampler.min_filter = 0u;
        sampler.min_lod = 0u;
        sampler.max_lod = 0u;
        sampler.border_color_pointer = V9X_HSW_SHADE_BORDER_COLOR;
        sampler.dw3 = V9X_PS11_CLAMP_ALL;
        if (v9x_intel_hsw_sampler(
                v9x_rcs_image_at(V9X_RCS_STATE + V9X_PS11_SAMPLERS +
                                 V9X_HSW_SAMPLER_BYTES * s),
                &sampler) != V9X_STATUS_OK) {
            return 0;
        }
    }
    for (s = 0ul; s < 6ul; ++s) {
        at = v9x_rcs_image_at(V9X_PS11_CUBE + V9X_PS11_FACE_BYTES * s);
        for (y = 0l; y < V9X_PS11_SIDE; ++y) {
            for (x = 0l; x < V9X_PS11_SIDE; ++x) {
                at[y * V9X_PS11_SIDE + x] = v9x_ps11_face_texel(s, x, y);
            }
        }
    }
    if (v9x_intel_hsw_surface_cube(
            v9x_rcs_image_at(V9X_RCS_STATE + V9X_PS11_CUBE_SURFACE),
            V9X_HSW_FMT_B8G8R8A8_UNORM, V9X_PS11_CUBE,
            (v9x_u16)V9X_PS11_SIDE, (v9x_u32)V9X_PS11_SIDE * 4ul) !=
        V9X_STATUS_OK) {
        return 0;
    }
    if (run == V9X_PS11_MIP_RUN && !v9x_ps11_mip_cube()) {
        return 0;
    }

    for (n = 0ul; n < 2ul; ++n) {
        variant = run * 2ul + n;
        v = &v9x_ps11_variants[variant];
        for (k = 0ul; v->tokens[k] != V9X_PT_END; ++k) {
        }
        lstrcpyA(key, v->name);
        lstrcatA(key, "Parse");
        if (v9x_ps11_parse((const v9x_u32 *)v->tokens, k + 1ul,
                           &v9x_ps11_programs[n], &where) != V9X_PS11_OK) {
            v9x_rcs_key(key, where);
            return 0;
        }
        v9x_rcs_text(key, "ok");

        /* Entry 0 the target, 1 + s stage s: the cube where the variant
         * has one. */
        at = v9x_rcs_image_at(V9X_RCS_STATE + V9X_PS11_BINDING(n));
        at[0] = V9X_HSW_DRAW_RT_SURFACE(n);
        for (s = 0ul; s < V9X_PS11_STAGES; ++s) {
            at[1ul + s] = (v->cube & (1ul << s)) != 0ul ?
                              V9X_PS11_CUBE_SURFACE : V9X_PS11_TEX_SURFACE(s);
        }

        /* The push block as intel_hsw_ps11.h lays it out: c0-c7 clamped,
         * the bump matrices, the luminance terms. */
        v9x_ps11_env(variant, &env);
        at = v9x_rcs_image_at(V9X_RCS_STATE + V9X_PS11_CONSTANTS(n));
        for (k = 0ul; k < (DWORD)V9X_HSW_PS11_CONST_GRFS * 8ul; ++k) {
            at[k] = 0ul;
        }
        for (k = 0ul; k < 8ul; ++k) {
            for (c = 0ul; c < 4ul; ++c) {
                value[0] = env.c[k][c] > 1.0f ? 1.0f :
                           env.c[k][c] < -1.0f ? -1.0f : env.c[k][c];
                at[(k / 2ul) * 8ul + 4ul * (k % 2ul) + c] =
                    v9x_ps11_bits(value[0]);
            }
        }
        for (s = 0ul; s < V9X_PS11_STAGES; ++s) {
            for (c = 0ul; c < 4ul; ++c) {
                at[((DWORD)V9X_HSW_PS11_CONST_BUMP + s / 2ul) * 8ul +
                   4ul * (s % 2ul) + c] = v9x_ps11_bits(env.bump[s][c]);
            }
            at[(DWORD)V9X_HSW_PS11_CONST_LUMINANCE * 8ul + 2ul * s] =
                v9x_ps11_bits(env.luminance[s][0]);
            at[(DWORD)V9X_HSW_PS11_CONST_LUMINANCE * 8ul + 2ul * s + 1ul] =
                v9x_ps11_bits(env.luminance[s][1]);
        }

        at = v9x_rcs_image_at(V9X_RCS_STATE + V9X_PS11_VERTICES(n));
        for (k = 0ul; k < 3ul; ++k) {
            /* sx sy, sz 0, rhw 1: screen space with nothing to correct. */
            at[0] = v9x_tri_vertices[k * 6ul];
            at[1] = v9x_tri_vertices[k * 6ul + 1ul];
            at[2] = 0ul;
            at[3] = V9X_SHADE_FLOAT_ONE;
            for (a = 0ul; a < (DWORD)V9X_HSW_PS11_ATTRIBUTES; ++a) {
                v9x_ps11_attribute(variant, k, a, value);
                for (c = 0ul; c < 4ul; ++c) {
                    at[4ul + 4ul * a + c] = v9x_ps11_bits(value[c]);
                }
            }
            at += V9X_PS11_VERTEX_FLOATS;
        }

        desc.const_grf = V9X_PS11_CONST_GRF;
        desc.setup_grf = V9X_PS11_SETUP_GRF;
        desc.cube = v->cube;
        desc.projected = 0ul;
        desc.fog = 0u;
        lstrcpyA(key, v->name);
        lstrcatA(key, "KernelBytes");
        if (v9x_intel_hsw_ps11_build(
                v9x_rcs_image_at(V9X_RCS_STATE + V9X_PS11_KERNEL(n)),
                V9X_PS11_KERNEL_BYTES(n) / 4ul, &v9x_ps11_programs[n], &desc,
                &used) != V9X_STATUS_OK) {
            v9x_rcs_text(key, "build-refused");
            return 0;
        }
        v9x_rcs_key(key, used * 4ul);

        d.binding_table = V9X_PS11_BINDING(n);
        d.kernel = V9X_PS11_KERNEL(n);
        d.vertices = V9X_RCS_STATE + V9X_PS11_VERTICES(n);
        d.width = V9X_RCS_RT_SIDE;
        d.height = V9X_RCS_RT_SIDE;
        d.attributes = V9X_HSW_WIDE_ATTRIBUTES;
        d.blend = 0ul;
        d.cc = 0ul;
        d.sampler = run == V9X_PS11_MIP_RUN && n == 1ul
                        ? V9X_PS11_MIP_SAMPLERS1 : V9X_PS11_SAMPLERS;
        d.depth_buffer = 0ul;
        d.depth_clear = 0ul;
        d.depth_test = 0ul;
        d.tl_vertices = 0u;
        d.vertex_count = 0ul;
        d.flat = 0u;
        d.depth_format = 0u;
        d.depth_pitch = 0ul;
        d.depth_only = 0u;
        d.scissor = 0u;
        d.tl_uv1 = 0u;
        d.indices = 0ul;
        d.index_count = 0ul;
        d.strip = 0u;
        d.cull = V9X_HSW_DRAW_CULL_NONE;
        d.alpha_test = 0u;
        ps.constants = V9X_RCS_STATE + V9X_PS11_CONSTANTS(n);
        ps.constant_grfs = V9X_HSW_PS11_CONST_GRFS;
        ps.stages = (v9x_u8)V9X_PS11_STAGES;
        ps.kill = v9x_ps11_programs[n].has_kill != 0ul ? 1u : 0u;
        ps.wide9 = 0u;
        ps.depth = 0u;
        v9x_intel_hsw_batch_init(
            &batch,
            v9x_rcs_image_at(n == 0ul ? V9X_RCS_BATCH_D1 : V9X_RCS_BATCH_D2),
            V9X_RCS_BATCH_BYTES / 4ul);
        if (v9x_intel_hsw_draw_workload_ps11(
                &batch, V9X_RCS_STATE, V9X_RCS_STATE_BYTES, &d, &ps,
                V9X_RCS_STATUS + (n == 0ul ? 32ul : 48ul),
                n == 0ul ? V9X_RCS_D1_CRUMB : V9X_RCS_D2_CRUMB) !=
                V9X_STATUS_OK ||
            v9x_intel_hsw_3d_check(batch.dw, batch.used, &check) !=
                V9X_STATUS_OK) {
            return 0;
        }
        v9x_rcs_key(n == 0ul ? "Draw1BatchDwords" : "Draw2BatchDwords",
                    batch.used);
    }
    return 1;
}

/*
 * Target `target` against the interpreter, pixel centres and edges as
 * shade_judge takes them. Inputs are the vertices' attributes weighted
 * by the edges opposite; a pixel the lookups or a texkill coordinate
 * leave on an edge is not judged. A killed pixel must keep the guard.
 */
static void v9x_ps11_judge(DWORD target, DWORD variant)
{
    const struct v9x_ps11_variant *v = &v9x_ps11_variants[variant];
    const DWORD *pixels = v9x_rcs_out.rt[target];
    struct v9x_ps11_lookup lookup;
    V9X_PS11_ENV env;
    V9X_PS11_PIXEL pixel;
    char key[40];
    float vertex[3][4];
    float out[4];
    float sum;
    long area;
    long len[3];
    long e[3];
    long w[3];
    long px;
    long py;
    DWORD x;
    DWORD y;
    DWORD i;
    DWORD a;
    DWORD c;
    DWORD got;
    DWORD want;
    DWORD inside = 0ul;
    DWORD outside = 0ul;
    DWORD unjudged = 0ul;
    DWORD killed = 0ul;
    DWORD bad = 0ul;
    DWORD max_error = 0ul;
    DWORD error;
    DWORD first_bad = 0xfffffffful;
    DWORD first_got = 0ul;
    DWORD first_want = 0ul;
    int on_edge;
    int in;
    int kept;

    v9x_ps11_env(variant, &env);
    lookup.cube = v->cube;
    lookup.mip = variant / 2ul == V9X_PS11_MIP_RUN ? 1ul + variant % 2ul
                                                   : 0ul;
    area = v9x_edge(0ul, 1ul, v9x_tri_x[2], v9x_tri_y[2]);
    for (i = 0ul; i < 3ul; ++i) {
        DWORD j = (i + 1ul) % 3ul;
        long dx = v9x_tri_x[j] - v9x_tri_x[i];
        long dy = v9x_tri_y[j] - v9x_tri_y[i];

        len[i] = v9x_isqrt(dx * dx + dy * dy);
    }
    for (y = 0ul; y < V9X_RCS_RT_SIDE; ++y) {
        for (x = 0ul; x < V9X_RCS_RT_SIDE; ++x) {
            px = (long)x * 4l + 2l;
            py = (long)y * 4l + 2l;
            on_edge = 0;
            in = 1;
            for (i = 0ul; i < 3ul; ++i) {
                e[i] = v9x_edge(i, (i + 1ul) % 3ul, px, py);
                if ((e[i] < 0l ? -e[i] : e[i]) * 16l < len[i]) {
                    on_edge = 1;
                }
                if (e[i] < 0l) {
                    in = 0;
                }
            }
            got = pixels[y * V9X_RCS_RT_SIDE + x];
            if (on_edge) {
                ++unjudged;
                continue;
            }
            want = V9X_RCS_GUARD;
            if (in) {
                /* The weight of vertex k is the edge opposite it. */
                w[0] = e[1];
                w[1] = e[2];
                w[2] = e[0];
                for (a = 0ul; a < (DWORD)V9X_HSW_PS11_ATTRIBUTES; ++a) {
                    for (i = 0ul; i < 3ul; ++i) {
                        v9x_ps11_attribute(variant, i, a, vertex[i]);
                    }
                    for (c = 0ul; c < 4ul; ++c) {
                        sum = 0.0f;
                        for (i = 0ul; i < 3ul; ++i) {
                            sum += (float)w[i] * vertex[i][c];
                        }
                        sum /= (float)area;
                        if (a < (DWORD)V9X_HSW_PS11_ATTR_TEXCOORD) {
                            pixel.v[a][c] = sum;
                        } else {
                            pixel.tc[a - V9X_HSW_PS11_ATTR_TEXCOORD][c] = sum;
                        }
                    }
                }
                lookup.unjudged = 0;
                if (v->kill_set != 0ul) {
                    for (c = 0ul; c < 3ul; ++c) {
                        sum = pixel.tc[v->kill_set - 1ul][c];
                        if ((sum < 0.0f ? -sum : sum) < V9X_PS11_KILL_MARGIN) {
                            lookup.unjudged = 1;
                        }
                    }
                }
                kept = v9x_ps11_run(&v9x_ps11_programs[target], &env, &pixel,
                                    v9x_ps11_sample, &lookup, out);
                if (lookup.unjudged) {
                    ++unjudged;
                    continue;
                }
                ++inside;
                if (kept) {
                    want = (v9x_ps11_unorm(out[3]) << 24) |
                           (v9x_ps11_unorm(out[0]) << 16) |
                           (v9x_ps11_unorm(out[1]) << 8) |
                           v9x_ps11_unorm(out[2]);
                } else {
                    ++killed;
                }
            } else {
                ++outside;
            }
            error = 0ul;
            if (want == V9X_RCS_GUARD || got == V9X_RCS_GUARD) {
                error = want == got ? 0ul : 256ul;
            } else {
                for (i = 0ul; i < 32ul; i += 8ul) {
                    DWORD p = (got >> i) & 0xfful;
                    DWORD q = (want >> i) & 0xfful;
                    DWORD diff = p > q ? p - q : q - p;

                    if (diff > error) {
                        error = diff;
                    }
                }
            }
            if (error > max_error && error != 256ul) {
                max_error = error;
            }
            if (error > 2ul) {
                ++bad;
                if (first_bad == 0xfffffffful) {
                    first_bad = (y << 16) | x;
                    first_got = got;
                    first_want = want;
                }
            }
        }
    }

#define V9X_PS11_KEY(suffix, value) \
    do { lstrcpyA(key, v->name); lstrcatA(key, suffix); \
         v9x_rcs_key(key, value); } while (0)
    V9X_PS11_KEY("Inside", inside);
    V9X_PS11_KEY("Outside", outside);
    V9X_PS11_KEY("NotJudged", unjudged);
    V9X_PS11_KEY("Killed", killed);
    V9X_PS11_KEY("Mismatches", bad);
    V9X_PS11_KEY("MaxChannelError", max_error);
    V9X_PS11_KEY("FirstBadYX", first_bad);
    V9X_PS11_KEY("FirstBadGot", first_got);
    V9X_PS11_KEY("FirstBadWant", first_want);
    V9X_PS11_KEY("Pixel_12_12", pixels[12ul * V9X_RCS_RT_SIDE + 12ul]);
    V9X_PS11_KEY("Pixel_24_24", pixels[24ul * V9X_RCS_RT_SIDE + 24ul]);
#undef V9X_PS11_KEY
    lstrcpyA(key, v->name);
    lstrcatA(key, "Verdict");
    v9x_rcs_text(key, inside == 0ul ? "no-pixels-judged" :
                      bad == 0ul ? "pass" : "mismatch");
}

/*
 * Phase F1b (/depth): one draw into target 0 with a D32_FLOAT depth
 * buffer in target 1's memory. The clear triangle covers the target at
 * z = 1.0 in black under ALWAYS; then A (z 0.5, red), B (0.25, green)
 * and C (0.75, blue) under LESS, in that order, all flat colours through
 * D's interpolating kernel. Vertices in texture 0's space, unused here.
 */
#define V9X_DEPTH_VERTICES  V9X_HSW_SHADE_TEXTURE(0)
#define V9X_DEPTH_TRIANGLES 4u

/* Quarter-pixel corners, depth as 1/4 steps (1.0 = 4), colour. */
static const long v9x_depth_x[V9X_DEPTH_TRIANGLES][3] = {
    { 0l, 512l, 0l }, { 16l, 240l, 16l }, { 80l, 248l, 80l },
    { 40l, 248l, 248l }
};
static const long v9x_depth_y[V9X_DEPTH_TRIANGLES][3] = {
    { 0l, 0l, 512l }, { 16l, 16l, 240l }, { 80l, 80l, 248l },
    { 120l, 120l, 248l }
};
static const long v9x_depth_z4[V9X_DEPTH_TRIANGLES] = { 4l, 2l, 1l, 3l };
static const DWORD v9x_depth_colour[V9X_DEPTH_TRIANGLES] = {
    0xff000000ul, 0xffff0000ul, 0xff00ff00ul, 0xff0000fful
};
/* The same as floats: x, y, z per corner. */
static const DWORD v9x_depth_float_xy[V9X_DEPTH_TRIANGLES][6] = {
    { 0ul, 0ul, 0x43000000ul, 0ul, 0ul, 0x43000000ul },
    { 0x40800000ul, 0x40800000ul, 0x42700000ul, 0x40800000ul,
      0x40800000ul, 0x42700000ul },
    { 0x41a00000ul, 0x41a00000ul, 0x42780000ul, 0x41a00000ul,
      0x41a00000ul, 0x42780000ul },
    { 0x41200000ul, 0x41f00000ul, 0x42780000ul, 0x41f00000ul,
      0x42780000ul, 0x42780000ul }
};
static const DWORD v9x_depth_float_z[V9X_DEPTH_TRIANGLES] = {
    0x3f800000ul, 0x3f000000ul, 0x3e800000ul, 0x3f400000ul
};
static const DWORD v9x_depth_float_rgb[V9X_DEPTH_TRIANGLES][3] = {
    { 0ul, 0ul, 0ul }, { 0x3f800000ul, 0ul, 0ul },
    { 0ul, 0x3f800000ul, 0ul }, { 0ul, 0ul, 0x3f800000ul }
};

static int v9x_depth_build(void)
{
    struct v9x_hsw_batch batch;
    struct v9x_hsw_check check;
    struct v9x_hsw_draw d;
    v9x_u32 rt[2];
    v9x_u32 used;
    v9x_u32 *at;
    DWORD t;
    DWORD k;

    rt[0] = V9X_RCS_RT0;
    rt[1] = V9X_RCS_RT1;
    if (v9x_intel_hsw_shade_state(v9x_rcs_image_at(V9X_RCS_STATE),
                                  V9X_RCS_STATE_BYTES / 4ul, V9X_RCS_STATE,
                                  rt, V9X_RCS_RT_SIDE, V9X_RCS_RT_SIDE,
                                  V9X_RCS_RT_PITCH, V9X_SHADE_ALPHA_REF) !=
            V9X_STATUS_OK ||
        v9x_intel_hsw_ps_kernel_interpolated(
            v9x_rcs_image_at(V9X_RCS_STATE + V9X_HSW_SHADE_KERNEL(0)),
            V9X_HSW_SHADE_KERNEL_BYTES / 4ul - 32ul, 4u, &used) !=
            V9X_STATUS_OK) {
        return 0;
    }
    at = v9x_rcs_image_at(V9X_RCS_STATE + V9X_DEPTH_VERTICES);
    for (t = 0ul; t < V9X_DEPTH_TRIANGLES; ++t) {
        for (k = 0ul; k < 3ul; ++k) {
            at[0] = v9x_depth_float_xy[t][k * 2ul];
            at[1] = v9x_depth_float_xy[t][k * 2ul + 1ul];
            at[2] = v9x_depth_float_z[t];
            at[3] = v9x_depth_float_rgb[t][0];
            at[4] = v9x_depth_float_rgb[t][1];
            at[5] = v9x_depth_float_rgb[t][2];
            at[6] = 0x3f800000ul;
            at += V9X_HSW_DEPTH_VERTEX_BYTES / 4u;
        }
    }

    d.binding_table = V9X_HSW_SHADE_BINDING_TABLE(0);
    d.kernel = V9X_HSW_SHADE_KERNEL(0);
    d.vertices = V9X_RCS_STATE + V9X_DEPTH_VERTICES;
    d.width = V9X_RCS_RT_SIDE;
    d.height = V9X_RCS_RT_SIDE;
    d.attributes = 1u;
    d.blend = 0ul;
    d.cc = 0ul;
    d.sampler = 0ul;
    d.depth_buffer = V9X_RCS_RT1;
    d.depth_clear = V9X_HSW_SHADE_DS_ALWAYS;
    d.depth_test = V9X_HSW_SHADE_DS_LESS;
    d.tl_vertices = 0u;
    d.vertex_count = 0ul;
    d.flat = 0u;
    d.depth_format = 0u;
    d.depth_pitch = 0ul;
    d.depth_only = 0u;
    d.scissor = 0u;
    d.tl_uv1 = 0u;
    d.indices = 0ul;
    d.index_count = 0ul;
    d.strip = 0u;
    d.cull = V9X_HSW_DRAW_CULL_NONE;
    d.alpha_test = 0u;
    v9x_intel_hsw_batch_init(&batch, v9x_rcs_image_at(V9X_RCS_BATCH_D1),
                             V9X_RCS_BATCH_BYTES / 4ul);
    if (v9x_intel_hsw_draw_workload(&batch, V9X_RCS_STATE,
                                    V9X_RCS_STATE_BYTES, &d,
                                    V9X_RCS_STATUS + 32ul,
                                    V9X_RCS_D1_CRUMB) != V9X_STATUS_OK ||
        v9x_intel_hsw_3d_check(batch.dw, batch.used, &check) !=
            V9X_STATUS_OK) {
        return 0;
    }
    v9x_rcs_key("DepthBatchDwords", batch.used);
    return 1;
}

static long v9x_depth_edge(DWORD t, DWORD a, DWORD b, long px, long py)
{
    return (v9x_depth_x[t][b] - v9x_depth_x[t][a]) *
               (py - v9x_depth_y[t][a]) -
           (v9x_depth_y[t][b] - v9x_depth_y[t][a]) *
               (px - v9x_depth_x[t][a]);
}

/* The reference: each triangle in order, covered centres pass when nearer
 * than the stored depth (the clear passes everywhere). A centre within
 * 1/64 pixel of any edge inside the target is not judged. */
static void v9x_depth_judge(void)
{
    const DWORD *pixels = v9x_rcs_out.rt[0];
    long area;
    long len;
    long dx;
    long dy;
    long e;
    long px;
    long py;
    long depth;
    DWORD want;
    DWORD got;
    DWORD x;
    DWORD y;
    DWORD t;
    DWORD i;
    DWORD judged = 0ul;
    DWORD unjudged = 0ul;
    DWORD bad = 0ul;
    DWORD seen[V9X_DEPTH_TRIANGLES];
    DWORD first_bad = 0xfffffffful;
    DWORD first_got = 0ul;
    DWORD first_want = 0ul;
    int in;
    int near_edge;
    char key[24];

    for (t = 0ul; t < V9X_DEPTH_TRIANGLES; ++t) {
        seen[t] = 0ul;
    }
    for (y = 0ul; y < V9X_RCS_RT_SIDE; ++y) {
        for (x = 0ul; x < V9X_RCS_RT_SIDE; ++x) {
            px = (long)x * 4l + 2l;
            py = (long)y * 4l + 2l;
            depth = 5l;
            want = V9X_RCS_GUARD;
            near_edge = 0;
            for (t = 0ul; t < V9X_DEPTH_TRIANGLES; ++t) {
                area = v9x_depth_edge(t, 0ul, 1ul, v9x_depth_x[t][2],
                                      v9x_depth_y[t][2]);
                in = 1;
                for (i = 0ul; i < 3ul; ++i) {
                    e = v9x_depth_edge(t, i, (i + 1ul) % 3ul, px, py);
                    dx = v9x_depth_x[t][(i + 1ul) % 3ul] - v9x_depth_x[t][i];
                    dy = v9x_depth_y[t][(i + 1ul) % 3ul] - v9x_depth_y[t][i];
                    len = v9x_isqrt(dx * dx + dy * dy);
                    if ((e < 0l ? -e : e) * 16l < len) {
                        near_edge = 1;
                    }
                    if ((area > 0l && e < 0l) || (area < 0l && e > 0l)) {
                        in = 0;
                    }
                }
                if (in && v9x_depth_z4[t] < depth) {
                    depth = v9x_depth_z4[t];
                    want = v9x_depth_colour[t];
                }
            }
            got = pixels[y * V9X_RCS_RT_SIDE + x];
            if (near_edge) {
                ++unjudged;
                continue;
            }
            ++judged;
            for (t = 0ul; t < V9X_DEPTH_TRIANGLES; ++t) {
                if (want == v9x_depth_colour[t]) {
                    ++seen[t];
                }
            }
            if (got != want) {
                ++bad;
                if (first_bad == 0xfffffffful) {
                    first_bad = (y << 16) | x;
                    first_got = got;
                    first_want = want;
                }
            }
        }
    }
    v9x_rcs_key("DepthJudged", judged);
    v9x_rcs_key("DepthNotJudged", unjudged);
    v9x_rcs_key("DepthMismatches", bad);
    for (t = 0ul; t < V9X_DEPTH_TRIANGLES; ++t) {
        lstrcpyA(key, "DepthExpectTri0");
        key[14] = (char)('0' + t);
        v9x_rcs_key(key, seen[t]);
    }
    v9x_rcs_key("DepthFirstBadYX", first_bad);
    v9x_rcs_key("DepthFirstBadGot", first_got);
    v9x_rcs_key("DepthFirstBadWant", first_want);
    v9x_rcs_key("DepthPixel_8_8", pixels[8ul * V9X_RCS_RT_SIDE + 8ul]);
    v9x_rcs_key("DepthPixel_30_30", pixels[30ul * V9X_RCS_RT_SIDE + 30ul]);
    v9x_rcs_key("DepthPixel_50_40", pixels[40ul * V9X_RCS_RT_SIDE + 50ul]);
    v9x_rcs_key("DepthPixel_2_62", pixels[62ul * V9X_RCS_RT_SIDE + 2ul]);
    v9x_rcs_text("DepthVerdict", bad == 0ul ? "pass" : "mismatch");
}

/*
 * Phase F2b (/depth16): a D16_UNORM buffer in target 1's memory, pitch
 * 128, filled by a depth-only draw (target 0's colour writes disabled, so
 * its guard must survive where the scene does not draw) of a full quad at
 * z 1.0 and a sub-rectangle [16,48) x [16,48) at 0.25 under ALWAYS; then
 * into target 0 under LESSEQUAL: A at z 0.5 red, A again at 0.5 green
 * (equal, so it passes), C at 0.75 blue. Fill vertices in texture 0's
 * space, scene vertices after them.
 */
#define V9X_DEPTH16_FILL_VERTICES V9X_HSW_SHADE_TEXTURE(0)
#define V9X_DEPTH16_SCENE_VERTICES (V9X_HSW_SHADE_TEXTURE(0) + 0x180ul)
#define V9X_DEPTH16_PITCH 128ul
#define V9X_DEPTH16_TRIANGLES 3u
#define V9X_DEPTH16_SUB_LO 16ul
#define V9X_DEPTH16_SUB_HI 48ul

/* Quarter-pixel corners of the scene and their z in quarters. */
static const long v9x_depth16_x[V9X_DEPTH16_TRIANGLES][3] = {
    { 16l, 240l, 16l }, { 16l, 240l, 16l }, { 40l, 248l, 248l }
};
static const long v9x_depth16_y[V9X_DEPTH16_TRIANGLES][3] = {
    { 16l, 16l, 240l }, { 16l, 16l, 240l }, { 120l, 120l, 248l }
};
static const long v9x_depth16_z4[V9X_DEPTH16_TRIANGLES] = { 2l, 2l, 3l };
static const DWORD v9x_depth16_colour[V9X_DEPTH16_TRIANGLES] = {
    0xffff0000ul, 0xff00ff00ul, 0xff0000fful
};
static const DWORD v9x_depth16_float_xy[V9X_DEPTH16_TRIANGLES][6] = {
    { 0x40800000ul, 0x40800000ul, 0x42700000ul, 0x40800000ul,
      0x40800000ul, 0x42700000ul },
    { 0x40800000ul, 0x40800000ul, 0x42700000ul, 0x40800000ul,
      0x40800000ul, 0x42700000ul },
    { 0x41200000ul, 0x41f00000ul, 0x42780000ul, 0x41f00000ul,
      0x42780000ul, 0x42780000ul }
};
static const DWORD v9x_depth16_float_z[V9X_DEPTH16_TRIANGLES] = {
    0x3f000000ul, 0x3f000000ul, 0x3f400000ul
};
static const DWORD v9x_depth16_float_rgb[V9X_DEPTH16_TRIANGLES][3] = {
    { 0x3f800000ul, 0ul, 0ul }, { 0ul, 0x3f800000ul, 0ul },
    { 0ul, 0ul, 0x3f800000ul }
};

/* One vertex of the 28-byte depth layout: x, y, z, then RGBA. */
static v9x_u32 *v9x_depth16_vertex(v9x_u32 *at, DWORD x, DWORD y, DWORD z,
                                   const DWORD *rgb)
{
    at[0] = x;
    at[1] = y;
    at[2] = z;
    at[3] = rgb != 0 ? rgb[0] : 0ul;
    at[4] = rgb != 0 ? rgb[1] : 0ul;
    at[5] = rgb != 0 ? rgb[2] : 0ul;
    at[6] = 0x3f800000ul;
    return at + V9X_HSW_DEPTH_VERTEX_BYTES / 4u;
}

/* A quad as two triangles, (x0,y0)-(x1,y1), at z. */
static v9x_u32 *v9x_depth16_quad(v9x_u32 *at, DWORD x0, DWORD y0, DWORD x1,
                                 DWORD y1, DWORD z)
{
    at = v9x_depth16_vertex(at, x0, y0, z, 0);
    at = v9x_depth16_vertex(at, x1, y0, z, 0);
    at = v9x_depth16_vertex(at, x0, y1, z, 0);
    at = v9x_depth16_vertex(at, x1, y0, z, 0);
    at = v9x_depth16_vertex(at, x1, y1, z, 0);
    return v9x_depth16_vertex(at, x0, y1, z, 0);
}

static void v9x_depth16_draw(struct v9x_hsw_draw *d, int fill)
{
    d->binding_table = V9X_HSW_SHADE_BINDING_TABLE(0);
    d->kernel = V9X_HSW_SHADE_KERNEL(0);
    d->vertices = V9X_RCS_STATE + (fill ? V9X_DEPTH16_FILL_VERTICES :
                                          V9X_DEPTH16_SCENE_VERTICES);
    d->width = V9X_RCS_RT_SIDE;
    d->height = V9X_RCS_RT_SIDE;
    d->attributes = 1u;
    d->blend = 0ul;
    d->cc = 0ul;
    d->sampler = 0ul;
    d->depth_buffer = V9X_RCS_RT1;
    d->depth_clear = 0ul;
    d->depth_test = fill ? V9X_HSW_SHADE_DS_ALWAYS : V9X_HSW_SHADE_DS_LEQUAL;
    d->tl_vertices = 0u;
    d->vertex_count = fill ? 12ul : 9ul;
    d->flat = 0u;
    d->depth_format = V9X_HSW_DEPTH_D16_UNORM;
    d->depth_pitch = V9X_DEPTH16_PITCH;
    d->depth_only = fill ? 1u : 0u;
    d->scissor = 0u;
    d->tl_uv1 = 0u;
    d->indices = 0ul;
    d->index_count = 0ul;
    d->strip = 0u;
    d->cull = V9X_HSW_DRAW_CULL_NONE;
    d->alpha_test = 0u;
}

static int v9x_depth16_build(void)
{
    struct v9x_hsw_batch batch;
    struct v9x_hsw_check check;
    struct v9x_hsw_draw d;
    v9x_u32 rt[2];
    v9x_u32 used;
    v9x_u32 *at;
    DWORD t;
    DWORD k;
    DWORD n;

    rt[0] = V9X_RCS_RT0;
    rt[1] = V9X_RCS_RT1;
    if (v9x_intel_hsw_shade_state(v9x_rcs_image_at(V9X_RCS_STATE),
                                  V9X_RCS_STATE_BYTES / 4ul, V9X_RCS_STATE,
                                  rt, V9X_RCS_RT_SIDE, V9X_RCS_RT_SIDE,
                                  V9X_RCS_RT_PITCH, V9X_SHADE_ALPHA_REF) !=
            V9X_STATUS_OK ||
        v9x_intel_hsw_ps_kernel_interpolated(
            v9x_rcs_image_at(V9X_RCS_STATE + V9X_HSW_SHADE_KERNEL(0)),
            V9X_HSW_SHADE_KERNEL_BYTES / 4ul - 32ul, 4u, &used) !=
            V9X_STATUS_OK) {
        return 0;
    }
    /* 0, 64, 16 and 48 pixels as floats; z 1.0 and 0.25. */
    at = v9x_rcs_image_at(V9X_RCS_STATE + V9X_DEPTH16_FILL_VERTICES);
    at = v9x_depth16_quad(at, 0ul, 0ul, 0x42800000ul, 0x42800000ul,
                          0x3f800000ul);
    (void)v9x_depth16_quad(at, 0x41800000ul, 0x41800000ul, 0x42400000ul,
                           0x42400000ul, 0x3e800000ul);
    at = v9x_rcs_image_at(V9X_RCS_STATE + V9X_DEPTH16_SCENE_VERTICES);
    for (t = 0ul; t < V9X_DEPTH16_TRIANGLES; ++t) {
        for (k = 0ul; k < 3ul; ++k) {
            at = v9x_depth16_vertex(at, v9x_depth16_float_xy[t][k * 2ul],
                                    v9x_depth16_float_xy[t][k * 2ul + 1ul],
                                    v9x_depth16_float_z[t],
                                    v9x_depth16_float_rgb[t]);
        }
    }
    for (n = 0ul; n < 2ul; ++n) {
        v9x_depth16_draw(&d, n == 0ul);
        v9x_intel_hsw_batch_init(
            &batch,
            v9x_rcs_image_at(n == 0ul ? V9X_RCS_BATCH_D1 : V9X_RCS_BATCH_D2),
            V9X_RCS_BATCH_BYTES / 4ul);
        if (v9x_intel_hsw_draw_workload(
                &batch, V9X_RCS_STATE, V9X_RCS_STATE_BYTES, &d,
                V9X_RCS_STATUS + (n == 0ul ? 32ul : 48ul),
                n == 0ul ? V9X_RCS_D1_CRUMB : V9X_RCS_D2_CRUMB) !=
                V9X_STATUS_OK ||
            v9x_intel_hsw_3d_check(batch.dw, batch.used, &check) !=
                V9X_STATUS_OK) {
            return 0;
        }
        v9x_rcs_key(n == 0ul ? "FillBatchDwords" : "SceneBatchDwords",
                    batch.used);
    }
    return 1;
}

static long v9x_depth16_edge(DWORD t, DWORD a, DWORD b, long px, long py)
{
    return (v9x_depth16_x[t][b] - v9x_depth16_x[t][a]) *
               (py - v9x_depth16_y[t][a]) -
           (v9x_depth16_y[t][b] - v9x_depth16_y[t][a]) *
               (px - v9x_depth16_x[t][a]);
}

/* The reference: the fill (1.0, the sub-rectangle 0.25), then each
 * triangle in order passing where its z is at most the stored depth.
 * Centres within 1/64 pixel of a triangle edge are not judged; the fill's
 * edges lie on whole pixels and never cross a centre. */
static void v9x_depth16_judge(void)
{
    const DWORD *pixels = v9x_rcs_out.rt[0];
    long area;
    long len;
    long dx;
    long dy;
    long e;
    long depth;
    DWORD want;
    DWORD got;
    DWORD x;
    DWORD y;
    DWORD t;
    DWORD i;
    DWORD judged = 0ul;
    DWORD unjudged = 0ul;
    DWORD bad = 0ul;
    DWORD hidden = 0ul;
    DWORD seen[V9X_DEPTH16_TRIANGLES];
    DWORD first_bad = 0xfffffffful;
    DWORD first_got = 0ul;
    DWORD first_want = 0ul;
    int in;
    int near_edge;
    char key[24];

    for (t = 0ul; t < V9X_DEPTH16_TRIANGLES; ++t) {
        seen[t] = 0ul;
    }
    for (y = 0ul; y < V9X_RCS_RT_SIDE; ++y) {
        for (x = 0ul; x < V9X_RCS_RT_SIDE; ++x) {
            long px = (long)x * 4l + 2l;
            long py = (long)y * 4l + 2l;

            depth = x >= V9X_DEPTH16_SUB_LO && x < V9X_DEPTH16_SUB_HI &&
                    y >= V9X_DEPTH16_SUB_LO && y < V9X_DEPTH16_SUB_HI ? 1l : 4l;
            want = V9X_RCS_GUARD;
            near_edge = 0;
            for (t = 0ul; t < V9X_DEPTH16_TRIANGLES; ++t) {
                area = v9x_depth16_edge(t, 0ul, 1ul, v9x_depth16_x[t][2],
                                        v9x_depth16_y[t][2]);
                in = 1;
                for (i = 0ul; i < 3ul; ++i) {
                    e = v9x_depth16_edge(t, i, (i + 1ul) % 3ul, px, py);
                    dx = v9x_depth16_x[t][(i + 1ul) % 3ul] -
                         v9x_depth16_x[t][i];
                    dy = v9x_depth16_y[t][(i + 1ul) % 3ul] -
                         v9x_depth16_y[t][i];
                    len = v9x_isqrt(dx * dx + dy * dy);
                    if ((e < 0l ? -e : e) * 16l < len) {
                        near_edge = 1;
                    }
                    if ((area > 0l && e < 0l) || (area < 0l && e > 0l)) {
                        in = 0;
                    }
                }
                if (in && v9x_depth16_z4[t] <= depth) {
                    depth = v9x_depth16_z4[t];
                    want = v9x_depth16_colour[t];
                } else if (in) {
                    ++hidden;
                }
            }
            got = pixels[y * V9X_RCS_RT_SIDE + x];
            if (near_edge) {
                ++unjudged;
                continue;
            }
            ++judged;
            for (t = 0ul; t < V9X_DEPTH16_TRIANGLES; ++t) {
                if (want == v9x_depth16_colour[t]) {
                    ++seen[t];
                }
            }
            if (got != want) {
                ++bad;
                if (first_bad == 0xfffffffful) {
                    first_bad = (y << 16) | x;
                    first_got = got;
                    first_want = want;
                }
            }
        }
    }
    v9x_rcs_key("Depth16Judged", judged);
    v9x_rcs_key("Depth16NotJudged", unjudged);
    v9x_rcs_key("Depth16Mismatches", bad);
    v9x_rcs_key("Depth16HiddenCoverages", hidden);
    for (t = 0ul; t < V9X_DEPTH16_TRIANGLES; ++t) {
        lstrcpyA(key, "Depth16ExpectTri0");
        key[16] = (char)('0' + t);
        v9x_rcs_key(key, seen[t]);
    }
    v9x_rcs_key("Depth16FirstBadYX", first_bad);
    v9x_rcs_key("Depth16FirstBadGot", first_got);
    v9x_rcs_key("Depth16FirstBadWant", first_want);
    v9x_rcs_key("Depth16Pixel_8_8", pixels[8ul * V9X_RCS_RT_SIDE + 8ul]);
    v9x_rcs_key("Depth16Pixel_24_24", pixels[24ul * V9X_RCS_RT_SIDE + 24ul]);
    v9x_rcs_key("Depth16Pixel_50_40", pixels[40ul * V9X_RCS_RT_SIDE + 50ul]);
    v9x_rcs_key("Depth16Pixel_40_50", pixels[50ul * V9X_RCS_RT_SIDE + 40ul]);
    v9x_rcs_text("Depth16Verdict", bad == 0ul ? "pass" : "mismatch");
}

static void v9x_rcs_publish(int draw)
{
    char key[16];
    DWORD index;
    DWORD seen;

    v9x_rcs_key("Status", v9x_rcs_out.status);
    v9x_rcs_key("Stage", v9x_rcs_out.stage);
    v9x_rcs_key("BadPte", v9x_rcs_out.bad_pte);
    v9x_rcs_key("CpuReadback", v9x_rcs_out.cpu_readback);
    v9x_rcs_key("AckBefore", v9x_rcs_out.ack_before);
    v9x_rcs_key("PollsToAck", v9x_rcs_out.polls_ack);
    v9x_rcs_key("GfxMode", v9x_rcs_out.gfx_mode);
    v9x_rcs_key("MiMode", v9x_rcs_out.mi_mode);
    v9x_rcs_key("Instpm", v9x_rcs_out.instpm);
    v9x_rcs_key("CtlBefore", v9x_rcs_out.ctl_before);
    v9x_rcs_key("StartReadback", v9x_rcs_out.start_rb);
    v9x_rcs_key("CtlReadback", v9x_rcs_out.ctl_rb);
    v9x_rcs_key("HeadReadback", v9x_rcs_out.head_rb);
    v9x_rcs_key("TailReadback", v9x_rcs_out.tail_rb);
    v9x_rcs_key("SegmentsDone", v9x_rcs_out.segs_done);
    for (index = 0ul; index < v9x_rcs_in.segments; ++index) {
        lstrcpyA(key, "Polls1");
        key[5] = (char)('1' + index);
        v9x_rcs_key(key, v9x_rcs_out.polls[index]);
        lstrcpyA(key, "Head1");
        key[4] = (char)('1' + index);
        v9x_rcs_key(key, v9x_rcs_out.heads[index]);
    }
    v9x_rcs_key("Acthd", v9x_rcs_out.acthd);
    v9x_rcs_key("Ipeir", v9x_rcs_out.ipeir);
    v9x_rcs_key("Ipehr", v9x_rcs_out.ipehr);
    v9x_rcs_key("Instdone", v9x_rcs_out.instdone);
    v9x_rcs_key("Bbaddr", v9x_rcs_out.bbaddr);
    v9x_rcs_key("Eir", v9x_rcs_out.eir);
    v9x_rcs_key("CtlAfter", v9x_rcs_out.ctl_after);
    v9x_rcs_key("StartAfter", v9x_rcs_out.start_after);
    v9x_rcs_key("HeadAfter", v9x_rcs_out.head_after);
    v9x_rcs_key("TailAfter", v9x_rcs_out.tail_after);
    v9x_rcs_key("PollsToRelease", v9x_rcs_out.polls_release);
    v9x_rcs_key("AckAfter", v9x_rcs_out.ack_after);
    for (index = 0ul; index < V9X_RCS_PAGES; ++index) {
        lstrcpyA(key, "Pte0");
        key[3] = v9x_hex_digit(index);
        v9x_rcs_key(key, v9x_rcs_out.ptes[index]);
    }
    for (index = 0ul; index < 16ul; ++index) {
        lstrcpyA(key, "StatusPage0");
        key[10] = v9x_hex_digit(index);
        v9x_rcs_key(key, v9x_rcs_out.status_page[index]);
    }

    /* One verdict per store, in the order the engine meets them. */
    seen = 0ul;
    if (v9x_rcs_out.status_page[0] == V9X_RCS_STORE_RING) {
        seen |= 1ul;
    }
    if (v9x_rcs_out.status_page[2] == V9X_RCS_STORE_BATCH) {
        seen |= 2ul;
    }
    if (v9x_rcs_out.status_page[3] == V9X_RCS_STORE_RETURN) {
        seen |= 4ul;
    }
    if (v9x_rcs_out.status_page[4] == V9X_RCS_BREADCRUMB &&
        v9x_rcs_out.status_page[5] == 0ul) {
        seen |= 8ul;
    }
    if (v9x_rcs_out.status_page[6] == V9X_RCS_STORE_AFTER) {
        seen |= 16ul;
    }
    if (v9x_rcs_out.status_page[8] == V9X_RCS_D1_CRUMB &&
        v9x_rcs_out.status_page[9] == 0ul) {
        seen |= 32ul;
    }
    if (v9x_rcs_out.status_page[10] == V9X_RCS_D1_AFTER) {
        seen |= 64ul;
    }
    if (v9x_rcs_out.status_page[12] == V9X_RCS_D2_CRUMB &&
        v9x_rcs_out.status_page[13] == 0ul) {
        seen |= 128ul;
    }
    if (v9x_rcs_out.status_page[14] == V9X_RCS_D2_AFTER) {
        seen |= 256ul;
    }
    v9x_rcs_key("StoresSeen", seen);
    v9x_rcs_text("Forcewake",
        (v9x_rcs_out.status & V9X_RCS_ST_BORROWED) != 0ul ?
            "borrowed-from-driver" :
        (v9x_rcs_out.status & V9X_RCS_ST_REQUESTED) != 0ul ? "requested" :
            "none");
    v9x_rcs_text("Verdict",
        (seen & 31ul) != 31ul ?
            ((seen & 1ul) == 0ul ? "ring-store-missing" :
             (seen & 6ul) != 6ul ? "batch-not-run" :
             (seen & 8ul) == 0ul ? "breadcrumb-missing" :
                                   "after-store-missing") :
        !draw ? "init-workload-ran" :
        (seen & 96ul) != 96ul ? "draw1-did-not-complete" :
        draw == V9X_DEPTH_MODE ? "depth-draw-completed" :
        (seen & 384ul) != 384ul ? "draw2-did-not-complete" :
                                  "both-draws-completed");
    if (draw == 1) {
        v9x_rcs_judge(0ul, 0);
        v9x_rcs_judge(1ul, 1);
    } else if (draw == V9X_DEPTH_MODE) {
        v9x_depth_judge();
    } else if (draw == V9X_DEPTH16_MODE) {
        v9x_depth16_judge();
    } else if (draw >= V9X_PS11_MODE) {
        v9x_ps11_judge(0ul, (DWORD)(draw - V9X_PS11_MODE) * 2ul);
        v9x_ps11_judge(1ul, (DWORD)(draw - V9X_PS11_MODE) * 2ul + 1ul);
    } else if (draw >= 2) {
        v9x_shade_judge(0ul, (DWORD)(draw - 2) * 2ul);
        v9x_shade_judge(1ul, (DWORD)(draw - 2) * 2ul + 1ul);
    }
}

static void v9x_rcs_run(int draw)
{
    HANDLE device;
    DWORD returned;
    DWORD live;
    BOOL ok;

    v9x_rcs_section = draw >= V9X_PS11_MODE ? "Ps11" :
                      draw == V9X_DEPTH16_MODE ? "Depth16" :
                      draw == V9X_DEPTH_MODE ? "Depth" :
                      draw >= 2 ? "Shade" : draw ? "Draw" : "Rcs";
    WritePrivateProfileStringA(v9x_rcs_section, 0, 0, V9X_HSWMM_PATH);
    live = v9x_live_reserve();
    v9x_rcs_region = live != 0ul ? live + V9X_INTEL_HSW_RESERVE_BYTES :
                                   V9X_RCS_LEGACY;
    v9x_rcs_in.base = v9x_config_read(0x10ul) & V9X_INTEL_HSW_GTTMMADR_MASK;
    v9x_rcs_in.aperture = v9x_config_read(0x18ul) & 0xfffffff0ul;
    v9x_rcs_in.bdsm = v9x_config_read(V9X_INTEL_HSW_CFG_BDSM);
    v9x_rcs_in.offset = V9X_RCS_OFFSET;
    v9x_rcs_key("LiveReserve", live);
    v9x_rcs_key("Aperture", v9x_rcs_in.aperture);
    v9x_rcs_key("Offset", v9x_rcs_in.offset);
    if (!v9x_rcs_build(draw)) {
        v9x_rcs_text("Result", "COMMANDS-REFUSED");
        return;
    }
    v9x_rcs_key("Segment1Dwords", v9x_rcs_in.seg_dwords[0]);
    v9x_rcs_key("Segment2Dwords", v9x_rcs_in.seg_dwords[1]);
    v9x_rcs_key("Segment3Dwords", v9x_rcs_in.seg_dwords[2]);
    v9x_rcs_key("Segment4Dwords", v9x_rcs_in.seg_dwords[3]);

    device = CreateFileA(V9X_HSWMM_VXD, 0, 0, 0, CREATE_NEW,
                         FILE_FLAG_DELETE_ON_CLOSE, 0);
    if (device == INVALID_HANDLE_VALUE) {
        v9x_rcs_text("Result", "VXD-LOAD-FAILED");
        return;
    }
    ok = DeviceIoControl(device, V9X_RCS_DIOC, &v9x_rcs_in,
                         sizeof(v9x_rcs_in), &v9x_rcs_out,
                         sizeof(v9x_rcs_out), &returned, 0);
    if (!ok) {
        v9x_rcs_key("DiocError", GetLastError());
    }
    CloseHandle(device);
    if (!ok || returned != sizeof(v9x_rcs_out) ||
        v9x_rcs_out.magic != V9X_RCS_MAGIC) {
        v9x_rcs_key("DiocOk", (DWORD)ok);
        v9x_rcs_key("DiocReturned", returned);
        v9x_rcs_key("DiocMagic", v9x_rcs_out.magic);
        v9x_rcs_text("Result", "DIOC-FAILED");
        return;
    }
    v9x_rcs_publish(draw);
    v9x_rcs_text("Result", "COMPLETE");
}

static DWORD v9x_config_read(DWORD offset)
{
    DWORD saved;
    DWORD value;

    saved = v9x_inpd(V9X_PCI_ADDRESS);
    v9x_outpd(V9X_PCI_ADDRESS, V9X_IGD_CONFIG | (offset & 0xfcul));
    value = v9x_inpd(V9X_PCI_DATA);
    v9x_outpd(V9X_PCI_ADDRESS, saved);
    return value;
}

static void v9x_hex(char *text, DWORD value, int digits)
{
    static const char hex[] = "0123456789ABCDEF";
    int index;

    for (index = 0; index < digits; ++index) {
        text[index] = hex[(value >> ((digits - 1 - index) * 4)) & 15ul];
    }
    text[digits] = '\0';
}

static void v9x_key(const char *section, const char *key, DWORD value)
{
    char text[12];

    v9x_hex(text, value, 8);
    WritePrivateProfileStringA(section, key, text, V9X_HSWMM_PATH);
}

static void v9x_offset_key(char *key, const char *prefix, DWORD offset)
{
    lstrcpyA(key, prefix);
    v9x_hex(key + lstrlenA(prefix), offset, 6);
}

static void v9x_add(DWORD offset)
{
    DWORD index;

    for (index = 0ul; index < v9x_request.count; ++index) {
        if (v9x_request.offsets[index] == offset) {
            return;
        }
    }
    if (v9x_request.count < V9X_HSWMM_OFFSET_MAX) {
        v9x_request.offsets[v9x_request.count++] = offset;
    }
}

static void v9x_publish_mmio(void)
{
    char key[24];
    char text[24];
    DWORD index;
    DWORD named;

    for (index = 0ul; index < v9x_result.accepted; ++index) {
        v9x_offset_key(key, "R", v9x_result.offsets[index]);
        v9x_hex(text, v9x_result.first[index], 8);
        if (v9x_result.second[index] != v9x_result.first[index]) {
            text[8] = ',';
            v9x_hex(text + 9, v9x_result.second[index], 8);
        }
        WritePrivateProfileStringA("Mmio", key, text, V9X_HSWMM_PATH);
    }
    for (named = 0ul; named < sizeof(v9x_named) / sizeof(v9x_named[0]);
         ++named) {
        v9x_offset_key(key, "Name.", v9x_named[named].offset);
        WritePrivateProfileStringA("Mmio", key, v9x_named[named].name,
                                   V9X_HSWMM_PATH);
    }
}

/*
 * The head of the GTT against stolen memory. The BIOS maps the VBE
 * framebuffer through the aperture, so entry 0 onward should be valid and
 * point at consecutive pages from BDSM; how far that run goes, and where it
 * breaks, is the inventory Phase 3 needs before it places a ring.
 */
static void v9x_publish_gtt(DWORD bdsm)
{
    struct v9x_intel_hsw_pte pte;
    char key[16];
    DWORD index;
    DWORD run;
    DWORD stolen_run;
    DWORD expect;
    DWORD valid;

    for (index = 0ul; index < V9X_HSWMM_GTT_RAW; ++index) {
        lstrcpyA(key, "Entry");
        v9x_hex(key + 5, index, 4);
        v9x_key("Gtt", key, v9x_result.gtt[index]);
    }

    run = 0ul;
    stolen_run = 0ul;
    valid = 0ul;
    expect = bdsm & V9X_INTEL_HSW_BASE_MASK;
    for (index = 0ul; index < V9X_HSWMM_GTT_COPY; ++index) {
        v9x_intel_hsw_decode_pte(v9x_result.gtt[index], &pte);
        if (pte.valid != 0u) {
            ++valid;
        }
        if (run == index && pte.valid != 0u) {
            ++run;
            if (stolen_run + 1ul == run && pte.physical_high == 0u &&
                pte.physical_low == expect) {
                ++stolen_run;
                expect += V9X_INTEL_HSW_PAGE_BYTES;
            }
        }
    }
    v9x_key("Gtt", "CopiedEntries", V9X_HSWMM_GTT_COPY);
    v9x_key("Gtt", "ValidInCopy", valid);
    v9x_key("Gtt", "ValidRunFromZero", run);
    v9x_key("Gtt", "StolenRunFromZero", stolen_run);
    v9x_key("Gtt", "StolenBase", bdsm & V9X_INTEL_HSW_BASE_MASK);
    v9x_intel_hsw_decode_pte(v9x_result.gtt[0], &pte);
    v9x_key("Gtt", "Entry0Cache", pte.cache);
}

/* True if the command line carries the switch, case-insensitively. */
static int v9x_has_switch(const char *name)
{
    const char *line;
    int length;
    int at;
    int index;
    char a;
    char b;

    line = GetCommandLineA();
    length = lstrlenA(name);
    for (at = 0; line[at] != '\0'; ++at) {
        for (index = 0; index < length; ++index) {
            a = line[at + index];
            b = name[index];
            if (a >= 'A' && a <= 'Z') {
                a = (char)(a - 'A' + 'a');
            }
            if (a != b) {
                break;
            }
        }
        if (index == length) {
            return 1;
        }
    }
    return 0;
}

static void v9x_publish_forcewake(void)
{
    const char *outcome;
    DWORD status;

    status = v9x_result.status;
    v9x_key("Forcewake", "AckBefore", v9x_result.fw_ack_before);
    v9x_key("Forcewake", "PollsToAck", v9x_result.fw_polls_to_ack);
    v9x_key("Forcewake", "AckAwake", v9x_result.fw_ack_awake);
    v9x_key("Forcewake", "RequestAwake", v9x_result.fw_request_awake);
    v9x_key("Forcewake", "PollsToRelease", v9x_result.fw_polls_to_release);
    v9x_key("Forcewake", "AckAfter", v9x_result.fw_ack_after);
    if ((status & V9X_HSWMM_ST_FW_ALREADY_HELD) != 0ul) {
        outcome = "already-held-nothing-written";
    } else if ((status & V9X_HSWMM_ST_FW_ACK_TIMEOUT) != 0ul) {
        outcome = "never-acknowledged";
    } else if ((status & V9X_HSWMM_ST_FW_ACKED) != 0ul) {
        outcome = "acknowledged";
    } else {
        outcome = "not-requested";
    }
    WritePrivateProfileStringA("Forcewake", "Request", outcome,
                               V9X_HSWMM_PATH);
    if ((status & V9X_HSWMM_ST_FW_REQUESTED) != 0ul) {
        WritePrivateProfileStringA("Forcewake", "Release",
            (status & V9X_HSWMM_ST_FW_RELEASED) != 0ul ? "released" :
            "release-not-acknowledged", V9X_HSWMM_PATH);
    }
}

/*
 * /stolen: Phase 0 of docs\plans\intel-haswell-heap-beyond-16-mib.md. One
 * DIOC 5 call; the layouts match hsw_mmio_probe.asm's HSW_SL_* definitions.
 * Stolen memory's size comes from GGC, not from VBE's figure, which counts
 * the top megabyte the B1 run could not write. The writes run from 16 MiB,
 * where today's heap ends, to the top of stolen memory, and pass over the
 * MiB that holds the driver's live reserve.
 */
#define V9X_STOLEN_DIOC       5u
#define V9X_STOLEN_MAGIC      0x4c545348ul
#define V9X_STOLEN_TESTS_MAX  128u
#define V9X_STOLEN_TEST_FROM  0x01000000ul
#define V9X_STOLEN_TEST_SPAN  0x04000000ul
#define V9X_STOLEN_ST_TESTED  0x00000008ul

static struct v9x_stolen_request {
    DWORD base;
    DWORD aperture;
    DWORD bdsm;
    DWORD pages;
    DWORD test_from;
    DWORD test_to;
    DWORD skip_from;
    DWORD skip_to;
} v9x_stolen_in;

static struct v9x_stolen_result {
    DWORD magic;
    DWORD status;
    DWORD reserved_reg;
    DWORD walked;
    DWORD linear;
    DWORD first_bad;
    DWORD first_bad_pte;
    DWORD invalid;
    DWORD past_stolen;
    DWORD last_pte;
    DWORD tests;
    DWORD passed;
    DWORD igd_id;
    DWORD spare[3];
    DWORD test[V9X_STOLEN_TESTS_MAX][4];
} v9x_stolen_out;

typedef char v9x_stolen_layout_matches[
    offsetof(struct v9x_stolen_result, test) == 64u &&
    sizeof(struct v9x_stolen_request) == 32u ? 1 : -1];

static void v9x_stolen_key(const char *key, DWORD value)
{
    v9x_key("Stolen", key, value);
}

static void v9x_stolen_publish(void)
{
    char key[8];
    char text[40];
    DWORD index;
    DWORD part;
    DWORD first_failed;
    DWORD *test;

    v9x_stolen_key("Status", v9x_stolen_out.status);
    v9x_stolen_key("IgdId", v9x_stolen_out.igd_id);
    v9x_stolen_key("Reg1082C0", v9x_stolen_out.reserved_reg);
    v9x_stolen_key("PtesWalked", v9x_stolen_out.walked);
    v9x_stolen_key("PtesLinear", v9x_stolen_out.linear);
    v9x_stolen_key("PtesInvalid", v9x_stolen_out.invalid);
    v9x_stolen_key("FirstNonLinear", v9x_stolen_out.first_bad);
    v9x_stolen_key("FirstNonLinearPte", v9x_stolen_out.first_bad_pte);
    v9x_stolen_key("LastStolenPte", v9x_stolen_out.last_pte);
    v9x_stolen_key("PtePastStolen", v9x_stolen_out.past_stolen);
    if ((v9x_stolen_out.status & V9X_STOLEN_ST_TESTED) == 0ul) {
        return;
    }
    v9x_stolen_key("Tests", v9x_stolen_out.tests);
    v9x_stolen_key("TestsPassed", v9x_stolen_out.passed);

    /* Each point as offset,old,pattern readback,readback after restore. */
    first_failed = v9x_stolen_in.test_to;
    for (index = 0ul; index < v9x_stolen_out.tests &&
                      index < V9X_STOLEN_TESTS_MAX; ++index) {
        test = v9x_stolen_out.test[index];
        for (part = 0ul; part < 4ul; ++part) {
            v9x_hex(text + part * 9ul, test[part], 8);
            text[part * 9ul + 8ul] = part == 3ul ? '\0' : ',';
        }
        lstrcpyA(key, "T");
        v9x_hex(key + 1, index, 3);
        WritePrivateProfileStringA("Stolen", key, text, V9X_HSWMM_PATH);
        if (first_failed == v9x_stolen_in.test_to &&
            (test[2] != (0x5a5aa5a5ul ^ test[0]) || test[3] != test[1])) {
            first_failed = test[0];
        }
    }
    v9x_stolen_key("FirstFailedOffset", first_failed);
}

static void v9x_stolen_run(void)
{
    struct v9x_intel_hsw_ggc ggc;
    HANDLE device;
    DWORD returned;
    DWORD ggc_word;
    BOOL ok;

    WritePrivateProfileStringA("Stolen", 0, 0, V9X_HSWMM_PATH);
    ggc_word = v9x_config_read(V9X_INTEL_HSW_CFG_GGC) & 0xfffful;
    v9x_stolen_key("Ggc", ggc_word);
    if (v9x_intel_hsw_decode_ggc((v9x_u16)ggc_word, &ggc) != V9X_STATUS_OK) {
        WritePrivateProfileStringA("Stolen", "Result", "GGC-UNDECODED",
                                   V9X_HSWMM_PATH);
        return;
    }
    v9x_stolen_key("Gms", ggc.gms);
    v9x_stolen_key("StolenBytes", ggc.stolen_bytes);
    v9x_stolen_key("GttStolenBytes", ggc.gtt_stolen_bytes);

    v9x_stolen_in.base = v9x_config_read(0x10ul) &
                         V9X_INTEL_HSW_GTTMMADR_MASK;
    v9x_stolen_in.aperture = v9x_config_read(0x18ul) & 0xfffffff0ul;
    v9x_stolen_in.bdsm = v9x_config_read(V9X_INTEL_HSW_CFG_BDSM);
    v9x_stolen_in.pages = ggc.stolen_bytes / V9X_INTEL_HSW_PAGE_BYTES;
    v9x_stolen_in.test_from = V9X_STOLEN_TEST_FROM;
    v9x_stolen_in.test_to = ggc.stolen_bytes;
    if (v9x_stolen_in.test_to > V9X_STOLEN_TEST_FROM + V9X_STOLEN_TEST_SPAN) {
        v9x_stolen_in.test_to = V9X_STOLEN_TEST_FROM + V9X_STOLEN_TEST_SPAN;
    }
    if (v9x_stolen_in.test_to < V9X_STOLEN_TEST_FROM) {
        v9x_stolen_in.test_to = V9X_STOLEN_TEST_FROM;
    }
    /* The live reserve and the probe region after it, or the fallback
     * reserve with its ring off. */
    v9x_stolen_in.skip_from = v9x_live_reserve();
    if (v9x_stolen_in.skip_from == 0ul) {
        v9x_stolen_in.skip_from = V9X_INTEL_HSW_FALLBACK_RESERVE_OFFSET;
    }
    v9x_stolen_in.skip_to = v9x_stolen_in.skip_from +
                            V9X_INTEL_HSW_RESERVE_BYTES +
                            V9X_INTEL_HSW_PROBE_REGION_BYTES;
    v9x_stolen_key("Base", v9x_stolen_in.base);
    v9x_stolen_key("Aperture", v9x_stolen_in.aperture);
    v9x_stolen_key("Bdsm", v9x_stolen_in.bdsm);
    v9x_stolen_key("TestFrom", v9x_stolen_in.test_from);
    v9x_stolen_key("TestTo", v9x_stolen_in.test_to);
    v9x_stolen_key("SkipFrom", v9x_stolen_in.skip_from);
    v9x_stolen_key("SkipTo", v9x_stolen_in.skip_to);

    device = CreateFileA(V9X_HSWMM_VXD, 0, 0, 0, CREATE_NEW,
                         FILE_FLAG_DELETE_ON_CLOSE, 0);
    if (device == INVALID_HANDLE_VALUE) {
        WritePrivateProfileStringA("Stolen", "Result", "VXD-LOAD-FAILED",
                                   V9X_HSWMM_PATH);
        return;
    }
    ok = DeviceIoControl(device, V9X_STOLEN_DIOC, &v9x_stolen_in,
                         sizeof(v9x_stolen_in), &v9x_stolen_out,
                         sizeof(v9x_stolen_out), &returned, 0);
    CloseHandle(device);
    if (!ok || returned != sizeof(v9x_stolen_out) ||
        v9x_stolen_out.magic != V9X_STOLEN_MAGIC) {
        WritePrivateProfileStringA("Stolen", "Result", "DIOC-FAILED",
                                   V9X_HSWMM_PATH);
        return;
    }
    v9x_stolen_publish();
    WritePrivateProfileStringA("Stolen", "Result", "COMPLETE",
                               V9X_HSWMM_PATH);
}

/*
 * /rps: the render clock, requested and actual, sampled over time. Read
 * only: DIOC 1 without the forcewake flag, so nothing on the device is
 * written. The driver holds forcewake while it is open, so the GT answers;
 * with the driver closed these read zero (the Phase A finding), and the
 * summary says so rather than decode zeros as a clock.
 *
 * The question (2026-11-14): no Velocity9x module writes RPNSWREQ or
 * programs RPS, so the GT runs at whatever request the BIOS left. Whether
 * that is RPn or something near RP0 under load was never measured.
 *
 * Every address and field here is i915's (i915_reg.h: GEN6_RPNSWREQ with
 * HSW_FREQUENCY at 31:24, GEN6_RPSTAT1 with HSW_CAGF at 13:7, GEN6_RP_*,
 * GEN6_GT_GFX_RC6, the MCHBAR mirror at 140000h for GEN6_RP_STATE_CAP and
 * GEN6_GT_PERF_STATUS, GEN6_PMIIR); the public HSW PRM names few of them.
 * The 50 MHz unit is i915's GT_FREQUENCY_MULTIPLIER for Haswell.
 */
#define V9X_RPS_SAMPLES       120ul
#define V9X_RPS_INTERVAL_MS   250ul
#define V9X_RPS_MHZ_UNIT      50ul
#define V9X_RPS_RPNSWREQ      0x0a008ul
#define V9X_RPS_INT_LIMITS    0x0a014ul
#define V9X_RPS_RPSTAT1       0x0a01cul
#define V9X_RPS_RP_CONTROL    0x0a024ul
#define V9X_RPS_UP_THRESHOLD  0x0a02cul
#define V9X_RPS_DOWN_THRESHOLD 0x0a030ul
#define V9X_RPS_CUR_UP_EI     0x0a050ul
#define V9X_RPS_CUR_UP        0x0a054ul
#define V9X_RPS_CUR_DOWN_EI   0x0a05cul
#define V9X_RPS_CUR_DOWN      0x0a060ul
#define V9X_RPS_UP_EI         0x0a068ul
#define V9X_RPS_DOWN_EI       0x0a06cul
#define V9X_RPS_RC_CONTROL    0x0a090ul
#define V9X_RPS_RC_STATE      0x0a094ul
#define V9X_RPS_PMIMR         0x44024ul
#define V9X_RPS_PMIIR         0x44028ul
#define V9X_RPS_PMIER         0x4402cul
#define V9X_RPS_RC6_RESIDENCY 0x138108ul
#define V9X_RPS_PERF_STATUS   0x145948ul
#define V9X_RPS_STATE_CAP     0x145998ul
#define V9X_RPS_REQ_SHIFT     24
#define V9X_RPS_REQ_MASK      0xfful
#define V9X_RPS_CAGF_SHIFT    7
#define V9X_RPS_CAGF_MASK     0x7ful

static const DWORD v9x_rps_offsets[] = {
    V9X_RPS_RPNSWREQ, V9X_RPS_INT_LIMITS, V9X_RPS_RPSTAT1,
    V9X_RPS_RP_CONTROL, V9X_RPS_UP_THRESHOLD, V9X_RPS_DOWN_THRESHOLD,
    V9X_RPS_CUR_UP_EI, V9X_RPS_CUR_UP, V9X_RPS_CUR_DOWN_EI,
    V9X_RPS_CUR_DOWN, V9X_RPS_UP_EI, V9X_RPS_DOWN_EI, V9X_RPS_RC_CONTROL,
    V9X_RPS_RC_STATE, V9X_RPS_PMIMR, V9X_RPS_PMIIR, V9X_RPS_PMIER,
    V9X_RPS_RC6_RESIDENCY, V9X_RPS_PERF_STATUS, V9X_RPS_STATE_CAP
};

#define V9X_RPS_OFFSET_COUNT \
    (sizeof(v9x_rps_offsets) / sizeof(v9x_rps_offsets[0]))

/* Raw per sample: RPNSWREQ, RPSTAT1, RC6 residency, the current up and down
 * evaluation intervals and busy counts, and the pending PM interrupts that
 * a turbo driver would service and nothing here does. */
static const DWORD v9x_rps_sample_raw[] = {
    V9X_RPS_RPNSWREQ, V9X_RPS_RPSTAT1, V9X_RPS_RC6_RESIDENCY,
    V9X_RPS_CUR_UP_EI, V9X_RPS_CUR_UP, V9X_RPS_CUR_DOWN_EI,
    V9X_RPS_CUR_DOWN, V9X_RPS_PMIIR
};

#define V9X_RPS_SAMPLE_RAW_COUNT \
    (sizeof(v9x_rps_sample_raw) / sizeof(v9x_rps_sample_raw[0]))

/* The value read for `offset` in the last capture (its first read). */
static DWORD v9x_rps_value(DWORD offset)
{
    DWORD index;

    for (index = 0ul; index < v9x_result.accepted; ++index) {
        if (v9x_result.offsets[index] == offset) {
            return v9x_result.first[index];
        }
    }
    return 0ul;
}

/* Decimal, for the MHz figures a reader compares with a datasheet. */
static void v9x_dec(char *text, DWORD value)
{
    char reversed[12];
    int length;
    int index;

    length = 0;
    do {
        reversed[length++] = (char)('0' + (int)(value % 10ul));
        value /= 10ul;
    } while (value != 0ul);
    for (index = 0; index < length; ++index) {
        text[index] = reversed[length - 1 - index];
    }
    text[length] = '\0';
}

static void v9x_rps_dec_key(const char *key, DWORD value)
{
    char text[12];

    v9x_dec(text, value);
    WritePrivateProfileStringA("Rps", key, text, V9X_HSWMM_PATH);
}

static int v9x_rps_capture(HANDLE device)
{
    DWORD returned;
    BOOL ok;

    ok = DeviceIoControl(device, V9X_HSWMM_CAPTURE, &v9x_request,
                         sizeof(v9x_request), &v9x_result,
                         sizeof(v9x_result), &returned, 0);
    return ok && returned == sizeof(v9x_result) &&
           v9x_result.magic == V9X_HSWMM_MAGIC &&
           (v9x_result.status & V9X_HSWMM_ST_SNAPSHOT_TAKEN) != 0ul;
}

static void v9x_rps_run(void)
{
    HANDLE device;
    DWORD index;
    DWORD sample;
    DWORD start;
    DWORD requested;
    DWORD actual;
    DWORD cap;
    DWORD actual_min;
    DWORD actual_max;
    DWORD requested_min;
    DWORD requested_max;
    DWORD actual_sum;
    DWORD awake;
    char key[8];
    char text[120];
    char *at;

    WritePrivateProfileStringA("Rps", 0, 0, V9X_HSWMM_PATH);
    v9x_request.base = v9x_config_read(0x10ul) & V9X_INTEL_HSW_GTTMMADR_MASK;
    v9x_request.flags = 0ul;
    v9x_request.count = 0ul;
    for (index = 0ul; index < V9X_RPS_OFFSET_COUNT; ++index) {
        v9x_add(v9x_rps_offsets[index]);
    }

    device = CreateFileA(V9X_HSWMM_VXD, 0, 0, 0, CREATE_NEW,
                         FILE_FLAG_DELETE_ON_CLOSE, 0);
    if (device == INVALID_HANDLE_VALUE) {
        WritePrivateProfileStringA("Rps", "Result", "VXD-LOAD-FAILED",
                                   V9X_HSWMM_PATH);
        return;
    }

    /* The fixed registers once, from the first capture. */
    if (!v9x_rps_capture(device)) {
        CloseHandle(device);
        v9x_key("Rps", "Status", v9x_result.status);
        v9x_key("Rps", "RefusedOffset", v9x_result.refused_offset);
        WritePrivateProfileStringA("Rps", "Result", "NO-SNAPSHOT",
                                   V9X_HSWMM_PATH);
        return;
    }
    for (index = 0ul; index < v9x_result.accepted; ++index) {
        v9x_offset_key(key, "R", v9x_result.offsets[index]);
        v9x_key("Rps", key, v9x_result.first[index]);
    }
    cap = v9x_rps_value(V9X_RPS_STATE_CAP);
    v9x_rps_dec_key("Rp0Mhz", (cap & 0xfful) * V9X_RPS_MHZ_UNIT);
    v9x_rps_dec_key("Rp1Mhz", ((cap >> 8) & 0xfful) * V9X_RPS_MHZ_UNIT);
    v9x_rps_dec_key("RpnMhz", ((cap >> 16) & 0xfful) * V9X_RPS_MHZ_UNIT);
    v9x_rps_dec_key("IntervalMs", V9X_RPS_INTERVAL_MS);

    /*
     * Each sample: ms since the first, requested MHz, actual MHz, then the
     * raw registers of v9x_rps_sample_raw. A sample whose RPSTAT1 reads zero
     * is a GT out of forcewake, not a 0 MHz clock, and is left out of the
     * summary.
     */
    actual_min = 0xfffffffful;
    actual_max = 0ul;
    requested_min = 0xfffffffful;
    requested_max = 0ul;
    actual_sum = 0ul;
    awake = 0ul;
    start = GetTickCount();
    for (sample = 0ul; sample < V9X_RPS_SAMPLES; ++sample) {
        if (sample != 0ul) {
            Sleep(V9X_RPS_INTERVAL_MS);
            if (!v9x_rps_capture(device)) {
                break;
            }
        }
        requested = ((v9x_rps_value(V9X_RPS_RPNSWREQ) >> V9X_RPS_REQ_SHIFT) &
                     V9X_RPS_REQ_MASK) * V9X_RPS_MHZ_UNIT;
        actual = ((v9x_rps_value(V9X_RPS_RPSTAT1) >> V9X_RPS_CAGF_SHIFT) &
                  V9X_RPS_CAGF_MASK) * V9X_RPS_MHZ_UNIT;
        if (v9x_rps_value(V9X_RPS_RPSTAT1) != 0ul) {
            ++awake;
            actual_sum += actual;
            if (actual < actual_min) {
                actual_min = actual;
            }
            if (actual > actual_max) {
                actual_max = actual;
            }
            if (requested < requested_min) {
                requested_min = requested;
            }
            if (requested > requested_max) {
                requested_max = requested;
            }
        }

        at = text;
        v9x_dec(at, GetTickCount() - start);
        at += lstrlenA(at);
        *at++ = ',';
        v9x_dec(at, requested);
        at += lstrlenA(at);
        *at++ = ',';
        v9x_dec(at, actual);
        at += lstrlenA(at);
        for (index = 0ul; index < V9X_RPS_SAMPLE_RAW_COUNT; ++index) {
            *at++ = ',';
            v9x_hex(at, v9x_rps_value(v9x_rps_sample_raw[index]), 8);
            at += 8;
        }
        lstrcpyA(key, "S");
        v9x_dec(key + 1, sample);
        WritePrivateProfileStringA("Rps", key, text, V9X_HSWMM_PATH);
    }
    CloseHandle(device);

    v9x_rps_dec_key("Samples", sample);
    v9x_rps_dec_key("SamplesAwake", awake);
    if (awake == 0ul) {
        WritePrivateProfileStringA("Rps", "Result", "GT-ASLEEP",
                                   V9X_HSWMM_PATH);
        return;
    }
    v9x_rps_dec_key("RequestedMhzMin", requested_min);
    v9x_rps_dec_key("RequestedMhzMax", requested_max);
    v9x_rps_dec_key("ActualMhzMin", actual_min);
    v9x_rps_dec_key("ActualMhzMax", actual_max);
    v9x_rps_dec_key("ActualMhzMean", actual_sum / awake);
    WritePrivateProfileStringA("Rps", "Result", "COMPLETE", V9X_HSWMM_PATH);
}

/*
 * /rpsreq:XX: one render clock request, XX in hex 50 MHz units, through
 * DIOC 6 (hsw_mmio_probe.asm's HSW_DIOC_RPS has what it refuses). A write
 * to the GPU: the request stands until the next write or reset, and the
 * driver does not put it back.
 */
#define V9X_RPS_SET_DIOC      6u
#define V9X_RPS_SET_MAGIC     0x52505348ul
#define V9X_RPS_SET_OPTION    "/rpsreq:"
#define V9X_RPS_ST_GRANTED    0x00000020ul

static struct v9x_rps_set_request {
    DWORD base;
    DWORD request;
} v9x_rps_set_in;

static struct v9x_rps_set_result {
    DWORD magic;
    DWORD status;
    DWORD igd_id;
    DWORD ack;
    DWORD cap;
    DWORD request_before;
    DWORD stat_before;
    DWORD request_after;
    DWORD stat_after;
    DWORD polls;
    DWORD spare[6];
} v9x_rps_set_out;

typedef char v9x_rps_set_layout_matches[
    sizeof(struct v9x_rps_set_result) == 64u &&
    sizeof(struct v9x_rps_set_request) == 8u ? 1 : -1];

/* The two hex digits after /rpsreq:, or 0 if absent or malformed. */
static DWORD v9x_rps_set_units(void)
{
    const char *line;
    DWORD units;
    int at;
    int index;
    int length;
    char digit;

    line = GetCommandLineA();
    length = lstrlenA(V9X_RPS_SET_OPTION);
    for (at = 0; line[at] != '\0'; ++at) {
        for (index = 0; index < length; ++index) {
            digit = line[at + index];
            if (digit >= 'A' && digit <= 'Z') {
                digit = (char)(digit - 'A' + 'a');
            }
            if (digit != V9X_RPS_SET_OPTION[index]) {
                break;
            }
        }
        if (index != length) {
            continue;
        }
        units = 0ul;
        for (index = 0; index < 2; ++index) {
            digit = line[at + length + index];
            units <<= 4;
            if (digit >= '0' && digit <= '9') {
                units |= (DWORD)(digit - '0');
            } else if (digit >= 'a' && digit <= 'f') {
                units |= (DWORD)(digit - 'a' + 10);
            } else if (digit >= 'A' && digit <= 'F') {
                units |= (DWORD)(digit - 'A' + 10);
            } else {
                return 0ul;
            }
        }
        return units;
    }
    return 0ul;
}

static void v9x_rps_set_run(DWORD units)
{
    HANDLE device;
    DWORD returned;
    BOOL ok;

    WritePrivateProfileStringA("RpsSet", 0, 0, V9X_HSWMM_PATH);
    v9x_rps_set_in.base = v9x_config_read(0x10ul) &
                          V9X_INTEL_HSW_GTTMMADR_MASK;
    v9x_rps_set_in.request = units << V9X_RPS_REQ_SHIFT;
    v9x_key("RpsSet", "Request", v9x_rps_set_in.request);
    v9x_rps_dec_key("RequestMhz", units * V9X_RPS_MHZ_UNIT);
    if (units == 0ul) {
        WritePrivateProfileStringA("RpsSet", "Result", "BAD-OPTION",
                                   V9X_HSWMM_PATH);
        return;
    }

    device = CreateFileA(V9X_HSWMM_VXD, 0, 0, 0, CREATE_NEW,
                         FILE_FLAG_DELETE_ON_CLOSE, 0);
    if (device == INVALID_HANDLE_VALUE) {
        WritePrivateProfileStringA("RpsSet", "Result", "VXD-LOAD-FAILED",
                                   V9X_HSWMM_PATH);
        return;
    }
    ok = DeviceIoControl(device, V9X_RPS_SET_DIOC, &v9x_rps_set_in,
                         sizeof(v9x_rps_set_in), &v9x_rps_set_out,
                         sizeof(v9x_rps_set_out), &returned, 0);
    CloseHandle(device);
    if (!ok || returned != sizeof(v9x_rps_set_out) ||
        v9x_rps_set_out.magic != V9X_RPS_SET_MAGIC) {
        WritePrivateProfileStringA("RpsSet", "Result", "DIOC-FAILED",
                                   V9X_HSWMM_PATH);
        return;
    }
    v9x_key("RpsSet", "Status", v9x_rps_set_out.status);
    v9x_key("RpsSet", "IgdId", v9x_rps_set_out.igd_id);
    v9x_key("RpsSet", "ForcewakeAck", v9x_rps_set_out.ack);
    v9x_key("RpsSet", "RpStateCap", v9x_rps_set_out.cap);
    v9x_key("RpsSet", "RpnswreqBefore", v9x_rps_set_out.request_before);
    v9x_key("RpsSet", "Rpstat1Before", v9x_rps_set_out.stat_before);
    v9x_key("RpsSet", "RpnswreqAfter", v9x_rps_set_out.request_after);
    v9x_key("RpsSet", "Rpstat1After", v9x_rps_set_out.stat_after);
    v9x_key("RpsSet", "Polls", v9x_rps_set_out.polls);
    v9x_rps_dec_key("ActualMhzAfter",
                    ((v9x_rps_set_out.stat_after >> V9X_RPS_CAGF_SHIFT) &
                     V9X_RPS_CAGF_MASK) * V9X_RPS_MHZ_UNIT);
    WritePrivateProfileStringA("RpsSet", "Result",
        (v9x_rps_set_out.status & V9X_RPS_ST_GRANTED) != 0ul ? "GRANTED" :
        "NOT-GRANTED", V9X_HSWMM_PATH);
}

/*
 * /pipesrc:XXXXXXXX: PIPE_SRCSZ_A through DIOC 7 (hsw_mmio_probe.asm's
 * HSW_DIOC_PIPESRC has what it refuses), eight hex digits; 00000000 only
 * reads. A test aid for the driver's HSW_PIPE_SOURCE write path
 * (docs\issues\2026-11-18-haswell-vga-1080p-pipe-source-left-at-native.md):
 * it puts the source where the VBIOS once left it, and the driver's next
 * engine open should put it back. Results in [PipeSource].
 */
#define V9X_PIPESRC_DIOC      7u
#define V9X_PIPESRC_MAGIC     0x50495053ul
#define V9X_PIPESRC_OPTION    "/pipesrc:"
#define V9X_PIPESRC_WRITTEN   0x00000008ul
#define V9X_PIPESRC_FITTER_ON 0x00000004ul

static struct v9x_pipesrc_request {
    DWORD base;
    DWORD value;
} v9x_pipesrc_in;

static struct v9x_pipesrc_result {
    DWORD magic;
    DWORD status;
    DWORD igd_id;
    DWORD pf_ctl;
    DWORD htotal;
    DWORD vtotal;
    DWORD before;
    DWORD after;
    DWORD spare[8];
} v9x_pipesrc_out;

typedef char v9x_pipesrc_layout_matches[
    sizeof(struct v9x_pipesrc_result) == 64u &&
    sizeof(struct v9x_pipesrc_request) == 8u ? 1 : -1];

/* The eight hex digits after /pipesrc: into *value; zero if absent or
 * malformed. */
static int v9x_pipesrc_value(DWORD *value)
{
    const char *line = GetCommandLineA();
    int length = lstrlenA(V9X_PIPESRC_OPTION);
    int at;
    int index;
    char digit;

    for (at = 0; line[at] != '\0'; ++at) {
        for (index = 0; index < length; ++index) {
            digit = line[at + index];
            if (digit >= 'A' && digit <= 'Z') {
                digit = (char)(digit - 'A' + 'a');
            }
            if (digit != V9X_PIPESRC_OPTION[index]) {
                break;
            }
        }
        if (index != length) {
            continue;
        }
        *value = 0ul;
        for (index = 0; index < 8; ++index) {
            digit = line[at + length + index];
            *value <<= 4;
            if (digit >= '0' && digit <= '9') {
                *value |= (DWORD)(digit - '0');
            } else if (digit >= 'a' && digit <= 'f') {
                *value |= (DWORD)(digit - 'a' + 10);
            } else if (digit >= 'A' && digit <= 'F') {
                *value |= (DWORD)(digit - 'A' + 10);
            } else {
                return 0;
            }
        }
        return 1;
    }
    return 0;
}

static void v9x_pipesrc_run(void)
{
    HANDLE device;
    DWORD returned;
    BOOL ok;

    WritePrivateProfileStringA("PipeSource", 0, 0, V9X_HSWMM_PATH);
    if (!v9x_pipesrc_value(&v9x_pipesrc_in.value)) {
        WritePrivateProfileStringA("PipeSource", "Result", "BAD-OPTION",
                                   V9X_HSWMM_PATH);
        return;
    }
    v9x_pipesrc_in.base = v9x_config_read(0x10ul) &
                          V9X_INTEL_HSW_GTTMMADR_MASK;
    v9x_key("PipeSource", "Request", v9x_pipesrc_in.value);
    device = CreateFileA(V9X_HSWMM_VXD, 0, 0, 0, CREATE_NEW,
                         FILE_FLAG_DELETE_ON_CLOSE, 0);
    if (device == INVALID_HANDLE_VALUE) {
        WritePrivateProfileStringA("PipeSource", "Result", "VXD-LOAD-FAILED",
                                   V9X_HSWMM_PATH);
        return;
    }
    ok = DeviceIoControl(device, V9X_PIPESRC_DIOC, &v9x_pipesrc_in,
                         sizeof(v9x_pipesrc_in), &v9x_pipesrc_out,
                         sizeof(v9x_pipesrc_out), &returned, 0);
    CloseHandle(device);
    if (!ok || returned != sizeof(v9x_pipesrc_out) ||
        v9x_pipesrc_out.magic != V9X_PIPESRC_MAGIC) {
        WritePrivateProfileStringA("PipeSource", "Result", "DIOC-FAILED",
                                   V9X_HSWMM_PATH);
        return;
    }
    v9x_key("PipeSource", "Status", v9x_pipesrc_out.status);
    v9x_key("PipeSource", "IgdId", v9x_pipesrc_out.igd_id);
    v9x_key("PipeSource", "PfCtlA", v9x_pipesrc_out.pf_ctl);
    v9x_key("PipeSource", "HtotalA", v9x_pipesrc_out.htotal);
    v9x_key("PipeSource", "VtotalA", v9x_pipesrc_out.vtotal);
    v9x_key("PipeSource", "SrcszBefore", v9x_pipesrc_out.before);
    v9x_key("PipeSource", "SrcszAfter", v9x_pipesrc_out.after);
    WritePrivateProfileStringA("PipeSource", "Result",
        (v9x_pipesrc_out.status & V9X_PIPESRC_WRITTEN) != 0ul ? "WRITTEN" :
        (v9x_pipesrc_out.status & V9X_PIPESRC_FITTER_ON) != 0ul ? "READ" :
        "FITTER-OFF-NOT-WRITTEN", V9X_HSWMM_PATH);
}

void __stdcall V9xHswMmioEntry(void)
{
    HANDLE device;
    DWORD returned;
    DWORD bar0;
    DWORD bdsm;
    DWORD offset;
    DWORD index;
    BOOL ok;
    int forcewake;

    forcewake = v9x_has_switch("/forcewake");

    CreateDirectoryA(V9X_DIAG_DIR, 0);
    WritePrivateProfileStringA("Report", 0, 0, V9X_HSWMM_PATH);
    WritePrivateProfileStringA("Mmio", 0, 0, V9X_HSWMM_PATH);
    WritePrivateProfileStringA("Gtt", 0, 0, V9X_HSWMM_PATH);
    WritePrivateProfileStringA("Forcewake", 0, 0, V9X_HSWMM_PATH);
    WritePrivateProfileStringA("Report", "Tool", "V9XHSWMM", V9X_HSWMM_PATH);
    WritePrivateProfileStringA("Report", "Build", V9X_BUILD_ID,
                               V9X_HSWMM_PATH);
    WritePrivateProfileStringA("Report", "Access",
                               forcewake ? "mmio-read-plus-forcewake" :
                               "mmio-read-only", V9X_HSWMM_PATH);
    WritePrivateProfileStringA("Report", "Result", "INCOMPLETE",
                               V9X_HSWMM_PATH);
    WritePrivateProfileStringA(0, 0, 0, V9X_HSWMM_PATH);

    /* /bcs is Phase B1 alone: no snapshot around it. */
    if (v9x_has_switch("/bcs")) {
        WritePrivateProfileStringA("Report", "Access", "bcs-ring-phase-b1",
                                   V9X_HSWMM_PATH);
        v9x_bcs_run();
        WritePrivateProfileStringA("Report", "Result", "COMPLETE",
                                   V9X_HSWMM_PATH);
        WritePrivateProfileStringA(0, 0, 0, V9X_HSWMM_PATH);
        ExitProcess(0u);
    }

    /* /pipesrc:XXXXXXXX: pipe A's source size alone. */
    if (v9x_has_switch(V9X_PIPESRC_OPTION)) {
        WritePrivateProfileStringA("Report", "Access", "pipe-source-write",
                                   V9X_HSWMM_PATH);
        v9x_pipesrc_run();
        WritePrivateProfileStringA("Report", "Result", "COMPLETE",
                                   V9X_HSWMM_PATH);
        WritePrivateProfileStringA(0, 0, 0, V9X_HSWMM_PATH);
        ExitProcess(0u);
    }

    /* /rpsreq:XX writes one clock request; tested before /rps, which it
     * contains. */
    if (v9x_has_switch(V9X_RPS_SET_OPTION)) {
        WritePrivateProfileStringA("Report", "Access", "rps-request-write",
                                   V9X_HSWMM_PATH);
        v9x_rps_set_run(v9x_rps_set_units());
        WritePrivateProfileStringA("Report", "Result", "COMPLETE",
                                   V9X_HSWMM_PATH);
        WritePrivateProfileStringA(0, 0, 0, V9X_HSWMM_PATH);
        ExitProcess(0u);
    }

    /* /rps samples the render clock alone, read only. */
    if (v9x_has_switch("/rps")) {
        WritePrivateProfileStringA("Report", "Access", "mmio-read-only-rps",
                                   V9X_HSWMM_PATH);
        v9x_rps_run();
        WritePrivateProfileStringA("Report", "Result", "COMPLETE",
                                   V9X_HSWMM_PATH);
        WritePrivateProfileStringA(0, 0, 0, V9X_HSWMM_PATH);
        ExitProcess(0u);
    }

    /* /stolen is the heap plan's Phase 0 alone. */
    if (v9x_has_switch("/stolen")) {
        WritePrivateProfileStringA("Report", "Access",
                                   "stolen-layout-heap-phase-0",
                                   V9X_HSWMM_PATH);
        v9x_stolen_run();
        WritePrivateProfileStringA("Report", "Result", "COMPLETE",
                                   V9X_HSWMM_PATH);
        WritePrivateProfileStringA(0, 0, 0, V9X_HSWMM_PATH);
        ExitProcess(0u);
    }

    /* /flip:N is Phase F3 alone: N bytes per pixel at the desktop.
     * /flipasync:N the same with DISP_ASYNC_FLIP set around the move. */
    for (index = 1ul; index <= 4ul; index *= 2ul) {
        char option[8];
        char async_option[16];

        lstrcpyA(option, "/flip:1");
        option[6] = (char)('0' + index);
        lstrcpyA(async_option, "/flipasync:1");
        async_option[11] = (char)('0' + index);
        if (v9x_has_switch(async_option)) {
            WritePrivateProfileStringA("Report", "Access",
                                       "plane-flip-async", V9X_HSWMM_PATH);
            v9x_flip_run(index, V9X_FLIP_ASYNC);
            WritePrivateProfileStringA("Report", "Result", "COMPLETE",
                                       V9X_HSWMM_PATH);
            WritePrivateProfileStringA(0, 0, 0, V9X_HSWMM_PATH);
            ExitProcess(0u);
        }
        if (v9x_has_switch(option)) {
            WritePrivateProfileStringA("Report", "Access",
                                       "plane-flip-phase-f3", V9X_HSWMM_PATH);
            v9x_flip_run(index, 0ul);
            WritePrivateProfileStringA("Report", "Result", "COMPLETE",
                                       V9X_HSWMM_PATH);
            WritePrivateProfileStringA(0, 0, 0, V9X_HSWMM_PATH);
            ExitProcess(0u);
        }
    }

    /* /rcs is Phase C alone, /draw Phase D, /shade:N Phase E, likewise. */
    if (v9x_has_switch("/rcs") || v9x_has_switch("/draw") ||
        v9x_has_switch("/shade:") || v9x_has_switch("/depth") ||
        v9x_has_switch("/ps11:")) {
        int mode = v9x_has_switch("/draw") ? 1 :
                   v9x_has_switch("/depth16") ? V9X_DEPTH16_MODE :
                   v9x_has_switch("/depth") ? V9X_DEPTH_MODE : 0;

        for (index = 0ul; index < 6ul; ++index) {
            char option[9];

            lstrcpyA(option, "/shade:0");
            option[7] = (char)('0' + index);
            if (v9x_has_switch(option)) {
                mode = 2 + (int)index;
            }
        }
        for (index = 0ul; index < (DWORD)V9X_PS11_RUNS; ++index) {
            char option[8];

            lstrcpyA(option, "/ps11:0");
            option[6] = (char)('0' + index);
            if (v9x_has_switch(option)) {
                mode = V9X_PS11_MODE + (int)index;
            }
        }
        WritePrivateProfileStringA("Report", "Access",
                                   mode >= V9X_PS11_MODE ?
                                       "rcs-ps11-step-5a" :
                                   mode == V9X_DEPTH16_MODE ?
                                       "rcs-depth16-phase-f2b" :
                                   mode == V9X_DEPTH_MODE ?
                                       "rcs-depth-phase-f1b" :
                                   mode >= 2 ? "rcs-shade-phase-e" :
                                   mode == 1 ? "rcs-draw-phase-d" :
                                               "rcs-ring-phase-c",
                                   V9X_HSWMM_PATH);
        v9x_rcs_run(mode);
        WritePrivateProfileStringA("Report", "Result", "COMPLETE",
                                   V9X_HSWMM_PATH);
        WritePrivateProfileStringA(0, 0, 0, V9X_HSWMM_PATH);
        ExitProcess(0u);
    }

    /* GTTMMADR low dword; the VxD refuses a base above 4 GB by alignment
     * and the high dword is published for the record. */
    bar0 = v9x_config_read(0x10ul);
    v9x_key("Report", "Bar0", bar0);
    v9x_key("Report", "Bar0High", v9x_config_read(0x14ul));
    bdsm = v9x_config_read(V9X_INTEL_HSW_CFG_BDSM);
    v9x_key("Report", "Bdsm", bdsm);

    v9x_request.base = bar0 & V9X_INTEL_HSW_GTTMMADR_MASK;
    v9x_request.flags = forcewake ? V9X_HSWMM_FORCEWAKE : 0ul;
    v9x_request.count = 0ul;
    for (offset = V9X_RCS_BLOCK_BASE;
         offset < V9X_RCS_BLOCK_BASE + V9X_RCS_BLOCK_BYTES; offset += 4ul) {
        v9x_add(offset);
    }
    for (offset = V9X_PALETTE_BASE;
         offset < V9X_PALETTE_BASE + V9X_PALETTE_BYTES;
         offset += V9X_PALETTE_STEP) {
        v9x_add(offset);
    }
    for (index = 0ul; index < sizeof(v9x_named) / sizeof(v9x_named[0]);
         ++index) {
        v9x_add(v9x_named[index].offset);
    }

    device = CreateFileA(V9X_HSWMM_VXD, 0, 0, 0, CREATE_NEW,
                         FILE_FLAG_DELETE_ON_CLOSE, 0);
    if (device == INVALID_HANDLE_VALUE) {
        WritePrivateProfileStringA("Report", "Result", "VXD-LOAD-FAILED",
                                   V9X_HSWMM_PATH);
        v9x_key("Report", "LoadError", GetLastError());
        ExitProcess(2u);
    }
    ok = DeviceIoControl(device, V9X_HSWMM_CAPTURE, &v9x_request,
                         sizeof(v9x_request), &v9x_result,
                         sizeof(v9x_result), &returned, 0);
    CloseHandle(device);
    if (!ok || returned != sizeof(v9x_result) ||
        v9x_result.magic != V9X_HSWMM_MAGIC) {
        WritePrivateProfileStringA("Report", "Result", "DIOC-FAILED",
                                   V9X_HSWMM_PATH);
        v9x_key("Report", "Returned", returned);
        ExitProcess(3u);
    }

    v9x_key("Report", "Status", v9x_result.status);
    v9x_key("Report", "IgdId", v9x_result.igd_id);
    v9x_key("Report", "Base", v9x_result.base);
    v9x_key("Report", "Accepted", v9x_result.accepted);
    v9x_key("Report", "RefusedOffset", v9x_result.refused_offset);
    v9x_key("Report", "GttValidWhole", v9x_result.gtt_valid);

    if ((v9x_result.status & V9X_HSWMM_ST_SNAPSHOT_TAKEN) != 0ul) {
        v9x_publish_mmio();
    }
    if (forcewake) {
        v9x_publish_forcewake();
    }
    if ((v9x_result.status & V9X_HSWMM_ST_GTT_READ) != 0ul) {
        v9x_publish_gtt(bdsm);
    }

    WritePrivateProfileStringA("Report", "Result",
        (v9x_result.status & V9X_HSWMM_ST_SNAPSHOT_TAKEN) != 0ul ?
        "COMPLETE" : "NO-SNAPSHOT", V9X_HSWMM_PATH);
    WritePrivateProfileStringA(0, 0, 0, V9X_HSWMM_PATH);
    ExitProcess(0u);
}
