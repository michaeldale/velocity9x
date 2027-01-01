# Half-Life 2: Episode One: black and missing models, and a black screen with HDR

Date: 2027-01-01. Machine: M-Y594FB, GeForce RTX 3080 (`10DE:2216`), Windows 98
SE, `nvidia` package. **Status: the models are fixed, in the core, for every card with
DirectX 9; seen right in the game on this one. With HDR on the screen is still black:
the driver claims no Direct3D 9 queries, and the game's exposure falls to nothing.**

The owner's status sheet of this day: in Episode One (DirectX 9) some models are
black with HDR off, and the whole screen is with HDR on. `map ep1_c17_00a`, a shotgun
in hand before a stair, shows both.

## The models: two faults

Of the frame's 97 draws two were lost, a hand's among them, and the gun's 867
triangles were black ([before](../probe/episode-one-2027-01-01/before.png)).

**1. The table of vertex shaders was full.** `V9X_VP_FUNCS` kept 2,048. The game makes
at least 4,903 on one device: the driver's count was 2,048 kept and 2,855 not. A draw
under one not kept is not made. It is 8,192 now, with 8 MiB for their code, which is
not touched until used. The table the other cards use (`V9X_VS9_FUNC_SLOTS`) held
4,096 and has 8,192 too. Host tests with the game's count failed on both before.

**2. No upload in a signed format arrived.** The gun's shader turns its bumped normal
into a unit vector by looking it up in a cube map, format `Q8W8V8U8`, and lights it by
the six colours that gives. The driver's log had `texblt-refused` for six surfaces in a
row, the cube's faces. Direct3D 9 names that format by a code with no bit count.
`v9x_d3d_surface_cell` knew the size of `L16` and the float formats by their codes and
gave 0 for this one, so each upload was refused, the cube read 0, and so did the
light. `V8U8` comes with a bit count and was right all along; `L6V5U5` and `X8L8V8U8`
are given their sizes too.

The same gap made a lock of a rectangle in a `Q8W8V8U8` texture on the card return an
address far outside it (826ED678h past the start on the t630), where the program would
then have written.

V9XD9 had no Direct3D 9 cube map test. `Signed9` is new: a managed texture in each of
the two formats and a cube with a colour a face; `LockRect9` takes both formats.

| V9XD9 | Before | After |
|---|---|---|
| t630, GCN 3 | 11 rows fail | 221 pass, boot 147 |
| HD 5450, TeraScale 2 | 11 rows fail | 217 pass, boot 249 |
| RTX 3080 | not run | passes, boot 157 |

In the game the hand and the gun are lit and no draw is lost
([after](../probe/episode-one-2027-01-01/after.png)).

## HDR: exposure

Reproduced with `mat_hdr_level 2`: only the figures of the HUD are left. This mode of
the engine draws to the ordinary screen and scales every pixel by an exposure. It works
that out from a histogram, drawing over the frame with stencil and alpha test and
counting pixels by occlusion queries. The driver answers that it has no query of any
kind. `mat_force_tonemap_scale 1` in the console brings the whole picture back, so
nothing else is wrong with it.

## A stop of the card on the way

Ending the game by force left the driver waiting for submission 20AB03h with 20AB02h
done: it had put its ring's end at 121h, the card's host unit had seen 120h, and no
unit reported a fault. The likely reading is that the process ended between the two
steps, which nothing proves. Direct3D stayed off until the restart. After a wait that
runs out, the driver now puts one more release behind what is there before it gives
up, and says so in `V9XGA3D.TXT` (`RangAgainFor`). That line has not been seen yet, so
the cure is untested.

## Ruled out on the way

- **The hand test of HDR that looked right.** The game had not started, and the
  picture was the last run's, still on the disk.
- **`SERVER.DLL`'s page fault** when the game's window is closed is the game's own.
