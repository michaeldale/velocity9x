# FX 5200 (NV34): Direct3D, then OpenGL and Glide, on the Rankine 3D engine

Date: 2026-12-06

Status: Phases 0-2 done (2026-12-06, M-28DFMK boot 23, no restart). The
setup trapped until nouveau's default PGRAPH context image was loaded
and the 3D DMA slots got a class-3Dh DMA object; then the setup ran
clean and the first triangles (a red rectangle) were pixel-exact at 32
and 16 bpp, with the 2D engine still exact after
([record](../decisions/2026-12-06-nv34-3d-setup-traps.md)). The kernel's
PGRAPH register values were not needed. Phase 3 under way: the
fragment-program encoder (host test rebuilds EXA's words), Gouraud, the
divide by w on the fixed-function path, Z16/Z24S8 depth test and clear,
and RECT textures (replace, modulate) are exact at 32 and 16 bpp, after
a swizzle-word byte swap was found
([record](../decisions/2026-12-06-nv34-3d-phase3.md)). Then the keyed
program builder (one D3D stage, specular, table fog), blending, alpha
test, specular and fog, exact within 2 a channel; the fog factor goes in
texture coordinate set 7 (the specular alpha reads 1.0 on this path) and
MODULATE2X doubles by an add (the 2X scale code did nothing). Then
swizzled textures with REPEAT, mipmaps, R5G6B5, A1R5G5B5, A4R4G4B4 and
DXT1, all exact (boot 27). Then DXT3, DXT5 and a second texture stage,
exact (boot 33). Stencil: the clear and the test work, but no stencil
op writes, unexplained after five runs. That is all that is left in
Phase 3; the swizzle stays on the CPU for now. Phase 4's first cut runs:
the Direct3D HAL (d3d_nv34.c) passes V9XD32 at 32 bpp over Z16, with no
failures, on boot 36 ([record](../decisions/2026-12-07-nv34-direct3d-hal.md)).
Mip chains followed on boot 38 and colour keys on boot 39. Every V9XDDP 3D
check that runs passes (the depth and mixed checks do not run on any engine).
DXT1/3/5 at DDI 8 followed on boot 44, the engine now granted DDI 8 for it.
32-bit Z (Z24S8, no stencil) followed on boot 45.
Two texture stages followed on boot 46, clipped by the core.
Stencil followed on boot 47: method 03B0h, which Mesa sends at init, is
what makes stencil ops write.
Left in Phase 4: games. Michael accepted
the four decisions below on 2026-12-06 (programs, SIFM, no software
Direct3D meanwhile, a 1 MiB reserve). He asked for it on 2026-12-06
after the 2D work in [nvidia-nv34.md](nvidia-nv34.md) finished: GDI and
DirectDraw fill and copy on the engine at 8, 16 and 32 bpp, flips
through PCRTC, on M-28DFMK (remote help, GitHub 45).

Every register fact below is what nouveau does (Mesa, the X driver, the
kernel), not a datasheet; NVIDIA published none for this engine. A fact
becomes ours when a probe on the card records it.

## What there is today

- **The card** (M-28DFMK): PCI GeForce FX 5200, chipset 34h rev B1,
  128 MiB, no AGP, so no GART. A SiS 630 board on which write-combining
  froze the machine; the driver maps video memory uncached
  ([2026-12-06-nv34-no-shadow-freezes.md](../decisions/2026-12-06-nv34-no-shadow-freezes.md)).
- **The channel**: one PFIFO DMA channel set up the xf86-video-nv NV30
  way, push buffer at 7EF0000h (64 KiB), objects in PRAMIN at instance
  12000h, shared by the HAL and the 16-bit GDI arm through PFIFO's PUT
  (`eng_nv34.c`, `gdi_nv34.c`, `nv34_2d.c`). The 2D objects are bound
  with 8 binds after 8 skip dwords.
- **The 3D contract on our side**: one render interface
  (`V9X_R3D_INTERFACE`, `include\velocity9x\r3d_abi.h`) exported by
  V9XHAL.DLL, which Direct3D, the OpenGL ICD, both Glide DLLs and 3DCIF
  all draw through. Behind it each engine fills a `V9X_D3D_ENGINE_OPS`
  table (`src\display32\d3d\d3d_internal.h`). So one NV34 back end
  brings all four APIs. The GT218's (`d3d_nv50.c`, `nv50_d3d.c`,
  `nv50_shader.c`) is the model: NVIDIA push buffer, a small set of
  generated fixed-function programs.

## What the engine is (from the sources)

- **Class 0697h (NV34_3D).** Not 0362h, which the 2D plan named: 0362h
  is NV30's surf2d. NV30 is 0397h, NV31/35/36 0497h. The object is
  16 bytes in PRAMIN (class, then three zero words), bound like the 2D
  objects.
- **DMA objects**: a 13-word burst at 180h (notifier, texture A/B,
  colour, zeta, vertex buffer A/B, fence, query, null slots). On PCI
  every memory slot points at the VRAM object; the fence object needs a
  4 KiB-aligned base, and the query slot must not be the null object.
