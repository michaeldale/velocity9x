# Direct3D, OpenGL and Glide draw on VMware's SVGA3D

Date: 2026-12-15. Plan: [vm family](../plans/vm-family.md), Phase 5b to 5d.
Machine: the VMware Workstation 26 Windows 98 SE guest, 512 MiB, 16 MiB of
video memory, 1024x768x32 desktop, boots 33 to 36, dirty builds on
`583debeb`. Reports and captures:
[vm-phase5-2026-12-15](../probe/vm-phase5-2026-12-15/) (`engine-*`).

## What was built

- **A new engine type, `VM_SVGA3D`.** The 16-bit driver claims it once
  VMware says it has 3D and the block of guest RAM is there. With no choice
  recorded in `SYSTEM.INI`, hardware is then the default; every other `vm`
  guest keeps the software rasterizer (`V9X_D3D_PREFER_CHIP`).
- **`engines\eng_svga.c`**: the FIFO, batches ending in a fence, the four
  object tables, the context and a ring of vertices. Made anew after a mode
  set.
- **`d3d\d3d_svga.c`**: a host surface beside each DirectDraw surface that
  Direct3D uses, copied up when the application wrote it and back when the
  CPU is about to look. Render targets and Z buffers are cleared on the
  host. A Z buffer goes back only when it is locked.
- **`d3d\d3d_svga_map.c`**: the draw to fixed-function states, host-tested.

## Results

| Probe | Result |
| --- | --- |
| V9XD32, 32 bpp, Z16 | PASS, `Failures=0`, flat fills `EXACT` |
| V9XD32 `/bpp16`, `/z24`, `/ddi5`, `/ddi6`, `/ddi7`, `/ddi8` | PASS, `Failures=0` each |
| Its stencil test (T24) | PASS |
| V9XGLP (OpenGL) | PASS, lighting 48 of 48 |
| V9XGLIDP (Glide 2) | PASS, 0 failures |
| V9XDDP texture positions | every offset tried reads the 16 columns and rows in order |

V9XD32 skips what the engine does not claim: mipmaps (T21), two texture
stages (T12), T&L (T18) and pixel shaders (T19). V9XR3DP's textured scissor
row is refused, as that probe hands the engine a CPU texture.

The host shows it too: `engine-gl-host-capture-boot35.png` is `vmrun
captureScreen`'s picture of the OpenGL probe's textured triangle.

## What the guest disputed

1. **X8R8G8B8 targets are wrong for this driver.** On boot 33 every 32 bpp
   comparison failed on the unused byte alone: the host gives `FFh` there
   where the application had 0. Targets are A8R8G8B8 with alpha writes off,
   and destination alpha is stated as one. A texture without alpha takes its
   one from the texture factor.
2. **A declined flip does not present.** The Phase 3 record assumed
   DirectDraw copies the frame when the driver declines a flip. With
   V9XDDP `/hold`, red stayed on the host's screen through the blue hold:
   DirectDraw exchanges the buffers' addresses and copies nothing, so every
   other frame is never seen. The engine now takes the flip and copies the
   frame to the visible page; red and blue each show for their hold (boot
   36). See [the issue](../issues/2026-12-15-declined-flips-show-every-other-frame.md)
   for what that leaves.

## Not known

- A game. 3DMark 99 MAX is the one real program run (below).
- A DOS box or a resolution change in the middle of a 3D program.
- Fog through `SVGA3D_FOGFUNC_PER_VERTEX` is right on T20's two quads; no
  scene was looked at.
- What happens when the block is full: the oldest surface is written back
  and dropped, a path no run reached.
- QEMU and VirtualBox, with this build.

## 3DMark 99 MAX

Default benchmark, 800x600x16, Z16, triple buffer, on boots 38 and 39. Both
runs completed: 24,774 and 24,613 3DMarks, recorded and not compared. The
host's screen was captured every few seconds; the race, the first-person
level, the fill and texture tests to 32 MB and the 3-pass bump map look
right by eye (`engine-3dmark99-sheet.png`).

V9XTRACE after the second run
(`engine-3dmark99-V9XSNA-boot39.INI`): 3,915,617 draws, 59,016,230
triangles, none refused, dropped or unrenderable, 80,795 flips taken and
none declined, no idle timeout. On boot 38 `FlipHandled` read 0: the
engine's flips were not counted, which the second build corrects.

3DMark skips the 2-pass and 1-pass bump maps ("Not supported by hardware"),
which fits the one texture stage the engine claims. Distant track is
aliased in the race's captures, as expected with level 0 alone sampled.

## Mipmaps and two texture stages (boot 40)

Added the same day. A texture's chain is one host surface, its levels
packed one after another in the copy, found by following DirectDraw's
attachments at each draw; a write to any level sends the whole chain again.
A two-stage draw binds both textures and carries the second pair after each
vertex.

| Probe | Result |
| --- | --- |
| V9XD32 default, `/bpp16`, `/z24`, `/ddi6`, `/ddi7` | PASS; T21 (mipmaps), T12 and T13's two-unit run pass where they were skipped |
| V9XGLP's multitexture and mip rows | every check reads right |
| V9XGLIDP | PASS |
| 3DMark 99 MAX | completes, 34,900; 4,023,216 draws, none refused; the 2-pass bump map runs and looks right by eye |

3DMark still skips the 1-pass bump map. What it asks for was not looked
at. Doubled modulation (MODULATE2X) is not claimed, as no probe here draws
it, and a colour-keyed draw with two textures is refused.

Reports: `engine-mips-*` in the probe folder.

## With 3D turned off in the virtual machine

The same build with `mks.enable3d = "FALSE"`: `Vm3D=no-device`,
`VmPoolBytes=0`, `Direct3DMode=software`, V9XD32 PASS
(`engine-off-V9XD32.TXT`). Turned on again, `Vm3D=ready` and
`Direct3DMode=hardware` came back.
