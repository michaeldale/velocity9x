# Ironlake mobile: 3DMark 2001 SE draws right but slowly; 23% of the run waits for one of two batch slots

Filed 2026-12-16. Open, not planned. Machine:
[GitHub issue 28](https://github.com/michaeldale/velocity9x/issues/28)'s Acer
Aspire 4740, Ironlake mobile `8086:0046`, Core i3 M 330, Windows 98 SE, driver
1.7.0 `5c7ea260`. Follows
[2026-12-10](2026-12-10-dx8-unavailable-when-ddraw-precedes-d3d8.md), which
ended with no benchmark run. Evidence:
[the snapshot](../probe/issue-28-ironlake-3dmark2001-2026-12-15/), taken after
the run on the same boot.

## Report

The owner ran the default benchmark at 1024x768x32 with software T&L. Everything
looked right to them, and the frame rate was "at rock bottom". Score 1109; the
free edition's result file gives no per-test numbers. On Windows XP with
Intel's driver the same laptop scored 8465 with "D3D Pure Hardware T&L".

The two are not one path at two speeds: XP transforms and lights on the chip,
and this driver has no hardware T&L on Gen4 and Gen5.

## Counters, over 387 s of Direct3D

| | |
|---|---|
| Frames flipped | 4,232, none declined |
| Triangles | 174 million, about 41,000 a frame |
| Batches | 2,498,459, about 590 a frame, 70 triangles each |
| Batches whose predecessor was not finished (`BreadcrumbLate`) | 2,182,658 |
| Waits for a slot that had to poll (`RenderDrainStalls`) | 516,757 |

| Time at 2.18 GHz | Seconds | Share |
|---|---|---|
| Outside the driver's Direct3D calls: 3DMark, the runtime and its software T&L | 209 | 54% |
| In Direct3D calls, in all | 178 | 46% |
| - of which engine draws | 121 | 31% |
| - - of which waiting for a batch slot | 88 | 23% |
| - of which the shared core's decoding | 57 | 15% |

No refusal, timeout or declined flip explains it.

## What it says

`d3d_g4.c` has two slots, each with its state, batch and vertices, and a draw
waits until the slot it wants is done. With 590 small batches a frame the CPU
runs two batches ahead and then stands still. The GM965, GM45 and G45 use the
same code.

That wait is at most 23% of this run. Taking it away entirely would make it
about 1.3 times as fast, not seven. The larger part is the CPU doing the
transform and lighting.

## Corrected

Our reply on 2026-12-15 expected `V9XD7.LOG`. It is absent here after a whole
run too. Why was not looked into.

## If taken up

More slots, as the Haswell engine got, is the likely first step. It can be
measured on a GM965 or GM45 machine. No Ironlake is in reach.
