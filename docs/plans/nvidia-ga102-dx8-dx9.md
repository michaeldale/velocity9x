# NVIDIA GeForce RTX 3080 (GA102): DirectX 8 and 9, to the HD 4600's level

Date: 2026-12-29. Status: done 2026-12-30, all eight slices on the card:
V9XD32, V9XD9 (pixel shader 3.0 claimed) and V9XTNLP pass, and 3DMark 2001 SE
runs whole, Nature included. Half-Life 2's opening holds 29 frames a second at
1920x1080. Left out: buffers that stay on the card and vertex shaders 3.0. sRGB,
which was in no slice, came after:
[Portal in DirectX 9 mode](../issues/2026-12-30-rtx3080-portal-directx-9-far-too-bright.md)
needed it.

Asked for by Michael on 2026-12-29: bring the RTX 3080's Direct3D up to what
the HD 4600 does. This is Step 6 of [nvidia-ga102-3d.md](nvidia-ga102-3d.md)
("pixel shaders for DirectX 8 and 9; vertex work on the chip"). OpenGL and
Glide stay separate. Test PC: M-Y594FB, remote help, `reset` and never
`reboot`.

## Where it stands

The RTX 3080 draws Direct3D 7: two texture stages, Z16 and a 32-bit Z without
stencil, DXT, mipmaps from the texture pool. The HD 4600's column is
`d3d_hsw.c`'s tables of 2026-12-29.

| Feature | HD 4600 | RTX 3080 | Slice |
|---|---|---|---|
| Pixel shaders 1.0 to 1.3 | yes | yes, boot 60 | 1, 2 |
| DirectX 8 device (DDI 8) | yes | yes, boot 60 | 2 |
| Cube maps | yes | yes, boot 64 | 3 |
| Signed bump formats Q8W8V8U8, V8U8 | yes | yes, boot 60 | 2 |
| L6V5U5 (BUMPENVMAPLUMINANCE) | yes | no: read all unsigned | 3 |
| L16 | yes | yes, DirectX 9 only, boot 69 | 3, 5 |
| Border colour, mirror-once, anisotropy, level bias | yes | yes, boot 64 | 3 |
| Stencil (D24S8) | yes | yes, boot 67 | 4 |
| Two-sided stencil, DirectX 9 only | yes | yes, boot 69 | 4, 5 |
| Destination alpha in A8R8G8B8 targets | yes | yes, boot 67 | 4 |
| Pixel shaders 1.4 and 2.0, DirectX 9 device (DDI 9) | yes | yes, boot 69 | 5 |
| Blend operations, depth bias, decal stage, 4096-texel textures | yes | yes, boot 70 | 5 |
| Volume textures | yes | yes, boot 69 | 5 |
| Pixel shaders 3.0 | yes | yes, boot 92 | 6 |
| Float textures and targets | yes | yes, boot 96 | 7 |
| Vertex shaders 2.0, T&L and indexed draws on the chip, DirectX 9 | yes | yes, boot 98 | 8 |
| The same for DirectX 7 and 8, shaders 1.1 | yes | yes, boot 99 | 8 |

## What carries over

The shared core parses the shaders, runs vertex shaders on the CPU, builds
the wide vertices and publishes the caps. An engine takes part by filling
`draw_shader` (then `ddi9` and `draw_shader9`) in `V9X_D3D_ENGINE_OPS` and
its limits, and by the 16-bit side setting `V9X_DD_ENGINE_CAP_D3D_DDI8`. So
each slice is this chip's own part: programs, table entries, method words and
placement.

## Slices

Each ends with the host gates green, and is committed by itself. A slice goes
to the card once it is whole; no run is spent on a result a known gap already
decides.

1. **The 1.x translator.** `ga102_ps11.c`: the parsed shader to a pixel
   program, all of 1.0 to 1.3 with `texm3x2depth`. Gate: every case of the
   GeForce 210's and the HD 4600's tests equal to the reference interpreter
   in a model of the instructions, and inside the chip's scheduling rules.
   **Done 2026-12-29**: 26 programs, the largest 852 words.
