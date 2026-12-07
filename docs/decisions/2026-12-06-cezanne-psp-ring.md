# Cezanne PSP: the secure OS takes a GPCOM ring from Windows 98 and gives it back

Date: 2026-12-06. Machine: M-VEYK4N (Cezanne 1002:1638, ReBIOS, Windows
98 SE), ati package's tier-0 Cezanne row (branch `cezanne-native`),
boots 59 and 60. Plan: [ati-cezanne-psp-loading.md](../plans/ati-cezanne-psp-loading.md)
Phases 0 and 1.

## Phase 0: no ring before we start, a heartbeat, the SDMA image

`V9XRNAU` now also reads MP0 C2PMSG_65-67. Two reads 58 s apart, boot 59
([1](../probe/2026-12-02-cezanne-audio-m-veyk4n/V9XRNAU-b59-psp1.INI),
[2](../probe/2026-12-02-cezanne-audio-m-veyk4n/V9XRNAU-b59-psp2.INI)):
C2PMSG_64 80000000h (response flag, status 0), C2PMSG_65-67 and 69-71
all 0: no KM ring, no write pointer. C2PMSG_33 80000000h, C2PMSG_35/36
FFFFFFFFh, C2PMSG_58/59 0011027Bh, all unchanged. C2PMSG_81 counted from
EBB77h to EF2DCh, about 240 a second, and started lower than boot 58's
value: a heartbeat that restarts with the machine, as Linux's "sign of
life" test assumes.

`green_sardine_sdma.bin` from linux-firmware (git.kernel.org, fetched
2026-12-06; WHENCE: "Licence: Redistributable. See LICENSE.amdgpu for
details", the same LICENSE.amdgpu, SHA-256 5728725...2eee, that
Carrizo's microcode carries): 17,408 bytes, SHA-256
`cba8658ea950a99115ca46ee88c9622240632a0ca1731abbcd18b6d9be9e09de`;
common_firmware_header v1.0, IP 4.1, ucode_version 28h, a 4300h-byte
(17,152) payload at offset 100h, crc32 F76ABAB2h; the SDMA v1 fields
after the 20h-byte common header: ucode_feature_version 29h,
ucode_change_version 0, jt_offset 1000h, jt_size 40h. Kept in
`build\external\cezanne\firmware` (not committed). The other green_sardine
images and a header host test come with Phase 2's generator.

## Phase 1: the ring

`V9XRNPS.EXE` + `RNPS.VXD` (new: `tools\diag\renoir_psp_ring*.{asm,c}`,
`scripts\build-renoir-psp-ring.ps1`). A fixed sequence, no caller
registers: refuse unless 1002:1638 with a 64-bit BAR0 below 4 GiB and a
32-bit BAR5, an FB base that is neither 0 nor all ones, and C2PMSG_64's
ready flag; zero 12 KiB of the carve-out at offset 72 MiB through BAR0;
derive the ring's GPU address from MMHUB's MC_VM_FB_LOCATION_BASE; then
Linux's `psp_v12_0_ring_create` without the IH reroute (C2PMSG_69/70 =
address, 71 = 1000h, 64 = 20000h, ~20 ms of register reads, poll) and
`psp_v12_0_ring_stop` (64 = 30000h, wait, poll).

Boot 60 (the owner had restarted at about 03:32 UTC), 03:46 UTC, owner
warned and present
([V9XRNPS-b60-ring.INI](../probe/2026-12-02-cezanne-audio-m-veyk4n/V9XRNPS-b60-ring.INI)):

