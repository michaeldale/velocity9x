# Route M check 3 on the X1300: the owner runs 1920x1080 and confirms it

Date: 2026-12-11. Machine: M-5CAPM3 (px-one), Radeon X1300 RV515
`1002:7146`, AtomBIOS patched by `ati_timing16.c`, build `01ade2c3-dirty`
(boot 88). Plan: [route M on ATI](../plans/display-native-modes-route-m-ati.md),
check 3.

## What was asked

After checks 1 and 2 ([record](2026-12-10-route-m-x1300-patch-checks.md))
the chat asked the owner (10 December 08:14 UTC) to reply when at the PC so
that 1920x1080 could be set live with a 15-second revert.

## What happened

The owner did not wait for the scripted switch. At 22:29 UTC they replied
in the remote-help chat: 1920x1080 works, sharp on DVI. On VGA the monitor
"is just barely keeping up" and the picture is slightly soft; monitor
auto-adjust did not sharpen it, and they suspect the cable.

Read back over the relay on 2026-12-11 (no restart, nothing changed):

- `info`: screen 1920x1080, boot 88.
- `V9XMODES.INI`: `Active=g=1920x1080x16`, `Display=1920x1080 source=edid
  outcome=listed`, `Recommendation=1920x1080 reason=edid-preferred`,
  rows `1D3h/1D5h` 1920x1080 at 8 and 16 bpp. No 1920x1080x32 row: 16 MiB
  of VBE memory, and the BIOS table has none.
- `V9XHW.INI`: `VbiosTiming=already AE1E 92 03 ...`, the patched entry 34
  found in place at boot.

## What it settles, and what it does not

Check 3 passes in the plan's terms: `Display=` reads `listed` and the owner
confirms the picture. The release blocker on 1.6 is lifted; the patch stays
on.

Not shown:

- The 15-second revert helper was not exercised on this machine.
- The VGA softness is unexplained. The patch writes one timing (CEA 148.5
  MHz); a monitor that struggles on analogue at that clock is consistent
  with the cable, but no capture separates the two.
- One machine only. No second AtomBIOS X1300 or other route-A card has run
  the patch.