2. **`draw_shader` and DDI 8.** A vertex program for the 28-float vertex, four
   textures, and a program store that takes programs of any size: the one
   before had fixed 2 KiB places, and slice 1's largest program is 3.4 KiB.
   Then the DDI 8 bit. The core publishes Q8W8V8U8 and V8U8 with
   `draw_shader`, so those are here too. It would claim cube maps as well, so
   `cube_textures_off` is set until slice 3. Gate: `V9XD32` on the card,
   3DMark 2001 SE, then Max Payne and Hitman 2 as the owner
   [describes them](../issues/2026-12-28-rtx3080-first-games-faults.md).
   **Done 2026-12-29, boot 60:** V9XD32 passes, its 20-odd shader programs
   within a colour step or two of the reference interpreter
   ([report](../probe/ga102-dx8-2026-12-29/boot60-V9XD32.txt)). Max Payne
   draws right; Hitman 2's menu and save are the owner's to look at.
   3DMark 2001 SE runs through, 5,984, without Nature and the plain pixel
   shader test, which it calls unsupported.
3. **Texture kinds.** Cubes tiled as six layers, L6V5U5, L16, border colour,
   anisotropy and level bias. Gate: V9XD32's cube programs, and 3DMark 2001
   SE's Nature.
   **Done 2026-12-29, boot 64**
   ([record](../decisions/2026-12-29-ga102-cube-maps-and-samplers.md)): cubes
   and samplers exact, Nature runs, 7,007. L6V5U5 is withdrawn, and L16 waits
   for DirectX 9 to be tried.
4. **Stencil and alpha targets.** Z24S8 in place of the float Z for a 32-bit
   buffer, stencil state, two-sided stencil; alpha kept in a 32-bit target.
   **Done 2026-12-29, boot 67**
   ([record](../decisions/2026-12-29-ga102-stencil-and-alpha-targets.md)):
   V9XD32's stencil row and a new alpha row exact, 3DMark 2001 SE as before,
   7,003. Two-sided stencil waits for DirectX 9 to be tried.
5. **DirectX 9 with pixel shaders 2.0.** Encoder additions first, each held to
   both Mesa encoders: fraction, derivatives, explicit level and bias beside a
   third coordinate, depth output. Then 1.4 and 2.0, volumes, `ddi9`.
   **Done 2026-12-29, boot 70**
   ([record](../decisions/2026-12-29-ga102-directx9.md)): V9XD9 passes whole.
   Derivatives and an explicit level are 3.0's and wait for slice 6.
6. **Pixel shaders 3.0.** Branches in the encoder, or the shader's flow
   control turned into predicates; vPos and vFace.
   **Done 2026-12-30, boot 92**
   ([record](../decisions/2026-12-30-ga102-pixel-shaders-3.md)): both, the
   predicates for the pixels and the branches for whole groups of them. V9XD9
   passes with 3.0 claimed, on the first run.
7. **Float formats.** Textures and targets, 16 and 32 bits a channel.
   **Done 2026-12-30, boot 96**
   ([record](../decisions/2026-12-30-ga102-float-formats.md)): all six, and
   targets larger than a slot take several. V9XD9 passes on the first run.
   No game that uses them has been run.
8. **Vertices on the chip.** Indexed draws from the pool, then vertex shaders
   and T&L. **DirectX 9 done 2026-12-30, boot 98**
   ([record](../decisions/2026-12-30-ga102-vertices-on-the-chip.md)): shaders
   1.1 and 2.0 and the fixed function, pixel for pixel the runtime's own.
   Portal, which
   [crashed in the runtime's vertices](../issues/2026-12-30-rtx3080-portal-crashes-in-the-runtimes-vertices.md),
   starts. **DirectX 7 and 8 the same day, boot 99**
   ([record](../decisions/2026-12-30-ga102-directx-7-and-8-vertices-on-the-chip.md)).
   Not done: buffers that stay on the card.

## Not known

- Whether this chip's cube lookup divides by the largest coordinate. The
  GeForce 210's does not. The translator divides, which is right either way.
- How a program store that starts over behaves under a game that makes more
  shaders than it holds.
- How DirectX 9 games beyond Half-Life 2 do.
