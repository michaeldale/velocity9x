# RTX 3080 3D, Step 2: the graphics channel's probe, written and not run

Date: 2026-12-28

Status: **written and checked on the host. Not run on the card.** Step 2 of
[the 3D plan](../plans/nvidia-ga102-3d.md). No driver package contains any
of it.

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

None of this shows that the card accepts the channel. The model answers as
the sources say a card should, and it was written by the author of the
probe, so a shared misreading would pass.

## Differences from the copy engine's channel

- Two host units serve this runlist, not one. Both are cleared at the start
  and both are read for errors.
- The context is at instance + 210h and is loaded by FECS.
- The release after a 3D clear is the 3D class's own. After a 2D fill it is
  the host's, with wait-for-idle.
- The memory fault `/acr` leaves on purpose stays in the fault registers,
  so they are compared with their values before the channel.

## Not known

- Whether FECS loads the copied state. The 71 dwords that differed between
  two saves are copied as they were in the first.
- Whether the 2D class works on this chip as on older ones.
- Whether a stopped graphics channel leaves the engine fit for a second.
- How long the run takes. The 250 surface compares read about 16 MB through
  BAR1, which at the 4 MB/s measured for the CPU is about 4 seconds.
