# Software Direct3D takes a texture's alpha: 3DMark 2000's trees and cockpit are see-through

2026-12-29, i5-4570 on the `vbe` package, build `f1902e67f`, boot 690, 1024x768x16.
Evidence: [vbe-texture-alpha-2026-12-29](../probe/vbe-texture-alpha-2026-12-29/).

## The fault

Michael's recording of 3DMark 2000 that evening (build `882c2e89d`) has every tree in
a black box and both cockpit panels solid black (`before.jpg`). The CPU rasterizer
has had texel alpha, the alpha test and all blends since the OpenGL work, but the
Direct3D side passed on only MODULATEALPHA's alpha and never the alpha test, and its
caps claimed neither.

## The change

- DECAL, COPY and MODULATE take the texel's alpha where the texture has one, unless
  the stage selects the vertex's: the rule the Rage 128 and Gen3 have
  (`v9x_d3d_state_texel_alpha`).
- The alpha test runs with Direct3D's functions 1 to 7; the reference is the low byte
  (`v9x_d3d_state_alpha_tests`). A context that never set a function is not tested.
- `D3DPTEXTURECAPS_ALPHA` and the eight alpha comparisons are claimed.

It reaches every card that draws Direct3D on the CPU: `vbe`, and `nvidia` and `vm`
without an engine.

## Measured

- **V9XD32** against the same evening's run before it: T20's cut-out reads the grey
  behind it (`00808080`) where it read the texture's red, for the alpha test and for
  MODULATEALPHA (`T20ModAlphaOk` 0 to 1). No verdict got worse. T16 fails as before.
- **3DMark 2000**, frames saved by the driver (`after.jpg`): the trees are cut out and
  the panels let the ground through, in the seven frames looked at.

## Left

- A muzzle flash is still in a black box in one frame. Probably an additive blend: the
  rasterizer has it, and this engine offers Direct3D five factors only. All are offered since later that
  evening ([record](2026-12-29-software-d3d-all-blends.md)).
- The frames come from memory, not from a display.
- Speed was not measured again. No game was run, and no other card.
