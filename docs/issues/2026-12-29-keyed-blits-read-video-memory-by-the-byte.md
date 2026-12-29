# Colour-keyed blits read video memory one byte at a time

Date: 2026-12-29. Measured on M-VEYK4N (Ryzen 9 5900HX, `1002:1638`), driver
1.13.0 (`15281c5e8`), Moorfrosch XXL at 800x600.

Status: FIXED on M-VEYK4N and the t630, confirmed by the owner in Moorfrosch,
`930bc2df4`. The code is every family's; no other family has run it.

## Reported

The owner of M-VEYK4N: Moorfrosch XXL "always draws correctly. But it's slow
as hell", with minutes of loading.

## Measured

V9XPROF, one sample a millisecond of the game's main thread, from start to
exit, 373 seconds:

| Module | Samples |
|---|---|
| V9XHAL.DLL | 364,904 (97.7%) |
| KERNEL32.DLL | 5,666 (1.5%) |
| MF-XXL.EXE | 2,031 (0.5%) |
| DDRAW.DLL | 611 (0.2%) |

No ten-second window has the HAL below 90%. Inside the HAL, three addresses
hold 364,440 of its samples:

| Address | Samples | The load just before it |
|---|---|---|
| 1D5Ah | 168,601 | the copy of a pixel, byte by byte |
| 1CAEh | 111,678 | a pixel's first byte, to compare with the key |
| 1CB7h | 84,161 | a pixel's second byte |

They lie in the module linked after `frame_grab.obj`, which the released
build's disassembly matches to `src/common/blt_key.c`: `v9x_blt_key_read` and
`v9x_blt_key_row`.

## Cause

`v9x_srccopy_body` sends every source-keyed blit to the CPU, on every family
([the 2026-11-29 decision](../decisions/2026-11-29-source-colour-keyed-blits.md),
which says no speed was checked). The loop reads each 16-bit pixel as two
single bytes, and a pixel that is drawn is read again, byte by byte: up to
four reads a pixel. When the sprite lies in video memory, each is a read
across the bus that the processor cannot cache or combine. The samples
gather at the instructions waiting for those reads.

The driver claims `DDCKEYCAPS_SRCBLT`, so a game may well put its keyed
sprites in video memory because of it.

Not measured: how the owner's memory type is set for these pages, how many
keyed blits a frame has, and the game's frame rate.

## Ways to fix it

1. Read each source row in wide loads into a small buffer in system memory,
   then compare and write from there. It keeps the CPU path, serves every
   family and can be pinned by `tests/host/test_blt_key.c`. For 16 bpp a
   16-byte load replaces up to 32 single-byte reads.
2. Let the card's engine draw the keyed copy, where it can. Faster still, but
   work for each family.

The first is the smaller step and does not stand in the way of the second.

## Also seen

The owner says the game "closes automatically" at the end of this run. There was
no error message this time; there has been one in the past, by their account.
Whether it is the game, the profiler or the driver is not known.

Files: [`../probe/cezanne-moorfrosch-2026-12-29/`](../probe/cezanne-moorfrosch-2026-12-29/)
(`V9XPROF.TXT` and the report; the sample file is 4.4 MB and is not kept here).

## The fix, 2026-12-29

`v9x_blt_key_row` reads the row in chunks of up to 240 bytes, by whole aligned
DWORDs, into a buffer on the stack, and compares and writes from there. One
load is two 16-bit pixels and nothing is read twice. A pixel is written with
one store at 16 and 32 bpp. SSE would read 16 bytes at a time, but nothing in
the driver uses or detects it, and the same code runs on a 486.

Timed on the development PC, not on a card: a 100x100 sprite at 16 bpp, both
ends in ordinary memory mapped as named, built as the HAL is (`-ox`).

| Memory | Pixels drawn | Before, ns a pixel | After |
|---|---|---|---|
| Uncached | all | 608 to 621 | 151 |
| Uncached | half | 406 to 413 | 97 |
| Write-combined | all | 575 to 594 | 50 to 52 |
| Write-combined | half | 377 to 389 | 49 to 50 |
| Cached | all | 2.0 | 2.5 |

So a sprite in cached memory costs slightly more. The host test cannot see the
speed. It gained a sweep of every depth, alignment, width around a chunk and
overlap, against the plain definition of the copy; three deliberately broken
versions fail it. The old loop fails it only where the two rectangles are less
than one pixel apart, which DirectDraw cannot ask for.

## On M-VEYK4N, `55809722b`

The full `ati` set, 9 of 9 files. The release probes pass, V9XD9 183 of 183.
The owner: "It is faster but its stuttering."

| | 1.13.0 | `55809722b` |
|---|---|---|
| Run, start to exit | 374 s | 137 s |
| Samples in V9XHAL.DLL | 97.7% | 89.9% |
| Samples at the source read | 364,440 | 121,633, one address |

The runs were played by hand and are not the same length of play, so the
totals do not give a speed-up. Between two snapshots around the second run the
driver took 10,389 blits, 25 of them by the engine, and 530 flips: about 20
blits a frame, 12 ms of reading for each, and near 4 frames a second with the
loading counted in. There is no flip count for the first run.

So one DWORD at a time is still too slow. This PC's video memory is
write-combined through the PAT (boot 257). There an SSE4.1 streaming load
fetches a whole line at once. Timed on the development PC, reads only, ns a
16-bit pixel:

