# Mach64: draw a translucent texture on a translucent triangle

Status: step 1 done in source 2026-12-22, not run on a card. Next: step 0,
which needs a Rage XL fitted. Scope: the Rage Pro
class (Rage Pro, Rage XL, Rage Mobility-M). The Rage IIC has the same gap
but not the register this plan starts from; see the end.

## Why

A sprite with its own transparency that also fades needs a fragment alpha
of texel times vertex (At x Af). None of the three texture functions gives
that: MODULATE and REPLACE output At, ALPHA_DECAL outputs Af (Phase 4 item
10, [ati-rage-mobility-hardware-3d.md](ati-rage-mobility-hardware-3d.md)).
So `mach64_policy.c` refuses `MODULATEALPHA` when something reads the alpha
and a vertex is translucent, and the batch is not drawn. Known cost:

- Quake 2 on the Rage XL: 6,507 refused batches, 385,721 triangles a run
  ([issue](../issues/2026-10-03-rage-iic-texel-times-vertex-alpha-refused.md)).
- Pixie, Fairy and Laputa under 3DCIF: two draws a frame, 1555 textures
  with a chroma key
  ([issue](../issues/2026-10-14-3dcif-blended-sprites-refused.md)).
- Need for Speed II SE under Glide: likely the missing menu and interface.
  Need for Speed III under Direct3D: possibly its opaque textures, because
  the cap is not published
  ([issue](../issues/2026-12-22-vogons-rage-xl-k6-2-field-report.md)).

## The routes

Which one applies depends on the texture's alpha.

**No alpha (RGB565): already right, refused by mistake.** With no texel
alpha, At is 1 and the engine outputs Af. Item 10 measured that. The policy
does not look at the format before refusing. This is found by reading; no
count says how many draws it is.

**One alpha bit (ARGB1555, chroma-keyed copies): `ALPHA_MOD_MSB`.** The
3D Rage LT Pro register reference, page 5-19, gives `ALPHA_TST_CNTL` bit 7:
with it and `TEX_MAP_AEN` set, the top bit of the texel's alpha selects the
source alpha used to blend, 0 or the alpha interpolator. For a one-bit
alpha that is At x Af exactly, in one pass, with no copy of the texture.
The reference forbids it together with the texture alpha mask, which this
driver does not use on this class. Nothing in the tree has ever set the
bit, and the reference is for the LT Pro, so the XL has to be measured.

**Four alpha bits (ARGB4444), additive (SRCALPHA, ONE): fold it into the
colour.** Multiply each vertex's colour by its alpha and draw MODULATE. The
result is Ct x Cf x Af x At + D, the same product. It is exact where colour
or alpha is constant over the triangle; where both vary, the interpolated
product differs slightly from the product of the interpolants.

**Four alpha bits, (SRCALPHA, INVSRCALPHA):** the colour cannot carry it,
because the destination's factor needs the product too. Two candidates, in
this order:

1. *A ramp as the second texture.* A 16x2 ARGB4444 texture, white, alpha
   0 to 15, sampled by the composite at a coordinate made from the vertex
   alpha. If `TEX_CNTL` `COMP_ALPHA` (bit 13) multiplies the two texel
   alphas, the output is At x Af for any vertex alpha. What the bit does
   is not known: Mesa's header names it, its driver only clears it, and
   our composite never sets it. Limits: no fog, no specular, no trilinear,
   and no draw that already uses two textures.
2. *A faded copy of the texture*, alpha scaled by the batch's vertex alpha,
   when that alpha is constant. Sixteen levels at most. It costs video
   memory and an upload for each level, and does nothing for a batch whose
   alpha varies.

Not chosen: `ALPHA_MOD_MSB` on ARGB4444, which would cut soft edges hard at
half alpha; texel alpha alone, which loses fades; two passes, for which no
exact pair of blends is known.

## Steps

**0. Fit the card and count.** A8U4I5 last carried a Rage 128 Pro
(2026-11-08) and has had swaps since; it needs the Rage XL. Add counters
to the refusal path for texture format, blend pair, and constant or varying
vertex alpha. Run Quake 2, Need for Speed II SE and one 3DCIF demo.
Need for Speed III if a copy is found; log its texture ops. The counts
decide whether step 4 is worth building.

