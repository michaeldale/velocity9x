# GA102 copy engine on M-Y594FB: fills and copies byte-exact, no firmware loaded

Date: 2026-12-27
Machine: M-Y594FB (remote help), GeForce RTX 3080 `10DE:2216` rev A1,
boots 4 and 5, the `vbe` package build `352ce2db` at 1024x768x32.

Tool: `V9XGACH.EXE` with `GACH.VXD`, build id `gach1`, built from a dirty
tree (the sources are those committed with this record).
[Plan](../plans/nvidia-ga102-rtx3080.md), Phase 3.

Evidence:
[ga102-copy-engine-2026-12-27](../probe/ga102-copy-engine-2026-12-27/).

## Result

The card runs a channel we build, on a copy engine, with the host unit and
engine as the BIOS left them. We loaded no firmware and enabled no
interrupt.

| Stage | Result |
|---|---|
| Registers take a CPU write | yes: three written, read back, restored |
| BAR1 + 128 MiB is video memory 128 MiB | yes, six places read back through PRAMIN |
| Runlist submitted, channel started | no wait timed out |
| Host unit writes a semaphore | yes, on the runlist's own doorbell (C00490h) |
| 13 fills and copies, 8/16/32 bpp, 5 overlapping | every byte of the 64 KiB surface right |
| 10,000 submissions, fills and copies in turn | no timeout, both surfaces right |
| Stop, build again, all 13 cases again, stop | right |

The full sequence ran six times, five on boot 4 and once on boot 5, after
a restart with `reset`; none failed. The 10,000 submissions took 79 to
81 ms:
**8 us each** for a 16x16 32 bpp operation, sent and waited for one at a
time, CPU writes included.

## Against the CPU

Same day, boot 5, 32 bpp. Engine: `V9XGACH /stop:speed`, build `gach2`,
one operation at a time, sent and waited for, timed by the card's clock.
CPU: DirectDraw between off-screen surfaces in the `vbe` package,
`V9XDDTM.EXE` (new, `scripts/build-ddraw-time-probe.ps1`). Microseconds:

| Operation | 64x64 | 256x256 | 512x512 |
|---|---:|---:|---:|
| Fill, engine | 9.5 | 26 | 79 |
| Fill, CPU | 9.6 | 84 | 322 |
| Copy inside video memory, engine | 9.9 | 27 | 80 |
| Copy inside video memory, CPU | 5,520 | 95,278 | 352,358 |
| System to video, CPU | 12 | 110 | 428 |
| Video to system, CPU | 2,234 | 32,735 | 131,054 |

The CPU reads this card's memory at about 1 us a dword, 4 MB/s, so a
copy inside video memory is 560 to 4,400 times faster on the engine. A
program that draws its frame in video memory and copies it to a window
pays that on every frame. Fills are even at 64x64 and 4 times faster at
512x512. **The driver's part is worth building, for DirectDraw first.**
The desktop itself draws in a system-memory shadow and does not read the
card, so it has less to gain.

## What it needed

All from nouveau (`fifo/ga100.c`, `gv100.c`, `mmu/vmmgp100.c`,
`vmmgv100.c`, `vmmtu102.c`) and NVIDIA's `clc56f.h` and `clc7b5.h`, and
right on the first run:

- runlist C00400h (copy engine 2, no graphics), channel 1, its table at
  C22000h, host unit 2 at 041000h;
- a page directory of four levels, the last mapping 2 MiB pages itself,
  covering only the test window. A wrong address faults instead of
  reaching the screen;
- an unprivileged channel: nouveau's privileged bits are not needed;
- the copy context at instance + 220h given a plain video memory address,
  since BAR2 has no page table. It is only used on a fault, which did not
  happen, so that address is untested;
- fills by the engine's remap constant, length in pixels.

An overlapping copy goes through scratch memory in one submission. The
engine's own order inside a copy was not measured.

## The display

A read-only register capture afterwards matches the one from before the
tests in every display register. The differences are the timer, 020460h
(thermal), the page-table flush status and four registers of runlist
C00400h, which stay as our last stop left them:

| Register | Before | After |
|---|---|---|
| C0048C | 0 | 1 |
| C00498 | 0 | 01000001 |
| C00500 (interrupt status, not enabled) | 0 | 30 |
| C00600 (engine status) | 06BE069F | 00010001 |

The owner watched three of the runs on boot 4 for this and reported no
flash, flicker or black screen.

## Checked before the card

- The builder's host tests.
- `/selftest`: the whole sequence against a model of the card that walks
  the runlist, page directory and ring from memory. Four planted faults
  (wrong pixel, stray byte, dead doorbell, ignored writes) are caught. The
  model reads the same sources as the builder, so it could not have shown a
  misreading of them.
- The VxD's object code in an emulator: 17 read and 13 write ranges
  accepted, 145 other requests or cards refused, no stray access.

## What is in use past the BIOS's 16 MiB

Boot 5, `V9XGACH /survey`, build `gach3`, read-only, the same desktop:
four dwords in every 4 KiB of the first 128 MiB
([ch-survey.ini](../probe/ga102-copy-engine-2026-12-27/ch-survey.ini)).
MiB 0 to 4 hold the desktop. MiB 5 to 15 read zero. MiB 16 has three
words that are not zero, the first at 010E0000h, where the BIOS points
the display's instance memory. MiB 17 to 127 read zero. So video memory
just past 16 MiB is not free, and the driver stays inside the 16. A
sample of four dwords can miss something small.

## Not covered

- Copies to and from system memory by the engine.
- The driver, which has its own
  [record](2026-12-27-ga102-driver-copy-engine.md).
- Any other GA102 card. The VxD insists on the addresses this one reported.
