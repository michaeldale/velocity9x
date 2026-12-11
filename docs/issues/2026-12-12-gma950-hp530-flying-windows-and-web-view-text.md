# GMA 950 (HP 530, GitHub issue 49): Flying Windows in monochrome, and boxes for Polish letters in Explorer's Web View

Date: 2026-12-12. Field report, not reproduced. Status: open.

## The report

[GitHub issue 49](https://github.com/michaeldale/velocity9x/issues/49),
WYTFURNIApl: HP 530, GMA 950 `8086:27AE`, Polish Windows 98 SE,
Velocity9x 1.5.0 (`de13be36`), desktop at 1024x768. Its native-size part
is recorded in
[2026-11-06-intel-vbios-mode-table-lacks-panel-modes.md](2026-11-06-intel-vbios-mode-table-lacks-panel-modes.md).
It also reports two other things:

1. The Flying Windows screen saver draws in monochrome instead of colour.
2. Some letters show as boxes "in Windows Explorer".

The report does not give the colour depth.

## Boxes for letters

The owner's screenshot (590x954) shows Explorer's Web View pane for
Control Panel ("Panel sterowania"), not the tree, the list or a menu.
The heading and body text are drawn, and only the Polish letters are
boxes: "s?u??" for "służą", "zobaczy?" for "zobaczyć". Plain ASCII
letters are drawn.

The Web View pane is HTML that MSHTML draws in a TrueType font. A box is
what a TrueType font draws for a character that has no glyph. On Gen3,
GDI text is not accelerated: `gdi_accel.c` drops `V9X_GDI_PRIM_TEXT` for
the family, and `V9XHW.INI` reads `GdiAcceleration=gdi-copy-overlap`. So
the DIB Engine draws this text, as it would under any DIB Engine driver,
and the driver does not choose fonts or glyphs. Hypothesis, not tested:
the boxes come from the font or MSHTML's code page, and the stock VGA
driver would show the same boxes. The check is the same pane under the
Standard VGA adapter, or in Safe Mode, on the owner's machine.

### Review, 2026-12-12 (code read and the screenshot; nothing run)

- **The driver does not touch the text.** Ordinal 14 is the C dispatcher
  in `gdi_accel.c`. On Gen3 `V9X_GDI_PRIM_TEXT` is never enabled, so gate
  1 (`gdi_accel.c` "Gate 1: on at all?") declines every call, and
  `decline:` passes all twelve arguments unchanged to `DIB_ExtTextOut`
  through `V9XDIBEXTTEXTOUTCALL` (`runtime.asm`). The string bytes are not
  read. StrBlt is a plain forward to `DIB_StrBlt`. A wrong argument in
  that forward would break every string, not just five letters in one.
- **The package brings no fonts and sets no DPI of its own.** No font
  file is in the intel-gma package and `VELOCITY9X.INF` names none.
  `dpLogPixels` is Windows' own Font Size setting, read through the VDD
  (`ddi.c`, 96 by default), as under any display driver.
- **The screenshot says which side of GDI the fault is on.** In code page
  1250 "ć" is byte E6h. Under a Western (1252) mapping the same byte is
  "æ", which every Western font has. The pane shows a box, not "æ": the
  text was mapped through 1250 correctly, to U+0107, and the font has no
  glyph for it. A box is a TrueType font's missing-glyph shape. The same
  goes for "ł", "ż" and "ą" (B3h, BFh, B9h). So the code page is right and
  the font lacks Latin Extended-A.
- **Which font.** The pane's text is in a sans face with Verdana's wide
  letterforms; Web View templates commonly name Verdana. Not confirmed
  from the template. An early Verdana (the 1996 web font pack's) had
  Western glyphs only; a later program's installer may have put one over
  the Polish system's copy. Hypothesis, not checked.

Verdict: not the display driver, at high confidence from the code path
and the glyph evidence, not yet from a run. Two checks on the owner's
machine settle it:

1. The same pane under the Standard VGA adapter (or Safe Mode): boxes
   there too means the driver is out.
2. Fonts folder, Verdana's properties: its version. WordPad, Verdana,
   Format > Font: whether "Central European" is in the Script list.

## Flying Windows in monochrome

Not looked at. No copy of the screen saver is on the netbook (945GSE),
the 86Box guests or any other reachable guest, and no Windows 98 media is
here. Before guessing at a path, the colour depth is needed. The
netbook can run it once a copy is put there.
