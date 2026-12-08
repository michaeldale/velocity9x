# GM965 panel at its own size when the BIOS's panel slots are blank (GitHub issue 46)

Date: 2026-12-08

Status: **built and host-tested; not run on the Acer or any GM965.** A test
build goes to the reporter. TOMMOHP, the one GM965 here, has been offline
since 2026-11-26.

## The report

[GitHub issue 46](https://github.com/michaeldale/velocity9x/issues/46),
martavasilberg: Acer Aspire 4720Z, GMA X3100 `8086:2A02`, subsystem
`1025:011D`, Philips LP141WX3-TLB1 panel, 1280x800, Velocity9x 1.3.0
(`98d7ac50`). Windows offers up to 1024x768. `V9XHW.INI`
`VbiosPanel=no-slot`; `V9XMODES.INI` `Edid=v=0101 preferred=1280x800`,
`Recommendation=1280x800 reason=edid-unpublished`. Their `V9XDIAG.zip`
(attached three times, one file, SHA-256 `53DA5954...`) holds a V9XSURV
`/rom` report with the whole video BIOS image and the EDID.

## What the Acer's BIOS holds

Rebuilt from the survey's `[VideoBios]` lines: 60,928 bytes (119 x 512),
"Build Number: 1478 PC 14.27 03/30/2007". One mode table at 268h, as on
TOMMOHP's image (`claude/personal/v9x-testers/tommohp-2026-10-20/vbios/`,
outside the repo). Entries 60h-71h point at six 26-byte blocks, an 8-byte
header and one descriptor, as on TOMMOHP's, but one byte lower (1299h,
12B3h, ... against 129Ah, 12B4h, ...), and every one is blank:

| Block | Modes | TOMMOHP header | TOMMOHP descriptor | Acer header | Acer descriptor |
|---|---|---|---|---|---|
| 1st | 60h-62h | `03 FF 00 05 00 03 07 3C` (1280x768) | 1024x768, 65 MHz | `00 00 00 00 00 00 07 3C` | zero |
| 2nd | 63h-65h | `03 FF 00 05 20 03 07 3C` (1280x800) | 1024x768, 65 MHz | `00 00 00 00 00 00 07 3C` | zero |
| 3rd-6th | 66h-71h | `00 00 00 00 00 00 07 3C` | zero | the same | zero |

The survey's VBE mode list gives every mode 160h-171h zero attributes:
the BIOS calls them unsupported. On TOMMOHP before its patch, 160h-165h
were described as 1024x768.

So `no-slot` was right: no block is headed 1280x800, and the 2026-11-12
patch only ever rewrites a descriptor under a header that already names the
panel's size ([2026-11-12-gm965-panel-native-1280x800.md](2026-11-12-gm965-panel-native-1280x800.md)).
The EDID's preferred timing is the panel's: 1BBCh = 71.00 MHz, 1280 + 160,
800 + 23 (TOMMOHP's: 71.11 MHz).

## What was built

- `src\common\vbios_panel.c`: when no slot is headed with the panel's size,
  the first blank slot in table order (header bytes 0-5 and the descriptor
  zero) is planned whole, result `BLANK` ("planned-blank" in `V9XHW.INI`):
  the EDID descriptor as before, and the header `03 FF`, width, height, then
  bytes 6-7 kept as the BIOS has them. The whole 26-byte block must sit in
  one PAM half. A slot headed with the panel's size still wins, so
  TOMMOHP's plan is unchanged.
- `03 FF` is copied from TOMMOHP's two filled slots; their blank slots have
  `00 00` there. What the two bytes mean is not known.
- `src\display16\intel_panel16.c`: a `BLANK` plan stores the descriptor
  record as before and a second record, `SYSTEM.INI [Velocity9x]
  VbiosPanelHeader`, the same layout with 8 bytes:
  `OOOO PP MM` + old + new.
- `src\minivdd32\loader.asm`: the patch routine is now
  `V9xMini_Vbios_Apply`, taking the key and the byte count (18 or 8).
  `V9xMini_Vbios_Patch` applies the descriptor record, then the header
  record only if the descriptor was written or was there already. Each
  record still writes only while the ROM holds its old bytes.
- After both writes the slot is headed with the panel's size, so the next
  Enable's plan reads `ALREADY` through the ordinary path (host-tested).

Run offline against the Acer's own ROM image and EDID (a scratch harness
linking `vbios_panel.c` and `edid.c`):

```
code=10 w=1280 h=800
VbiosPanelPatch=12A1 91 03 000000000000000000000000000000000000 BC1B00A0502017303020360030BE10000018
VbiosPanelHeader=1299 91 03 000000000000073C 03FF00052003073C
```

That is VBE 160h-162h, PAM1's low half. Host tests
(`test_vbios_panel.c`): the blank fill on a synthetic ROM in the Acer's
layout, `ALREADY` after the writes, a sized slot preferred over a blank
one, a zero-size slot with a descriptor or with mark bytes not taken, a
block across a PAM half refused, and the header record's text.

## What it does not show

- Whether this BIOS then describes 160h-162h as 1280x800 and sets the panel
  at that size. It may need more than these bytes: the VBT, other header
  bytes, or a check this BIOS makes that TOMMOHP's does not.
- Nothing has run on a GM965. The changed mini-VDD runs in every family;
  with no record it reads SYSTEM.INI and returns, as before. That path ran
  on the i5-4570 with its R7 250 (ati package of this tree, built
  `465bff26-dirty`, boot 435 to 436 by `run-release-checks.ps1 -Machine
  oland`, 8 of 8 files hash-matched): it booted, and V9XD32 (default and
  `/bpp16`), V9XGLP, V9XGLIDP, V9XWPRS and V9XFBCMP passed, V9XR3DP
  completed. Evidence not kept; it shows only that the no-record path
  boots.
- Gates: host tests (with the new cases, which failed to link before the
  planner existed) and `run-checks.ps1` pass.

## What would show it

The reporter's `V9XHW.INI` after the first boot should read
`VbiosPanel=planned-blank` with both records. After the second boot it
should read `VbiosPanel=already`, with `V9XBOOT.INI` describing
160h-162h as 1280x800 and `V9XMODES.INI` publishing them. A screen that
goes wrong at 1280x800 would show the slot is not enough. Removing both
SYSTEM.INI records stops the patch from the next boot.
