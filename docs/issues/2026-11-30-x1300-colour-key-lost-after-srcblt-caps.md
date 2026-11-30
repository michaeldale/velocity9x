# Colour-keyed textures lost their key when the driver claimed DDCKEYCAPS_SRCBLT (3a66085b): the wrong HASCKEYSRCBLT bit

Date: 2026-11-30. Machine: M-5CAPM3 (Pentium Dual-Core E6600, Windows 98,
Radeon X1300 RV515 `1002:7146`), remote help, 800x600x16. Status: fixed
in a8d36029, measured on the X1300; the other engines that test the same
bit not run.
Evidence: [`../probe/x1300-colour-key-3a66085b-2026-11-30/`](../probe/x1300-colour-key-3a66085b-2026-11-30/).

## What failed

V9XD32's T20 draws an RGB565 texture keyed on green (07E0h, set with
`SetColorKey(DDCKEY_SRCBLT)` after a Lock fill) over a grey quad with
COLORKEYENABLE. `KeyGone` should read the grey; on main f093144a it read
the green (`00FF00` at 32 bpp, `07E0` at 16), `T20Ok` FDFFh against an
expected FFFFh, at both depths. It passed on a391def1 (2026-11-29).

## Bisect, on the X1300

`run-release-checks.ps1 -Machine x1300`, each build installed by WININIT
and `reset`, 8 of 8 hashes; T20 from V9XD32's own reports:

| Build | `KeyGone` 32 / 16 bpp | V9XD32 |
|---|---|---|
| 804d0a17 (parent of 3a66085b) | 808080 / 8410 (grey) | PASS |
| 3a66085b | 00FF00 / 07E0 (key drawn) | FAIL |
| f093144a (main) | 00FF00 / 07E0 | FAIL |

3a66085b ("Key source blits on the CPU and claim DDCKEYCAPS_SRCBLT")
made the driver claim `DDCAPS_COLORKEY` and `DDCKEYCAPS_SRCBLT` on every
family; only the netbook ran it.

A correction to the first version of this record: the runner takes each
machine's `cards-V9XSNA.INI` before it installs, so the counters in each
bisect folder belong to the previous build. Read against the right
builds, DirectDraw called the HAL's `SetColorKey` on 3a66085b and later
(2 calls) and not on 804d0a17, as claiming the caps should make it do.

## The capture

A diagnostic HAL (branch `x1300-key-diag`, never for main) recorded, at
every draw of the surface `SetColorKey` was called on, the draw's
COLORKEYENABLE, the surface record's `dwFlags`, source key and
`ddsCaps`. Run on both sides of the bisect and read from a snapshot
taken after V9XD32:

| | 804d0a17 + capture | f093144a + capture |
|---|---|---|
| Draw's COLORKEYENABLE | 1 | 1 |
| Surface | the keyed one | the keyed one (839F5760h) |
| `dwFlags` | **00080800h** | **00000800h** |
| Source key low / high | 07E0h / 07E0h | 07E0h / 07E0h |
| `ddsCaps` | 10005000h | 10005000h |

Everything matches except bit 80000h. The driver's
`V9X_DDRAWISURF_HASCKEYSRCBLT` was 80000h (`win9x_ddraw_abi.h`, measured
in ea25f586 on a keyed surface while the driver claimed no colour-key
caps). In DirectDraw's own flags that bit marks the key as emulated in
software (`DDRAWISURF_SW_CKEYSRCBLT`); the "surface has a source key" bit
is 800h (`DDRAWISURF_HASCKEYSRCBLT`), which is set on both builds. With
the caps claimed, DirectDraw no longer emulates the key, drops 80000h,
and every engine testing the constant reads the texture as unkeyed:
RS690/RV515, RV280, Evergreen, R6xx, VI, NV3, NV50, Mach64, MGA, Gen4 and
the ViRGE.

## The fix (a8d36029), measured

`V9X_DDRAWISURF_HASCKEYSRCBLT` is 800h. On the X1300, boot 66 on
a8d36029 (8 of 8 hashes): `KeyGone` 808080 / 8410, `T20Ok` FFFFh,
V9XD32 PASS at both depths; all seven release probes exit 0.

## Three more engines on main (deda3876), 2026-11-30

`run-release-checks.ps1 -Machine riva128,g96,hd4000p2`, main's code
(stamped `-dirty` only for the 0.52.0 S3 zip Defender removes from the
worktree). Evidence: `sweep-deda3876/`.

| Card | T20 key points (Red / Gone / Blue / White) | Reading |
|---|---|---|
| RIVA 128 (NV3), 16 bpp | 7C00 / 4210 / 001F / 7FFF, `T20Ok` FFF3h | keyed correctly; T20's key points are outside its verdict (no TRANSPARENCY), V9XD32's one failure is the known T21 |
| 9500 GT (NV50), 16 and 32 bpp | all the grey quad, `T20Ok` F203h | the keyed draw is refused, so nothing is drawn over the grey: what 1.1.0 did, before 3a66085b; its one failure is the known T5 |
| HD 4000 (Gen7), default / DDI 6 / DDI 5 | all the grey quad | the same refusal; V9XD32 passes at every level |

So the fix gives the NV3 its key and returns the NV50 and Gen7 to their
1.1.0 behaviour, where a keyed draw is refused rather than drawn
unkeyed. Neither claims TRANSPARENCY.

## Not done

- Not yet run with the fix: Evergreen, R6xx, VI, Mach64, MGA, Gen4, the
  ViRGE, RV280.
- Vico's RV280 test builds 2 and 3 (on `rv280-colour-key-issue`) test the
  old bit too, so on them a texture keyed through the hardware path reads
  as unkeyed; what that did to Croc is not known.
