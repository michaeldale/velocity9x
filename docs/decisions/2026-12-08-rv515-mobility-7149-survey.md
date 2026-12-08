# Mobility Radeon X1300 (1002:7149): a DOS survey, and the X1300's row claims it

Date: 2026-12-08

Status: **claimed from one read-only survey; not run on a 7149.** Gates: check-tree and run-checks pass on this tree; the `vbe_modes.c` move ran on an Oland (boot 435, below). Requested in
GitHub issue 47 (report code V9X-7248VS) by the owner of a ThinkPad T60
with the Mobility Radeon X1300, who attached a V9XSURV `/rom` report taken
from DOS 8.00 (Windows not loaded). The report is
[`2026-12-08-rv515-mobility-7149-V9XSURV.ini`](2026-12-08-rv515-mobility-7149-V9XSURV.ini),
as sent.

## The card

| | 7149 (T60, this survey) | 7146 (M-5CAPM3, [2026-11-21](2026-11-21-rv515-register-probe.md)) |
|---|---|---|
| PCI id | `1002:7149` rev 00, subsystem `17AA:2005` (Lenovo), bus 1 behind the 945PM's PEG port (`8086:27A1`) | `1002:7146`, subsystem `1002:0322` |
| BAR0 | `D8000008`: frame buffer, 32-bit, prefetchable | `D0000000`, 64-bit, 256 MiB |
| BAR1 | `00002001`: I/O | I/O |
| BAR2 | `EE100000`: registers, 32-bit, on a 64 KiB boundary | `FDEF0000`, 64-bit, 64 KiB |
| Second function | none listed (no `7169` in the inventory) | `7166`, not claimed |
| Video BIOS | ATOMBIOS `VER009.012.001.025`, "M64CSP/M62CSP/M54CSP/M52CSP" | ATOMBIOS |
| VBE | 3.0, `M62CSP`, 16 MiB reported, 71 modes | 3.0, 16 MiB reported |
| Panel | EDID 1600x1200 detailed timing, 160 MHz; VBE `FlatPanelStatus=unsupported` | CRT |

Linux's `drm_pciids.h` binds `7149` as `CHIP_RV515 | RADEON_IS_MOBILITY |
RADEON_NEW_MEMMAP`, the 7146's flags plus the mobility bit. The mobility
bit there selects panel (LVDS) handling and power tables, none of which
this driver uses: modes come from the VBE.

## Why the 7146's row applies unchanged

- **Modes.** The row's seven VBE mode numbers (`0100`, `0101`, `0103`,
  `0105`, `0111`, `0114`, `0117`) are all in the T60's list with the same
  geometry, and the BIOS sets them on the panel itself.
- **BARs.** `V9xPciReadAtiMmioBar` takes BAR2's low dword, so a 32-bit
  BAR reads as the 7146's 64-bit one did. The mini-VDD's RS690 map wants
  64 KiB alignment, which `EE100000` has, and a `CONFIG_MEMSIZE` of at
  most 512 MiB; T60 boards carry 64 to 256 MiB (not read by this survey).
- **GPU addresses.** `eng_rs690.c` takes the frame buffer's GPU base from
  `HDP_FB_LOCATION` at runtime, so the BAR0 base moving from `D0000000`
  to `D8000000` changes nothing in the code.
- **Flips.** `rs690_scanout.c` flips through D1 and declines a flip unless
  `D1CRTC_CONTROL` and `D1GRPH_ENABLE` are both on. If this BIOS drives
  the panel from D2, DirectDraw copies instead of flipping; the picture
  is unaffected.

## What changed

The 7146's arrangement for its own alias: a `V9X_HW16_DEVICE` of its own
(`v9x_rv515_m52_device` in `rv515_hw16.c`), the ati backend's id list,
the backend registry, the family manifest's `Aliases` and hardware-id
hint, and the INF through the manifest.

The new row took the ati family's `_TEXT` to 57,371 bytes, 27 past the
57,344-byte budget (`audit-family-binary.ps1`). A `V9X_HW16_DEVICE` is
54 bytes in `_TEXT` (`-zc`), plus its unshared strings. Holding the five
strings the two RV515 rows share in named arrays changed nothing: the
map read 57,371 bytes again, so Watcom already pools identical literals
within a module; that change was reverted.

`src\common\vbe_modes.c` moved to LEAFCODE in the ati family instead
(Michael's choice). Its four 16 x 16 multiplies became `V9X_LEAF_MUL16`,
its halving a shift, and the one 32-bit divide (`v9x_mode_english`'s
`/ 640`) a new `V9X_LEAF_DIV32BY16`, whose quotient is at most 26,010; a
host test pins the widest width. Its 17 entries are `V9X_LEAF_FAR`. Its
distrust callback would be a near pointer into `_TEXT`, so a LEAFCODE
build must be passed null, which `modes16.c`, the only 16-bit caller,
does. After the move: `_TEXT` 54,144 bytes (3,200 under budget),
LEAFCODE 28,598. The other families keep `vbe_modes.c` in `_TEXT` and
make far calls to their own segment. The DIV path runs only on 16-bit
Watcom; no guest has run this build.

The family now declares 56 ids,
which is `V9X_PCI_ID_LIMIT` in `ddi.c`: the next ati id needs the limit
raised.

## Boot 435 on the i5-4570: the move, on an Oland

No 7149 card is here, so this checks only the `vbe_modes.c` move, which
every ati card runs at Enable. The ati package of this tree (built
`e47bceaf-dirty`, the code of the commit that carries this record) went
onto the i5-4570 W9QI5A83 with its Radeon R7 250 (Oland XT `1002:6610`)
by `run-release-checks.ps1 -Machine oland`: eight files by WININIT, all
eight hash-matched after the `reset`, boot 434 to 435. Evidence:
[`../probe/r7-250-vbe-modes-leafcode-2026-12-08/`](../probe/r7-250-vbe-modes-leafcode-2026-12-08/).

- `Stage=enable-ok`, `EngineCaps=40800017`, `Direct3DMode=hardware`.
- V9XD32 (default and `/bpp16`), V9XGLP, V9XGLIDP, V9XWPRS and V9XFBCMP
  PASS; V9XR3DP COMPLETE. The V9XSNA row wrote no report, as that row
  has done on this machine before.
- V9XMODES.INI: `Complete=1`, 29 VBE modes scanned, 25 rows published,
  0 dropped. Its rows, scan line and reason counts match the vbe
  package's capture of this card in W9QI0DAD on 2026-11-16
  ([`../probe/oland-w9qi0dad-2026-11-16/vbe-boot48/V9XMODES.INI`](../probe/oland-w9qi0dad-2026-11-16/vbe-boot48/V9XMODES.INI))
  line for line; only `Family` and the usable VRAM (16 MiB there,
  128 MiB under the ati driver) differ.

Not shown: `v9x_mode_english`'s result (the new DIV) reaches GDI's
physical screen size, which no report here prints; that it ran without a
divide fault is all this boot shows of it.

## What would show this wrong

`Stage=fail-*` in V9XBOOT.INI, `EngineCaps=00000000` in V9XHW.INI (the
mini-VDD refused the register map), or `FlipDeclined` counting every
flip (the panel is on D2). A V9XHW.INI and V9XBOOT.INI from the T60 after
the first boot on the ati package settle the first two; V9XD32 settles
Direct3D.
