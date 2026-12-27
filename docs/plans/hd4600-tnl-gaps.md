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
materials, fog, texture generation and transforms on two sets, and on
four under the stages' own program); vertex blending, user clip
planes, points and lines on the CPU path (`v9x_d3d_tnl_cpu_prim`).

- **Pre-transformed vertices under the stages' own program** are made
  wide on the CPU (`v9x_d3d_ps_list`) and drawn a batch at a time;
  object-space ones join shared batches (see Fixed). (read)
- **More than four coordinate sets on the vertex stage.** The wide key
  carries four (t0-t3); the CPU path reads four too
  (`V9X_D3D_TNL_CPU_SETS`). Not a gap: a stage names any of the eight
  sets, and no more than four stages read one. (read)
- **No indexed vertex blending.** DirectX 7 has none; four blend
  matrices are claimed. (read)
- **Driver vertex buffers.** DirectX 7 vertex buffers now come through
  the execute-buffer callbacks too (02950fdd), allocated in the
  driver's shared heap. DirectX 7 sets no HINTSTATIC, so every vertex
  buffer counts as static until it is locked eight times. 3DMark2000
  (build 340) draws through them correctly (2026-12-19). (measured)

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
- **Indexed vertex blending not claimed.** `MaxVertexBlendMatrixIndex`
  0: the CPU path blends by index, but 3DMark 2001 SE's Lobby is
  faster on the runtime's own skinning (see the bigger features, 3).
  (measured)
- **Index buffers are the runtime's.** `HWINDEXBUFFER` is not claimed;
  every T&L batch widens, rebases and stores its indices on the CPU
  (see the waiting work below). (read)
- **Dynamic vertex buffers are copied every draw.** Only static ones are
  kept on the GPU; a buffer with HINTDYNAMIC, or one locked eight
  times, is copied per draw as before. (read)
- **Points under a pixel shader, and lines.** CPU path. (read)
- **CLIPTLVERTS.** Claimed with point sizes. The driver cuts
  pre-transformed triangles to 0 <= z <= 1 in screen space, which is
  exact while rhw is positive; a triangle with a vertex behind the eye
  (rhw below zero) is dropped (see Fixed). (read)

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

- 2026-12-19: DirectX 7 and 8 told what the fixed-function draw does.
  On Haswell the triangle caps now claim anisotropic filtering (min and
  mag, MaxAnisotropy 16), the mip LOD bias, ZBIAS, range fog, fog by w,
  border and mirror-once addressing each axis its own, and the blend
  factors DESTALPHA, INVDESTALPHA, SRCALPHASAT, BOTHSRCALPHA and
  BOTHINVSRCALPHA - all of them DirectX 9's already, drawn by the same
  code. ZBIAS (state 47, gone at DirectX 9) is drawn as a depth bias of
  -zbias / 65536. 3DMark2000 reads "Anisotropic Filtering: Yes", "Range
  Fog: Yes", "W-Fog: Yes". No W-buffer: the depth buffer holds z.

- 2026-12-19: DDI 8's fourth blend stage. DirectX 8 was told four
  stages and the stages' own program drew three; a fourth stage
  (`stage3_*`) is now the program's, and ValidateDevice refuses a setup
  whose program PS 1.1 does not take (eight arithmetic instructions).

- 2026-12-19: pre-transformed triangles behind the eye. Under
  CLIPTLVERTS a triangle with a vertex of negative rhw is dropped
  (`v9x_r3d_behind_eye`): its screen position is mirrored, and no cut in
  screen space mends it. A zero rhw is left alone.

- 2026-12-19: point sprites' widths rounded. The hardware takes a point's
  width in eighths of a pixel, the fraction below cut off; the vertex
  kernel adds half an eighth. V9XTNLP's Sprites: 2224 pixels lit against
  the runtime's 2216 (2176 before), the sum 0.36 % over (1.8 % under).

