# Carrizo R7E: with the owner's own clock tool closed, the driver's level-4 pin holds and two DB3D runs pass with no reset; merged

Date: 2026-12-13

Follows [the first driver run](2026-12-13-carrizo-sclk-driver.md), which
kept the code off main because DB3D at a raised clock kept ending in
resets. M-XP7053, boots 220-221. Michael asked for a final round and the
merge.
Evidence: [carrizo-sclk-driver-final-2026-12-13/](../probe/carrizo-sclk-driver-final-2026-12-13/).

## What the earlier record did not know

The owner had been running his own SMU clock tool all morning (`smu_w98`,
posted on VOGONS at 05:32Z; source read, not run here). It talks to the
same SMU mailbox through the I/O BAR, with nothing coordinating it with
ours. Its `set`/`low`/`mid`/`high` send EnableAllSmuFeatures(SCLK_DPM)
every time without checking it is off, which amdgpu says hangs the SMU.
Its `watch` sends GetAverageGraphicsActivity (269h) every second. It
leaves the SMC index register changed. Its `mid` is level 3, the level
read at idle on boot 216 with level 4 pinned. He also said he rebooted
the machine when the screen did not come up after an install (boot 217).

So the earlier record's resets-against-clock table is confounded: some
of those resets, and the idle levels below the pin, may be his tool or
his restarts. The earlier record is left as written; this one supersedes
its conclusion.

## The final round

He was asked to leave the tool closed; `ps` showed it not running before
the install and after the first DB3D run.

| Step | Result |
|---|---|
| boot 220, before | DPM off, level 0, 825 mV |
| release runner install of branch `carrizo-sclk-driver` | 9 of 9 files; the reset came back in 45 s (boot 221) |
| the runner's probes (V9XD32 default and bpp16, GLP, GLIDP, R3DP, WPRS, FBCMP) | 7 of 7 exit 0 |
| `V9XCZCLK.TXT` | `Outcome=pinned`, level 4, both level messages answered 1 |
| idle after the probes | level 4, 1087 mV |
| DB3D run 1 | completed; level 3 (1012 mV) right after, level 4 at idle 30 s later |
| DB3D run 2 | completed; level 4 after |
| boot counter throughout | 221: no reset |

DB3D exited 1 both times at teardown, after its last timed row, the known
[teardown issue](../issues/2026-12-13-hd4600-db3d-dies-at-teardown.md).

The level 3 right after load and back to 4 at idle looks like the SMU
holding back under load, which a fanless box may do. Not measured
further.

## DB3D, 640x480x16, against Phase 2's 200 MHz run

[Run 1](../probe/carrizo-sclk-driver-final-2026-12-13/db3d-compare-200-driver1.txt):
per-pixel rows median -9.2 % (-2.7 to -22.0 %); FillFlat 1.807 to 1.552,
FillAlphaBlend 2.513 to 1.967, Clear.Target 1.780 to 1.523. The CPU rows
did not move (median +0.3 %). Run 2 against run 1: per-pixel +3.1 %
(0.1 to 6.0 %), CPU rows 0 %.

## Decision

Merged: main fast-forwarded to `a8558670` (its subject still says "not
for main", written before this round). The Carrizo row now runs its
engine at level 4, 480 MHz, from the first DirectDraw engine start.

Not done: a 3DMark or game run on this build; the settings page's clock
row; the SMU's own load-following mode (soft minimum 0, maximum 4) as the
owner's tool's `auto` does, which would idle lower on a fanless box. The
owner is free to use his tool again; the driver re-pins at every engine
validation, so a mode change after his tool ran puts level 4 back.

Gates: `check-tree.ps1`, `build-host.ps1`, `run-checks.ps1` on the branch
before the install.