**1. Stop refusing textures without alpha.** Host test first: RGB565 and
XRGB1555, MODULATEALPHA, SRCALPHA blend, translucent vertices, watched
failing, then accepted as MODULATE. An alpha test that the engine would run
on texel alpha stays refused.

Done in source 2026-12-22 (`mach64_policy.c`), host-tested, not run on a
card. Item 10 measured the output on RGB565; for XRGB1555 it is assumed,
as the rest of the policy does, because the engine samples it with
`TEX_MAP_AEN` off. A test that can discard is now refused as
`ALPHA_TEST`, not `TEXTURE_OP`, so the refusal counts move with it.

One gap found on the way, not fixed: a Glide or OpenGL draw passes a check
that knows only whether every vertex is opaque, not the least alpha
(`v9x_d3d_mach64_accepts`). A translucent batch with a harmless test, such
as greater than 0, is therefore still refused there, though the draw path
would drop the test. Direct3D's one-texture draws do not pass that check.
Step 0 should count these.

**2. Measure the two register bits.** Extend the Phase 4 texture
environment tool (`ati_mach64_phase4_texenv_table_win32.c`) with scenes on
the Rage XL, each against computed pixels:
- `ALPHA_MOD_MSB` on ARGB1555, texel alpha 0 and 1, vertex alpha 255, 128
  and 0, under SRCALPHA/INVSRCALPHA and SRCALPHA/ONE;
- the same with a vertex alpha gradient, with bilinear filtering across an
  alpha edge, and with the alpha test (greater than 0) on;
- `COMP_ALPHA` set and clear, unit 1 a uniform ARGB4444 alpha, then the
  ramp.
A scene that does not match is a result: record it and drop that route.

**3. Draw one-bit alpha with the bit, and fold additive draws.** If step 2
passes, a new policy decision sets `ALPHA_MOD_MSB` for ARGB1555, and
`mach64_draw.c` puts it in `ALPHA_TST_CNTL`. The additive fold is a
decision too, applied to the vertex colours in `d3d_mach64.c` where the
fog-as-decal colours are applied. Host tests for each boundary first. Fogged
draws keep their present rule.

**4. Four-bit alpha under normal blending.** The ramp if `COMP_ALPHA` does
what step 2 needs; otherwise the faded copy, if step 0 shows mostly
constant vertex alphas.

**5. Publish `MODULATEALPHA` in the Direct3D caps.** Only after steps 3 and
4, so that a title choosing it is not refused. Rows in V9XD32 and V9XR3DP
for texel alpha times vertex alpha in both formats. `ADD` stays out.

**6. Run the games.** Quake 2, Need for Speed II SE (menu and interface),
Pixie, Fairy and Laputa on the Rage XL, refusal counts before and after,
frames looked at. Then the full gate.

## Risks

- Draws refused today become draws. They cost fill, and Quake 2 at 640x480
  is already limited by the chip's filling, so it may get slower.
- [ONE/ONE additive blending reads 0 in V9XD32 on the Rage XL](../issues/2026-11-26-rage-xl-v9xd32-add-blend-and-32bit-textures.md),
  cause open. The additive fold uses SRCALPHA/ONE, a different pair, but
  step 2's scenes should settle that pair before step 3 relies on it.
- `ALPHA_TST_CNTL` is cleared before 2D work by `v9x_m64_build_2d_mode`,
  so the new bit does not outlive a draw. A host test should hold that.

## The Rage IIC

`ALPHA_TST_CNTL` is a Rage Pro register, so `ALPHA_MOD_MSB` and the
this composite route are not available there. Step 1 is not needed: its
`MODULATEALPHA` case already checks the format (`rage2_draw.c`). Step 3's
additive fold carries over and goes in with the Rage Pro's, with its own
scene. Its other blended ARGB1555 and ARGB4444 draws are left with the
faded copy or the refusal.

## Not in this plan

The Quake II crash on the K6-2, Tomb Raider's flicker, and the speed
against ATI's driver. They are in the
[field report](../issues/2026-12-22-vogons-rage-xl-k6-2-field-report.md).
