# Carrizo R7E: memory runs at 667 MHz of 933; DisableLowMemoryPstate accepted, memory unmoved, then a full reset that cleared sclk DPM; SMU writes stopped

Date: 2026-12-13

Follows [Phase 2](2026-12-13-carrizo-sclk-dpm-phase2.md), where sclk at
480 MHz sped DB3D fill by at most 23 %, which pointed at memory. M-XP7053,
released 1.7.0, boots 212-213. Michael's instruction to keep pushing; the
owner was not asked.
Evidence: [carrizo-memory-pstate-2026-12-13/](../probe/carrizo-memory-pstate-2026-12-13/).

## VBIOS (IntegratedSystemInfo 1.9, read offline)

| NB P-state | Memory clock | NB clock | NB voltage index |
|---|---:|---:|---:|
| 0 | 933 MHz | 1300 MHz | 60 |
| 1 | 667 MHz | 1100 MHz | 86 |
| 2 | (none) | 1000 MHz | 100 |
| 3 | (none) | 700 MHz | 116 |

DDR3 (memory type 4), one channel. amdgpu's smu8 lists the two memory
clocks with index 0 = `nbp_memory_clock[1]`, so `CurrMclkIndex` 0, read on
every boot so far, is **667 MHz**. 933 MHz is index 1.

## What was sent

V9XCZMM gains `/msg:ID:ARG`, which sends one SMU message (DIOC 20h).

| Step | Result |
|---|---|
| `/msg:2E:0`, DisableLowMemoryPstate (amdgpu's peak-profile call) | RESP 1 |
| read in the same call | sclk 3 / 3, 1012 mV, mclk index 0 |
| `/query` right after | sclk 4 / 4, 1087 mV, mclk index 0 |
| next read, a few minutes later | sclk 3 / 3, mclk index 0 |

The memory did not move. amdgpu sends this message only after
EnableAllSmuFeatures(`NB_DPM_MASK` 800h); whether NB DPM was on is not
known. The public smu8 headers name no scoreboard bit for it. The probe
did not send the NB DPM enable.

## The reset

Boot 213 started at about 04:50:54Z, a few minutes after the message.
Unlike the [Phase 2 restart](2026-12-13-carrizo-sclk-dpm-phase2.md), this
one cleared the SMU: `SclkDpmOn` clear (features `5C8C08E4h`, as before
Phase 2), sclk level 0, 825 mV. That is a power-level reset, or the owner
switching the machine off. No message from the owner in chat. The cause is
not known. It is the second restart within minutes of an SMU write today.

## Other readings not understood

- On boot 213 the SMU's RESP register read 0 before a message
  (`RespBefore` 0, flags 3, "not ready"), although our last `/query` on
  that boot was answered with 1 and nothing of ours sent a message since.
- The added read-only PCI reads (D18F5x170, x174 through CF8h extended
  bits, and D18F5x00 as a control) all returned 0, the control included.
  The control should read the vendor id 1022h. Either the reads did not
  run in the VxD that was loaded, or configuration access failed. Not
  resolved.

## Decision

SMU writes on M-XP7053 stop until the owner says whether he switched it
off around 04:37Z and 04:50Z. The machine is back at its power-on state
(sclk DPM off, level 0). The `/pin` and `/msg` actions stay in the probe,
opt-in.

The Phase 3 driver work in [the plan](../plans/ati-carrizo-sclk-dpm.md)
waits on that answer. If the resets were the SMU writes, the likely
culprits are what amdgpu does and the probe skipped: the clock table
upload, display watermarks for NB P-state changes, and di/dt.

Gates: the probe built (`build-carrizo-mmio-probe.ps1`); `check-tree.ps1`.