- **No fixed-function pixel pipeline.** Fragment programs only (or NV20
  register combiners, which the X driver uses for its blends; Mesa turns
  them off). The class does have fixed-function transform and lighting,
  but D3D's pre-transformed vertices go through Mesa's software-T&L
  route: a pass-through vertex program, viewport scale 1 and translate
  0.
- **Fragment programs** are 4-word instructions in video memory, pointed
  at by FP_ACTIVE_PROGRAM (8E4h). Constants are inline, four words after
  the instruction that reads them, so a changed constant (fog colour,
  TFACTOR) means patching the program and re-sending FP_ACTIVE_PROGRAM.
  One input register per instruction. LRP is native, and the result
  scale bits give MODULATE2X/4X. 32 constants, 32 temps, 8 texture
  units in the method array.
- **Vertices**: three routes. Immediate attributes (the X driver),
  inline arrays through VERTEX_DATA (1818h) in the push buffer, or
  vertex buffers in memory with VB_VERTEX_BATCH. Inline arrays need no
  memory beyond the push buffer and are where to start.
- **Textures**: 8 units, 8 words each at 1A00h. Normal formats are
  swizzled, power of two, normalized coordinates; linear data needs the
  `_RECT` formats with unnormalized coordinates and no wrap. DXT1/3/5,
  A8R8G8B8, X8R8G8B8 (by swizzle word), R5G6B5, A1R5G5B5, A4R4G4B4, L8,
  A8L8, INDEX8 (palette; nouveau never used it). Max 4096. Swizzling can
  be done by the engine (SIFM 0389h into SWZSURF 039Eh).
- **Render target and Z**: RT_FORMAT packs colour (R5G6B5, X8R8G8B8,
  A8R8G8B8), zeta (Z16, Z24S8) and layout (linear or swizzled). Mesa
  drops Z when the colour and depth sizes differ, so the likely pairs
  are R5G6B5 + Z16 and X8R8G8B8 + Z24S8. Clear is CLEAR_DEPTH_VALUE,
  CLEAR_COLOR_VALUE, CLEAR_BUFFERS; Mesa sends it twice on NV3x
  ("fixes clears sometimes not clearing").
- **Fog**: FOG_* methods exist, but Mesa never uses them and does fog in
  the program. Our core already computes table fog into the specular
  alpha (`d3d_fog.h`), so fog is an LRP in the program.

## The PGRAPH init question

The 2D bring-up copied xf86-video-nv's NVLoadStateExt. The kernel's
`nv30_gr_init` writes different values for three registers (400890h,
400B80h, 400B88h), a dozen more that xf86-video-nv leaves alone, and,
for chipset 34h only, four RDI writes (EA0000h/EA0004h/EA0008h,
E00004h) in place of xf86-video-nv's PFB copy. The 2D engine works
without them. Whether 3D does is the first thing Phase 1 answers. The
kernel also builds a 46DCh-byte context image of defaults; with one
channel that never switches, the hardware may never load it, so the
explicit setup methods must cover what it holds. Unknown.

Answered on boot 23: the register values were not needed, the context
image was. Loaded by hand (CTX_POINTER, CTX_XFER), it cleared every
trap. The HAL's bring-up loads it, then sends the 2D opening, which the
load replaces. That changes the 2D path the owner uses every day, so it
goes through V9XBLTX and V9XGDI again before it ships.

## Phases

0. **Sources.** Done: clones listed below.
1. **Bind and set up, no draw.** A new `/3d` mode of V9XN34WR (the
   write probe): bind 0697h and the DMA objects on a scratch channel,
   send Mesa's minimal init and the X driver's state, then read
   PGRAPH's interrupt, trap address and trap data registers (as
   nouveau's `nv10_gr_intr` reads them) and PFIFO's GET. Pass: no trap,
   GET reaches PUT. If it traps, retry with the kernel's PGRAPH values,
   one group at a time, and record which one mattered. This is the step
   most likely to hang the machine.
2. **The first triangle.** A pass-through vertex program, a
   constant-colour fragment program, two triangles through VERTEX_DATA
   into a linear scratch target. Check every byte at 32 and 16 bpp, and
   that nothing outside the rectangle changed. Then Gouraud. This also
   answers whether the hardware divides by w on the pass-through path
   (send a triangle with rhw not 1).
3. **Encoder, builder, and the pixel features.** Host-tested:
   `nv34_fp.c` (the 4-word encoder, rebuilding the X driver's programs
   word for word as its test), and a fixed-function builder keyed like
   vi's `v9x_vi_shader_d3d_ps_built` (stage ops for two units,
   specular, fog, alpha test, colour key). On the card: one swizzled
   texture (CPU-swizzled, then SIFM), RECT texture, Z16 with R5G6B5 and
   Z24S8 with X8R8G8B8 (and what happens with the mismatched pairs),
   blend, alpha test, fog, specular, clear.