- 2026-12-19: no blitter read per draw, and a T&L draw with the last
  one's state takes its block. A draw asked the status page whether a
  blit could still be writing what it reads; the 16-bit driver's blits
  finish before it returns, so only the HAL's own can, and it notes
  when it sends one (`v9x_hsw_blitter_quiet`). A joining T&L draw whose
  fragment state and viewport are byte for byte the batch's last draw's
  points at that draw's block instead of writing its own, so a slot's
  state area holds more draws (228,000 of 2 million batches had closed
  for it). Polls back off 256 PAUSEs, not 64: at 64, 3DMark2000's High
  Polygon Count fell to 93 M triangles a second again once the CPU
  path was cheaper; at 256 it is 98.9. 3DMark 2001 SE 25492 (25044),
  3DMark2000 42176 (41610).

- 2026-12-19: a raw T&L batch's indices read once. An indexed list
  joining the batch is kept as the application's own indices
  (`raw_segs`); a batch of one draw goes to the engine as they lie,
  which rebases them as it stores them (`index_low`), and one of more
  is rebased in one pass. It was widened, rebased and stored: three
  passes. 3DMark 2001 SE's High Polygon Count (1 light) 190.9 MTriangles
  a second from 114.

- 2026-12-19: per-draw texture lookups kept. `v9x_d3d_hsw_mip_levels`
  keeps its answer per top surface while no surface is created,
  destroyed or attached (`v9x_surface_generation`, ddhal_core.c) and the
  top is unchanged.

- 2026-12-19: status polls back off. A poll that finds the engine busy
  waits 64 PAUSEs before the next uncached read (`V9X_POLL_BACKOFF`):
  read back to back, they took memory from the GPU, and with the two
  items above 3DMark2000's High Polygon Count fell from 98 to 75
  MTriangles a second - the faster draw path only reached its waits
  sooner. It is 97.7 again. 3DMark 2001 SE 25044 (24393; Car Chase,
  Dragothic, Lobby and Nature all up), 3DMark2000 41610.

- 2026-12-19: the stages' own program's T&L draws share batches. Each
  PS 1.x draw through the vertex stage (`v9x_d3d_hsw_draw_shader_tnl`)
  was a batch of its own, the pipeline set up and drained each time;
  they join a shared batch now as fixed-function T&L draws do, each
  joining draw's binding table, surfaces, samplers, fragment state,
  viewports and PS constants in a 1 KB block
  (`v9x_intel_hsw_draw_append_vs_ps`). `v9x_d3d_ps_tnl_draw` reads a
  list's indices once for their range, and rebases them in one loop.
  Dragothic High: 168 fps from 155.

- 2026-12-19: a vsync-off Flip waits for the frame before, not for the
  engines' idle. With that frame's present still waiting, the Flip
  waited for both engines to finish everything, the frame just queued
  included, so the render engine sat idle while the next frame's first
  draws were built (`v9x_hsw_idle_now` 2 % of 3DMark 2001 SE's game
  tests). It waits for that frame's render sequence now
  (`v9x_hsw_present_reach`), the engines' wait only past its bound.
  With the batches above: 3DMark 2001 SE 24393 (Dragothic High 179.7,
  Lobby Low 354.9), 3DMark2000 41660 (39507; Helicopter Low 711 from
  643, fill rate 2421 and 3340 MTexels/s from 2231 and 2884).

- 2026-12-19: sets 2 and 3 generated and transformed on the vertex
  stage. The wide key (`V9X_R3D_TNL_WIDE`) names their generation and
  matrices (`v9x_d3d_tnl_wide`, `texture23` in the constant block), so
  a draw under a pixel shader or the stages' own program whose third or
  fourth stage generates or transforms its set no longer takes the CPU
  path. 3DMark 2001 SE's Environment Bump Mapping: 572 fps (66 before,
  148 on the runtime's T&L). V9XD32 T18's Stage2Gen scene draws it.

- 2026-12-19: DDI 8 fixed-function stages through the program. DDI 8's
  caps are DDI 7's extended ones (TextureOpCaps 0x00FEFFFF), so they
  claimed every combine while their draws took the two units' nearest:
  a setup the units do not draw exactly now goes to
  `v9x_d3d_ps_fixed`, as DDI 7's, and ValidateDevice refuses a third
  stage that neither the program nor the units' fold
  (`v9x_d3d_stage2_unfolded`) draws.

