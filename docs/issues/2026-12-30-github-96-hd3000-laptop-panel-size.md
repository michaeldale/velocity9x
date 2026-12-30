# GitHub 96: the laptop HD 3000 runs, but its panel's 1366x768 is not offered

Date: 2026-12-30. Status: **open; a way round it is written, not run on any Sandy
Bridge.**

## Reported

plwm, HP EliteBook 8460p, HD 3000 `8086:0126`, test build `e5844ab0b`,
2026-12-29: the driver knows the chip now, 3DMark 2001 SE gives 3535, DxDiag's
Direct3D 9 tests run. The largest size is 1024x768 on a 1366x768 panel. Also "minor
white flicker" in 3DMark's second test and "strange noise around trees" in its
third, which may be the
[tree fault of the desktop HD 3000](2026-11-20-hd3000-3dmark-foliage-and-tree-billboards.md).
[Their files](../probe/github-96-hd3000-mobile-2026-12-29/).

## What the files say

- The EDID prefers 1366x768. `Display=1366x768 source=edid outcome=unpublished`:
  no mode of that size was found.
- The BIOS lists 36 mode numbers and describes 9: 640x480, 800x600 and 1024x768 at
  three depths. The driver sets modes through the BIOS, so sizes added to the
  registry by hand go again.

## Sandy Bridge's BIOS does it as Haswell's does, on another laptop

An Acer's in [issue 13](2026-10-22-github-13-hd3000-vbe-dpmi-map.md), an i5-2450M
with the same nine modes in the same order, offers 1366x768 as modes 17Dh, 17Eh and
17Fh. Those are the numbers Ivy Bridge's and Haswell's BIOSes make at POST from the
screen's timing
([record](../decisions/2026-12-23-hd4600-vbios-modes.md)). So the HP's BIOS made
none. Why is not known; its BIOS has not been read.

## Written

On branch hd3000-mobile-panel. `intel_panel16.c` left Sandy Bridge out because no
BIOS of one had been read. It now plans a slot there (`v9x_vbios_native_plan`): the
EDID's own timing into a blank slot at 160h and up, the way 1440x900 was added on
Haswell and measured. The mini-VDD writes it into shadow RAM at the next start and
asks for the three mode numbers.

- Only when the BIOS does not offer the size, the slot table is the known one and
  the slot is blank, byte for byte; and only for a timing within 165 MHz.
- Through PAM1 at 81h, where coreboot's Sandy Bridge code has it. The mini-VDD reads
  back what it wrote.
- `V9XHW.INI` gets `VbiosPanel=` with what was found, whatever it was.
- It is in memory only and gone at power-off. The desktop is not switched to it by
  itself: the size comes at the second start, after the one choice a fresh install
  makes.

Host tests: 12 checks failed before the rule was written.

**What is assumed:** that this BIOS has the slots in the layout of the GM965 and
Haswell, and sets a filled one on its panel. If it does not, `VbiosPanel=` says
`no-table`, `no-slot` or the like, and nothing is written.

## Next

The reporter's run of the test build: `V9XHW.INI` and `V9XMODES.INI` after two
starts, and whether 1366x768 shows a right picture. A `V9XSURV /rom` report from
that laptop would let its BIOS be read.
