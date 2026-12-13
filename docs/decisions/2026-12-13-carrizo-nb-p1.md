# Carrizo R7E: the SMU clock table holds no memory clocks; DisableLowMemoryPstate with lock raises the NB to P1 (1100 MHz), memory still 667 MHz; fill barely moves

Date: 2026-12-13

Follows [the NB P-state record](2026-12-13-carrizo-nb-pstate.md), which
named the SMU clock-table upload as the way to raise memory. M-XP7053,
released 1.7.0, boot 215. Michael asked for the upload; the owner was not
asked.
Evidence: [carrizo-nb-p1-2026-12-13/](../probe/carrizo-nb-p1-2026-12-13/).

## The upload would not help, so it was not built

smu8's `SMU8_Fusion_ClkTable` (`smu8_fusion.h`) holds breakdown tables
for sclk, lclk, eclk, vclk, dclk and aclk only: no NCLK or memory clock.
amdgpu's upload (`smu8_upload_pptable_settings`: SetClkTableAddr,
ExecuteJob on the TOC's clock-table task, ClkTableXferToSmu) patches
those levels from the VBIOS. It cannot add an NB P-state or a memory
clock. The previous record's claim that it was the way forward for memory
was wrong. Building it would also have meant giving the SMU our own TOC
(DriverDramAddr, InitJobs); that was not done.

## DisableLowMemoryPstate with lock

amdgpu sends DisableLowMemoryPstate with argument 1 ("lock") on its video
path. The previous try sent 0.

| Step | Answer | D18F5x170 | NB P-state (x174 20:19) | NB mV |
|---|---|---|---|---:|
| power-on (boot 215) | | `4000009B` Hi 2, Lo 3 | 3 | 825 |
| EnableAllSmuFeatures(NB_DPM 800h) | 1 | `4000009B` | | 925 |
| DisableLowMemoryPstate(1) | 1 | `4000004B` **Hi 1, Lo 1** | 1 | 1200, then 1012 |
| after DB3D, minutes later | | `4000004B` | 1 | 1012 |

The NB now holds P1: 1100 MHz NCLK at VID 86 (1012 mV). P1 runs memory
P-state 1, so **memory stays at 667 MHz**. P0, the only 933 MHz state, is
still not used. Nothing tried today has asked for it successfully.

## DB3D, 640x480x16, one run each

[200 MHz, NB P1, against Phase 2's 200 MHz](../probe/carrizo-nb-p1-2026-12-13/db3d-compare-200-nbp1.txt):
per-pixel rows median -1.4 % (-7.3 to +0.7); FillDepthTest 2.048 to
1.915, FillFlat 1.807 to 1.784. The NB clock alone does little.

[`/pin:4` then DB3D, NB P1, against Phase 2's 480 MHz](../probe/carrizo-nb-p1-2026-12-13/db3d-compare-480-pin4-nbp1.txt):
per-pixel rows median **+8.8 % (slower)**. sclk read level 4, 1087 mV,
after the run, but a pin has not been seen to take effect at once (level
7 did not in 45 s at idle). The likeliest reading is that level 4 arrived
partway through the run. Not established.

## State left

sclk DPM on, pinned at level 4; NB DPM on, NB locked at P1. No reset on
boot 215 through 05:29Z.

Gates: `check-tree.ps1`. No code change.
