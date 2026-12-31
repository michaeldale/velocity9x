# Improvements from the w9xSMP review: Glide faults, cheaper spans, a frame drawn on several cores

Status: Proposed 2026-12-28, nothing built. The faults in Part 1 were found by
reading; none has been reproduced in a guest or on a machine. No speed figure
here is a measurement of this tree unless a record is cited.

w9xSMP (Peter Truchly, https://github.com/VasilijP/w9xSMP, read at `b697804`,
2026-12-24) took this project's Glide DLL and CPU rasterizer, fixed and
extended them, and draws three Need for Speed games on CPU cores that Windows
leaves idle. This plan lists what to bring back, and what not to. The review
was by reading: w9xSMP was not built or run, and its documents give no frame
rates before and after.

The driver that starts the cores is VelocityCore's side; see that repository's
`docs/plans/w9xsmp-review-improvements.md`.

## Licence

w9xSMP is GPL-3.0-or-later and this project is GPL-3, so its code may be used
here with its notices kept and its origin named in the file and the commit. It
is written for GCC, with `int64_t`, SSE2 and C99, so most of it would be
rewritten for Open Watcom anyway. Where a fix is a few lines, write it fresh
from the description below. Do not contact its author unless Michael asks.

Its numbered list of changes to our files is `source/src/glide/README.md`;
"w9xSMP 18" below means item 18 there.

## Part 1. Glide faults

All in `src/glide/`, so Glide 2 and Glide 3 both get them.

### 1.1 `grLfbReadRegion` reads outside the buffer

`v9x_glide_lfb_read` (`glide_core.c`) tests `x + width > screen width` and
`y + height > screen height` in 32 bits. A y of -2 with a height of 4 wraps to
2 and passes, and the copy starts two rows before the buffer. The same holds
for x. Checked with the same arithmetic on the host. (w9xSMP 18.)

- Move the test into a pure function beside the other LFB helpers in
  `glide_texfmt.c`: `x >= screen || width > screen - x`, the same for y.
- Failing host test first: -2 and 4 on each axis, exact fit, one past the edge,
  zero size.
- A read partly outside: today it is refused. w9xSMP returns the pixels that
  are inside. What a Voodoo returns for the rest has not been measured, so fix
  only the wrap here and treat the partial read as a separate change.

### 1.2 Frame-buffer writes that vanish

On a 565 screen, `v9x_glide_lfb_lock` gives the real buffer for a read, or for
a write in 565 or "any". A write lock in 555, 1555, 888 or 8888 gets the shadow
buffer and `GR_TRUE`, and `v9x_glide_lfb_unlock` never copies it to the screen.
On a 5:5:5 screen, 888 and 8888 are lost the same way. `grLfbWriteRegion`
refuses every source but 565. (w9xSMP 11.)

- At the lock, fill the shadow from the buffer, converted to the asked format.
  At the unlock, convert back **only the pixels that differ from that fill**. A
  whole copy back would lose the low green bit of every untouched pixel through
  555.
- The compare needs the original fill. Recompute it from the frame buffer a row
  at a time at the unlock, which needs no second 4 MiB buffer. A game that
  writes exactly the pixel already there loses nothing.
- That reads the frame buffer, which is slow through an uncached aperture. A
  title that does it every frame will show it; measure on the netbook.
- `grLfbWriteRegion` takes 555, 1555, 888 and 8888 with the same converters.
- The depth write modes and the pixel pipeline flag stay unsupported. Log each
  once as dropped. Keep returning a pointer: a game that ignores a refusal would
  write through a null one.
- Host tests: each format there and back, and a shadow with one pixel changed
  leaves the others bit for bit as they were.

### 1.3 `grDrawPoint` draws nothing

Both DLLs only log it (`glide_dll.c`, `glide3_dll.c`). `grDrawLine` works
through `v9x_glide_line`. Draw a one-pixel line, as w9xSMP 8 does, but check
which pixel is covered: our line and the Voodoo's point need not round alike.
Neither the NFS II SE census nor Diablo II's calls it, so no known title shows
this today.

### 1.4 A texture clamped on one axis wraps on both

`v9x_glide_state_map` (`glide_state.c`) answers CLAMP only when both
axes clamp, else WRAP, and marks the draw unrecognized. w9xSMP's author counted
the mixed state on 6 to 9 % of Need for Speed 5's triangles. (w9xSMP 16.)