| | Value |
| --- | --- |
| FB_LOCATION_BASE | F400h, so the ring at GPU F4_0480_0000 |
| C2PMSG_64 before | 80000000h |
| After INIT_GPCOM_RING | 80020000h on the first poll after the wait: response flag, status 0 (Linux's test, `& 8000FFFFh == 80000000h`, passes); C2PMSG_69/70/71 hold 04800000h / F4h / 1000h; write pointer 0 |
| After DESTROY_RINGS | 80030000h on the first poll |
| C2PMSG_81 | still counting (101EDEh to 101F68h) |
| Status | 509h: mapped, created, destroyed |

The machine kept answering; nothing reported by the owner during it.

## What it shows

The PSP's secure OS accepts a kernel-mode ring from Windows 98 at a
carve-out address and releases it, with no interrupt rerouting. The
first unknown of the plan is answered. Not yet shown: that the PSP reads
the ring and commands (no frame was written; the ring and fence read 0
afterwards, as zeroed), the TMR, or any firmware load. That is Phase 2.

## Reported by the owner the same evening (not from these probes)

On the ati tier-0 row, against the vbe package: DxDiag's DirectDraw test
runs slower and its white square flickers (fine on vbe); one short
"kernel error" window like a rundll fault around 03:39 UTC, cause
unknown; no sound from DOS programs. Recorded against Phase 1 of the
parent plan; not investigated.

## Phase 2, first half: the TMR and SDMA0's microcode through the ring

RNPS gained mode 2 (`V9XRNPS sdma FILE`): after the same ring create,
two commands in Linux's `psp_ring_cmd_submit` form: a 64-byte frame at
the PSP's write pointer (C2PMSG_67, in dwords), the 1024-byte command at
ring + 4 KiB, the fence at ring + 8 KiB; an HDP write flush (NBIO
HDP_MEM_COHERENCY_FLUSH_CNTL, BAR5 385Ch, the register Linux's remap page
stands for) before the pointer moves; the fence polled with an HDP
read-cache invalidate (BAR5 3FC4h) each time; then the response status at
+864. Then SDMA0 read, and the ring destroyed.

Boot 60, 03:55 UTC, owner warned and present
([V9XRNPS-b60-sdma.INI](../probe/2026-12-02-cezanne-audio-m-veyk4n/V9XRNPS-b60-sdma.INI);
image `GSSDMA.BIN` = green_sardine_sdma.bin, hash checked on the guest):

| Step | Result |
| --- | --- |
| C2PMSG_64 before | 80030000h: the Phase 1 destroy's answer, still there |
| Ring create | 80020000h, first poll |
| GFX_CMD_ID_SETUP_TMR: GPU F4_0400_0000 (carve-out 64 MiB), 4 MiB, virt_phy_addr, system 7_F400_0000 (MC_VM_FB_OFFSET 7F0h << 24 plus 64 MiB) | fence 1 after 2,634 polls, status 0, write pointer 10h |
| GFX_CMD_ID_LOAD_IP_FW, GFX_FW_TYPE_SDMA0, the 4300h-byte payload at GPU F4_0490_0000 | fence 2 after 4,395 polls, status 0 (fw_addr 0) |
| Ring destroy | 80030000h, first poll; write pointer 20h |
| SDMA0 after | F32_CNTL 1 (halted, as left), UCODE_ADDR still FFFFFFFFh, STATUS_REG 46DEE557h, VERSION 401h, all as before |

So the PSP reads a ring, commands and a firmware image that Windows 98
wrote through BAR0, writes fences back where Windows 98 can read them,
and accepts the TMR and the SDMA0 image with status 0. The machine kept
answering. What status 0 does not prove is that SDMA0 now runs the
image: no register shows it while the engine is halted. That is the
second half of Phase 2: SDMA0's ring set up as sdma_v4_0's gfx_resume
does, the engine unhalted, a constant fill and a copy compared through
BAR0. The TMR and the loaded image stay until the next restart.

## Phase 2, second half: SDMA0 runs, once the SMU powers it up

Boot 62 (machine powered off at 03:59 UTC, on again in the morning),
08:33-09:00 UTC, owner warned and present. RNPS mode 3 (`V9XRNPS run
GSSDMA.BIN`) and mode 4 (`test`) as described in the tool's header.

**First run, without a power-up**
([V9XRNPS-b62-run.INI](../probe/2026-12-02-cezanne-audio-m-veyk4n/V9XRNPS-b62-run.INI)):
ring, SETUP_TMR and LOAD_IP_FW SDMA0 as at boot 60 (status 0 each; C2PMSG_81
counting from 125F5Ch). Then the start sequence: RB_CNTL 41015h, F32_CNTL
read back 0 after the unhalt, WPTR read back 60h. Nothing happened: the
fence never came (the full 2,000,000 polls), RPTR 0, the write and fence
slots 0, all 1,024 fill and copy dwords wrong, STATUS_REG 46DEE557h before
and after (RB_EMPTY set), CTX_STATUS 5. The registers took the writes;
the engine did not look at its ring.

**What Linux does that the probe did not.** `sdma_v4_0_hw_init` begins,
on an APU, with `amdgpu_dpm_set_powergating_by_smu(adev,
AMD_IP_BLOCK_TYPE_SDMA, false)`, which on Renoir is
`smu_v12_0_powergate_sdma`: SMU_MSG_PowerUpSdma with no parameter,
PPSMC_MSG_PowerUpSdma = 0Eh (`smu_v12_0_ppsmc.h`, whose comment on
PowerDownSdma reads "SDMA is power gated by default"). It goes to the
driver's SMU mailbox, not the VBIOS one RNSM used for audio: `renoir_ppt.c`
sets msg_reg C2PMSG_66, param_reg C2PMSG_82, resp_reg C2PMSG_90 (BAR5
58A08h, 58A48h, 58A68h). Linux v6.12 source; the PSP load itself runs
earlier in Linux's init (the firmware-loading phase), so a load while
SDMA is gated is Linux's order too.

RNSM gained a mailbox switch (`V9XRNSM drvversion | drvtest | sdmaup`,
driver mailbox, those three messages only). Same boot, image still
loaded:

| Step | Result |
| --- | --- |
| `V9XRNSM drvversion` ([INI](../probe/2026-12-02-cezanne-audio-m-veyk4n/V9XRNSM-b62-drvversion.INI)) | response 1 (OK) before and after, parameter 00403F00h = SMU 64.63.0, the version read through the VBIOS mailbox before: the driver mailbox is where Linux says |
| `V9XRNSM sdmaup` ([INI](../probe/2026-12-02-cezanne-audio-m-veyk4n/V9XRNSM-b62-sdmaup.INI)) | response 1 (OK) after 20h polls |
| `V9XRNPS test` ([INI](../probe/2026-12-02-cezanne-audio-m-veyk4n/V9XRNPS-b62-test-after-sdmaup.INI)) | **Result=SDMA0-RAN-BYTE-EXACT**: fence 600DF00Dh after 12 polls; write slot DEADBEEFh; 4 KiB constant fill and 4 KiB copy byte-exact (0 wrong dwords each); RPTR = WPTR = 60h, and the RPTR writeback slot 60h; STATUS_REG 46DEED57h after (bit 11 set, otherwise idle); SDMA0 halted again after |

So SDMA0 runs AMD's green_sardine microcode, loaded by the PSP from a
ring Windows 98 built, after one SMU message. This is the plan's Phase 2
gate and the parent plan's Phase 3 gate. Also shown: an SDMA0 load
survives the power-up (the image was loaded while gated, as in Linux).
Not shown: whether the engine keeps its image across a power-down and
up again (Linux sends PowerDownSdma at hw_fini only), or whether a warm
restart without DESTROY_TMR lets SETUP_TMR succeed again (boot 62 was a
cold start). In the mode-4 INI the load-step keys (Sdma0*After, Msg*)
are 0 because mode 4 skips that step, not because the registers read 0.
Not measured: whether UCODE_ADDR still reads FFFFFFFFh after the
power-up (the test does not read it).

## Phase 4, first half: the whole graphics set loads; the CP stalls

Michael, 2026-12-06: placement of the loading code left open
("whichever"); go on to the graphics engines.

**The load** (`V9XRNPS gfx`, mode 5). Images from linux-firmware,
fetched 2026-12-06 (WHENCE lists all under the same LICENSE.amdgpu):
green_sardine_ce.bin 36,608 bytes (SHA-256 3bba10cf...70fd),
_pfp.bin 85,760 (94e1474b...dcdc), _me.bin 69,376 (671af908...fb9c),
_mec.bin 268,224 (0e4c6712...a6), _rlc.bin 39,928 (66f4397c...319d);
all IP 9.3. The CP images are gfx header v1.0; the RLC image is v2.1
with restore lists CNTL (250h bytes at 68D0h), GPM (A00h at 6B20h), SRM
(26D8h at 7520h), ending exactly at the file's end. Payloads cut as
`amdgpu_ucode_init_single_fw` does for PSP loading; order as
`psp_load_non_psp_fw` walks AMDGPU_UCODE_ID; GC 9.3 has no MEC2
(`gfx_v9_0_load_mec2_fw_bin_support`).

| Boot | Result |
| --- | --- |
| 63, warm restart after boot 62's TMR, no DESTROY_TMR ([INI](../probe/2026-12-02-cezanne-audio-m-veyk4n/V9XRNPS-b63-gfx.INI)) | SETUP_TMR status 0: a warm restart does not need DESTROY_TMR. All ten LOAD_IP_FW (SDMA0, CE, PFP, ME, MEC 41340h, MEC jump table 380h, the three restore lists, RLC_G) status 0 |
| 64, warm restart ([INI](../probe/2026-12-02-cezanne-audio-m-veyk4n/V9XRNPS-b64-gfx.INI)) | the same |

Read-only GC registers around the load: the PSP starts the RLC itself
after RLC_G (RLC_CNTL 0 to 1, RLC_GPM_GENERAL_6 0 to 59h, RLC_SRM_CNTL
2 to 3); CP_ME_CNTL stays 15000000h (CE, PFP, ME halted), CP_MEC_CNTL
50000000h; CP_PFP_UCODE_ADDR and RLC_GPM_UCODE_ADDR read FFFFFFFFh.
GFXHUB is set up as MMHUB was found: FB F400h-F41Fh, FB_OFFSET 7F0h,
system aperture 3D0000h-3D0800h, MX_L1_TLB_CNTL 2501h, VM_L2_CNTL
80602h (L2 cache off), context 0 off: the same values under which SDMA0
read and wrote the carve-out through MMHUB.

**The CP** (`V9XRNSM nogfxoff`, answered OK, then `V9XRNPS cp`, mode
6): `gfx_v9_0_cp_gfx_resume`'s registers (4 KiB ring at carve-out 76
MiB, RB0_CNTL 709h, read-pointer writeback and write-pointer poll
slots, no doorbell), CP_MAX_CONTEXT 7, CP_DEVICE_ID 1, CE/PFP/ME
unhalted (CP_ME_CNTL reads 0), WPTR 256 dwords.

