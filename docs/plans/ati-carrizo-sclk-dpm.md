# Carrizo R7E: run the GPU above its 200 MHz boot clock

Date: 2026-12-13. Status: Phases 0-2 done on M-XP7053 the same day; Phase 3 (the driver pins level 4) merged the same day; memory parked.
Phase 2 ([record](../decisions/2026-12-13-carrizo-sclk-dpm-phase2.md)):
sclk DPM enabled and pinned at level 4, 480 MHz at 1087 mV, held across
a restart and a DB3D run; DB3D fill 4-23 % faster (median 10.6 %), the
CPU-bound rows unmoved; an unexplained restart 36 s after the pin. Phase 3
(the driver) waits for the restart to be understood and for a level
decision. Later that day ([record](../decisions/2026-12-13-carrizo-memory-pstate.md)):
memory runs at 667 MHz of 933; DisableLowMemoryPstate was accepted and
moved nothing; a full reset followed that cleared sclk DPM. SMU writes on
the machine stopped until the owner says whether he switched it off. Then
([record](../decisions/2026-12-13-carrizo-nb-pstate.md)): memory is held at
667 MHz by NbPstateHi = 2; the SMU (one NCLK level, no uploaded table)
and a direct D18F5x170 write both failed to raise it. The next step for
memory is the clock-table upload. sclk level 7 did not apply at idle and
the machine reset under DB3D; another reset came with no SMU write, so
the machine resets on its own as well. The clock-table upload cannot raise memory:
the table has no memory or NCLK entries
([record](../decisions/2026-12-13-carrizo-nb-p1.md)).
DisableLowMemoryPstate(1) holds the NB at P1 (1100 MHz); memory stays at
667 MHz and fill barely moves.

Machine: M-XP7053 (HP, AMD GX-420GI, Radeon R7E `1002:9874`), remote help;
the owner offered it on 2026-12-13 and asked whether the GPU ever boosts.

## Why

Without a driver that enables dynamic power management, Carrizo's SMU
leaves the graphics clock at the level the system BIOS set. The HD 4600
had the same shape of problem (0.51.0: RP0 requested at engine open,
3DMark 2001 SE 2357 to 3159). Here the measured headroom is larger.

## Phase 0: measured, read-only (2026-12-13)

[Record](../decisions/2026-12-13-carrizo-smu-clock-state.md) and the
VBIOS reading below.

- **The level in use.** V9XCZMM reads `TARGET_AND_CURRENT_PROFILE_INDEX`
  and the SVI2 VIDs: sclk level 0, mclk level 0, GFX and NB at VID 116
  (825 mV), at idle and twice under 3DMark 2000. Nothing moves.
- **What the levels are.** The VBIOS (shadow at C0000h, 64,512 bytes,
  AtomBIOS; dumped read-only by a Win32 copy of linear C0000h; kept outside
  the repository) gives, by amdgpu's `atombios.h` and `pptable.h`:
  - IntegratedSystemInfo 1.9: `ulBootUpEngineClock` 200 MHz, dentist VCO
    3.6 GHz, `ulBootUpUMAClock` 933 MHz; FirmwareInfo 2.2's default engine
    clock 200 MHz too.
  - PowerPlayInfo 6.1, `VddcDependencyOnSCLK`, eight levels:

    | Level | sclk | VID | mV (1550 - 6.25 x VID) |
    |---:|---:|---:|---:|
    | 0 | 200 MHz | 116 | 825 |
    | 1 | 252 MHz | 106 | 887 |
    | 2 | 306 MHz | 100 | 925 |
    | 3 | 389 MHz | 86 | 1012 |
    | 4 | 480 MHz | 74 | 1087 |
    | 5 | 576 MHz | 60 | 1175 |
    | 6 | 600 MHz | 58 | 1187 |
    | 7 | 626 MHz | 56 | 1200 |

  Level 0's VID is exactly the one the SMU reports: the GPU runs at
  200 MHz, a third of its top level.

## How amdgpu does it (cz_dpm.c, v4.9; smu8_hwmgr.c, master)

Messages go through `SMU_MP1_SRBM2P_MSG_0` / `_RESP_0` / `_ARG_0` (dword
offsets 1C0h, 1D0h, 1E0h): wait for RESP to be non-zero, clear it, write
ARG then MSG, wait for RESP (1 = OK, FFh failed, FEh unknown command).
Message numbers from `cz_ppsmc.h`:

