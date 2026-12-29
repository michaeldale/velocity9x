# GMA 950: OpenGL drawing to GL_FRONT is lost at 1024x576x32, out of video memory

Date: 2026-12-29. Measured on the GMA 950 netbook (W9QI2BE2), Windows 98 SE,
driver 1.14.0 unreleased (`v9xgl.dll` CRC32 `1371D6F0`), dispbench 9d72711.

Status: open. The refused surface is in the driver's log; no fix tried.

## Measured

dispbench's `GL.FrontBuffer` calls `glDrawBuffer(GL_FRONT)`, clears, draws a
quad, and reads the screen through GDI.

| Mode | Driver | Result |
|---|---|---|
| 1024x576x32, the panel's own size | today's | fails, 5 of 5 runs; `GL_OUT_OF_MEMORY` (0505) |
| 640x480x32 | today's | right, 1 of 1 |
| 640x480x16 | today's | right, 3 of 3 |
| 1024x576x16 | 22 December's | right, 1 of 1 |

In a failing run nothing is drawn: when the check runs alone, the desktop is
still on the screen (008080 and FFFFFF at the two sample points). It is not
known to be new, since 1024x576x32 had not been run before.

`C:\V9XDIAG\V9XGL.LOG`, the check on its own:

```
411 surface caps=00006040 1024x576 failed
412   hr=8876017C
413 front: surface refused
414 gl-error 0505 in glClear
416 surface caps=00006040 1024x576 failed
417   hr=8876017C
418 front: surface refused
```

`8876017C` is `DDERR_OUTOFVIDEOMEMORY`. The clear reports it to the
application. The draw after it meets the same refusal and raises no GL error
of its own: the log counts one 0505, from `glClear`.

## Cause

`v9x_gl_drawable_front` (`src/opengl/gl_surface.c`) keeps the front buffer
as a surface of the window's size, made on the first `GL_FRONT` clear, draw
or read, and copied to the screen after each batch.

At 1024x576x32 a surface is 2.25 MiB. The screen, the back buffer and the
depth buffer take 6.75 MiB, and a fourth makes 9.0.

*Inferred:* the fourth is asked of the chip's stolen memory, 8 MiB, and
does not fit. DirectDraw reports 36.5 MiB of video memory in all, so the
32 MiB pool has room; the surface is `OFFSCREENPLAIN | 3DDEVICE`, not a
texture, and the driver's pool path for targets is written for render-target
textures (`pool_targets` in `d3d_i9xx.c`). Which heap refused it was not
measured. 1024x576x16 needs 4.5 MiB and 640x480x32 4.7, and both work.

By the same sum, any window whose four surfaces pass 8 MiB should fail. A
program that draws only to `GL_FRONT`, without `SwapBuffers`, would show
nothing. No program is known to.

## Ways to fix it

1. Let this surface go in the pool, as render-target textures do.
2. When it is refused, use the back buffer in its place and show that. It
   loses the separate back image, but the picture appears.
3. At the least, raise `GL_OUT_OF_MEMORY` from the draw as from the clear,
   so a program that never clears is told.

## To run it again

On the netbook, desktop at 1024x576x32:

```
C:\DISPBENCH\DBGL.EXE /only:GL.FrontBuffer /quick /out:C:\DBGL.INI
```

`Verified=yes` and `Probe.Cleared.Got=0x00402060` mean it is right.

Evidence: dispbench `docs/results/w9qi2be2-gma950-v9x`, runs
`20261229-215432` (fails) and `20261222-092342` (22 December). The other
runs were single checks and are not in the repository.
