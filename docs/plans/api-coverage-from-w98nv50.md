# OpenGL and Direct3D coverage: what W98NV50 has that we lack, across engines

Date: 2026-12-13. Status: proposed; nothing coded or measured under this
plan. Three decisions owed (end of file). Companion to
[d3d-keep-the-gpu-fed.md](d3d-keep-the-gpu-fed.md), which takes
W98NV50's performance levers; this one takes its features and its
runtime findings.

## Why

W98NV50 (`C:\everything\W98NV50`, MIT, a Win98 driver for the GeForce
GTS 250 only) reports OpenGL 1.4.0 and Direct3D at the DX8.1 level, and
records in `docs/ddi/runtime.md` (1,754 lines) and
`docs/ddi/questions-settled.md` what the Win98 runtime does, measured
with its own test programs and cases ported from Wine's. Read against our
tree at `efb1b644`, most of the gap is not chip work: it is API-level C
that any engine benefits from, runtime behaviour our shared core should
match, and caps that engines we already have could carry.

Where this plan says we lack something, the evidence is a search of our
sources by name on 2026-12-13, not a run. Phase 0 confirms each before
any code.

## Where we stand

| Area | Ours | W98NV50 |
|---|---|---|
| GL version | 1.1.0 (`gl_icd.c`) | 1.4.0, each step a passing test run |
| GL extensions | at most 7: ARB multitexture, cube map, combine, dot3, CVA, packed pixels, SGIS multitexture | 1.2-1.4 core, S3TC, anisotropy, edge clamp, point parameters, generate mipmap, multisample, WGL pixel format |
| GL 1.1 completeness | no handler found for selection/feedback, evaluators, line and polygon stipple, logic op, `glBitmap`; `glDrawPixels` UNSIGNED_BYTE only; accumulation parked ([accumulation-buffers.md](accumulation-buffers.md)) | all of GL 1.1 |
| GL read-backs | CPU reads of video memory (no staging path found in `gl_pixels.c`) | engine copy to system memory, then the CPU reads it |
| Pixel formats | ours | 24/8, 24/0, 16/0, then multisample twins; `WGL_ARB_pixel_format` by Mesa's matching |
| D3D gamma | `C1_GAMMA_RAMP` and ordinal 32 on families with a `load_gamma` hook: ATI only ([record](../decisions/2026-10-14-gamma-ramp-ordinal-32.md)) | its one card |
| D3D ZBIAS | no handling found | polygon offset of n steps of the app's Z format |
| Managed bump textures | bump formats published on Haswell and Gen3; no `DDCAPS_CANBLTSYSMEM` | system-to-video blits offered, copied by the CPU |
| Shader front end | per-chip translators (`d3d_ps11.c`, `nv50_ps11.c`, `vi_ps11.c`, `d3d_ps9.c`) | one front end and IR from D3D tokens, an interpreter, per-chip back ends |

## Phase 0: check our core against the runtime findings (desk + V9XD32)

Each row: read W98NV50's section, read ours, and where they may differ
write a V9XD32 case that shows which. No fix in this phase; each
mismatch found becomes a row of Phase 1 with its case.

