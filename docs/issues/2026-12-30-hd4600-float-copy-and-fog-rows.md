# HD 4600: a float target's copy and hardware vertex fog fail in V9XD9

Date: 2026-12-30. Machine: i5-4570, HD 4600 (`8086:0412`), boots 718 (the driver
it had) and 719 (main `26b595da1`). **Status: open. Both drivers fail alike;
nothing was looked into.**

Found while running another fix's rows on this card
([reports](../probe/lock-rect-2026-12-30/hd4600/)). No game is known to show
either fault.

## A copied float target keeps older pixels

`FloatRt9...Copied` clears a plain float target, copies it with StretchRect into
a render-target texture cleared to 0, and samples that. It came with the RTX
3080's float formats and had not run here. All six formats fail. StretchRect
reports success. The pixel is neither the copied colour nor 0: it is the colour
the row before it drew into its own target.

| Format | Wanted | Read |
|---|---|---|
| R16F | FF208080 | FFF88080 |
| A16B16G16R16F | FF204010 | FFF82040 |

Clearing, drawing and sampling these targets pass. Whether the clear, the copy
or the sampling is at fault is not known.

## Fog and long point lists with vertices on the card

`/hwvs` fails eleven rows. It still exits with 0, so read the rows.

- `HwvsFogTab...`, `HwvsFogSkin`, `HwvsFogFf...`: table fog is full at every
  depth. The software device's rows beside them are right.
- `HwvsVbPoints`: of 20,000 points a draw, none shows at the places read.
- `SwvsRangeFogOver`, `SwvsRangeFogUnder`: fail here as they do on the GMA 950
  ([record](2026-12-24-gcn-hwvp-colour-not-clamped.md)).
