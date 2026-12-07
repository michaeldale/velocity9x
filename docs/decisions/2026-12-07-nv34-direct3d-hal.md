# FX 5200: the Direct3D HAL on the Rankine engine, V9XD32 passing

Date: 2026-12-07
Machine: M-28DFMK, boots 34 to 36.
Plan: [docs/plans/nvidia-nv34-3d.md](../plans/nvidia-nv34-3d.md), Phase 4.
Evidence: [`hal/`](../probe/m-28dfmk-nv34-fx5200-2026-12-06/hal/) (boot 34),
[`hal2/`](../probe/m-28dfmk-nv34-fx5200-2026-12-06/hal2/) (boot 35),
[`hal3/`](../probe/m-28dfmk-nv34-fx5200-2026-12-06/hal3/) (boot 36), and
`3d/V9XN343D-p3-zmix.INI`, `-p3-a8r8g8b8.INI`.

## What was built

- **`eng_nv34.c`**:
  - Before the first 3D batch of each channel bring-up, it writes the 3D
    object (0697h), a class-3Dh DMA object and RAMHT slots 8 and 9. It
    then loads nouveau's default PGRAPH context image from instance
    13000h and sends the 2D opening again, which the load replaced: what
    V9XN343D did before its draws.
  - It exports 3D begin, submit and finish.
  - The idle test also requires PGRAPH_INTR to be 0, since a trap holds
    GET at PUT and STATUS at 0.
