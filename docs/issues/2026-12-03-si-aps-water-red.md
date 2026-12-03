# FirePro W9000 (Tahiti): 3DMark 2001 SE Advanced Pixel Shader draws much of the water red

Date: 2026-12-03. Status: **fixed in the core for every engine (branch
`viewport-clip`), measured on the R7 250 only: draws were not clipped
to the Direct3D viewport. The test renders refraction and reflection
side by side in one 1024x512 target through two viewports, and the
refraction pass's triangles spilled into the reflection half.**
Reported on [GitHub issue 15](https://github.com/michaeldale/velocity9x/issues/15)
by lss4 (FirePro W9000, `1002:6780`, ati 1.2.0, 1920x1080, 32-bit
desktop as far as known), with two phone photos of the test running.

## Seen

In both photos the pier posts, the boat and the trees are reflected in
the water in plausible colours, and some patches of water reflect the
sky in light blue. The rest of the water surface, most of it, is a
dark brick red with soft, mottled shading, rippled like the rest. The
boundary between red and sky-blue regions is jagged and follows the
ripples.

## What the test draws (3DMark's own shader text)

3DMark 2001 SE assembles its shaders from text in `data.ras`
(2026-10-29 record, `2026-10-29-haswell-ddi8-step3-what-nature-asks.md`).
Read again from the netbook's copy on 2026-12-03 (not committed). Under
a ps 1.1 claim, which is what the SI rows make, the water is two
programs, both described by their comments as reading a ripple texture
at stage 0 and a "screenspace texture" (a render-target texture 3DMark
draws each frame) at stage 1 through `texbem`:

- `water.psh` (ps 1.0): the screen-space texel times a constant colour.
- `water_reflection_alpha.psh` (ps 1.1): the screen-space texel times
  the constant into rgb, and a Fresnel texture (stage 2) times a
  lightmap (stage 3) into alpha, co-issued.

The 1.4 water (`bem`, `phase`, `lrp`) is not chosen on a 1.1 part. The
riverbed under the water uses `underwaterpaint.psh` (ps 1.0: one texture
and a `texkill` against a clip-plane coordinate). The test also clears
all four stages and draws a pass that samples an empty stage 0, which
this driver reads as (0, 0, 0, 1) by convention
(`2026-10-30-haswell-ps11-step6-nature.md`).

Which render target each program's stage 1 holds (refraction or
reflection) is not named in the text; the reading below is an
inference. The reflections that look right would be the second
program's rgb, and the red what the first program leaves where the second
one's alpha (Fresnel times lightmap) is low or its pass is missing:
the screen-space refraction texture times the constant. The texture
lookups through `texbem` read only the ripple map's U and V, so the
V8U8 blue and alpha defaults (this driver returns 0 and 1; Direct3D 9's
documentation gives 1 for an undefined channel other than A8's colour)
do not enter these programs.

## Candidates, none tested

1. **The Fresnel or lightmap stage reads wrong**, so the second pass's
   alpha is near 0 over most of the water: a format the SI map does not
   place (only 8888, 565, 1555, 4444, BC and the signed formats are;
   an A8 or L8 Fresnel ramp would be refused, which drops the draw
   rather than tinting it), or a ramp whose alpha the T# swizzle does
   not deliver.
2. **The refraction render target's contents**: what the riverbed pass
   wrote there, in which channel order. The shader path writes XRGB8888
   targets with SWAP_ALT and the fixed-function path with the standard
   swap, each consistent with how the T# reads it back; a target format
   other than RGB565 or XRGB8888 is not drawn at all (`d3d_vi_map.c`).
3. **The constant** `c0` as the table carries it.

The red's hue would fit a blue-green colour with red and blue swapped
(candidate 2 or 3), or an untinted riverbed seen through a missing
reflection (candidate 1). The photos cannot separate them.

## Not known

- Whether the Oland draws the same. Advanced Pixel Shader has never been
  looked at on any GCN card here: the Oland's Nature lake was judged
  only by eye, without a reference frame
  (`2026-11-17-oland-nature.md`). Only the SI rows have `draw_shader`,
  so the Carrizo and Mullins cannot run this test.
- Whether 1920x1080 matters. lss4's other runs were not at another size.

## Reproduced on the R7 250 (2026-12-03)

The Oland XT 6610 (Dell board, 2 GiB) fitted in W9QI5A83 (i5-4570) in
place of the HD 5450. Windows matched it to the ati INF by itself;
boot 322 runs main's ati set built from `e7eaab0e` (V9XHAL SHA-256
0A3C6D3D..., `PatWrite=ok pages=00008000`). Desktop set to 1024x768x32
with `V9XMSW /set`. V9XD32 passes (T19 PASS, T24 skipped for D24S8).

