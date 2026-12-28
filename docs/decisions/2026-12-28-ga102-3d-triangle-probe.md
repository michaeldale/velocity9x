# RTX 3080 3D, Step 3: the card draws our triangles

Date: 2026-12-28

Status: **ran on the card, first time. Our shaders drew smooth colours, a
texture and a Z-buffered picture with no wrong pixel, 10,000 random
triangles included.** Step 3 of [the 3D plan](../plans/nvidia-ga102-3d.md).
Its gate is met, and the plan stops here for Michael's decision. It is a
probe: no driver package contains any of it, and nothing was drawn on the
screen.

![Six of the pictures, as the card drew them](../probe/ga102-3d-triangle-2026-12-28/drawn-by-the-card.png)

The noise is deliberate: random words under the drawing, to show a pixel
written outside it.

## Written

| Part | What |
|---|---|
| `ga102_3d.c` | tiled targets, a 32-bit float Z buffer, Z clear and compare, texture header and point sampler, constants, a textured pixel program, a 2D copy from tiled to linear |
| `ga102_chan.c` | a second mapping of the same memory with a page kind |
| `V9XGAFW /triangle` | `/draw`'s channel with the pictures below |

A linear surface can have no Z buffer, so Z needs a tiled one, and tiled
memory needs its own page kind (06h). The channel therefore sees its 14 MiB
twice, 32 MiB apart: once as plain memory, once as tiled. The CPU and the
linear surfaces use the first.

Each picture is 128x128 at 32 bpp:

| Picture | What it tests |
|---|---|
| Flat | one colour: coverage |
| Smooth | three colours |
| Far | the same with w 1, 2 and 4: perspective |
| Shared | two triangles whose common edge passes through pixel centres |
| Texture | 32x32 random texels, 4 pixels each, nearest texel |
| Floor | the same texture in perspective |
| Tiled | Smooth again on a tiled surface |
| Depth | five draws on a tiled surface: compare, write, compare without write, compare off |
| Copy | the tiled surface to a linear one, whole, then an odd part |
| Many | 100 overlapping triangles in one draw, 100 times |

The CPU draws each picture in integers and compares every pixel. An
interpolated colour may be 1 of 255 out. Coverage, texels, untouched pixels
and the copy must be exact. Z may be 2^-18 out. This is the probe's own
reference, not the software renderer the plan named.

## Checked, and against what

**The words.** Against tables made by name from NVIDIA's `clc797.h`,
`cl902d.h` and `clc797tex.h`. Two sampler bits are named only in the older
`cl9097tex.h`; Mesa still sets them.

**The whole run**, against the card model, which now executes the
programs' instruction words, walks the page tables for every vertex, texel
and pixel, checks the page kind, and draws in floating point. It and the
probe's integers agreed on every picture. Fourteen planted faults were all
reported: nothing drawn, edge rule, perspective, a texel off by one, Z
written when it should not be, tile order, the copy's source line, draw
order, a shader error, a hang, one wrong pixel in the 10,000 triangles, a
stray write, Z out by 2^-12, and stale vertices. The older faults for the
other switches give the results they gave before.

`run-checks.ps1` and the VxD's simulator passed. The VxD is unchanged.

## On the card

M-Y594FB, boot 33, 2026-12-28, build `15dc61fb`, `/triangle` once, 14.8
seconds. Nobody was watching the screen.

| Picture | Pixels drawn | 1 out | Wrong |
|---|---|---|---|
| Flat | 3,758 | 0 | 0 |
| Smooth | 7,080 | 714 | 0 |
| Far | 7,080 | 867 | 0 |
| Shared | 9,216 | 0 | 0 |
| Texture | 8,128 | 0 | 0 |
| Floor | 9,153 | 0 | 0 |
| Tiled | 7,080 | 714 | 0 |
| Depth | 12,568 | 0 | 0 |
| Copy, both | all | 0 | 0 |
| Many, first of 100 | 13,203 | 1,509 | 0 |
| Many, all 100 | | | 0 |

- The Z memory is within 2^-24 of the CPU's figures at every pixel.
- In Floor 87 pixels were not compared: a texel's edge falls within 1/256
  of a texel of their centre, where the chip's rounding decides.
- All but Many were done again on a second channel with the same counts.
  Both stops were clean.
- No engine interrupt, trap, data error or new memory fault after any
  picture. The shader processors' error registers were the same before and
  after.
- The guard blocks and the block the draws read were unchanged.

What this settles:

- **Our shader encoder's words run**, with its waits between instructions.
- Direct3D's top-left rule is the chip's own with these settings.
- 32-bit Z lies in memory in the same tile order as colour. That was an
  assumption.
- Vertices rewritten by the CPU at the same address between draws are read
  fresh. Mesa's older driver flushes a vertex cache here, with a method
  this class does not list; none was needed in 100 draws.

After `v9xctl reset` the PC was back on boot 34 by itself, network up.
`/look` shows the memory from 130 to 144 MiB zero and the fault registers
not valid, as before the run. Two NVDEC registers differ between the two
looks (`NvdecHwcfg2` 43F7h and 53F7h, `NvdecDmactl` 1 and 7); nothing here
writes them after the scrubber's load, and why was not looked into.

Evidence: [ga102-3d-triangle-2026-12-28](../probe/ga102-3d-triangle-2026-12-28/).

## Not known

- **Speed.** Nothing here measures it: one small draw at a time, most of
  the run spent reading pixels back. The card runs at its start-up clock,
  which we cannot change.
- Heat under a real load. The runs last seconds and the temperature
  reading is still not understood.
- Smooth (bilinear) texture filtering, mipmaps, tiled textures, other
  texture and Z formats, blending, fog, alpha test, 16 bpp targets.
- Anything drawn to the visible screen.
- Whether a drawing channel and the driver's copy channel can run
  together, and what a mode change or a DOS box does to a running engine.
