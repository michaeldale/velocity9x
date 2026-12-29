# The software renderer in system memory

Status: step 1 done 2026-12-29: a copied mode draws 3DMark 2000 about ten times as
fast ([record](../decisions/2026-12-29-copied-modes-software-3d-ten-times.md)).
Step 2 done the same day, as B: the starting mode is as fast on the i5-4570
([record](../decisions/2026-12-29-vbe-first-mode-in-system-memory.md)). On a
1080p display the picture is right until a full-screen DOS box
([issue](../issues/2026-11-18-haswell-vga-1080p-pipe-source-left-at-native.md)).

## Why

On the i5-4570 a bilinear, depth-tested pixel takes 674 ns when texture, depth
and target are in video memory, 211 ns with only the texture in system memory
and 59 ns with everything there. Copying a finished 1024x768 frame out takes
0.27 ms ([record](../decisions/2026-12-29-software-renderer-waits-for-video-memory.md)).

## Most of it exists

Since 1.13.0 a card may run a **copied mode**
([record](../decisions/2026-12-27-copied-modes-for-cards-without-flips.md)).
`fb.linear_base` is then a locked block of system memory. DirectDraw's heap is in
it, so targets, depth buffers and textures are too, and each flip, blit or unlock
on the shown page is copied to the screen. It was built for flips. Step 1
measured what it does for the software renderer.

Who draws Direct3D on the CPU unless told otherwise:

| Package | Copied modes |
|---|---|
| `vbe`, every card | yes, but not in the mode Windows started in |
| `nvidia`, chips without a 3D engine here (GT 630) | the build has them, the GT 630's row does not ask |
| `vm`, adapters without SVGA3D | no |

Today's measurements used the `intel-gma` package with `Direct3D=2`. That is
nobody's default: its video memory cost is real, but the packages above partly
avoid it already.

**So the plan is to measure copied modes, then widen them.** Keeping separate
copies of textures, with rules for when a game changes one, is not needed there:
DirectDraw hands out the addresses, and they are system memory from the start.

## The gaps

1. **The mode Windows started in.** A game at the desktop's own size, and every
   3D window on the desktop, still draws in video memory. A 1024x768 desktop and
   a 1024x768 game is the ordinary case, 3DMark 2000 included.
2. **Room.** The block is at most 16 MiB, a quarter of RAM at most, and shares
   it between pages, depth and textures. Three pages and a depth buffer at
   1024x768x16 leave about 10 MiB for textures.
3. **Other packages**, as in the table.
4. **Tearing and pace.** A copied flip is shown at once, not at the retrace.

## Steps

Each can stop the plan.

### 1. Measure a copied mode as it is

`vbe` package on the i5-4570, built with `V9X_SOFT_CENSUS=1`, put on and taken off
with `run.ps1` as before. 3DMark 2000 at 1024x768x16 twice: with Windows started
at 1024x768x16 (video memory) and at 800x600x16 (copied). The reports' cycles a
pixel and flips say how much it gives; `ScreenShadow=` in `V9XHW.INI` says which
mode it was.

*Stop if* the copied mode is not at least twice as fast. *Also read* whether
surface creations fail for want of room; that decides step 3.

**Done 2026-12-29:** 197 cycles a pixel against 1,940. Failed creations were not
read, so step 3 is still open.

### 2. The mode Windows started in

On `vbe`, GDI already draws in a system memory shadow in that mode, and nothing
else needs video memory: these cards have no engine here. Three ways:

| | How | Cost |
|---|---|---|
| **A** | Make the first mode a copied one on `vbe`, always | up to 16 MiB locked from boot, on every PC with this package |
| B | The same, only with enough RAM; else as today | the same on fewer PCs; a second path to test |
| C | Take the block when a program first uses DirectDraw | nothing until then; the heap and frame buffer move under a live desktop, which has not been done |

Advice: **B, from 128 MiB of RAM**, where the block is an eighth or less. The
bar is a guess. The first mode is excluded by
`v9x_shadow16_enable_copy` (`shadow16.c`); the choice belongs in `convert16.c`
with a host test, as the block's limit is.

What has to be shown: the desktop, a full-screen DOS box and back, a mode change
and back, restarts, `V9XGDI`, `V9XFRNT`, `V9XDDP`, `V9XD32`, and a
windowed present, which takes 11.6 ms on the i5-4570 today.

*Stop if* Windows will not give the block that early in its start, or if 2D gets
slower. The RTX 3080 keeps its engine and its present rule.

### 3. Room for textures

Only if creations are seen to fail; neither step 1 nor 2 read that. The desktop now
has 16 MiB for surfaces where the i5-4570's BIOS reports 32. Raise the limit for PCs with the
RAM for it; `nvidia` already sets 64 MiB. The quarter-of-RAM rule stays.

### 4. The other packages

- **GT 630** (`gf108`): its flips work in hardware at 60 Hz. A copied mode gives
  those up for speed, so it needs step 1's gain and Michael's word. It is a
  tester's PC.
- **`vm`, no SVGA3D**: a host's "video memory" is ordinary memory, so there may
  be nothing to gain. Run `V9XSOFT.EXE` in one guest first.

### 5. Tearing

A flip could wait for the retrace before copying, where the card reports one:
0.27 ms fits in the blank. Only if tearing is seen; a software renderer rarely
reaches the refresh rate.

### 6. Several cores again

With pixels eleven times cheaper, set-up and waiting may matter as
[the batch queue plan](software-d3d-batch-queue.md) assumed. Count again in a
copied mode before building anything. `d3d_soft_rows.c` registers `fb.linear_base`
with VelocityCore, which would then be the locked block; whether VelocityCore
takes that memory is not known.

## Cards with an engine of their own

`Direct3D=2` on the Trio64 and others keeps their 2D engine, which needs surfaces
in video memory, so a copied mode does not fit. Textures alone in system memory
would give about a third of the pixel time on the i5-4570. The way would be a
second DirectDraw heap for textures only, as Gen3 has
([plan](intel-gen3-system-memory-textures.md)) and VMware has with memory outside
the card's. Left out: it serves a setting few use, and those PCs have little RAM.

## Decisions owed

1. Step 2: taken by Michael 2026-12-29, B from 128 MB.
2. Step 4: whether the GT 630 may give up hardware flips.
