# DDI 9 on Haswell, with lightweight mip chains (step H1)

Date: 2026-12-10. Machine: the i5-4570 (W9QI5A83, HD 4600 8086:0412),
Windows 98 SE, DirectX 9.0c, desktop 1024 × 768 × 16. Plan:
[`haswell-ps20-ps30-pixel-shaders.md`](../plans/haswell-ps20-ps30-pixel-shaders.md),
H1. Evidence:
[`docs/probe/haswell-ddi9-h1-2026-12-10/`](../probe/haswell-ddi9-h1-2026-12-10/).
Starting point (DDI 8 fallback, same day):
[`docs/probe/hd4600-main-a0d9f43f-2026-12-10/`](../probe/hd4600-main-a0d9f43f-2026-12-10/README.md).

## What changed

Gen3's step G1 ([`2026-12-07-gen3-ddi9.md`](2026-12-07-gen3-ddi9.md)),
applied to Haswell's trees in `d3d_hsw.c`:

- `create_surface` sends a lone texture marked
  DDSCAPS3_LIGHTWEIGHTMIPMAP to `create_miptree`, which places the whole
  tree for it: every level its edges allow, up to
  `V9X_HSW_MIP_LEVELS_MAX`.
- The top is remembered by its offset in a hashed table of 512 slots with
  its level count, as Gen3 does. Any tree placed at an offset clears a
  stale record there; `destroy_surface` clears it with the block.
- `v9x_d3d_hsw_mip_levels` reads that record first, so the sampler gets
  the levels where the tree put them.
- `v9x_d3d_hsw_texture_level` answers the core's TEXBLT for levels 1 and
  up, at the tree's pitch (a block row for BC1-3).
- The Haswell ops table sets `ddi9` 1, `draw_shader9` 0 (H4) and
  `texture_level`. Sandy Bridge's and Ivy Bridge's tables are unchanged:
  they stay at DDI 8 until H6.

No new exported function.

## What was measured

The HAL alone was swapped by WININIT and `reset` (boot 447 to 448),
SHA-256 3582CBFF… matched; the rest of the set is main a0d9f43f's from the
starting-point run.

1. **The handshake.** The DX9 runtime asked GETD3DCAPS9 and got it with
   DDI 9 on (`gdi2-caps9 00000130 00000130 00000001`), and a DDI 9
   context drew (`dx9-summary`, DP2 ops 47h, 49h, 4Fh and 50h;
   `V9XD7-run.LOG`, this run's lines only).
2. **V9XD9** (`V9XD9.TXT`): `Result=PASS` at PS 1.1.
   - Scissor now passes; at the DDI 8 fallback it was
     `SKIP-NOT-CLAIMED`. RasterCaps (`Caps09`) gains SCISSORTEST,
     01000190h against 190h.
   - Mip9 reads 40h at LOD 1 and 80h at LOD 2: the lightweight chain's
     levels are sampled.
   - Draw, Line9 and Npot9 pass. Point9 is `PASS-PARTLY-NOT-CLAIMED`, as
     at DDI 8: sized points, sprites and the TL z cut are not claimed on
     Haswell.
   - Every PS 1.x-3.0 and 5f row is `SKIP-NOT-CLAIMED`; Alpha9 skips and
     PoolZ9 has no device, as before.
3. **V9XD32** (`V9XD32.TXT`): `Result=PASS` (DX7 and DX8 rows, T19
   PS 1.1 included).
4. **The DX9 debug runtime** (`V9XODS-debug-runtime.TXT`, LoadDebugRuntime
   1 for the run, then back to 0): "Hal SWVP device selected", "HalDevice
   Driver Style 8" (as on the Oland and Gen3 at DDI 9), no error; only
   V9XD9's own redundant-state warnings. V9XD9 under it: `Result=PASS`.

## Not measured

- **Mip9 at DDI 9 without the chain placement.** Not run on Haswell. That
  it would sample level 0 is inferred from Gen3's measurement and the
  code: a lone lightweight top was left to DirectDraw, one level.
- **3DMark 2001 SE at DDI 8 after the change.** Not run (Michael). The
  change is confined to surfaces marked lightweight, which only the DX9
  runtime makes; V9XD32's DDI 8 rows pass. A reading plus a probe, not a
  benchmark.
- **Trilinear between lightweight levels, DXT and signed lightweight
  chains, lightweight cubes.** Only an R5G6B5 2D chain was drawn, with
  point mip filtering.
- **A DirectX 9 game.** None run.