- `V9X_R3D_ABI_ADDRESS_*` has one value for both axes. Two more values, clamp U
  and clamp V, are an ABI change: raise `V9X_R3D_ABI_VERSION`, and let an engine
  that lacks them refuse or fall back as now. It is a design change, so agree it
  first.
- The CPU rasterizer needs its sampler's clamp and wrap split by axis. Do it
  there first: it is the reference and the pixel tests hold it.
- Then the hardware engines, one at a time. Those with separate U and V bits
  need only the mapping. List which have them before starting.
- `d3d_state.c` already keeps `address_u` and `address_v`, so Direct3D may gain
  from the same rasterizer change.

### 1.5 Smaller risks, to check before changing

- **Log lines.** `v9x_glide_logf` formats into 256 bytes and `v9x_glide_log`
  into 400. The attach line carries a path of up to 259 characters and can come
  close to 400. Work out the worst case; size the buffer from it if it does not
  fit. (w9xSMP 24.)
- **Init and shutdown are not counted.** A `grGlideShutdown` closes the device
  even if `grGlideInit` was called twice. w9xSMP 13 counts them. Find a title
  that does it first, or the 3dfx manual's rule.
- **Texture content key.** 32 bits over up to 1,024 cached surfaces. A clash
  shows the wrong texture. w9xSMP 20 uses 64. Cheap to widen when that code is
  next opened; no clash has been seen.

## Part 2. Glide calls and formats we lack

Add these by need, not all at once. The census log already names each stub a
title calls (`stub first-call`), so start with what testers' logs show.

| Group | Missing | Note |
|---|---|---|
| Texture formats | RGB_332, INTENSITY_8, ALPHA_INTENSITY_44, ARGB_8332, ALPHA_INTENSITY_88, AP_88 | w9xSMP 9 and 10. Each a converter in `glide_texfmt.c` to 565, 1555 or 4444, with host tests. Those with 8 bits of alpha lose four of them. |
| Compressed | YIQ_422, AYIQ_8422, the NCC tables, `grTexNCCTable` | w9xSMP 10. |
| Palettes | `grTexDownloadTablePartial` | Small: part of a table already held. |
| State | `grGlideGetState`, `grGlideSetState` | A game that saves and restores gets nothing back. `GrState` has a fixed size in the game's memory: check that our state fits before copying it. |
| Origin | `grSstOrigin` | Sets a field `grSstWinOpen` already takes. |
| Anti-aliased | `grAADrawTriangle`, `grAADrawLine`, `grAADrawPoint`, the polygons | Draw them without the smoothing. Today they are missing from the picture. |
| Clipped | none | Done 2026-12-31: `guDrawTriangleWithClip`, `guAADrawTriangleWithClip`, `guDrawPolygonVertexListWithClip` ([issue](../issues/2026-12-31-glide-clipped-triangles-not-drawn.md)). |
| Fog | `guFogGenerateExp2`, `guFogGenerateLinear` | Formulas in the reference manual. |
| Status | `grBufferNumPending`, `grSstVRetraceOn`, `grSstVideoLine` | A constant answer can hang a game that waits for a change. Read the real state. |

ALPHA_8 is there, but what the Voodoo puts in its colour channels is recorded as
not measured. w9xSMP 9 says it decodes these "as the hardware reads them"; that
is its claim, not a source.

The licence rule of [`glide-2x-wrapper.md`](glide-2x-wrapper.md) holds: 3dfx's
headers and manual are read for facts only.

## Part 3. Cheaper spans

`v9x_d3d_raster_span` (`d3d_raster.c`) divides nine attributes by the span's
width, eleven with a second texture. The
[scalar plan](software-rasterizer-scalar-fixes.md) removed the edge divisions
and left these. In w9xSMP's own account they were most of what core 0 spent
recording a frame.

In this order, each alone, each with every table entry and guest hash unchanged:

1. **Do not divide what the draw does not use.** No texture: u, v and q. No
   perspective: q. No fog: fog. Nothing reads alpha: alpha. No depth buffer: z.
   A flat-shaded triangle has no colour difference at all. Leave the step at
   zero. This may be most of the gain on simple spans, needs no new arithmetic,
   and helps a 486 as much as anything.
2. **Skip a span one pixel wide.** Where only one centre is covered, the steps
   are used only for the first partial step. See whether it can be placed
   without all the divisions and still match; if not, leave it.
