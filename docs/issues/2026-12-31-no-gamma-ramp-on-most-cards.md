# Brightness sliders do nothing on most cards: no gamma ramp was claimed

Date: 2026-12-31. Status: fixed for the Radeons with display engine DCE 4 to 11, measured
on the HD 5450 and the t630; open for the rest. Found while looking into Unreal
Tournament's slider on the [9500 GT](2026-12-03-github-39-nvidia-no-gamma-ramp.md).

## Seen

`ddgamma.c` sets half brightness as a full-screen DirectX game does, through DirectDraw's
gamma control. On the HD 5450, t630, HD 4600 and GMA 950 `DDCAPS2_PRIMARYGAMMA` was clear; on
the first three every call of the control failed (80070057h; the netbook has no 1024x768 to
run that part in) ([reports](../probe/directdraw-gamma-2026-12-31/)). `ddi.c` claims a ramp only for rows with a table
writer, and only the Mach64, AVIVO and 9500 GT rows had one.

## The Radeons, HD 5000 to HD 8000 and Carrizo

Linux loads one table at the same offsets on all of them. `eglut.c` read it on both our cards:
pixels already go through it, a straight ramp is in it, and every stage is as
Linux sets it. `ati_gamma16.c` writes it now, in Linux's order (`velocity9x/dce_lut.h`), for
the first controller.

On `b1abd614c`, at 1024x768 in 32 and 16 bpp:

| | HD 5450 | t630 |
|---|---|---|
| `SetGammaRamp` at half | 0 | 0 |
| Entry 128 of the card's table | 514, then 257, then 514 | the same |
| Grey picture on the video output, OBS | 201 205 204, then 100 102 101 | not looked at |

After it the 256-colour palette still loads on the HD 5450. The release probes read as before on both,
V9XD32 `/bpp16` failing as it did.

17 rows claim it: nine Evergreen and Northern Islands, five GCN 1, the two Mullins and
Carrizo. Only Cedar and Carrizo were run. No game was run.

## What it says about the 9500 GT

DirectDraw's control works once the driver claims a ramp. So on that card either
the monitor does not follow the VGA DAC the driver writes, or the game does not call. Not told
apart yet: `ddgamma.c /hold` needs its owner's eye.

## Still without a ramp

- **Intel, all:** pipe palettes with a plane enable bit; the family's `_TEXT` has 9 bytes
  free.
- **Cezanne:** DCN 2.1's own table.
- **HD 2000 to HD 4000:** Linux loads them as the X1300, whose writer exists; no card of ours to
  measure.
- **GeForce 210, 9800 GT, GTS 250, GT 630, RTX 3080, FX 5200, RIVA 128, Rage 128, R200.**

Also seen: the t630 refuses 1024x768 in 256 colours. Not looked into.
