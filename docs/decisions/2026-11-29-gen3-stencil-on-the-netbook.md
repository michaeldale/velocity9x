# Gen3 draws the Direct3D stencil test: V9XD32 T24 on the netbook

Date: 2026-11-29. Machine: the netbook (W9QI2BE2, GMA 950, 945GSE),
boot 381. Build: branch `stencil` at 0567b3d4 plus the uncommitted T24
probe (build id `0567b3d4-dirty`; T24 was committed next as ca89b1db),
installed whole by `run-release-checks.ps1 -Machine gma950` (8 of 8 by
hash). Evidence: `docs/probe/2026-11-29-gen3-stencil-netbook/`.

## What was measured

V9XD32's T24 (`tools/diag/d3d32_probe_win32.c`): a DirectX 7 device on
a 640x480 off-screen target with a D24S8 Z surface attached
(DDPF_ZBUFFER | DDPF_STENCILBUFFER, 32 bits, 8 of stencil), cleared to
black, depth 1.0, stencil 0; four parts, each read back by Lock.

| Part | What | 32 bpp (`/ddi6`) | 16 bpp (`/ddi6 /bpp16`) |
|---|---|---|---|
| a | REPLACE ref 1 mask, then EQUAL 1 green | 00FF00 in, 0 out | 07E0 in, 0 out |
| b | REPLACE ref 2, ZBUFFER-only clear, EQUAL 2 blue | 0000FF in, 0 out | 001F in, 0 out |
| c | near grey, far yellow with ZFAIL INCR, EQUAL 1 magenta | FF00FF in, FFFF00 out | F81F in, FFE0 out |
| d | REPLACE ref 3 under write mask 01h, EQUAL 1 cyan | 00FFFF in, 0 out | 07FF in, 0 out |

`T24Result=PASS` at both depths; `T24StencilCaps=000000FF` (all eight
ops). The Z cells read back: A's centre `01FFFFFF` (stencil 1 kept,
depth far: part b's Z-only clear reset depth across the whole surface
and left A's stencil), B's `02800000` (stencil 2, depth 0.5 from its
EQUAL draw after that clear).

So, on this part, with the fields as Mesa 20.3.5 gives them:

- S5's stencil fields (reference 23:16, function 15:13, ops 12:4, the
  two enables) test and write as Mesa's headers say.
- `_3DSTATE_MODES_4` is `0x6D000000` (CMD_3D | 0x0d << 24). The plan's
  first value, 0x76 from Gen2's `i830_reg.h`, is Gen3's
  COORD_SET_BINDINGS; it was caught at the bench, by the collision with
  this driver's own constant, before anything was emitted.
- The write mask in MODES_4 governs with S5's write enable always set,
  as both Mesa drivers set it (part d).
- A depth-only clear of the D24S8 cell keeps the stencil byte (part b,
  and cell A).
- With the depth test off, a draw that needs the stencil binds the depth
  buffer with ALWAYS and no depth writes (parts a and d draw with
  ZFUNC ALWAYS).

Every other probe passed on the same boot (V9XD32 at DDI 5 and 6,
V9XGLP, V9XGLIDP, V9XR3DP, V9XWPRS, V9XFBCMP;
`release-checks-summary.md`).

## OpenGL (step 10), boot 383

Build 9a42ed53 plus step 10 (format 3, the DirectDraw 4 stencil surface,
the colour-masked draw), installed whole; reports in `opengl/`.

- The ICD lists format 3: 16 colour bits on this desktop, 24 depth, 8
  stencil, not generic. `ChoosePixelFormat` for a stencil request picks
  it (`StencilChosen=3`, `StencilChosenIcd=1`). For stencil with
  accumulation it picks generic format 7 (`StencilAccumChosenIcd=0`):
  Tux Racer 1.1's request still lands on Windows' software formats
  until the ICD offers accumulation. GLQuake's request still picks
  format 1.
- The first attempt reported `STENCIL_BITS` 0 on format 3: DirectDraw 1's
  CreateSurface refused a Z buffer described by its pixel format
  (`hr=80070057`, `V9XGL-format3-ddraw1-refused.LOG`), and the drawable
  fell back to D24X8 as designed. The ICD now makes that surface through
  IDirectDraw4 and hands back its IDirectDrawSurface, as T24 made it
  through IDirectDraw7.
