# GF108 copy engine on M-WR8B90: fills and copies byte-exact on nouveau's microcode

Date: 2026-12-31

Status: **[The plan](../plans/nvidia-gf108-gt630.md)'s Phase 3 ran from a
probe. The driver does not use the engine yet.** Its gate is met: exact
copies, 10,000 submissions, and a clean restart (boot 41 to 42).

Machine: M-WR8B90 (remote help), GeForce GT 630 `10DE:0F00` rev A1, i7-3770,
Windows 98 SE, boot 41, the `nvidia` driver of 2026-12-28 at 640x480x8.

Tool: `V9XGFCH.EXE` with `GFCH.VXD` (`scripts/build-gf108-channel-probe.ps1`),
builds `gfch1` to `gfch10`, from a dirty tree; the sources of `gfch10` are
those committed with this record. Evidence:
[gf108-copy-engine-2026-12-31](../probe/gf108-copy-engine-2026-12-31/).

## Result (`gfch10`)

| Stage | Result |
|---|---|
| BAR1 + 96 MiB is video memory 96 MiB | yes, both ways against PRAMIN |
| BAR1 through our page table, 4 KiB pages | 1,048,576 words read, none wrong |
| Microcode loaded | 384 code and 138 data words read back right |
| Host unit writes a semaphore | yes |
| 13 fills and copies, 8/16/32 bpp, 5 overlapping | every byte of the 64 KiB surface right |
| 10,000 submissions, fills and copies in turn | no timeout, both surfaces right |
| Stop, build again, all 13 again, stop | right |

The whole sequence ran six times, five on boot 41 and once on boot 42 after an
agent `reset`; all six complete. 10,000 submissions took
170 to 174 ms, **17 us each** for a 16x16 32 bpp operation sent and waited for
alone. No fault, scheduler error or register ring error was flagged.

Interrupts stayed off at the top (`000140h` = 0) throughout.

## Against the CPU

Engine: the card's clock, 32 bpp, one operation at a time. CPU: `V9XDDTM`, the
same boot, DirectDraw off-screen surfaces under the installed driver, at 8 bpp
because the desktop was. So the CPU's areas hold a quarter of the bytes.

| Operation | 64x64 | 256x256 | 512x512 | Rate at 512 |
|---|---:|---:|---:|---:|
| Copy in video memory, engine | 31 us | 264 us | 1,053 us | about 1,000 MB/s |
| Copy in video memory, CPU | 6,476 us | 133,165 us | 578,555 us | 0.45 MB/s |
| Fill, engine | 31 us | 259 us | 988 us | about 1,060 MB/s |
| Fill, CPU | 28 us | 100 us | 162 us | about 1,620 MB/s |

**The engine is for copies. The CPU fills faster**, at the clocks the BIOS
leaves; the memory clock is 324 MHz by nouveau's formula
([register probe](2026-12-27-gf108-register-probe.md)). The CPU's 512x512 copy
is one call, its 256x256 two.

## What it needed that nouveau's sources did not make plain

1. **Small pages.** Video memory reached through a 64 KiB large page is laid
   out differently from the same memory through BAR1 without a table. In every
   large page the first KiB was in place and offset `400h` showed the memory
   of `1000h`: 981,634 words wrong of about a million (`gfch6-map.ini`). With
   4 KiB pages none is wrong (`gfch7-map.ini`). A surface the display or the
   CPU reads plainly must be mapped with small pages.
2. **An engine number for the channel.** nouveau starts a channel on engine
   1Fh, none (`003004h` = `001F0001h`). The host then put it on engine 0,
   graphics, which is off here, and it stayed pending (`10000101h`).
   Started as `00040001h`, copy engine 0, it ran.
3. **An engine number in the class word.** `90B5h` alone sent the subchannel
   to engine 0 (`0400A8h` = `1F1F1F00h`). `000490B5h` is right. nouveau has it
   in `nouveau_bo.c`; I had read the 4 there as the subchannel.
4. **The processor starts with its first channel.** With nouveau's "block on
   FIFO" its control register reads `12h`, start asked and halted, until then.
   Started without the block, the microcode ran at once.

Points 2 and 3 are likely hidden in nouveau by its graphics engine always
being up; that is an inference.

## Tried and dropped

- *The host misses GP_PUT because BAR1 has no page table.* I turned a table on
  for this. The channel was already pending on engine 0 before GP_PUT was
  written, so the failures never tested it. With point 2 fixed and no table,
  the host and all 13 fills and copies are right
  (`gfch10-boot42-latetable.ini`). **The driver can leave BAR1 as the BIOS
  has it.**
- *Reads just after the table was switched on overtake the switch.* The same
  wrong word came back with nouveau's two flushes added. It was point 1.
- *The runlist event must be acknowledged first.* No change.

A fault of the probe's own: in `gfch1` the check that the microcode had
started read its result after another list had replaced it, and passed.

## The display

A register capture after the runs matches the one of 2026-12-27 in every host
unit, clock and page table register. What differs is the timer, the
temperature (44 degrees, 42 before), four words of display state that hold
counters or noise, and the scaler's source size, which follows the mode. The
owner has not said what the monitor showed; it may have been off.

## Checked before the card

- The builder's host tests (`tests/host/test_gf108_chan.c`).
- `/selftest` against a model of the card, with four planted faults caught.
  The model reads the same sources as the builder: it had points 1 to 3 wrong
  too.
- The VxD's own op executor, assembled for this machine and run against plain
  memory (`-VxdTest`): the registers it accepts, its refusals, its bounds.

## Not covered

- The driver. Copies to and from system memory. Any other GF108.
- Whether the microcode may ship in the package: nouveau's, MIT, Red Hat's
  notice. It is in the source tree and the probe. That is the plan's
  decision 2 and is Michael's.
- Higher clocks.
