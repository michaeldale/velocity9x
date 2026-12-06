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
