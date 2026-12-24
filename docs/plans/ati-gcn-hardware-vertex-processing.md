# GCN: hardware vertex processing for DirectX 8 and 9, Carrizo first

Status: proposed 2026-12-21. Phase 0 measured the same day
([record](../decisions/2026-12-21-gcn-hwvp-phase0-runtime.md)): the 9x
DX9 runtime creates a hardware vertex device under the claimed caps and
sends declarations, vs_1_1 tokens, constants, sixteen streams and
untransformed fixed-function draws as assumed. How its buffers get into
driver memory is not found. Michael chose the bulk copy for step 1 the
same day. The first slice is on main: the chip-neutral declarations and
per-draw stream ranges (`d3d_vp.c`) and the GCN fetch word table
(`vi_fetch.c`), both pure and host-tested. Step 2 is on main too: every
DDI 9 context keeps its streams and declarations as the records set them,
with nothing refused through V9XD9 and 3DMark03 on the t630
([record](../decisions/2026-12-21-gcn-hwvp-step2-record-state.md)), and
DirectX 8's D3DVSD declarations are parsed into the same state, tested
on 3DMark 2001 SE's own tokens
([record](../decisions/2026-12-21-gcn-hwvp-dx8-declarations.md)).
Step 3's first slice is on main: `v9x_vp_wide9_plan` and the GCN fetch
vertex shader (`vi_vsfetch.c`). In the host's GCN model it reads
software-processed vertices in place and exports what the CPU's
`v9x_d3d_ps9_wide_vertex` builds. It is wired in on GFX8 and GFX9.
On the t630, V9XD9 passes all 158 rows, and 112,599 of 3DMark03's
shader draws went in place
([record](../decisions/2026-12-21-gcn-hwvp-step3-fetch-wired.md)).
Table fog, small viewports and z off [0, 1] (33,189 draws) still go the
CPU way. Since then the in-place path clips z on the GPU and takes large
draws in pieces ([record](../decisions/2026-12-21-gcn-driver-cut.md)).
Step 4 has started: the vs_1_1 reference interpreter
(`v9x_sm_run_vs`, `d3d_shader9_vs_ref.c`) and the translator
(`vi_vs.c`: every vs_1_1 op, the macros, relative constants through the
constants' V#, outputs in the wide9 order) are on main. In the host's
GCN model the translator's exports match the reference on every test
program. Step 5's draw state is in `vi_3d.c` too (`tl_draw`'s
`viewport`, `vport`, `vport_rect`, `vport_z`, `cull`;
`v9x_vi_3d_viewport`), host-tested. Both are wired in
(`draw_shader9_vs`), and on the t630 a measurement build that claims
vs_1_1 drew V9XD9 `/hwvs`'s vertex shader right, scaled and culled
([record](../decisions/2026-12-21-gcn-first-vertex-shader.md)). Main
claims no vertex shader until fixed function runs on the GPU too.
Step 6 has started: `d3d_ffvs.c` turns a T&L key (`r3d_tnl.h`, the
Haswell device's front end) into a vs_1_1 program the translator runs,
held to the T&L reference in the host model, Direct3D lighting
included (point, spot, directional, specular). DDI 9 contexts keep the
T&L state, and fixed-function draws under hardware vertex processing
are routed to these programs (counted as dx9-ff), with fixed-function
pixels drawn as v9x_d3d_ps_fixed's ps.1.1 program (stages 0-2, no bump
stages yet); next the caps claim on main and its measurement, then
the rest
of fixed function. It is written beside
`vi_ps20.c` rather than
lifting that translator's helpers first, so the shipping pixel path is
not refactored before a second user exists; the lift is owed once both
are tested. Claims about the tree cite
files at `76f7bc5a`. Claims about the hardware or the runtime that nothing
here has measured are marked **unmeasured**. Five decisions are owed
(end of the plan).

Machine: the HP t630 (W9QI1ED7, GX-420GI, R7E Carrizo `1002:9874`,
10.0.1.202:9869, `reset`), on the LAN. Then the Oland, the Cezanne
(M-VEYK4N) and Mullins (M-JJN1ZZ).

Michael chose this over the cheaper path (fetching the runtime's
software-processed vertices in place) on 2026-12-21, after the profile
below.

## Why, and what the evidence says it buys

The 3DMark03 profile on the t630
([record](../decisions/2026-12-21-t630-3dmark03-vertex-processing-profile.md)):

