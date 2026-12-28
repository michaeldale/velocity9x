# RTX 3080 3D, Step 2: the card fills and clears rectangles on our channel

Date: 2026-12-28

Status: **ran on the card, first time. The 2D class filled and the 3D class
cleared, every pixel right, 10,000 submissions, two clean stops.** Step 2
of [the 3D plan](../plans/nvidia-ga102-3d.md). Its gate is met. No driver
package contains any of it, no shader has run, and nothing was drawn on the
screen.

## Written

| Part | What |
|---|---|
| `ga102_3d.c` | the words for a 2D fill, a 3D clear of a rectangle, a host release, and the channel's part of a saved drawing state |
| `V9XGAFW /draw` | `/setup` with one state, then the channel and the drawing below |
| `GAFW.VXD` | a wait on a word of video memory, and the graphics runlist's and its two host units' registers |

`/draw`, in order:

1. A channel on the graphics runlist (C00000h), with a copy of the saved
   state as its context.
2. The host unit writes one word. This uses no drawing class.
3. Eight rectangles filled by the 2D class (902Dh): the whole surface, odd
   edges, the first and last pixel, a row, a column. Then the same eight
   cleared by the 3D class (C797h) in a second surface.
4. 10,000 rectangles, the two classes in turn, one in flight at a time.
5. Three 64 KiB blocks around and between the surfaces compared: nothing
   may have written them.
6. The channel stopped. Then steps 1 to 3 and 5 again, and stopped again.

Every pixel of a surface is compared after each rectangle, or in step 4
after each 80. It writes video memory from 130 to 144 MiB, as `/setup`
does. The screen is not touched. Any timeout, wrong pixel, engine or host
error, or new memory fault stops the channel and ends the run with a result
that names it. It is once a boot and wants a restart.

## Checked, and against what

**The words.** Against tables made by name from NVIDIA's `cl902d.h` and
`clc797.h`. The host tests failed before the functions existed and pass now.

**The whole run**, against a model of the card with the channel added. The
model follows the doorbell through the runlist, the page tables, the ring
and the words to the pixels, using method numbers written out separately.
It checks that the context is a true copy of the saved state and that the
context's register list equals the engine's registers. The clean run ends
in `DRAWN`.

Twelve faults were planted for `/draw`: no doorbell, a fill one pixel wide,
a clear that ignores its rectangle, a stray pixel, a refused class, a hang
in the run, a stop that never ends, an interrupt allowed, a damaged state,
a new memory fault, another channel table, and one clear in 10,000 with the
wrong colour. **The last one passed at first**: later rectangles covered it
before the next compare. Each rectangle of a batch now has a cell of its
own and every batch is compared. All twelve are reported. The 18 older
faults for `/start` and `/setup` give the results they gave before.

**The VxD.** Its assembled code in the simulator: both ends of its 55 read
and 89 write windows, the new wait, and 197 requests it must refuse.

`run-checks.ps1` passed.

None of this showed that the card accepts the channel. The model answers as
the sources say a card should, and it was written by the author of the
probe, so a shared misreading would pass. The run below is the evidence.

## On the card

M-Y594FB, boot 32, 2026-12-28, build `c417df56`, `/draw` once, 14 seconds.
Nobody was watching the screen.

| Stage | Result |
|---|---|
| Channel started, on the first host unit | no wait timed out |
| Host unit's word | written |
| 2D fills, 8 rectangles | every pixel right |
| 3D clears, 8 rectangles | every pixel right |
| 10,000 in turn, compared after each 80 | no timeout, every pixel right |
| The three blocks around the surfaces | unchanged |
| Stop | both waits ended |
| All but the 10,000 again, on a new channel | the same |

- After every stage no engine interrupt, trap, data error or GPC trap, no
  host unit error, and no new memory fault.
- So FECS loads the copied state, header changes included, and the 71
  dwords that differ between two saves need no special care for this.
- **The 10,000 took 286 ms, 29 us each**, sent and waited for one at a
  time, CPU writes included. The copy engine took 8 us for a 16x16
  operation. Every one here changes class, which makes the engine go idle,
  so this is not a figure for drawing speed.
- 404200h and 40420Ch hold the two class numbers before the channel starts,
  left from making the state. They do not show that a class was bound; the
  pixels do.
- The temperature field stayed between 40004120h and 40004150h.

**A restart alone puts the card back.** After `v9xctl reset` the PC was at
its desktop, network up, within about two minutes, with no power-off. `/look`
on boot 33 equals the one after the last power-off in everything but the
temperature and the fault registers, whose status says not valid. The
memory from 130 to 144 MiB is zero again. The last record could not show
this. The network that was down after that run was not down after this one.

Evidence: [ga102-3d-channel-2026-12-28](../probe/ga102-3d-channel-2026-12-28/).

## Differences from the copy engine's channel

- Two host units serve this runlist, not one. Both are cleared at the start
  and both are read for errors.
- The context is at instance + 210h and is loaded by FECS.
- The release after a 3D clear is the 3D class's own. After a 2D fill it is
  the host's, with wait-for-idle.
- The memory fault `/acr` leaves on purpose stays in the fault registers,
  so they are compared with their values before the channel.

## Not known

- Whether our shader words run: Step 3.
- The 2D class's raster operations and colour keys. Only a solid fill was
  tried.
- Whether a drawing channel and the driver's copy channel can run together.
  No DirectDraw program ran during the test.
- How fast it fills. Nothing larger than 128x128 was drawn.
