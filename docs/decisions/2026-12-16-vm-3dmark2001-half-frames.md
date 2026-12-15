# 3DMark 2001 SE on VMware: half frames shown by every drain, and 16 MiB of video memory

Date: 2026-12-16. Plan: [vm family](../plans/vm-family.md), Phase 5c.
Machine: the VMware Workstation 26 Windows 98 SE guest, 512 MiB, DirectX
9.0c, boots 40 to 44. Captures are the host's (`vmrun captureScreen`), in
[vm-3dmark2001-2026-12-16](../probe/vm-3dmark2001-2026-12-16/).

3DMark 2001 SE build 330, free edition, its defaults: 1024x768x32, 32-bit
textures, Z24, double buffered, D3D software T&L. Michael accepted its
licence in chat.

## Results

Scores are recorded, not compared.

| Build | Boot | Score | Picture |
| --- | --- | --- | --- |
| As committed (`22638a65`) | 40 | 3,091 | sky panels, hillsides and whole skies missing |
| Write back only what the CPU touches | 43 | stopped after Dragothic | every frame whole; sky panels still missing, white skies |
| And textures in guest RAM | 44 | 8,306 | right by eye in every capture |

Boot 44's V9XTRACE: 13,263,067 draws, 560,280,809 triangles, none refused.
3DMark skips Nature, both bump mapping tests and both pixel shader tests:
the engine claims no pixel shader, EMBM or DOT3.

The same build passes V9XD32 (default, `/bpp16`, `/ddi7`), V9XGLP and
V9XGLIDP, and 3DMark 99 MAX completes (33,295, none refused).

## What the guest disputed

1. **"The host clips them for their depth."** The missing pieces looked like
   triangles the host threw away. Counted: 7 vertices of 27.8 million
   triangles had a Z outside 0 to 1. Dead.
2. **"Raise `svga.vramSize`."** Set to 64 MiB, VMware 26 wrote 16 MiB back
   (`ConfigDB: Setting svga.vramSize = "16777216"`), and the adapter reports
   16. Video memory is 16 MiB for every user.

## Cause 1: a drain wrote back every target

The first engine wrote every render target back to video memory on any
drain, and DirectDraw drains for each Lock. A texture locked in the middle
of a frame therefore wrote back a half-drawn back buffer. Every other flip
puts the back buffer at the visible page, so the half frame was shown. The
evidence was in the captures: the broken ones also lacked the on-screen
display, which is drawn last, and some held a cleared screen alone.

A surface now goes back only when the CPU is about to touch that surface: a
Lock of it, either side of a Blt or TEXBLT, or the flip that shows it. That
is a new engine hook, `cpu_access`, since a drain does not say which surface
it is for. Car Chase went from about 28 to about 60 fps, each Lock having
cost a 3 MiB write-back.

## Cause 2: textures that did not fit

Two 1024x768x32 buffers and their Z take 9 of the 16 MiB. What did not fit
was drawn without its texture: grey in fog, white elsewhere. The GMA 950
drew the same white sky until it had its texture pool
([issue](../issues/2026-11-07-gma950-3dmark2001se-dragothic-sky-white.md)).

The same mechanism serves here. The end of the block of guest RAM is
DirectDraw's heap 1, textures only: 24 MiB of 64, or 12 of 32; none of a
smaller block. The block's limit goes from 32 to 64 MiB, an eighth of a
512 MiB guest, and Windows' page count is rounded up to a whole 16 MiB,
since it reads just under every power of two. The heap is not inside the
frame buffer's mapping, so its offset from it wraps.

## Not known

- A game.
- Guests with less memory. A 256 MiB guest should get 32 MiB, 12 of it for
  textures; not run.
- Whether sampling the heap in place, with no second copy, is worth its
  placement rules.
- `M64Refused=1` on boot 43, a texture format the engine did not know; it
  did not come back on boot 44 and was not traced.
