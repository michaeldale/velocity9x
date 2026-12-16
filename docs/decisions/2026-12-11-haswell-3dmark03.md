# 3DMark03 on Haswell: framebuffer alpha and L16, then 766 3DMarks

Date: 2026-12-11. Machine: the i5-4570 (W9QI5A83, HD 4600 8086:0412,
desktop 1024 × 768 × 16), HAL-only swap at boot 472 over the f8dadb4a
HAL (PS 3.0 claimed). Evidence:
[`../probe/haswell-3dmark03-2026-12-11/`](../probe/haswell-3dmark03-2026-12-11/).

## Why

Michael asked for a 3DMark03 score once PS 3.0 was claimed. On the
f8dadb4a HAL, 3DMark03 3.6.2 (installed for the R7 250 on 2026-12-07)
warned "Hardware does not support framebuffer alpha", then said the
system "cannot run any game test"
(`before-framebuffer-alpha-warning.png`, `before-no-game-test.png`).
That is the same gap Gen3 and GCN had
([`2026-12-07-gen3-framebuffer-alpha.md`](2026-12-07-gen3-framebuffer-alpha.md),
[`2026-12-07-r7-250-3dmark03.md`](2026-12-07-r7-250-3dmark03.md)):
Haswell's limits left `alpha_targets` zero, so no A8R8G8B8 render
target was offered.

## What changed

- **Framebuffer alpha.** Haswell's limits set `alpha_targets`.
  - `v9x_d3d_hsw_target` gains `target_alpha` (the draw's, which the
    core sets for an A8R8G8B8 target on such an engine). That target
    keeps its alpha writes; X8R8G8B8 keeps BLEND_STATE's alpha write
    disable as before.
  - `v9x_d3d_hsw_factor`: DESTALPHA and INVDESTALPHA become DST_ALPHA
    (04h) and INV_DST_ALPHA (14h) on such a target, ONE and ZERO
    elsewhere as before (Vol 2a 3D_Color_Buffer_Blend_Factor).
  - The core already published A8R8G8B8 and wrote the clear's alpha
    behind `alpha_targets`. The Gen4 callers pass 0; its limits do not
    claim alpha.
- **L16.** The limits set `luminance16`. `v9x_d3d_hsw_luminance_format`
  (new) classifies D3DFMT_L16 (81) by D3DFORMAT or FourCC, or as
  DDPF_LUMINANCE with 16 bits, mask FFFFh and no alpha, as L16_UNORM
  (112h, xf86-video-intel's brw_defines.h). On the R7 250, 3DMark03's
  two 128³ L16 volumes were the next stop after alpha. Here L16 went in
  before the run, so whether 3DMark03 would have stopped without it on
  Haswell was not measured.
- The new host checks failed against stubs first (8 failures).
- Ivy Bridge and Sandy Bridge keep neither: their limits end before
  these fields, and no machine of theirs ran this.

## Measured (boot 472)

- **V9XD9 Alpha9** passes with Gen3's and the Oland's values: clear
  40FF0000h, draw 80FFFFFFh, blend 70BF4000h. V9XD9 and V9XD32
  `Result=PASS`.
- **3DMark03** gives no warning. It selects Game Tests 1-4, CPU 2 of 2
  and features 5 of 5 at 1024 × 768 (`tests-selected.png`), and
  completes.

  | Test | Result |
  |---|---|
  | **3DMark Score** | **766** |
  | GT1 Wings of Fury | 21.0 fps |
  | GT2 Battle of Proxycon | 8.2 fps |
  | GT3 Troll's Lair | 4.7 fps |
  | GT4 Mother Nature | 2.3 fps |
  | CPU Score | 269 (23.3 and 5.9 fps) |
  | Fill rate, single texturing | 1176.9 MTexels/s |
  | Fill rate, multi-texturing | 2928.4 MTexels/s |
  | Vertex shader | 1.9 fps |
  | Pixel Shader 2.0 | 5.9 fps |
  | Ragtroll | 3.3 fps |

  These are recorded, not compared.
- **Frames.** Unlike the R7 250 runs, screenshots caught 3DMark03's
  full-screen frames here: on the 4570 the capture is now 32 bpp while
  it runs.
  - GT3 (`gt3-trolls-lair-frame.png`) shows lit stone, the character
    and stencil shadows.
  - GT4 (`gt4-mother-nature-frame.png`) shows the PS 2.0 water, rocks
    and grass.
  - A CPU-test frame (`cpu-test-frame.png`), at 640 × 480.
  - Each looks right by eye. No reference image was compared, and GT1
    and GT2 were not captured.

## Not covered

- Image quality against a reference.
- Whether L16 was needed here: it went in with alpha, untested apart.
- Ivy Bridge and Sandy Bridge.

Gates: build-host.ps1, run-checks.ps1.

## Later: the L16 volumes were empty, 2026-12-16

The shared core copied no bytes of an L16 upload, so both volumes read
black in this run. Fixed, and measured on the HD 4600:
[record](2026-12-16-vm-3dmark03.md).
