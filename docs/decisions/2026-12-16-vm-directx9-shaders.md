# DirectX 9 on VMware: DDI 9 with pixel shader 3.0, and an index the host ignores

Date: 2026-12-16. Plan: [vm family](../plans/vm-family.md), Phase 5c.
Machine: the VMware Workstation 26 Windows 98 SE guest, 512 MiB, DirectX
9.0c, boots 49 to 53. Evidence:
[vm-directx9-2026-12-16](../probe/vm-directx9-2026-12-16/).
Follows [the PS 1.1 record](2026-12-16-vm-pixel-shaders.md).

## Decision

The engine answers DDI 9 and claims pixel shader 3.0. The core claims 3.0
only for an engine that draws the whole PS 3.0 list, so the list came with
it: DirectX 9's blends, depth bias, per-axis addresses with anisotropy,
4096-texel textures, two-sided stencil, volumes and sized points. SVGA3D has
a state of Direct3D 9's own for each.

- **2.0, 2.x and 3.0** are written back as the tokens they came from
  (`d3d_svga_ps9.c`), with what the draw adds: fog, a stage with no texture,
  a texture with no alpha.
- **1.0 to 1.4** are lowered to 2.0 (`d3d_svga_ps.c`), as 1.1 was this
  morning. One translation now serves both DDI 8 and DDI 9.
- Cubes, volumes and DirectX 9's lightweight mip chains are placed by the
  engine as one block each.

`VertexShaderVersion` stays 0, as on every engine here: the runtime's
software vertex processing hands over transformed vertices.

A host test holds the tokens to this tree's interpreter: 75 shaders from 1.1
to 3.0, those fxc compiled for V9XD9 among them. Breaking the translation on
purpose made at least 11 of them fail.

## Results

| Run | Result |
| --- | --- |
| V9XD9, 16 and 32 bpp desktops | PASS, every row, PS 3.0 claimed |
| V9XD9 `/rtflip:1` to `/rtflip:4` | PASS |
| V9XD32, 16 and 32 bpp desktops, `/bpp16`, `/ddi7`, `/ddi6` | PASS |
| V9XGLP, V9XGLIDP | PASS |
| 3DMark 2001 SE, 1024x768x32, Z24 | all 17 tests, 8,959 |

## What the guest disputed

1. **"ps_3_0 needs a vs_3_0 beside it."** That was the assumption, and a
   pass-through vertex shader was planned. VMware 26 runs ps_3_0 over
   pre-transformed vertices and matches its inputs by semantic, so none was
   written.
2. **`v#[aL]`.** An input indexed by a loop's counter drew the wrong value
   (V9XD9 `Sm3LodDeriv`, blue). Three ideas were tried, a boot each:
   - the index token's swizzle (`.xxxx` for the compiler's `.xyzw`): no
     change;
   - the inputs' declared masks (`.x`, widened to `.xyzw`): no change;
   - the loop's count not arriving: dead. Overriding i0 broke `Sm3Flow`,
     which counts by it and otherwise passes.

   So the host takes the indexed form and does not index. Which input it
   reads was not looked at. The stream now keeps its own count in a spare
   temporary and picks the input by comparison. The row passes.
3. **"A texture reaches the engine by Lock or Blt."** DirectX 8 and 9 upload
   by `TEXBLT` and `VOLUMEBLT`, and the core told no engine that the pixels
   had changed. An engine that keeps copies could draw a texture's old
   content after an update. Found by reading, not seen on a guest. The core
   now says so, which also reaches the RIVA 128, FX 5200 and GeForce 210
   engines; not run there.

## Not known

- **Car Chase High Detail's pale ground.** From 18 s, when missiles land by
  the robots, the ground goes near white, and it is dark again by 21.5 s.
  The road's texture and markings show through and it is brightest near the
  blasts, so it looks like the scene's explosion light
  (`car-chase-17s.png` to `-21s.png`). The GeForce 210 draws the same
  stretch pale
  ([issue](../issues/2026-11-25-gt218-car-chase-ground-white-on-dxtc.md)).
  This morning's run has no frame between 17.6 and 22 s, so whether it is
  new here is not known, and no other driver was compared.
- A DirectX 9 game or 3DMark03. The latter wants L16 volumes, which the
  engine does not publish.
- A subroutine that reads `v#[aL]` of its caller's loop: refused.
- Fog under ps_3_0 is applied, as the Oland's engine does. Whether Direct3D
  means it to be was not settled.
- VirtualBox with this build. QEMU was [rechecked](2026-12-16-vm-qemu-recheck.md)
  the same day.
- Guests with less memory: the programs' room is 384 KiB, from 256.
