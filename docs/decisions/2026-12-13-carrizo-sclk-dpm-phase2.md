# Carrizo R7E: sclk DPM enabled and pinned at level 4 (480 MHz, 1087 mV); DB3D fill 4-23 % faster, the CPU rows unmoved; an unexplained restart 36 s after

Date: 2026-12-13

Phase 2 of [ati-carrizo-sclk-dpm.md](../plans/ati-carrizo-sclk-dpm.md),
after [Phase 1](2026-12-13-carrizo-sclk-dpm-phase1.md) found sclk DPM off
and the SMU's top level 7. M-XP7053 (Radeon R7E `1002:9874`), released
1.7.0, boots 211-212. Michael's go-ahead; the owner was not asked first.
Evidence: [carrizo-sclk-dpm-phase2-2026-12-13/](../probe/carrizo-sclk-dpm-phase2-2026-12-13/).

## What was sent

V9XCZMM `/pin:N` (DeviceIoControl 10h + N), amdgpu's smu8 order
(`smu8_hwmgr.c`): GetFeatureStatus; only because `SclkDpmOn` was clear,
`CG_FREQ_TRAN_VOTING_0` (SMC `D02001A8h`) := `3FFFC102h` (it read
`C007CFFFh`) and EnableAllSmuFeatures(`SCLK_DPM_MASK` 00080000h); then
SetSclkSoftMin(4) and SetSclkSoftMax(4). The SMU's own clock table was
used: no table upload, no boot-state programming, no di/dt.

| Message | RESP |
|---|---|
| GetFeatureStatus | 1, `5C8C08E4h` (DPM off) |
| EnableAllSmuFeatures(SCLK_DPM) | 1 |
| SetSclkSoftMin(4) | 1 |
| SetSclkSoftMax(4) | 1 |

## What the SMU did

| When | sclk level now / wanted | GFX and NB | Features |
|---|---|---|---|
| before (boot 211) | 0 / 0 | VID 116, 825 mV | `5C8C08E4h` |
| read in the same call, right after the messages | 0 / 0 | 825 mV | |
| boot 212, about 100 s after the restart | 4 / 4 | VID 74, 1087 mV | `5CAC08E4h`, `SclkDpmOn` set |
| after the DB3D run, 5 min later | 4 / 4 | VID 74, 1087 mV | |

Level 4's VID in the VBIOS table is 74: the SMU runs the GPU at 480 MHz,
2.4 times the boot clock. The change is not visible within the same
DeviceIoControl call; it is once the SMU has moved.

## The restart

The machine restarted at about 04:37:36Z, 36 s after the pin (boot 211 to
212; uptime 101 s at 04:39:17). The SMU kept DPM on and level 4 across it,
so it was not a power cycle. Its cause is not known: the new clock and
voltage, or the owner, who had also restarted at about 04:20Z (boot 211,
before any SMU write) and had been asked to restore his colour depth,
which Windows 98 restarts for. Nothing on boot 212 points either way; it
has run since without trouble, a DB3D pass included.

## DB3D (640x480x16, DirectX 7), 200 against 480 MHz

[db3d-compare.txt](../probe/carrizo-sclk-dpm-phase2-2026-12-13/db3d-compare.txt);
one run each.

| Row (CPU cycles a pixel) | 200 MHz | 480 MHz | Change |
|---|---:|---:|---:|
| FillFlat | 1.807 | 1.529 | -15 % |
| FillTex16Bilinear | 1.811 | 1.694 | -6 % |
| FillAlphaBlend | 2.513 | 1.941 | -23 % |
| FillDepthTest | 2.048 | 1.957 | -4 % |
| Clear.Target | 1.780 | 1.508 | -15 % |

All 29 per-pixel rows: median -10.6 %, -3 to -23 %. The 95 per-triangle,
per-call and state rows: median 0 % (the CPU's). A 2.4x engine clock
giving at most 23 % says these fills are bound elsewhere, most likely the
shared memory, whose level stayed 0 (`CurrMclkIndex`); not measured. DB3D
died at teardown in both runs after its last timed row, as on the HD 4600
and the netbook ([issue](../issues/2026-12-13-hd4600-db3d-dies-at-teardown.md)).

## State left

DPM on, sclk pinned at level 4, until the machine is powered off (a
restart kept it). Not done: a 3DMark or game run at 480 MHz, the memory
clock, any other level, a driver change.

Gates: the probe built (`build-carrizo-mmio-probe.ps1`); `check-tree.ps1`.
