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

## Flying Windows in monochrome

Not looked at. No copy of the screen saver is on the netbook (945GSE),
the 86Box guests or any other reachable guest, and no Windows 98 media is
here. Before guessing at a path, the colour depth is needed. The
netbook can run it once a copy is put there.
