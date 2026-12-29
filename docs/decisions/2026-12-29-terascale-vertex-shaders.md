# The HD 5450 shades its own vertices

Date: 2026-12-29. Machine: W9QI0DAD, Radeon HD 5450 (Cedar `1002:68F9`),
AMD FX-6300, boots 196, 199 and 200. Plan:
[TeraScale hardware vertex processing](../plans/ati-terascale-vertex.md).
Branch `terascale-dx9`; the build of boot 200 is `8f7ca7729` but for one
comment. Evidence: `docs/probe/terascale-vertex-hd5450-2026-12-29/`.

## What was measured

- V9XD9 passes whole. Its sixteen vertex scenes (`HwVs9`) are drawn once by
  the runtime's software vertices and once by the card, and no pixel differs
  by more than 8 in a channel. Every row of `/hwvs` passes: clip space,
  culling, points, table and vertex fog, the fixed function, held colours.
- V9XD32 passes at both depths.
- 3DMark03 declined no vertex draw that its log shows. Frames taken in a run
  of their own look right in every game test.

| 3DMark03 3.6.0, no frames taken | Vertices by the processor | By the card |
|---|---|---|
| Score | 553 | 1,675 |
| Game tests 1 to 4, fps | 19.4 / 5.6 / 3.0 / 1.7 | 51.7 / 15.6 / 9.5 / 7.2 |
| Processor score | 191 | 125 |
| Vertex shader, fps | 1.1 | 3.3 |
| Pixel shader 2.0, fps | 4.3 | 25.7 |
| Ragtroll, fps | 1.7 | 7.3 |

An earlier run on boot 199 scored 1,609.

| AquaMark 3, frames taken in both runs | Vertices by the processor | By the card |
|---|---|---|
| Score | 2,395 | 11,274 |
| Graphics / processor | 240 / 21,689 | 1,155 / 22,495 |
| Frames a second | 2.40 | 11.27 |

It ran on boot 200, a frame taken about every half minute, in some eight
minutes where the other took 37. The frames look right. The one from the fog
scene (3914) has none of the pale patches the earlier run had in frames 3870
and 4120 ([issue](../issues/2026-12-29-terascale-aquamark3-fog-patches.md)).

## What the first run showed wrong

Draws under a vertex shader and a ps_1_1 drew nothing on boot 196. The core
keeps a ps_1_1 in the table those draws look in only for an engine that
fetches the runtime's vertices in place, which this one does not. It now
does for one that runs vertex shaders too.

## Disputed: the processor score

It fell from 191 to 115 on boot 199. The guess was the change above, which
also sent the runtime's transformed vertices under a ps_1_1 through a wider
vertex. Those went back to their old path on boot 200 and the score came to
125: the second processor test gained (1.5 to 1.9 fps), the first did not
(16.2 and 16.1). So that was a small part of it. The rest is not explained.

## Merged with main

Boot 201 ran the merge with main at `5aea52550`, which culls draws whose
vertices the processor shaded. V9XD9 passes whole, its new culling rows with
it, as does `/hwvs`, and V9XD32 passes at 32 bits. At 16 it fails one row new
on main, T26, and plain main's driver fails it alike on this card
([issue](../issues/2026-12-29-hd5450-no-32-bit-device-in-a-16-bit-mode.md)).
The benchmarks were not run again on the merge.

## Not shown

- Any DirectX 9 game, and any other card of the group: Caicos, Juniper,
  Redwood and Turks take the same code and have not run it.
- The PC left the network on boot 196, minutes after the first run, as its
  monitor was unplugged
  ([issue](../issues/2026-12-24-ati-machines-stop-when-the-monitor-is-moved.md)).
  Boots 199 and 200 have run far more of the same drawing without a stop.
