# GF108 register probe on M-WR8B90: chipset C1h, 1 GiB, no BAR tables, engines off under VBE

Date: 2026-12-27
Machine: M-WR8B90 (remote help, install id checked; it now names itself
TESTPC), the GeForce GT 630 `10DE:0F00` rev A1 of
[the first look](2026-12-27-rtx3080-gt630-tier0-vbe.md), under the signed
1.12.0 `vbe` package at 1024x768x32, boot 10.

Tool: `V9XNVG.EXE`, no switches, with `NVGMM.VXD`, build `93e82ded`
(`scripts/build-nvg-mmio-probe.ps1`). It reads a fixed list of registers
twice through BAR0 and writes nothing to the card. Exit 0 in 34 ms,
`Result=COMPLETE`; the agent answered afterwards.

Evidence:
[`docs/probe/m-wr8b90-gf108-2026-12-27/V9XNVG.INI`](../probe/m-wr8b90-gf108-2026-12-27/V9XNVG.INI).

Offsets and field meanings are nouveau's (Linux master, read 2026-12-27).
The values are measured; the readings are nouveau's unless marked.

## Measured

| What | Value | Reading |
|---|---|---|
| PMC_BOOT_0 | `0C1000A1` | chipset **C1h**, revision A1 as PCI says |
| Refused registers | 0 | nothing read back as `BADFxxxx` |
| 022438, 02243C, 022554 | 1, 2, 0 | one memory partition group, two partitions, none fused off |
| 11020C, 11120C | `200`, `200` | 512 MiB each, **1,024 MiB** |
| 001700 | `3FF0` | PRAMIN at 1,023 MiB, the last MiB, which agrees with 1,024 |
| PMC_ENABLE | `E011213D` | PFIFO and the PMU **on**; PGRAPH and copy engine 0 **off** |
| 001704 | `00000000` | BAR1 uses **no page table** |
| 001714 | `40000000` | BAR3 uses none either (bit 31 clear) |
| 610024 | `0000010C` | the display is **still the BIOS's** (bit 8) |
| 020400 | `2A` | 42 degrees |
| 121C78 | 1 | one GPC on the register ring |
| PFIFO | zero | no runlist submitted, channels 0-7 empty |

Only PTIMER's low word changed between the two reads.

## Clocks

**Corrected 2026-12-31**
([record](2026-12-31-gf108-clocks-filters-and-1440x900.md)): the 810 MHz below is the
shaders' clock, half of what the board is rated for; the rest of the core ran at 405.

With the 27 MHz crystal the straps name (`8040408A & 00400040h` =
`00400000h`), nouveau's `gf100_clk_read` gives:

- both reference PLLs 1,620 MHz (60 x 27);
- graphics clock (GPC) **810 MHz**: PLL not selected, source 1,620,
  divider 4 halves;
- memory **324 MHz**: `1373F0h` bit 1 clear, so the divider path, 1,620 x 2
  / 10.

The memory clock is the arithmetic's, not timed. If it is right the BIOS
leaves the memory slow, and the plan's clock work (Phase 6) matters more. What
this board's BIOS lists as its top memory clock has not been looked up.

## The monitor is driven at 1440x900 already

The head's state holds `0001A004h` = 106,500 kHz, a total of `03A60770h` =
1904 x 934 and an active size of `038405A0h` = 1440 x 900: 59.89 Hz.
`610BBCh` reads `03000400h`, 768 and 1024. So, inferred, the BIOS runs the
monitor at its own 1440x900 and scales our 1024x768 to it. The BIOS lists
no 1440x900 VBE mode, but native timing is already running, so a
native-size desktop may need only the picture source changed. Untested.

## BAR1 is a straight view of video memory

A second run the same day with `/bar1`
([`V9XNVG-bar1.INI`](../probe/m-wr8b90-gf108-2026-12-27/V9XNVG-bar1.INI)),
exit 0 in 56 ms:

- 128 dwords across the BIOS framebuffer's 14 MiB (BAR3 + 16 MiB) and the
  same offsets in BAR1: **128 of 128 equal**. 100 of them lie outside the
  desktop and hold 100 different values, so the match is not one colour
  repeated.
- 128 dwords across the first 64 MiB of BAR1: none refused, zero or all
  ones. Two pairs repeat, at unrelated distances (1180000h, 1080000h), so
  there is no sign of the window wrapping.

BAR1 past 64 MiB was not read, and nothing was written through it.

## What this settles and what it does not

- Phase 1's gate: the chipset is C1h, and the memory size agrees with where
  PRAMIN sits. The PC restarted normally after both
  runs (`reboot`, boot 10 to 11, desktop ready).
- Phase 2 can take its heap from BAR1 without page tables: at least 64 MiB
  against the 14 of the BIOS window. BAR1 can be 128 MiB at most here
  (`E8000000` to BAR3 at `F0000000`), so all of the 1,024 needs our own
  table.
- The microcontrollers (FECS, GPCCS), copy engine and TPC counts were not
  read: those engines are off, and turning them on is a write. That moves
  to Phases 3 (copy) and 4 (graphics), which first write to them.
- A gap in the tool: the clock sources at 137180h-137198h (hub, copy, PMU
  and video clocks) are not in its list, so those clocks are unknown.
