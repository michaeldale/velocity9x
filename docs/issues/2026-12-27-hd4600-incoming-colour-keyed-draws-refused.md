# HD 4600: every colour-keyed Direct3D draw is refused, so Incoming loses its menu, text and textures

Date: 2026-12-27. Status: keyed draws fixed and measured on the i5-4570
with V9XD32 ([record](../decisions/2026-12-27-hsw-colour-key-in-the-pixel-kernel.md));
open until Incoming itself has run with it.
[GitHub issue 91](https://github.com/michaeldale/velocity9x/issues/91)
(second fault in it), report `V9X-K3P45Z`: HD 4600 `8086:0412`,
Velocity9x 1.10.0 (`824ab1e6`), 800x600x16 desktop.

## The report

Incoming "has a missing menu text UI and missing textures". The owner also
ran `GAMEINDEX.EXE`, its benchmark. The snapshot covers `GAMEINDEX.EXE`
only (`Processes=1`), at 640x480x16, not the game itself.

## Read from it

| Counter | Value |
|---|---|
| `R3dListCalls` | 434,614 |
| `BatchesEngineRefused` | 196,144 (45 %) |
| `M64Policy07` | 196,144: every refusal |
| `D3dColorKeySets` | 45 |
| `D3dColorKeyDraws` | 0 |

Reason 7 is `V9X_D3D_HSW_REFUSE_KEY` (`d3d_hsw.c`): colour keying is on and
the bound texture carries a source key. The Haswell path has no key test and
drops the draw. Main did this until the fix. `d3d_hsw.c` also draws for Ivy Bridge
and Sandy Bridge; not checked on either.

The X1300 had the same game, symptom and kind of refusal, and drew the menu
once its keyed draws were taken
([record](../decisions/2026-11-21-rv515-incoming-colour-key-alpha-formats.md)).

## Ways to fix it

The second was taken.

- The sampler's chroma key, as `d3d_g4.c` does on Gen4. Whether Gen7.5 keeps
  it, and in what form, has to be read from its PRM first.
- A test in the pixel kernel, which already discards for the alpha test.

Either needs the two-unit case decided: it is refused on Gen4 as well.

## Check

Done: V9XD32's colour-key test on the i5-4570. Owed: Incoming windowed with
`M64Policy07` at 0 and the menu's text in a screenshot.