| Run | Ring | Result |
| --- | --- | --- |
| Boot 63 ([INI](../probe/2026-12-02-cezanne-audio-m-veyk4n/V9XRNPS-b63-cp-scratch-only.INI)) | SET_UCONFIG_REG SCRATCH_REG0 = DEADBEEFh, NOP pad | SCRATCH_REG0 still CAFEDEADh after 2,000,000 polls; CP_RB0_RPTR 98h; writeback slot 0; CP_STAT 84808200h (CP, CE, PFP, RCIU, ROQ_RING busy); GRBM_STATUS A0003028h, GRBM_STATUS2 50000008h (CPF, CPG busy) |
| Boot 64 ([INI](../probe/2026-12-02-cezanne-audio-m-veyk4n/V9XRNPS-b64-cp.INI)) | `cp_gfx_start`'s packets first (preamble, CONTEXT_CONTROL, SET_BASE CE partition, VGT_INDEX_TYPE), then the scratch write | identical, to the register |

CE/PFP/ME were halted again after each run; the machine kept answering.
Since the stop is identical whatever the ring holds, and RPTR 98h looks
like a prefetch amount rather than a parse position, the CP is waiting
on something before it executes its first packet, not on a packet.
RCIU busy and a never-written read-pointer slot point at a register or
memory access the microcode makes on start. Not yet done, all in
Linux's `gfx_v9_0_hw_init` before the ring test: the GC 9.3 golden
settings (`golden_settings_gc_9_1_rn` and the common lists),
`gfx_v9_0_constants_init` (GRBM_CNTL, SH_MEM_CONFIG/BASES per VMID, the
compute VMIDs), the RLC stop/reset/start Linux does even after a PSP
load, the clear-state buffer (RLC_CSIB_ADDR/LENGTH) and CLEAR_STATE,
and `gfx_v9_0_kiq_resume` (the KIQ, which Linux starts before the gfx
ring). Next session: those, one at a time.

