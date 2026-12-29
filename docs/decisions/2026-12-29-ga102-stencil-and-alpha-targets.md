# RTX 3080: 24-bit Z with stencil, and alpha kept in 32-bit targets

Date: 2026-12-29. Machine: M-Y594FB (remote help), GeForce RTX 3080
`10DE:2216`, Windows 98 SE, `nvidia` package. Boot 67, build `stencil-1`. Slice
4 of [nvidia-ga102-dx8-dx9.md](../plans/nvidia-ga102-dx8-dx9.md).

## What changed

- **Every 32-bit Z buffer is S8Z24** (`clc797.h`, format 16h) in place of the
  32-bit float: depth in the low 24 bits, stencil in the top byte, which is
  Direct3D's own D24S8. Its page kind is S8Z24 too (`dev_mmu.h`, 03h).
  16-bit buffers stay Z16.
- The class takes Direct3D's numbers for the stencil's operations and compares
  as they are.
- A clear names its parts, so depth or stencil alone is one method and the
  other is kept. The CPU cannot write this tiled buffer.
- With ZENABLE off and the stencil on, the buffer stays bound: Direct3D's
  stencil does not depend on the depth test.
- Alpha is written into A8R8G8B8 targets only. DESTALPHA reads it there, and is
  one on every other target, as on the HD 4600.

## Measured

V9XD32 ([report](../probe/ga102-stencil-2026-12-29/boot67-V9XD32.txt)) passes
whole at 32 bpp, on the first run:

- `T24`: REPLACE and EQUAL, a depth-only clear that keeps the stencil, INCR on
  a depth failure, and the write mask, all right.
- `T26`, new: alpha 40h blended by DESTALPHA and INVDESTALPHA gives 70BF4000h;
  an unblended alpha of 80h is kept; the stencil tests with ZENABLE off. No
  byte off by any amount. The row has run on this card only.

3DMark 2001 SE runs whole, 7,003 against 7,007 before
([score](../probe/ga102-stencil-2026-12-29/boot67-3dmark2001-score.png)), with
no draw refused. Its game tests clear a stencil with the depth now, by a frame's
draw list, so they use the new buffer.

## Not measured

- **Two-sided stencil** is written and tested on the host only: DirectX 9 alone
  has it, and this card is not offered that yet. Which way round the chip sees
  a triangle comes from how nvk passes Vulkan's front face, not from a run.
- Reading a Z buffer with Lock: `T24` reads zeros where the cells are not zero.
  What was drawn is in the driver's tiled copy, and no Lock brings it back.
  The float Z had the same gap.
- The red, green and blue bits of COLORWRITEENABLE are honoured but not offered
  as a capability, and no test has set them.
- A game that draws shadows with the stencil: none has been run.
