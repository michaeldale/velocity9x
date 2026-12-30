# Brightness sliders do nothing on most cards: no gamma ramp was claimed

Date: 2026-12-31. Status: fixed for the Radeons with display engine DCE 4 to 11, measured
on the HD 5450 and the t630, and for Sandy Bridge to Haswell, measured on the HD 4600; open for
the rest. Found while looking into Unreal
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
Carrizo. Only Cedar and Carrizo were run.

## Sandy Bridge, Ivy Bridge and Haswell

`iglut.c` on the i5-4570: in high colour the VBE leaves the plane out of pipe A's palette
(`DSPCNTR` bit 30 clear), with a 256-colour palette in it. `hsw_gamma.c` writes the ramp
there, as Linux's `ilk_load_lut_8`, and then puts the plane through it. A straight ramp takes
the plane out again.

Haswell sums each picture that leaves the pipe, after the palette (`PIPE_CRC_CTL_A`). Equal
sums, equal pictures. HD 4600, 1024x768, `48c89867b-dirty` (one report file not yet
committed) ([before](../probe/directdraw-gamma-2026-12-31/before-hd4600-checksums.txt),
[after](../probe/directdraw-gamma-2026-12-31/after-hd4600.txt)):

| Picture | Old driver | This one |
|---|---|---|
| 32 bpp, real half grey 606060 | `82788799` | `82788799` |
| 32 bpp, C0C0C0 | `76F99983` | `76F99983` |
| **32 bpp, C0C0C0 at half** | refused | **`82788799`** |
| 16 bpp, grey C618 | `4D08700A` | `4D08700A` |
| 16 bpp, at half | refused | `D73EDC72` |
| Desktop afterwards | `125A4B8D` | `125A4B8D` |

A first build, `09ba2e242`, left the plane in the palette at normal brightness, and the 16 bpp
grey read `8C02DE93`. After 256 colours the ramp is written again. The release probes read as before,
V9XD9 with its known eight rows.

- Claimed: `0412`, `041E`, `0A0E`, `0162`, `0166`, `0152`, `0112`, `0122`, `0126`. Only `0412` was run.
- Not the mobile HD 4600 (`0416`): its panel controls keep a curve in the same palette.
- Refused while the palette is in another mode, or with IPS on, which Linux turns off for
  the write.
- `ddi.c` does not ask this family's engine hook for the window: on Haswell that opens the
  engine again, and a game sets the ramp while it draws.

## Quake III on both

The demo, `q3dm1`, 1024x768x32 full screen, on the HD 5450 (`b1abd614c`) and the HD 4600
(`48c89867b-dirty`). It logs `GAMMA: hardware`. It calls Windows'
`SetDeviceGammaRamp`, not DirectDraw. The card's table, read while it ran (`lutpeek.c`):

| `r_gamma`, set in the console | Entry 32 | Entry 64 | By its formula, doubled |
|---|---|---|---|
| 1, both | 64 | 128 | 64, 128 |
| 2, both | 180 | 255 | 181, 255 |
| 0.7, HD 4600 | 26 | 70 | 26, 71 |
| After quitting, HD 5450 | 32 | 64 | straight |

On the HD 4600 the screen no longer went through the table after quitting. The HD 5450's
video output by OBS, `r_gamma` 1 and 2: the middle of the picture goes from 95 38 38
to 202 136 128
([both](../probe/directdraw-gamma-2026-12-31/quake3-hd5450-output-gamma-1-and-2.jpg)).

The ramp doubles every value though the log says "0 overbright bits"; that is
Quake III's own choice and was not looked into. No game that uses DirectDraw's control was run.

## What it says about the 9500 GT

DirectDraw's control works once the driver claims a ramp. On that card the game calls and
the monitor does not follow the VGA DAC the driver wrote
([measured the same day](2026-12-03-github-39-nvidia-no-gamma-ramp.md)); its claim is taken back.

## Still without a ramp

- **The other Intel chips:** GMA 900 to 4500 have the palette at A000h, Ironlake where Haswell
  has it; none was read.
- **Cezanne:** DCN 2.1's own table.
- **HD 2000 to HD 4000:** Linux loads them as the X1300, whose writer exists; no card of ours to
  measure.
- **GeForce 9500 GT, 210, 9800 GT, GTS 250, GT 630, RTX 3080, FX 5200, RIVA 128, Rage 128, R200.**

Also seen: the t630 refuses 1024x768 in 256 colours. Not looked into.
