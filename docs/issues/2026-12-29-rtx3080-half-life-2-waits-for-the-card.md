# RTX 3080: Half-Life 2 draws right at 15 frames a second, waiting for the card

Date: 2026-12-29. Machine: M-Y594FB (remote help), GeForce RTX 3080, Windows
98 SE, `nvidia` package, build `ga102-s5-3`, boot 70. **Status: open. The game
works; where the time goes is measured, the cause is not proved.**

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
