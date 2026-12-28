# HD 4600 Direct3D: what the T&L device still lacks, and what waits

Date: 2026-12-19. A tracking list, kept up to date as items close. The
T&L device is `V9X_D3D_TNL_DEVICE_OFFERED` in `d3d_core.c`: 1 in every
build since 2026-12-21, for DirectX 7, 8 and 9. The work behind it is recorded in
[2026-12-17-hd4600m-tiled-render-targets.md](../decisions/2026-12-17-hd4600m-tiled-render-targets.md).

Each item says what is missing, what a program sees, and how sure we are:
**read** (from the code, not run), **measured** (seen on the M4800), or
**untested**.

## Next, agreed with the owner (2026-12-22), in this order

1. **The texture pool under stress on the M4800:** a DOS box and back,
   Alt+Tab out of a game, mode changes in a row, a long soak (30 Max Payne
   cold starts). Done (2026-12-26) with the pool at 24 MiB, then 32 MiB
   again (2026-12-27, eleven hard resets and a regression): all pass,
   30 cold starts included; DOS boxes need `MaxFileCache` in SYSTEM.INI
   (see docs\plans\intel-haswell-system-memory-textures.md).
2. **A 64 MiB pool** (2 GiB of RAM; the mapping must end where the pool
   does: `V9X_HSW_MAP_BYTES_MOBILE`, `V9X_POOL_MAPPED_HSW_M`). Deferred by
   the owner; the system arena refused 30 MiB on some boots, so 64 MiB
   would need another home for the pages.
3. **A broader DirectX 9 pass** now that VS 3.0 is claimed: 3DMark05, Far
   Cry, the Splinter Cell: Chaos Theory demo; what breaks, and which of the
   items below they need.
4. **Float textures and render targets** (R16F to A32B32G32R32F; HDR).
   Textures done (2026-12-26): the six formats are published on Haswell
   (`limits.float_textures`, `v9x_d3d_hsw_float_format`), filtered, and a
   channel a format lacks reads 1 through the surface's channel selects,
   as Direct3D 9 has it. V9XD9's Float9 rows pass on the M4800 (red 1.5
   survives the shader, so the texel is a float one). Ivy Bridge has no
   channel selects and is left without. Render targets done too
   (2026-12-27): the six formats are published with
   OFFSCREEN_RENDERTARGET (`limits.float_targets`), drawn in their own
   rows (no tiled shadow), cleared by the engine's 3D fill; the CPU and
   blitter fills refuse them. Nothing clamps: V9XD9's FloatRt9 draws 2.0
   into each and reads it back as 2.0. Blending is the hardware's on all
   six (Gen7.5 blends 32-bit floats too).
5. **The GPU's own time in Game Tests 2 and 3:** the 7 % fill-rate gap to
   the merged driver first, then HiZ (depth read back by programs makes it
   risky).
6. **Dynamic vertex buffers in the pool**, read in place instead of copied
   per draw. Built and measured 2026-12-27 (4bdaf46b), then reverted on
   the owner's word: 3DMark03 3,775 -> 3,805 and 3,799, about noise, for
   870 lines of renaming and pool placement. The 3DMark03 profile showed
   GT4 limited by the CPU, the vertex copy 12-17 % of its time; but that
   copy reads buffers the driver never sees locked, not the dynamic ones.
   Read back through the aperture by the CPU, the large dynamic buffers
   cost 8 % (3,776 -> 3,481): any return needs a buffer the CPU reads
   sent back to system memory, as 4bdaf46b did. Kept: V9XD9's Dyn9 and
   V9XPS.LOG's vs-res, vs-vb and vs-exb counters. Left: why GT1-4's other
   buffers never reach the execute-buffer callbacks.
7. **Leftovers:** points under a pixel shader on the vertex stage; Mother
   Nature's 2D texture on a sampler its ps declares cube (vs-state3).
8. **Multiple render targets and vertex texture fetch**, only if item 3
   shows something needs them.

After the upstream pull request, agreed 2026-12-27:

9. **HiZ** for Game Tests 2 and 3's depth and stencil work. Every path
   that clears, locks or samples a depth buffer must resolve it first.
