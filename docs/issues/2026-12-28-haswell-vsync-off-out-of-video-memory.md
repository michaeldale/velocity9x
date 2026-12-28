# HD 4600, vsync off: 3DMark 2001 SE stopped once, out of video memory

2026-12-28, i5-4570 (HD 4600, 8086:0412), boot 634, main `8a168990` (PR 93
merged), `VSync=2`, 1024x768x32. Status: open, seen once in two tries.

3DMark 2001 SE stopped under a minute into the benchmark, after 192 flips:

    P_D3D::allocateMap - CreateTexture ( for a rendertarget) failed :
    D3DERR_OUTOFVIDEOMEMORY

On the same boot, `VSync=0` then ran past that point (stopped by us after
64 s), and `VSync=2` again ran the whole benchmark: 27517.

## What is known

- The texture pool was there: DirectX reported 64 MB of video memory.
- PR 93 keeps a tiled copy of each screen buffer the program draws into,
  taken from DirectDraw's heap whatever the vsync setting: 3 MiB each at
  this size (`v9x_d3d_hsw_shadow_target`, d3d_hsw.c). Vsync off takes one
  more block of the heap to copy frames into (hsw_scanout.c).
- The author's laptop has 64 MiB stolen and a 32 MiB pool; this PC has 32
  and 32. The author records no such stop.

## Not known

Why it failed once and not again. Memory left held by the probes that ran
just before is one possibility, not tested. How much of the heap was free
at the stop was not read.

## If it comes back

Read the free heap at the stop, and try giving the tiled copies back
before a surface is refused: they are only for speed.