- 2026-12-19: a DirectX 7 program after a DirectX 8 one drew at DDI 8.
  The driver object's level is the process's that made it, and
  DirectDraw keeps the object across programs when the mode does not
  change, so V9XD32 run twice drew its second run's DirectX 7 contexts
  as DDI 8: no stages' own program, and MIPFILTER read in DirectX 8's
  numbering (NONE as POINT, POINT as LINEAR). A context made by a
  process that has loaded neither D3D8.DLL nor D3D9.DLL is DDI 7 now.
  3DMark2000 run after 3DMark 2001 SE or V9XD32 had scored 43031 with
  the extra mipmapping; from a fresh boot it scores 39802 on the
  previous build and 39507 on this one, whatever runs before it.

- 2026-12-19: DDI 7 DXT lock size. Lock hands out a DXT level's blocks
  back to back, but lPitch, DirectX 7's dwLinearSize under
  DDSD_LINEARSIZE, still said the tree's pitch: 128 bytes for a 64 x 64
  DXT1's 2048. It is the level's size while locked now. The "lone 8x8
  DXT1 samples wrong" entry was V9XD32 writing rows at that pitch; T16
  draws 8 x 8, 16 x 16 and 64 x 64 green, and DirectX 8's pitch
  (T19Dxt1Pitch 0x10) is unchanged.

- 2026-12-19: DDI 7 S3TC. The 16-bit driver lists DXT1, DXT3 and DXT5
  as FourCC codes on Haswell, and the DDI 7 texture list names them, so
  DirectX 7 programs can make DXT textures in video memory (3DMark2000:
  "S3 Texture Compression: Yes"). V9XD32's T16 makes, locks and draws
  them.

- 2026-12-19: DDI 7 bump mapping, DOTPRODUCT3, cube maps and three
  stages. DirectX 7 programs are told BUMPENVMAP, BUMPENVMAPLUMINANCE,
  DOTPRODUCT3, cube maps, three stages and four coordinate sets, and
  the bump formats V8U8 and L6V5U5. The stages are drawn through the
  ps.1.1 lowering (`v9x_d3d_ddi7_fixed`), which now also writes
  ADDSIGNED(2X), SUBTRACT, ADDSMOOTH, the alpha blends,
  BLENDTEXTUREALPHAPM, the four MODULATE..ADD mixes and the COMPLEMENT
  and ALPHAREPLICATE modifiers; a setup the two units do not draw
  exactly goes to that program, indexed lists whole. 3DMark2000's
  Emboss 1-pass (1016.6 fps) and Environment bump test (953.3 fps) now
  run; both were "Not supported". Its environment test is a base,
  BUMPENVMAP and an ADDSIGNED environment stage, gated on
  ValidateDevice after it makes a V8U8 texture in video memory.

- 2026-12-19, 7c162b23: Nature's bands from the fisherman to the
  top-left corner, in both T&L modes. An own-format indexed list drawn
  in pieces overran the piece's vertex order on 24- and 28-byte
  vertices (bisected to da735be4).

## 3DMark2000's profile (2026-12-19)

