# Software Direct3D draws specular highlights

2026-12-30, i5-4570 on the `vbe` package, boot 696, 1024x768x16. The build was the
working tree on `55a685648` with the change this record is committed with. Evidence:
[vbe-specular-2026-12-30](../probe/vbe-specular-2026-12-30/). Closes
[the issue](../issues/2026-12-29-software-d3d-claims-specular-and-drops-it.md).

## The change

- The CPU rasterizer carries a second colour per vertex. It is added to each pixel after
  the texture and before the fog, each channel held to 255, the alpha untouched. That is
  Direct3D's order, so a highlight shows on a dark texel and full fog hides it.
- The engine asks for it when the state is on and a vertex of the batch has some. Other
  draws run as before: the host tests' pinned corpus gives the same hashes.
- The core no longer adds the specular into the vertex colour of an execute buffer for
  this engine, as with its fog (`fog_per_pixel` covers both).
- Flat specular shading is claimed beside Gouraud.

The host test was seen failing on six checks first.

## Measured

- **V9XDDP**: `D3DSpecularGouraudOk` and `D3DSpecularTexOk` 0 to 1. The second is red
  added over a green texel: yellow (FFE0h), where it read green (07E0h). The fog checks
  still pass.
- **V9XD32**: nothing changed but addresses, a process number and a timer. T16 fails as
  before.
- **3DMark 2000**: 20 frames saved, none broken by eye. One is all black, between the end
  of the first pass and the start of the second; taken for the scene change, not looked
  into. The counter reads 4 in the first pass, as before. Read off the frames, not timed.

## Not shown

- No highlight was seen in 3DMark's frames; whether its helicopter scenes use the state
  was not checked. The evidence is the probe's two pixels and the host tests.
- The execute-buffer path was not run.
- The build that shares rows between cores (`V9X_VELOCITYCORE`) compiles with this and
  was not run.
- No game was run, and no other card.

The PC was put back and matches (boot 697).
