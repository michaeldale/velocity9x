# GeForce GTS 250 (G92, `10DE:0615`): claimed from a survey, with page flips

Date: 2026-12-30. From GitHub issue 100, whose reporter ran V9XSURV `/rom` in DOS
on 2026-12-29. **Nothing has run on this card or on any G92.** The survey, with
the whole video BIOS in it, is in
[`../probe/github-100-gts250-survey-2026-12-29/`](../probe/github-100-gts250-survey-2026-12-29/).

The card is the chip of the GeForce 9800 GT row built on 2026-12-25 from the
tables alone ([issue](../issues/2026-12-25-9800-gt-installed-as-9500-gt.md)).

## What the survey says against that row

| The row assumes | The survey |
|---|---|
| BAR0 registers, BAR1 frame buffer, 64-bit | `FC000000`, `C0000000` (prefetchable, 64-bit, below 4 GB) |
| The VBE's frame buffer at BAR3 + 16 MiB | BAR3 `FA000000`, every mode's at `FB000000` |
| 4F00h reports 14 MiB | 14,680,064 bytes |
| The G96's seven mode numbers | all seven, at the pitches expected |
| A G92 | the BIOS says "G92 Board - 03930054", version 62.92.4C.00.00 |

The BIOS also lists 1600x1200, 1280x800 and 1280x720, which reach the driver
through the VBE's list. It returned no EDID from DOS.

## Page flips

The row had none, since no G92's BIOS had been read. This one, disassembled:

- **The start-address writer, `6D55`,** is the GeForce 210's at `5326`: 32 bytes
  compared, and only one call's target differs. CR0C, CR0D, CR35, and CR34
  masked to 3Fh.
- **4F07h** reaches it at `8880` with the display start shifted right by 2, then
  clears bit 4 of CR11, as the 210's and the 9500 GT's do.
- **The int 10h entry** (`1C82`) saves CR3F and writes 57h.

`eng_nv50.c` writes the same registers behind the same lock, so the G92 rows take
the G96's capabilities whole.

## Not known

- Everything the card itself must say. The G92 has up to eight shader clusters
  and four memory partitions; the chips that have run have one partition. The
  tiled memory layout and the larger context are where a first start would fail.
- PMC_BOOT_0. A DOS survey does not read it. The mini-VDD wants chipset 92h.
- The speed: the card stays at its start-up clocks.
