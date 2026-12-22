# Cezanne: GTA San Andreas characters lose their textures

Date: 2026-12-23. M-VEYK4N (Ryzen 9 5900HX, `1002:1638`, GitHub issue 27).

Status: open, a regression on main, not in a release. To settle before 1.11.0.
A fault that draws this way was found and fixed on the t630 the same day
([record](../decisions/2026-12-23-gcn-vertex-shaders-under-table-fog.md)): the
GPU vertex path ignored table fog. The fix is on this machine since boot 308
and its tests pass there
([record](../decisions/2026-12-23-cezanne-table-fog.md)). The owner has been
asked to try the game; the mip mapping option is unexplained.

## Reported

By the owner, on boot 300 with the `ati` package of main `cfcc24a2`:

- Every character is drawn without its texture: black at night, white or
  yellow by day, the colours of the
  sky band fixed earlier. It was right on the build before (`e6981c5f`).
- The game's mip mapping option is now greyed out.
- Quake 3 works.

Their [picture](../probe/cezanne-table-fog-5bbdb568-2026-12-23/regression-gta-boot300-960.png)
shows every character in one flat colour, the yellow of the haze, and the
rest of the scene textured.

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

The third is done. The first two only if the game is still wrong.

1. A draw log of a scene with a character
   (`V9XTRACE -grab`): the character draws' vertex shader, declaration,
   texture stages and textures.
2. A control HAL that withholds the claim, as for 3DMark03: characters
   right there would confirm the path.
3. A V9XD9 `/hwvs` row that fails the same way, then the fix. The Carrizo
   shares the code, so the row can run on the t630.
