# An Intel panel with no EDID: its timing comes from the BIOS's own table

Date: 2026-12-17. For
[GitHub issue 59](https://github.com/michaeldale/velocity9x/issues/59)'s Fujitsu
P1620 (945GM, `8086:27A2`): a 1280x768 panel, a BIOS that offers nothing above
1024x768, and no EDID.

## No EDID under Windows either

The [survey](2026-12-16-945gm-27a2-survey-issue-59.md) left this open. The first
Windows run settles it: `V9XMODES.INI` reads `Edid=none`,
`Recommendation=none reason=no-edid`. So the
[panel-slot patch](2026-12-12-945gse-panel-slot-patch.md) had no timing to write.

## The timing

The BIOS carries the panel's timing in its VBT, where Linux's i915 takes it
from: block 40 names the panel type, block 41 points at that type's 18-byte
detailed timing descriptor in block 42.

Three images, read by the new code offline:

| BIOS | Panel type's descriptor | Checked against |
|---|---|---|
| P1620, 945GM | 1280x768, 71.11 MHz, 1440 x 823 in all | `INTELMM.TXT`, the live pipe at 1024x768 scaled: `059F04FF`, `033602FF`, the same totals |
| The netbook, 945GSE | 1024x576, `2C15...0018` | The panel's EDID: the same 18 bytes |
| TOMMOHP, GM965 | 1280x800, 71.11 MHz, 1440 x 823 | The timing recorded for that panel in 2026-11 |

## What was built

- `v9x_vbios_panel_plan_vbt` (`src\common\vbios_panel.c`, a new external
  function) finds the descriptor and hands it to the existing planner. Every
  offset is checked against the block it must lie in; anything that does not
  check out is `no-vbt`, and nothing is written.
- `intel_panel16.c` uses it only when there is no usable EDID, and now runs on
  `27A2` too. `VbiosPanel=` in `V9XHW.INI` starts with `vbt ` when it did.
- The mini-VDD is unchanged: it applies a record as before, and only while the
  bytes it replaces are the ones planned against.

On the P1620 it plans the first blank slot, 1286h (VBE 163h-165h). As on the
other chips it takes two restarts: one to plan, one to apply.

## On the netbook

Its panel has an EDID, so a scratch build that ignored it was run, after taking
the two records of 2026-12-12 out of `SYSTEM.INI`.

- **Boot 441:** `VbiosPanel=vbt planned-blank 1290 ...`, the same two records as
  the EDID had given, written again to `SYSTEM.INI`. VBE lists 160h-162h only.
- **Boot 442:** `VbiosPanel=vbt already 1290 ...`: applied by the mini-VDD. VBE
  lists 163h-165h at 1024x576 as well.
- Every probe passes on both boots, 7 of 7.

Like boot 418, this fills a slot with the size the panel already ran at. A
panel going from scaled to its own size by this route has been seen on the
GM965 only, with the EDID.

## Test build

`3933f0e8`, with this and the
[texture pool fix](../issues/2026-12-17-gen3-texture-pool-refused-at-512-mib.md),
posted 2026-12-17 ([comment](https://github.com/michaeldale/velocity9x/issues/59#issuecomment-7774869241)).
The same build passes every probe on the netbook (boot 443, 7 of 7).

## Not shown

- The P1620 itself. Nobody has seen its panel at 1280x768.
- Picking the size for the user. The automatic switch goes by the EDID, so
  here 1280x768 has to be chosen in Display Properties.
