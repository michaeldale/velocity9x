# Carrizo: the Oland's DirectX 9 device, for 3DMark03

Date: 2026-12-19. Status: **done 2026-12-20** on branch `carrizo-dx9`
(3DMark03 completes on the t630, 287 3DMarks), cut from
`cezanne-outstanding` at 6d5b0e7a (not yet on main), which carries the
two Cezanne fixes this plan needs. Merge after, or with, that branch;
`ati_hw16.c`'s heap list takes both branches' rows.

## Why

The HP t630 W9QI1ED7 (AMD GX-420GI, Radeon R7E `1002:9874`, the same
board as M-XP7053) got DirectX 9.0c and 3DMark03 3.6.2 on 2026-12-19.
On the released 1.9.0 ati set, desktop 1920x1080x16, 3DMark03 warned in
this order and then exited:

1. no multitexturing with at least 2 textures
2. no cube textures
3. no compressed textures (DXT1, DXT3)
4. no framebuffer alpha
5. no stencil buffer
6. "Your system cannot run any game test of 3DMark03"
7. "Timer hardware not found"

Warnings 1-5 are the Carrizo's device as built, not a fault.
`d3d_vi.c` gives Carrizo and Mullins `v9x_d3d_vi_limits`: one texture
stage, `dxt_textures` 0, no stencil bits, no `dx9_features`, no
`alpha_targets`, no `luminance16`. The Oland gets
`v9x_d3d_vi_oland_limits`, which has all of them, and 3DMark03 completes
there (1093 at 3bd70184, 1104 in the 1.4.0 checks). `carrizo_hw16.c:111`
stamps `V9X_DD_ENGINE_CAP_D3D` only; `oland_engine16.c:112` also stamps
`V9X_DD_ENGINE_CAP_D3D_DDI8`. So the Carrizo publishes a DirectX 7
device, and 3DMark03 finds none of its DirectX 9 requirements.

[ati-gcn-ps11.md](ati-gcn-ps11.md) already says "Carrizo and Mullins
not started" for steps 4-8, and that they get the Oland's code when
their machines are available. The t630 is that machine: local, on
ethernet at 10.0.1.202, no owner to ask.

Warning 7 is separate and not understood (see "The timer").

## What carries over

- **Shader words.** `vi_shader.c` and the PS 1.1 / 2.0 / 3.0
  translators emit GCN 3 words; the Oland rewrites them into SI words
  (`v9x_si_shader_from_vi`). The Carrizo needs no rewrite at all. The
  Cezanne branch fixed `d3d_vi.c` rewriting built pixel shaders into SI
  words on every chip (a946cc4c); the Carrizo needs that fix, so this
  plan starts after it is on main.
- **Vertex shaders that read through a V#.** The Oland's TL2, wide,
  wide9 and indexed paths use MUBUF vertex shaders written in SI words
  only (`si_shader.c`). The Cezanne branch added `_gfx9` versions and
  the `vertex_resource` flag on the draw (8c2890cd). GCN 3 and GFX9
  number `buffer_load_dwordx4` the same (17h); whether the `_gfx9`
  words are GCN 3 words unchanged is to be checked against LLVM's
  `gfx8_asm_mubuf.s` / VI MUBUF tests, not assumed.
- **Tiling.** Carrizo textures and Z are 1D tiled through the
  GB_TILE_MODE table our gpu_init writes, like the Oland's. DXT in 1D
  thin tiles, the stencil plane at `V9X_D3D_VI_STENCIL_OFFSET`, cubes
  with eight face slots (cddce30d) and volumes are the Oland's layouts;
  each has to be shown to sample or write right on GFX8 before it is
  claimed.

## Steps

Each step ends with its gate on the t630 and a record in
`docs/decisions/`. A fix measured here goes to Mullins too (same design);
M-JJN1ZZ runs the same gates when it is reachable.

0. **Baseline record.** Done 2026-12-19 ([record](../decisions/2026-12-19-t630-carrizo-dx9-baseline.md)): V9XD32 PASS, DX9 tests skipped; V9XD9 no device. Write up the 3DMark03 first run above (warnings,
   driver, desktop) and run V9XD32 and V9XD9 on the 1.9.0 set, so every
   later step has a before.
1. **Two stages.** Done 2026-12-19 ([record](../decisions/2026-12-19-carrizo-two-stages-gfx8-num-records.md)): T12 PASS at 32 and 16 bpp; GFX8 counts a strided V#'s NUM_RECORDS in bytes. Give the Carrizo the TL2 VS in GCN 3 words (the
   `_gfx9` program if step "Vertex shaders" shows it is the same),
   `vertex_resource` on GFX8, `texture_stages` 2.
   Gate: V9XD32 T12, T13 two-unit form, at 32 and 16 bpp.
2. **DDI 8 and pixel shaders.** Done 2026-12-19 ([record](../decisions/2026-12-19-carrizo-pixel-shaders-ddi8.md)): V9XD9 PASS at PS 2.0, T19 PASS at 32 and 16 bpp; the decal stage (`color_input`) claimed too. PS 3.0 is claimed once steps 4 and 6 complete the list. Stamp `V9X_DD_ENGINE_CAP_D3D_DDI8` in
   `carrizo_hw16.c`; claim PS 3.0 and the DX9 blend, bias, sampler,
   size and point features in the Carrizo's limits; the wide and wide9
   VS.
   Gate: V9XD32 T19 and V9XD9 (`Result=PASS`, every PS row).
