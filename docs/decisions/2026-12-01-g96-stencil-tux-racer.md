# The 9500 GT gets D24X8, D24S8 and the stencil test: Tux Racer 1.1 starts

M-KCC008 (Avon1, GitHub issue 30), GeForce 9500 GT G96 `10DE:0640`,
Windows 98, nvidia package. Builds 2ac99ebf plus this change, dirty;
three installs by `run-release-checks.ps1` (boots 24, 25, 26).
Evidence: `docs/probe/g96-stencil-tux-racer-2026-12-01/`.

## Why Tux Racer stopped

On main (3b9d9068), Tux Racer 1.1 showed "Couldn't initialize video:
Unable to create GL context" (`before/owner-tux-error.png`).
`before/V9XGL-tuxracer.LOG`: the ICD loaded, answered
`DrvDescribePixelFormat` with one format, and Tux never called
`DrvSetPixelFormat`. The NV50 engine's limits reported
`depth32_bits` 0 and no stencil, so the ICD offered only format 1
(16-bit depth). On the netbook the same demo lists three formats and sets
format 3, the D24S8 one
(`docs/probe/2026-11-29-tux-racer-demo-netbook/V9XGL-tuxracer.LOG`). The
HD 2500 fails the same way on this machine: its engine has no stencil
either.

The G96 already kept every Z buffer as Z24_S8 (format 16h, kind 28h),
since its NV84 3D class has no Z16. Every Tesla 3D class takes that
format (Mesa `nv50_formats.c`).

## The change

- The NV50 limits publish `depth32_bits` 24 and `stencil_bits` 8, and
  `dwDeviceZBufferBitDepth` gains `DDBD_32`. A 4-byte Z buffer is
  placed tiled as Z24S8 on every NV50; a 2-byte one is placed as before
  (Z16, or Z24S8 on the G96).
- The stencil test: `STENCIL_ENABLE` with the ops and the function in
  one run from 1380h, then the reference, write mask and function mask from
  1394h, and two-sided written off. These are Mesa's
  `nv50_zsa_state_create` and `nv50_set_stencil_ref` methods
  (`nv50_3d.xml.h`). Direct3D's INCRSAT and DECRSAT go to GL's INCR and
  DECR, and its INCR and DECR to the _WRAP forms. A stencil draw with the
  depth test off still binds the Z buffer, as Gen3 does.
- Depth fills write the parts asked for: the depth, or the stencil through
  an ALWAYS test that replaces all eight bits. That makes the engine's new
  `fill_masked` the masked D24S8 fill; the CPU's masked fill cannot serve a
  tiled buffer.
- Host tests were written first and seen failing (20 checks):
  `test_nv50_d3d.c` `test_stencil_state`, and `test_d3d_nv50_map.c`
  `test_stencil` and `test_stencil_fill`.

## Run 1: Direct3D right, the OpenGL scene wrong

- V9XD32 at 32 and 16 bpp: T24 (the stencil test) passes, with
  `T24StencilCaps=000000FF`. The only failure is T5, which the G96 has
  always failed by design (its depth is 24-bit). `T24CellA`/`T24CellB` read
  FFFFFFFFh: the Z is tiled, and a Lock does not read it as cells.
- V9XGLP: formats 3 to 27 carry 8 stencil bits, and a stencil request
  picks format 3 from the ICD (`StencilChosenIcd=1`). Stencil with
  accumulation still picks a generic format (7), as on the netbook.
- `V9XGLP /format:3`: `StencilResult=FAIL`. EQUAL and INCR drew right;
  `StencilEqualOut` was black where the clear's blue belonged. The render
  interface's clear (`v9x_r3d_clear_stencil_cells`) returned INVALID for
  a stencil clear on a tiled depth buffer, before its colour part ran.

## Run 2: the clear fixed, then a slow menu

- In `d3d_core.c`, a tiled D24S8 clear now goes through
  `v9x_hal_depth_stencil_fill`, as Clear2's does. The stencil is written
  whole; a partial stencil write mask stays INVALID. A colour clear first
  tells the engine its target is written (`v9x_d3d_surface_written`), so
  the NV50 gives its shadow copy back before the CPU writes the linear
  target.
