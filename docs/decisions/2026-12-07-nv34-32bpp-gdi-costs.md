# FX 5200 at 32 bpp: what the desktop's GDI calls cost, and which are on the CPU

Date: 2026-12-07 (run at 2026-12-06 23:40Z).
Machine: M-28DFMK, boot 27, 800x600, config B (no write-combining, no
screen shadow; [record](2026-12-06-nv34-no-shadow-freezes.md)), driver
from 5f8dc2f0 (GDI fills and copies on the engine at 32 bpp).
Tool: V9XGDIT, new here (`tools/diag/gdi_time_win32.c`), built from
971227c1 plus itself (`971227c1-dirty`). Evidence:
[`V9XGDIT-first.INI`](../probe/m-28dfmk-nv34-fx5200-2026-12-06/gdi-time/V9XGDIT-first.INI).

## Why

The owner still finds the 32 bpp desktop laggy after GDI's fills and
copies moved to the engine. In particular, dragging window outlines is
slow, and a game (Mixed Genetics) is slower at 32 bpp than at 16. The
32 bpp record ([2026-12-06](2026-12-06-nv34-gdi-32bpp.md)) took no
timing.

## What was run

`V9XGDIT 32 16` sets each depth with ChangeDisplaySettings (no registry
write) and times thirteen call kinds on a topmost 640x480 popup window.
Each kind repeats for at least 600 ms of GetTickCount, after one untimed
call, and ends with a GetPixel. The registry mode was restored
(`Restore=0`). Microseconds per call:

| Call | 32 bpp | 16 bpp | Where it runs |
|---|---:|---:|---|
| PatBlt PATCOPY, solid brush, 256x256 | 130 | 11,339 | engine at 32; CPU at 16 (below) |
| BitBlt screen to screen, 256x256 | 254 | 129 | engine |
| Drag frame: 4 PATINVERT strips, halftone brush, 400x300, 4 thick | 5,769 | 3,243 | CPU |
| PatBlt DSTINVERT, 256x256 | 83,750 | 41,000 | CPU |
| PatBlt PATINVERT, solid brush, 256x256 | 70,333 | 37,875 | CPU |
| PatBlt PATCOPY, halftone brush, 256x256 | 19,419 | 10,714 | CPU |
| TextOut, 48 characters, opaque | 1,563 | 774 | CPU |
| TextOut, 48 characters, transparent | 398 | 287 | CPU |
| BitBlt from a memory DDB, 256x256 | 23,076 | 11,320 | CPU |
| SetDIBitsToDevice, 32 bpp DIB, 256x256 | 19,354 | 19,218 | CPU |
| DrawIcon, 32x32 | 2,350 | 1,147 | CPU |
| BitBlt screen to memory, 256x256 | 59,363 | 24,000 | CPU |
| 32 lines, 256 rows each | 2,985 | 2,857 | CPU |

## What it says

- **The CPU writes video memory at about 11.5 MB/s and reads it at about
  4.4 MB/s.** The DDB upload writes 256 KiB in 23 ms at 32 bpp, 128 KiB
  in 11.3 ms at 16. The screen read takes 59 ms for 256 KiB. DSTINVERT,
  a read and a write of each pixel, costs about the sum of the two.
  Everything the CPU draws costs bytes, so 32 bpp costs twice what 16
  does. The table shows that for every CPU row except lines, transparent
  text and SetDIBits.
- **The drag outline is the CPU's.** A frame costs 5.8 ms at 32 bpp. A
  drag erases and redraws it on each mouse move, about 11.5 ms, more for
  a larger window. Only PATCOPY (solid), BLACKNESS, WHITENESS and SRCCOPY
  reach the engine (gdi_accel.c's ROP gate); every other ROP, and every
  brush that is not a solid colour, reads and writes through the CPU.
- **Text is the CPU's**: 1.6 ms for an opaque 48-character string at
  32 bpp.
- **Probably dithering, not checked:** the solid fill at 16 bpp ran on
  the CPU. RGB(40, 90, 160) is not exact in R5G6B5, so the DIB Engine
  probably realized it as a dithered pattern, which the gate refuses as
  not COLORSOLID. The GDI counters would confirm it; they were not read.
- Lines, transparent text and SetDIBits barely change with depth. Their
  cost is per pixel or in format conversion, not in bytes.

## What would help, by size of the win

1. **Every ROP, and pattern brushes, on the engine.** The setup already
   binds xf86-video-nv's ROP (43h) and pattern (44h) objects, and the
   GDI rectangle and blit classes draw through them. This moves the drag
   frame from 5.8 ms to well under a millisecond, and the full-area
   inverts from 70 to 84 ms to well under one. Taking the DIB Engine's
   realized 8x8 pattern also puts dithered 16 bpp brushes on the engine.
   What has to be measured: the realized brush layout for mono patterns,
   and that the pattern's alignment matches the DIB Engine's. V9XGDI's
   comparisons decide both.
2. **Text by monochrome expansion** on the GDI rectangle class (as
   xf86-video-nv's CPU-to-screen colour expansion): one bit a pixel
   through the push buffer instead of four bytes a pixel on the bus.
3. **A push buffer in system memory.** The push buffer is in video memory
   (7EF0000h), behind the same uncached 11.5 MB/s. That bounds anything
   fed through it: image-from-CPU uploads, icons, and the Direct3D HAL's
   vertices (plan Phase 4). A buffer in locked system memory, which the
   card reads by bus mastering, removes the bound. It is a design change
   to the channel, not designed yet.

Uploads and SetDIBits gain nothing from 1 or 2. They are writes either
way until 3 exists. The game's slowdown at 32 bpp fits a game that draws
with the CPU into video memory, but that was not measured.
