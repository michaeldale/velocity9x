# DirectX 7: coming back from another render target turns depth testing and depth writes on

Date: 2026-12-30. Measured on the GMA 950 netbook (W9QI2BE2), Windows 98 SE,
boot 545, driver 1.14.0 unreleased (`V9XHAL.DLL` CRC32 `ECDF87D4`), dispbench
815c6b9.

Status: open question. The driver does it on purpose, after the driver kit's sample.
What a vendor's driver did in 1999 is not known.

## Measured

A DirectX 7 program draws with a state, makes another texture the render target,
goes back to its back buffer, and draws again, having set nothing between.

| Before the switch | After it |
|---|---|
| ZENABLE off | the draw is depth-tested, and lost where the test fails |
| ZENABLE on, ZWRITEENABLE off | the draw writes depth |
| Any other state dispbench sets (blending, alpha test, fog, stages, stencil) | as it was |

At 16 and 32 bits, whether or not the other target has a depth buffer. The states
the program would read back were not asked for.

DirectX 8 and 9 on the same machine keep both. Microsoft's software device for
DirectX 7, on Windows 11, keeps both.

## Why the driver does it

`v9x_d3d_set_target_lcl` (`src/display32/d3d/d3d_core.c`): "Attaching a depth
surface turns depth testing on; detaching turns it off. That is the DDK's behaviour
(D3DCB2.C:57-66)." For DirectX 8 and later `V9xD3dSetRenderTarget` and the
DrawPrimitives2 record put the two states back, because GTA San Andreas and Max
Payne showed that the runtime owns them
([2026-12-28](2026-12-28-rtx3080-first-games-faults.md)). "A DirectX 7 or older
program keeps the rule."

## Why it is a question

The runtime does not send the two states again after the switch here, or the draws
would have been right. So a DirectX 7 program that relies on them, as Max Payne does
through DirectX 8, would show the same fault. Against that, a driver built from the
sample had this rule too, and a program tested on one may rely on it: attach a depth
buffer, never set ZENABLE.

Both could be served: the rule for a context's first target, when no depth state
has been sent yet, and the program's own states from then on.

## Next

1. A vendor's DirectX 7 driver on the same test. The RAGE 128 has a scripted swap to
   ATI's.
2. A DirectX 7 game that renders to a texture. None is known to show it.

## To run it again

```
./scripts/run-bench.ps1 -ConfigId w9qi2be2-gma950-v9x -Environment metal -EndpointHost <guest> -Tools DB3D -Cases cases\C4.DBC
```

Sequences QTWXEK4D, QDCYKHWY (depth test) and K5NBCEY0, PXC60R1W (depth writes).

Evidence: dispbench `docs/results/w9qi2be2-gma950-v9x`, runs `20261230-114028` and
`-114119`, `DB3D.JNL`.
