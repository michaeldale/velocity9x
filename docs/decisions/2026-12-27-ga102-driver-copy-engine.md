# The RTX 3080's copy engine in the driver

Date: 2026-12-27
Machine: M-Y594FB (remote help), GeForce RTX 3080 `10DE:2216`.
[Plan](../plans/nvidia-ga102-rtx3080.md), Phase 3.
[The probe's record](2026-12-27-ga102-copy-engine.md) has the hardware
facts this rests on.

**The driver has not run on the card.** What follows is the design and
what was checked without one.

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
of the budget: the next NVIDIA row has to move something first. The
converted 16 bpp
modes, until now only in `vbe`, are compiled into `nvidia` too. They are
offered only where the BIOS has no 16 bpp mode of its own, so the other
NVIDIA cards should see no change; none of them has run this build.

## Checked without the card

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