- **`d3d_nv34_map.c`** (host-tested) and **`d3d_nv34.c`**:
  - Each batch carries the whole state: the builder's init for the
    target, flat or smooth shading, depth, blend and alpha test.
  - A fragment program is built per draw from the keyed fixed-function
    builder. It is written into the second half of the engine's reserve,
    with the engine idle.
  - Vertices go through the fixed-function path at (sx, sy, sz) times w,
    with w (phase 3's w finding).
  - Each texture is placed with level 0 linear and a swizzled copy beside
    it. The CPU rebuilds the copy after an Unlock or a Blt.
  - Z buffers and offscreen targets are placed on 64-byte pitches.
- **Wiring:**
  - CAP_D3D and `hardware-nv34` on the row;
  - `V9X_D3D_SELECT_NV34` (23);
  - r3d engine id 19, with no hardware-texture branch, so OpenGL and
    Glide draws are refused and drawn by the render interface's CPU
    fallback.

## Three runs of V9XD32

V9XD32 sets 1024x768x32 itself and asks for a 16-bit Z buffer, so both of
its runs (from a 16 and from a 32 bpp desktop) drew at 32 bpp.

| Boot | Failures | What failed | Cause |
|---|---:|---|---|
| 34 | 27 | nearly every pixel check | X8R8G8B8 writes FFh in the top byte (phase 3 had seen it); V9XD32 requires 00. Depth draws refused: the map paired Z16 with R5G6B5 only |
| 35 | 3 | T3, T5, T8 (depth) | the builder held the Z16 pitch (1280) to the colour row (2560) and refused the init |
| 36 | 0 | - | - |

The changes between them, all in the builder and the map:

- A 32 bpp target is A8R8G8B8 with alpha masked out of the colour write,
  so the top byte keeps the 00 the clear left. With it, T1 went from 990
  bad pixels to none.
- Flat shading uses the engine's flat shade model, with the first vertex
  provoking.
- Z16 under a 32 bpp target. Mesa never draws this pair. Before relying
  on it, V9XN343D `/p3 /zmix` ran phase 3's depth regions at 32 bpp over
  Z16: they passed. The two texture regions that failed did so the same
  way without `/zmix`, because the probe's model expects the FFh top byte
  that the masked alpha no longer writes; that model is not updated.
- The depth pitch is checked against the depth row (width times the
  depth cell), not the colour row.

Boot 36, V9XD32 at both runs:
- `Failures=0`, `Result=PASS`;
- `RunIdleTimeouts=0`, `RunFifoTimeouts=0`;
- T3, T5 and T8 pass.

Skipped, because their capabilities are not published:
- T21 (no mip caps);
- T12 (one stage);
- T24 (no D24S8);
- T18 (no T&L);
- T19 (no pixel shaders).

V9XGDI `/accel /noinject` at 1024x768x16 after each V9XD32 run passed
(boots 34 to 36, `Poisoned=0`). So the 2D path and the GDI arm still draw
exactly after the 3D context load on the shared channel.

## V9XDDP on the same HAL (boot 36)

Evidence: [`ddp/`](../probe/m-28dfmk-nv34-fx5200-2026-12-06/ddp/). The
installed HAL was boot 36's (562C3A7D…); no restart. At 1024x768x16 and
x32, 83 checks read 1 at each depth. The ones that read 0:

| Group | Why |
|---|---|
| D3DZ*, D3DZP*, Mixed* | the probe's depth branch never ran (HRESULTs are its DDERR_UNSUPPORTED seeds); RV280 (rv280-flips) and Gen3 (tommo33) records read the same |
| D3DMipmapLevelSelect, D3DTrilinearBlend, Chain A-E and Rows, MipLadder, MipTri, MipTriDegraded | no mip filters published |
| ColorKeyHalves | no colour keys |

V9XGDI `/accel /noinject` afterwards: `Result=PASS`, `Poisoned=0`.

## Mip chains (boots 37 and 38)

Evidence: [`mip/`](../probe/m-28dfmk-nv34-fx5200-2026-12-06/mip/) (boot 37),
[`mip2/`](../probe/m-28dfmk-nv34-fx5200-2026-12-06/mip2/) (boot 38). Installed
DRV and HAL hashes matched the local builds both times.

What changed:
- The swizzled copy holds every level, packed at
  `v9x_nv34_3d_level_offset` (phase 3's C2 layout).
- The CPU rebuilds every level, and an Unlock or a Blt into any level
  marks the copy stale.
- A mip min filter samples the chain with TEX_FILTER's GL mip codes and
  MAX_LOD at the last level. A plain min filter samples level 0 alone.
- The four mip filter caps are published.

| Boot | V9XD32 | V9XDDP ones (each depth) | What failed |
|---|---|---:|---|
| 37 | PASS, T21 runs | 93 | ChainLin |
| 38 | PASS | 94 | - |

Boot 37 mapped MIPLINEAR to NEAREST_MIPMAP_LINEAR and LINEARMIPNEAREST to
LINEAR_MIPMAP_NEAREST. The DDK reads D3D's names the other way round:
MIPLINEAR is bilinear within the nearest level. V9XDDP's ChainLin check
and the RV280 map read them the same way. On boot 38, the D3D values 3 to 6
are the GL codes one for one. ChainLin then read the MIPNEAREST sweep's
levels at every rate (F800h, 07E0h, 07E0h, 001Fh, 001Fh). MipTriOk is 1, so
trilinear blends. MipTriDegradedOk is 0 for the same reason: the probe
accepts either result.

The remaining zeros are D3DZ*, Mixed* (the probe's depth branch, as above)
and ColorKeyHalves. V9XGDI afterwards: PASS, `Poisoned=0`.

## Source colour keys (boot 39)

Evidence: [`key/`](../probe/m-28dfmk-nv34-fx5200-2026-12-06/key/). Installed
hashes matched the build (DRV 60279D6A…, HAL C95B759F…).

The engine samples a swizzled copy the HAL builds, so a keyed draw asks
for a keyed copy. Texels whose colour bits equal the key get alpha 0; the
rest keep their alpha, or get alpha 1. An alpha test rejects alpha 0: GREATER
0, or the application's own test when that already rejects 0. Copies of
textures without alpha change format: R5G6B5 becomes A1R5G5B5 (green
loses its low bit) and X8R8G8B8 becomes A8R8G8B8. The sizes stay the same,
so the layout does not change. An unkeyed draw, or a different key, rebuilds
the copy. The application's texels are never touched, unlike the RV280,
which rewrites them in place. A stage taking the vertex's alpha is turned
into MODULATE on a texture without alpha, where it draws the same. On a
texture with alpha it is refused, as is an application alpha test that
passes 0. TRANSPARENCY is not claimed (the RV280's reason).

Results at both depths:
- V9XDDP: 95 checks read 1; ColorKeyOk and ColorKeyHalvesOk are 1
  (565 and 1555 halves: blue kept left, green right). The only zeros left
  are the probe-gated D3DZ*/Mixed* and MipTriDegraded (MipTri passes).
- V9XD32: PASS, and its T20 key row reads red, grey (gone), blue and white.
- V9XGDI afterwards: PASS, `Poisoned=0`.

Not measured: the cost of a rebuild when a game toggles the key on one
texture every frame. Each toggle rebuilds the whole copy over uncached
PCI.

## DXT, DDI 8 and the wrap flag (boots 41 to 44)

Evidence: [`dxt/`](../probe/m-28dfmk-nv34-fx5200-2026-12-06/dxt/) (boot 41),
[`dxt2/`](../probe/m-28dfmk-nv34-fx5200-2026-12-06/dxt2/) (boot 42),
[`dxt3/`](../probe/m-28dfmk-nv34-fx5200-2026-12-06/dxt3/) (boot 43, with a
HAL snapshot), [`dxt4/`](../probe/m-28dfmk-nv34-fx5200-2026-12-06/dxt4/)
(boot 44, with a HAL snapshot).

What was built:
- DXT1, 3 and 5 are placed where the engine samples them: the levels
  packed at `v9x_nv34_3d_level_offset`, each in rows of 4x4 blocks with
  no pitch padding. These are the rows a CPU writes back to back from
  Lock's address. On this engine DXT is linear in blocks (phase 3's C6,
  D3 and D5), so there is no copy and no CPU rebuild. A keyed DXT draw is
  refused. `dxt_textures` puts the three formats in DDI 8's list.
- V9XD32 gains FfDxt1, FfDxt3 and FfDxt5: each DXT texture drawn by
  SELECTARG1 TEXTURE with no shader, its colour judged. A HAL without
  pixel shaders now runs those rows of T19 and skips the rest; before,
  it skipped all of T19.

| Boot | Installed | Result | Cause |
|---|---|---|---|
| 41 | new DRV, old HAL | T19 skipped | the machine was offline for about 15 minutes during staging. The HAL and V9XD32 uploads failed, and an unexplained boot 40 happened (no word from the owner, nothing in the trail). Staging now checks hashes before any restart |
| 42 | new HAL | CheckDeviceFormat DXT: D3DERR_NOTAVAILABLE | the core granted DDI 8 only with T&L or pixel shaders, and Direct3D 8 lists DXT only from DDI 8's format list |
| 43 | DDI 8 granted (core rule plus CAP_D3D_DDI8 on the row) | DXT created and drawn without errors, but every pixel stayed the clear colour | 9 refusals for TEXTURE_ADDRESS, exactly 3 runs x 3 rows: the map tested `wrap_either`, which is the ViRGE's tiling flag (1 by default on a DDI 8 context), not WRAPU/WRAPV |
| 44 | map tests `wrap_u`/`wrap_v`, as the RV280's does | V9XD32 PASS at both depths, FfDxt1/3/5 pass (max channel error 8 at 16 bpp, 1 at 32) | - |

Boot 44 also: V9XDDP 95 at both depths, V9XGDI PASS (`Poisoned=0`).
The snapshot shows 4,432 draws and 2 refusals, both TEXTURE_FORMAT;
boot 43 had the same 2. They are not traced yet.

The core change grants DDI 8 to an engine whose limits say it samples
DXT. It changes only the FX 5200, since every other DXT engine had DDI 8
already. So Direct3D 8 programs on the FX 5200 now run at DDI 8 instead
of DDI 6. The V9XD32 runs cover that path; no game has run on it yet.

Not measured: DXT1's 1-bit alpha (phase 3 and FfDxt1 judge colour only),
and DXT3's and DXT5's alpha through the HAL (judged on the engine in
phase 3's D3 and D5, not through FfDxt).

## 32-bit Z (boot 45)

Evidence: [`z24/`](../probe/m-28dfmk-nv34-fx5200-2026-12-06/z24/). The
installed HAL matched the build (D10113D0…).

The core stored a 32-bit cell's depth in its low 24 bits (Gen3's D24S8,
stencil above). The FX 5200's Z24S8 keeps depth in bits 31..8 with the
stencil in the low byte; phase 3 cleared it to FFFFFF00 for the far
plane. A new appended engine limit, `depth32_shift` (8 here, 0
elsewhere), moves a depth fill or clear value and the published 32-bit
Z mask up by that many bits. The NV34 publishes DDBD_32 with
depth32_bits 24 and no stencil, because stencil ops still do not write.
Its map takes the 4-byte cell under either target. Z24S8 under R5G6B5 is
a pairing Mesa never draws; V9XD32 `/z24` at 16 bpp draws it.

V9XD32 at 1024x768x16 and x32, plain (Z16) and `/z24`:
- all four runs: `Result=PASS`, no failures, no idle timeouts;
- `/z24`: Z pitch A00h (a 4-byte cell); the clear left every cell at
  FFFFFF00; T3, T5 and T8 (depth) pass; T5 reads red, the 32-bit
  expectation.

V9XD32's Z statistics count FFFFFF00 as "other": they only know the
00FFFFFF and FFFFFFFF far forms. The count is informational and fails
nothing. V9XDDP: 95 at both depths. V9XGDI: PASS, `Poisoned=0`.
Snapshot: 7,656 draws, 2 refusals (TEXTURE_FORMAT, the same pair as
boots 43 and 44).

## Two texture stages, clipped by the core (boot 46)

Evidence: [`two/`](../probe/m-28dfmk-nv34-fx5200-2026-12-06/two/). The
installed HAL matched the build (03A20D60…).

The core gave a second stage only to engines that clip for themselves
(clip_in_core 0): a two-unit run skips the list builder, which would
part a vertex from its second pair. Two routes were weighed: the FX 5200
clipping in the engine (a guard-band measurement per chip, the pattern
of every earlier two-stage engine), or the core clipping both pairs.
Michael chose the core. RV280, RS690, Evergreen, R600, Gen4 and the
Voodoo4/5 are core-clipped engines on hardware with two texture units,
and could each use this path without their own guard-band measurement.

It turned out small. `v9x_d3d_draw_two_units` already moved pixel
centres and cut both units' pairs to a viewport rectangle, clipping
twice over the same positions, as `v9x_r3d_clip_triangle_uv1` does. It
now also cuts to the target for an engine with clip_in_core. The NV34
side:
- the builder's vertex has a texture coordinate set 1 slot (attribute
  9, host-tested order);
- vertex batches are 10 triangles, so a 30-word vertex fits the
  1024-word stream;
- the map's two-unit entry maps the render interface's combines to
  the builder's ops (REPLACE, MODULATE, DECALALPHA, ADD; alpha
  FRAGMENT, REPLACE, MODULATE). It refuses GL's BLEND and a colour key
  on either texture;
- the HAL rebuilds both textures' copies and binds unit 1;
- `texture_stages` is 2. Like the Rage 128, the engine now gives DDI 5
  programs DDI 6.

V9XD32 at 1024x768x16 and x32, with Z16 and with `/z24`:
- T12, two stages through a DirectX 6 device, which this engine
  skipped before: `T12Ok=FF`, PASS in all four runs. ADD pixels
  FF4242, 84FF84, 4242FF, FFFFFF; MODULATE pixels 420000, 008400,
  000042, 848484.
- T13 PASS, whole runs PASS.

V9XDDP 95 at both depths. V9XGDI PASS (`Poisoned=0`). Snapshot: 8,476
draws, 2 TEXTURE_FORMAT refusals, as before.

Not shown: a two-stage triangle crossing the target's edge. The new cut
is the arithmetic the viewport cut already ran, but this run does not
show that T12 draws off the target.

## Stencil: method 03B0h (boots 46 and 47)

Evidence: `3d/V9XN343D-p3d-s-base.INI`, `-p3d-s3b0`, `-p3d-sback`,
`-p3d-sall`, `-p3d-sall3` (boot 46, no driver change), and
[`stencil/`](../probe/m-28dfmk-nv34-fx5200-2026-12-06/stencil/) (boot 47,
HAL 2E047598…, hash matching).

Phase 3 left stencil ops not writing, with the encoding, ref, op
values, write mask, method grouping and kernel PGRAPH values ruled out.
Mesa's nv30 sources (the clone named in the plan) were read against
what the builder sends. The depth/stencil state, clear, fragment-program
control and framebuffer setup all matched. One write did not:
`nv30_screen.c` sends method 03B0h = 00100000h on pre-NV40 classes.
03B0h has no NV30 name (MIPMAP_ROUNDING on NV40). V9XN343D gained three
switches for the S region, one hypothesis each:

| Run | What it adds | S2 / S3 stencil cells wrong | Result |
|---|---|---:|---|
| base | - | 32 / 32 | FAIL |
| `/s3b0` | 03B0h = 00100000h | 0 / 0 | PASS |
| `/sback` | the state mirrored into the back face (0348h) | 32 / 32 | FAIL |
| `/sall` | REPLACE in fail, zfail and zpass | 32 / 32 | FAIL |
| all three | | 0 / 0 | PASS |

03B0h alone is what makes stencil ops write; back-face state and op
order are ruled out. The builder's init now sends it. On boot 47 a
plain `/p3d`, with no switch, passes S, S2 and S3.

The core's stencil fills had Gen3's cell built in: depth low (00FFFFFFh)
and stencil the top byte. On the FX 5200 depth is high (FFFFFF00h) and
stencil the low byte. `v9x_d3d_state_zs_layout` (host-tested) gives
both layouts from `depth32_shift`. The DDBLT_DEPTHFILL masked fill, the
render interface's stencil clear and the published D24S8 Z format's
stencil mask use it; Gen3's values are unchanged. The tiled NV50 path is
left as it was.

The NV34 map takes Direct3D's stencil state, front faces only (DX6-8
stencil is one-sided):
- all eight ops: INCRSAT and DECRSAT are GL's INCR and DECR, INCR and
  DECR its wrapping pair;