4. **The HAL.** `d3d_nv34.c` and its map behind `V9X_D3D_ENGINE_OPS`;
   CAP_D3D and a `hardware-*` word on the nv34 row; a `d3d_select.c`
   value; r3d engine id 19 in `r3d_abi.h`. Program memory and constant
   patching from a reserve beside the push buffer. Then V9XD32 at 32
   and 16 bpp (`Failures=0`), V9XDDP's 3D checks.
5. **OpenGL and Glide** on the same back end: V9XGLP, V9XGLIDP,
   V9XR3DP; the nvidia package already carries the Glide DLLs.
6. **Games, with the owner.** Half-Life (D3D and OpenGL; the owner has
   it), 3DMark 2000 to its score, then whatever the owner plays. Scores
   recorded, not chased.

Each live phase is announced on GitHub 45 first, as the 2D work was.

## Later: shadow buffers (Splinter Cell)

Asked for on GitHub 45 (Stupend0usMan, 2026-12-07); not answered there
yet, by Michael's choice, until this work starts. Splinter Cell's best
shadows need what NVIDIA's GeForce 3/4/FX drivers did in Direct3D 8: a
D24S8 or D16 surface bound as a texture is sampled as a depth comparison
(0 or 1, filtered between neighbours: "shadow buffers"), not as colour.
What the sources say, none of it measured here:

- **The hardware has it.** NV30's texture formats include Z16 and Z24,
  and TEX_WRAP carries an R-compare function (Mesa `nv30_texture.c`
  `compare_mode`, `NV30_3D_TEX_WRAP_RCOMP_*`; `nv30_fragtex.c`). The
  texture coordinate's r is compared with the stored depth.
- **What the game expects** (dxvk, which emulates it): the reference
  depth is in integer depth units, not 0..1 (dxvk's `d3d8.scaleDref` 24
  for `splintercell.exe`). It also expects the coordinates divided by q
  on stages 0 and 1 while a depth texture is on stage 0, without ever
  setting D3DTTFF_PROJECTED. dxvk PR 4660 (merged 2025-02-17) forces the
  divide, and its author found no signal from the game and supposes a
  driver hack. On NV2x/NV3x the fixed-function fetch probably divided by
  q anyway. That is a guess, and the card would settle it.
- **What it needs from us:**
  - our Direct3D 8 format list offering D24S8 and D16 with
    D3DFORMAT_OP_TEXTURE (d3d_caps8.c offers depth formats only as
    depth buffers today);
  - a depth surface usable as both a depth buffer and a texture;
  - the R-compare set from the sampler;
  - the q divide on those stages.

  It belongs after Phase 4 (the HAL), with the game as the test.

## Decisions (accepted by Michael, 2026-12-06)

1. **Combiners or programs.** Fragment programs for everything (Mesa's
   way, one path, PS 1.x later), or programs for texture fetch and NV20
   register combiners for the arithmetic (the X driver's way, closer to
   D3D's stage model, undocumented interplay). Recommended: programs.
2. **Texture layout.** Swizzled textures need swizzling, by the CPU
   (uncached PCI writes on this board, no write-combining) or by SIFM
   from a linear staging copy in video memory. RECT textures skip that
   but cannot wrap and need their coordinates scaled to texels.
   Recommended: SIFM, with RECT only where an app asks for no wrap.
3. **Software Direct3D meanwhile.** The `vbe` package offered software
   Direct3D on this machine; the nvidia row does not. Restore it for the
   NV34 row until Phase 4, or leave the gap (open since the 2D plan).
4. **Reserve size.** Programs, constants and a staging area need video
   memory beside the 64 KiB push buffer. Proposed: 1 MiB, taken from the
   125.7 MiB DirectDraw heap.

## Risks

- A 3D fault may hang the SiS 630 machine; only the owner can
  power-cycle it. Phase 1 runs from a probe, not the driver, so a
  normal restart recovers it.
- Shared-channel state: the 16-bit GDI arm emits 2D methods on the same
  channel. 3D binds use their own subchannel, but any 3D state the 2D
  objects disturb (surface, clip) must be re-sent by the HAL after the
  GDI arm has drawn.
- No timing data for uncached uploads; texture-heavy games may be slow
  for that alone.

## Sources

Clones under the worktree's `build\external\nv34\` (depth 1):

- Mesa aef7195d, `src/gallium/drivers/nouveau/nv30/` (`nv30_screen.c`
  init, `nv30_draw.c` pass-through vertex program, `nvfx_fragprog.c`
  and `nvfx_shader.h` encoding, `nv30_fragtex.c`, `nv30_format.c`,
  `nv30_clear.c`, `nv30_state_validate.c`, `nv30-40_3d.xml.h`).
- xf86-video-nouveau 4ee596fb, `src/nv30_exa.c` (3D object init, the
  composite programs, immediate-mode vertices).
- Linux d14d00a5, `nvkm/engine/gr/nv30.c` and `nv34.c` (PGRAPH init and
  context image).
- envytools f102b823 (rnndb).
- xf86-video-nv 8234bcee (the 2D path already in use).
