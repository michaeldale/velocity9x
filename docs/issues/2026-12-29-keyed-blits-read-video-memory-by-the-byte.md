# Colour-keyed blits read video memory one byte at a time

Date: 2026-12-29. Measured on M-VEYK4N (Ryzen 9 5900HX, `1002:1638`), driver
1.13.0 (`15281c5e8`), Moorfrosch XXL at 800x600.

Status: open. Cause measured on one card; by reading, the same code runs on
every family. Fixed in the source by way 1 below, on branch
`keyed-blit-wide-reads`; no card has run the fix.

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

Owed: Moorfrosch on M-VEYK4N with the fixed HAL, and any other family.
