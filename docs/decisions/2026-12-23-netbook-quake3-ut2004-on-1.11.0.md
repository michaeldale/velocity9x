# GMA 950 netbook on 1.11.0: the UT2004 botmatch runs 9.9 fps against 4.2 in November, Quake 3's demo001 18.7 against 14.8 in October

Date: 2026-12-23. Machine: W9QI2BE2 (Atom N280, 945GSE, GMA 950), boot
509, the released 1.11.0 `intel-gma` package (`d7914d7c`; `BuildsAgree=1`).
Evidence:
[`../probe/netbook-quake3-ut2004-2026-12-23/`](../probe/netbook-quake3-ut2004-2026-12-23/).

Michael asked for the earlier Quake 3 and UT2004 runs to be repeated, to
see whether the driver has become faster.

## Results

| | Before | 1.11.0, run 1 | 1.11.0, run 2 | Change |
|---|---|---|---|---|
| Quake 3 demo 1.11, `timedemo` `demo001` | 14.8 fps (90.9 s) | 18.7 fps (71.8 s) | 18.8 fps (71.7 s) | +27 % |
| UT2004 demo, botmatch, average | 4.23 fps | 9.95 fps | 9.91 fps | 2.3 times |
| UT2004, minimum / maximum | 1.83 / 32.2 | 4.04 / 32.7 | 2.70 / 33.7 | |

"Before" for Quake 3 is `1a0c6e6c`'s OpenGL driver over 0.24.0
([record](2026-10-22-netbook-arb-multitexture-quake3.md)). For UT2004 it is
boot 332: the 0.49.0 driver with a newer HAL
([record](../issues/2026-11-13-haswell-ut2004-demo-dxt5-cube-create-refused.md)).
The four other November runs gave 2.74 to 4.35.

## How they were run

- **Quake 3:** 640x480x16 desktop, the game's own saved settings (`r_mode
  3`, 16-bit colour and Z, `r_picmip 1`), demo started from the console,
  twice in one process. Sound failed to start in both October and now.
- **UT2004:** the November command line (`dm-rankin`, 12 bots, 77 seconds,
  `-nosound`), 640x480, 32-bit back buffer, 32-bit depth buffer, the same
  `UT2004.ini`. Run 1 started from a 640x480x16 desktop. Run 2 started from
  1024x576x16, November's desktop mode; the result is the same.
- Both games ask for no vsync in their settings, as they did before
  (`r_swapInterval 0`, `UseVSync=False`), so the figures compare with the
  earlier ones.

## What the counters say

Quake 3: every batch was drawn by the chip (`hw-refused=0`, `cpu=0`). In
October 44 batches went to the CPU path.

UT2004, one botmatch each:

| | boot 332 | 1.11.0, run 1 |
|---|---|---|
| Triangles | 65,395,277 | 65,504,503 |
| `BatchesEngineRefused`, `I9xxDrawsRefused`, `Dp2Undrawn` | 0, 0, 0 | 0, 0, 0 |
| Texture locks (`LockKindTexture`) | 1,180,565 | 6,856 |
| `MipTreeDeclined` | 26,730 | 0 |
| `D3dTextureRefusedBounds` | 24 | 0 |
| Shader triangles (`Ps11Fogged`) | 0 | 26,916 |

The 1.11.0 column counts since the start of boot 509, so it includes the
release probes and Quake 3 as well as the botmatch. That makes the fall in
texture locks larger, not smaller.

Three frames caught during run 2 (`ut2004-frames.jpg`) show the map with
its lightmaps, the players and the weapon effects, with nothing visibly
missing. The one frame kept from boot 328 was evenly lit.

## What this does not show

- **Which change did it.** Six weeks of changes lie between the runs and
  they were not separated. The fall in texture locks fits textures staying
  loaded where in November they were uploaded again and again. The likeliest
  cause is compressed (DXT) textures, which this chip got in 1.4.0
  ([record](2026-12-07-gen3-dxt.md)); boot 332 ran on uncompressed ones. The
  32 MiB texture pool is not it: 0.49.0 already had it. That is an inference
  from the counters, not a test. The vertex buffer draws new in 1.11.0 were
  not measured on their own here.
- **That only the driver changed.** VelocityCore 0.1.0-test is installed
  now and was not then. No run was made without it.
- **Quake 3 frames during the demo.** The menu and console were seen and are
  right; no frame of the demo itself was grabbed.
