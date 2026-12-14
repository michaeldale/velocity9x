# OpenGL: 3D Flying Objects draws its flag white; lighting is dropped where the T&L kernel cannot take it

Date: 2026-12-14. Status: open; cause measured on the i5-4570; no fix.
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