3DMark 2001 SE Pro, 1024x768, 32-bit colour, compressed textures,
software T&L, Advanced Pixel Shader alone, `V9XTRACE -grab:60x10`:
the run completes; 95 flips; the grabbed frame shows the same picture
as lss4's photos: posts and boat reflected, a light-blue sky
reflection in patches, the rest of the water dark brown-red. Sampled
from the grab: brown water (39, 25, 16), (34, 22, 13); the reflecting
patch (56, 83, 112); the sky (103, 128, 165). Frames are 3DMark's art
and are not committed.

`V9XPS.LOG` for the run: 0 shader draws dropped, 936,484 shader
triangles (`ps-summary ... 000E4A24`), no `ps-refused-draw` line. The
water's `c0` arrives as (0.804, 0.894, 0.945, 1.0): a pale blue-white,
so the constant is not what makes it red (candidate 3 is unlikely).
Textures created: DXT1/3/5, Q8W8V8U8 and L6V5U5 (FourCC 3Fh and a
BUMPDUDV|BUMPLUMINANCE 16-bit format) among the logged ones.

A later grab (boot 323, below) shows fish and the riverbed through the
brown water, so the brown is the underwater (refraction) view, and the
reflection is drawn only where the light-blue patches are.

### Killed: render-target alpha masked

The SI map has no ARGB8888 target format: a 32-bit target is
XRGB8888 and its alpha writes are off (`d3d_vi_map.c`, mask 7h). If the
reflection pass stored its Fresnel term in a render-target texture's
alpha, that would lose it. A HAL with the mask at Fh (boot 323, branch
`si-rt-alpha-probe`, measurement only, not merged) drew the same brown
water. Main's HAL was put back at boot 324 and hash-checked.

## The cause: no clip to the viewport (boots 325-328)

Probe HAL builds on branch `si-aps-log` (measurement only, pushed):

- **Draw-state log (boot 325).** The four APS programs, by their
  tokens: serial 3 `paint` (tex, mov), serial 4 `underwaterpaint`
  (tex, texkill t1, mov), serial 1 `water` (texbem; drawn unblended)
  and serial 2 `water_reflection_alpha` (texbem; SRCALPHA/INVSRCALPHA).
  Stage 1 of both water programs is the same 1024x512 XRGB8888 render
  target; the Fresnel texture is a 256x4 DXT5 with nine levels, the
  lightmap a 2048x2048 DXT5.
- **Forcing the reflection pass opaque (boot 325)** hid the fish but
  left the water brown: the brown is in the render target, not in the
  blend.
- **Six user clip planes claimed (boot 326):** no change.
- **Texture coordinates (boot 327):** the first vertices of the two
  water programs read stage 1 at u 0.462 and 0.962, the same v: the
  target holds two 512x512 views side by side, refraction on the left
  and reflection on the right, each drawn under its own viewport.
- **Scissor to the viewport (boot 328):** the core keeps the last
  VIEWPORTINFO and the SI map scissors every Direct3D draw to it. The
  water draws blue, reflecting the sky and trees, with the fish visible
  beneath. Main's HAL restored at boot 329, hash-checked.

