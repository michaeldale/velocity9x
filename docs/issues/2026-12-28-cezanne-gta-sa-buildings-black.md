# Cezanne: GTA San Andreas's buildings and streets turn black after a while

Date: 2026-12-28. M-VEYK4N (Ryzen 9 5900HX, `1002:1638`, GitHub issue 27).

Status: FIXED in 1.13.0, confirmed by the owner in the game on 2026-12-29.
A cause that draws exactly this is found, reproduced on the HP t630
and fixed in the source. On M-VEYK4N the table did run full in the session
where the buildings turned black. The fixed driver is installed there since
boot 355. There every person in the game was invisible,
[another fault](2026-12-28-gcn-vertex-shader-draws-dropped.md); in that short
session the table did not run full.

## Reported

By the owner in the remote-help chat:

- 2026-12-26, on `e97c11bc`: after half an hour of play, buildings and
  streets are randomly drawn black. Opening the menu and resuming draws
  everything right.
- 2026-12-28, on `79c37149` (1.12.0): right again after Alt+Tab too. It
  comes sooner when driving. Outside Los Santos it takes longer.

## The cause found

From DirectX 7 up the driver turns a texture's CreateSurfaceEx handle into a
record of its own (`v9x_d3d_ddi7_texture`). There were 4,096 records for the
whole system. When none is free the texture gets none, a counter
(`D3dTextureTableFull`) goes up, nothing is logged, and the engine samples
an unbound texture, which reads (0, 0, 0, 1): black.

A record is not freed when its texture is. DirectX 8 and 9 entries hold the
driver's own copy of the surface, so DestroySurface, which looks for the
runtime's surface, does not match it. The record stays with the handle until
the handle is used again, or until the context goes. So a game that streams
textures comes to hold one for every handle it ever drew from.

GTA San Andreas had handles to 5,449 on boot 263
([record](2026-12-19-cezanne-gta-sa-quits-before-menu.md)). The handle table
was raised from 4,096 to 16,384 for that (`e528e4f9`). The record table
beside it was left at 4,096.

A device reset, as Alt+Tab causes, makes a new context and frees every
record. That fits the owner's cure. Why the menu alone cures it is not
known.

## Measured on the t630

W9QI1ED7, Radeon R7E `1002:9874`, 128 MiB heap, boot 99, the driver
installed there since 2026-12-26. V9XD9 has a new switch, `/textures:N`,
which gives each texture its own colour, never black, and reads every one
back:

| Stage | Textures | Wrong |
|---|---|---|
| 4: hardware vertex processing, GTA's path | 5,000 live, 16x16 | 904, all pure black, from number 4,096 |
| 1: transformed vertices | 5,000 live, 16x16 | 904, all white, from number 4,096 |
| 2: made, drawn and released 64 at a time | 12,000, 16x16 | 0 |
| 3: 160 MiB of textures in the 128 MiB heap, twice | 640, 256x256 | 0 |

Run twice with the same counts. All stages in one run on one device: after
stage 1 had filled the table and released its 5,000 textures, all 12,000 of
stage 2 were wrong. That is the record staying with its handle.

## Killed

- **Video memory running out.** Stage 3 passes: the runtime evicts and
  uploads again.
- **A record lost with every texture.** Stage 2 passes: the handles, and
  their records, are used again.
- **Draws dropped.** The game's log has no declined draw and no dropped
  triangle.

## Against it

A snapshot of the owner's boot 354, taken after GTA had closed, 42 minutes
up, reads `D3dTextureTableFull=0`, with 9,373 textures placed over 7
contexts. Nothing had been black by then, the owner says.

## The owner's session with the fault

The same boot 354, old driver `79c37149`. The owner went on playing,
reported black buildings at 09:18Z and again at 09:34Z, and closed GTA. The
snapshot then taken, 96 minutes up:

| | before any black | after |
|---|---|---|
| `D3dTextureTableFull` | 0 | 343,681 |
| `CountD3dContextCreate` | 7 | 17 |

So the table was full in the session that showed the fault, and not in the
part that did not. It does not show that every black surface was one of
those.
Snapshot: `V9XSNAP-m-veyk4n-boot354-after-black.INI`, in the folder below.

## The fix

`V9X_D3D_TEXTURE_COUNT` is 16,384, a record for every handle, 256 KiB. A
check at compile time keeps it no smaller than the handle table.

On the t630, boot 100, `7d81877d8-dirty` (the installed HAL's hash is the
build's): **all four stages pass, 0 of 5,000 wrong in stages 4 and 1**. The
seven release probe runs pass. V9XD9's own rows: 158 pass; `HwVs9` alone fails, and
fails with identical numbers on `9b78a497e` without the fix. It was hiding
[a regression from PR 93](2026-12-28-gcn-vertex-shader-draws-dropped.md), fixed
the same day.
Files: [`../probe/t630-texture-records-2026-12-28/`](../probe/t630-texture-records-2026-12-28/).

The cost: DestroySurface searches the whole table. Stage 2 went from
3.9 s to 6.1 s for 12,000 textures, about 0.2 ms a texture on the t630.
The owner's 42 minutes released 9,380 surfaces.

## Open

- The owner's run on the fixed driver, `3046747f0`, installed 2026-12-28
  (boot 355, all nine files match the build). If buildings still turn black:
  V9XTRACE, from `C:\WINDOWS\SYSTEM`, before the menu or Alt+Tab. The copy
  in `C:\V9XDIAG` on that PC is older and reads `abi-mismatch`.

## Closed, 2026-12-29

The owner installed 1.13.0 by hand on 2026-12-28 and played a long session:
"The black buildings and streets are gone. All persons are visible" (chat,
2026-12-29 00:51 UTC). No snapshot of that session was found, so
`D3dTextureTableFull` was not read after it. The game crashed once at the end of
the session: [its own record](2026-12-29-cezanne-gta-sa-crash-after-long-play.md).