**Where it waits** (boots 65 and 66, each a warm restart, `gfx`,
`nogfxoff`, then `cp`, which now reads the CP's stall registers before
halting it):

| Boot, switches | Result |
| --- | --- |
| 65, none ([INI](../probe/2026-12-02-cezanne-audio-m-veyk4n/V9XRNPS-b65-cp-stall.INI)) | CP_STALLED_STAT2 20h = PFP_RCIU_READ_PENDING; CP_BUSY_STAT 00400200h = RCIU_PFP_BUSY, CE_PARSING_PACKETS; CP_CPF_STALLED_STAT1 1 = RING_FETCHING_DATA; CP_STALLED_STAT3 400h = CE_WAITING_ON_BUFFER_DATA; CP_STALLED_STAT1 C00h = ME_HAS_ACTIVE_CE/DE_BUFFER_FLAG; CP_ROQ_RB_STAT 00180019h; CP_CE_HEADER_DUMP C0ED1000h, the ring's closing NOP |
| 66, golden + consts + rlc ([INI](../probe/2026-12-02-cezanne-audio-m-veyk4n/V9XRNPS-b66-cp-golden-consts-rlc.INI)) | every step took (GB_ADDR_CONFIG 24000011h to 24000042h, GRBM_CNTL FFh, SH_MEM_CONFIG 18h, RLC stopped and restarted to RLC_CNTL 1); the stall identical, register for register |

