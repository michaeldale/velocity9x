# HD 4600 Direct3D: what the T&L device still lacks, and what waits

Date: 2026-12-19. A tracking list, kept up to date as items close. The
T&L device is `V9X_D3D_TNL_DEVICE_OFFERED` in `d3d_core.c`: 1 in the
measurement builds, 0 in the commits. The work behind it is recorded in
[2026-12-17-hd4600m-tiled-render-targets.md](../decisions/2026-12-17-hd4600m-tiled-render-targets.md).

Each item says what is missing, what a program sees, and how sure we are:
**read** (from the code, not run), **measured** (seen on the M4800), or
**untested**.

## DirectX 7 (DDI 7)

What works: object-space triangles on the GPU's vertex stage (lights,
materials, fog, texture generation and transforms on two sets);
vertex blending, user clip planes, points and lines on the CPU path
(`v9x_d3d_tnl_cpu_prim`).

- **Cube maps, bump mapping and DOTPRODUCT3 stages.** The fixed-function
  shader lowering (`v9x_d3d_ps_fixed_shader`) is DDI 8's alone. A DDI 7
  draw with a cube-map stage is refused in either T&L mode, as it was
  before the T&L work. Programs: DirectX 7 titles with cube environment
  maps. (read)
- **Two coordinate sets under T&L.** The T&L key passes two sets
  (`V9X_R3D_TNL_MAX_TEXTURES`), and the engine draws two stages
  (`limits->texture_stages`). A third stage's set is not transformed.
  (read)
- **No indexed vertex blending.** Four blend matrices are claimed,
  none indexed. (read)
- **Driver vertex buffers.** DirectX 7 vertex buffers now come through
  the execute-buffer callbacks too (02950fdd), allocated in the
  driver's shared heap. DirectX 7 sets no HINTSTATIC, so every vertex
  buffer counts as static until it is locked eight times. Only V9XD32
  has run on it. To test: 3DMark2000 v1.1, 3DMark99 MAX, Final Reality.
  (untested)

## DirectX 8 (DDI 8)

What works: everything above, plus PS 1.x draws on the vertex stage
(`draw_shader_tnl`), hardware point sprites, GPU-held static vertex
buffers, and a CPU path for what the vertex stage does not do.

- **No vertex shaders.** `VertexShaderVersion` 0: programs run vertex
  shaders on the runtime's software vertex processing. 3DMark 2001 SE's
  Vertex Shader test and Nature's trees take this path. (read)
- **One stream.** `MaxStreams` 1: a program that needs more streams on
  hardware vertex processing (tweening, separate position and colour
  streams) gets software vertex processing or fails to create its
  device. (read)
- **No indexed vertex blending.** `MaxVertexBlendMatrixIndex` 0. (read)
- **Index buffers are the runtime's.** `HWINDEXBUFFER` is not claimed;
  every T&L batch widens, rebases and stores its indices on the CPU
  (see the waiting work below). (read)
- **Dynamic vertex buffers are copied every draw.** Only static ones are
  kept on the GPU; a buffer with HINTDYNAMIC, or one locked eight
  times, is copied per draw as before. (read)
- **Sets 2 and 3 generated or transformed under a pixel shader.** Such a
  draw takes the CPU path, slowly. (read)
- **Points under a pixel shader, and lines.** CPU path. (read)
- **CLIPTLVERTS.** Claimed with point sizes. Under it the runtime leaves
  clipping of its own software vertex processing's output to the
  driver, and the pre-transformed path clips depth only: geometry that
  crosses behind the camera may draw mirrored. It was not Nature's
  bands. (read; untested)
- **Point sprites' edges.** Drawn as the hardware's square points:
  V9XTNLP's Sprites scene lights 2176 pixels against the runtime's
  2216, the difference at the edges at fractional widths. (measured)
- **Environment Bump Mapping is slow.** 66 fps against 148 on the
  runtime's T&L (3DMark 2001 SE). Not looked at yet. (measured)

## DirectX 9 (DDI 9)

The DirectX 9 caps are DirectX 8's plus DDI 9's, so a DirectX 9 program
sees hardware T&L when the device is offered. A fixed-function draw
with an FVF (`SetFVF`) takes the DDI 8 T&L path.

- **Vertex declarations.** A draw described by a declaration
  (`SetVertexDeclaration`) with untransformed positions is not routed
  to the T&L path. (read)
- **ps_2_0 and ps_3_0 with object-space vertices.** No T&L path,
  neither the vertex stage nor the CPU. (read)
- **No vertex shaders.** As DirectX 8; vs_3_0 runs on software vertex
  processing, which passes its outputs by semantic. (read)
- **CLIPTLVERTS.** As DirectX 8, claimed since the DDI 9 point work.
  (read; untested)
- **To test:** 3DMark03 (a build that runs on Windows 98 SE now
  installed on the M4800), and `scripts/build-d3d9-probe.ps1`.

## Fixed

- 2026-12-19, 7c162b23: Nature's bands from the fisherman to the
  top-left corner, in both T&L modes. An own-format indexed list drawn
  in pieces overran the piece's vertex order on 24- and 28-byte
  vertices (bisected to da735be4).

## Waiting for the go: smaller performance items

After profres1 (24401), the driver is about 28 % of the game tests'
time; Windows' timers, called by 3DMark, take about 47 %. These items
are each 1 to 3 %:

1. **Index handling.** A raw T&L batch passes its indices three times:
   widened to longs (`v9x_d3d_u16_widen`), rebased to 16 bits in the
   flush (`v9x_d3d_tnl_raw_flush`), and stored in the slot
   (`v9x_d3d_hsw_put_indices`). One pass, or the application's own
   index buffer on the GPU (`HWINDEXBUFFER`), would remove most of it.
2. **Status reads.** Each draw reads the blitter's sequence uncached
   (`v9x_d3d_hsw_blitter_idle`), and `idle_now` and the blitter waits
   are about 3 % together.
3. **Per-draw texture lookups.** Every texture of every draw walks its
   mip chain and recomputes its tree (`v9x_d3d_hsw_mip_levels`,
   `v9x_hsw_mip_layout`): about 1 %, which a cache keyed by surface
   and a chain generation would remove.
