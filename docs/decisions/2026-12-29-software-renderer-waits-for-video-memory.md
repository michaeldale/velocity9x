# The software renderer spends its time reading video memory, mostly texels

2026-12-29, i5-4570 (HD 4600, Windows 98 SE), boot 680, the driver it had, no
restart. `V9XSOFT.EXE` with the driver's own rasterizer, 320x240 at 16 bits, a
64x64 texture, one large triangle. Two runs, within 1.1 % of each other.
Evidence: [soft-memory-4570-2026-12-29](../probe/soft-memory-4570-2026-12-29/).

It answers the question left by
[the batch count](2026-12-29-software-batches-on-the-i5-4570.md): why a pixel
costs about 600 ns in 3DMark 2000 on this PC.

## Measured

Nanoseconds a pixel, first run. Each case but the first two moves only the named
parts from video to system memory.

| In system memory | Gouraud | Point | Bilinear | + depth | + depth and blend |
|---|---|---|---|---|---|
| Nothing, as the driver draws | 11.0 | 209.8 | 583.3 | 674.4 | 878.1 |
| Texture | 11.0 | 31.7 | 57.1 | 210.7 | 414.5 |
| Depth | 11.0 | 210.0 | 583.4 | 585.6 | 715.0 |
| Target | 11.0 | 137.1 | 513.5 | 670.5 | 678.3 |
| Target and depth | 11.0 | 137.3 | 513.0 | 515.6 | 523.2 |
| Everything | 11.0 | 32.1 | 57.6 | 59.2 | 67.4 |

Every case draws the same colour and depth values.

| Memory | MB/s |
|---|---|
| Read system memory, 16 bits at a time | 2,530 |
| Read video memory, 16 bits at a time | 17.6 |
| Write video memory | 2,390 |
| Copy system to video memory, 32 bits at a time | 5,731 |

## What it says

- **Reads are the cost, not arithmetic and not writes.** A read of 16 bits from
  video memory takes about 114 ns. A bilinear pixel makes four of them. Gouraud
  pixels, which read nothing, cost the same anywhere.
- **Textures first.** Moving only the texture makes the depth-tested pixel 3.2
  times as fast. Moving only depth or only the target gives 1.3 times at most.
- **Everything moved is 11 to 13 times as fast** for depth-tested and blended
  pixels, on one core. Four cores gave 3.0 to 3.7 times in 3DMark 2000.
- **Showing the picture is cheap.** At the copy speed above a 1024x768 frame of
  16 bits goes out in 0.27 ms.

3DMark 2000 spent 89 % of its time in the engine. If its pixels sped up eleven
times, as the bilinear, depth-tested ones here do, the whole would be about five
times as fast on one core. That is arithmetic, not a
measurement: this texture fits in the first-level cache, larger ones will not,
and nothing here counts getting textures into system memory.

## What it disputes

The four-core record said drawing straight into video memory multiplies, and so
need not move. It multiplies, but four cores then share out a wait that need not
be there. The plan before it had this right.

## Where it already does not apply

This PC ran the `intel-gma` package with `Direct3D=2`, which is nobody's default.
The `vbe` package draws in system memory already in full-screen modes other than
the one Windows started in
([copied modes](2026-12-27-copied-modes-for-cards-without-flips.md)), which this
record first overlooked. What is left to do is in
[the plan](../plans/software-d3d-in-system-memory.md).

## Not shown

- One PC. On the netbook or a PCI card the numbers will differ; the direction
  should not, since reads across a bus are slow everywhere.
- `D3DSoftSysMem` only allows such textures; DirectDraw did not use it for Final
  Reality ([2026-09-11](2026-09-11-d3dsoftsysmem-buys-final-reality-nothing.md)).
  Outside copied modes the driver would have to place textures itself.
- Copying a texture back from video memory at 17.6 MB/s takes about 7 ms for
  256x256 at 16 bits, so copies made that way must be rare.

The tool gained the mixed cases, the copy and a finer clock for this (schema 2),
and now compiles the rasterizer with `-ox` as the driver does, so its figures do
not compare with older ones.
