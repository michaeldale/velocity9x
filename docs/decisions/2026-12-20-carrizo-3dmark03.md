# 3DMark03 on the t630's Carrizo: completes, 287 3DMarks

Date: 2026-12-20. Step 8 of
[ati-carrizo-dx9-3dmark03.md](../plans/ati-carrizo-dx9-3dmark03.md).
Machine: HP t630 W9QI1ED7, Radeon R7E `1002:9874` (GX-420GI), boot 15,
branch `carrizo-dx9` ati set b3624550 (steps 1-7b). Desktop switched to
1920x1080x32 for the run (`V9XMSW.EXE /set:1920x1080x32`) and back to
x16 afterwards. Evidence:
[`../probe/t630-carrizo-3dmark03-b3624550-2026-12-20/`](../probe/t630-carrizo-3dmark03-b3624550-2026-12-20/).

## Before

On the 1.9.0 set as delivered (boot 5,
[baseline](2026-12-19-t630-carrizo-dx9-baseline.md)), 3DMark03 3.6.2
warned of no multitexturing, cubes, DXT, framebuffer alpha or stencil,
said it could run no game test, then exited with "Timer hardware not
found".

## Run

Started by the agent (`-Detach`) with default settings: 1024x768, no
anti-aliasing, optimal filtering, max anisotropy 4. It gave no warning.
Its menu selected Game Tests 1-4, CPU tests 2 of 2, feature tests 5 of 5
and no sound tests (`3dmark03-tests-selected.png`). Run 3DMark at
10:10:14; the "3DMark Score" window appeared between 10:21:24 and
10:22:09 (`window-watch.log`, the agent's window list every 45 s). The
640x480 stretch at 10:16-10:19 is the CPU tests. No dialog, fault or
restart.

| Test | Result |
|---|---|
| **3DMark Score** | **287** |
| GT1 Wings of Fury | 8.1 fps |
| GT2 Battle of Proxycon | 3.2 fps |
| GT3 Troll's Lair | 1.7 fps |
| GT4 Mother Nature | 0.8 fps |
| CPU Score | 76 (8.0 and 1.5 fps) |
| Fill rate, single texturing | 1012.1 MTexels/s |
| Fill rate, multi-texturing | 2378.3 MTexels/s |
| Vertex shader | 0.5 fps |
| Pixel Shader 2.0 | 2.5 fps |
| Ragtroll | 1.0 fps |

Recorded, not compared. Vertex processing is the runtime's on the CPU
(VertexShaderVersion 0; the GX-420GI's CPU score is 76), so the game
tests are bound by it as much as by the GPU.

## Driver side

The HAL snapshot taken after the run (`after-3dmark03-V9XSNA.INI`,
V9XTRACE) shows:

- `3DMARK03.EXE d3d-contexts=11`.
- `IndexedEngineCalls=847070`, `IndexedEngineDeclined=0`,
  `IndexedDeclineRange=33`.
- Every engine, ring-space, breadcrumb and flip-wait timeout 0;
  `WatchFaultCode=0`.
- **`BatchesEngineRefused=2`**. The snapshot keeps no reason for them;
  not looked into.
- `V9XD7.LOG`: 11 volume textures created and 9 volume uploads, DXT cell
  writes (`texblt-cells`), and no refusal lines.

**"Timer hardware not found" did not recur.** It has not appeared on any
boot since 5 (10-15 checked). `QueryPerformanceFrequency` read the same
1193180 Hz throughout, so this run does not explain it.

## Not covered

- What the tests drew: screenshots show only the desktop while
  3DMark03 is full screen on this machine, and no frame was grabbed. A
  passing run is not a picture checked by eye.
- Why two batches were refused.
- DXT textures larger than one tile, two-unit indexed draws and DXT
  cubes: 3DMark03 exercised these paths, but nothing measured them
  directly.
- Mullins (M-JJN1ZZ): none of this plan has run there.