So the CE parses the whole ring and then waits for the PFP, and the PFP
is held by a register read of its own through the RCIU that never
completes, before it executes its first packet. Golden settings,
constants_init's GRBM_CNTL/SH_MEM and an RLC stop/start are ruled out
as the missing step. Still untried from Linux's hw_init: the CSIB and
CLEAR_STATE, the KIQ (MEC) brought up before the gfx ring, the
GFXHUB's own gart_enable (VM_L2 on, MX_L1_TLB as Linux sets it), and
the GUI idle interrupt (CP_INT_CNTL_RING0). Which register the PFP
reads is not known; the stall registers do not name it.

**Clear state and broadcast** (`5fc7b681`: `cp csb` puts the 904-dword
clear-state stream in the carve-out, points RLC_CSIB_ADDR/LENGTH at
it before the RLC start, and sends `cp_gfx_start`'s whole sequence on
an 8 KiB ring; `cp bcast` sets GRBM_GFX_INDEX to E0000000h first):

| Boot, switches | Result |
| --- | --- |
| 69 (first probe run of that boot), csb + rlc ([INI](../probe/2026-12-02-cezanne-audio-m-veyk4n/V9XRNPS-b69-cp-csb-rlc.INI)) | Same stall: PFP_RCIU_READ_PENDING, RPTR 98h, scratch unwritten. CP_CE_HEADER_DUMP C0D46900h: the CE now stops at the first SET_CONTEXT_REG. GRBM_GFX_INDEX read **0** before any step: SE 0, SH 0, instance 0, no broadcast, where Linux always leaves E0000000h |
| 70, bcast + golden + consts + csb + rlc ([INI](../probe/2026-12-02-cezanne-audio-m-veyk4n/V9XRNPS-b70-cp-bcast-golden-consts-csb-rlc.INI)) | Still no scratch write, RPTR 98h, CE at the same packet; but CP_STALLED_STAT2 0 (no PFP_RCIU_READ_PENDING) and CP_BUSY_STAT 00400000h (RCIU_PFP_BUSY gone, CE_PARSING_PACKETS only). CP_STAT 84808200h still shows RCIU_BUSY and PFP_BUSY; CP_CPF_STALLED_STAT1 RING_FETCHING_DATA; PFP header dump unchanged (DEF3DEF3) |

So broadcast (or one of the boot-70 switches with it: boot 69 had csb
and rlc already, boots 65/66 golden and consts) clears the PFP's RCIU
read wait, but the PFP still executes nothing. Not run: bcast alone.
Next: the KIQ, GFXHUB gart_enable, and the PFP-side state the stall
registers have not yet shown (CP_PFP_* debug and CP_ME_* status).

Read again, boot 70's registers point at memory rather than at the
PFP: CP_CPF_STATUS 94000023h (CSF and ROQ_RING busy), CP_CPF_BUSY_STAT
2 (CSF_RING_BUSY) and CP_CPF_STALLED_STAT1 RING_FETCHING_DATA say the
fetcher's ring read for the PFP is outstanding; the CE's copy arrived.
GFXHUB was found with its VM L2 cache off and context 0 off, which
Linux never runs the CP under. Hypothesis, unmeasured: a fetch through
GFXHUB's L2 path never returns while it is not set up.

**Built, not run** (this commit): `cp hub` (2000h) runs
`gfxhub_v1_0_gart_enable` for VMID 0 after bcast and before the other
steps (L2 cache on, CNTL2-4, MX_L1_TLB SYSTEM_ACCESS_MODE 3 / advanced
driver model / MTYPE_UC, context 0 on with a 2 MiB GART at GPU 0 whose
table is a zeroed page, identity aperture off, invalidation ranges,
then an engine-17 TLB invalidate with its ACK polled). The system
aperture and AGP stay as found. `cp mec` (4000h) unhalts the MEC
before the ring test, as `kcq_resume` does, and restores CP_MEC_CNTL
after. Every `cp` run now also reads GFXHUB's protection-fault status
and address and VM_L2_STATUS, before the steps and at the stall. The
KIQ itself is not built: it needs an MQD and the HQD registers, and is
next only if `hub` and `mec` leave the stall as it is. Proposed run
order, each after a restart, `V9XRNSM nogfxoff` and `V9XRNPS gfx`:
`cp bcast hub`, then `cp bcast hub golden consts csb rlc`, then the
same with `mec`.