So the refraction pass's triangles, which extend past its viewport,
were drawn over the reflection half; the light-blue patches were where
none did. Candidates 1-3 above are all wrong.

## Why every engine is affected

`d3d_core.c` passes VIEWPORTINFO only to the T&L device, on the stated
assumption that "the runtime clips to the viewport for pre-transformed
vertices". It does not when a guard band is claimed, and this driver
claims one on every engine: with `clip_in_core` the core clips each
triangle to the whole target (`list.width` and `list.height` are the
context's), and without it (vi, hsw, i9xx, nv50, r128) the engine's
scissor is the whole target. A viewport smaller than the target is
honoured nowhere.

## The fix (2026-12-03)

The core, not the engines: a viewport smaller than the target is cut
in `d3d_core.c` for every engine alike, so no engine needs a scissor
path and none changed.

- `r3d_clip.c` clips to a rectangle (`V9X_R3D_RECT`):
  `v9x_r3d_clip_triangle_rect`, `v9x_r3d_clip_wide_rect`,
  `v9x_r3d_triangle_on_rect`; the width/height forms call them with the
  target. `V9X_R3D_LIST.clip_rect`, when set, cuts every triangle to
  it whatever `clip_in_core` says. Host tests (a triangle across the
  left edge of a right-half viewport, cut and on-rect; a list on a
  guard-band engine cut with one and passed whole without) were written
  first and failed to build against the missing type.
- The DP2 walker's dx7 sink is now set for every context; it records
  VIEWPORTINFO (the last entry), drawing what was gathered under the old
  one first, and refuses the other DirectX 7 records outside DDI 7 as an
  absent sink did. A new target resets the viewport to the whole target.
- `v9x_d3d_viewport_rect` gives the rectangle, clamped to the target,
  or none when it covers the target, which leaves every path as it was.
  The one-unit list builder sets `clip_rect` from it; the two-unit path
  cuts each triangle with its second unit's pairs and draws in batches
  of the engine's bound; the pixel-shader path cuts each wide triangle
  before it joins the batch.

What else reaches the cut, checked by reading the code (2026-12-03, a
correction to this list as first written, which called points and
lines uncovered):

- **Points and lines** in DrawPrimitives2 are one-pixel quads
  (`v9x_dp2_point_quad`, `v9x_dp2_line_quad`) appended to the same
  triangle run as the draw's triangles, which `v9x_d3d_records_batch`
  draws through the list builder or the two-unit path: they are cut
  with the rest. Not measured.
- **Points and lines under a pixel shader** were not drawn at all (the
  shader sink had no point or line callback; counted as undrawn), a gap
  older than this fix. Drawn since 2026-12-03 as the fixed-function path
  draws them: one-pixel quads, each corner its end's wide vertex, cut to
  the viewport with the rest. V9XD32 T19 gains Lines (a line and a point
  under `mov r0, v0`, read back inside and beside each): it failed on
  main's HAL and passes with the change on the R7 250 (SI, boot 333) and
  the GMA 950 netbook (Gen3, boot 388), the rest of V9XD32 passing on
  both.
- **The DirectX 5 entry points** (RenderPrimitive, DrawOnePrimitive,
  DrawPrimitives) are given no viewport: nothing reaches the driver to
  cut to, and the DX5 interface leaves clipping to the runtime. Nothing
  changed there.
- **The T&L device** is not offered (`V9X_D3D_TNL_DEVICE_OFFERED` 0).

### Measured (R7 250 in the i5-4570, boot 330)

The ati package built from this branch (`vpclip1`), V9XHAL alone
swapped by WININIT and hash-checked. 3DMark 2001 SE Advanced Pixel
Shader, alone, three frames grabbed: the water reflects the sky,
clouds, trees, posts and boat, with the fish visible beneath; no brown.
V9XD32 PASS (T19 PASS); `V9XPS.LOG`: no shader draw dropped. Other
engines run the same core code; none has been run with it.
