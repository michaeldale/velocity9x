# A flip the driver declines shows every other frame only

Date: 2026-12-15. Found on the VMware 26 guest (boot 35, dirty build on
`583debeb`). Fixed there for the SVGA3D engine, and 2026-12-27 for the
`vbe` family and the RTX 3080 outside the desktop's own mode; open
elsewhere.

## What happens

`v9x_flip_body` declines a flip (`DDHAL_DRIVER_NOTHANDLED`) when the family
cannot move the display start, on the assumption that DirectDraw then
presents by its own copy. It does not. V9XDDP `/hold` fills the back buffer
red, flips, waits five seconds, fills it blue, flips and waits again; the
host was captured every two seconds:

| Build | During the red hold | During the blue hold |
| --- | --- | --- |
| Flip declined | red | **red** |
| Flip taken by copying (boot 36) | red | blue |

`FlipHr` was 0 throughout and 20 flips took 0 ms, less than 20 copies of a
640x480x16 frame need. So DirectDraw exchanges the two surfaces' addresses
and reports success. The screen always shows the page at offset 0, so it
gets every other frame, and gets it while it is being drawn.

Captures: `engine-flip-blue-hold-before.png` and `-after.png` in
[vm-phase5-2026-12-15](../probe/vm-phase5-2026-12-15/).

## Fixed: VMware with 3D

`v9x_d3d_svga_show` copies the frame to the visible page and the flip is
reported handled. A frame whose turn it is to be drawn in the visible page
is drawn on the host and arrives whole at the flip. A program that draws its
full-screen frames with the CPU still draws every other one in view, which
may flicker.

## Fixed: `vbe` and the RTX 3080, outside the desktop's own mode

2026-12-27: in every mode but the one Windows started in, DirectDraw's
video memory is a block of system memory and the driver copies the page
to the screen at each flip. On the VMware guest both pages of a flip
chain were shown exactly at 8, 16 and 32 bpp, captured by the host; on
the RTX 3080 Road Rash's race went from flickering, 334 of 334 flips
declined, to smooth by its owner's account, 12,805 handled
([record](../decisions/2026-12-27-copied-modes-for-cards-without-flips.md)).

## Open

- **`vbe` in the desktop's own mode,** or where a quarter of the RAM does
  not hold two pages: flips are declined as before. The RTX 3080 flips in
  hardware there ([record](../decisions/2026-12-27-ga102-hardware-flips.md)).
- **VMware with 3D turned off, or with the software rasterizer chosen:** no
  engine, so flips are still declined. Every full-screen flipping program
  there is affected.
- **Every other family without a display-start control** takes the same
  path. Measured on `vbe` 2026-12-27 before its fix, VMware
  guest: after 101 flips the second page was never shown
  ([record](../decisions/2026-12-27-vbe-converted-16bpp-modes.md)). That
  package's converted 16 bpp modes do not have the fault. Seen in a game
  on the RTX 3080 with the `nvidia` package the same day: Road Rash's race
  flickers, 334 flips of 334 declined
  ([record](../decisions/2026-12-27-ga102-driver-copy-engine.md)). The other
  families are not checked; for them this is read from the code.
- The [Haswell laptop's declined flips](2026-12-13-haswell-edp-flips-declined.md)
  fit this: `FlipDeclined=3297`, `DrawsIntoPresented=311108` and visible
  flicker. That record also says "DirectDraw's own copy".
- The 915GV of GitHub issue 56 fits it too: `FlipHandled=0`,
  `FlipDeclined=58466`, 46 % of draws into the page on screen, heavy flicker.
  Its flips were declined for a reason of their own, fixed 2026-12-16
  ([record](../decisions/2026-12-16-915gv-second-pipe-declined-every-flip.md)).
- V9XDDP's own `FlipPixelOk=0` had this in the Phase 3 reports. It also
  reads 0 where flips work (QEMU std), so it did not stand out.
- A copy for those cases needs somewhere other than the visible page for
  the program to draw in: the copied modes above are one way.