**The CP runs** (2026-12-07, boots 86-88, each a restart by the owner,
then `V9XRNPS gfx` (all ten loaded), `V9XRNSM nogfxoff` (OK), then
`cp`; the binaries are `dc3e0c94`'s source, stamped `001aed50-dirty`
because they were built before that commit; their SHA-256 on the
guest matched the build):

| Boot, switches | Result |
| --- | --- |
| 86, bcast + hub ([INI](../probe/2026-12-02-cezanne-audio-m-veyk4n/V9XRNPS-b86-cp-bcast-hub.INI)) | hub took: MX_L1_TLB_CNTL 2501h to 3D59h, VM_CONTEXT0_CNTL 007FFE80h to 007FFE01h, VM_L2_CNTL 80602h to 80603h, engine-17 invalidate acked on the first poll, no protection fault before or after (status 0, VM_L2_STATUS 0). Stall identical to boot 65's: RPTR 98h, scratch unwritten, RING_FETCHING_DATA |
| 87, bcast + hub + golden + consts + csb + rlc ([INI](../probe/2026-12-02-cezanne-audio-m-veyk4n/V9XRNPS-b87-cp-bcast-hub-golden-consts-csb-rlc.INI)) | identical to boot 70: RPTR 98h, CE at the first SET_CONTEXT_REG (C0D46900h), no fault |
| 88, the same + mec ([INI](../probe/2026-12-02-cezanne-audio-m-veyk4n/V9XRNPS-b88-cp-bcast-hub-golden-consts-csb-rlc-mec.INI)) | **SCRATCH_REG0 DEADBEEFh after 17 polls**; CP_RB0_RPTR 400h and the writeback slot 400h (the whole 1024-dword ring, clear-state stream and CLEAR_STATE included); CP_STAT 0, CP_BUSY_STAT 0, CP_CPF_STATUS 0; PFP header dump C0021100h (SET_BASE), ME C0004A00h (PREAMBLE_CNTL) |

So the PFP waits for the MEC: with CP_MEC_CNTL at 50000000h (ME1 and
ME2 halted, as found after the PSP load) the gfx ring is fetched for
the CE and never for the PFP; with the MEC unhalted the ring runs at
once. GFXHUB's setup is not what was missing: boot 86 set it and
changed nothing, and no run ever recorded a translation fault. The
hypothesis written above (a fetch lost in GFXHUB's L2 path) is dead.

Not established: which of boot 88's other switches are also needed.
Boot 88 had all of them. bcast cleared the PFP's register-read wait on
boot 70, so it is likely needed; hub, golden, consts, csb and rlc are
each unproved either way. A driver would do all of them anyway, since
Linux does, so they will be cut down only if one costs something.
Also unmeasured: whether the MEC can be halted again once the ring has
run (it was restored to 50000000h after this run, with the CP idle).

**The owner's ReBIOS "conflicts"** (Device Manager screenshots,
2026-12-06; ReBIOS reports 3572 MB): three devices without a driver
(the owner names the MediaTek Wi-Fi card, the sensor hub and the PSP
function) each list a memory range 00000000-000FFFFF plus a small one
at 0 (1FFFh or 3FFFh), and conflict with the display's A0000h-BFFFFh
and the Ethernet card's C0000h range. The display's own ranges
(E0000000h-EFFFFFFFh, F0600000h-F067FFFFh) overlap nothing. Read as
64-bit BARs Windows 98 cannot show; not on the GPU's path, and boot 88
ran without touching them.

## The driver does it: boots 90-92 (2026-12-07)

Builds from branch `cezanne-native`, deployed by a WININIT rename over
the boot-58 ati set (backed up to `C:\V9XBAK\B88` on the machine); the
owner restarted by hand each time and watched the screen.