- The runtime's software vertex processing takes 7.2 % of the heaviest
  window, plus 3.8 % in "unknown", inferred to be its generated code.
- The driver takes 85.4 %. Most of that is per-vertex work that exists
  only because vertices arrive transformed, in the runtime's layout, in
  system memory:
  - each vertex converted to the wide shader vertex, 26 % or more;
  - per-draw staging and the arena copy, about 15 %.
- The CP wait is 0.1 %. The CPU is the bound, not the GPU.

Hardware vertex processing removes both costs, not only the runtime's.
Vertex and index buffers would live in video memory, the GPU would fetch
them in the application's own layout, and the CPU would touch no vertex.
That is the goal every step below is measured against:

> **No per-vertex CPU work on the hardware path.** A step that converts,
> copies or caches vertices on the CPU has rebuilt the cost it was meant
> to remove.

The Haswell T&L device is the warning. It was built, drew correctly and
lost to the runtime: 3DMark 2000 1558 against 2322
([record](../decisions/2026-10-27-haswell-tnl-step6-d3d-device.md)). It
converted every vertex on the CPU into a 64-entry cache. It also rebuilt
the key and repacked up to 1440 bytes of constants for each batch of
about 100 triangles. This plan avoids both by construction (steps 1 and
7).

## What the tree has (76f7bc5a)

### Direct3D front end

- **Caps.** `v9x_d3d_caps8` (`d3d_core.c:12675-12781`) gives
  `VertexShaderVersion` 0 and `MaxStreams` 1. It leaves
  `MaxVertexShaderConst`, `MaxActiveLights` and `VertexProcessingCaps` at
  0. `D3DDEVCAPS_HWTRANSFORMANDLIGHT` is set only under
  `V9X_D3D_TNL_DEVICE_OFFERED` (`d3d_core.c:376`, `:6531`), which is 0 for
  every engine. The DX9 tail zeroes `VS20Caps` (`d3d_caps9.c:13-41`). No
  per-engine vertex hook exists.
- **Vertex and index buffers.** The execute-buffer callbacks are
  registered but return NOTHANDLED (`ddhal_core.c:2315-2369`), so the
  runtime makes every buffer in system memory. At DDI 8 and above,
  CreateSurfaceEx enters them in the handle table with their memory and
  size (`d3d_core.c:8489-8533`). Draws resolve them through
  `v9x_d3d_ddi8_buffer` (`:9629-9652`).
- **DP2.** DX8 is handled at `d3d_core.c:11281-11429` and DX9 at
  `:11740-11980`. Only stream 0 is kept (SETSTREAMSOURCE, SOURCEUM,
  SOURCE2). Other ops:
  - SETINDICES is kept.
  - CREATEVERTEXSHADER is only logged. SETVERTEXSHADERCONST,
    DELETEVERTEXSHADER, CREATEVERTEXSHADERFUNC, SETVERTEXSHADERCONSTI and
    SETVERTEXSHADERCONSTB are dropped.
  - Declarations are collapsed to an FVF, or to a `V9X_DP2_FVF` layout
    (`d3d_dp2.c:201`, `:1105`).
  - Stream frequency other than 1 is logged and ignored.