| Message | Number |
|---|---|
| GetFeatureStatus | 02h (answer in ARG; `SclkDpmOn` is 00200000h) |
| EnableAllSmuFeatures | 03h, ARG `SCLK_DPM_MASK` 00080000h |
| DisableAllSmuFeatures | 04h |
| SetSclkSoftMin / SoftMax | 12h / 13h, ARG a level |
| SetSclkHardMin / HardMax | 14h / 15h |
| GetMaxSclkLevel | 3Bh |
| SetClkTableAddrHi / Lo, ExecuteJob | 49h / 4Ah, 254h (the table transfer) |

amdgpu's order: download the SMU's own clock table (it has one from the
system BIOS), patch it from the VBIOS tables, upload it; set limits and
thresholds; write `CG_FREQ_TRAN_VOTING_0` (voting clients); then
`EnableAllSmuFeatures(SCLK_DPM)` only if GetFeatureStatus says it is not
on ("renable will hang up SMU"); program the boot state; set the soft
minimum and maximum levels.

## Phases

1. **Ask, do not change. Done 2026-12-13.** V9XCZMM `/query` sends
   GetFeatureStatus and GetMaxSclkLevel: both answered OK, features
   `5C8C08E4h` with `SclkDpmOn` clear, top level 7. The machine stayed up.
2. **Enable and pin, in a probe, with a measurement around it. Done
   2026-12-13 at level 4, see the status above.** If DPM is
   off: EnableAllSmuFeatures(SCLK_DPM) on the SMU's own table (no upload),
   then SetSclkSoftMin = SoftMax = a middle level (4, 480 MHz) first,
   reading back the level and VID. Measure with DB3D's fill rows and a
   3DMark 2000 window before and after, the reset and power-cycle plan
   agreed with the owner beforehand. Stop at the first wrong answer.
3. **The driver.** Policy in host-tested C (which level, given the table
   and the AC/thermal facts we have), the mechanism in the Carrizo
   engine's open (`eng_vi.c`), as Haswell requests RP0; recorded in the
   settings page's clock row. No INI switch. Written 2026-12-13 on
   branch `carrizo-sclk-driver`, **not merged**
   ([record](../decisions/2026-12-13-carrizo-sclk-driver.md)):
   `carrizo_sclk.c` (level 4, capped at the SMU's top, enable only when
   off) and `engines\cz_sclk_apply.c` at engine validation, before the
   engines start, as Oland's clocks; outcome in `V9XCZCLK.TXT`. On
   M-XP7053 the SMU took the pin, and the machine reset during DB3D; of
   today's DB3D runs at a raised clock all but one ended in a reset, none
   at 200 MHz did. Released 1.7.0 was put back. Next: a lower level (2 or
   3) under a long load, and the owner on heat and the restarts. The
   settings page row is not done. **Merged later that day**
   ([record](../decisions/2026-12-13-carrizo-sclk-driver-final.md)): the
   owner had been running his own SMU clock tool on the same mailbox all
   morning, which confounds the reset count. With it closed, the branch
   build installed cleanly, held level 4 at idle, and passed two DB3D
   runs with no reset (fill median 9.2 % faster than 200 MHz). Still
   open: a 3DMark or game run on it, the settings page row, and the
   SMU's load-following mode (min 0, max 4) for a lower idle.

**Memory: parked 2026-12-13** (Michael: "just do gpu clock for now and
park the other"). Memory runs at 667 MHz of a trained 933 because
D18F5x170 holds NbPstateHi at 2 and NB P0 is the only 933 MHz state. The
SMU's NB DPM with DisableLowMemoryPstate(1) reaches P1 (1100 MHz NCLK,
still 667 MHz memory, DB3D fill -1.4 %), and nothing tried reaches P0:
DisableLowMemoryPstate(0), SetPstateSoftMin/Max(0), and a direct x170
write (reads back unchanged). The clock-table upload cannot help (no
memory entries). Open questions if it is picked up: why x170 refuses the
write (a BIOS lock or the window), and whether the SMU has an
undocumented NB request. Records:
[memory P-state](../decisions/2026-12-13-carrizo-memory-pstate.md),
[NB P-state](../decisions/2026-12-13-carrizo-nb-pstate.md),
[NB P1](../decisions/2026-12-13-carrizo-nb-p1.md).
4. **The other GCN APUs.** Mullins (R3E) and the Cezanne, each with its own
   SMU, measured the same way before anything is claimed. Mullins read on
   2026-12-26: already at 360 MHz, nothing to raise at its voltage
   ([record](../decisions/2026-12-26-mullins-clock-pool-cache.md)).

## Decisions owed

1. Go-ahead for Phase 2 on M-XP7053 (it changes the SMU's state on a
   machine whose resets often do not return; Phase 1 was approved and
   done).
2. The level to run at in Phase 3: the top (626 MHz, 1.2 V) or a lower one
   for a small passively cooled box.
