# Unreal Tournament in 3dfx mode: the calls our Glide 2 library did not have

2026-12-23. From the Cezanne report
([issue](../issues/2026-12-23-cezanne-unreal-tournament-glide-black-window.md)).
Reproduced on the GMA 950 netbook with the full game, so the fault was in the
shared Glide library and not in the Cezanne's engine.

## Cause

The game's `GlideDrv.dll` asks `grSstScreenWidth` and `grSstScreenHeight` for
the size after each open and makes its viewport from the answers. Both were
generated stubs that return 0. The viewport was 0x0 and the game drew
nothing: 0 buffer swaps on both machines.

The display change in the owner's log and the failed first open are not the
cause. The netbook showed the same black window without either being touched.

## What it needed after that

From the game's disassembly and the log. All of these were stubs too:

| Call | Used for |
|---|---|
| `grDrawPolygonVertexList` and its three relatives | every world surface; drawn as a fan |
| `grTexDownloadMipMapLevel`, `...Partial` | all textures, one level at a time |
| `guAlphaSource`, `guTexCombineFunction` | the combine units |
| `guFogTableIndexToW` | the fog table |

Two states were accepted and ignored:

- `grDepthBiasLevel`: the game draws decals and detail textures with it. It is
  now applied to the vertex depth, in the Glide 3 library too.
- The detail texture's combine, a texture faded to a constant by the vertex's
  alpha. It is now drawn as inverse-alpha fog.

Neither bias size was compared with a real Voodoo.

## The CPU copies

The first build that drew sent 35,222 of 235,029 triangles through the CPU.
The game leaves the alpha unit at "texture" for opaque walls and lightmaps,
where nothing reads alpha. Beside a modulated RGB565 texture that is a pair
no single-unit engine has, so the draw was refused and redrawn from a CPU copy.
The library now picks the pair Direct3D's MODULATE means for the texture's
format whenever no blend factor or alpha test reads alpha.

Submit time in one intro window on the netbook, not the same frames: 9,941 to
1,868 million cycles, with 0 CPU copies.

## Measured

[Census](../probe/ut-glide-2026-12-23/census.txt), all with `3aced291` plus
this change:

| Machine | Run | Triangles drawn | Refused | CPU copies |
|---|---|---|---|---|
| GMA 950 | UT, DM-Deck16][ | 878,431 | 0 | 0 |
| GMA 950 | Need for Speed II SE race | 954,430 | 0 | 0 |
| Cezanne | UT demo, the owner playing, 2,376 frames | 1,935,728 | 0 | 0 |

- The netbook's standing view runs at 30 frames a second (448 frames in
  15.0 s, vsync on). World, bots, weapon, status display and menu are right by
  eye ([frame](../probe/ut-glide-2026-12-23/netbook-dm-deck16.png)).
- The owner of the Cezanne: "YESSS WORKING".
- Need for Speed II SE is the check that other games still draw
  ([frame](../probe/ut-glide-2026-12-23/netbook-nfs2se-race.png)). It first
  quit before its menu; the 1.8.0 library did the same. Its disc was on E:
  where its path file says D:.
- V9XGLIDP passes on the netbook.
- `run-checks.ps1` passes. The host tests for the depth bias, the fade and the
  alpha pair are new.

## Not covered

- Two three-triangle draws in the intro were refused for a negative 1/w at
  the screen's edge. No fault was seen on screen.
- No Glide 3 game was run with the depth bias change.
- Other chips: the calls are shared, but only the GMA 950 and the Cezanne ran
  the game.
