# R7 250 in the i5-4570: the CP window was uncached under the PAT route; 3DMark 2001 SE 2537 to 5299

Date: 2026-12-04

Machine: W9QI5A83, i5-4570, Radeon R7 250 (Oland XT `1002:6610`),
1024x768x32, compressed textures, D3D software T&L, `VSync=0`. Michael
asked why the run after the viewport clip
([record](2026-12-04-r7-250-3dmark2001se-after-viewport-clip.md), 2537)
was far below the Oland's 4234-4860 on W9QI0DAD
([record](2026-11-18-oland-clocks-left-by-the-bios.md)). This is that
comparison, made on request.

## Ruled out

- **Clocks.** `V9XCLK.TXT` on boot 336: `LastSet=set`, 39,999 / 99,998
  (10 kHz), the 400/1000 MHz the driver sets.
- **Vsync.** The W9QI0DAD runs had it on (Car Chase at 59-61 fps); this
  one had it off. That can only lower the old scores.

## Cause

Boot 336's `V9XBOOT.INI`:

```
Aperture=m=12 bar=0 pci=1 b=e0000000
Mtrr=... r=11 ...
Mtrr6=e0000000 e0000800
MtrrWrite=refused
PatWrite=ok pages=00008000 hi=00070101
```

The i5-4570's BIOS covers the 512 MiB from E0000000 with an explicit UC
range, so the MTRR plan refused (11, already covered) and the ati
family's PAT fallback (4f3141c7) write-combined the 128 MiB frame-buffer
mapping. The CP's window at BAR0 + 240 MiB - ring, vertex arena, shader
copies - is a separate mapping, and the fallback did not touch it. On
W9QI0DAD the MTRR route's `V9X_HW16_WC_BAR256` covered it. The
[GCN batch-cost record](2026-11-18-gcn-batch-cost.md) had already found
this window uncached once, on the MTRR route, and write-combining it was
one of that record's changes.

## Fix

`ati_wc16.c` remembers that the mapping's PAT cover took, and with which
MTRR reason, and `v9x_ati_write_combine_window_leaf` covers the window the
engine hook maps, once. The Oland's hook records the result as
`OlandRingPat` in `V9XHW.INI` (pages, or 40000000h | plan reason, or
80000000h | the mini-VDD's). Carrizo, Mullins and the Evergreen rows,
whose windows are the same design, call it too, unrecorded.

## Measured

Boot 337, build from main 196f1389 plus this change (`-dirty`),
`OlandRingPat=00000400` (all 4 MiB). Same settings and the same three
grabs as boot 336:

| Test | boot 336 | boot 337 |
|---|---|---|
| **3DMarks** | **2537** | **5299** |
| Car Chase low / high | 24.0 / 16.2 | 54.8 / 40.2 |
| Dragothic low / high | 28.3 / 12.3 | 58.4 / 46.8 |
| Lobby low / high | 51.2 / 29.1 | 53.1 / 51.9 |
| Nature | 17.5 | 42.9 |
| Fill single / multi (MTexels/s) | 599.4 / 1502.4 | 450.9 / 1507.4 |
| High polygon 1 / 8 lights (MTri/s) | 1.0 / 1.0 | 6.0 / 5.0 |
| Environment / DOT3 bump | 12.4 / 11.9 | 58.7 / 58.3 |
| Vertex / Pixel / Advanced PS | 15.7 / 57.7 / 4.3 | 43.2 / 59.6 / 27.3 |
| Point sprites (MSprites/s) | 0.5 | 5.8 |

The vertex-bound tests moved most, as uncached vertex and packet writes
predict. Single-texture fill fell from 599 to 451; one run each, not
investigated.

## Not established

- Carrizo, Mullins and the Evergreen rows: built, not run. Any of them
  on a BIOS that marks its BAR UC took the same uncached path.
- Field reports from PAT-route machines (HD 5770 V9X-5E7GFS, issue 15's
  W9000) were taken without the window covered.
- One run each; vsync off, so not comparable with Michael's vsync-on
  scores.