V9XPROF over a whole default run, 362,883 samples, on the build of
a5cae59c with the T&L device offered: KERNEL32 34 % (3DMark's timers),
V9XHAL 43 %, 3DMark's own modules and D3DIM700 the rest. In the HAL,
about 23 points wait on the GPU or read its status: `eng_hsw`'s first
statics (register reads, `v9x_hsw_idle_now`, `v9x_hsw_blitter_wait`;
the map puts them under `si_shader!v9x_si_shader_wide9_vs_`, the last
public before them) 9.6 %, `v9x_d3d_hsw_close_open` 8.5 %,
`v9x_d3d_hsw_render_reached` 2.7 %, `v9x_d3d_hsw_mark_forget` 2.1 %,
`v9x_hsw_blitter_settle` 1.9 % - the status reads below. Then
`v9x_d3d_tnl_key` 3.4 % (the key and constants rebuilt whenever a
state changes, the world matrix per object among them) and
`v9x_d3d_fog_table_apply` 3.0 % (table fog on pre-transformed
vertices, per vertex on the CPU).

## Smaller performance items

After profres1 (24401), the driver was about 28 % of the game tests'
time; Windows' timers, called by 3DMark, take about 47 %. Three items
of 1 to 3 % each waited for the go; all three are done (see Fixed):
index handling, the status waits and the per-draw texture lookups.
What waits now is the GPU's: a Flip waiting for the frame before's copy
(the page it reads is the next frame's first target) and the slot wait
with fifteen batches queued, about 3 % of the game tests together.

Next, the bigger features, in this order unless decided otherwise:

1. **Hardware vertex shaders** (DirectX 8): run on Haswell's vertex
   stage instead of the runtime's software processing - the largest
   remaining win for 3DMark 2001 SE's Vertex Shader test and Nature. A
   major project.
2. **Multiple vertex streams** (`MaxStreams` 1 now): tweening and split
   streams get software vertex processing.
3. **Indexed vertex blending**, DirectX 8 (DirectX 7 has none). Done in
   the CPU path, not claimed (2026-12-19): `INDEXEDVERTEXBLENDENABLE`,
   `WORLDMATRIX(0..255)`, 0WEIGHTS to 3WEIGHTS. DirectX 8's runtime
   takes `LASTBETA_UBYTE4` off the FVF it sends, so the last beta is the
   indices whenever the state is on (`v9x_d3d_tnl_indices`). With
   `MaxVertexBlendMatrixIndex` 255, V9XTNLP's IndexBlend, IndexRow and
   IndexCol matched the runtime's software processing, but 3DMark 2001
   SE's Lobby took it and fell from 361.8 to 246.5 fps (low) and 179.0
   to 121.0 (high), the score from 25280 to 23059: without the cap it
   skins on the runtime's own processing, faster than the CPU path.
   `V9X_D3D_TNL_INDEXED_CLAIMED` stays 0 until the vertex kernels blend
   from a palette read by index (with item 1's relative addressing).
4. **More than four texture-coordinate sets**: not a gap (2026-12-19).
   Any stage may name any of the eight sets on both the kernel and CPU
   paths; only four are ever read (four blend stages, PS 1.1's t0-t3).
5. **Dynamic vertex buffers** copied every draw. Measured, left as it
   is (2026-12-19): over a whole 3DMark 2001 SE run under V9XPROF the
   per-draw copy (`v9x_d3d_hsw_tnl_copy`) is 0.69 % of the samples, and
   the buffer the application has just written is in its cache. Keeping
   dynamic buffers in the aperture would move that write to
   write-combined memory (slow for a program that reads back) and needs
   DISCARD renaming and NOOVERWRITE tracking; at most ~0.7 %. The index
   handling beside it (`v9x_d3d_hsw_put_indices`, 1.69 %) is the larger
   item: see `HWINDEXBUFFER` under DirectX 8.
6. **DirectX 7 driver vertex buffers**: tested (2026-12-19) on what the
   M4800 has. 3DMark2000 (build 340) creates its vertex buffers through
   the execute-buffer callbacks (VERTEXBUFFER caps, 696 locks a run,
   V9XEXB.LOG) and renders them correctly (Helicopter frame grabs); it
   scored 41645, as before. 3DMark99 MAX and Final Reality are DirectX 6
   programs with no DirectX 7 vertex buffers, and Need for Speed: Porsche
   2000 asks for its CD.

Later, if wanted (estimates, not measured):

1. **The Flip's copy wait on the GPU.** The render engine, not the CPU,
   waits for the frame before's copy (a blitter-to-render semaphore), so
   the CPU builds the next frame meanwhile. About 0.5-1.5 %, mostly in
   the 400 fps tests; risk of hangs or torn frames if the sync is wrong.
2. **Fewer, larger batches.** The slot wait itself gains nothing (the
   GPU is the limit there); less per-batch GPU work might give 0.5-1 %.
3. **The T&L key.** `v9x_d3d_tnl_key` rebuilds the key and constants on
   every state change, a world matrix per object among them: 1.1 % of
   3DMark 2001 SE's game tests, the largest single driver item left.
