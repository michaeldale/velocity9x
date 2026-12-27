# The RTX 3080's copy engine in the driver

Date: 2026-12-27
Machine: M-Y594FB (remote help), GeForce RTX 3080 `10DE:2216`.
[Plan](../plans/nvidia-ga102-rtx3080.md), Phase 3.
[The probe's record](2026-12-27-ga102-copy-engine.md) has the hardware
facts this rests on.

**It works on the card.** 458 DirectDraw fills and copies compared byte for
byte, none wrong; a copy inside video memory of 512x512 at 32 bpp takes
0.07 ms where the CPU takes 352 ms. The first game, Road Rash, shows
right menus and videos, but its race flickers and is very slow; fixed the
same day by [copied modes](2026-12-27-copied-modes-for-cards-without-flips.md). The
package has not been installed through its INF.

## On the card

Boots 6 and 7, 2026-12-27, build `ga102d1`: the three `nvidia` driver files
put in place of the `vbe` package's, over the `vbe` package's INF and
registry. Built from the tree as committed in `b43c783b`. The PC sat at
its Windows logon box on boot 6, which the tests did not need. Evidence:
[ga102-driver-2026-12-27](../probe/ga102-driver-2026-12-27/).

`V9XBLTX.EXE` compares every byte of the surface after each operation, a
third of the random ones and eleven fixed ones copying a surface onto
itself:

| Desktop | Operations | Wrong bytes |
|---|---:|---:|
| 1024x768x32 | 113 + 73 | 0 |
| 800x600x32 | 68 | 0 |
| 1920x1080x32 | 68 | 0 |
| 1024x768x8 | 68 | 0 |
| 1024x768x32, boot 7 | 68 | 0 |

The snapshot after `V9XDDTM` and during `V9XBLTX` shows every one of 77,741
blits done by the engine (the two counters are 16-bit and read 12,205
both), one channel start, no timeout. The one start then lasted through
seven more mode sets and several programs, so no mode set on this card
cleared the channel's memory. Boot 7 followed a `reset` with the channel
left running.

`V9XDDTM.EXE`, microseconds a call, 32 bpp:

| Operation | 64x64 | 256x256 | 512x512 |
|---|---:|---:|---:|
| Fill, `vbe` (CPU) | 9.6 | 84 | 322 |
| Fill, engine | 11.6 | 19 | 71 |
| Copy inside video memory, `vbe` (CPU) | 5,520 | 95,278 | 352,358 |
| Copy inside video memory, engine | 11.6 | 20 | 72 |
| System to video, `vbe` | 12 | 110 | 428 |
| System to video, `nvidia` (CPU too) | 20 | 118 | 440 |
| Lock and write, `vbe` | 11 | 84 | 321 |
| Lock and write, `nvidia` (CPU too) | 16 | 99 | 329 |

What the CPU still draws costs 6 to 15 us more a call. The likely cause
is the check that the engine is idle, a few reads across the bus; that
was not measured on its own. Small fills pay 2 us. Reading video memory by the CPU is as slow as
before.

The converted 16 bpp modes work in this package: `V9XFRNT` drew its
grids with no error at 640x480 and flipped in 0.83 ms, the CPU's figure
from `vbe`; its eight blits are the only ones the engine did not do. Nobody
was watching the screen. `V9XGDI` passed. The fix that keeps the 5:5:5
hook off this card's registers held (`PramdacGeneralBefore555=0`).

The PC went back to its `vbe` files afterwards, on boot 8, because its
owner swaps cards and `vbe` starts on any of them.

### Road Rash, boot 10

The same driver files again, the owner playing. Road Rash (the Windows
version, DirectDraw) ran for about six minutes and exited with code 0; no
engine timeout, no fault file, and the desktop came back at 1024x768x32.

What the owner saw: menus and videos fine; in the race the dashboard
flickers on and off, there is slight corruption elsewhere, and the frame
rate is "incredibly low". They closed the game themselves.

| Snapshot | Mode | Blits | By the engine | Flips |
|---|---|---:|---:|---:|
| 45 s after the game attached | 640x480x16 | 8 | 0 | 0 |
| 4.5 min | 640x480x16 | 2,844 | 2,414 | 334 |
| after it closed | 1024x768x32 | 3,271 | 2,414 | 334 |

The engine stands aside in the converted 16 bpp modes, so its 2,414 blits
were in another mode. Two more mode sets fall between the first two
snapshots, which fits a visit to one and back; 8 bpp is the likely one,
but no snapshot caught it. That it was the race is inferred: it is the
part that looked wrong, and the only part with flips the driver declined.

**The flicker** fits a known fault. All 334 flips were declined
(`FlipDeclined=334`, `FlipHandled=0`), and DirectDraw then exchanges the
buffers' addresses and shows nothing new, so the screen gets every other
frame while it is being drawn
([issue](../issues/2026-12-15-declined-flips-show-every-other-frame.md)).
The converted 16 bpp modes show their flips by copying and do not have
it. `vbe` declines flips the same way, so this is not new with the engine,
but the race was not run on `vbe` to compare.

**The slowness** is not explained by a measurement. The candidate: the
game locked the back buffer 662 times, that buffer is in video memory,
and the CPU reads video memory here at about 1 us a dword. A game that
blends or reads back its frame would crawl.

Not covered: a Have Disk install of the package and any other RTX 3080.

## Design

- **Memory.** The driver keeps the 16 MiB the VBE reports. The last 2 MiB
  hold the channel's structures, its method words and 1.9 MiB of scratch;
  DirectDraw's heap ends at 14 MiB. The engine's page directory maps those
  16 MiB and nothing else, so a wrong address faults and cannot reach the
  BIOS's data at 010E0000h. If the screen itself passes 14 MiB there is
  no engine.
- **Start.** The 32-bit HAL starts the channel at the first DirectDraw
  use, not the boot. It checks the chip, stops any channel left running,
  builds, starts, then fills and copies one line and reads it back. Any
  failure means the CPU draws, as under `vbe`.
- **Mode sets.** A VBE mode set may clear the memory it reports. The HAL
  checks two words of the structures and the runlist address before each
  use, and rebuilds if they are gone.
- **Overlap.** An overlapping copy goes through the scratch in bands of
  whole lines, ordered so that none overwrites a line still to be read.
- **Converted 16 bpp modes.** Their surfaces are in system memory, so the
  engine stands aside.
- **GDI** stays on the CPU, in the screen shadow.
- **Flips** and hardware Direct3D are not offered.

The 16-bit driver's main code segment was full. `mode.c` is no longer
linked into it (nothing called it), the rows' memory arithmetic moved to
the second segment, and the GF108 and GA102 rows use the Tesla rows'
write-combining function, which was the same code. That leaves 58 bytes
of the budget: the next NVIDIA row has to move something first.

The converted 16 bpp modes, until now only in `vbe`, are compiled into
`nvidia` too. They are offered only where the BIOS has no 16 bpp mode of its own, so the other
NVIDIA cards should see no change; none of them has run this build.

## Checked before the card

- Host tests: the page directory for this layout, the memory split, and
  the bands against `memmove` for eight moves at three scratch sizes.
- The HAL's engine module itself, compiled unchanged but for its wait
  bound, against the probe's model of the card on a second thread: 6,000
  random fills and copies at 8, 16 and 32 bpp, copies of nearly a whole
  1920x1080x32 screen onto itself in both directions, rectangles at and
  past the heap's end, memory cleared under a running channel, a second
  load of the DLL, a card that stops answering, and another chip, which
  got no register write. All 14 MiB of the heap matched each time. The
  model reads the same sources as the builder, so it cannot show a
  misreading of them. It was a scratch harness and is not in the tree.
