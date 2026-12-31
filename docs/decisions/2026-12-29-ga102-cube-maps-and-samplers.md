# RTX 3080: cube maps, borders, mirror-once, level bias and anisotropy; L6V5U5 is read unsigned

Date: 2026-12-29. Machine: M-Y594FB (remote help), GeForce RTX 3080
`10DE:2216`, Windows 98 SE, `nvidia` package. Boot 64, build `cubes-1`. Slice
3 of [nvidia-ga102-dx8-dx9.md](../plans/nvidia-ga102-dx8-dx9.md).

## Cube maps

A cube's six faces are placed linear, where DirectDraw writes them, and copied
tiled into the driver's own memory, as mipmapped textures already are. The six
copies lie side by side, each face's whole chain rounded up to level 0's block:
Mesa's rule for an array of layers (`nil_image.rs`, `array_stride_B`). The
sampler works that step out for itself, so a wrong one shows as wrong faces.

First run, V9XD32
([report](../probe/ga102-cubes-2026-12-29/boot64-V9XD32.txt)):

- `Cube`: 1,053 of 1,053 judged pixels right, worst channel off by 0.
- `CubeMips`: every texel of six faces at four levels right.
- `DxtMips`: DXT1, DXT3 and DXT5 cubes of five levels right.

The shader divides the direction by its largest part before the lookup, as the
GeForce 210 needed ([record](2026-11-25-gt218-cube-maps.md)); whether this chip
needs it was not tried.

3DMark 2001 SE runs **Nature**, 54.1 frames a second, and the plain Pixel
Shader test, 160.0; both were "not supported by hardware" before. The score is
7,007, against 5,984 without them
([results](../probe/ga102-cubes-2026-12-29/boot64-3dmark2001-results.png),
[Nature](../probe/ga102-cubes-2026-12-29/boot64-nature.png)). The picture was
looked at in three places and not compared with another card.

## Border, mirror-once, bias, anisotropy

V9XD32 had no row for these, so it has one now, `Sampler`: it judges each pixel
of three pairs of address modes, five level biases, and one 8 to 1 slope with
and without anisotropy. All right on the first run, no pixel off
([report](../probe/ga102-cubes-2026-12-29/boot64-sampler-V9XD32.txt)). At 8 to 1
the plain filter takes level 3 and anisotropy keeps level 0. The row has run on
this card only.

## L6V5U5: withdrawn

Mesa lists this layout as two signed components and one unsigned
(`nil_formats.csv`, `R5SG5SB6U_NORM`, types S S N N), and marks it for textures
only. With exactly that entry the row `FfBemL6` was wrong at 929 of 978 judged
pixels. The row was dumped
([pixels](../probe/ga102-cubes-2026-12-29/boot64-l6v5u5-pixels.txt)) and
compared with what each reading of the texel would draw:

| Reading | Pixels it explains, of 978 |
|---|---|
| **all three unsigned** | **920** |
| the best of the other 143 tried with the program's own scale and offset | 514 |
| signed, signed, unsigned, as set | 48 |

The model rounds texel edges more crudely than the probe, so 978 was not to be
expected. **This chip reads all three as unsigned.** Undoing that in the shader
would filter wrongly across zero, so the format is not offered, and with it
BUMPENVMAPLUMINANCE. Not tried: X8L8V8U8, which mixes the types the same way,
and any entry with other bits.

## Not measured

- **L16** is offered to DirectX 9 only in effect: Direct3D 8 refuses the format
  (`8876086C`). Its table entry is checked against Mesa's on the host. DirectX 9
  is slice 5.
- A cube a program draws into: the code writes the drawn face back and copies it
  again before sampling. Nothing run here does it.
- A cube that finds no room in the 64 MiB pool is refused as out of video
  memory, since it cannot be sampled from where it lies. Not provoked.