**Boot 90, Phase 3 package (26f21565 code, build id 66d33487-dirty).**
V9XHW.INI: `CezanneEngine=claimed`, BAR5 F0600000h mapped 512 KiB, the
window 4 MiB, engine caps fill and copy. V9XDDP ran to `Result=COMPLETE`
and its first DirectDraw start did the load
([V9XS15FW](../probe/2026-12-02-cezanne-audio-m-veyk4n/V9XS15FW-b90-p3.TXT)):
- C2PMSG_64 80000000h before; ring create 80020000h, accepted with its
  buffers at carve-out 240 MiB (the probe's were at 72 MiB);
- SETUP_TMR and all ten LOAD_IP_FW status 0, poll counts within a few
  percent of boot 63's (MEC 351Ch against 35BFh);
- ring destroy 80030000h; DisableGfxOff 1 and PowerUpSdma 1, both OK.

So the order no probe run used (all ten loads, then both SMU messages,
then SDMA) works. After V9XDDP the read-only V9XRNAU
([INI](../probe/2026-12-02-cezanne-audio-m-veyk4n/V9XRNAU-b90-p3-after-ddp.INI))
read SDMA0 running as the driver set it: F32_CNTL 0, GFX_RB_CNTL
0004101Bh (enabled, 2^13 dwords, read-pointer writeback), POWER_CNTL at
the golden 40000051h, CNTL 2 (UTC L1). V9XTRACE
([snapshot](../probe/2026-12-02-cezanne-audio-m-veyk4n/V9XSNAP-b90-p3.INI)):
engine type 19, no FIFO or idle timeout, no V9XS15DM.TXT (no SDMA
timeout record). 23 flips declined, as expected: this package has no
flip capability. The owner: "everything seems ok".

Not shown by this run: which DirectDraw fills and copies went to SDMA
rather than the CPU. V9XDDP's report is mostly Direct3D and has no
blit-correctness keys, and the snapshot counts HAL entry calls
(Win16BltCalls 21), not engine submissions.

**Boot 91, Phase 4 package (3fe3837b).** The same load (all eleven
statuses 0, `Result=LOADED`), then the CP's ring test from the HAL
([V9XS15CP](../probe/2026-12-02-cezanne-audio-m-veyk4n/V9XS15CP-b91-p4.TXT)):
- **SCRATCH_REG0 DEADBEEFh after 17 polls**, as at boot 88;
- CP_RB0_RPTR 400h and its writeback 400h;
- GRBM_STATUS 3028h, CP_STAT 0;
- the engine-17 invalidate acked on the second poll;
- no GFXHUB fault before or after.

GRBM_GFX_INDEX read 0 and CP_MEC_CNTL 50000000h before, as in the probe
runs. So boot 88's sequence works from the driver with the ring, the
hub page and the clear-state copy at the window, not at 76 MiB. The CP
and MEC were halted again afterwards; DirectDraw was unaffected
(V9XDDP COMPLETE, no SDMA timeout).

**Boot 92, flips (f4c0ea12).** Load and CP test as boot 91. Engine caps
now include FLIP (V9XHW.INI `EngineCaps=00000007`). V9XTRACE
([snapshot](../probe/2026-12-02-cezanne-audio-m-veyk4n/V9XSNAP-b92-p5.INI))
after V9XDDP:
- FlipHandled 23, **FlipTakenAtDone 23, FlipNotTakenAtDone 0**,
  FlipDeclined 0 (boot 90 declined all 23);
- no idle timeout; engine flags 9 (valid and validated).

So HUBP0 was found holding an address inside the heap as the HAL
computes it: the unread high half was F4h, the MC-address model is
right. Each flip was taken by the hardware by the time the state
machine called it done.

FlipStillDrawing 93,586 is V9XDDP polling a flip that waits for
the vertical update, not a failure.

**The saved V9XDD, V9XSNAP and V9XRNAU files of boots 90-92 are
truncated at about 16 KiB.** The agent's `cat` stops there, and the
files on the machine are 30-33 KiB. Every value quoted above is in the
saved part. The missing tail holds the trace counters, among them
CountBltEngine, which says how many blits the engine executed. That is
why "which fills went to SDMA" stays open. Boot 92's V9XDD.INI and
V9XSNA3.INI are still whole on the machine, to fetch with `get`.

**Boot 92's whole files** (fetched with `get` 2026-12-07,
[V9XSNAP](../probe/2026-12-02-cezanne-audio-m-veyk4n/V9XSNAP-b92-p5-full.INI)):
CountBlt 21, **CountBltEngine 19**: V9XDDP's fills and copies ran on
SDMA0, two on the CPU.

## Blit exactness and the SDMA 4 write pointer: boots 100-101 (2026-12-07)

