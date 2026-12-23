# DirectX 9 is told of eye-depth table fog: GTA's character shaders write a ramp that is no fog factor

Date: 2026-12-23. M-VEYK4N (Ryzen 9 5900HX, `1002:1638`) over remote help,
the HP t630 (Carrizo) and the i5-4570 (HD 4600).

Evidence:
[`../probe/gta-inverse-fog-2026-12-23/`](../probe/gta-inverse-fog-2026-12-23/).

## What the last fix did not do

[Table fog on the GPU vertex path](2026-12-23-gcn-vertex-shaders-under-table-fog.md)
was suspected of drawing GTA San Andreas's characters in solid fog colour.
The owner ran the game on that fix (boot 308): "Nothing changed". The fault
fixed there was real, but it was not the game's.

## Measured

A new recorder (`v9x_d3d_vslog_draw`, while a frame grab is armed) kept the
first draw under each of the game's vertex shaders at boot 309, with a
character on screen. Six shaders, all skinning; four are drawn to the screen
with fog on. `tools/diag/vslog.py` prints them. In those four:

- `FOGTABLEMODE` is NONE, so the shader's `oFog` is the fog factor.
- The shader ends `dp4 r0.w, r3, c3` and `mad oFog, r0.w, c7.x, c7.y` (c8 in
  two of them), with c3 the W row of the projection, and
  c7 = 0.00090818, -0.010677.
- `FOGSTART` is 11.75 and `FOGEND` 1113.44, so that is
  (W - start) / (end - start): 0 at the near end, 1 at the far.

Direct3D's factor is the reverse, 1 for no fog. Taken as written, the
shader fogs a near character fully, which is the picture. The driver drew
what it was given.

## Read from that, not measured

The value does no harm where the card works table fog itself, since `oFog`
is then not used. The driver claimed `D3DPRASTERCAPS_FOGTABLE` but not
`D3DPRASTERCAPS_WFOG`, fog by eye depth. A game that asks for table fog only
with both would fall to its shader here and, on a card with both, never show
the reversed ramp. Before `9738e3c6` claimed hardware vertex processing the
game did not use these shaders, which is why the fault is new.

## Changed

`v9x_d3d_caps9_raster` adds WFOG wherever table fog is claimed: DirectX 9's
caps on every engine that answers DDI 9. The driver already took the depth as
eye W for a linear range ending past 1.0 and for an EXP density below 1.0.

A linear range that ends at 1.0 or less, or a density of 1.0 or more, is
still taken in device Z, which is not what WFOG promises under a perspective
projection. DirectX 8 and older are not told of WFOG; nothing was measured
there.

## Checks

| Check | Result |
|---|---|
| Host test of the caps | failed first, passes |
| t630, boot 78, V9XD9 `/hwvs` | 31 of 31 hardware rows, with five new for vertex fog mode |
| i5-4570, boot 583, V9XD9 | 158 of 158 |
| i5-4570, boot 583, V9XD9 `/hwvs` | 16 of 16 (its software rows; it has no hardware vertex shaders) |
| `run-checks.ps1` | passed |

The probe rows show nothing broke. They do not show the game's choice.

## Not shown

- **The game's own choice.** That it asks for both fog capabilities is
  inferred from the result below, not read from its code.

## The game on this build

Installed on M-VEYK4N at boot 310, hash matched. The owner: "The characters
are back." The mip mapping option can be changed at the start and is grey
only once a game is loaded. Character shadows were wrong on this build, a
separate fault
([issue](../issues/2026-12-23-cezanne-gta-sa-shadows-squares.md)).