10. **Antialiasing (multisampling)** for DirectX 8 and 9: 2x/4x/8x
    surfaces, sample positions and mask, and a GPU resolve at Present
    and StretchRect.
11. **3DMark 2001 SE's 1.2 % since the rebase onto 1.12.0**: 27,932 and
    27,949 against 28,249-28,342 before, on the M4800 (2026-12-27);
    3DMark03 the same as before (3,771 and 3,775). Not yet looked into:
    a profile against the pre-rebase build's first.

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

- **Vertex shaders 1.1** (2026-12-19, `V9X_D3D_VS11_CLAIMED`): 96
  constants, c[a0.x + n] included. Triangles run on the vertex stage
  (`hsw_vs11.c` kernels, joining the shared batches); points, lines,
  projected stages, user clip planes and declarations the vertex fetch
  does not take (a stream past 0, UBYTE4, SHORT2/4) run the interpreter
  on the CPU path. A declaration without a function draws as the FVF it
  matches, else not at all. (measured: V9XTNLP's VsBase, VsLit, VsSkin,
  VsMath, VsDefault; 3DMark 2001 SE)
- **One stream.** `MaxStreams` 1 still: the CPU path reads a shader's
  other streams, but fixed-function declarations over several streams
  are not drawn, so they are not invited. (read)
- **Indexed vertex blending not claimed.** `MaxVertexBlendMatrixIndex`
  0: the CPU path blends by index, but 3DMark 2001 SE's Lobby is
  faster on the runtime's own skinning (see the bigger features, 3).
  (measured)
- **Index buffers are the runtime's.** `HWINDEXBUFFER` is not claimed;
  every T&L batch widens, rebases and stores its indices on the CPU
  (see the waiting work below). (read)
- **Dynamic vertex buffers are copied every draw.** Only static ones are
  kept on the GPU; a buffer with HINTDYNAMIC, or one locked eight
  times, is copied per draw as before. Reading them in place was built
  and reverted (item 6 above). (measured)
- **Points under a pixel shader, and lines.** CPU path. (read)
- **CLIPTLVERTS.** Claimed with point sizes. The driver cuts
  pre-transformed triangles to 0 <= z <= 1 in screen space, which is
  exact while rhw is positive; a triangle with a vertex behind the eye
  (rhw below zero) is dropped (see Fixed). (read)

## DirectX 9 (DDI 9)

What works, since 2026-12-21 (`V9X_D3D_VS9_CLAIMED`): the T&L device and
vertex shaders 1.1 and 2.0, 256 constants. DDI 9 sends a function and a
declaration apart; each pair is parsed into the program the DirectX 8
path runs (`v9x_vs11_parse9`; `v9x_vs20_parse9`, which writes a vs_2_0's
static loops, conditions and calls out for the i# and b# set). On the GPU
under the stages, PS 1.1 and DirectX 9's PS 1.2 to 2.0
(`draw_vs11_shader9`, eleven attributes). Declarations alone draw as the
FVF they match, or gathered into one. Measured by V9XD9's HwVs9, thirteen
scenes against the runtime's own vertex processing, every pixel the same.

- **On the CPU path** (`v9x_d3d_cpu_draw`): fixed function under a
  DirectX 9 pixel shader; and with a vertex shader, table fog under a
  DirectX 9 pixel shader, points under any pixel shader, streams past 1,
  UBYTE4 and SHORT2/4 elements. V9XPS.LOG's vs-why counts what went there and why,
  vs-table what the table parsed and evicted, hsw-sends the engine's
  batches by where they were sent; all three past the log's line
  allowance. (read)
- **Constants indexed by a0 past what is pushed** (2026-12-22): a
  vs_2_0 whose c[a0 + n] reach past the 128 vec4s a vertex kernel is
  handed - up to the highest constant the application has set or the
  program defines (`reach`) - has the constants it names directly pushed,
  packed, and every c[a0 + n] read from memory: a SIMD4x2 sampler ld
  from the slot's T&L area, bound as one row of R32G32B32A32 texels at
  the vertex stage's binding table entry 0 (Mesa's Gen7 pull constant
  load). The draw writes c0 up after the push GRFs and their first
  texel into the push vec4 `pull_slot`. 3DMark03's Mother Nature skins
  with c[a0.x] up to c195: GT4 13.7 -> 19.5 fps, the overall score
  3140 -> 3205 (M4800). (measured: V9XD9 HwVs9 scene 16, c201 and c202)