**Boot 100, the f4c0ea12 build, V9XBLTX** (353 fills and copies, every
byte of the destination compared, padding included;
[INI](../probe/2026-12-02-cezanne-audio-m-veyk4n/V9XBLTX-b100-bltx-1024.INI)):
`Result=FAIL`, one bad case. Case 39, a 511x256 copy one pixel left, was
right for rows 0-35 and wrong from row 36 (223,987 bytes inside, none
outside). 36 rows is what one 256-dword submission holds at 7 dwords a
row.
[V9XS15DM](../probe/2026-12-02-cezanne-audio-m-veyk4n/V9XS15DM-b100-bltx-1024.TXT):
- SDMA0's RPTR, WPTR and read-pointer writeback were all 7E80h, the end
  of the 32 KiB ring's last whole submission;
- the driver's own position was back at 1880h, after the wrap;
- the fence was 33h against sequence 3Ah;
- engine idle timeout 1, after which the engine was given up: CountBlt
  353, CountBltEngine 23.

The same at 800x600 after V9XMSW: the engine was claimed again for the
new mode, ran 23 more blits, and stopped at the same point. Restarting
SDMA per mode works.

Cause: eng_soc15.c took eng_vi.c's ring, which pads to the end and
writes the write pointer back to 0. SDMA 4's pointer is a 64-bit byte
count that only grows. Linux sets support_64bit_ptrs on the ring, so
its ptr_mask never wraps the pointer, and the engine wraps its fetch
address itself. Written back to 0, the pointer reads as behind the
engine, which waits.

**Boot 101, fix a3ba02df** (laps counted; WPTR and WPTR_HI from
`v9x_sdma41_wptr`, host-tested), on the merged build (99e5e74d, engine
type 20):
- 1024x768x16
  ([INI](../probe/2026-12-02-cezanne-audio-m-veyk4n/V9XBLTX-b101-wptrfix-1024.INI)):
  **PASS, 0 bad cases**, CountBltEngine 194 of 353, no idle timeout,
  engine flags 9.
- 800x600x16 after V9XMSW
  ([INI](../probe/2026-12-02-cezanne-audio-m-veyk4n/V9XBLTX-b101-wptrfix-800.INI)):
  PASS, 0 bad, 194 more on the engine.

The other 159 per run are not engine failures: the engine count rose by
the same 194 in both modes and no timeout was recorded. Which cases the
HAL hands to the CPU (for example sizes the plan checks refuse) was not
broken down.

V9XBLTX fills with colours whose bytes differ (A5C3E1h-based, 5A3C1Eh-
based and random). So every fill the engine ran with the dword fill
size kept from Carrizo came out exact. How many of the 194 were fills
rather than copies was not counted, so this is strong evidence for
SDMA 4.1's fill, not a per-case proof.

**The DOS box, boot 101.** The owner opened the MS-DOS Prompt
fullscreen and returned with `exit`: "Its look normal". V9XBLTX
afterwards
([INI](../probe/2026-12-02-cezanne-audio-m-veyk4n/V9XBLTX-b101-after-dosbox2.INI)):
PASS, 0 bad, 194 more on the engine (776 in the boot), no timeout. The
engine survives a DOS box return. (The `after-dosbox` run before it
ran before the owner's test, not after; it passed too.)

**The 800x600 glitch is ours.** The owner saw it again on V9XMSW's
switch to 800x600x16. Asked whether vbe did the same: "No I was able to
change the screen size on vbe". That answers the question open since
2026-12-06 (docs\issues\2026-12-06-cezanne-tier0-against-vbe.md): the
ati row, not ReBIOS's scaler alone, glitches at 800x600x16, although
HUBP0's pitch (1664) matched the driver's at boot 58.

The owner will update ReBIOS soon (they reported the driverless-device
resource bugs to its project). Everything above ran on the current
ReBIOS. A new one may move the carve-out, the system aperture, the VBE
desktop's address or the PSP's state: V9XS15FW.TXT's FbLocationBase,
FbOffset and C2PMSG_64Before, and V9XHW.INI's Cezanne keys, are the
first things to compare after it.

The owner's account of the screen: a black screen with an hourglass at
the start of each fullscreen test, then blue tiles and the others, and
changing colours in fullscreen during the flip test; "everything seems
worked well". Whether the picture was right
during the flips rests on the owner's eyes; this V9XDDP has no flip
pixel check.
