# CPU rasterizer: a clamped texture is squeezed to fit, not clamped

Date: 2026-12-31. Measured in a copy of the 86Box guest `Win98SE-Fast-D3D` (`vbe` package),
Windows 98 SE, driver 1.14.0 build ba5882e89-dirty (`V9XHAL.DLL` CRC32 `A8B2FF77`),
640x480x16, dispbench 7ce8878. Source read at 7bb47a1b6: `d3d_soft.c` has changed since that
build, the clamping has not.

Status: open. No game is known to be wrong for it. Glide and Direct3D 6 measured; OpenGL's
draws on the CPU by reading.

## Measured

With CLAMP addressing, a triangle whose texture coordinates pass 0 or 1 should show the
texture in its own size and its edge texels beyond. The CPU engine draws the whole texture
stretched over the triangle:

| Interface | Cases | Wrong |
|---|---|---|
| Glide 2, both axes clamped, one of them without and two with a filter | 3 | 3 |
| Direct3D 6, both axes clamped | 3 | 3 |
| Direct3D 6, one axis clamped | 2 | 2 |
| Direct3D 6, both axes wrapped | 3 | 0 |

- **The same mistake everywhere it could be checked.** The pictures the mistake would give,
  worked out, match all 3 of Glide's to within the filter's rounding and the 3 unfiltered
  ones of Direct3D 6 to within 5:6:5's. The 2 filtered ones there were compared only
  roughly.
- 3dfx's own Glide on 86Box's Voodoo3 has the 3 Glide cases right.
- With one axis clamped Direct3D 6's picture is that of both clamped. That is a second
  fault, or DirectX 6's single address state; not looked into.
- DirectX 7 and later were not run: this guest does not have them.

A coordinate within 0 to 1 is not touched. A little past it, half a texel say, squeezes the
picture a little, which is easily missed.

## Cause, by reading

`v9x_d3d_soft_texcoord` (`src/display32/d3d/d3d_soft.c`) turns each corner's coordinate into
16.16, and without wrapping holds it to 0 to 1 there. The rasterizer then goes evenly
between the held corners. Its own clamp, at each pixel, has nothing left to do. The
rasterizer refuses negative coordinates, which is why the corner is held.

A graphics chip's engine clamps in its own sampler and does not pass here.

## Ideas, none tried

- Cut the triangle where a coordinate passes 0 or 1, and hold the pieces.
- Move the triangle by whole repeats, as wrapping does (`v9x_d3d_state_repeat_base`), and take
  the same number off again before the pixel's clamp. The 32 repeats of
  `2026-12-30-cpu-rasterizer-32-repeats-a-triangle.md` would then hold here too.

## To run it again

```
./scripts/run-bench.ps1 ... -Cases cases\GLIDE2.DBC [-GrDll <path>]
./scripts/run-bench.ps1 ... -Cases cases\C5.DBC -Tools DB3D -Db3dInterface dx6 -Mode 640x480x16
```

Glide: `F2-ABT6295Z`, `G054JPZX`, `Y5JTQWZJ` in dispbench
`docs/results/vm-w98se-fast-d3d-v9x/20261231-110953`. Direct3D 6: `F6-D5EDHD5K`, `AA4G5H4E`,
`02A0529R`, and with one axis `50SNE8TY`, `6TGYW5MG`, of C5's address group alone; that run
was not kept.
