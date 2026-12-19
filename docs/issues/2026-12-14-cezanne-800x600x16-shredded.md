# Cezanne: 800x600x16 shredded on the monitor under the ati package, clean in a screenshot

Date: 2026-12-14. Status: FIXED 2026-12-18 (5d4a7a07): DCN 2.1 scans
256-byte rows, and 800x600x16 (pitch 1664) and 1600x1200x16 (3200)
were not multiples; the pitch is now rounded up, and the owner confirmed
both modes on boot 199 ([record](../decisions/2026-12-18-cezanne-scanout-pitch-256.md)).
The hypothesis below was filed before that measurement. From
[GitHub issue 27](https://github.com/michaeldale/velocity9x/issues/27)
(EinVersuchIstEsWert, M-VEYK4N, Ryzen 9 5900HX, Cezanne `1002:1638`,
Windows 98 SE on ReBIOS, DP to an AORUS FO48U).

## Reported

2026-12-13: a photo of the monitor at 800x600, 16 bpp: the whole desktop
sheared into thin horizontal strips, the teal background and icon rows
smeared across the width. "Every other setting works." A HyperSnap
screenshot of the same screen inside Windows is clean. The photo is not
kept here (its EXIF carries a location).

A picture sheared that way on the monitor and clean in memory is a row
pitch mismatch: the display reads the framebuffer with a different row
length from the one GDI draws with. A screenshot reads memory through
GDI at GDI's own pitch.

## What the records already say

- 2026-12-02, under the `vbe` package (the audio work), with the
  read-only probe V9XRNAU at 800x600x16: HUBP0's
  `DCSURF_SURFACE_PITCH` (0EB1Ch) read `340h`, 832 pixels, 1,664 bytes;
  at 1024x768 `400h`
  ([800](../probe/2026-12-02-cezanne-audio-m-veyk4n/V9XRNAU-b58-scanout-800.INI),
  [1024](../probe/2026-12-02-cezanne-audio-m-veyk4n/V9XRNAU-b58-scanout-1024.INI)).
  800x600 displayed correctly there.
- [2026-12-06 record](../decisions/2026-12-06-cezanne-dp-audio-afmt-memory-power.md):
  "at 800x600x16 the owner saw the screen totally glitched"; ReBIOS
  gives that mode a 1,664-byte pitch, which V9XMODES.INI reports; the
  owner says 800x600 worked under the `vbe` package, "so it is the ati
  row's regression; not investigated".
- The HAL's snapshot at 800x600x16 under the `ati` package (1.4.0,
  boot 100) read `ModePitch=1664`.

## Hypothesis (not measured)

`v9x_vbe_default_pitch` (enable16.c) leaves the BIOS's pitch alone only
when 4F06h's get agrees with the table pitch *and* the pitch is packed
(width x bytes). 1,664 is not 800 x 2, so it asks ReBIOS to set the
scan line through 4F06h. If ReBIOS's 4F06h set reprograms the display
(HUBP pitch) to something the GDI surface does not use, or reports one
value and programs another, the monitor shears while every readback
agrees: the P650 pattern (docs/decisions/2026-11-18-p650-vbe-palette-and-stride.md),
here on a BIOS that is itself a replacement. Why the `vbe` package
differs is part of what the probe should show.

## Probe, when M-VEYK4N is online (remote help on; owner mostly weekends)

On the `ati` set, read-only except the mode switch:

1. `info` for the boot and build; `C:\V9XDIAG\V9XBOOT.INI` at the
   current mode (the `Surface=` line and any `pitch-*` trace).
2. Live switch to 800x600x16 (`V9XMSW /set`, as on 2026-12-02), then
   `V9XBOOT.INI` / `V9XMODES.INI` again: the `pitch-corrected`,
   `pitch-unsettable`, `pitch-bios-view` or no trace line, and the
   pitch the driver chose.
3. `C:\V9XDIAG\RNAU\V9XRNAU.EXE` scanout capture at 800x600x16: HUBP0's
   `DCSURF_SURFACE_PITCH` and `SURFACE_CONFIG` against the driver's
   pitch.
4. A screenshot through the agent, and ask the owner what the monitor
   shows.
5. Back to 1024x768x16.

If the driver's pitch and HUBP's differ, the fix is which one wins on
this family (leave the BIOS's stride, as `pitch-bios-view` does for
non-VGA controllers, or program HUBP's pitch from the HAL's DCN 2.1
backend); written up in docs/decisions/ with the readings.

## Probe run, cause found and fixed (2026-12-18)

Boots 198-199, [record](../decisions/2026-12-18-cezanne-scanout-pitch-256.md).
The hypothesis above is dead: at 800x600x16 the driver and HUBP0 both
use 1664, and the frame buffer matches GDI's shadow (V9XFBCMP
`Differ=0`). The two ReBIOS modes whose pitch is not a multiple of 256
bytes shear (800x600x16 at 1664 and, predicted then confirmed, 1600x1200x16
at 3200); 800x600x32 at 3328 does not. The Cezanne row now rounds every
mode's pitch up to 256 bytes and ReBIOS's 4F06h set takes it: the owner
saw both modes right ("No glitches anymore", "Also working").

Status: fixed on branch `cezanne-outstanding`, run on M-VEYK4N.
