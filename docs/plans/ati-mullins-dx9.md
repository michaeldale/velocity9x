# DirectX 9 on the R3E (Mullins, GCN 2)

Date: 2026-12-25

Status: done 2026-12-26 on the 9854: steps 1 to 3
([record](../decisions/2026-12-26-mullins-directx9.md)) and step 4
([record](../decisions/2026-12-26-mullins-hardware-vertices.md)). The 9850
has not run it.

Target: `1002:9854` in M-JJN1ZZ (remote help), and `1002:9850`, the
A4-6210 of GitHub issue 86, which shares the row's code. Today the R3E
has one texture stage and no pixel shaders, so it offers DirectX 7
features. The aim is the R7 250's and Carrizo's DirectX 9 device: two
stages, pixel shaders to 3.0, with vertices processed by the CPU.
Hardware vertex processing is a later step.

## What the chip shares with which

| | Taken from | Source |
|---|---|---|
| Shader words | the Oland (GCN 1): one set of encodings, FLAT aside | LLVM's `gfx6_gfx7` tables |
| Packets, registers | the Carrizo (GFX8) | in use since 2026-11-08 |
| `NUM_RECORDS` of a strided V# | the Oland: vertices. GFX8 counts bytes | radeonsi `si_make_buffer_descriptor` |
| DXT tiling | the Carrizo: `GB_TILE_MODE13` is 1D thin | `cik_gpu_init_tables.c`, 00400008h |

The third row is the trap: the shared code took every chip that was not
GFX6 or GFX9 for GFX8. The stream now says GFX7.

## Steps

1. **Everything the two other chips proved, in one build.** The vertex
   shaders that read through a V# in GCN 2 words; the pixel shader
   translators through `v9x_cik_shader_from_vi`; indexed draws; DXT,
   stencil, cubes, volumes, L16 and alpha targets; DDI 8 and 9; a
   128 MiB heap instead of 16. One build because each restart of the
   owner's PC costs them, and because nothing in the list is new code.
2. **Local regression.** The builders and the HAL are shared, so V9XD32
   and V9XD9 run on the 4570 (R7 250) and the t630 (Carrizo) first.
3. **M-JJN1ZZ.** In order, stopping at the first fault: V9XDDP, V9XD32 at
   16 and 32 bpp, V9XD9, 3DMark2001 SE, 3DMark03 if it is there. A
   feature that fails is taken out of `v9x_d3d_vi_limits` until its cause
   is known.
4. **Hardware vertex processing**, its own decision after step 3: the
   fetch and vertex shader draws, the 192 MiB map with its buffer span,
   and the cache sync of
   [the R7 250's record](../decisions/2026-12-24-oland-hardware-vertex-processing.md).

## Only the chip can answer

The first three are answered on the 9854, all yes: it runs the words, the
Carrizo's sync is enough for CPU vertices, and the mapping is taken.

- Whether it runs these shader words. The encodings are LLVM's; none but
  the fixed-function ones has run on GCN 2.
- Whether the shader caches need more than the sync the Carrizo uses.
- Whether the BIOS and mini-VDD take the 128 MiB mapping.
- Whether the 9850 behaves as the 9854 does.