- **Lines under a vertex shader** (2026-12-22) are drawn as the
  hardware's one-pixel lines (line list, SF width 0): 3DMark03's Mother
  Nature draws its grass so, 8.4 million a run, all of them through the
  interpreter before. User clip planes under one are the clipper's: the
  vertex kernel writes sixteen VUE slots in two URB messages. (measured:
  V9XD9 HwVs9 scenes 5 and 13)
- **Video memory is 62 MB** (`HeapEnd` 03DA0000 on the M4800): static
  vertex buffers kept on the GPU take from the textures' room, and in
  3DMark03's Battle of Proxycon the runtime's texture manager uploads
  (TEXBLT) a seventh of the time. Placing buffers in GTT-mapped system
  memory would leave the heap to textures. (measured, profile)
- **vs_3_0 is claimed** (2026-12-22, `V9X_D3D_VS30_CLAIMED`), beside
  ps_3_0. r3d_vs20.c writes its per-vertex flow out as predication: each
  open if_comp, if p0, callnz p0 and each loop that breaks has a mask, a
  component of a hidden temporary (r32 up), and every instruction inside
  writes only where its mask is set (V9X_VS11_INST's pred); both sides of
  an if and every turn of a loop run. setp and predicated instructions
  use the same gate; _sat is taken; o0-o11 go to oPos, oD#, oT#, oFog and
  oPts by their dcl's semantic, several to one o# through a temporary;
  texldl reads 0 (no vertex texture format is offered). The kernel builds
  a gated instruction in its own register and moves it under f0. The
  9.0c runtime offers no HAL for VS 3.0 without the rest of Learn's
  "Reporting Capabilities for Shader 3 Support" list: an 8K guard band,
  FOGVERTEX, point filtering for vertex textures,
  VERTEXELEMENTSCANSHARESTREAMOFFSET (40h) and the DeclTypes UBYTE4,
  UBYTE4N, SHORT2N, SHORT4N, FLOAT16_2/4 - the debug runtime named the
  last missing one. Those types (and USHORT2N/4N) are fetched by the CPU
  path and the vertex stage. (measured: V9XD9 HwVs9 scene 17, a
  vs_3_0/ps_3_0 pair against the runtime's own vertex processing, every
  pixel the same; host tests run the flow against C and the kernel)
- **vs_2_x** is not claimed; vs_3_0 covers what it adds. (read)
- **A vs_2_0 or vs_3_0 past 768 instructions** once its loops and both
  sides of its ifs are written out is not drawn (vs9-refused in
  V9XPS.LOG). (read)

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

1. **Hardware vertex shaders** (DirectX 8): done (2026-12-19). 3DMark
   2001 SE 25417 to 29080 on the M4800: Car Chase 462/150 to 463/171,
   Dragothic 412/186 to 433/267, Lobby 362/179 to 386/205, Nature 134.5
   to 169.5, Vertex Shader 193 to 347, Advanced Pixel Shader 86 to 256.
   Every VS batch's URB entries now take sixteen inputs. Two faults the
   first build had (2026-12-20), both now in V9XTNLP: an address
   immediate that is not whole registers does not carry on the HD 4600
   (a0 at byte 16 of a register plus 16 read the same register's byte 0:
   Lobby's and the Vertex Shader test's skinned agents torn apart,
   VsBoneCol3), so a0 is reloaded for such offsets; and a PS 1.x draw
   fetched its vertices by the FVF's elements, not the shader's (the
   Advanced Pixel Shader test all black, VsPs).
2. **Multiple vertex streams**: a shader's streams past 0 are read on
   the CPU path; the vertex stage and fixed-function declarations take
   stream 0 only, and `MaxStreams` stays 1.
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

Next (2026-12-20, in this order):

1. **Index buffers on the GPU** (`HWINDEXBUFFER`): the CPU widens,
   rebases and stores every T&L batch's indices, 1.69 % of a 3DMark
   2001 SE profile. Done 2026-12-20: claimed (`V9X_D3D_HW_INDEX_BUFFERS`),
   the runtime then creates index buffers through the execute-buffer
   callbacks (caps2 0x04000004 dynamic, 0x04000008 static) and the
   static ones are kept on the GPU as static vertex buffers are; a
   fixed-function T&L draw whose indices lie in one, with its vertices in
   a resident vertex buffer, points the index buffer state at them and
   copies nothing (`v9x_d3d_hsw_ib_gfx`). M4800: 3DMark 2001 SE 28237 ->
   28974; Car Chase 462.3/170.4, Dragothic 423.4/264.1, Lobby
   387.6/206.9, Nature 170.8; everything drawn as before.
2. **Pixel shaders 1.2 and 1.3 at DirectX 8** (DDI 8 claims 1.1).
   Done 2026-12-20: the PS 1.x parser (`d3d_ps11.c`) takes versions 1.2
   and 1.3 and the instructions 1.1 still refused (texreg2ar,
   texreg2gb, texm3x2pad, texm3x2tex) with 1.2's and 1.3's (dp4, cmp,
   texreg2rgb, texdp3, texdp3tex, texm3x3), marking such a program
   `extended`; the reference interpreter and Haswell's kernels
   (`hsw_ps11.c`) run them, held to each other in the host EU model.
   Only an engine with `ps11_extended` (Haswell) keeps an extended
   program, and DirectX 8 is told PixelShaderVersion 1.3 there.
   texm3x2depth since the same day too: the kernel sends the depth (pad /
   row, 1 where the row is 0, saturated) after the colour and the WM is
   told the shader computes depth, through both draw paths (draw_shader
   and draw_shader_tnl); Sandy Bridge's kernel refuses it. V9XTNLP's
   PsDepth and PsDepthSw (a D16 buffer cleared to 0.5, LESS) match
   texkill on both devices. V9XTNLP's pixel shader pairs (PsDp4Cmp, PsReg2Rgb,
   PsM3x2Tex, PsDp3Tex, PsM3x3, PsDp3) draw each against a program of
   the first instructions on the M4800 and match.
