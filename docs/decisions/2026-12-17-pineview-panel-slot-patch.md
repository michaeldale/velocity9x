# The panel-slot patch on Pineview: the NAV50's BIOS has blank slots for its 1024x600

Date: 2026-12-17. For
[GitHub issue 73](https://github.com/michaeldale/velocity9x/issues/73): an Acer
NAV50 (GMA 3150, `8086:A011`) on 1.9.0 stops at 800x600 on a 1024x600 panel
(`Edid=v=0103 preferred=1024x600`,
`Recommendation=1024x600 reason=edid-unpublished`).

**Built; not run on any GMA 3150.**

## Why 1.9.0 did nothing

`intel_panel16.c` ran the plan on `2A02`, `27AE` and `27A2` only. A chip is let
in once its BIOS has been read, and Pineview's had not been.

## The BIOS read

Two images were already on file, both 55,808 bytes, both kept outside the repo:

| | Acer NAV50, build 1818 (2009) | Lenovo TOMMO33, build 2001 (2010) |
|---|---|---|
| From | `V9XSURV /rom`, 2026-08-27 | `V9XTRC2 -vbios`, 2026-10-20 |
| Mode table | 269h, the only match | 269h, the only match |
| Slot 1252h (VBE 160h-162h) | blank | 1024x600 descriptor, 50.40 MHz |
| Slots 126Ch-12D4h (163h-171h) | blank | blank |
| VBT's panel timing | 1024x600, 52.00 MHz | 1024x600, 54.20 MHz |

It is the 945GSE's layout. The NAV50's VBT timing and its panel's EDID
descriptor are the same 18 bytes.

This also answers
[2026-08-28](2026-08-28-pineview-vbe-mode-list.md)'s question of why VBE
160h-171h come back empty there: the slots behind them hold nothing. Acer left
slot 1252h blank where Lenovo filled it.

## Unlocking shadow RAM

PAM1 is at 0:0.0 91h; bits 1:0 cover C0000h-C3FFFh, and 11b sends reads and
writes to DRAM (Atom N400/N500 datasheet volume 2, 322848, section 8.5.19).
Those are the 945's and 965's register and bits, so the mini-VDD needs no
change. The datasheet marks the field lockable (`RW-L`). If a BIOS locks it,
the write does not take and the mode list stays as it is.

## What was built

- `intel_panel16.c` runs the plan on `A011` too.
- A host test, `test_vbios_fills_the_pineview_slot`, holds the NAV50's layout.
  It passed on its first run; the planner did not change.

The planner's own code, run offline on the NAV50's image with that panel's
descriptor:

```
VbiosPanelPatch=125A 91 03 000000000000000000000000000000000000 5014004041582C2018883100DF7D00000018
VbiosPanelHeader=1252 91 03 000000000000073C 03FF00045802073C
```

As on the other chips it takes two restarts: one to plan, one to apply.
`VbiosPanel=` in `V9XHW.INI` reads `planned-blank`, then `already`.

## Test build

`velocity9x-1.10.0-test-80a134c4-intel-gma.zip` (SHA-256 `7D0B493C...CAF45A`),
which also carries the
[texture pool fix](../issues/2026-12-17-gma3150-texture-pool-refused-junk-gtt.md),
posted on the issue 2026-12-17 12:01 UTC. Not run by the reporter yet.

The same build on the GMA 950 netbook, for side effects only: boot 449, all 7
probe runs exit 0, `VbiosPanel=already`, pool `Result=kept` at 32 MiB.

## Not shown

- Any run on this chip. The PAM write, the BIOS's use of the filled slot and
  the picture at 1024x600 are all unmeasured here.
- The issue 73 machine's slots. Its `V9XSURV.INI` (in the issue's zip) has the
  same BIOS build, 1818, and subsystem, `1025:0349`, but only the first 1 KiB
  of the image: one byte differs from the image read here (17h), and the mode
  table's start at 269h is the same. The slots are past that. Another layout
  would be refused and named in `V9XHW.INI`.
- The header's first two bytes. The plan writes `03 FF`, as TOMMOHP's BIOS has
  them, and that worked on the 945GSE. The Lenovo's filled slot has `03 08`,
  and its panel type is 3, so the second byte may be a mask of panel types, with
  `FF` meaning all. That is a guess.
  (2026-12-31: it is a mask of display outputs,
  [record](2026-12-31-pineview-slot-output-mask.md).)
- The Lenovo already runs at 1024x600 from its own slot. No slot of its is
  headed 1024x600, so the plan fills a second one there (126Ch), a duplicate
  as on the netbook ([2026-12-12](2026-12-12-945gse-panel-slot-patch.md)).
- The desktop Pineview, `8086:A001`, which the family does not claim.
- Issue 73's white textures in 3DMark 2001 SE, which are
  [another fault](../issues/2026-12-17-gma3150-texture-pool-refused-junk-gtt.md).

## On the chip (2026-12-17, the reporter)

Test build `80a134c4` on the issue 73 NAV50: "the 1024 x 600 resolution
appeared after the two reboots (first restart after install hung though and
required a manual power off)". Their files (read 2026-12-20):
`VbiosPanel=already 125A 91 03 5014004041582C2018883100DF7D00000018 ...`,
the planned slot as above, and `V9XMODES.INI` with `Display=1024x600
source=edid outcome=listed` and `Active=g=1024x600x16`.

The hang at the first restart is not explained, and the planning boot is the
only boot with nothing to show for it. Whether the plan or something else
stopped it is not known.

Merged to main 2026-12-20.
