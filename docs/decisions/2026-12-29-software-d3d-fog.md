# Software Direct3D draws fog: 3DMark 2000's distance fades as on the HD 4600

2026-12-29, i5-4570 on the `vbe` package, boot 694, 1024x768x16. The build was the
working tree on `9908197dd` with the change this record is committed with. Evidence:
[vbe-fog-2026-12-29](../probe/vbe-fog-2026-12-29/). Follows
[the blends](2026-12-29-software-d3d-all-blends.md), which left distant trees less
hazy than the hardware's.

## What was wrong

A comment in the engine said the core folds fog into the vertex colour before the
engine sees it. That is so for old execute buffers only. On `DrawPrimitive` nothing
drew the fog: V9XD32's two fogged squares read plain red. The engine claimed no fog,
so no verdict counted them.

## The change

- The rasterizer has mixed fog per pixel since the OpenGL work. The engine now hands it
  Direct3D's fog colour, and the factor in each vertex's specular alpha.
- The core stops folding fog for an engine that says it fogs each pixel
  (`fog_per_pixel`, `v9x_d3d_state_fog_folds`). Otherwise an execute buffer would be
  fogged twice. A host test failed on that case first.
- The caps claim vertex and table fog, and flat and Gouraud fog shading. Table fog is
  the core's existing factor for each vertex (`d3d_fog.h`), so inside a large triangle it
  differs a little from a true table.

## Measured

- **V9XD32** T20: both fog squares right (`T20Ok` FD00 to FD03, `T20Expected` F000 to
  F003). Apart from addresses, a timer and the new caps, nothing else in the report
  changed. T16 fails as before.
- **V9XDDP**: fog over a texture (`D3DFogTexOk`), in a multiply blend (`D3DFogMulOk`),
  over a plain triangle (`D3DDepthFogOk`) and all six table-fog cases (`D3DTableFogOk`)
  read 1.
- **3DMark 2000**, 19 frames saved by the driver (`helicopter.jpg` has ten): far trees
  and hills fade into the sky. `before-after-hd4600.jpg` has the same view at mission
  time 5.6 without fog, 5.1 with it, and 5.7 on the HD 4600's own 3D.
- 3DMark's counter reads 4 in the first pass's frames, as it did before fog. Read off
  the frames, not timed.

## Not shown

- The execute-buffer path was not run. The probes here all use `DrawPrimitive`. The
  hardware engines may fog twice there
  ([issue](../issues/2026-12-29-execute-buffers-fold-fog-an-engine-draws-again.md)).
- The frames are not of the same instant and were compared by eye.
- `D3DSpecularGouraudOk` and `D3DSpecularTexOk` read 0: this engine claims specular
  highlights and does not draw them on `DrawPrimitive`
  ([issue](../issues/2026-12-29-software-d3d-claims-specular-and-drops-it.md)).
- No game was run, and no other card.

The PC was put back and matches (boot 695).
