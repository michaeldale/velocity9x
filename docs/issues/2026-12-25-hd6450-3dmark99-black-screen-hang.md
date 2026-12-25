# Radeon HD 6450 (Caicos): starting 3DMark 99 gives a black screen and stops the PC

Date: 2026-12-25. Status: **open, reported only.** Nothing measured here.

Reported by the owner of M-P2BQPT, who fitted the card in that PC (Ivy Bridge
desktop, Windows 98 SE) and wrote up four cards in `v9x_Cards_Tested.txt` on its
desktop, read 2026-12-25. The card is out again; an HD 7570 is back in.

## Seen

"Launching 3DMark99 results in black screen and unresponsive system, requires
hard reset." The driver installed. Sizes went up to 1280x1024 only, which is
[a separate record](2026-12-25-radeon-sizes-stop-at-1280x1024-on-a-4k-monitor.md).

Not said: whether 3DMark got past its splash, whether other 3D programs run, the
vsync setting, and the driver version. The PC runs the 1.11.0 `ati` set today
(V9XDISP.DRV and V9XHAL.DLL hashes match), so 1.11.0 is likely, not certain.

## What is known around it

- The HD 6450 is claimed as Caicos (`1002:6779`, `cedar_hw16.c`). A Caicos ran
  Direct3D and Quake 3 on M-D7TFW4
  ([record](../decisions/2026-11-01-caicos-direct3d-quake3.md)).
- On this PC the HD 7570 (Turks, same engine code) runs 3DMark 99, and so did
  the FirePro W4100 in this same series.
- So neither the engine code in general nor the PC in general is the fault.

## Next

The card back in the PC, then a V9XTRACE snapshot before the start and
`V9XDDT.TXT` after the reset. The owner offers to swap cards.
