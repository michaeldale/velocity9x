# The panel-slot patch on the 945GSE: the netbook's BIOS read, the write measured

Date: 2026-12-12. Machine: the netbook (W9QI2BE2, HP Mini 110, 945GSE /
GMA 950 `8086:27AE`, 1024x576 LVDS panel), Windows 98 SE, agent 0.20.1.
Build: `c8a9d2cc-dirty` (this change: the 945GSE gated in). Captures:
[`../probe/w9qi2be2-945-panel-slot-2026-12-12/`](../probe/w9qi2be2-945-panel-slot-2026-12-12/).

## Why

[GitHub issue 49](https://github.com/michaeldale/velocity9x/issues/49): an
HP 530 with the same chip stops at 1024x768 against a 1280x800 panel
(`Recommendation=1280x800 reason=edid-unpublished`). The panel-slot patch
that runs the GM965s at their panel's size
([2026-11-12](2026-11-12-gm965-panel-native-1280x800.md),
[2026-12-08](2026-12-08-gm965-blank-panel-slot.md)) was gated to the GM965
because no 945 BIOS had been read
([issue](../issues/2026-11-06-intel-vbios-mode-table-lacks-panel-modes.md)).

## The BIOS read

The netbook's agent refuses DOS programs (`allow_dos_vm=0`), so V9XSURV
could not run. A scratch Win32 GUI program copied the shadowed image from
linear C0000h, read-only (a console program counts as a DOS VM to the agent).
Build 1585 (2008), 60,416 bytes. The image is kept outside the repo
(`claude/personal/v9x-testers/w9qi2be2-2026-12-12/vbios/`).

The layout is the GM965's: one mode table at 269h, standard modes 30h-5Ch
on 54-byte blocks of three descriptors, and modes 60h-71h (VBE 160h-171h)
on six 26-byte slots. The first slot (126Eh) holds the panel's 1024x576
descriptor under a header naming no size (`01 0D 00 00 00 00 07 3C`); the
other five are blank, as every one on the Acer of GitHub issue 46.

`v9x_vbios_panel_plan`, unchanged, run offline on the image with a
synthetic 1280x800 EDID (`plan-harness.c`), plans the first blank slot,
1288h (VBE 163h-165h), through PAM1's low half: BLANK, as on the Acer.

## What was built

`src\display16\intel_panel16.c` runs the plan on `27AE` as well as `2A02`.
The mini-VDD applies any planned record already, so nothing else changed.
A host test (`test_vbios_fills_after_a_sizeless_slot`) holds the 945's
layout: the size-less first slot is left alone and the first blank one is
filled. It passed on the first run; the planner did not change.

Gates: `build-host.ps1` and `run-checks.ps1` pass.

## What was measured

The netbook's own EDID has the panel's 1024x576 (54.20 MHz, 1024 + 320,
576 + 32). No slot is headed 1024x576, so on this machine the plan fills
slot 1288h with a second copy of the panel's mode. That exercises the
write and the BIOS's use of a filled slot without changing the panel's
timing.

- **Boot 417** (install by `run-release-checks.ps1 -Machine gma950`):
  `VbiosPanel=planned-blank 1290 91 03 0000... 2C1500404140602030204400DF7D00000018
  1288 91 03 000000000000073C 03FF00044002073C`, both records in
  SYSTEM.INI. VBE lists 160h-162h (1024x576) and the 640x480 modes. Seven
  probe runs PASS.
- **Boot 418** (`reset`): `VbiosPanel=already 1290 ...` with the new bytes
  read back from the ROM. VBE now lists 163h-165h as 1024x576x8/16/32
  (`V9XBOOT.INI` VbeMode03-05). The runtime table publishes 163h-165h for
  1024x576 where boot 417 published 160h-162h, so the desktop was set
  through the filled slot: `Stage=enable-ok`, `Surface=pitch=2112 bpp=16
  w=1024 h=576`, agent 1024x576. Seven probe runs PASS (V9XD32 DDI 5 and 6,
  V9XGLP, V9XGLIDP, V9XWPRS, V9XFBCMP).

So, on the 945GSE: PAM1 at 91h with bits 1:0 opens C0000h-C3FFFh for the
write, the BIOS's VBE list takes the filled slot, and its mode set from
that slot gives a working desktop.

## What this does not show

- Nobody looked at the panel at boot 418; the probes and the agent read
  the frame buffer, not the screen.
- A size other than the BIOS's own panel mode has not been set through a
  filled slot on a 945. The HP 530 is the first case (1280x800 into a BIOS
  whose panel code may scale or refuse it); its owner's run is the
  measurement.
- The HP 530's BIOS may not have this layout. If not, the plan reads
  `no-table`, `no-slot` or similar in `V9XHW.INI` and nothing is written.
- On the netbook the filled slot duplicates 160h-162h. The runtime table
  keeps one row per size, so Windows lists 1024x576 once; the duplicate is
  left, not special-cased.
