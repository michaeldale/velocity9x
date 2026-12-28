# RTX 3080: Hitman: Codename 47 ran out of the memory the driver gave it

2026-12-28, M-Y594FB (GeForce RTX 3080, Windows 98 SE, desktop 1920x1080x32).
Boot 51 runs the code of `5e9db7bce`; boot 52 runs this change, build
`hitman-1`. Issue:
[first games' faults](../issues/2026-12-28-rtx3080-first-games-faults.md),
item 7. The game draws at 1280x1024x32 with a 32-bit Z buffer.

## Full screen: textures thrown out, and draws dropped

Every mode but the one Windows started in draws in a block of system memory,
16 MiB until now. The screen, back buffer and Z buffer take 15.7 MB of it.

Between two snapshots of the owner's play on boot 51:

| Counter | Before | After |
|---|---|---|
| `D3dTextureCreates` | 43,958 | 726,357 |
| `BatchesEngineRefused` | 167 | 2,533 |
| `M64Policy10`, a texture's shape | 163 | 2,529 |

So the game made its textures again and again, and draws were refused for a
texture the engine cannot sample. The route, read from the code and not
traced: when our own placement found no room the driver answered "not
handled", DirectDraw then placed the texture itself, at a pitch or start the
engine cannot take, and the draw was dropped.

## In a window: no room for the Z buffer

Traced with `V9XDDTR.EXE`
([excerpt](../probe/ga102-direct3d-2026-12-28/boot51-hitman-window-trace.txt)).
On the desktop, surfaces are in the card's own memory: 14 MiB for
DirectDraw and the visible screen together, so about 5.7 MiB free. The 5 MiB
back buffer fits, the 5 MiB Z buffer after it gets `8876017C`, out of video
memory, and the game says "Unable to initialize Direct3D".

## The change

- The system-memory block is up to 64 MiB, and at most a quarter of the PC's
  memory as before, for the `nvidia` package only
  (`V9X_CONVERT_BLOCK_BYTES`).
- On the desktop DirectDraw has a second heap: 32 MiB of the card's memory at
  32 MiB. It is DirectDraw's for textures only; the driver puts a Z buffer
  there when the first heap is full, as it does on Gen3. The survey of
  [2026-12-27](2026-12-27-ga102-copy-engine.md) read MiB 17 to 127 as zero.
  The BIOS keeps data at MiB 16, which stays out of both heaps.
- No room for a texture is now answered as that, so the program can throw one
  out, and DirectDraw does not place it where the engine cannot use it.
- A texture's two directions can repeat or clamp apart. The driver used one
  setting for both, and Hitman uses both kinds
  (`AddressSeenU=0000000A`). That this caused the stretched tree in an earlier
  capture is not proven.

## Measured on boot 52

- V9XD32 passes at 32 bpp with Z24 and at 16 bpp with Z24.
- In a window the game starts and plays. The owner: "It worked this time",
  "no gameplay graphical artifacts". Over about seven minutes it made 80
  textures, and the engine refused none of its draws. The snapshot's four
  refusals are V9XD32's: boot 51 has the same four from its own V9XD32 run.
- Full screen the owner sees "no artifacting" in play. A snapshot at the menu
  after some play has 1,280 textures made in all and `M64Policy10` at 0. It
  is a shorter session than boot 51's, so the counts are not a like-for-like
  comparison.

## Ruled out

- A transparent colour behind the green the owner sees behind the briefing's
  text: the key `000007E0` in the snapshot is V9XD32's own test. No snapshot
  shows a key that is Hitman's.
- The new build stopping screenshots: `AGENT.LOG` has them complete in one or
  two seconds. Their way back over the slow link timed out.

## Not covered

- The GT218 and G96 (`d3d_nv50.c`) have the same two gaps, one repeat setting
  for both directions and "not handled" for a texture without room. They were
  not changed and no fault is known from them.

## 1920x1080: one heap instead of two (boot 53)

The owner reported on boot 52 that the game finds no Direct3D at 1920x1080,
full screen or in a window. In a window the cause was memory: the screen
leaves 5.7 MiB, a back buffer of its own size takes 7.9, and the second heap
took textures and Z buffers only.

Build `heap-1` (this change, dirty) replaces both desktop heaps with one of
46 MiB at 18 MiB in the card's memory, open to every kind of surface. The
copy engine's page directory maps it, and still not the BIOS's data at
MiB 16.

Measured on boot 53:

- The display start reaches that memory. `V9XFRNT` at 1920x1080x32 made 101
  flips in 1.678 s, 60.2 a second, with no error from any call; the second
  picture is on the page at 18 MiB. The owner: "all good with the pictures"
  ([log](../probe/ga102-direct3d-2026-12-28/boot53-1920x1080x32-V9XFRNT.INI)).
- Hitman starts in a window at 1920x1080 and draws its intro over the whole
  screen; no draw refused. No level was played.
- Full screen at 1280x1024 still draws, none refused. V9XD32 passes at
  32 bpp and 16 bpp with Z24.

Full screen at 1920x1080 the game still stops: "Unable to find a suitable
display mode for true color". That is not the driver refusing anything. In
the [trace](../probe/ga102-direct3d-2026-12-28/boot53-hitman-1920x1080-trace.txt)
the game is handed 1920x1080 at 32 and 16 bpp, then closes DirectDraw without
setting a mode or asking for a surface. It does the same with 1920x1080x16
and with 1360x768x32, which is smaller than the 1280x1024x32 it accepts. So
size is ruled out; that it takes only the older, squarer shapes is inferred
from these three.

Not explained: a small rectangle just right of and below the centre of the
intro, dark blue in the 1280x1024 screenshot and an outline in the 1920x1080
one.
