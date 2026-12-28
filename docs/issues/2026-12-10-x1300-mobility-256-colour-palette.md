# Mobility X1300: wrong palette in 256-colour mode

Date: 2026-12-10

Status: open, not reproduced. GitHub issue 47.

## Report

The owner of a ThinkPad T60 (Mobility Radeon X1300, `1002:7149`,
subsystem `17AA:2005`), on the 1.5.0 test build `6f4029f0` under
Windows Me (report V9X-498VHM, taken at 1600x1200x32): "256 color mode
has a messed up palette on the T60", with a phone photo (GitHub comment
7570398860, 2026-12-10). In the photo window faces that should be grey
are bright cyan, the desktop is near black, and the taskbar is light
blue; text and layout are intact, so the mode and pitch are right and
only the colours are wrong.

V9XBOOT.INI from that report, at 32 bpp, says `Palette=route=0 vbe=0`.
No 8 bpp boot record was sent.

## Next

The desktop X1300 (M-5CAPM3, remote help, same RV515 path) can be set to
256 colours to see whether it shows the same colours; if it does, the
8 bpp V9XBOOT.INI's `Palette=` line says which route loaded the DAC. The
T60 is not on remote help.

2026-12-28: a Radeon X1200, which has the same display controller, is
reported with garbage in Age of Empires. The same cause is suspected, the
VGA ports not reaching the table the screen uses:
[the X1200 record](2026-12-28-github-94-t5730-x1200-no-engine.md). The
driver now loads the palette into that table on both chips, this laptop's
included. Not run on either.