3. **Divide once, then multiply.** For the attributes still left:

   ```
   k = floor(log2(width))
   m = floor(2^(31 + k) / width) + 1        one 64 by 32 bit divide
   |n| / width = (|n| * m) >> (31 + k)      high word, then a shift of k - 1
   ```

   and the sign put back afterwards, because C's result truncates toward zero.
   A width of 1 is the value itself.

   - It is exact while `|n|` is under 2^30, and `m` always fits 32 bits. The
     largest numerator the vertex checks allow is a texture coordinate,
     (33 * 65536 - 1) << 8, about 2^29.04. Checked on the host in Python for
     every width from 1 to 32,768: no error in 2.6 million cases, and the error
     bound itself holds for each width. That is a check of the formula, not of
     any C code. Repeat it in `tests/host`.
   - w9xSMP uses a table of 32,753 multipliers, 128 KB. Do not copy that: it is
     many times the first-level cache of the CPUs this rasterizer is for.
   - In Open Watcom it is two `#pragma aux` functions, `div` and `mul`, or
     `imul`. Finding `k` with BSR is slow on a P5; a 256-entry byte table does
     it in two looks.
   - Worth it only with several attributes left. Multiplies are about 10 cycles
     on a P5 and 4 or less on later CPUs, a divide 46 and 20 to 27, figures from
     manuals and from w9xSMP, not measured here. Find the number of attributes
     where it pays, and keep plain division below it.

Two notes for whoever measures this:

- The scalar plan says nothing in the build inlines. `d3d_raster.c` has been
  compiled with `-ox` since 2026-12-13, so check that again before trusting its
  reasoning about call costs. `d3d_soft.c`, which converts every vertex, is not
  on the `-ox` list in `build-ddraw-hal-dll.ps1`. Try it there, alone, as a
  separate change.
- Measure with the synthetic scenes the scalar plan used, small triangles as well
  as large, and say which machine or emulator.

## Part 4. The software renderer on several cores

This replaces the approach in
[`software-d3d-smp-workers.md`](software-d3d-smp-workers.md), which was written
for smp.vxd before VelocityCore existed. Its reading of the engine still holds
and is worth reading first. Three things changed:

| | The older plan | Now |
|---|---|---|
| Driver | smp.vxd moves a Windows thread to another CPU; a fault silently moves it back | VelocityCore runs a job, reports a fault, has timeouts, and falls back when there are no workers |
| Unit of work | one draw call, rows interleaved | a stretch of the frame, in bands |
| Core 0 | draws its share and waits, on every call | records the next work while the others draw |

**Decisions needed before any code** (Michael):

- VelocityCore's Phase 4 was parked until after "the next Velocity9x release".
  1.13.0 is out, so this can start if he says so.
- VelocityCore may run only in VMs, on the i5-4570 and on the Atom netbook. The
  i5-4570 has a hardware engine, so it would run the software engine only for
  the measurement.

**2026-12-29:** a trial on the i5-4570 shares rows within one batch over four
cores, in place in video memory: fills run about four times as fast, 3DMark 2000
three to 3.7 times. So the first point below does not hold on that PC. See
[the record](../decisions/2026-12-29-software-rows-on-four-cores.md). The code is
linked only when `V9X_VELOCITYCORE_ROOT` is set (in every build since 2026-12-30). Small triangles, and what is
left of steps 2 to 4 below, go on in
[`software-d3d-batch-queue.md`](software-d3d-batch-queue.md).

### What bounds the gain

- The software engine draws into video memory, `fb.linear_base` plus an offset
  (`d3d_soft.c`). Depth tests and blends read it back, and reads through the
  aperture are slow whatever core does them. Several cores reading the same
  aperture will not multiply. **So the bands must be drawn in system memory and
  copied out**, colour and depth both, or the cores will mostly wait. How much of
  a frame is spent there has to be measured first; it may be a gain on one core
  too.
- It helps cards with no engine of their own on PCs with more than one core: the
  `vbe` package mostly. It does nothing for the single-core PCs that Part 3 is
  for. Part 3 comes first, because it helps both and changes what is measured
  here.

### Steps

Each can stop the plan.

1. **Measure one core.** On the i5-4570 with the software engine forced: time in
   vertex conversion, span set-up, pixels, and frame buffer reads and writes, for
   two or three titles. Then the same with colour and depth in system memory and
   one copy at the flip. *Stop if* the pixels are not the larger part once the
   aperture is out of the way.
2. **Prove that bands join up.** The rasterizer already clips to
   `clip_top` and `clip_bottom`, and starts an edge exactly at any row. A host
   test draws every table entry whole, then as bands of 1, 7, 16 and 64 rows, in
   order and shuffled, and compares every byte of colour and depth. It needs no
   driver and can land alone. `d3d_raster.c` and `d3d_soft.c` have no writable
   statics today; keep it so.
