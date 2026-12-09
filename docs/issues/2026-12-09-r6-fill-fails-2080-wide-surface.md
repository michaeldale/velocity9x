# R6xx: a DirectDraw colour fill fails on a 2080-wide surface

Date: 2026-12-09. Machine: M-08VNTK, Mobility HD 4200 (`1002:9712`, the
RV610's R6xx DMA path), build `cf2193c6-dirty`. Status: open, cause not
looked for.

## What was seen

V9XFBCMP at 1366x768x32
(`docs/probe/rs880-hd4200-2026-12-09/panel/probes-1366/hd4200-before/fbcmp-V9XFBCMP.INI`):

- `WideWidth=2080` (1.5 times the screen, rounded to 32);
- `WideClaimed=1`;
- `WideCreate=00000000`;
- `WidePitch=8320`;
- `WideResult=FAIL-FILL`.

The whole-surface `DDBLT_COLORFILL` returned an error. The CPU lock and
writes before it worked. At 1024x768 the same check uses a 1536-wide
surface and passes on this chip (`install/`, `stage3-d3d/`).

The screen compare in the same run passes (`Differ=0`). Only surfaces
wider than some limit between 1536 and 2080 are affected, and the HAL
claims `DDCAPS2_WIDESURFACES` for them (`ddhal_core.c`), so a program
may create one.

## Where to look

`eng_r6.c` `v9x_r6_fill`. A declined fill should fall back to the CPU,
so an error reaching DirectDraw means something returned failure rather
than declining. Candidates:

- the tiled-depth branch, which hands non-matching fills to
  `v9x_d3d_r6_depth_fill`;
- a row-byte or count limit in `v9x_r6_dma_plan_fill`
  (8320 bytes a row; `V9X_R6_DMA_COUNT_MAX` is FFFEh dwords).

The RV630 and RV610 rows share the path, so the cause probably applies to
them too. Not checked on them.