3. **More vertex shader draws on the vertex stage**: points and sprites
   (oPts), user clip planes, a second stream.
   Points done 2026-12-20: a point list under a vertex shader without a
   pixel shader goes to draw_vs11 (`v9x_d3d_vs_gpu_draw`), the kernel
   writing the width - oPts.x, or POINTSIZE where the program does not
   write it, clamped to POINTSIZE_MIN and _MAX - into the VUE header
   (`v9x_hsw_vs11_options.points`), drawn through the fixed-function
   points' SF and SBE, sprites included. V9XTNLP's VsPoints, VsSprites
   and VsPtsState match the software device's pixel for pixel. Under a
   pixel shader such points stay on the CPU (the PS 1.x wide path draws
   no points).
   Streams done 2026-12-20: DirectX 8 is told `MaxStreams` 16 where vertex
   shaders are claimed (DirectX 9 keeps 1). A vertex shader reading
   stream 1 draws on the vertex stage, its elements fetched from vertex
   buffer 1 (`v9x_hsw_fvf.stream1`), the stream's vertices copied after
   the indices, each such draw a batch of its own; streams past 1 stay on
   the CPU path, which reads all sixteen. A declaration alone over several
   streams, or out of FVF order, is gathered at each draw into one FVF
   vertex (`v9x_d3d_vs_repack_draw`, 256 KB at a time) and drawn as that
   FVF. V9XTNLP's VsStream2, VsStream2Ps and FfStream2 match the software
   device; the first two count on the vertex stage.
   User clip planes done 2026-12-20: under a vertex shader (where
   Direct3D gives them in clip space) the kernel writes oPos . plane into
   the two VUE slots after the position (`v9x_hsw_vs11_options.clip`),
   the attributes a 256-bit unit later (SBE read offset 2), and the
   clipper tests those distances (3DSTATE_CLIP DW2 23:16,
   `v9x_intel_hsw_clip_vertex_ucp`); each such draw a batch of its own.
   V9XTNLP's VsClip and VsClipPs (two planes) match the software device
   on the vertex stage. Fixed-function clip planes (world space) and
   clipped vertex shader points stay on the CPU.
