# Rollcage blends nothing when the driver leaves out colour keys, ADD and DECALALPHA

Date: 2026-12-31. Status: **fixed for the GT 630 and the RTX 3080; open for
the other engines below, none of which has been tried.**

## Seen

The Rollcage demo's Direct3D build on the GeForce GT 630 (M-WR8B90, boots 53
and 54) drew smoke, lamps, flames and its logo as opaque rectangles. It never
turned blending on. With three more capabilities answered it did, and all of
them blend (boot 55,
[record](../decisions/2026-12-31-gf108-direct3d.md)):

- `D3DPTEXTURECAPS_TRANSPARENCY`, colour-keyed textures;
- `D3DPTBLENDCAPS_ADD`;
- `D3DPTBLENDCAPS_DECALALPHA`.

They were added together, so which of them the game asks for is not known.

## Where else

By reading each engine's `describe_caps`; what they draw was not looked at:

| Engine | Colour keys | ADD | DECALALPHA |
|---|---|---|---|
| GeForce 210 to GTS 250 (`d3d_nv50.c`) | no | no | no |
| GMA 900 to X3100 (`d3d_i9xx.c`) | no | no | no |
| Radeon 9250 (`d3d_rv280.c`) | no | no | no |
| Voodoo4 and 5, Voodoo3 (`d3d_tdfx.c`) | no | no | no |
| SiS 6326, VMware | no | no | no |
| GeForce FX 5200 (`d3d_nv34.c`) | no | yes | yes |
| Rage 128 (`d3d_r128.c`) | no | no | yes |
| HD 2500 to HD 4600 (`d3d_hsw.c`), TeraScale Radeons (`d3d_eg.c`, `d3d_r6.c`) | yes | no | no |
| GCN Radeons, Matrox, Rage (`d3d_vi.c`, `d3d_mga.c`, `d3d_mach64.c`) | yes | no | yes |

## On the RTX 3080

Boot 142, 2026-12-31: the demo's Direct3D build blends its lights, flames, menu and
logo ([frames](../probe/rtx3080-opengl-glide-2026-12-31/rollcage-direct3d.jpg)).

## Next

Rollcage on a GeForce 210 or HD 4600 in this office shows whether it matters
there, and one capability at a time which it is. An engine that claims one of
the blends has to draw it.
