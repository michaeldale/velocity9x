# FX 5200: every GDI ROP and pattern brush on the engine

Date: 2026-12-07
Machine: M-28DFMK, boot 28 (one restart, WININIT rename; the installed
V9XDISP.DRV hash-matches the build, SHA-256 44F23AD9...).
Build: f91c51fe plus this change (`f91c51fe-dirty`), config B (no
write-combining, no screen shadow).
Follows: [2026-12-07-nv34-32bpp-gdi-costs.md](2026-12-07-nv34-32bpp-gdi-costs.md),
fix 1 of its three.
Evidence: [`rop/`](../probe/m-28dfmk-nv34-fx5200-2026-12-06/rop/).

## What changed

- `nv34_2d.c` `v9x_nv34_build_rop`: any ternary ROP on the screen surface.
  ROPs that read no source go through the GDI rectangle object (4Ah); ROPs
  that read the screen as source go through the blit object (9Fh). Both
  were already in ROP_AND mode from their instance words. A brush the ROP
  reads goes to the pattern object (44h) as an 8x8 colour pattern
  (TYPE 2; Y8, R5G6B5 or X8R8G8B8 cells by depth). On a fill, a solid
  brush becomes the rectangle colour, with the ROP rewritten so that the
  source takes the pattern's place (PATINVERT to SRCINVERT). ROP CCh is
  restored after each operation, the state the other builders and the
  HAL assume.
- `gdi_nv34.c` reads the brush as s3v's PatternBlt does:
  - COLORSOLID: the first dword of Bits.
  - Dithered BS_SOLID, and colour BS_PATTERN: Bits.
  - PATTERNMONO BS_PATTERN: the Mono bytes. A 0 bit takes the DC's
    physical TextColor and a 1 bit its bkColor. The expansion to a
    colour pattern is done on the CPU.
  - Hatched and hollow brushes are refused when the ROP reads the
    pattern.
- `gdi_accel.c`: the NV34 takes every ROP except the four it already had.
  A ROP that reads the source needs a screen source (memory sources stay
  with the DIB Engine) and gets the copy's source-bounds, overlap and
  union-cursor handling. The NV34 op words are static (96 dwords; BitBlt
  runs on the caller's stack).
- V9XGDI: the decline-noise kind now mixes ten variants:
  - PATINVERT with a solid brush, and DSTINVERT;
  - PATCOPY and PATINVERT with a mono pattern brush;
  - PATCOPY with a colour pattern brush, a dithered brush and a hatched
    brush;
  - SRCINVERT and B8h (pattern, source and destination) with the screen
    as source;
  - an overlapping SRCPAINT.

  New: `/noinject` and `DeclineRopDelta`.

## Results

V9XGDI `/accel /auto /noinject` at each depth, in one boot:

| Mode | Result | Compared | FillsDelta | DeclineRopDelta | Timeouts |
|---|---|---|---:|---:|---:|
| 1024x768x32 | PASS | PASS (20) | 212 | 0 | 0 |
| 1024x768x16 | PASS | PASS (20) | 212 | 0 | 0 |
| 1280x1024x8 | PASS | PASS (20) | 212 | 0 | 0 |

The comparison covers mono, colour and dithered patterns. So the colour
pattern type, the cell packing at each depth, the pattern's screen
alignment, the mono bit order (bit 7 leftmost) and its colour sense all
match the DIB Engine, as do ROPs through the blit object, one of them
overlapping. FillsDelta was 160 on the boot 21 run with the old mix.
DeclineEngine rose by 4 at each depth, which fits the hatched variant
being refused (not counted per variant).

V9XGDIT, µs per call, before ([`V9XGDIT-first.INI`](../probe/m-28dfmk-nv34-fx5200-2026-12-06/gdi-time/V9XGDIT-first.INI))
and after ([`V9XGDIT-rop.INI`](../probe/m-28dfmk-nv34-fx5200-2026-12-06/rop/V9XGDIT-rop.INI)):

| Call | 32 bpp before | 32 bpp after | 16 bpp before | 16 bpp after |
|---|---:|---:|---:|---:|
| Drag frame, halftone, 400x300 | 5,769 | 273 | 3,243 | 165 |
| DSTINVERT 256x256 | 83,750 | 273 | 41,000 | 123 |
| PATINVERT solid 256x256 | 70,333 | 245 | 37,875 | 138 |
| PATCOPY halftone 256x256 | 19,419 | 151 | 10,714 | 83 |
| PATCOPY solid 256x256 | 130 | 128 | 11,339 | 82 |

The 16 bpp solid fill had been on the CPU. It is now on the engine, which
fits the earlier guess that RGB(40, 90, 160) is a dithered brush at
16 bpp, now drawn as a colour pattern. The flags were not read to
confirm it. The rows this change does not touch (text, uploads,
SetDIBits, icons, screen reads, lines) moved by a few percent either
way. Opaque text at 16 bpp read 974 against 774; that path is unchanged
and was not looked into.

## Not done

- Hatched brushes: still the CPU's when the ROP reads them.
- Text by mono expansion, and a push buffer in system memory (fixes 2
  and 3 of the costs record).
- Whether the owner finds the 32 bpp desktop and Mixed Genetics faster.
