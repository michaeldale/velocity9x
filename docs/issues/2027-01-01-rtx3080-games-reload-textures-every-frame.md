# RTX 3080: games load their textures again every frame

Date: 2027-01-01. Machine: M-Y594FB (remote help), GeForce RTX 3080, 2 GiB
of RAM, Windows 98 SE, `nvidia` package. **Status: open. Fixed for every
full screen mode but the desktop's own, where a game still has 94 MiB.**

## What was seen

Hitman: Blood Money's menu ran at 2 frames a second and F.E.A.R.'s first
scene at 3. In both, Direct3D placed 140 to 200 textures in every frame
(`TexturePlaced` over `FlipHandled` in V9XTRACE's snapshots).

## Cause

The games had more textures than the memory they were given, so each frame
pushed out what the next one needed.

- In a mode other than the desktop's, every DirectDraw surface is in one
  block of locked system memory, 64 MiB at most.
- In the desktop's own mode they are in the card's memory, 94 MiB.
- By a trace of its calls, Blood Money makes 571 managed textures of
  66.8 MiB and 34.6 MiB of targets, before its screens and depth buffers.

Half-Life 2 had the same fault on 2026-12-29, when the 94 MiB were 46
([record](2026-12-29-rtx3080-half-life-2-waits-for-the-card.md)).

## The change

- The block is 256 MiB at most, still no more than a quarter of the PC's
  memory, and half of that again each time Windows refuses. A PC needs
  1 GiB for all of it.
- The driver's own tiled copies of textures get 256 MiB too, from 64, and
  2,048 records, from 1,024. They are looked up by a hash now: every draw
  read the whole table for each texture.
- The channel's page table has three directories of 512 MiB where it had
  one. Surfaces are at 20000000h and the tiled copies at 40000000h.

## Measured

The same scenes and the same script, builds `decltypes-1` and `bigmem-2`
([runs](../probe/ga102-game-memory-2027-01-01/runs.txt)).

| | Before | After |
|---|---|---|
| Blood Money, menu, 1280x1024 | 2.1 to 2.4 frames/s, 140 to 160 textures a frame | 8.6 to 8.7, none |
| F.E.A.R., control room behind its pause menu, 1024x768 | 2.8 to 3.0, 196 to 203 a frame | 45.4 to 46.2, none |

The code as merged, `bigmem-4` on boot 179: V9XD9 whole and `/hwvs` and
V9XD32 pass, and Blood Money's menu gives 8.6 and 8.7.

F.E.A.R.'s opening film on the new build ran at 40 to 117 frames a second
in six samples ([picture](../probe/ga102-game-memory-2027-01-01/fear-control-room.png)).
In the seventh, 66 seconds that end at the briefing, 11,370 textures were
placed. That span includes a change of scene; how much of it was loading
was not looked into.

## Left

- **The desktop's own mode.** F.E.A.R. at 1920x1080 fell to 2.4 frames a
  second with 130 textures a frame in one sample of the new build. The
  driver maps 112 MiB of the card's memory there, and the card's 3D memory
  starts at 128. Until then: run the game at another size than the
  desktop's.
- **Blood Money's menu is still slow** with nothing being reloaded. Not
  looked into.
- V9XTRACE does not show the size of the block Windows granted.
