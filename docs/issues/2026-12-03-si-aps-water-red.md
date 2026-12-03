# FirePro W9000 (Tahiti): 3DMark 2001 SE Advanced Pixel Shader draws much of the water red

Date: 2026-12-03. Status: **open; not reproduced; no SI card reachable.**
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

## Next

On an SI card here (the Oland 6610 or 6611, if one can be fitted):
run Advanced Pixel Shader alone with `V9XTRACE -grab` armed and the
pixel-shader log on, and read which stages carry which formats and
whether any draw is refused. Then the same with the second program's
alpha forced to 1 to separate candidate 1 from 2 and 3.