4. **A DirectX 5 or 6 game or two**, beyond 3DMark99 and Final Reality.
   Waiting for one (2026-12-20): the M4800 has none installed - C:\SIERRA
   holds DOS games (Silpheed, King's Quest IV), Need for Speed: Porsche
   2000 (DirectX 7) wants its CD, and the rest are 3DMark 99 Max, 2000,
   2001 SE, Final Reality and the probes.

To do, not scheduled:

- ~~Software vertex processing, a stage's texture matrix under a PS 1.x
  shader~~ (found 2026-12-20 by V9XTNLP's pairs; settled the same day,
  not a driver fault): the runtime's software vertex processing
  transforms only the stages before the first whose COLOROP is DISABLE,
  pixel shader or not, and sends the rest of the sets raw, the
  TEXTURETRANSFORMFLAGS still as set. Stage 1's COLOROP was DISABLE in the
  probe; with it MODULATE the software device matches (V9XTNLP PsTexMat,
  PsTexMat2). Every driver gets the same vertices from the runtime, so
  nothing here can or should change it.
- **Need for Speed: Porsche Unleashed's car shadows** (reported
  2026-12-20) fought the road: the game draws through Glide 3 (its
  "Voodoo4" device, W-buffer), and `grDepthBiasLevel` (-1 to -229 for
  the shadows) was ignored. Fixed the same day: Glide 2 and 3 apply the
  bias to each vertex's depth, in the W-buffer's 4.12 float steps or
  the Z-buffer's 16-bit units (glide_vertex.c); confirmed in the game.
  Direct3D's ZBIAS also takes a slope term now (Wine's legacy depth
  bias), which the game does not use. Switched to its Direct3D renderer
  (3DSetup, "D3D Device") the game draws right, shadows included, but
  filled the 4,096-entry CreateSurfaceEx handle table (each mip level
  is a handle): about 400 surfaces went unregistered and 590 draws named
  unknown handles. The table is 16,384 a process now; a 60-second race
  logs neither.

- ~~3DMark03 broken again~~ (reported 2026-12-20, fixed 2026-12-21):
  DirectX 9's caps are built from DirectX 8's, which claim the T&L device
  and vertex shaders 1.1, so the runtime sent vertex shaders that
  `v9x_d3d_dp2_dx9` only logs. DirectX 9 is told of software vertex
  processing again (`v9x_d3d_caps9_software_vertices`). M4800: 990
  3DMarks, a whole run (GT1 34.2, GT2 9.9, GT3 5.5, GT4 3.0 fps, Vertex
  Shader 2.3, Pixel Shader 2.0 8.0). The low ones wait for hardware
  vertex shaders at DirectX 9.
- **3DMark03's Game Test 2 (Battle of Proxycon) shadows** (2026-12-21):
  large black, polygon-edged areas over the characters and the scene, as
  if the stencil shadows covered what is lit. Not new (sdz); the 4570's
  run of 2026-12-11 did not check this test's picture. Left until the
  frame rate allows a closer look (sdz).
- Pixel shader 1.4 at DirectX 8 (DDI 8); DirectX 9 has it. Looked at
  2026-12-20: DDI 9's 2.0 table and draw path take 1.4, but that path
  takes only pre-transformed vertices (a shader9 draw under a vertex
  shader or with object-space vertices is dropped), and DirectX 8 programs
  draw nearly all through hardware vertex processing; the same gap is the
  first suspect for 3DMark03. To be done with that DirectX 9 work.
- 24-bit Z for DirectX 5 and 6 programs (2026-12-20): such a program asks
  DDCAPS and the device's dwDeviceZBufferBitDepth for DDBD_24, and Haswell
  offers 16 and 32 (the D24X8 cell) only. Haswell's create_depth and
  texfmt would take 24 as the 32-bit cell (tried: a few lines each), but
  dd16.c's DDBD_24 for the Haswell engine type puts the intel-gma
  driver's _TEXT 13 bytes over its 57344-byte budget: a source moves to
  LEAFCODE first. Final Reality asks for 16 whatever is offered.
