# HD 4600, vsync off: 3DMark 2001 SE stopped once, out of video memory

2026-12-28, i5-4570 (HD 4600, 8086:0412), boot 634, main `8a168990` (PR 93
merged), `VSync=2`, 1024x768x32. Status: fixed the same
day (below).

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

## Cause (2026-12-28, the same day)

Not a leak: the memory was full. `V9XHEAP /watch` (new) logged the free
heap 20 times a second beside 3DMark, and a trial build logged each surface
that only stolen memory can hold. In MiB, at 1024x768x32:

| Holder | Size | Left |
|---|---:|---:|
| free before the program starts | | 25.6 |
| back buffer, Z buffer | 6.7 | 18.9 |
| two tiled copies (PR 93) | 6 | 12.9 |
| start-up logo's two pages, for its first seconds | 6 | 6.9 |
| vsync-off copy target | 3 | 3.9 |
| 3DMark: 96 targets of 128x128x32, made at once | 6 | -2.1 |

With vsync on there is no copy target, and 0.9 was left. 3DMark's targets
cannot go in the texture pool, which had 28 free.

The build without the fix stopped in 5 launches of 6 with vsync off (the
sixth is taken to have loaded after the logo had gone; not traced) and in
none of 3 with vsync on.

Killed on the way: tiled copies lost without being freed (free memory came
back whole after every run), and the desktop's change from 16 to 32 bpp
just before (it failed without one too).

## Fix

`v9x_d3d_hsw_make_room` (d3d_hsw.c): before a surface that only stolen
memory can hold is placed, the heap is asked for it; with no room the tiled
copies are given back, and the next draws take them again if room is left.
Five launches of five with vsync off got through on the logging build, each
having needed it: 40 KiB left at the 63rd target, 3 to 6 MiB after. Both
copies were back once the logo had gone.

The clean build b5b933bef passes the standard probes (boot 638) and, on
boot 639, started 3 times of 3 with vsync off and ran the whole benchmark:
27528, against 27517 before the fix.

On boots 635 and 638 Windows' MPREXE had faulted (USER.EXE 0004:1E66 on
635, not read on 638) and 3DMark's process started without a window, as on
boot 621 (docs/decisions/2026-12-26-1.12.0-release-checks.md); a restart
cleared it each time. Those launches are not counted.

## Not done

- The logo's pages are not given back early. On any card, a program that
  makes its targets while the logo shows has two screens less.
- One launch with the fix, the first after a restart, stopped with another
  error, "FATAL ERROR: failed to validate material", with memory free. The
  netbook did the same once on 2026-11-07, also a first launch at `VSync=2`
  (docs/decisions/2026-11-07-gen3-unsynced-flip-held.md). Not traced.
