# OpenGL, Glide and 3DCIF drawn on the CPU use VelocityCore's cores

2026-12-30. i5-4570, `vbe` package, working tree on `0d2545386`, VelocityCore 0.1.3.
Evidence:
[opengl-glide-velocitycore-4570-2026-12-30](../probe/opengl-glide-velocitycore-4570-2026-12-30/).

[Direct3D already did](2026-12-30-velocitycore-in-every-build.md). The others draw through
the same rasterizer and stayed on one core for two reasons: nothing opened VelocityCore in
a program without a Direct3D context, and their textures sit in the program's own heap,
which a worker cannot read.

## The change

- **The first draw or texture of a program opens VelocityCore**, and it stays open until
  the program ends. The render interface has no contexts to count.
- **The render interface hands out texture memory** (ABI 12: `storage_alloc`,
  `storage_free`). It comes from VelocityCore in pieces of 8 MB, eight at most and no more
  than a quarter of the PC's RAM, since shared memory is locked. A small allocator
  (`d3d_share_heap.c`, host-tested) divides it: VelocityCore gives a program only 32
  allocations, fewer than a game may have textures.
- **With none to give, the DLLs use the process heap as before**, and those textures are
  drawn on one core. That is every PC without VelocityCore and every hardware engine.
- **The surfaces are registered again when a mode change moves them**, which a Direct3D
  context never outlived.
- **A killed program's entry is dropped when a new one loads the HAL.** Windows 98 gives
  process numbers out again: the OpenGL probe had `0xFFFC27D3` in two runs some minutes
  apart. The new program would have used the dead one's memory.

`VelocityCore=0` turns it off here too.

## Measured

Quake 2 demo, `demo1`, 640x480, `timerefresh`, vsync off, frames a second:

| | Without VelocityCore | With, 3 workers |
|---|---|---|
| OpenGL, window | 18.5, 18.4, 18.4 | 51.7, 51.5, 51.7 |
| OpenGL, full screen | not run | 51.6, 49.9, 51.8 |
| Glide | 13.9, 13.9, 13.9 | 43.2, 44.6, 43.3 |

- No draw was out of the workers' reach and none was lost, in these, in Pixie (3DCIF) or in
  Half-Life on Direct3D, which still runs mwd5 at 65.8.
- **The picture does not change.** Quake 2's paused spawn view has the same pixels with
  VelocityCore and with `VelocityCore=0`, on OpenGL and on Glide. V9XGLP and V9XGLIDP pass
  and report the same both ways, but for one timer value.
- 79% of the OpenGL run's samples are in `V9XHAL.DLL`, 72% in the rasterizer: it is this
  renderer that is timed.

## Limits

- One PC, up to three workers. Quake 2 was not played, and 3DCIF was not timed.
- The 8 MB pieces were never used up; what happens then is known from the code alone.
- **A copy of `GLIDE2X.DLL`, `GLIDE3X.DLL` or `ATI3DCIF.DLL` from an older release in a
  game's folder stops working** with this driver, as at every step of the interface's
  version. The README says to replace such copies.
- Pixie's title is a grey box, without VelocityCore too:
  [filed](../issues/2026-12-30-pixie-3dcif-title-grey-box.md).
