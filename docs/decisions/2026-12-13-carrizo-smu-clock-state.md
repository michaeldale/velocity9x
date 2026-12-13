# Carrizo R7E: the SMU stays at sclk level 0 and 825 mV, idle and under 3DMark 2000

Date: 2026-12-13

Machine: M-XP7053 (HP, AMD GX-420GI, Radeon R7E `1002:9874`, Carrizo),
boot 210, relay. The owner had installed released 1.7.0 (`5c7ea260`)
himself and offered the machine for a few hours, asking whether the GPU
ever boosts its clock ("like the Intel 4000", the HD 4600 whose render
clock the driver raises to RP0 since 0.51.0). Evidence:
[carrizo-smu-clock-state-2026-12-13/](../probe/carrizo-smu-clock-state-2026-12-13/).

## What was added to read it

V9XCZMM (the read-only register probe, `tools/diag/carrizo_mmio_probe*`)
now also reads, through the SMU's indirect window it already used for the
firmware header (`MP0PUB_IND_INDEX`/`_DATA`, the index saved and put back,
interrupts off), the three registers amdgpu's Carrizo power code reads for
its current performance level (`cz_dpm.c`
`cz_dpm_debugfs_print_current_performance_level`, `smu8_hwmgr.c`; offsets
from `smu_8_0_d.h`/`_sh_mask.h`):

- `TARGET_AND_CURRENT_PROFILE_INDEX` (SMC `D0200014h`): the sclk level in
  use (20:16) and wanted (25:21), the mclk level in use (11:8);
- `SMUSVI_GFX_CURRENTVID` (`D8230048h`) and `SMUSVI_NB_CURRENTVID`
  (`D8230044h`): each rail's VID in 31:24, which amdgpu turns into 6200 -
  25 x VID quarter-millivolts (1550 mV - 6.25 mV x VID).

They go in a new `[Clocks]` section of `V9XCZMM.INI`, in the three header
dwords that were reserved. The probe never touches the CP, RLC or SDMA, so
it is not one of the CZ probes the HAL's running CP forbids.

## Readings

| When | `ProfileIndex` | sclk level now / wanted | mclk level | GFX VID | NB VID |
|---|---|---|---|---|---|
| desktop, idle | 00000000h | 0 / 0 | 0 | 74h, 825 mV | 74h, 825 mV |
| 3DMark 2000 default benchmark, 40 s in (its Display Window up, the process running) | 00000000h | 0 / 0 | 0 | 74h, 825 mV | 74h, 825 mV |
| the same, 100 s in | 00000000h | 0 / 0 | 0 | 74h, 825 mV | 74h, 825 mV |

The SMU firmware header reads version 04120100h with no microcode
reported loaded (`UcodeLoadStatus` 0), as at boot 17 (2026-10-28).

## What it says, and what it does not

- Under load the SMU neither moves the sclk level nor asks for another,
  and the graphics rail stays at 825 mV, low for a GCN 3 GPU at speed.
  That fits the owner's guess: without a driver that enables DPM, the
  chip stays where the system BIOS left it.
- Not known: how many MHz level 0 is. The level table (and the boot-up
  engine clock, `ulBootUpEngineClock` in the VBIOS's IntegratedSystemInfo
  1.9) come from the VBIOS, which this probe does not read. Nor is it known
  whether an all-zero `ProfileIndex` means "level 0" or "DPM not running"
  on this SMU firmware; the voltage is the stronger hint.
- What raising it would take, from amdgpu (not tried): enabling the SMU's
  sclk DPM and setting its soft minimum by SMU messages, as `cz_dpm`
  does, with the level table from the VBIOS. A plan of its own.

## On the machine

3DMark 2000 was started once (a click meant for 1024x768 missed its
1280x1024 welcome dialog and it was closed without running), then again
with Alt+B, and killed after the readings with the display restored. The
desktop came back at 1024x768x16, apparently the saved mode, not the
1280x1024x32 it was on; V9XMSW `/set:1280x1024x32` was refused
(`ChangeResult=-1`), so it was left for the owner, whose Display
Properties was open. No reset, no install; the probe's two files are in
`C:\V9XDIAG\CZMM`.

Gates: the probe built (`build-carrizo-mmio-probe.ps1`); `check-tree.ps1`.