3. **Bands within one draw call.** Behind a setting that is off by default,
   through `vcParallelFor`, for a batch above a measured size. Full-width bands,
   not tiles: a tile cuts every span and pays its set-up again. This is the
   smallest thing that shows a real gain or none. Core 0 takes bands too.
   *Stop if* the i5-4570 gains nothing clear on a title. VelocityCore's Phase 4
   has the same test.
4. **Record, then draw.** Only if step 3 gains and the waiting at each call is
   what limits it. A recorder keeps the state, the converted vertices and each
   triangle's row range. Work is handed over when the list is full or something
   needs the pixels. Core 0 records the next list meanwhile.
5. **Cheaper pixels on the CPUs that allow it.** SSE2, and AVX2 on workers only,
   as extra versions of the span loop that must match the plain one byte for
   byte. Whether Windows 98 SE keeps SSE registers across thread switches on core
   0 is still open in VelocityCore. A small table of measured variants, not one
   function for every state.

### What makes recording hard

Everything that can see or change what a waiting draw uses has to finish the
list first:

- Lock, Blt, GetBltStatus, Flip and a clear of the target or depth surface;
- a texture written, freed, moved or its palette changed while a waiting draw
  reads it. Glide replaces textures inside a frame all the time. Either finish
  the list or keep the old copy until it is drawn; w9xSMP keeps copies in a pool;
- a target that is then used as a texture;
- mode change, context destruction, process end, and a lost surface;
- a frame-buffer read. w9xSMP answers small ones from core 0 without finishing
  the frame, which is a later refinement.

A missed one shows as a wrong picture now and then, so list the entry points in
`ddhal_core.c` and `d3d_core.c` and give each a line in the design before step 4.

And the rules that keep it safe, which w9xSMP also follows:

- the picture does not depend on how many cores drew it or in what order;
- core 0 can always finish alone. If a worker does not answer in time, stop using
  workers for the session, say so in the log, and draw on. Never reuse memory a
  stuck worker may still write: w9xSMP does after two seconds, and that is one of
  its faults;
- workers reach only registered memory. Use `vcOpenEx` with `VC_OPEN_NO_MODULE`
  and register the rasterizer's code, the lists and the surfaces. Glide's
  textures live in the game's process, the HAL is shared between processes;
- a worker calls no Windows function, writes no log and touches no shared
  diagnostic block;
- without VelocityCore the engine is exactly what it is today.

## Part 5. A record and replay of Glide calls

w9xSMP 30 writes a game's Glide calls to a file and plays them back, which lets it
compare two renderers on the same frames. Here it would give a test from a real
game that does not need the game: replay on two builds, compare the pixels, time
it.

Our census already logs calls, but not vertices and textures in full. Proposed:
a capture of a few frames behind a setting, and a player beside `V9XGLIDP.EXE`.
Captures hold a game's own textures, so **they stay out of the repository**.

Do this before Part 4's step 3 if possible. It is the best instrument for Parts 3
and 4.

## Not taken

- **Starting cores from DOS, a fixed 256 MiB block, cores that never sleep.**
  VelocityCore does this job without them.
- **Settings for each of three games.** Fix the general case.
- **The rest of its texture cache** (65,535 surfaces, eviction by use and age).
  Ours was tuned on the netbook's few megabytes of video memory. Reopen it if the
  census shows evictions costing frames.
- **Its feathered edges, smoke pass and scaled frames.** They change the picture
  from what the game asked for.

## Order

| | Work | Depends on | Checked by |
|---|---|---|---|
| 1 | 1.1 read bounds | nothing | host test |
| 2 | 1.2 lost writes, 1.3 points | nothing | host tests; new cases in `V9XGLIDP.EXE` on the software engine and the netbook |
| 3 | 1.5 checks | nothing | reading, host test |
| 4 | Part 3, steps 1 to 3 | nothing | pixel tables, guest hashes, timing |
| 5 | Part 5 | nothing | a replay equals the run it came from |
| 6 | 1.4 clamp by axis | an ABI decision | pixel tables, then each engine |
| 7 | Part 2 | testers' logs | host tests, the title that asked |
| 8 | Part 4 | Michael's decisions, Part 3 | its own stop points |

Each row is at least one commit of its own, with `run-checks.ps1` green. Results
go in `docs/decisions/`, including the ones that did not help.