| Memory | 4-byte | 16-byte (SSE2) | Streaming (SSE4.1) |
|---|---|---|---|
| Uncached | 50 to 53 | 13 to 14 | 13 |
| Write-combined | 49 to 51 | 13 | 0.3 |

It needs a CPU check the HAL does not have, and the DWORD read as the way out
for older processors.

## The streaming read, on the t630

`fdaffd7d3`: the mini-VDD reads CR4.OSFXSR, the 16-bit driver passes it on, and
the HAL adds its own CPUID; without all of it the DWORD reads stay. Measured on
the HP t630 (GX-420GI, R7E `1002:9874`), 16 bpp, a 240x200 keyed blit within
video memory, about two seconds three times:

| Driver | ns a pixel |
|---|---|
| The one it had | 1,523 to 1,570 |
| `55809722b`, DWORD reads | 268 to 270 |
| `fdaffd7d3`, first DirectDraw program after a boot | 273 to 274 |
| `fdaffd7d3`, later programs | 131 to 134 |
| `8e13eb689`, first program after a boot | 134 to 135 |
| `8e13eb689`, second | 134 to 135 |

The third row was a fault of the new build: the flag was set after DriverInit,
which reads it. `8e13eb689` sets it before. `Mtrr=cpu=001f` in V9XBOOT.INI says
Windows 98 has SSE on there. No pixel was wrong in any run, and the release
probes pass on `fdaffd7d3` and on `8e13eb689`, V9XD9 183 of 183.

Streaming is twice as fast as DWORDs here, not five times as on the development
PC. What the rest is spent on was not measured; there it was mostly the writes.
Files: [`../probe/t630-keyed-blits-2026-12-29/`](../probe/t630-keyed-blits-2026-12-29/).

## The streaming read, on M-VEYK4N

`8e13eb689`, the full `ati` set, boot 365, `Mtrr=cpu=001f`, the release probes
pass. The timed blit takes 17 to 18 ns a pixel, no pixel wrong. Moorfrosch,
played by hand again:

| | 1.13.0 | `55809722b` | `8e13eb689` |
|---|---|---|---|
| Run, start to exit | 374 s | 137 s | 93 s |
| Samples in V9XHAL.DLL | 97.7% | 89.9% | 55.2% |
| In the keyed copy, about | 97.6% | 89% | 6% |
| Flips a second, loading included | not known | 3.9 | 35 |

The owner: "yesss Its fast. But some items are flickering when moving", "That
means trucks or lives".

**The flicker is not explained.** It was not reported on the two slower
drivers, where it may not have been visible. The streaming load could be at
fault, if a line it buffered were older than the memory; so could the order of
the game's own drawing. Neither is tested.

What is left in the HAL is the plain copy: 47% of all samples are in
`v9x_cpu_copy_in`, nearly all at one address. It has the same DWORD read, and
could take the same streaming load.

Owed: the cause of the flicker, before this is merged (see below), and any
other family.

## The flicker: a likely cause, fixed on the t630

**The frames are whole.** V9XTRACE `-grab:1x10` took thirty presented frames in
three sets while the owner played, boot 365. Every truck, item and sprite is
complete in all of them, and the owner saw the flicker in that same game. A
life comes and goes in one set, just after the frog is hit; that looks like
the game's own effect. Grabbing drains the engine and slows the game, so it
can hide a fault of timing, not one of drawing.

**The gap.** After a flip the released buffer stays on screen until the flip is
done. The engine's fill and copy wait for that (`v9x_blt_flip_guard`). The CPU's
copy and colour fill did not, and every keyed blit is the CPU's. From the two
Moorfrosch runs above, blits that met a pending flip:

| | Blits | With a flip pending |
|---|---|---|
| `55809722b` | 10,389 | 448 (4%) |
| `8e13eb689` | 25,964 | 6,970 (27%) |

So the gap is older than this branch, and slow blits hid it.

**The fix**, `930bc2df4`: both ask the guard first. `flipkey.c` puts twenty keyed
sprites on the back buffer straight after each flip, 400 frames, on the t630:

| | `8e13eb689` | `930bc2df4` |
|---|---|---|
| Blits | 8,002 | 8,002 |
| With a flip pending | 2,913 | 0 |
| Waits, timeouts | 1, 0 | 399, 0 |
| Frames a second | 35.7 | 28.2 |

The frame rate falls because each frame now waits for its flip. The keyed copy
itself is as fast as before, 127 to 129 ns a pixel, and the release probes
pass. A first form of the test cleared each frame with an engine fill; that
waits, and it hid the fault.

Not shown: that this ends the owner's flicker. Settlers IV's pointer flickers a
little too, and if that game draws it on the visible page this will not help.

## On M-VEYK4N, `930bc2df4`

Boot 366, 9 of 9 files, the release probes pass. The owner: "Moorfrosch run
without flickering", "Everything else runs fluently", "both games are fully
playable". Over that session of Moorfrosch and Settlers IV, 129 of 43,936 blits
met a pending flip, 0.3%, and no wait timed out.

Left, by the owner's account:

- Moorfrosch lags in the zoom at a game's start and after a level. Not
  measured. The plain copy still reads by the DWORD.
- Settlers IV's pointer and map:
  [their own record](2026-12-29-cezanne-settlers-iv-with-the-mouse.md).

Owed: a run on another family.
