# GCN: the ring now waits for a surface's flush before a draw samples it

Date: 2026-12-23. M-VEYK4N (Ryzen 9 5900HX, `1002:1638`, GFX9) over remote
help, and the HP t630 (Carrizo, GFX8).

Evidence:
[`../probe/gcn-ring-wait-2026-12-23/`](../probe/gcn-ring-wait-2026-12-23/).
Issue: [GTA San Andreas shadows are squares](../issues/2026-12-23-cezanne-gta-sa-shadows-squares.md).

## The gap

Batches are fenced as a group since `390f9dfa`. When a batch samples a
surface an open batch drew into, `v9x_vi_cp_before_read` closed the group
with an end-of-pipe event, which flushes the colour cache and invalidates
the texture cache once everything before it is done. Nothing made the next
batch wait for that event. The CP went on, and a draw could sample the
surface before the flush.

Evergreen does not have the gap by reading: its flush is a SURFACE_SYNC,
which the CP itself waits for. It was not measured.

## Reproduced

V9XD9 `/hwvs` has a new part that rebuilds the game's shadow, step by step
from its draw log: a skinned body into a 128x128 target, inverted, shrunk to
64x64, passed between two targets six times, rimmed, and laid over grey. It
runs on a hardware and a software vertex device, 8 frames each.

| Machine, build | Body | Small | Ground |
|---|---|---|---|
| Cezanne, boot 310, before | 0 wrong | 8 of 8 wrong | 8 of 8 wrong |
| Cezanne, boot 312, before, repeated | passes | fails | fails |
| Cezanne, boots 311 (two runs) and 313, with the wait | 0 | 0 | 0 |
| t630, boot 78, before | 0 | 0 | 0 |
| t630, boot 79, with the wait | 0 | 0 | 0 |

Both devices give the same result, so the vertex path is not the cause.

## Hypotheses the evidence killed

- **The shader translation.** The game's two shadow shaders, replayed on the
  host against the reference interpreter, agree (`test_vs_gta_shadow`).
- **A heavy draw sampled at once.** The `Rtt` rows, 256 layers under a
  64-instruction pixel shader, pass on both machines without the wait. Many
  small copies in a row show the gap; one long draw does not.

## Changed

`v9x_vi_3d_fence_wait` (new, external for the host test) emits WAIT_REG_MEM
on the ring's own fence. `vi_cp.c` keeps a list of surfaces that a closed
group drew into and the ring has not waited for; sampling one emits the wait
once. The CPU does not wait. The comparison is greater-or-equal: an equal
one never matches when a later fence has passed, which hung the CP on
another engine's fence
([record](2026-11-18-gcn-batch-cost.md)).

It applies to every GCN chip, GFX6 to GFX9. Only GFX8 and GFX9 were run.

## Checks

The host test of the packet failed before the change and passes;
`run-checks.ps1` passes; t630 `/hwvs` 34 of 34 rows.

On the Cezanne `/hwvs` gives 34 of 34 on a second run and 31 of 34 on the
first run after a boot. The three are not this change: boot 312, on the HAL
before it, fails the same three
([issue](../issues/2026-12-23-cezanne-first-shader-draws-after-boot-missing.md)).

## Not shown

- **Why the older driver's shadows were right.** The gap is older than the
  regression. Hardware vertex processing changed the timing between the
  steps, which would fit, but was not measured.
- **The cost.** No frame rate was taken with the wait. The owner says the
  game feels smoother and a small stutter is gone.

## The game

Installed on M-VEYK4N at boot 313, hash matched. The owner: "I see clear
shadows."