3. **Framebuffer alpha.** Done 2026-12-20 ([record](../decisions/2026-12-20-carrizo-framebuffer-alpha.md)): Alpha9 PASS, 3DMark03's warning 4 gone; no timer error on boot 10. `alpha_targets` 1 (CB_TARGET_MASK bit 3,
   DESTALPHA read). Gate: V9XD9's destination-alpha rows; 3DMark03's
   warning 4 gone.
4. **Stencil.** Done 2026-12-20 ([record](../decisions/2026-12-20-carrizo-d24s8-stencil.md)): T24 PASS at 32 and 16 bpp, Stencil9 PASS; the stencil takes the depth's GB_TILE_MODE5 (1D thin, depth micro-tiling), no code change. D24S8, the plane beside the Z24; on GFX8
   DB_STENCIL_INFO takes a TILE_MODE_INDEX, so check which index the
   Oland's code writes against our table. Gate: V9XD32 T24 at 32 and
   16 bpp.
5. **DXT.** Done 2026-12-20 ([record](../decisions/2026-12-20-carrizo-dxt.md)): T19 Dxt1/3/5 PASS; 3DMark03's DXT warning stays, with DXT textures accepted by CheckDeviceFormat and only DXT cubes and volumes refused, so re-check it after step 6. BC1-3 in 1D thin tiles; a probe first, that the GFX8
   sampler reads the Oland's layout (the Oland's was V9XSICP
   `/ps11:6-8`). Gate: T19's DXT rows; 3DMark 2001 SE's texture tests.
6. **Cubes, volumes, L16.** Done 2026-12-20 ([record](../decisions/2026-12-20-carrizo-cubes-volumes-ps30.md)): V9XD9 PASS at PS 3.0 with every Sm3 row, T19 Cube PASS; 3DMark03 starts with no warnings. The Oland's eight face slots, volume
   placement and `luminance16`. Gate: V9XD9's cube and volume rows;
   V9XD9 Formats9's DXT cube and volume answers, and whether 3DMark03's
   DXT warning goes with them.
7. **Indexed draws.** Done 2026-12-20 ([record](../decisions/2026-12-20-carrizo-indexed-draws.md)): T9 and T13 indexed on `engine-indexed`, PASS; no two-unit indexed row exists and 3DMark 2001 SE is not on the t630. `indexed_two_units` and the indexed pool;
   VGT's INDEX_TYPE packet is GFX8's own, so the Oland's route stands.
   Gate: V9XD32 and V9XD9 unchanged, 3DMark 2001 SE completes.
7b. **Video memory.** Done 2026-12-20 ([record](../decisions/2026-12-20-carrizo-128-mib-heap.md)): 128 MiB mapped, AvailableTextureMem 124 MiB, PoolZ9 PASS, V9XD9 158 PASS. Added 2026-12-20: the Carrizo row maps the
   family's 16 MiB (`VideoMemoryBytes`), so the heap is 16 MiB and
   V9XD9's PoolZ9 (a 1920x1080 X8R8G8B8 + D24S8 device, 3DMark03's
   arrangement) is out of video memory. Read the t630's carve-out, then
   map it as 4ac88433 did for the Cezanne, minding whatever the CP's
   ring window and firmware take. Gate: PoolZ9 PASS,
   `AvailableTextureMem` near the carve-out, V9XD32 unchanged.
8. **3DMark03.** Done 2026-12-20 ([record](../decisions/2026-12-20-carrizo-3dmark03.md)): completes, 287 3DMarks, no warning or fault. All four game tests, the CPU and feature tests, on a
   32 bpp desktop. Record the score; do not compare it.

## The timer

"Timer hardware not found" (`Exception_NoTimerHardware` in
3DMark03.EXE) has shown up before on the R7 250 (boot 425, 1.4.0
checks) and on the 4570 (boots 527-528), each time intermittent and gone
after a reset, cause not found. On the R7 250
`QueryPerformanceFrequency` read 1193180 Hz on the bad boot, so that
call is not the check. On the t630 it came after the five warnings, so it
may be the same intermittent fault or a real one. Before step 8:

- Record QPF with V9XWPRS on each boot of this work, and whether
  3DMark03 reaches its menu.
- If it stays on the t630 across resets, find the check in
  3DMark03.EXE (and the SI3 stand-in, which 3DMark03 loads for system
  information) instead of guessing; file it in `docs/issues/`.

## Machine notes

- W9QI1ED7, agent 0.20.1, 10.0.1.202 (ethernet, NDIS2 wrapper). Restart
  with `reset`, never `reboot`.
- Never run V9XCZ3D or V9XCZCP after a Direct3D program has started the
  HAL's CP: reset first (M-XP7053's lesson).
- DirectX 9.0c installed; 3DMark03 in
  `C:\Program Files\Futuremark\3DMark03` with the SI3 stand-in
  (original kept as SI3ORIG.DLL).

## Risks

- **GCN 3 MUBUF and V# words.** A wrong word hangs the CP. Pin every
  new word to LLVM's GFX8 bytes in `test_vi_3d.c` before the card sees
  it.
- **Stencil and DXT tile indices.** GFX8's tile-mode table is ours, not
  the BIOS's; an index the Oland uses may mean another layout here.
  Probe before claiming.
- **The Carrizo resets on its own** (M-XP7053, 2026-12-13, at raised
  clocks and once with no SMU write). The t630 runs at power-on clocks;
  a reset during a gate is recorded, not retried for a clean run.
