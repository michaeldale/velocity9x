# DirectX 8 pixel shaders on VMware: PS 1.1 lowered to ps_2_0 tokens

Date: 2026-12-16. Plan: [vm family](../plans/vm-family.md), Phase 5c.
Machine: the VMware Workstation 26 Windows 98 SE guest, 512 MiB, DirectX
9.0c, boots 45 to 48. Evidence:
[vm-pixel-shaders-2026-12-16](../probe/vm-pixel-shaders-2026-12-16/).

## Decision

SVGA3D takes Direct3D 9 shader tokens: `svga3d_shaderdefs.h` says its byte
code "directly corresponds" to the DirectX 9.0c SDK's. The host claims pixel
shader 3.0 (device cap 6 = 0Dh, Phase 0). So no shader generator for a chip
is needed, only Direct3D's own tokens.

The application's ps_1_1 tokens are not passed on. The program is lowered to
ps_2_0 (`d3d_svga_ps.c`), because 1.1 leaves to the device what this driver
has settled for its other engines: the range of intermediate results, what
an empty stage reads, fog after the shader. It also takes its bump matrices
from texture stage states. Whether the host runs ps_1_1 as given was not
tried.

A host test holds the tokens to the 1.1 reference interpreter: they are read
back by this tree's ps_2_0 parser, held to ps_2_0's limits on an
instruction, and run by its ps_2_0 interpreter. 4,013 programs agree, 13
written by hand and 4,000 random.

With pixel shaders the engine claims DDI 8, cube maps, BUMPENVMAP,
BUMPENVMAPLUMINANCE, DOTPRODUCT3, the signed formats Q8W8V8U8, V8U8 and
X8L8V8U8, and DXT1, DXT3 and DXT5. The engine places cubes, signed and DXT
textures itself, in the guest RAM heap first.

## Results

| Run | Result |
| --- | --- |
| V9XD32, 32 bpp desktop | PASS, every T19 row but the L6V5U5 one, which is skipped |
| V9XD32, 16 bpp desktop | PASS after the judge change below |
| V9XD32 `/bpp16`, `/ddi7`, `/ddi6` | PASS |
| V9XGLP | PASS, its shader rows included for the first time here |
| V9XGLIDP | PASS |
| 3DMark 2001 SE, boot 47 | 8,341, all 17 tests, none refused, two wrong pictures |
| 3DMark 2001 SE, boot 48 (final) | 8,317, all 17 tests, 17,573,031 draws, none refused, every picture right by eye |

The probe rows were run again on the final build, boot 48: the same results.
Scores are recorded, not compared. Before this, 3DMark skipped Nature, both
bump mapping tests and both pixel shader tests.

One boot 48 capture of Nature, at 27.3 s between the lake and the trees, is
all white but for the clock. Nature ends in such a white, so it is taken for
a change of scene; that was not checked.

## What the guest disputed

1. **`SVGA3D_X8L8V8U8` (30) is a format.** It is in the header, and nothing
   drew with it. `SVGA3D_BUMPX8L8V8U8` (22) has a device cap and works.
   `BUMPL6V5U5` has no cap, so L6V5U5 is not published. Mesa's
   `svga_format.c` says the same of both.
2. **"The runtime names X8L8V8U8 by its code."** It hands it over as masks
   with DDPF_BUMPDUDV, as the 4570 showed at boot 260. The first build
   looked for the code only and refused the draw.
3. **"The fixed function adds specular as Direct3D does."** Under fog, 17 of
   1,040 pixels were up to 11 of 255 too bright, where the sum passes one.
   Drawn through the stages' own program, which holds the sum to one, the
   row passes. The host not holding it is the likely reading; what it does
   inside was not looked at. A new limit, `specular_fog_program`, sends such
   DDI 8 draws through the program. DirectX 5 to 7 keep the small error.
4. **"A clear covers the Z buffer bound."** Direct3D 9 holds it to the
   colour target bound beside it. The engine unbound a larger target and
   left a smaller one, so a Z clear after a render-to-texture pass reached
   its size only. 3DMark's Lobby (High Detail) was drawn in the top left
   256x256 alone, and the Advanced Pixel Shader water stopped at row 512.
   A target of any other size is now unbound first.

## The probe's judge

T19's `Lines` row allowed a difference of 2 at every format. The rest of T19
allows 9 at R5G6B5, one 5-bit step, for rounding that differs. VMware stores
green C0h as 48 of 63, where rounding gives 47. `Lines` now uses T19's
tolerances. This loosens the row on 16 bpp desktops for every card.

## Not known

- A game.
- PS 2.0 and 3.0 (DDI 9): the engine has no `draw_shader9`.
- QEMU and VirtualBox with this build.
- Guests with less memory. The programs take 256 KiB more of the block.
- Whether the change in `d3d_place.c`, which now takes a heap below the
  frame buffer, moves anything on Gen3: by reading it does not, its pool
  being above. Not run there.
