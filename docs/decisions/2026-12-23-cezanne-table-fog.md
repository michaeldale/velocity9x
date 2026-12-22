# Cezanne: table fog on the GPU vertex path passes, with GTA's picture of the fault

Date: 2026-12-23. M-VEYK4N (Ryzen 9 5900HX, `1002:1638`), over remote help.
Full `ati` package of `5bbdb568`, clean tree, installed at boot 308 (307
before), 9 of 9 files matching the package.

Evidence:
[`../probe/cezanne-table-fog-5bbdb568-2026-12-23/`](../probe/cezanne-table-fog-5bbdb568-2026-12-23/).
The fix and its cause are in
[the t630's record](2026-12-23-gcn-vertex-shaders-under-table-fog.md).

## The owner's picture

`regression-gta-boot300-960.png`, main `cfcc24a2`, 06:36 in the game: every
character, near, far and inside a car, is one flat colour, the yellow of the
haze at the horizon. Buildings, cars, the road and the display are textured.
That is how the t630's Skin row failed: a program that picks its matrix by
index, drawn in solid fog colour under a fog table.

It does not prove the cause. The game's shaders and fog state were not
captured.

## Measured on the fix

| Check | Result |
|---|---|
| V9XD9 | 158 of 158 |
| V9XD9 `/hwvs` | 37 of 37: the 26 on a hardware vertex processing device, `HwvsFog` 11 of 11 among them, and the software control's 11 |
| V9XD32, default and 16 bpp | PASS |
| V9XGLP, V9XGLIDP, V9XWPRS, V9XFBCMP | PASS |
| V9XR3DP | COMPLETE |

The fog rows were not run here before the fix, so this machine has no
"before" of its own but the picture.

## Not shown

- **The game on the fix.** The owner has been asked; the
  [issue](../issues/2026-12-23-cezanne-gta-sa-characters-untextured.md) stays
  open until they answer.
- **The greyed mip mapping option.** Unexplained.
