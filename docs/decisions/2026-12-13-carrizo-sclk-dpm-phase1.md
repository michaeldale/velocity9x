# Carrizo R7E: the VBIOS's eight sclk levels (200 to 626 MHz), and the SMU says sclk DPM is off with level 7 its top

Date: 2026-12-13

Phase 0's VBIOS reading and Phase 1 of
[ati-carrizo-sclk-dpm.md](../plans/ati-carrizo-sclk-dpm.md), after
[2026-12-13-carrizo-smu-clock-state.md](2026-12-13-carrizo-smu-clock-state.md)
(sclk level 0 and 825 mV, idle and under 3DMark 2000). M-XP7053 (Radeon
R7E `1002:9874`), released 1.7.0, boot 211. Evidence:
[carrizo-sclk-dpm-phase1-2026-12-13/](../probe/carrizo-sclk-dpm-phase1-2026-12-13/).

## The VBIOS (read-only)

The shadowed video BIOS was copied from linear C0000h by a Win32 reader
(Windows 9x maps the first megabyte into every process; no VxD, no
writes): 64,512 bytes, AtomBIOS. The image is kept outside the
repository; the decoded tables are in `vbios-tables.txt`, read with
amdgpu's `atombios.h` and `pptable.h`:

- IntegratedSystemInfo 1.9: boot-up engine clock 200 MHz, dentist VCO
  3.6 GHz, boot-up UMA clock 933 MHz. FirmwareInfo 2.2: default engine
  clock 200 MHz, default memory clock 933 MHz.
- PowerPlayInfo 6.1, `VddcDependencyOnSCLK`, eight levels:

  | Level | sclk | VID | mV |
  |---:|---:|---:|---:|
  | 0 | 200.00 MHz | 116 | 825 |
  | 1 | 252.64 MHz | 106 | 887 |
  | 2 | 306.39 MHz | 100 | 925 |
  | 3 | 389.19 MHz | 86 | 1012 |
  | 4 | 480.00 MHz | 74 | 1087 |
  | 5 | 576.00 MHz | 60 | 1175 |
  | 6 | 600.00 MHz | 58 | 1187 |
  | 7 | 626.09 MHz | 56 | 1200 |

Level 0's VID, 116, is the one the SMU reports on both rails: the GPU
runs at 200 MHz.

## Phase 1: two questions to the SMU

V9XCZMM's VxD gained an opt-in DeviceIoControl code (2, the publisher's
`/query`): after the usual read-only capture it sends two messages through
`SMU_MP1_SRBM2P_ARG_0`/`_RESP_0`/`_MSG_0` (byte offsets 780h, 740h, 700h),
amdgpu's `cz_send_msg_to_smc_with_parameter` order (argument, RESP cleared,
message, RESP polled up to 1,000,000 reads), and sends nothing unless RESP
is already non-zero. Code 1 is unchanged and its capture read the same as
before (`[Clocks]` level 0, 825 mV).

| Message | RESP | ARG | Polls |
|---|---|---|---:|
| before anything | 1 | | |
| GetFeatureStatus (02h, arg 0) | 1 (OK) | `5C8C08E4h` | 11 |
| GetMaxSclkLevel (3Bh, arg 0) | 1 (OK) | 7 | 6 |

- `SclkDpmOn` (00200000h, `smu8_smumgr.h`) is clear in the feature word:
  sclk DPM is off. So enabling it is not the "re-enable" that amdgpu warns
  hangs the SMU.
- The SMU's own table tops out at level 7: eight levels, as the VBIOS's.
- What the other set bits of `5C8C08E4h` are is not decoded.

The machine stayed up: the same boot (211) before and after, desktop
ready. Boot 211 itself began about 04:20Z, before both Phase 1 runs (about
04:29Z onward); its cause is not known (the owner had been asked to set
his colour depth back, which Windows 98 restarts for).

## What it says

Phase 2's precondition holds: sclk DPM is off and the SMU knows eight
levels. Phase 2 (enable it, pin a level, measure) changes the SMU's state
and waits for a go-ahead and a restart plan with the owner.

Gates: the probe built (`build-carrizo-mmio-probe.ps1`); `check-tree.ps1`.
