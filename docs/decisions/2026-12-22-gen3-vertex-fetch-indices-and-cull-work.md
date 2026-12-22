# GMA 950: vertex fetch, 16-bit indices and hardware cull work as Mesa uses them

Date: 2026-12-22

Status: **measured on one machine**, the netbook (945GSE / GMA 950),
boots 489 (profile) and 490 (probe). HAL-only swaps over the `45829815`
intel-gma set: main `7de5299d` for the profile, the measurement branch
`gen3-vb-probe` (`69f8e652`, local, never merged) for the probe.
Evidence: [`../probe/gen3-vertex-fetch-netbook-2026-12-22/`](../probe/gen3-vertex-fetch-netbook-2026-12-22/).
Step 0 of [the vertex buffer plan](../plans/gen3-vertex-buffers.md).

## The profile, on current main with vsync on

3DMark 2001 SE's default benchmark, 361 s, 369,434 samples, `VSync=1`,
static functions resolved:

| Share of the main thread | |
|---|---:|
| V9XHAL.DLL | 56.4 % |
| of which expanding, culling, checking and copying triangles, and decoding the stream | 31.6 % |
| of which waiting for the ring, the GPU or the display | 18.9 % |

The split groups functions by name, from the 60 largest; 5.9 % of the
main thread is HAL code outside those 60 or in neither group. The plan's
stop rule was "if vertex work is not a large share, stop". It is, so the
work goes on. 31.6 % is a ceiling, not a predicted gain: the copy into the
arena keeps some of it.

A first run ended after 44 s when 3DMark's window lost focus soon after
the restart. The run above is the second.

## The probe

Method: at V9XD32's first textured draw into a large enough target, the
HAL drew a grid by the shipped inline path, twice, then again with the
same state and the same vertex dwords, fetched from the end of the 32 MiB
texture pool. The fetched stream is the inline one after its decoder
passed it, with only the primitive replaced. A 64 x 64 region was compared
pixel by pixel. Every corner has its own colour, fog, rhw and
coordinates. The target was 32-bit colour, so a one-step difference in a
channel would show. For indexed rows the vertices were stored in reverse,
so ignored indices would draw another picture.

| Rows | Pixels differing |
|---|---:|
| sequential, 1 triangle: 5 and 8 dwords a vertex | 0 |
| sequential, 64 triangles: 5, 7, 8, 10 dwords; 8 dwords from vertex 96 | 0 |
| indexed: 5, 8, 10 dwords; 8 dwords, 1 triangle | 0 |
| cull 0-3 against both windings, fetched against inline | 0 |
| same address rewritten between two draws: indexed, sequential, and indexed without loading S0 and S1 again (64 triangles and 1) | 0 |
| last index 65,535: 8 and 10 dwords | 0 |
| 1,188 indices; 1,536 indices at 8 and 10 dwords | 0 |
| **control:** one stored vertex moved | **346** of 3,136 drawn |
| **control:** address not rewritten, old vertices drawn | **3,357** |

28 rows match, both controls differ, and the inline draw repeated itself
exactly in every row. No hang, timeout or refused draw. V9XD32 passes on
the same boot.

S4's cull field, by what was drawn (screen y down):

| Value | Clockwise | Anticlockwise |
|---|---|---|
| 0 | discarded | discarded |
| 1 (what the driver sends) | drawn | drawn |
| 2 | discarded | drawn |
| 3 | drawn | discarded |

These are Mesa's BOTH, NONE, CW and CCW, each naming what is discarded.

## What this settles

- The encodings: S0 the address, S1 `size << 24 | size << 16`, loaded with
  bits 0x10 and 0x20 of LOAD_STATE_IMMEDIATE_1; `0x7f800000 | count` then
  a first vertex; `0x7f820000 | count` then indices, first in the low half.
- 8 and 10 dwords are read in the order the driver already stores them.
- The CPU's writes to the pool reach the fetch after a write-combining
  drain. No vertex cache flush was needed beyond the MI_FLUSH that already
  opens each batch, with S0 bit 0 left clear.
- 1,188 indices is not the chip's limit. One batch of 512 triangles, the
  core's largest list, draws whole.

## What it does not

- Every rewrite waited for the draw before it. Rewriting memory the GPU
  may still read is what the allocator exists to prevent; not tried.
- A batch without the leading MI_FLUSH.
- The 1,536-index rows are 1,344 repeats of one index and then the 192
  real ones, so they prove the primitive's length, not the speed or
  correctness of 1,536 distinct corners.
- Texture coordinates were compared through V9XD32's own small texture, so
  a coordinate error too small to change a texel would not show.
- Speed. Nothing here was timed.
- The GMA 900, 3100 and 3150.

## Errata

The Mobile 945 Express specification update (309220) was searched for
vertex, 3D and rendering errata before the first run. It lists one 3D
item, number 7: a hang on battery with Dual-Frequency Graphics Technology
enabled. It says nothing of vertex buffers.
