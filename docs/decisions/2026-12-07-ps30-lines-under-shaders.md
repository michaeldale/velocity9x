# Lines under a 2.0-3.0 pixel shader drawn on the GCN engine

Date: 2026-12-07. Machine: the i5-4570 with the R7 250 (Oland), Windows 98
SE, DirectX 9.0c, PS 3.0 claimed. Plan: [`directx9c-shader-model-3.md`](../plans/directx9c-shader-model-3.md),
after 5f7. Evidence: [`docs/probe/line9-oland-2026-12-07/`](../probe/line9-oland-2026-12-07/).

## Measured

V9XD9's new Line9 row draws a red line list on blue: a horizontal line
and a vertical one, read along each and beside them. It ran once
through fixed function and once under a ps_2_0 (`mov oC0, c31`).

On the HAL from 4bcfb8e6 (`V9XD9-before.TXT`):

- Line9Ff passed.
- Line9Ps read blue at all six points: nothing was drawn. The 2.0
  batch's sink had no line callback, so the walker counted every line
  undrawn. Point lists had the same gap until 5f6.

## What changed

`v9x_d3d_ps9_line` draws a line as the 1.x path does
(`v9x_d3d_ps_line`):

- `v9x_dp2_line_quad`'s one-pixel quad;
- each corner the wide vertex of its end (A A B A B B);
- a triangle the cull mode would remove, turned round;
- each triangle through `v9x_d3d_ps9_add`, so the viewport and depth
  cuts apply.

The 2.0 batch's sink takes it.

## Card

This tree's HAL. Line9Ff and Line9Ps pass, and V9XD9 is `Result=PASS`
with every earlier row. V9XD32 is `Result=PASS`.

## Not covered

- No host test. The sink is glue in `d3d_core.c`, which the host does
  not build; the quad and the cuts it uses are host-tested.
- Line width beyond one pixel. Direct3D 9 has none to claim.