- the Z24S8 cell is bound even with the depth test off;
- a Z16 cell is refused.

`stencil_bits` is 8, so D24S8 and the stencil caps are published.

Boot 47, V9XD32 at 1024x768x16 and x32, with Z16 and `/z24`:
- T24 (D24S8 stencil, skipped before) PASS in all four runs, A to D.
  `T24CellA=FFFFFF01` (far depth above stencil 1) and
  `T24CellB=7FFFFF02` read back in the card's layout.
- T12 PASS; whole runs PASS, no idle timeouts.

V9XDDP 95 at both depths. V9XGDI PASS (`Poisoned=0`). Snapshot: 8,512
draws, 2 TEXTURE_FORMAT refusals (unchanged).

Not measured: stencil through a game (shadow volumes); back-face (two-
sided) stencil, which DDI 9 can ask for and this does not state.

## First game: Half-Life, and where its time goes (boot 47)

Evidence: [`hl1/`](../probe/m-28dfmk-nv34-fx5200-2026-12-06/hl1/). Same
boot and HAL as the stencil run (2E047598…).

Half-Life 1.1.1.0 (the owner's install, C:\Games\Half-Life), Direct3D
(EngineType 3 for the run, put back to the owner's 2, OpenGL, after),
1024x768x16, `mwd5` timedemo (tests/benchmarks/hl1), started from the
menu's Console as the recipe says:

| Run | Frames | Seconds | fps |
|---|---:|---:|---:|
| 1 (cold) | 394 | 49.544 | 7.953 |
| 2 | 393 | 48.367 | 8.125 |
| 3 | 393 | 41.309 | **9.514** |
| profiled (cold) | 394 | 47.274 | 8.334 |

It drew: the HAL snapshot after run 1 shows 76,019 draws and 2,445,419
triangles on this boot, with the same 2 refusals as before. The console
over the game's background was right on screen. It is slow.

V9XPROF over the profiled run (86,702 samples) puts 70.8 % in
V9XHAL.DLL. The report's names are the previous public symbol for
statics. Bucketed against `wdis` listings of the same build's objects:
- 34.6 % in eng_nv34's `v9x_nv34_emit_words`: the CPU writing the push
  buffer, which is in video memory and written uncached (no
  write-combining on this machine: it froze it,
  `2026-12-06-nv34-no-shadow-freezes.md`). A textured, fogged vertex is
  five 4F attributes, 25 words.
- 12.8 % in `v9x_nv34_read32`: register reads, chiefly the idle polls,
  since every batch waits for the engine to be idle before writing (the
  shared-channel rule with GDI's 16-bit arm).
- 11.1 % in d3d_nv34.c's own code (attributed to map_draw2), 3.7 % in
  the builder, the core's clip and DrawPrimitives2 path a few percent.

So the engine is not the limit: half the frame is the CPU feeding it
over uncached PCI and waiting on it. Three ways in, cheapest first:
1. Fewer words a vertex: colour and specular as one packed word each,
   texture coordinates as 2F. That is about half the writes; the packed
   and 2F attribute methods need a probe first.
2. The push buffer in system memory, fetched by the engine over PCI
   (already on the owed list): CPU writes become cached.
3. No idle wait per batch: write while the engine runs, tracking GET.
   That changes the shared-channel protocol with the 16-bit GDI arm.

No 3DMark is installed on M-28DFMK.

## Not done

- PS 1.x; two-sided stencil.
- OpenGL and Glide through the engine (explicit draws are refused).
- SIFM: a texture's copy is rebuilt by the CPU reading video memory over
  uncached PCI. That costs tens of milliseconds per texture; not timed.
- Games, and 3DMark 2000.
