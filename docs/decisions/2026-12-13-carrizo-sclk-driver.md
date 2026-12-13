# Carrizo R7E: the driver pins sclk level 4 and the SMU takes it, but the machine resets under DB3D at raised clocks; kept off main, 1.7.0 restored

Date: 2026-12-13

Phase 3 of [ati-carrizo-sclk-dpm.md](../plans/ati-carrizo-sclk-dpm.md),
after Michael's "just do gpu clock for now and park the other" (memory
parked). M-XP7053, boots 216-219. The owner was not asked.
Evidence: [carrizo-sclk-driver-2026-12-13/](../probe/carrizo-sclk-driver-2026-12-13/).

## The code (branch `carrizo-sclk-driver`, not merged)

- `carrizo_sclk.c`: the policy. Level 4, capped at the SMU's top level;
  enable only when GetFeatureStatus says sclk DPM is off; nothing asked
  when the top level is past smu8's eight. Host test written first,
  watched failing against a stub (14 failures), then passing.
- `engines\cz_sclk_apply.c`: at engine validation, Carrizo only, before
  the engines start (as Oland's clocks), it sends smu8's sequence and
  writes `C:\V9XDIAG\V9XCZCLK.TXT`. A refusal never declines the engine.
- Gates: `check-tree.ps1`, `build-host.ps1`, `run-checks.ps1` passed.

## On the machine

The release runner installed the build (all 9 files, hashes match) and
reset. The machine took about 12 minutes to come back (boot 217, not
explained; the runner gave up after 240 s). No probe ran.

`V9XCZCLK.TXT` on boot 217: `Outcome=pinned`, features `5CAC08E4h` (sclk
DPM already on, carried over a warm restart, so no enable sent), top
level 7, level 4, both level messages answered 1. Read in the same call:
level 2, VID 100 (925 mV). A minute later at idle: still level 2 / 2.

DB3D was then started. The machine reset during it (boot 218, SMU
cleared: DPM off, level 0). No result.

## Resets and the engine clock, all of today

| Clock during the run | DB3D runs | Ended in a reset |
|---|---:|---:|
| 200 MHz, DPM off | 2 | 0 |
| level 4 pinned (480 MHz) | 3 | 2 (one 2 min after, boot 216; one during, boot 218) |
| level 7 pinned (626 MHz) | 1 | 1 (during, boot 215) |

Other resets: boot 212, 36 s after the first pin, idle; boot 213,
minutes after DisableLowMemoryPstate with level 4 pinned; boot 214, after
read-only probe runs with DPM off. That last one has no raised clock, so
the machine also resets for some other reason. Still, every DB3D run at a
raised clock but one ended in a reset, and none at 200 MHz did. A raised
engine clock under load is the likeliest cause; heat or the VRM of a
small passively cooled box would fit, and neither was measured.

At idle the SMU does not hold the pinned level: levels 2 and 3 were read
with soft min and max at 4. Under load it reached 4. So the pin is a
floor the SMU does not always honour at idle, or the level messages are
not the whole story; not established.

## Decision

The driver change stays on branch `carrizo-sclk-driver`. On main it
would pin level 4 at every DirectDraw start and, on this evidence, reset
this machine under load. Released 1.7.0 was reinstalled through the
runner (9 of 9 files, all six probe runs exit 0); the SMU is at its
power-on state.

Next, if it is picked up: a lower level (2 or 3, 306 or 389 MHz) run for
a long DB3D or 3DMark loop, the owner asked whether the box runs hot,
and his answer on the earlier restarts.

Gates: `check-tree.ps1`, `build-host.ps1`, `run-checks.ps1` (on the
branch's code).
