# The GT 630's GDI stays on the CPU: the shadow beats what the engine could do

Date: 2026-12-31
Machine: M-WR8B90 (remote help), GeForce GT 630 `10DE:0F00`, i7-3770,
Windows 98 SE, boots 47 and 48, driver `gf108-4a2`
([record](2026-12-31-gf108-driver-2d.md)).
[Plan](../plans/nvidia-gf108-gt630.md), Phase 4.

**GDI was to move to the graphics engine, as on the GeForce 210. Measured
first, that would make this desktop slower, so it is not built.** Phase 4
closes without it.

## Why the question is open here

The GeForce 210's GDI draws in video memory, where a screen copy is a CPU
read through BAR1, and its engine takes those
([record](2026-11-15-gt218-gdi-engine-at-logon.md)). The GT 630's GDI draws in
the screen shadow, a copy of the desktop in system memory, and what changed
is copied out. An engine draws in video memory, behind the shadow. So either
the shadow goes, or both are drawn and kept alike.

## Measured

`V9XGDIT` (`4ba338f8e`), 640x480, microseconds a call. Shadow off is
`C:\V9XDIAG\NOSHADOW.TXT`; the same boot, driver and tool. GDI is the CPU's in
both. Evidence:
[gf108-gdi-2026-12-31](../probe/gf108-gdi-2026-12-31/).

| Call | On, 8 | Off, 8 | On, 16 | Off, 16 | On, 32 | Off, 32 |
|---|---:|---:|---:|---:|---:|---:|
| Screen copy 256x256 | 59 | 68,222 | 128 | 75,444 | 170 | 134,400 |
| Destination invert 256x256 | 91 | 65,600 | 105 | 130,600 | 212 | 256,666 |
| Solid-brush XOR 256x256 | 124 | 67,888 | 104 | 132,600 | 235 | 265,000 |
| Halftone drag outline | 79 | 10,344 | 73 | 11,576 | 93 | 21,379 |
| Screen to memory 256x256 | 62 | 24,600 | 109 | 44,928 | 198 | 89,571 |
| Stock icon 32x32 | 87 | 2,917 | 47 | 4,108 | 91 | 7,960 |
| Solid fill 256x256 | 41 | 24 | 114 | 51 | 168 | 100 |
| Halftone fill 256x256 | 44 | 25 | 116 | 51 | 198 | 95 |
| DDB upload 256x256 | 67 | 24 | 108 | 53 | 191 | 101 |
| 32-bit DIB upload 256x256 | 284 | 162 | 238 | 85 | 166 | 107 |
| Opaque text | 36 | 23 | 36 | 19 | 41 | 22 |
| Transparent text | 42 | 30 | 33 | 36 | 34 | 37 |
| 32 lines | 1,027 | 359 | 988 | 347 | 1,812 | 394 |

Without the shadow every call that reads the screen costs 34 to 1,275 times
as much. Most calls that only write cost about half.

## What follows

- **Without the shadow, with the engine: no.** The GDI arm the GeForce 210
  and FX 5200 share does fills and copies. It would mend the first row and
  leave inverts, XOR, drag outlines, reads into memory, which menus and window
  moves use, and icons where the "off" columns have them. The last of them,
  reading into memory, no drawing engine mends without a way to write system
  memory.
- **With the shadow, with the engine: too little.** The CPU has to draw in
  the shadow all the same. The engine could only take over the copy out,
  which costs about what the "off" upload does: 24, 53 and 101 us for 256x256
  at 8, 16 and 32 bpp. Its own copy takes 22 to 85 us, and handing it over
  is not free. At best a 256x256 copy at 32 bpp goes from 170 us to about
  half, which nobody sees. In return two pictures of the desktop have to stay
  alike under the cursor, clipping and every call that declines. This is
  worked out from the table, not built and timed.

If GDI here is to be faster, the "on" column points at the shadow's own cost:
writes take twice as long as straight to the screen, and 32 lines nearly five
times at 32 bpp. That is the shadow's code, for every card that has it, not
this engine.

## The desktop's hour

The rest of the phase's gate, on boot 48.

28 rounds from 12:13 to 13:14, each in the next of 640x480x8, 800x600x16,
1024x768x32 and 800x600x8: a mode change, `V9XDDP`, `V9XBLTX`, `V9XGDIT`,
`V9XGDI /auto`, `V9XDDTM`, every third round `V9XD32`, then 20 idle seconds.

| | Result |
|---|---|
| `V9XDDP` | COMPLETE, 28 of 28 |
| `V9XBLTX` | PASS, no wrong byte, 28 of 28 |
| `V9XGDI /auto`, `V9XMSW` | PASS, 28 of 28 each |
| `V9XD32` | T16's DXT step fails, 3 of 3 failures, 9 of 9, as before |
| Flips | 680 handled, 0 declined |
| Engine | one start through 138 Enables, no timeout, no fault file |
| `V9XDDTM` 512x512 at 8 bpp, first round and last | fill 83 and 83 us, copy 85 and 85 |

The 16-bit side counted 1,183,435 blits. The HAL's own count, from which the
engine's share is read, stood at 3,787, 3,731 of them the engine's; it matched
the 16-bit one in earlier runs, and why it did not here was not looked into.
The last timings are the engine's speed.

## Not done

- A person's look at the monitor, and a game.
- A full-screen DOS box.
- The FX 5200 also keeps its shadow and has its GDI arm off because of it;
  whether this answer holds there was not asked. It reads its
  memory at 4.4 MB/s, this card at about 2.8.