| Finding (W98NV50 `docs/ddi/runtime.md`) | What to check here |
|---|---|
| 7: colour keys are read from the runtime's surface local at draw time; two keys set inside one DrawPrimitives2 call both draw with the later one; managed textures keep theirs | when our core samples `ddckCKSrcBlt` |
| 7: ZBIAS is a polygon offset of n steps of the Z format the application asked for (Wine's legacy depth bias) | no ZBIAS handling was found: a case with ZBIAS 0..16 on a coplanar decal |
| 7: pre-transformed vertices under a perspective projection get w fog, not z fog; LINEAR table fog with FOGSTART == FOGEND is a step at FOGEND (Wine `test_table_fog_zw`, `test_fog_special`) | our fog module (`d3d_fog.c`) |
| 7: the runtime translates only part of `TEXTUREMAPBLEND`; W98NV50 maps the rest by Wine's ddraw table | `d3d_state.c`'s mapping against Wine's |
| 7: DX7 SetTexture of a mip level or cube face binds handle 0 | that we draw untextured, not fault |
| 7: DX3 execute buffers reach DrawPrimitives2 with `D3DHALDP2_EXECUTEBUFFER`; tokens the HAL leaves are handed back with `D3DERR_COMMAND_UNPARSED` and an offset | what our DP2 walk does with flag 2 and an unknown token |
| 6: the DX8 runtime never tells the driver of a vertex-buffer Lock | already assumed by the Haswell T&L plan; record the citation there |
| 15a: `ChoosePixelFormat` gives a stencil format to a request without stencil; Quake III scores formats itself | our ICD's format order |
| GL_EXTENSIONS of 1000 to 1023 bytes crashes Deus Ex's and UT's OpenGL renderers | a host test that keeps every string we can return outside that range |

Gate: a decision record listing each row as matches, differs (with the
case) or not applicable; V9XD32 run with the new cases on Haswell and
the netbook.

## Phase 1: Direct3D fixes and cheap caps

- Each Phase 0 mismatch, fixed in the core with its case passing on two
  engines.
- **Managed bump textures.** A V9XD32 case: a managed V8U8 texture drawn
  on Haswell. If it fails as W98NV50 recorded (E_NOTIMPL from
  DirectDraw's emulation), offer system-to-video SRCCOPY blits
  (`DDCAPS_CANBLTSYSMEM`) and copy same-format surfaces with the CPU.
- **Gamma on more families.** The route is measured (ordinal 32,
  `C1_GAMMA_RAMP`); each family needs a `load_gamma` hook that writes its
  DAC or palette LUT, from the chip's databook. Intel GMA and NVIDIA
  first (the most machines), each confirmed by a game's brightness
  slider on its machine, as Thief II was on the Rage XL.

## Phase 2: OpenGL read-backs through system memory

- `glReadPixels`, `glGetTexImage` and `glCopyTexSubImage*` where the
  destination needs CPU conversion: the engine copies the rectangle into
  a system-memory (GTT or AGP or plain) buffer, the CPU reads that.
  W98NV50 measured 256x256 depths 108 ms -> 0.71 ms, a 256x256
  `glGetTexImage` 54 ms -> 0.33 ms.
- Through the render interface, so any engine with a copy to system
  memory takes it and the rest keep the CPU path.
- Gate: a V9XGLP timing scene (read-back of 256x256 colour and depth)
  before and after on Haswell and one ATI engine; the pixel results
  unchanged.

## Phase 3: the rest of OpenGL 1.1 (CPU, any engine)

In the order games need them, each with a V9XGLP scene:

1. `glDrawPixels` and `glBitmap` with every format and type GL 1.1
   allows (bitmap fonts, `wglUseFontBitmaps`'s output).
2. Line and polygon stipple, logic ops: through the engine where it has
   them, else declined to a CPU path the scene measures.
3. Selection and feedback (`glRenderMode`, `glSelectBuffer`,
   `glFeedbackBuffer`, names): CPU transform and clip, no rasterising.
4. Evaluators (`glMap*`, `glEvalCoord*`, `glEvalMesh*`): expand to the
   existing immediate-mode path.

W98NV50's `select.c`, `eval.c`, `drawpix.c` and `fb.c` are API-level
and MIT: read as the reference, written again in C89 to our layering,
attributed in the file header.

## Phase 4: OpenGL extensions the engines already back

Offered per engine through the render interface's description, as cube
maps and combine are today, only where the engine already does the
feature for Direct3D:

| Extension | Engines that sample or do it for Direct3D today |
|---|---|
| `GL_ARB_texture_compression`, `GL_EXT_texture_compression_s3tc` | those with `dxt_textures` set |
| `GL_EXT_texture_edge_clamp` (and 1.2's `CLAMP_TO_EDGE`) | every engine with a clamp mode; read per engine |
| `GL_EXT_texture_filter_anisotropic` | engines that publish D3D anisotropy |
| `GL_EXT_point_parameters` | engines with sized points |
| `GL_SGIS_generate_mipmap` | every engine (CPU box filter at upload) |

Then the version string: "1.2.1" only once every 1.2 feature is built or
listed as an exception, W98NV50's rule; 3D textures, secondary colour,
fog coordinate and depth textures stay with
[opengl-doom3-arb-path.md](opengl-doom3-arb-path.md) and per-engine
plans.

Gate per extension: a V9XGLP scene on each engine that offers it, and a
game that uses it (Quake 2's particles for point parameters, the UT2003
demo for S3TC).

## Phase 5: pixel formats and WGL

- The format order W98NV50 found works with `ChoosePixelFormat` and
  Quake III's own scoring: depth 24 with stencil first where the engine
  has stencil, then 24 without, then 16.
- `WGL_ARB_pixel_format` and `WGL_ARB_extensions_string` answering from
  the same table, by Mesa's matching rules.
- Gate: V9XGLP's format scene; Quake III and one game that calls
  `wglChoosePixelFormatARB`.

## Not in this plan

- A shared shader front end and IR. W98NV50's `shader/frontend`, `ir`
  and `interp` are the worked example of what
  [directx9c-shader-model-3.md](directx9c-shader-model-3.md) calls a
  chip-free shader core with golden tests; that plan takes it up, with
  their ps 1.x details (the [-8, 8] range once ps 1.4 is advertised,
  ps 1.4's two phases, fog and dither after a ps 1.x shader, flat colour
  inputs) as its checklist.
- Tesla specifics for when a card is fitted: cube maps always
  CLAMP_TO_EDGE (a WRAP face pulls in its opposite edge on G92), L6V5U5
  converted to X8L8V8U8, flat shading by flat inputs. Kept as notes for
  the Tesla plans.
- Hardware vertex processing for DX8, FSAA, transparency antialiasing,
  per-feature switches (`no-gated-defaults-dev-driver`).

## Decisions owed

1. **Order.** Phase 0-1 (Direct3D correctness, small) before the OpenGL
   phases, or Phase 2 (read-backs, likely the largest single gain) first?
2. **GL 1.1 completeness.** Build all four groups of Phase 3, or only
   what a named game needs, with the rest logged as stubs as today?
3. **Reuse.** Read W98NV50's MIT code as reference and rewrite (this
   plan's default), or port files with their notice where the C99 to C89
   change is mechanical?
