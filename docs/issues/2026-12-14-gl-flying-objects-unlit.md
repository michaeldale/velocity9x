# OpenGL: 3D Flying Objects draws its flag white; lighting is dropped where the T&L kernel cannot take it

Date: 2026-12-14. Status: fixed in source the same day (CPU-path
lighting, [plan](../plans/opengl-cpu-lighting.md) steps 1-2); the flag
drawn in colour on the i5-4570; the GMA 950 and the reporter not run.
From [GitHub issue 49](https://github.com/michaeldale/velocity9x/issues/49)
(WYTFURNIApl, HP 530, GMA 950 `8086:27AE`, Polish Windows 98 SE, 32 bpp):
"Latające obiekty 3W" (3D Flying Objects) "seems to have no textures on
the polygons". Evidence:
[gl-flying-objects-unlit-2026-12-14/](../probe/gl-flying-objects-unlit-2026-12-14/).

## Reproduced

On the i5-4570 (HD 4600 desktop, boot 498, 1024x768x16, installed ICD
`8bce7d7c-dirty`), with the stock `3D Flying Objects.scr` copied from
the M4800 (none of the OpenGL screen savers is installed on the 4570 or
the netbook) and run `/s` with default settings: the waving Windows flag
is drawn plain white
([screenshot](../probe/gl-flying-objects-unlit-2026-12-14/hd4600-flag-white.png)).
It should be the four-colour flag. The reporter's "no textures" is
this: the program uses no textures.

## What the program does

The ICD's census at a clean exit
([excerpt](../probe/gl-flying-objects-unlit-2026-12-14/V9XGL-excerpt.LOG)):
`glBegin`/`glEnd` (quad strips), `glNormal3fv`, `glVertex3fv`,
`glLightfv` 9, `glLightModelfv` 1, `glLightModeli` 2, `glMaterialf`,
`glMaterialfv` (6,000-7,000 a run), `glShadeModel`, no `glColor` and no
texture call. Every colour on the flag comes from lighting and the
material. No GL error and no stub call was logged.

## Why it is white

The ICD lights only in the T&L kernel (`v9x_gl_lighting_tnl`,
gl_light.c). A primitive that cannot be captured for it
(`tnl_capture`, gl_prim.c) goes down the CPU path, which has no lighting
and draws the current colour, white by default.

A one-off diagnostic ICD (`68a6cd6f-dirty`, not committed) logged, at the
first lit `glBegin` that missed the T&L path, which condition kept it
off: `unlit-lighting why=00000400 mode=8 shade=1D01`. Bit 10 alone:
`v9x_gl_lighting_expressible` refuses two-sided lighting
(`GL_LIGHT_MODEL_TWO_SIDE`), the engine key having no back colours.
Smooth-shaded quad strips, everything else expressible. The installed
ICD was put back afterwards and its hash checked.

On the reporter's GMA 950 the cause is wider: Gen3 has no T&L draw
(`tnl allowed=0` in the netbook's logs, e.g.
docs/probe/2026-11-29-gen3-stencil-netbook/), so no OpenGL lighting is
drawn there at all. The README says so ("Lighting runs on the HD 4600
only"). Not run on a GMA 950: the netbook has no copy of the screen
saver.

## What a fix needs

Lighting on the CPU path (the fixed-function GL 1.1 equation per vertex,
front and back colours, chosen per triangle by facing), used wherever
the T&L kernel cannot take a lit primitive: every card without T&L, and
two-sided lighting everywhere. Or, for the HD 4600 alone, back colours
in the T&L key. Neither is planned yet.

## 2026-12-14: lit on the CPU path

Planned in [opengl-cpu-lighting.md](../plans/opengl-cpu-lighting.md)
(Michael: on every card at once) and built as its steps 1 and 2: a
CPU-path evaluator checked against the T&L reference, and the pipeline
lighting every vertex the capture does not take, two-sided triangles
drawn in the back colour when they face away. Host-tested; run-checks
passes.

On the i5-4570 (boot 498) with that ICD (built from the step 2 tree,
copied over `V9XGL.DLL`, which no program had loaded): the flag is drawn
in its four colours, red, green, blue and yellow, shaded by the lights
([screenshot](../probe/gl-flying-objects-unlit-2026-12-14/hd4600-flag-cpu-lit.png),
[enlarged](../probe/gl-flying-objects-unlit-2026-12-14/hd4600-flag-cpu-lit-zoom.png)).
The waving frame at its right edge shows thin vertical streaks, not
looked into: the screen saver's own picture on a stock driver has not
been seen to compare. No GL error in that run's log. The 4570 keeps
this ICD.

Not run yet: the GMA 950 (no copy of the screen saver on the netbook),
V9XGLP's Lit scenes on any machine, and the reporter.

Later the same day (plan step 3): on the GMA 950 netbook (boot 426),
the reporter's chip, the flag is drawn in colour too
([screenshot](../probe/opengl-cpu-lighting-2026-12-14/gma950-netbook-flying-objects-zoom.png)),
with the same streaks on the waving part; V9XGLP's Lit scenes, a new
two-sided one among them, match 48 of 48 there and on the 4570 through
both paths. Still owed: the reporter's own machine.

Test build posted on the issue: `velocity9x-1.8.0-5dd3a665-intel-gma-945-lighting-test.zip`
(intel-gma package at `5dd3a665`, clean tree, with a TESTBUILD.TXT;
SHA-256 `44AE3BE855CDCE3C64FF076CD64284E251F00D46CC4E07E53C1D6713B38F75D0`).
It keeps the 1280x800 panel change. The reply asks whether the flag is
coloured, whether the streaks show there too, and whether other OpenGL
programs changed.
