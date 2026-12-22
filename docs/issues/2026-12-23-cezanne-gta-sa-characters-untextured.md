# Cezanne: GTA San Andreas characters lose their textures

Date: 2026-12-23. M-VEYK4N (Ryzen 9 5900HX, `1002:1638`, GitHub issue 27).

Status: open, a regression on main, not in a release. To settle before 1.11.0.
A fault that draws this way was found and fixed on the t630 the same day
([record](../decisions/2026-12-23-gcn-vertex-shaders-under-table-fog.md)): the
GPU vertex path ignored table fog. The game has not been run on the fix, and
the mip mapping option is unexplained.

## Reported

By the owner, on boot 300 with the `ati` package of main `cfcc24a2`:

- Every character is drawn without its texture: black at night, white or
  yellow by day, the colours of the
  sky band fixed earlier. It was right on the build before (`e6981c5f`).
- The game's mip mapping option is now greyed out.
- Quake 3 works.

They saved a picture, `regression_gta`, in `C:\V9XDIAG`. The machine was
offline when this was written, so it has not been seen.

## Suspected, not measured

`e6981c5f` to `cfcc24a2` includes `9738e3c6`, which claims hardware vertex
processing to DirectX 9 on GCN. If the game takes that claim, its vertex
work moves from Microsoft's CPU code to the driver's GPU vertex shaders.
Characters are the skinned models, so they would take a vertex shader path
the rest of the scene may not. The changed option fits changed caps too.

Reading that path (`v9x_d3d_vs9_piece`, `v9x_d3d_ff9_pixel_shader`,
`v9x_d3d_vi_draw_shader9_vs`) found no fault. V9XD9 (158 of 158) and DB3D8
with hardware vertex processing pass on this machine, so neither covers
the failing case.

## Next

1. Fetch the picture, and a draw log of a scene with a character
   (`V9XTRACE -grab`): the character draws' vertex shader, declaration,
   texture stages and textures.
2. A control HAL that withholds the claim, as for 3DMark03: characters
   right there would confirm the path.
3. A V9XD9 `/hwvs` row that fails the same way, then the fix. The Carrizo
   shares the code, so the row can run on the t630.