- Indexed vertex blending claimed once the vertex kernels blend from a
  palette (bigger features, 3).
- Fixed-function tweening (two positions or normals from two streams,
  D3DVSDE_POSITION2/NORMAL2): refused by the gathering (no FVF has them).
- Vertex shader draws the CPU still takes: projected stages, streams
  past 1, UBYTE4 and SHORT2/4 inputs, point lists under a pixel shader.
- A vertex shader's second stream joined into the open batch (each such
  draw is a batch of its own now).
- Dynamic vertex buffers in the aperture (measured ~0.7 %).
- ~~W-buffer~~ (2026-12-20: D3DPRASTERCAPS_WBUFFER on Haswell; under
  ZENABLE D3DZB_USEW a pre-transformed vertex's depth is 1 - rhw * WINFO's
  near w, planar in screen space, its sz not read; the T&L device's and
  the CPU T&L path's vertices keep the projection's depth, so the two
  agree. V9XD32 T20 draws a nearer-w, farther-sz quad first and keeps
  it); multisample antialiasing; curved-surface patches (none claimed).
- DirectX 3 and 5 execute buffers: the HAL draws only their triangle
  lists and returns every other instruction to the runtime; how much
  that costs is not measured.
- DirectX 9: hardware vertex shaders (vs_2_0, vs_3_0), declarations
  with object-space positions on the T&L path, ps_2_0/3_0 with
  object-space vertices.
- ~~The rendering errors deferred earlier in Final Reality and
  3DMark99.~~ Final Reality's robots fixed 2026-12-20: each robot
  triangle is drawn twice, one a call - opaque with depth writes, then
  again adding a highlight with writes off and LESSEQUAL - and the second
  pass failed against the first in specks and wedges that changed every
  frame. The first was appended to the open batch, which changed the
  depth-stencil state with none of the depth stall, depth cache flush and
  depth stall a workload sends; appended draws now send them when that
  state changes (v9x_hsw_depth_state_append, the three append paths),
  judged by what it says (struct v9x_hsw_draw's depth_key): judged by its
  address, which every change of state moves, it cost 3DMark 2000 3.5 %
  (40286 against 41775); by its key 3DMark 2000 scores 41903. A
  first fix, the depth test made late for every pre-transformed draw
  (0b76d06e), is undone. Ruled out on the way: mip levels, the filter,
  16-bit depth precision. 3DMark99 draws right (confirmed 2026-12-20).
- Done 2026-12-20, besides: the vertex shader and PS 1.x tables 128 slots
  each (32; an eviction or refusal logged), the DX5 lists' per-vertex
  depth census off outside measurement builds, and the Glide wrappers'
  depth buffer a 32-bit cell where the engine takes one (D24 on Haswell;
  a lock of it refused).

Later, if wanted (estimates, not measured):

1. **The Flip's copy wait on the GPU.** The render engine, not the CPU,
   waits for the frame before's copy (a blitter-to-render semaphore), so
   the CPU builds the next frame meanwhile. About 0.5-1.5 %, mostly in
   the 400 fps tests; risk of hangs or torn frames if the sync is wrong.
   Tried in its simple form 2026-12-20 and dropped: no wait for the copy
   just made when the chain has three pages or more (the next back buffer
   copied a flip earlier). 3DMark 2001 SE runs double-buffered, where the
   wait stays; 3DMark2000 (triple) did not move (41388 and 41427 with it
   and the T&L key's fast path below, 41837 and 41903 without either).
2. **Fewer, larger batches.** The slot wait itself gains nothing (the
   GPU is the limit there); less per-batch GPU work might give 0.5-1 %.
3. **The T&L key.** `v9x_d3d_tnl_key` rebuilds the key and constants on
   every state change, a world matrix per object among them: 1.1 % of
   3DMark 2001 SE's game tests, the largest single driver item left.
   Tried 2026-12-20 and dropped: a world-matrix change remade only the
   three matrices (a view change cannot: the lights go to eye space in
   the key). 3DMark 2001 SE 29177 (29286 without; its tests draw through
   vertex shaders, which this key does not serve), 3DMark2000 41506
   (41837 and 41903): no gain to measure, perhaps 1 % less.
