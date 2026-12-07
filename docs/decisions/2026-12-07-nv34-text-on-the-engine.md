# FX 5200: GDI text on the engine, after a hang at boot

Date: 2026-12-07
Machine: M-28DFMK, boots 28 to 32.
Follows: [2026-12-07-nv34-rops-and-pattern-brushes.md](2026-12-07-nv34-rops-and-pattern-brushes.md);
fix 2 of [2026-12-07-nv34-32bpp-gdi-costs.md](2026-12-07-nv34-32bpp-gdi-costs.md).
Evidence: [`text/`](../probe/m-28dfmk-nv34-fx5200-2026-12-06/text/),
[`text-negx/`](../probe/m-28dfmk-nv34-fx5200-2026-12-06/text-negx/),
[`3d/V9XN343D-expand.INI`](../probe/m-28dfmk-nv34-fx5200-2026-12-06/3d/V9XN343D-expand.INI).

## What changed

- `nv34_2d.c` `v9x_nv34_build_expand` builds the opening of
  xf86-video-nv's CPU-to-screen colour expansion on the GDI rectangle
  (NVSubsequentScanlineCPUToScreenColorExpandFill): the surface, the
  rectangle format, MONOCHROME_FORMAT 1 (CGA6), then the one- or
  two-colour clip, colours, size and point. `gdi_nv34.c` streams the
  rows of GDI's string bitmap into the push buffer, at most 128 data
  dwords per method, and ends with xf86-video-nv's tail (a write to the
  blit's source point).
- `gdi_accel.c`'s text callbacks take the NV34:
  - the string bitmap through the expansion;
  - the opaque rectangle through the plain fill;
  - text at 32 bpp too.

  `GdiAccelText` defaults to on for this engine.
- To make room in `_TEXT`: `pat.c` and `vbe16.c` went to LEAFCODE (as on
  ati; `v9x_pat_plan_wc` is now V9X_LEAF_FAR, and the family defines
  V9X_VBE16_LEAF). V9X_GDI_TEXT_OP moved to `gdi_accel.h`.
- V9XN343D gained `/expand`.

## The hang (boots 28 to 30)

The first build froze the machine on its restart: boot 28's warm reboot
never came back, and the owner power-cycled it. Boot 29 came up on the
same driver with the GDI arm poisoned:

- the counters show one string accepted, one idle timeout, then
  `Poisoned=1`; no fill had reached the engine before it;
- every later call went to the CPU (V9XGDIT: the drag frame took 25.6 ms
  at 32 bpp).

A register snapshot taken later (V9XN34MM) showed PGRAPH off in
PMC_ENABLE (07110111h) and PFIFO's channel registers at reset values.
That snapshot was taken after a mode switch, though, so it was not
proof by itself.

V9XN343D `/expand` then ran five variants of the expansion on the live
channel (boot 30, on the rolled-back driver), at 8, 16 and 32 bpp. Every
kick reached idle with no trap, and nothing outside the regions changed:

| Variant | What | Result |
|---|---|---|
| X1 | xf86-video-nv's sequence, no MONOCHROME_FORMAT | bit 0 leftmost (LE), exact |
| X2 | MONOCHROME_FORMAT 1 (CGA6), opaque | bit 7 leftmost, exact |
| X3 | CGA6, transparent | exact; clear bits leave the pattern |
| X4 | CGA6, clipped 3 pixels and one row in | exact |
| X5 | the boot-29 shape: one dword a row, 13 rows | exact |

So the words were right. The fault was in the gate. BitBlt tests that
the HAL's channel is live before it draws (`v9x_gdi_nv34_live`); the
text path did not. The HAL brings the channel up lazily
(`eng_nv34.c`, on its first validation), which happens during startup
but after Windows has drawn its first text. That fits every
observation:

- boot 29's first engine operation was a string, sent into an engine
  nobody had brought up;
- the snapshot found it still off, because the poisoned arm never
  called the HAL;
- writing USER_PUT to an unconfigured PFIFO plausibly froze boot 28's
  restart, though that was not reproduced.

ExtTextOut's NV34 gate now tests the channel as BitBlt does. A string
drawn before the HAL is up goes to the DIB Engine.

## Two more fixes found on boot 31

Boot 31's drawing comparison passed at all three depths, but V9XGDIT's
text time had not moved (1,617 µs against 1,680). The counters showed
about 4,500 strings accepted and redrawn in software. The reject mask
had bits 12 (coordinates) and 13 (a callback failed) set:

- **A negative x.** V9XGDIT draws at x 0, and GDI's bitmap for that
  string starts left of the surface. The callback refused a negative x
  for every engine. The NV34 now takes it: the point word is a 16-bit
  two's complement and the clip cuts it (xf86-video-nv's
  LEFT_EDGE_CLIPPING_NEGATIVE_X; host-tested). The other engines'
  checks are unchanged.
- **A 32 bpp background colour.** 6 of V9XGDI's 74 strings at
  1024x768x32 fell back because the opaque rectangle's colour had a top
  byte that was neither 00 nor FF, which the fill builder refuses. The
  plain fill now drops such a top byte (X8R8G8B8 writes 00 there
  anyway); FF (WHITENESS) still passes as before. Which colours carried
  the odd byte was not looked into.

## Results (boot 32, build BFD96387...)

V9XGDI `/accel /auto /noinject`:

| Mode | Result | TextBitmapsDelta | TextFallbacksDelta | Timeouts |
|---|---|---:|---:|---:|
| 1024x768x32 | PASS | 74 | 0 | 0 |
| 1024x768x16 | PASS | 74 | 0 | 0 |
| 1280x1024x8 | PASS | 74 | 0 | 0 |

`TextFallbacks=0` for the whole boot, which includes V9XGDIT's roughly
3,800 strings.

V9XGDIT, µs per 48-character TextOut:

| Call | 32 bpp before | 32 bpp after | 16 bpp before | 16 bpp after |
|---|---:|---:|---:|---:|
| Opaque | 1,617 | 168 | 1,005 | 156 |
| Transparent | 390 | 258 | 301 | 115 |

The before column is boot 31 (everything fell back), close to boot 28's
CPU figures (1,680 and 412 at 32 bpp).

## Process notes

- Stopping a backgrounded `sh` script with TaskStop ended its wrapper
  only. The script's children kept retrying and ran the test sequence
  when boot 29 came up. Stop the whole process tree.
- The restore to 1280x1024x8 on boot 29 likely reset the engine and
  lost the hung state the snapshot was meant to capture. Read
  registers before any mode change.

## Not done

- The push buffer in system memory (fix 3 of the costs record).
- Whether the owner finds 32 bpp and Mixed Genetics faster.
