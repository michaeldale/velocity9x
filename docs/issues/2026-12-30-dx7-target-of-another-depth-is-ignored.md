# DirectX 7: a render target of another depth than the screen's is taken, and the drawing lands on the screen's

Date: 2026-12-30. Measured on the GMA 950 netbook (W9QI2BE2), Windows 98 SE,
boot 545, driver 1.14.0 unreleased (`V9XHAL.DLL` CRC32 `ECDF87D4`), dispbench
815c6b9.

Status: open. Cause by reading at `c251d2ba6`; whether the driver's answer
reaches the runtime was not traced. No fix tried.

## Measured

At 640x480 a 64x64 texture is made with `DDSCAPS_TEXTURE | DDSCAPS_3DDEVICE`,
made the render target, drawn into, and used on the back buffer.

| Screen | Target | `CreateSurface` | `SetRenderTarget` | Where it is drawn |
|---|---|---|---|---|
| 16 bits | A8R8G8B8 | success | success | the back buffer |
| 32 bits | R5G6B5 | success | success | the back buffer |
| 16 bits | R5G6B5 | success | success | the target, right |
| 32 bits | A8R8G8B8 | success | success | the target, right |

With and without a depth buffer on the target. The texture keeps what was in its
memory, and the top left of the back buffer gets the picture meant for it: 20 of
dispbench's sequences at 16 bits and 6 at 32. A program has no way to know.

Through DirectX 8 and 9 neither mismatch is offered, and what is offered is drawn
right: a program asks first there (`CheckDeviceFormat`). DirectX 7 has no such
question. A failing `CreateSurface` is all it can hear.

## Cause

By reading. `v9x_d3d_engine_renders` (`src/display32/d3d/d3d_core.c`) wants a
target's pixel size to be the desktop's, because "the fills a clear falls back to
and the engine's own setup take their pixel size from the mode". So
`v9x_d3d_set_target_lcl` answers 0, on every engine, and the context stays on its
old target.

`V9xD3dSetRenderTarget` then sets `ddrval` to 80070057h; the DrawPrimitives2
record can only be logged. Which of the two this runtime uses here was not traced.
Either way the program is told nothing went wrong.

## Perhaps the same

[2026-12-29](2026-12-29-hd5450-no-32-bit-device-in-a-16-bit-mode.md): on the HD
5450 and the t630, `CreateDevice` on a 32-bit target in a 16-bit mode returns
E_FAIL, cause unknown. The same check would refuse that context.

## Ways to fix it

1. Say no where a program hears it: `V9xHalCanCreateSurface` refusing a
   3DDEVICE surface of a depth the engine will not draw. It knows the surface's
   format and refuses other formats already.
2. Draw them: carry the target's pixel size through the fills instead of the
   mode's. DirectX 7 programs that render to 32-bit textures on a 16-bit screen
   would then work.

No game is known to show it.

## To run it again

```
./scripts/run-bench.ps1 -ConfigId w9qi2be2-gma950-v9x -Environment metal -EndpointHost <guest> -Tools DB3D -Cases cases\C4.DBC
```

Fixed means no `leak` with `after-target-drawn` in either depth, or those
sequences not offered.

Evidence: dispbench `docs/results/w9qi2be2-gma950-v9x`, runs `20261230-114028` (16
bits) and `-114119` (32 bits), `DB3D.JNL`.
