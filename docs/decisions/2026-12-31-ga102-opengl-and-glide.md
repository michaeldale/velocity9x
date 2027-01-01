# GeForce RTX 3080 (GA102): OpenGL and Glide on the card

Date: 2026-12-31. Machine: M-Y594FB (GA102 10DE:2216, Xeon W3680, Windows 98,
the owner's NVIDIA firmware files), boot 142. Evidence:
`docs/probe/rtx3080-opengl-glide-2026-12-31/`. Step 6 of
[the 3D plan](../plans/nvidia-ga102-3d.md), its OpenGL and Glide part. The same
code ran on the [GT 630](2026-12-31-gf108-opengl-glide-and-vertices.md) first.

## Result

| Test | Before | After |
|---|---|---|
| V9XGLP (OpenGL), 1024x768 at 16 and 32 bpp | not offered | PASS |
| V9XGLIDP (Glide), 16 and 32 bpp | not offered | PASS |
| V9XD32, 32 bpp | PASS | PASS |
| V9XD32, 16 bpp | T26 alone fails | the same |
| Quake 3 demo, demo001, 800x600x32 with 24-bit depth | not offered | 98.9 fps, right |
| Half-Life in OpenGL, 1024x768 | not offered | right, 71 fps at its limit of 72 |
| Mortal Kombat 4 | Direct3D | Glide, right after a fix |
| Tarzan | Direct3D | Glide: films and menu right, no level reached |
| Rollcage demo, Direct3D | not run | right, blending included |

No engine timeout and no fault file over the session. Half-Life's scene, a green
one, was compared with the same save in Direct3D: the same colours. Rollcage is
the first run of the capabilities added for it here
([issue](../issues/2026-12-31-texture-blends-not-claimed.md)).

Half-Life and the pictures are from saved frames and screenshots. The owner has
been asked to look at the screen.

## What was missing

**Nothing started the engine.** This card's 3D half starts with the first
Direct3D context, because it needs the owner's files and most of a second.
OpenGL and Glide make no context in the driver, so after a restart their first
draw would have found it off. That was found by reading, before the card saw it;
the GT 630 starts its engine with DirectDraw and could not show it. The render
interface now asks for the start at the first draw or clear of a process and after
each change of mode. It does not at `describe`, which Glide and OpenGL call only to
see whether there is a card. `V9XGLP` was the first program to use the engine after
the restart, and passed.

**Glide's clipped triangles were a stub**, which left Mortal Kombat 4 black. That
is in the shared DLL and was so on every card
([issue](../issues/2026-12-31-glide-clipped-triangles-not-drawn.md)).

Without NVIDIA's files the card is to offer neither, as before: the driver takes the
capability away and Glide reports no board, so games take Direct3D. By reading; not
run on a PC without them.

## Owed

- A level of Tarzan, and the owner's look at all of them.
- The two games above used Direct3D here until today. If either is worse in Glide,
  hiding the board from it is the way back.
- GLQuake, Doom 3 and Serious Sam, which the owner wants to try.
- Vertices of OpenGL programs stay with the CPU.
