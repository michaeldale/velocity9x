# GeForce GT 630 (GF108): the 3D core at its rated clock, filters checked, and the monitor's 1440x900

Date: 2026-12-31. Machine: M-WR8B90 (GF108 10DE:0F00, BIOS 70.08.29.00.00,
i7-3770, Windows 98), boots 59 to 65. Evidence:
`docs/probe/gt630-clocks-filters-1440x900-2026-12-31/`. The last three parts of
Phase 6 of [the plan](../plans/nvidia-gf108-gt630.md). Before it:
[OpenGL, Glide and vertices](2026-12-31-gf108-opengl-glide-and-vertices.md).

## Result

| | Before | After |
|---|---|---|
| Core / shader clock | 405 / 810 MHz, 0.90 V | 810 / 1,620 MHz, 1.08 V |
| 3DMark 2001 SE, 1024x768x32, two frame grabs | 5002 | 5651 |
| Hottest reading in that run | not read | 63 C (46 idle) |
| Largest mode offered | 1280x800 | 1440x900 at 8, 16 and 32 bpp |
| What the display fetches at 1440x900 | - | 1440x900, not scaled |
| Bilinear, trilinear and no-mip pixels, 16 and 32 bpp | not tested | all right |

The later 3DMark run was also stopped ten times to read the temperature.
OpenGL, Glide (16 and 32 bpp) and V9XD32 at 32 bpp pass at the new clock, and
V9XD32 at 16 bpp fails T26 alone, as before. No engine timeout. Two frames were
looked at.

## The clock

**An earlier record is wrong here.** [The first probe](2026-12-27-gf108-register-probe.md)
read 810 MHz and called it the graphics clock. That clock is the shaders'; the
rest of the core runs at half of it (nouveau shows it over 2). The copy of the
BIOS at C0000h has lost its tables after start-up, so what the board is rated
for was not known.

The card keeps the whole image in video memory. `V9XNVG.EXE /bios` reads it
through the PRAMIN window as the BIOS left it (619F04h = 003FFE09h), and writes
nothing. The image is NVIDIA's and is not kept here (64 KiB, SHA-256
`46e9ff480b4cc117e842724444d0eec3929e191659e615ee12cf0aa15157a5b1`).
Its level table:

| Level | Shader | Memory | Voltage |
|---|---|---|---|
| start-up | 270 | 135 | 0.88 |
| 7 | 810 | 324 | 0.90 |
| 0Fh | 1,620 | 533 | 1.08 |

The card stood at level 7 in every reading: shader, memory, hub, copy and PMU
clocks and the voltage lines all agree with that row, which is also the check
that the tables are read right.

The driver now takes the shader clock and the voltage of level 0Fh, once, before
it first starts the graphics engine (`gf108_clk.c`, `eng_gf108.c`). It is two
writes:

- `00E104h`, GPIO line 7 up: the voltage's number goes from 1 to 5.
- `1371D0h`, the divider off: the reference PLL already runs at 1,620.

It writes nothing unless the level, voltage and GPIO tables are the kinds read
here, the clock is on the path measured, and the lines name a listed voltage. The
divider moves only after the voltage lines read back as asked. The outcome is in
`V9XN5CLK.INI`, so the settings page shows the clocks.

**Not raised:** the memory, at 324 of 533 MHz, and the hub's clocks. A memory
change on this chip means retraining it, and the plan rules it out. It is likely
what holds the score now, since doubling the core gave 13%; that was not tested.

The fan was not touched and its speed not read. 63 C is from one six-minute
run in a room whose temperature is not known.

## The filters

`V9XD32`'s T19 Sampler has two new rows, for every card:

- `Linear`: a 4x4 texture magnified 16 times, all 4,096 pixels against the four
  texels round each weighted by distance.
- `Trilin`: between two levels of a chain by a fractional bias, three mixes,
  and a minified texture with no mip filter.

No pixel is off by more than T19's tolerance. The older rows, nearest level,
bias and anisotropy, passed already. No other card has run the new rows.

## 1440x900

The first probe guessed that only the picture's source would have to change,
because the head already runs at the monitor's timing. That held. The BIOS sets
such a mode itself once its tables have one.

It offers a mode when its size is no larger than the monitor's, and its 1600x1200
modes 145h, 146h and 14Ah are hidden behind this monitor. The driver turns that
size into 1440x900 in the BIOS's copy in memory, 31 bytes in five places
(`nv_vbios.c`), by the route the Intel and Radeon size patches take: planned at
one start of Windows, written by the mini-VDD at the next, and only over the exact
bytes expected.

**The first version was wrong, and a screenshot could not show it.** With only the
size and pitches changed, Windows ran at 1440x900 and its screenshots were right,
but the display fetched 1600x1200 (610BBCh = 04B00640h), which on the monitor is a
smaller, skewed desktop. The display takes the size from a third table, a packed set
of CRTC values for each size at C000:93CB. The script that unpacks it is at
C000:9AB3; read that way, five of the BIOS's own sets give their size and a
sensible timing. The new set is made of the monitor's EDID timing. Since boot 65
610BBCh reads 038405A0h, the head's active size, at all three depths.

The V9XBLTX copies at 16 and 32 bpp and V9XDDP's run completed at 1440x900.

A restart too soon after the plan loses it: Windows had not written `SYSTEM.INI`
when boot 64 followed boot 63 by seconds. It was planned again, and boot 65 had it.

## Owed

- A person's look at the monitor, 1440x900 above all.
- A game at 1440x900, and a full-screen DOS box from it.
- Other monitor sizes: only 1440x900 is planned for, and only on this chip.
- Whether the memory clock is worth its risk.
