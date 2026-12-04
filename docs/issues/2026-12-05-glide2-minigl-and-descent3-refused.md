# Glide 2: Quake II's and Half-Life's 3dfx MiniGL and Descent 3 refuse our GLIDE2X.DLL

Opened 2026-12-05. Machine: M-5CAPM3 (px-one, Radeon X1300 RV515,
Win98 SE, 1.3.0 release build, boot 74).

Status: fixed; Half-Life and Quake II measured drawing through Glide on
M-5CAPM3 (boot 75, `2f452225-dirty`); Descent 3 lists Glide, not run in
game (it asks for CD 1).

## Report

The owner, in the remote-help chat (2026-11-21 and 2026-12-04): "older
glide 2 stuff may not be implemented since i can't switch to glide mode in
Half-Life and Quake II", and later "Now i just lack glide 2x
functionality". GLIDE2X.DLL on the machine is the 1.3.0 package's
(86,016 bytes, the zip's size).

## What V9XGLIDE.LOG shows

`C:\V9XDIAG\V9XGLIDE.LOG`, fetched 2026-12-05:

| Program | Calls | Then |
|---|---|---|
| `HLDEMO.EXE` (2026-12-02 16:04) | grGlideInit, grSstSelect(0), grSstQueryHardware | grGlideShutdown; no grSstWinOpen |
| `QUAKE2.EXE` (2026-12-03 23:03) | grGlideInit, grSstSelect(0), grSstQueryHardware | grSstWinClose, grGlideShutdown; no grSstWinOpen |
| `DESCENT 3.EXE` (2026-12-02 16:07, twice) | grSstQueryBoards (the stub) | nothing else |
| `VIDEOSETUP.EXE` | grSstQueryBoards, grGlideGetVersion | nothing else |
| `GTA2.EXE` (2026-12-03) | a full session | drew; Glide 2 itself works on this card |

## Half-Life and Quake II: the MiniGL's window limit

Both games reach Glide through 3dfx's MiniGL, `3DFXGL.DLL`: Quake II's in
its own folder (155,648 bytes), Half-Life's in `GLDRV\` (137,728 bytes;
`GLDRV\DRVMAP.TXT` lists it as "3Dfx Mini Driver", and HLDEMO.EXE picks it
as the default GL driver when `glide2x` loads). The calls in the log are
the MiniGL's context set-up, read from both images with capstone after the
`grSstQueryHardware` call (Quake II's at 1000309F, Half-Life's at
10003177):

- the board's `fbRam` sets the largest window: 2 MiB 640x480, 4 MiB (and
  8 in Half-Life's) 1024x768, any other 1600x1200 in Half-Life's; a
  non-zero `sliDetect` also gives 1024x768;
- the window's client rectangle is then compared with that limit, and a
  larger window returns failure before `grSstWinOpen`.

Our `grSstQueryHardware` said 2 MiB (the common 4 MiB Voodoo Graphics
board), so any game window above 640x480 was refused, which fits an
800x600 desktop and game. The owner's game resolutions were not read; this
is the reading of the code, not a measurement of their settings.

Fix: report 4 MiB of frame buffer (`V9X_GLIDE_FB_MIB`, glide_dll.c). This
Glide opens every `GrScreenResolution_t` up to 1600x1200, so the larger
board promises nothing it cannot do. TMU memory stays at 2 MiB.

## Descent 3: grSstQueryBoards was a stub

Descent 3's only Glide call is `grSstQueryBoards`, which the manifest
listed as a stub returning zero (FXFALSE, no boards). It now fills
`num_sst` with 1 and returns FXTRUE, as the Reference Manual describes it
(callable before grGlideInit). Whether Descent 3 then draws through this
Glide is not known.

## Measured on M-5CAPM3, 2026-12-05

The ati package from `2f452225-dirty` (main plus this change and the
clip-guard counter) installed by `run-release-checks.ps1 -Machine x1300`
(boot 74 to 75, 7 of 7 probe runs exit 0; record in
`docs/probe/x1300-glide-guard-2026-12-05/`). GLIDE2X.DLL on the guest
hashes as the build's (SHA-256 B20AA2C0...).

- **Quake II** (`+set vid_ref gl +set gl_driver 3dfxgl +set gl_mode 4
  +map base1`): grSstQueryHardware now answers fb=4MiB, then grSstWinOpen
  res=8 (800x600) returns 1, and the level draws: after about 15 s,
  1,223,358 triangles drawn, 528,508 first refused and retried as CPU
  copies. The 24 logged refusals are all one state: a surface texture
  (storage/format 0101), MODULATE, alpha test GREATER 169, no blend - the
  2D overlay. That is the engine's own limit, not this change.
- **Half-Life** (`EngineGLDriver` set to `3dfxgl.dll` in
  `HKCU\Software\Valve\HLDemo\Settings` for the run, then back to
  `Default`; `+map hldemo1`): grSstWinOpen called once, 2,671,028 drawn and
  4,276,639 first refused then retried as CPU copies (the early refusal
  lines rolled out of the log). A frame grabbed by `V9XTRACE -grab:60x3`
  shows the corridor correctly textured at 800x600. With
  `EngineGLDriver=Default` Half-Life loads our OpenGL ICD instead, which is
  what the owner has been playing.
- **Descent 3**: Setup's "Redetect Available Rendering Devices" now lists
  "3Dfx Glide - Voodoo Graphics Family" beside OpenGL and Direct3D. With
  Glide chosen, Play stops at "Please insert Descent 3 CD 1", before any
  Glide call. The renderer was set back to Direct3D (`PreferredRenderer`
  3, `RenderingDeviceName` "Primary Display Driver" in
  `HKLM\Software\Outrage\Descent3`; confirmed in the launcher).

## Not done

- Descent 3 in game: asked of the owner.
- The CPU-copy share in both MiniGL games (30 % of Quake II's triangles,
  more than half of Half-Life's) is not looked at.
- Other Glide 2 games now see a 4 MiB frame buffer; NFS II SE, Carmageddon
  II and GTA2 have not been re-run with it.
