# Issue 15's GDI slowdown, measured where we can: the Carrizo scrolls alike under 1.1.0 ati and vbe, so the slowdown does not reproduce here

Date: 2026-11-30
Machine: M-XP7053 (HP, AMD GX-420GI, Radeon R7E `1002:9874`, Carrizo,
GCN 3), remote help, boot 138, on the released 1.1.0 `ati` package
(Have Disk 2026-11-30). Not the reporter's cards: issue 15's are SI
(W4100, W7000, W9000) on the Oland path; the Carrizo is GFX8 on its own
engine path. What they share is the part the report points at: the
`ati` screen shadow with no GDI engine (`GdiAcceleration=none`,
`ScreenShadow=on`) beside an engine that does DirectDraw's blits.
Evidence: [`../probe/issue15-carrizo-ati-1.1.0-2026-11-30/`](../probe/issue15-carrizo-ati-1.1.0-2026-11-30/).

Background: [the report](2026-11-28-si-cape-verde-pitcairn-tahiti-from-surveys.md#first-field-report-110-ati-on-all-three-2026-11-29)
says GDI is slower than under `vbe` on all three cards, worst on the
W9000: scrolling is slow and flickers, dragged windows leave trails.

## Release probes, 1.1.0 as found, 1024x768x32

`run-release-checks.ps1 -Baseline`, probes from `2664cb32`. V9XD32
default and `/bpp16`, V9XGLP, V9XGLIDP, V9XWPRS and V9XFBCMP pass.
V9XR3DP fails to negotiate: the probe speaks render ABI 9 (stencil,
after 1.1.0), the same mismatch seen on the G31 the same day, not a
Carrizo fault.

## Scrolling (`scrollt.c`, 20 scrolls of an 800x600 window by 16 px)

Microseconds per call, BitBlt / ScrollDC:

| Depth | Up | Down | Left | Right |
|---|---:|---:|---:|---:|
| 32 bpp, run 1 | 2,901 / 2,916 | 2,694 / 2,709 | 2,904 / 3,118 | 2,774 / 2,720 |
| 32 bpp, run 2 | 2,899 / 2,911 | 2,689 / 2,711 | 2,902 / 2,934 | 2,776 / 2,720 |
| 16 bpp | 1,668 / 1,637 | 1,383 / 1,404 | 1,637 / 1,704 | 1,386 / 1,406 |

No direction asymmetry, and the two 32 bpp runs agree within 1 %. The
only `vbe` figures with the same tool are another machine's: the R3E
(GX-412HC) under the `vbe` shadow at 2,109-2,685 µs
([2026-11-11](2026-11-11-vbe-screen-shadow-open-items.md#scrolling-in-both-directions-phase-0-owed)).
That is a slower CPU on another driver and depth, so it neither shows
nor rules out an `ati` cost.

## Windowed presents (V9XWPRS, 512x384)

| Run | DirectDraw avg / max µs | OpenGL avg / max µs |
|---|---:|---:|
| 32 bpp (release run) | 3,969 / 97,059 | 750 / 5,252 |
| 16 bpp, run 1 | 2,102 / 48,915 | 1,158 / 4,998 |
| 16 bpp, run 2 | 899 / 1,088 | 974 / 4,449 |

The first run at a depth carries spikes of 49-97 ms; the second 16 bpp
run is back at the 0.90 ms the Carrizo recorded from 0.56.0 to 0.60.0.
So the 32 bpp figure is not evidence of a slow present by itself; it was
not repeated.

## The same machine under 1.1.0 `vbe` (boots 139-140)

The released 1.1.0 `vbe` DRV/VXD/HAL and the rest were staged by WININIT
over the `ati` set (`run-release-checks.ps1 -Machine carrizo-vbe`,
`PackageDir` the unpacked release zip). The machine did not come back
from the `reset` (fourth time); someone restarted it about five hours
later. Boot 140: `V9XDISP.DRV` hashes as the `vbe` package's,
`ScreenShadow=on`, `GdiAcceleration=none`, 1024x768x16. Evidence:
[`vbe-1.1.0/`](../probe/issue15-carrizo-ati-1.1.0-2026-11-30/vbe-1.1.0/).

| 1024x768, two runs each | `ati` 1.1.0 | `vbe` 1.1.0 |
|---|---:|---:|
| Scroll at 16 bpp, per call (µs) | 1,383-1,704 | 1,367-1,721 |
| Scroll at 32 bpp | 2,689-3,118 | 2,680-3,050 |
| Windowed present at 16 bpp, DirectDraw / OpenGL (µs) | 899 / 974 | 53,195 / 53,964 |
| Windowed present at 32 bpp | 3,969 / 750 (one run, spiky) | 106,458 / 107,567 |

Scrolling is the same under both packages to within the run-to-run
spread, direction by direction: on this machine `ati` does not make GDI
slower. Presents are 50-100 times faster under `ati`, whose engine does
the copy; `vbe` reads the back buffer from video memory on the CPU.

The `ati` set was put back afterwards (`-Machine carrizo-ati110`, boot
141 to 142, 8 of 8 hashes): V9XD32 `/bpp16`, V9XGLP, V9XGLIDP, V9XWPRS
(0.83 / 0.98 ms) and V9XFBCMP pass; V9XR3DP fails to negotiate (newer
probe) ([`ati-restored/`](../probe/issue15-carrizo-ati-1.1.0-2026-11-30/ati-restored/)).

## What this settles, and what it does not

- On this `ati` machine scrolling is steady and symmetric, at
  1.4-1.7 ms (16 bpp) and 2.7-2.9 ms (32 bpp) per 800x584 copy.
- Measured since (above): on the Carrizo, `ati` and `vbe` scroll alike.
  Issue 15's slowdown does not reproduce on GFX8 with this tool.
- The W9000's own symptoms (flicker, trails) may be SI-specific and are
  not reproduced here.

The desktop was found at 640x480x16 (its saved mode, 8 bpp, does not
exist on this BIOS) and left at 1024x768x16.
