# GCN: every DirectX 9 vertex shader draw dropped, so GTA San Andreas has no people

Date: 2026-12-28. M-VEYK4N (Ryzen 9 5900HX, `1002:1638`), reproduced on the
HP t630 (R7E, `1002:9874`).

Status: FIXED, measured on the t630 and confirmed by the owner of M-VEYK4N in
the game on 1.13.0. Never in a release: 1.12.0 does not have it.

## Reported

By the owner on `3046747f0`, boot 355, within five minutes of starting GTA
San Andreas: the player and every other person are invisible, and only the
guns they hold are drawn.

## Cause

PR 93 gave the HD 4600 vertex shaders, and with them a parser and a table of
its own in the shared core. `v9x_d3d_ddi8_draw` pairs the bound function
there first, and drops the draw when it did not parse. The GCN engines
translate DirectX 9's vertex functions themselves (`draw_shader9_vs`), and
that path was reached only after the drop. No pair parsed on them, so each
draw under a vertex shader went.

- M-VEYK4N's `V9XPS.LOG`, boot 355: `vs-summary` counts 1,995, 13,438, 7,916
  and 12,182 dropped draws in four contexts, and none drawn.
- Fixed-function draws are not touched, which is why the city and the guns
  were there.

Every GCN chip whose driver claims vertex shaders takes this path. Evergreen
and Trinity claim none.

## Why no test said so

V9XD9's `HwVs9` said FAIL on the t630 the same morning. It was recorded in
[the black buildings record](2026-12-28-cezanne-gta-sa-buildings-black.md)
as a fault of its own, because it failed the same way without that fix. It
had stopped before its first draw: it makes a vertex shader 3.0 program with
the others, which a card claiming 2.0 refuses, and gave up on all of them.
The control was `9b78a497e`, which has PR 93, so it could not show a
regression from it.

The test now leaves out what the HAL does not claim: case 17 below vertex
shader 3.0, and case 5 where no user clip plane is claimed.

## The fix

The pairing runs only for an engine without `draw_shader9_vs`. The GCN
engines get the order they had in 1.12.0.

On the t630, with one V9XD9 for the first two columns:

| `HwVs9` | `9b78a497e` | fixed |
|---|---|---|
| Vertex shader cases, 14 | every pixel lost | 0 pixels differ |
| Fixed-function cases, 2 (3 and 7) | 0 differ | 0 differ |
| Case 5, user clip plane | lost | differs: none is claimed |

With case 5 left out as well: 160 PASS, none FAIL. The seven release probe
runs pass.
Files: [`../probe/t630-vertex-shaders-dropped-2026-12-28/`](../probe/t630-vertex-shaders-dropped-2026-12-28/).

## Open

- The owner's GTA run on the fixed driver.
- The R7 250 and R3E, which run the same code, have not run it.

## Closed, 2026-12-29

The owner of M-VEYK4N, on 1.13.0: "All persons are visible" (chat, 2026-12-28
21:41 UTC, and again after a long session on 2026-12-29). The R7 250 and R3E
are still not run on this fix as far as this record knows.