- `V9XGLP /format:3`: `StencilResult=PASS` (blue outside, yellow where
  INCR counted to 2).
- Tux Racer started, `DrvSetPixelFormat index=3`, `depth cell=32
  bits=24`, and its menu drew (`run2-clear/tux-menu.png`). It ran at 2.6
  frames a second, though: 26 swaps in each 10-second window, with the
  ICD's own timers at about 0.1 s of each 10.
- V9XPROF over the menu: 96.4% of 64,818 samples were in
  `r3d_clear!v9x_r3d_clear_`. That CPU clear reads every pixel back to
  apply the write mask (`r3d_clear.c`), across the bus
  (`run2-clear/profile-report.txt`).

## Run 3: the colour clear through the engine

- With all three channels written, the render interface's colour clear
  goes through `v9x_hal_color_fill`, packed as the CPU clear packs it. This
  is the path Clear2 has used since 2026-10-07. A masked clear, or a
  rectangle the engine refuses, stays on the CPU.
- Tux Racer's menu: 2,596 to 3,012 swaps in each 10-second window (about
  300 frames a second), every batch drawn by the engine, none refused, and
  one stencil batch per window. The picture is unchanged
  (`run3-colour-fill/tux-menu.png`).
- V9XD32 T24 passes at 32 and 16 bpp; `V9XGLP /format:3`
  `StencilResult=PASS`. V9XGLP's own run took 9 s instead of 36.
  `LitResult=differ` is as on every earlier G96 run.

## The netbook (GMA 950) on the same build

The OpenGL clear change reaches every chip, so main (503755e2) was
installed on the netbook (boot 385, by `run-release-checks.ps1 -Machine
gma950`). Evidence is in `netbook-gma950/`.

- Release probes: 7 of 7 runs exit 0. V9XD32 at DDI 6 and DDI 5 skips
  only what those DDIs always skip. V9XGLP `Result=PASS`;
  `LitResult=differ` is as on the netbook's earlier runs.
- `V9XGLP /format:3`: `StencilResult=PASS`, the same four colours as on
  the 9500 GT.
- The Tux Racer 1.1 demo, windowed 640x480, menu (`tux-menu.png`):
  format 3, every batch on the engine, none refused. It drew 86 to 95
  swaps per 10 s, against 47 to 51 on 2026-11-30 (build 9a42ed53-dirty,
  `docs/probe/2026-11-29-tux-racer-demo-netbook/V9XGL-race.LOG`). Other
  commits came in between, so the doubling is not attributed to the clear
  alone.
- Quake 2 demo, `+set timedemo 1` attract loop, 640x480 fullscreen:
  four full passes at 27.6, 27.9, 28.0 and 28.0 fps, and a clean quit
  (`q2-qconsole.log`). The last recorded netbook figure is 19.6 to 19.8
  (2026-10-01), many builds ago; this shows no regression, not a gain.

## Not established

- A race. The agent's keys and clicks did not reach the game's menu (the
  netbook record saw the same during its race), so no course was drawn and
  whether Tux's shadow volumes draw is unknown.
- The GT218 and other NV50 chips: the 32-bit Z and the stencil there are
  unmeasured. The Z24S8 window is mapped by the same channel setup, but no
  GT218 has run this.
- Other engines: the render-interface colour clear now goes through the
  engine fill on every chip, which Clear2 already did for Direct3D. That
  path is measured for OpenGL only on the 9500 GT and the netbook.
- Direct3D's Clear2 colour fill does not call `surface_written`. An NV50
  shadow holding the target therefore keeps drawing over the stale copy
  after a Clear2 colour clear. No game has shown it; it is untested, not
  fixed.
- SpongeBob (Operation Krabby Patty), the other game in issue 30: it runs
  in 640x480 at 8 bpp with page flips, and both the owner's screenshot and
  the agent's (`before/spongebob-agent-screenshot.png`) show the frame
  repeated five times across. What the monitor shows is not known.
