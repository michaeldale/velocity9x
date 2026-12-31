# GF108 graphics engine on M-WR8B90: starts on nouveau's microcode, 2D fills and copies byte-exact

Date: 2026-12-31

Status: **[The plan](../plans/nvidia-gf108-gt630.md)'s Phase 4 ran from a
probe.** The driver uses the engine since the same day
([record](2026-12-31-gf108-driver-2d.md)). Of the gate, FECS reports
its context size and fills, copies and overlapping copies are exact. V9XDDP
on this engine and an hour of desktop wait for the driver.

Machine: M-WR8B90 (remote help), GeForce GT 630 `10DE:0F00` rev A1, i7-3770,
Windows 98 SE, boots 44 and 45, the `nvidia` driver `gf108-3b2`
([record](2026-12-31-gf108-driver-copies.md)) at 640x480x8.

Tool: `V9XGFCH.EXE /2d` with `GFCH.VXD`
(`scripts/build-gf108-channel-probe.ps1`), builds `gfch-2d1` to `gfch-2d7`,
from a dirty tree. Evidence:
[gf108-graphics-engine-2026-12-31](../probe/gf108-graphics-engine-2026-12-31/).

## Result (`gfch-2d7`)

| Stage | Result |
|---|---|
| Units | 1 cluster, 2 shader units, 1 ROP unit |
| Microcode | FECS and GPCCS, code and data read back right |
| FECS | starts, a channel's state is 89,088 bytes |
| First drawing state | made and saved by FECS, about 15,750 words not zero |
| Channel on the graphics engine | runs; the host waits for idle and writes a semaphore |
| 13 fills and copies through class 902Dh, 8/16/32 bpp, 5 overlapping | every byte of the 64 KiB surface right |
| 10,000 submissions, fills and copies in turn | no timeout, both surfaces right |
| Everything off, all of it again from nothing | right |

Three full runs, two on boot 44 and one first thing on boot 45 after an agent
`reset`: all complete, no wrong byte. The PC never stopped, in the failed
runs either. The class does overlapping copies itself, in all directions
tried; the copy engine needs a detour through a second buffer.

On boot 45 V9XBLTX `/random:10` passes before and after a run, so the
installed driver finds its copy channel gone and builds it again.

## Speed

One operation at a time, sent and waited for, 32 bpp, by the card's clock.
The other columns are from the
[copy engine's record](2026-12-31-gf108-copy-engine.md); the CPU's are at
8 bpp, a quarter of the bytes.

| Operation | 64x64 | 256x256 | 512x512 | Copy engine, 512 | CPU, 512 at 8 bpp |
|---|---:|---:|---:|---:|---:|
| Copy | 15 us | 92 us | 337 us | 1,053 us | 578,555 us |
| Fill | 13 us | 89 us | 332 us | 988 us | 162 us |

About three times the copy engine, 3.1 GB/s. Byte for byte its fill is about
twice the CPU's, so **on this engine fills are worth sending too**, which on
the copy engine they were not. (Only as 32 bpp pixels: at 8 bpp it takes as
long for a quarter of the bytes, which the driver's record found.) 10,000 16x16 operations took 96 ms, 9.6 us
each; the copy engine 17.

## What it needed

1. **One more unit switched on: `000200h` bit 27.** The BIOS leaves it off.
   Without it FECS stops in its own start: its trace register (`40981Ch` = 9)
   says it waits for the context strands, and `400500h` reads 0 whatever is
   written. nouveau never meets this, because it writes all ones to
   `000200h`. That added six units here: bits 1, 7, 15, 17, 27 and 28. With
   bit 27 alone FECS starts; with 28 alone, or with 1, 7, 15 and 17, it does
   not. envytools' table names bit 27 PFFB; what it does is not known to us.
2. **Never read `409504h`**, FECS's command register. One read and every
   register of FECS answers 0 until graphics is reset. The first build's
   status report did that and broke the start after it. GFCH.VXD now refuses
   the read.
3. **`502608h` holds more than the count.** It reads `00040002h` for 2
   shader units. nouveau keeps the low byte; the first build did not, and
   stopped.
4. **A8R8G8B8 (CFh), not X8R8G8B8 (E6h), at 32 bpp.** The latter writes the
   top byte as 0. DirectDraw expects all 32 bits.

## The port, and how it was checked first

`src/chipsets/nvidia/gf108/gf108_gr.c` is nouveau's start-up for this one
chip. Before it ran on the card, nouveau's own functions were made plain C on
the build machine and both ran against the same made-up register file: **4,914
writes, the same addresses, values and order**, and 4,899 for a chip with one
shader unit. The digest of nouveau's writes is in
`tests/host/test_gf108_gr.c`. Left out on purpose: two calls nouveau makes
with empty lists, which write a list entry the microcode does not read and
switch a mode on and off. The conversion script is not kept in the tree.

The self-test runs the whole sequence against a model, with six planted
faults, all caught. The model did not know points 1 to 4; it does now for 1
and 4.

## Theories the runs ended

- *The microcode does not arrive.* It did; the status report had made FECS
  deaf (point 2).
- *Losing contact is a matter of time, or of power saving.* The units'
  register answered after each of ten other reads and a 100,000-read pause,
  and not after `409504h`.
- *The write to `419AC0h` that the register ring reports as failed is the
  cause.* It is a result of point 1. The ring keeps the last failed address:
  it was still there in boot 44's good runs, and on boot 45, where only a good
  run had been made, there is none.

## Not done

- The driver. Its fills, copies, GDI and DirectDraw still go where they went.
- Anyone looking at the monitor. The probe draws off screen.
- nouveau's start of the second-level cache and the table of clear values:
  not needed for this, perhaps for compressed surfaces.
- Clocks. These are the BIOS's.
