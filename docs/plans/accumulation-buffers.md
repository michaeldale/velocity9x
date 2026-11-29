# Accumulation buffers: OpenGL, on the CPU

Status: Parked 2026-11-29 after step 0: Tux Racer 1.1 does not need it.
Branch `stencil` (it builds on that branch's pixel format 3).

## Step 0's answer (2026-11-29, netbook boot 383)

The Tux Racer 1.1 demo (`tuxracer-demo-1.1-win.exe`, SHA-256
F52D5816...1233, from PCGamingWiki's archive; its InstallShield setup
needs an ISScript engine it can no longer download, so the files were
laid out from the MSI's tables) run windowed at 640x480 on the netbook:

- OPENGL32 described the ICD's three formats and **set format 3**
  (D24S8) itself: `DrvSetPixelFormat index=3`, depth cell 32, 24 bits
  (`docs/probe/2026-11-29-tux-racer-demo-netbook/V9XGL-tuxracer.LOG`).
  So the game's request has no accumulation bits; with stencil offered,
  it takes the ICD. The stencil plan was the fix.
- The binary imports glStencilOp, glStencilFunc and glClearStencil and
  not glAccum; it times frames with and without stencil and keeps
  whichever is faster ("Test FPS with stencil").
- The game then stops at "Error creating DirectSound object:
  DSERR_NODRIVER": the netbook has no sound driver, and `no_audio true`
  in the shipped options does not avoid it. It drew one untextured batch
  before that. Running it needs a Gen3 machine with sound, or a
  DirectSound stand-in.

M-KCC008's failure (any stencil or accumulation bit picking a generic
format) was V9XGLP's own request with accumulation; the game's own
request is stencil alone, which the 9500 GT cannot offer until its
engine has stencil (stencil plan, Later).

The steps below stay as written for a program that does call glAccum.

## Why

Tux Racer 1.1 still lands on Windows' software OpenGL with stencil
offered. V9XGLP on the netbook (boot 383,
`docs/decisions/2026-11-29-gen3-stencil-on-the-netbook.md`): a request for
stencil picks the ICD's format 3, but a request for stencil and
accumulation picks generic format 7. OPENGL32 will not hand a program an
ICD format with fewer accumulation bits than it asked for, so the ICD has
to offer some. That answers the stencil plan's decision 4.

Two things are not known and decide how much of this matters:

- **What Tux Racer 1.1 actually requests.** The bits above are V9XGLP's
  own request, modelled on Tux Racer's. On M-KCC008 (2026-11-29) the game
  failed full screen and fell back windowed; nothing recorded its
  PIXELFORMATDESCRIPTOR.
- **Whether it ever calls glAccum.** Many programs of the time asked for
  an accumulation buffer and never used it. If Tux Racer does not, the
  buffer only has to exist and clear; if it does, every call costs a
  read of the back buffer across the bus.

Step 0 answers both before anything else is built.

## Decisions

1. **On the CPU, in system memory.** No engine in this driver has an
   accumulation buffer, and none of the period's consumer chips did; their
   drivers did it the same way. One buffer per drawable, allocated when a
   format with accumulation is first bound, freed with the drawable.
2. **16 bits a channel, signed, RGBA (`cAccumBits` 64).** GL 1.1 (4.2.4)
   asks for values in [-1, 1] at no less precision than the colour buffer;
   signed 1.15 fixed point holds that for 8-bit colour with room to sum.
   Alpha is kept even though no colour format has alpha bits, because
   `glAccum` operates on RGBA and ACCUM_ALPHA_BITS is queryable.
3. **New formats, old ones unchanged.** Each existing format gains an
   accumulation twin appended after the current list, so an application
   that took format 1, 2 or 3 gets exactly what it got before. The format
   numbering moves from the three `v9x_gl_format_*` switches to one table
   (index, depth cell, stencil, accumulation), host-tested.
4. **Engine-independent.** Accumulation needs no engine support, so the
   accumulation formats are offered on every engine that offers formats
   at all - the 9500 GT and every other card, not only Gen3. That makes
   M-KCC008 (Tux Racer's own machine) a second test machine.
5. **What glAccum touches.** It reads the READ_BUFFER and writes the draw
   buffers, both inside the scissor box when that is enabled (4.2.4).
   RETURN goes through the colour write mask and clamps to [0, 1]. ADD
   and MULT never read the colour buffer. All of it drains the engine
   first, as glReadPixels does.

## Steps

Each step names its gate. Host tests are written failing first.

0. **Measure the request.** Install the Tux Racer 1.1 demo on the netbook
   (where Gen3's format 3 exists) and on M-KCC008, and record in V9XGL.LOG
   which formats DescribePixelFormat was asked for and whether
   DrvSetPixelFormat was called at all. If OPENGL32 picks a generic format
   before the ICD sees a set, log the request instead with a
   PIXELFORMATDESCRIPTOR dump from a GDI32 `ChoosePixelFormat` hook in
   the d3d8-style proxy kit (session scratchpad `ddproxy`), removed after
   (`remove-api-proxies-after-measuring`). Gate: the request's
   cColorBits, cDepthBits, cStencilBits, cAccumBits and flags, written up
   in this plan. If cAccumBits is zero, stop here: the stencil work alone
   was the fix, and something else picked the generic format.
1. **Accumulation arithmetic.** `src/opengl/gl_accum.c`: the five ops
   (ACCUM, LOAD, ADD, MULT, RETURN) on one row of 16-bit RGBA against a
   row of the target's colour (565, 555, X8R8G8B8), with RETURN's clamp
   and write mask, and the clear. Pure, no DirectDraw. Gate:
   `tests/host/test_gl_accum.c`, against values worked by hand, including
   saturation at the [-1, 1] ends.
2. **GL state.** `glClearAccum` held and clamped to [-1, 1];
   ACCUM_CLEAR_VALUE and ACCUM_*_BITS queries; ACCUM_BUFFER_BIT on the
   attribute stack; `glClear`'s ACCUM bit in the clear plan when the
   format has the buffer; `glAccum`'s errors (INVALID_ENUM for the op,
   INVALID_OPERATION with no buffer or inside glBegin). Display lists
   compile glAccum by the generated default. Gate: the GL host tests.
3. **Format table and the accumulation formats.** Decision 3's table,
   then a twin with `cAccumBits` 64 for each format; the drawable records
   accumulation as it records stencil, and allocates the buffer at bind.
   Gate: a host test of the table, then V9XGLP: the twins listed, and
   which format a stencil-and-accumulation request picks.
4. **The ICD's glAccum and clear.** Drain, lock the read and draw
   surfaces (glReadPixels' path, and its write twin for RETURN), run step
   1 row by row inside the scissor box. Gate: V9XGLP's accumulation scene:
   LOAD a red frame at 0.5, ACCUM a blue one at 0.5, RETURN at 1.0 reads
   half red and half blue within a step; MULT and ADD on their own; a
   scissored RETURN leaves outside the box alone; the clear. On the
   netbook and M-KCC008.
5. **Tux Racer.** On the netbook and M-KCC008: DrvSetPixelFormat on an
   ICD format in V9XGL.LOG, the game running accelerated, and - from the
   ICD's census - how often it calls glAccum. If it calls it every frame,
   its cost is recorded, not chased.

## Later

Accumulation in hardware (no engine here has it), larger accumulation
formats, and an accumulation buffer for the render interface's other
front ends (Glide and 3DCIF have none to offer).
