# Voodoo5: a draw with fog enabled is not drawn at all

Date: 2026-12-23. Status: open. Measured on one machine, M-AC698P (remote
help, Voodoo5 `121A:0009`, 1.10.0); the cause is from reading the source.

Evidence:
[`../probe/remote-dispbench-direct3d-2026-12-23/voodoo5/`](../probe/remote-dispbench-direct3d-2026-12-23/voodoo5/),
section `Test.FillFog` of the three `fillfog-dx7-16-run*.ini` reports.

## Seen

DirectX 7, 640x480x16: a full-target quad with vertex fog at factor 0x80.
All five probes should be `641E8E` and are black, in three runs of three.
No draw call fails. The same quad without fog (`FillGouraud`) is right. The
RIVA 128ZX and HD 7570 pass `FillFog`.

## Cause, by reading (at d8e91116)

`d3d_tdfx_map.c`: "Fog is not built." A draw with `fog_enable` set is
refused with `V9X_D3D_TDFX_REFUSE_FOG`, so the shape is lost, not only its
fog.

The driver does not claim fog: the HAL's triangle raster caps read
`0x00000010`, without `D3DPRASTERCAPS_FOGVERTEX` or `FOGTABLE`. A program
that checks the caps is told. One that enables fog regardless loses every
fogged object.

## Not known

- Whether any game does. None has been reported here.
- What 3dfx's own driver draws; the chip itself has fog.

## To do

Either draw such triangles unfogged, or build the chip's fog and claim it.
dispbench should also report the check as skipped where fog is not claimed.