- The second reported EQUAL right and INCR wrong: the INCR passes drew
  with every colour channel masked, and Gen3's `accepts()` refused any
  render-interface draw whose write mask was not all three channels, so
  they never reached the engine. Such a draw now goes as blend ZERO, ONE.
  A partial colour mask is still refused.
- `V9XGLP /format:3` then: `StencilResult=PASS` (EQUAL inside the
  REPLACE mask through a depth-only clear, two colour-masked INCR passes
  under write mask 07h counting to 2, `STENCIL_WRITEMASK` reads 7).

## Tux Racer 1.1 demo (2026-11-30, boot 383)

`docs/probe/2026-11-29-tux-racer-demo-netbook/`. The demo sets format 3
itself and runs on the ICD: its menus, then a practice race on Bunny Hill
windowed at 640x480, past two minutes. The ICD's counters for one
10.3-second stretch of the race: 45 swaps (4.4 frames a second), and
all 30,519 textured and 8,680 untextured batches (1.5 million
triangles in all) to the engine, none to the CPU and none refused.

What it needed was not a DirectSound stand-in: the game reads
`config\options.txt` beside its exe, which it writes on first run, not
the shipped `courses\common\config\options.txt`; with `no_audio true`
there it skips DirectSound and starts on a machine with no sound driver.

Not established: whether the game chose to draw its stencil shadow (it
times frames with and without stencil and keeps the faster; it printed
nothing to stdout.txt), and whether what is under Tux is right - a
lighter patch, not an obvious dark shadow (`race-0157.png`). The mountain
backdrop shows darker horizontal bands (`race-0007.png`), not compared
with a reference. Keys and the close box did not reach the game while it
raced, so it was ended by the agent's `kill` and the ICD's exit census
(which counts glStencil* calls) was not written.

## Tux Racer's shadow (2026-11-30, boot 383)

`docs/probe/2026-11-29-tux-racer-demo-netbook/shadow/`.

- Race starts with stencil on and with `disable_stencil_buffer true`
  look the same: no shadow under Tux in either (`shadow-compare.png`,
  `shadow-zoom.png`). The game's own race preview (`ref-thumb.png`, the
  developers' frame) has a faint grey shadow to Tux's lower left; the
  light streak behind him in every frame is his ski trail, which the
  preview has too.
- The ICD now logs stencil-tested batches beside the path counters.
  Over a race with stencil on: **one** stencil batch in the whole run,
  none with the colour masked, none refused (`V9XGL-C.LOG`). Over
  startup and the menus, to a clean Quit, the call census has
  glStencilFunc and glStencilOp once each (`V9XGL-quit.LOG`).
- So on this machine the game draws no shadow volumes at all, and the
  stencil path is not what loses the shadow. The binary says it times
  frames with and without stencil ("Test FPS with stencil") and keeps
  the faster; at about 4 frames a second that is the likely reason, but
  the demo prints neither timing (stdout and stderr hold only its
  banner), so it is inferred, not measured. The game has no option to
  skip the test.

The stencil path's own measurement remains V9XD32 T24 and V9XGLP's
stencil scene, both passing; no game has yet been seen drawing stencil
shadows on Gen3.

## What was not measured

- **Which fill served the clears.** Clear2 sends a D24S8 surface's
  depth and stencil to `v9x_hal_depth_stencil_fill`, which tries the
  blitter's RGB- or alpha-only fill and falls back to the CPU's masked
  fill. Nothing counts which one ran, so the blitter's channel writes
  (bits 20 and 21) are still unmeasured on this part. The full clear at
  the start (depth and stencil together) is the plain fill.
- **DDI 5.** The DX5 runtime refuses the D24S8 CreateSurface
  (`T24ZCreateHr=80004001`, E_NOTIMPL) and T24 skips, as designed: a
  DX5 device has no stencil states.
- **DirectX 8.** How the DX8 runtime describes D24S8 to CreateSurface
  is still unmeasured (plan step 4).
- **Two-sided stencil**, and any game. Step 11.
