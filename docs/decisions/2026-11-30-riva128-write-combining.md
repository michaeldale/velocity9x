# The RIVA 128ZX's 80 ms present: an uncached frame buffer under CPU copies; write-combining takes it to 55 ms, the screen shadow takes scrolls from 190 to 15 ms

Date: 2026-11-30
Machine: M-7V636C (Pentium II 333, Intel 440LX, Windows 98, STB Velocity
128 ZXV, `12D2:0018`, 8 MiB), remote help, 800x600x16 (5:5:5).
Evidence: [`../probe/riva128-write-combining-2026-11-30/`](../probe/riva128-write-combining-2026-11-30/).

## The question

V9XWPRS has timed a 512x384 windowed present at about 80 ms on this card
in every release check since 1.0.0, DirectDraw and OpenGL alike; other
machines take 0.4-4 ms
([previous record](2026-11-30-riva128-development-build.md)).

## Where the time went (63d9fb18, boot 84)

- V9XWPRS times one `Blt` to the primary per present with
  QueryPerformanceCounter, so the 80 ms is inside that call.
- V9XTRACE snapshots around one V9XWPRS run
  (`present-snapshots-uncached/`): `CountBlt` +109, `BltClipped` +69,
  `CountBltEngine` unchanged, no idle, flip or engine wait counter
  moved. Every present was a CPU copy in the HAL.
- That is by design at 16 bpp: the engine sets bit 15 of every pixel it
  writes, which programs and DirectDraw's key emulation see, so 16 bpp
  fills and copies decline to the CPU
  ([2026-11-07](2026-11-07-riva128-16bpp-2d-bit15-visible.md)).
- The CPU copy ran on an uncached frame buffer. `V9XBOOT.INI` had no
  `MtrrWrite` line and no MTRR covered BAR1 (21000000h): the RIVA 128
  row never opted in to Stage B (`V9X_HW16_DEVICE.write_combine` 0), so
  Stage A planned slot 4 and wrote nothing. 512x384x2 bytes in 80 ms is
  about 5 MB/s.
- The scroll timer (`scrollt.c`, 20 scrolls of an 800x600 window by
  16 px) took 155-202 ms per scroll, two runs agreeing.

## The change (2fa38e83)

The row opts in with `V9X_HW16_WC_VRAM` over the 8 MiB VBE reports. The
HAL already drains the write-combining buffers before each engine kick
(`eng_nv3.c`, `d3d_nv3.c`). Installed by `run-release-checks.ps1 -Machine
riva128` (WININIT, `reset`, boot 84 to 85, 8 of 8 hashes): `MtrrWrite=ok
s=4 b=21000001 m=ff800800`.

## Measured, boot 85

| | Uncached (boot 84) | Write-combined (boot 85) |
|---|---:|---:|
| Present, DirectDraw / OpenGL (avg ms) | 80.6 / 80.5 | 55.2 / 56.4 |
| Scroll up, BitBlt / ScrollDC (ms) | 190 / 202 | 84 / 85 |
| Scroll left | 155 / 158 | 81 / 87 |
| Scroll down | 191 / 196 | 138 / 137 |
| Scroll right | 158 / 166 | 133 / 139 |

Each scroll figure is run 1; run 2 is within 5 % (both in the evidence).
The probes give the same verdicts as on 63d9fb18: V9XD32 `/bpp16` fails
T21 and V9XGLIDP fails BlendHalf (both known), the rest pass, V9XFBCMP
included.

## The screen shadow at 16 bpp (8b94c5ce, boot 86)

Reads stayed uncached and dominated, so the `nvidia` family took the
screen shadow the `vbe` and `ati` families have: GDI draws into a copy
in system memory and changes are copied out. The RIVA row asks for it
with a new `screen_shadow` value, `V9X_HW16_SCREEN_SHADOW_16BPP`: at 8
and 32 bpp its GDI draws on the engine, which would write past a shadow,
so `ddi.c` leaves it off there. Installed the same way, boot 85 to 86,
8 of 8 hashes; `V9XHW.INI` `ScreenShadow=on`.

| Scroll (ms, run 1, BitBlt / ScrollDC) | Uncached | Write-combined | + shadow |
|---|---:|---:|---:|
| Up | 190 / 202 | 84 / 85 | 15.1 / 16.0 |
| Down | 191 / 196 | 138 / 137 | 14.4 / 14.7 |
| Left | 155 / 158 | 81 / 87 | 15.5 / 15.0 |
| Right | 158 / 166 | 133 / 139 | 14.0 / 14.2 |

Run 2 within 6 % (evidence). The backward-copy penalty is gone with it.
The windowed present is unchanged at 56.0 / 56.6 ms: it copies from a
back buffer in video memory, which is still read uncached. Probe
verdicts are the same (T21 and BlendHalf known); V9XFBCMP, which
compares what GDI reads with the frame buffer, passes with 0 differing
pixels.

## What is left

- The windowed present, 56 ms, bound by uncached reads of the video
  memory back buffer.
- Nothing seen on the screen itself; the owner has not been asked.
- 8 and 32 bpp are unchanged by the shadow (off there by design), and
  not re-measured.
