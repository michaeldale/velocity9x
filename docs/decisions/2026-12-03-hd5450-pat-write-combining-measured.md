# HD 5450: the ati PAT fallback write-combines; FbWrite 74.9 to 2,958.9 MB/s

Date: 2026-12-03. Machine: the i5-4570 (W9QI5A83), HD 5450 (Cedar
1002:68F9), 800x600x16 desktop, the whole ati set from `e7eaab0e` (main,
with the PAT fallback of 4f3141c7). Boots 318-320. dispbench `381b802`
(tools rebuilt by its run-checks), `run-bench.ps1 -ConfigId
w9qi5a83-hd5450-v9x-ati -Environment metal -Tools DBTIME,DBGDI,DBDD`.
Results in dispbench `docs/results/w9qi5a83-hd5450-v9x-ati/`
`20261203-102717` (on) and `20261203-103105` (off).

## Why

This BIOS covers the card's BAR at E0000000 with an uncached MTRR pair
(pair 6), so the MTRR route refuses (r=11) and the PAT fallback
([2026-12-02-ati-no-pat-write-combining.md](../issues/2026-12-02-ati-no-pat-write-combining.md))
types the 128 MiB mapping: `PatWrite=ok pages=00008000 hi=00070101`. A
typed page table says nothing about the bus. This measures it.

## Method

- On: boot 318 as installed.
- Off: an empty `C:\V9XDIAG\NOWC.TXT`, reset, boot 319:
  `MtrrWrite=refused`, `PatWrite=off-marker` (the fallback skipped; the
  mini-VDD's own `PatReserve=ok pages=00000050` is unrelated and stays).
- Restored: the marker renamed to `NOWC.OLD` by WININIT, reset, boot
  320: `PatWrite=ok pages=00008000` again.

## Result

| | PAT on (boot 318) | off (boot 319) |
|---|---|---|
| FbWrite (MB/s) | **2,958.9** | 74.9 |
| FbRead (MB/s) | 51.8 | 9.2 |
| MemFill (MB/s, system memory) | 30,975.2 | 30,918.2 |
| GDI bitmap to screen 256x256 (MB/s) | 2,324.9 | 73.5 |
| GDI bitmap to screen 128x128 (MB/s) | 1,919.5 | 72.0 |
| DD Blt system to video 512x512 (MB/s) | 2,963.6 | 149.0 |
| DD Blt video to video 512x512 (engine, MB/s) | 5,478.1 | 5,481.6 |

CPU writes to the frame buffer are 39.5 times faster with the fallback;
everything the CPU draws to the screen follows. The engine's own copy
and system-memory fills are unchanged, as they should be: only the
CPU's path to the BAR changed. FbRead also rose (9.2 to 51.8 MB/s); WC
reads are still uncached reads, so that rise is not explained here.

## What this says

- The fallback does what it was written for on an Intel CPU: the same
  shape as V9X-5E7GFS's HD 5770, whose owner reported 2D fixed with the
  same build (V9X-H57WX0).
- It says nothing about the W9000 that stopped at boot on that build,
  nor about an AMD CPU.
