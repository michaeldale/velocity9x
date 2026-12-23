# Cezanne: GTA San Andreas characters lose their textures

Date: 2026-12-23. M-VEYK4N (Ryzen 9 5900HX, `1002:1638`, GitHub issue 27).

Status: FIXED, confirmed by the owner at boot 310 on `d8e91116`: "The
characters are back", with their textures. It was never in a release.
The first fix, table fog on the GPU vertex path
([record](../decisions/2026-12-23-gcn-vertex-shaders-under-table-fog.md)), was
not the cause: on it, at boot 308, the owner says "Nothing changed". The
game's own shaders, recorded at boot 309, write a fog value that runs the
wrong way, which fogs near characters fully
([record](../decisions/2026-12-23-dx9-claims-eye-depth-fog.md)). The driver now
tells DirectX 9 of eye-depth table fog, so that the game need not use that
value. The shadows, wrong on the same build, have their own
[record](2026-12-23-cezanne-gta-sa-shadows-squares.md).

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

The first is done, with a recorder that sees shader draws. The second only
if the game is still wrong on boot 310's build.

1. A draw log of a scene with a character
   (`V9XTRACE -grab`): the character draws' vertex shader, declaration,
   texture stages and textures.
2. A control HAL that withholds the claim, as for 3DMark03: characters
   right there would confirm the path.
3. A V9XD9 `/hwvs` row that fails the same way, then the fix. The Carrizo
   shares the code, so the row can run on the t630.

## Closed, boot 310

The owner says the characters have their textures again. The mip mapping
option can be changed after starting the game, and is grey only once a game
has been loaded. That may be the game's own behaviour; it was not compared
with another driver.

Later the same day the owner said mip mapping is on, and that they think the
game refuses to change it while a game is running; they had not looked at
the option closely before.
