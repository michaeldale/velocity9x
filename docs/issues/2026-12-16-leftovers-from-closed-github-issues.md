# Leftovers from closed GitHub issues

Filed 2026-12-16. Open. Small items that had no record of their own here when
their GitHub issues were closed.

- **HD 5770 clock speeds** (GitHub 21, then 67). The owner finds 3D slow
  (3DMark 2001 SE: 2749 on 1.5.0) and was promised a look. Corrected 2026-12-23: this said
  the driver neither reads nor raises this card's clocks. Since 1.4.0 it does
  both (`eg_clock_apply.c`, every discrete Evergreen) and writes
  `C:\V9XDIAG\V9XCLK.TXT`. Report V9X-Z2XSWB (1.10.0, 3DMark 2001 SE 2674,
  VSync=2) lists that file at 713 bytes but does not carry it: V9XUPD's list
  of files to send lacked it. The length fits a card already at its
  performance clocks and never raised, and not a raise to 850/1200; that is
  inference, not a reading. Reports carry it from 1.11.0 on. The slower HD 5450 scored 2934 in the i5-4570, so
  the graphics chip is probably not the limit; the driver does this card's
  vertex work on the CPU. Next step: the owner's V9XCLK.TXT.
- **HD 5770 unstable above 1 GB of RAM** (GitHub 21, then 66). Windows Me with
  patcher9x's memory and TLB patches; fine without Velocity9x, by the owner's
  account. Not reproduced here.
- **HP 530: boxes for Polish letters in Explorer's side pane** (GitHub 49,
  then 65). GMA 950, Polish Windows 98 SE. Internet Explorer shows them in Safe
  Mode and not in normal mode. The driver passes text to Windows' own drawing
  code, so a font is suspected. Not settled: the Safe Mode result speaks
  against it.
- **HD 5570: hang on Yes at the colour depth restart prompt** (GitHub 16, then
  61). Black screen with a blinking text cursor. Start > Restart works. Cause
  unknown.