- **The shader parser.** `v9x_sm_parse` (`d3d_shader9.c:629`) is pure and
  host-tested. It already accepts vs_1_0, vs_1_1, vs_2_0, vs_2_x and
  vs_3_0 (`:600-627`), with per-opcode vertex version ranges
  (`:199-201`) and constants up to 8192 (`:218-230`). The reference
  interpreter `v9x_sm_run` runs pixel shaders only (`shader9.h`, "vertex
  shaders are not run yet").
- **Fixed-function T&L, engine-neutral.** From the Haswell work:
  - `d3d_tnl.c` (state, key, constants, host-tested);
  - `V9X_R3D_TNL_KEY` and `V9X_R3D_TNL_CONSTANTS` (`r3d_tnl.h:92-166`);
  - the per-context block and the `draw_tnl` / `tnl_available` contract
    (`d3d_internal.h:948-968`). The key is shared with the OpenGL ICD.
  - What is Haswell's own: its kernel generator (`hsw_vs.c`), and the
    batch limits sized to its slots (`d3d_core.c:3612`,
    `r3d_abi.h:439-443`).

### GCN engine

- **Vertex shaders today** are screen-space passthroughs (TL, TL2, wide,
  wide9, and the gfx9 variants: `vi_shader.c:350-440`,
  `si_shader.c:94-288`). Position goes to POS0 unchanged; colours are
  scaled by 1/255. The wide and wide9 shaders export 6 and 11 parameters
  in the order the PS translators read (`d3d_ps9.h:35-55`).
- **Clipper off.** `PA_CL_CLIP_CNTL` is `CLIP_DISABLE |
  DX_CLIP_SPACE_DEF`, and `PA_CL_VTE_CNTL` says the vertices are already in
  window coordinates (`vi_3d.c:75-84`, `:610-646`). No guard band
  register is written. Culling is on the CPU (`PA_SU_SC_MODE_CNTL` 0).
- **Vertex data.** A 2 MiB arena in four fenced quarters (`vi_cp.c:76-81`,
  `:1792-1836`) is filled by a dword-at-a-time CPU copy
  (`d3d_vi.c:1266-1280`). Indexed draws copy the pool and write culled
  16-bit indices (`d3d_vi.c:1504-1615`).
- **Shader code is not resident.** The cached PS programs are copied into
  the arena again for every batch (`d3d_vi.c:1894`, `:2328`). Built-in
  shaders sit in fixed 256-byte slots (`vi_cp.c:68-75`).
- **Encoder.** `vi_shader.c:54-213` (about 160 lines) emits VOP1, VOP2,
  VOPC, VOP3, EXP, FLAT, SMRD, waitcnt and branches. The MUBUF emitters are
  private to `si_shader.c:73-92`.
- **PS translators.** `vi_ps20.c` (3928 lines) has ALU constant-bus
  handling, constant windows loaded by s_load, and PS 3.0 flow control by
  EXEC masks. About 600-800 lines of that would serve a vertex translator,
  but they are tied to the PS generator's struct. `vi_ps11.c` duplicates
  the helpers.
- **Per-chip switches** already exist for MUBUF opcodes (GFX6 0Eh, GFX8/9
  17h), FLAT, SPI registers, descriptor `NUM_RECORDS` units and index type
  (`vi_3d.c:843-949`, `si_shader.c:28-62`). Shader words are GCN 3, and
  are rewritten for SI and CIK.

## The design

### Layering

Following `mtrr.c`'s pattern, the decisions are pure and host-tested, and
the engine applies them:

| Piece | Where | Host-tested |
|---|---|---|
| Streams, declarations, buffer state per context | `d3d_core.c` / new `d3d_vp.c` | yes |
| D3DDECLTYPE to GCN buffer format table | new `vi_fetch.c` | yes (table) |
| VS token program to GCN words | new `vi_vs.c`, from `V9X_SM_PROGRAM` | yes (goldens) |
| Fixed-function key to GCN words | new `vi_vs_ff.c`, from `V9X_R3D_TNL_KEY` | yes (goldens) |
| Vertex shader reference interpreter | `v9x_sm_run` extended | yes |
| Buffers in video memory, fences, renaming | `d3d_vi.c` (placement), `vi_cp.c` (fences) | partly |
| Clip-space draw state | `vi_3d.c` | stream goldens |

### The draw, end to end

1. The runtime creates a vertex or index buffer. The HAL places it in
   the video-memory heap (step 1) and returns a CPU pointer into the
   write-combined window.
2. The application writes vertices straight into it. Lock with DISCARD
   gets a fresh region (renaming); NOOVERWRITE gets the same one with no
   wait.
3. At draw time the HAL builds one V# per stream: base, stride, and
   records from the buffer's size. Each declaration element becomes a
   typed `buffer_load_format` in the vertex shader's head. The CPU never
   reads a vertex.
4. The vertex shader runs from a resident program slot, reads its
   constants from a versioned constant buffer, and exports clip-space
   POS0 plus parameters in the wide9 order.
5. The GPU clips, culls, divides by W and applies the viewport. The
   existing PS translators and fixed-function pixel shaders read their
   inputs unchanged.

Because the exports follow the wide9 order, no pixel-side code changes.
That ties the vertex translator to the PS side's interpolant contract,
which is stated once in a header both include.

### Fixed function is not optional

A device created with D3DCREATE_HARDWARE_VERTEXPROCESSING needs
`D3DDEVCAPS_HWTRANSFORMANDLIGHT`. Its FVF draws without a vertex shader
then arrive untransformed: lit by the driver, in object space. So the cap
cannot be offered for vertex shaders alone. The fixed-function generator
(step 6) ships with the translator (steps 4 and 5) or the cap stays off.
**Unmeasured on Windows 98's DX8/9 runtime; Phase 0 checks it.**

### Nothing declined is dropped

Haswell drops what its engine declines. Here the extended `v9x_sm_run`
(step 4) and `d3d_tnl.c` together give a CPU path for anything the GPU
path does not take: a key the generator lacks, or an instruction the
translator does not encode. Its output is written to the arena in the
wide9 layout and drawn by today's code. It is slow, so it is counted per
draw, and a counter above zero in a benchmark is a finding to fix rather
than an accepted state.

### Per-process state

HAL statics are global across processes (the DDHELP fault in the
[Haswell T&L record](../decisions/2026-10-27-haswell-tnl-step6-d3d-device.md)). Vertex shader, declaration and stream tables live in the
creating process's memory, as the T&L block does. Every path that can run
in another process's call (flushes, ContextDestroy) checks the owner
first.

## Steps

Each step ends with gates passing and a decision record. Measurement HALs
are swapped onto the t630 by WININIT, hash-checked and not committed.

### 0. What the runtime sends when the caps say hardware (measurement only)

A measurement HAL claims `HWTRANSFORMANDLIGHT`, `VertexShaderVersion` 1.1,
256 constants and 16 streams, and logs without drawing anything new.
V9XD9, a new V9XD8 probe and 3DMark03 under the DX9 debug runtime
(V9XODS) answer:

- Does CreateDevice with HARDWARE_VERTEXPROCESSING succeed, and what does
  the debug runtime refuse first? The sm3-swvp run needed four cap fixes
  before the runtime took PS 3.0
  ([record](../decisions/2026-12-06-sm3-swvp-measurement.md)).
- Which DP2 ops arrive: CREATEVERTEXSHADER's declaration and function
  tokens (DX8), CREATEVERTEXSHADERDECL / FUNC (DX9), constant ops, stream
  ops, and whether FVF draws arrive untransformed.
- How buffers are created: through CreateD3DBuffer (execute-buffer
  callbacks) with which caps, at which sizes, and which Lock flags arrive
  (DISCARD, NOOVERWRITE) and how often per frame. Do D3DUSAGE_DYNAMIC and
  SOFTWAREPROCESSING buffers ask differently?
- Does 3DMark03 pick hardware vertex shaders when offered, and 3DMark 2001
  SE its hardware T&L path?

Output: a record listing each, which may change steps 1-3.

### 1. Vertex and index buffers: a bulk copy per draw

Phase 0 found no route for the runtime's buffers into driver memory
([record](../decisions/2026-12-21-gcn-hwvp-phase0-runtime.md)). Michael
chose the bulk copy first (2026-12-21); driver-allocated buffers are a
later replacement, if a route is found.

- Each draw copies, per bound stream, the byte range its vertices can
  reference into the arena, as one copy with no conversion. For
  DRAWPRIMITIVE that is `start` to `start + vertices`. For
  DRAWINDEXEDPRIMITIVE it is `BaseVertex + MinIndex` for `NumVertices`.
  In both, the range is widened to cover each element the declaration
  places in that stream (offset plus size), and clipped to the buffer.
  The indices used are copied the same way.
- The V# for each stream then names the copy: base, the application's
  own stride, and a record count from the copied range. The GPU fetches
  in the application's layout, so the CPU converts nothing.
- A range larger than an arena quarter (512 KiB) is split at primitive
  boundaries, or declined to the CPU path if it cannot be.
- Host test: the per-stream ranges for list, strip and indexed draws,
  with base vertex, negative bases, element extents past the stride, and
  ranges that run past the buffer.
- **Still on the table:** buffers in video memory with DISCARD renaming
  (the first version of this step), if the 9x path for driver-allocated
  buffers is found.

### 2. Streams and declarations as the application gave them

- Sixteen streams per context: handle, offset, stride, and user-memory
  streams (SOURCEUM, DrawPrimitiveUP), which are bulk-copied to the arena.
- Declarations are kept as element lists: stream, offset, type, method,
  usage, index. Today's collapse to an FVF stays for the software path.
- SETINDICES with 16- and 32-bit indices. `MaxVertexIndex` above FFFFh
  only when the 32-bit path runs.
- Stream frequency stays 1 (no instancing claimed).

### 3. Fetch: declaration elements to typed buffer loads

- The MUBUF emitter moves from `si_shader.c` into the shared encoder.
- `vi_fetch.c` gives each D3DDECLTYPE a GCN BUF_DATA_FORMAT, NUM_FORMAT
  and DST_SEL swizzle: FLOAT1-4, D3DCOLOR (BGRA swizzle), UBYTE4,
  UBYTE4N, SHORT2/4, SHORT2N/4N, USHORT2N/4N, UDEC3, DEC3N, FLOAT16_2/4.
  What GCN has no format for is refused in the caps' `DeclTypes`, not
  emulated. **The format table is from the GCN ISA documents and Mesa,
  unmeasured here;** a V9XD9 row per type checks it.
- The vertex shader's head is a `buffer_load_format_xyzw` per element,
  using IDXEN with the vertex index, so indexed draws read the buffers
  directly.

### 4. The vertex shader translator, vs_1_1

- `vi_vs.c` builds GCN words from `V9X_SM_PROGRAM`, using the shared
  encoder. The constant-bus and window helpers are lifted out of
  `vi_ps20.c` so both translators use one copy.
- **Constants** sit in a constant buffer: 96 for vs_1_1 (256 claimed if
  Phase 0 shows 3DMark03 asks), read by `s_buffer_load` into SGPR windows
  as the PS side does. **Relative addressing** (`c[a0.x + n]`) varies per
  vertex, so it reads with `buffer_load_dword` at a VGPR offset.
  Out-of-range indices read 0, as the DX8 specification requires
  (**unmeasured** against the runtime's software path; a V9XD9 row
  checks it).
- **Instructions:** every vs_1_1 op, including the macros (m4x4, m3x3 and
  the others), expp, logp, lit, dst, frc, sge and slt, and mova's rounding
  (DX9 rounds, DX8's vs_1_1 truncates; **unmeasured**).
- **Outputs.** oPos is clip space, to POS0. oD0, oD1, oT0-7 and oFog go to
  parameters in the wide9 order. oPts goes to the point size export once
  points run (step 9).
- **Reference.** `v9x_sm_run` is extended to vertex shaders. Host tests
  compare its results with hand-computed vectors per instruction, and the
  translator's words with goldens. The GPU check is step 8's paired draws.

### 5. Clip-space draw state

- A second state set in `vi_3d.c`, chosen per draw:
  - the clipper on, with `DX_CLIP_SPACE_DEF`;
  - `PA_CL_VTE_CNTL` with viewport scale and offset, and the W divide;
  - `PA_CL_VPORT_*` from VIEWPORTINFO and ZRANGE;
  - the guard band (`PA_CL_GB_*`) sized to the target and the scissor;
  - culling from `D3DRS_CULLMODE` on the GPU, since the CPU no longer
    sees positions;
  - the D3D pixel centre, as today.
- Screen-space draws (XYZRHW, software processing, 2D) keep today's set.
  A draw switches set only when the kind changes.
- User clip planes: none claimed (`MaxUserClipPlanes` 0) until a title
  needs them. GCN has `PA_CL_UCP_*`.

### 6. Fixed function on the GPU

- `vi_vs_ff.c` builds a vertex shader from `V9X_R3D_TNL_KEY` and reads
  `V9X_R3D_TNL_CONSTANTS`, so `d3d_tnl.c`, its tests and its DX7
  semantics are reused. Eight lights, material sources, local viewer,
  vertex fog, and two texture sets at first, as Haswell's key.
- DX8/9 fixed function adds texture transforms and texgen: the caps say
  none until they are built, and the runtime then refuses programs that
  need them. **That the 9x runtime refuses rather than sends them is
  unmeasured.** Vertex blending is not claimed.
- The same generator gives the DX7 T&L device and the OpenGL ICD's T&L
  path (`out->tnl` in describe) on GCN later (step 10), through
  `draw_tnl`.

### 7. Per-draw cost: resident programs, constants by change

- Vertex and pixel programs go into a resident program heap, keyed by
  (program serial, declaration, the state the code depends on). A draw
  names an address. The per-batch copy of PS code ends here as well.
- Constants go in a ring of versioned blocks. A SETVERTEXSHADERCONST
  marks a dirty range. A draw that follows a change writes one new block
  of the whole range in use, and a draw with no change reuses the last
  block's address.
- Fixed-function constants are rebuilt only when a T&L record or render
  state changed, not per batch.
- Budget, checked with V9XPROF on the step 8 run: the HAL's share of
  3DMark03's heaviest window and the per-draw function list. No vertex
  function may appear.

### 8. Correctness, then the offer

- **Paired draws.** New V9XD9 rows draw each scene twice, on a
  HARDWARE_VERTEXPROCESSING device and a SOFTWARE one, and compare pixels.
  The scenes are: each vs_1_1 instruction, relative addressing, each
  declaration type, multiple streams, 32-bit indices, base vertex, the
  fixed-function lights and fog, clipping at every frustum plane, and
  culling.
- **V9XD32** T18 (the DX7 T&L comparison) once step 10 runs.
- **Titles:** 3DMark03 (all four game tests and the vertex shader test)
  and 3DMark 2001 SE (Nature, the vertex shader and point sprite tests)
  with grabbed frames, and one DX8 game chosen in Phase 0.
- **The CPU fallback counter is zero** in every title.
- **The offer.** The caps change from a compile-time switch to a
  per-engine hook (`vertex_processing` in `V9X_D3D_ENGINE_OPS`, appended),
  so offering on GCN does not offer Haswell's device. Decision 1 says what
  turns it on. Once on, it is the default, with no INI key, as for every
  feature on the dev driver.

### 9. vs_2_0, then points

- vs_2_0: 256 constants, integer and boolean constants, static flow
  control (loop, rep, call, if bool), lifted from `vi_ps20.c`'s EXEC-mask
  lowering. Predication and dynamic flow are vs_2_x and later.
- Point sprites and point size from oPts and `D3DRS_POINTSIZE`, through
  `PA_SU_POINT_SIZE`. Today `MaxPointSize` is 1 and points are drawn as
  one-pixel quads.
- vs_3_0 (vertex texture fetch, dynamic flow) is a separate plan.
  `directx9c-shader-model-3.md` premise 4 waits on Far Cry.

### 10. The other GCN chips, and DX7 and OpenGL

- Oland (GFX6): **done 2026-12-24 on the R7 250**, through the SI word
  rewrite, with resident buffers
  ([record](../decisions/2026-12-24-oland-hardware-vertex-processing.md)).
  Mullins (CIK): the rewrite has MUBUF words now; no CIK draw uses them. Cezanne (GFX9): the gfx9 encodings already
  switched in `vi_3d.c` and `vi_shader.c`.
- `draw_tnl` and `tnl_available` on GCN, with step 6's generator. The DX7
  T&L device's offer follows Decision 1's rule. The ICD takes the T&L
  path where its key fits.

## Decisions owed

1. **What turns the device on.** Correctness alone (step 8 all PASS, no
   fallback draws), or correctness plus a vsync-on 3DMark03 run at least
   as high as software processing, measured once, recorded and not
   chased. The Haswell device was held back on speed. Here the profile
   predicts a gain, so the second form is likely to pass, but it is a
   gate on a score.
2. **Constant count for vs_1_1:** 96, the minimum, or 256 at once, if
   Phase 0 shows titles ask for more.
3. **Buffer budget:** a fixed share of the heap for vertex and index
   buffers, or first come with eviction to system memory. Textures
   compete for the same 128 MiB on the Carrizo.
4. **The CPU fallback's reach:** draw anything the GPU path declines (the
   design above), or refuse at CreateVertexShader time, so the program
   falls back to its own software device. That is simpler, but titles
   differ in how they handle the refusal.
5. **Order against the cheaper path.** The in-place fetch of software-
   processed vertices (the profile record's third point) shares steps 2,
   3 and 7 and helps every GCN title today. Build those steps first and
   ship the cheaper path from them while steps 4-6 are built, or hold
   everything until the device is offered.

## Risks

- **The 9x DX8/9 runtime with a hardware vertex device is unmeasured in
  this tree.** Phase 0 exists for that. If it refuses outright, the plan
  reduces to Decision 5's cheaper path.
- **Write-combined CPU writes into buffers in the window are assumed
  fast,** from the Carrizo's write-combining record
  (`2026-11-11-carrizo-catch-up-and-write-combining.md`). A title that
  reads its own vertex buffers back is slow by design, as on any card
  with video-memory buffers.
- **The GPU may become the bound.** Once the CPU work is gone, the
  GX-420GI's GPU at whatever clock the driver runs it
  (`2026-12-13-carrizo-sclk-driver-final.md`; the t630's clock not
  re-read for this plan) may be the limit, and the gain smaller than the
  profile's 40 %.
- **Size.** Steps 1-8 are the largest single piece of Direct3D work in
  the tree since the PS 2.0 translator. Each step stands on its own
  record, so the work can stop at a step without leaving a half-offered
  device.
