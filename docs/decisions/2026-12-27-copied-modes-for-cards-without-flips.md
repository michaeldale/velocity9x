# Copied modes: full-screen frames on cards without flips

Date: 2026-12-27
Machines: VMware 26 guest (`vbe` package), M-Y594FB (GeForce RTX 3080
`10DE:2216`, `nvidia` package, boot 11). Build `copy1`, from the tree this
record is committed with.

**Why.** Where the driver cannot move the display start it declines a flip,
and DirectDraw then exchanges the two buffers' addresses and shows nothing:
the screen gets every other frame, while it is being drawn
([issue](../issues/2026-12-15-declined-flips-show-every-other-frame.md)).
Road Rash's race flickered on the RTX 3080 that way
([record](2026-12-27-ga102-driver-copy-engine.md)).

## Design

The converted 16 bpp modes already had the answer: DirectDraw's video
memory is a locked block of system memory, and the HAL writes a page to the
screen at each flip. A copied mode is the same with one depth on both sides.

- **Where.** The `vbe` family and the RTX 3080's row
  (`V9X_HW16_SCREEN_SHADOW_COPY`), in every mode except the one Windows
  started in. The desktop keeps its video memory, and on the RTX 3080 its
  copy engine.
- **Memory.** At most a quarter of the machine's RAM and never more than
  16 MiB; 4 MiB where DPMI does not tell the RAM. The converted modes now
  follow the same limit. Without room for the screen and one back buffer
  the mode works as before, flips declined. The block is kept after the
  mode ends, because programs may hold pointers into it.
- **The copy engine** stands aside in these modes, as in the converted ones.

## Measured

VMware guest, `V9XFRNT` (it now takes a depth) with the picture captured by
the host, not read back in the guest:

| Mode | Every way of drawing, before a flip | After 101 flips, second page | 101 flips |
|---|---|---|---:|
| 640x480x8 | exact | exact | 3.2 ms |
| 640x480x16 | exact | exact | 6.4 ms |
| 640x480x32 | exact | exact | 20.5 ms |
| 800x600x8 | exact | exact | 5.6 ms |

At 8 bpp "exact" allows for the 6-bit DAC. Before the change the second page
was never shown on this guest. In the desktop at 800x600x8 and x32
`V9XGDI` passed and `V9XBLTX` compared 93 operations each with no wrong
byte. At 32 bpp the host's picture and the guest's own differed in the mouse
pointer only. At 8 bpp the agent's screenshot shows the wallpaper's own
colours as black where the host's capture is right: a fault of the
screenshot, not of the screen.

RTX 3080: 101 of 101 flips handled at 640x480x8, 12.2 ms for all, no error
from any of the grid's calls. The owner saw the grid and
said it "seemed normal". `V9XDDTM` at
640x480x8, microseconds a call:

| 512x512 operation | Before | Copied mode |
|---|---:|---:|
| Lock and read | 70,174 | 74 |
| Video to system | 35,271 | 31 |
| Copy inside "video memory" | 22 (engine) | 57 |
| Fill | 19 (engine) | 42 |
| System to video | 126 | 30 |
| Lock and write | 107 | 80 |

Fills and copies lose the engine and stay under 0.1 ms. A program that reads
its frame back gains about 900 times.

## Road Rash

Boot 11, the owner playing: "gameplay was butter smooth with no
graphical glitches. No problems encountered." On the build before, the
dashboard flickered and the frame rate was "incredibly low".

| | Before (boot 10) | Copied modes (boot 11) |
|---|---:|---:|
| Flips handled | 0 | 12,805 |
| Flips declined | 334 | 0 |
| Back-buffer locks | 662 | 25,604 |

Two locks a flip, before and after, and about 38 times the frames, in a
session no longer than the first (at most 5 minutes against about 6). So
the slowness was the frame's place in video memory; the locks fit the
CPU's slow reads there, which were not timed in the game. The driver's
report read `ScreenShadow=copy` while the game ran, so it was in a copied
mode and not a converted one at that moment; its size and depth were not
captured. The desktop came back at 1024x768x32, no fault file.

## Limits

- A program that runs in the mode the desktop started in is not covered: it
  still gets declined flips on `vbe`. The RTX 3080 flips in hardware there
  since later the same day ([record](2026-12-27-ga102-hardware-flips.md)).
- Changing the desktop's mode in Display Properties makes the new one a
  copied mode until the next start, so the RTX 3080's copy engine is idle
  there.
- A flip is shown at once, not at the vertical retrace: it can tear, and a
  program that relies on flips for its speed runs unpaced.
- The `vm` family without 3D declines flips as before.
- No other card on `vbe` has run this build. Hardware without much RAM
  gets less surface memory in these modes than the card has.

## Checked

Host tests for the block's limit, the room for a back buffer and the
same-depth copy, written first and seen to fail; the full gate over all nine
families.
