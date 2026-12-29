# Software Direct3D draws textures in perspective, and Half-Life takes the device

2026-12-30, i5-4570 on the `vbe` package, 1024x768x16. Builds: `347d8083b` (boot 700, the
old one), then two working trees on `7cbe179b2`: perspective alone (boot 701), and with the
repeat fix this record is committed with (boot 702). Compared with the PC's own driver on
the HD 4600 (boots 699 and 703). Evidence:
[vbe-perspective-2026-12-30](../probe/vbe-perspective-2026-12-30/). Closes
[the Half-Life issue](../issues/2026-12-30-half-life-passes-over-software-d3d.md).

## The change

- **Perspective.** The rasterizer has divided texture coordinates by depth for OpenGL and
  Glide since September. Direct3D draws now take the same path and
  `D3DPTEXTURECAPS_PERSPECTIVE` is claimed. As on the hardware engines, it applies whatever
  `TEXTUREPERSPECTIVE` says. The core's clipper already cut triangles in perspective, so a
  surface cut at the screen's edge was drawn slightly wrong before.
- **Repeats.** A wrapped triangle is moved by whole repeats while its coordinates are still
  floats (`v9x_d3d_state_repeat_base`). They were held to 16 repeats either way of the
  origin first and moved after, so a wall further out than that was smeared. OpenGL and
  Glide draws on the CPU take the same fix.

Half-Life showed the second fault as soon as it used the device: its ladder and sign were
smears and a pipe in the demo had no pattern.

## Measured

| | old | perspective | with the repeat fix | HD 4600 |
|---|---|---|---|---|
| V9XD32 T20 perspective points | wrong | right | right | right |
| V9XD32 T20FarRepeat, `tu` 40 to 41 | not run | wrong | right | right |
| V9XDDP `PerspOk` | 0 | not run | 1 | 1 |
| Half-Life's time in our rasterizer | none | 57 % | not profiled | - |
| Half-Life mwd5, 400x300 window | Microsoft's renderer | 26.3 fps, profiled | 29.7 fps | 155.2 fps |
| Half-Life's spawn view, mean difference from the HD 4600, of 255 | - | 4.0, 3.3, 3.9 | 3.6, 2.9, 3.5 | - |
| Ballance's menu, flips a second | 15.6 | 13.9 | not run | - |

- **Which claim Half-Life wanted:** perspective. `SQUAREONLY` is still claimed and the game
  takes the device.
- Microsoft's renderer differs from the HD 4600 by 5.8, 4.0, 5.6 in the same view, and has
  streaks and a misplaced shadow that ours does not.
- V9XGLP passes on the last build. 3DMark 2000's first scene is whole in ten frames, its
  counter at 3 to 4 as before.
- Host tests: nine checks of the repeat rule failed on a stub first. The full gate passed.

V9XDDP had a perspective check all along; the T20 points were added before it was noticed.
They were first drawn over T22's square and moved.

## Not right yet

- A triangle spanning more than 32 repeats
  ([issue](../issues/2026-12-30-cpu-rasterizer-32-repeats-a-triangle.md)).
- Distant ground is grainy beside the HD 4600: this path samples a texture's full size
  only, as before.
- Ballance's line along the sky is still there.
- Under CLAMP, a corner outside the texture is still held to its edge before the triangle
  is drawn, which bends the picture. Found by reading, seen in no game.

## Not shown

- Half-Life was run from its demo and one map's first view, in a window; it was not played.
- The build that shares rows between cores compiles with this and was not run.
- No other card, and no game in OpenGL.

The PC was put back and matches (boot 703).
