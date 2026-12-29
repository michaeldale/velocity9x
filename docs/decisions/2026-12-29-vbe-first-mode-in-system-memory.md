# The vbe package's first mode in system memory: 3D at the desktop's size ten times as fast

2026-12-29, i5-4570 (HD 4600, Windows 98 SE) on the `vbe` package, build
`1c26adbfd`, boots 684 and 685. Step 2 of
[the plan](../plans/software-d3d-in-system-memory.md). Evidence:
[vbe-first-mode-4570-2026-12-29](../probe/vbe-first-mode-4570-2026-12-29/) and, for
3DMark, tag `vbe-first-copied` in
[soft-queue-census-4570](../probe/soft-queue-census-4570/).

## What changed

A copied mode was never used for the mode Windows started in. On `vbe` it now is,
decided by Michael for PCs with 128 MB of RAM or more: `v9x_convert_in_first_mode`
asks for 120 MiB as Windows reports it, since the BIOS and a chipset's video keep
some. The block, 16 MiB at most, stays locked while Windows runs. Smaller PCs, and
every other package, are as before. `C:\V9XDIAG\NOSHADOW.TXT` still turns it off.

## Measured, all in 1024x768x16, the mode Windows started in

| | Before | After |
|---|---|---|
| 3DMark 2000, cycles a pixel | 1,940 | 196 |
| ... pixels a second | 1.47 million | 13.99 million |
| ... draw calls a second | 44 | 483 |
| DirectDraw present into a window, average | 11.6 ms | 0.13 ms |
| OpenGL swap in a window, average | 11.4 ms | 0.14 ms |

"Before" is the same evening's `vbe-start` run for 3DMark and that morning's 1.13.1
check of this package on this PC for the presents. "After" matches the run in a
copied mode that was not the first (197 cycles, 13.92 million).

## Checked

- The release probes: no verdict differs from that morning's. V9XD32's T16 and
  V9XD9 fail as they did.
- V9XGDI `/auto` at 16 and 32 bpp, and again after a DOS box.
- 1024x768x16 to 800x600x16, 1024x768x32 and back, each a copied mode.
- V9XFRNT at 1024x768x16: every call succeeds, 101 flips in 21.8 ms.
- A full-screen DOS box and back: V9XGDI and V9XFBCMP pass and the desktop is whole
  **in memory only**. On a 1080p display it came back unscaled; see below.

## Not shown

- **On the display**, looked at the same evening through a 1080p capture (merged
  build `882c2e89d`, boot 687). The desktop, V9XFRNT's two grids and 3DMark 2000
  fill the screen and are placed right. Two faults:
  - After a full-screen DOS box the desktop was unscaled in the top left corner, with
    part of a second copy beside it. It is
    [the fault of 2026-11-18](../issues/2026-11-18-haswell-vga-1080p-pipe-source-left-at-native.md),
    which the `vbe` package has no repair for. Whether it happened before this change
    was not settled: with the capture unplugged the BIOS sets a true 1024x768 output
    and the fault cannot appear. The change writes no display register.
  - 3DMark's trees stood in black boxes. The CPU renderer ignored a texture's alpha
    in Direct3D, before this change too. Fixed the same evening
    ([record](2026-12-29-software-d3d-texture-alpha.md)).
- One PC. Nothing near the 128 MB bar has run it, and no small PC to show that it
  stays as it was; the rule there is host-tested only.
- **Less surface memory.** DirectDraw is offered the block, 16 MiB, where it had the
  32 MiB the BIOS reports here. A windowed program with many textures could run out
  sooner. Not tested; the plan's step 3.
- GDI's own speed on the desktop was not timed.

The PC's own driver, SYSTEM.INI and starting size were put back and match (boot 686).
