# Carrizo R7E: memory held at 667 MHz by NbPstateHi = 2, which the SMU and our writes cannot raise; sclk level 7 did not apply at idle and the machine reset under DB3D; one reset came with no SMU write

Date: 2026-12-13

Follows [the memory P-state attempt](2026-12-13-carrizo-memory-pstate.md).
M-XP7053, released 1.7.0, boots 213-215. Michael's instruction to keep
going; the owner was not asked.
Evidence: [carrizo-nb-pstate-2026-12-13/](../probe/carrizo-nb-pstate-2026-12-13/).

## A correction to the previous record

Its D18F5 reads returned 0 because the machine never ran that build: the
put during the boot-213 reset failed silently (the VxD on the machine
hashed differently). The runner now hashes every put. With the right
build the control read gives `15751022` (AMD 1022:1575, family 15h D18F5).
Registers above FFh still read 0 through CF8h: extended CF8h access is off
here. They are read through the MMIO configuration window (MSR
C001_0058) instead.

## The northbridge, read

D18F5x160-16C, NB P-states 0-3; fields as decoded from the family 15h
BKDG layout (from memory, not checked against the document). The decode
gives back the VBIOS's NB clocks and voltages exactly, which supports it.

| NB P-state | Enabled | NB clock | VID | Memory P-state (bit 24) |
|---|---|---:|---:|---|
| 0 | yes | 1300 MHz | 60 | 0 (933 MHz) |
| 1 | yes | 1100 MHz | 86 | 1 (667 MHz) |
| 2 | yes | 1000 MHz | 100 | 1 |
| 3 | yes | 700 MHz | 116 | 1 |

- **DRAM:** D18F2x94 `1FC98896`, MemClkFreq 16h (933 MHz, DDR3-1866),
  valid. D18F2x2E0 `0E7F0030`, memory P-state 1 at 0Eh (667 MHz). Both
  memory P-states are trained.
- **D18F5x170 (NB P-state control):** at power-on `4000009B`, NbPstateHi
  2, NbPstateLo 3. The hardware moves only between P2 and P3, so memory
  runs at 667 MHz. D18F5x174 bits 20:19 read 3.

## What was sent, and what moved

| Step | Answer | Effect |
|---|---|---|
| EnableAllSmuFeatures(`NB_DPM_MASK` 800h) | 1 | x170 `40000093`: Lo 3 to 2; NB at P2, 925 mV |
| DisableLowMemoryPstate | 1 | none |
| GetMaxNclkLevel, GetMaxPstate | 1, both 0 | the SMU's NCLK table has one level |
| SetPstateSoftMin(0), SoftMax(0) | 1, 1 | none |
| write x170 := `40000013` (Hi 0) through the window, NB DPM on | | reads back `40000093` at once |
| DisableAllSmuFeatures(800h), then the same write | 1 | reads back `40000093` |

The SMU's NB DPM keeps Hi at 2, and it has only one NCLK level: amdgpu
and Catalyst upload a clock table through DRAM, which the probe does
not. x170 does not take a write from us, with NB DPM on or off. Whether
it is locked or the window drops writes is not known. **Memory stays at
667 MHz.** The way forward is the SMU clock-table upload (SetClkTableAddr,
ExecuteJob), which needs a DMA buffer.

## sclk level 7

`/pin:7` on boot 214 (DPM off after the reset): every message answered 1
and SclkDpmOn set. The level stayed 0 at idle for 45 s. In Phase 2 level
4 also first showed after a restart, so a pin may not take effect until
something else triggers a change. DB3D was then run. The machine reset
about 7 minutes in (boot 215, SMU cleared, no DB3D result).

## The resets

| Boot | About | What preceded it |
|---|---|---|
| 211 | 04:20Z | nothing of ours; the owner, by his own account of the colour depth |
| 212 | 04:37Z | `/pin:4`, 36 s before; SMU state survived |
| 213 | 04:51Z | DisableLowMemoryPstate, minutes before; SMU cleared |
| 214 | 04:56Z | read-only probe runs only, DPM off since 213; SMU cleared |
| 215 | 05:17Z | `/pin:7` and DB3D under load; SMU cleared |

Boot 214 rules out "only our SMU writes reset it". The machine, its
owner, or something else restarts it as well. The ones that cleared the
SMU are power-level resets. No message from the owner in chat.

## State left

Power-on state: sclk DPM off, level 0, NB DPM off. The NB Lo was 2 when
last seen on boot 214; boot 215 should have restored the BIOS values.
Not read since.

Gates: `build-carrizo-mmio-probe.ps1`; `check-tree.ps1`.
