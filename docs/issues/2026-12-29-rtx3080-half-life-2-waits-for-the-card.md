# RTX 3080: Half-Life 2 draws right at 15 frames a second, waiting for the card

Date: 2026-12-29. Machine: M-Y594FB (remote help), GeForce RTX 3080, Windows
98 SE, `nvidia` package, build `ga102-s5-3`, boot 70. **Status: open. The game
works. Clearing on the card itself took the same scene from 14.7 to 19.7 frames
a second on 2026-12-30; most of that waiting is still there. The heavier part, at 2, ran
out of texture memory: fixed the same day, 19 to 23. With vertices on the chip
all of the opening holds 29, every second refresh (at the end).**

## The game

The first DirectX 9 game on this card, the owner's copy, 1920x1080, 32-bit. The
owner played it: no glitches so far, not at length, and a low frame rate.

The menu and the opening scene were also looked at in the driver's own pictures,
and are right as far as can be told without another card's beside them
([menu](../probe/ga102-hl2-2026-12-29/menu.png),
[opening](../probe/ga102-hl2-2026-12-29/opening.png)). No draw was refused in
the whole session. Two of its contexts drew 795,053 and 2,034,340 triangles
through the path for pixel shaders above 1.1. Which versions those are is not
known: the shader log was already full.

## Where the time goes

The opening scene shows 14.7 to 14.9 frames a second, 68 ms each; the menu, 59.
V9XPROF's samples of the main thread, 200 to 420 s into a run of that scene:

| | Share | Of 68 ms |
|---|---|---|
| Waiting for the card to finish (`v9x_ga102_3d_wait`) | 47 % | 32 ms |
| Waiting for the monitor (`v9x_vga_in_vblank`) | 21 % | 14 ms |
| Everything else, the game itself included | 32 % | 22 ms |

Turning the wide vertices out and writing them is about 3 %. So the
expectation, told to the owner before this was measured, that vertices on the
CPU hold the game back is wrong for this scene.

Nor is it the drawing. The scene's 89 draws cover at most 10 screens' worth of
pixels, and `V9XD9 /gputime` fills 30 times 1024x768 in 3.2 ms
([report](../probe/ga102-hl2-2026-12-29/V9XD9-gputime.txt)): 2 to 3 ms.

## Suspected

Each frame clears colour four times (`Dp2Clear2EngineColor`, 2,002 in 500
frames). A Z clear is a method on the tiled buffer. A colour clear is not: by
the code it writes the tiled copy of the target back, waits, fills the
target's plain memory with the copy engine, and forgets the tiled copy, so the
next draw loads it again. At 1920x1080 that is up to three passes over 8 MB, and
a wait, for each.

The times of those copies were not measured, so this is a reading of the code
that fits the numbers, not a proof.

## Next

- Clear colour in the tiled copy, as depth is, and load nothing for a target
  that is cleared whole. Then the same profile again.
- A scene of play rather than the opening, whose people and maps cost the CPU
  more.
- Loading: about 90 s before the scene is up, most of it sampled inside
  KERNEL32. Not looked into.

## 2026-12-30: colour cleared in the tiled copy

Build `ga102-clr-1`, boot 71. Two changes:

- A Direct3D colour clear is the 3D class's own, drawn in the tiled copy behind
  the draws before it. A target cleared whole is not loaded first.
- A draw or clear no longer waits for a flip that is taking its page off the
  screen, since neither touches the page. The copy back into the page waits
  instead.

V9XD9 and V9XD32 pass whole, and 3DMark 2001 SE gives 8,645 against 7,116. The
opening scene looks as before.

The frame rate was read every 15 to 20 s through the scene this time
(`hl2fps`), since it is not one scene but several:

| Part | Triangles a frame | Before | After |
|---|---|---|---|
| Early | 7,400 to 9,600 | 14.9 at 10,200 | 26 to 28 |
| Middle | 33,000 | not measured | 2 |
| Late | 12,300 | 14.7 | 19.7 |

One reading each, at matching triangle counts, not the same frame. Flips wait
for the monitor, so the steps are coarse.

A new profile of the late part: 38 % waiting for the card, 29 % for the
monitor. So the clears were part of the wait and not all of it. What the card
does for the remaining 19 ms or so of a frame is not known. The copies back
into plain memory at each flip and at the one texture lock a frame are left,
and were not timed.

## The middle part: textures placed again every frame

At 2 frames a second the driver places over 100 textures in video memory every
frame (3,286 in 29 frames), and none in the late part. That is what the runtime
does when the textures of one frame do not fit: it throws some out and uploads
them again for the next. The old build's count, 70,736 since its start, says it
did the same.

Likely, not measured: DirectDraw has 64 MiB here, and at 1920x1080 every page,
target and depth buffer takes 8 of them. The depth buffers' share holds nothing,
as this engine keeps its own.

## Next

- Time one copy back at 1920x1080, and count them a frame.
- See what the 64 MiB hold in the middle part, and whether depth buffers need
  their share.

## 2026-12-30: 94 MiB for DirectDraw

Build `ga102-mem-1`, boot 72. In the mode Windows started in, DirectDraw's heap
was 18 to 64 MiB of the card's memory, 46 in all, and is 18 to 112 now. The
survey of [2026-12-27](../decisions/2026-12-27-ga102-copy-engine.md) read that
memory as unused. The graphics channel's addresses were full, so its window for
these surfaces moved down and the converted modes' screen went into its end.

With it:

- 1,024 textures can have tiled copies instead of 512.
- A DXT texture, or a chain that comes as its top alone, that finds no room is
  answered as out of memory, so the runtime throws another out. Before, the
  first was made and then not drawn, and the second lost its smaller levels.

The whole mapping took (`DpmiMap=07000000:ok`, `PatWrite=ok pages=00007000`).
V9XD9 and V9XD32 pass whole. 3DMark 2001 SE gives 8,601 against 8,645.

Half-Life 2's opening again, with the readings of the build before beside it:

| Part | Triangles a frame | `ga102-clr-1` | `ga102-mem-1` |
|---|---|---|---|
| Early | 7,200 to 9,600 | 26 to 28 | 28.5 |
| Middle | 15,000 to 33,500 | 2, over 100 textures a frame | 19 to 23, 131 textures in all |
| Late | 12,300 | 19.7 | 19.5 |

Two frames either side of the middle part look right
([one](../probe/ga102-hl2-2026-12-29/opening-boot72.png)). By their triangles,
9,400 and 10,900, neither is from it, so its own picture has not been looked at.

This helps the desktop's own mode only. In every other full-screen mode the
surfaces are in system memory, up to 64 MiB, and nothing changed there.

## Next

- Time one copy back at 1920x1080, and count them a frame: 38 % of the late
  part's time was waiting for the card.
- A scene of play.
- Loading, about 90 s.

## 2026-12-30: vertices on the chip

Build `ga102-vs-2`, boot 98
([record](../decisions/2026-12-30-ga102-vertices-on-the-chip.md)). The opening
runs at 23 to 27.5 frames a second for its first 20 seconds or so and at 29.1 to
29.3 from there to the end, over 80 s of readings. That is every second refresh
of the screen. Reading it as waiting for the card left out the runtime's own
vertex work, which was in the 32 % called everything else.

Still open: what keeps it from every refresh, a scene of play, and loading.
