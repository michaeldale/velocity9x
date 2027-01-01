# Release 1.15.0: what is in, what waits, what is owed

**2027-01-02:** frozen at `d26b741fe`, gate passed, [checks](../decisions/2027-01-02-1.15.0-release-checks.md) done. `m92-shaders` stays out.

Started 2027-01-01, as GitLab's main stood at `dce4eb70b`. Rolling: strike a
line when it is done. What users read is `CHANGELOG.md`; this page is for
whoever makes the release. The steps are `docs/RELEASING.md`.

## In, by who gains

- **RTX 3080:** OpenGL and Glide; up to 256 MiB for games; textures without
  mipmaps at full speed; water, HDR exposure and black models in the Half-Life
  2 episodes; Blood Money starts; occlusion queries.
- **GT 630:** DirectDraw, Direct3D 7 to 9 (shaders 2.0), OpenGL and Glide on
  the card; rated clock; 1440x900.
- **Radeon HD 5000 to 8000, t630, Cezanne:** the card draws the pointer; games
  in 256 colours; brightness sliders (not Cezanne); clip planes; 4K monitor
  sizes on AMD PCs and in their right shape; small 16-bit sizes, which Assault
  Rigs needs; Formula 1's menu and colours (3DCIF).
- **Radeon X1200:** Direct3D through a command ring; two textures a pass, Z24S8.
- **Intel HD 2000 to HD 4600:** pages no longer flash at 800x600; brightness
  sliders; laptop Ivy Bridge GT1 recognised.
- **GeForce 210, 9500 GT, 9800 GT, GTS 250:** no black strip; no stretched
  textures on the last three.
- **Every card:** F.E.A.R., Episode One and Two, Need for Speed Porsche, GTA
  San Andreas; every resolution offered; DirectX 9 screenshots; faster texture
  uploads on some PCs; no freeze at a screen grab.

## Finished or nearly so, not on GitLab's main

Each belongs to another session. Merge it or leave it out before the freeze.

| Branch | What | State |
|---|---|---|
| `main`, this checkout only | destroyed surfaces looked up, AquaMark 3 26 to 29 frames/s on an HD 4600; a plan for Display Properties pages | committed, not pushed |
| `m92-shaders` | R6xx and R7xx: DirectX 8 and 9 shaders, 24-bit depth | its laptop went offline; DirectX 9 not run |

## Owed before a release

- Freeze main, then one full gate on the frozen commit.
- Release checks on the machines. These shared changes ran on few cards:
  DirectX 9 screenshots, `ColorFill` and `UpdateSurface` (VMware and the RTX
  3080); the freed render target (RTX 3080); new vertex types (RTX 3080, not a
  Radeon); memory in front of the frame buffer (Radeons).
- Blood Money, F.E.A.R. and the episodes: nobody but us has looked at Blood
  Money yet. Ask the RTX 3080's owner.
- `README.md` against the changelog, `CHANGELOG.md`'s date.

## Say so in the notes

- The X1200's command ring stalled in 3DMark 2001 SE with V9XTRACE's frame grab armed,
  and in none of five runs without it. Left for a later release
  ([record](../issues/2027-01-01-x1200-offline-in-3dmark2001-z24.md)).
- One HD 5450 still stops in 3DMark03, and the cause is not known
  ([record](../issues/2026-12-31-hd5450-cp-stall-3dmark2001.md)).
- RTX 3080: games at the desktop's own resolution are limited to 94 MiB
  ([record](../issues/2027-01-01-rtx3080-games-reload-textures-every-frame.md)).
- GT 630: no DirectX 9 game has been run; DirectX 8 point sprites are slower
  than before DirectX 9.
- 9500 GT: 1.14.0's brightness control is gone.
