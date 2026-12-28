# HD 4600 (mobile): 3DMark 2001 SE from 4520 to 15494 - tiled render targets, shared batches, the GT held at its clock, and no drains a frame

Date: 2026-12-17

Machine: Dell Precision M4800 (i7-4800MQ, HD 4600 mobile `8086:0416`,
subsystem `1028:05CC`, 64 MiB stolen), Windows 98 SE, desktop
1920x1080x32, `[Velocity9x] VSync=2` (vsync off, copy-present). The
intel-gma 1.8.0 release files, with `V9XHAL.DLL` rebuilt from the branch
`hsw-mobile-perf` - the whole intel-gma set where the mini-VDD or the
reserve changed - swapped by WININIT rename and `reset`.
Workload: 3DMark 2001 SE, default benchmark (1024x768x32, compressed
textures, D3D software T&L, all game and theoretical tests), one run per
row. Evidence: `W98_debug\HD4600M-Perf-20261217\runs\<tag>` on the host
(score dialog text, details pages, V9XTRACE snapshots either side).

## Summary (3DMark 2001 SE default, one run a row unless noted)

| Step | Commit | Score |
|---|---|---:|
| the 1.7.0-based driver the machine had | | 4520 |
| render targets drawn in X-tiled shadows | e6eaaaab, 9dac4868 | 5843 |
| eight draw slots | 4cd38b58 | 6297 |
| Haswell tuning (PS threads, URB, L3), cheaper waits and ring | fb5dcf06 ... b1b4ad23 | 6977 |
| draws sharing a batch | 1e57b26d | 7979 |
| uniform slots, shadows LLC write-back | 39ef3e60, f6537633 | 8247 |
| SIMD16 pixel kernels | 25f5fb1d | 8455 |
| status, TAIL and signatures kept in the DLL | fb45d47e | 8895 |
| GT turbo in normal mode: 1300 MHz held, not 400-1300 | 51c18bed | 10938 |
| 16-bit index lists validated in one pass | a04ef6a9 | 11219 |
| clears queued on the render engine | 104b7bbd | 11884 |
| vsync-off present queued behind its frame | 4a94b348 | 12305 |
| 64 KB of vertices a batch (two runs) | 1e3d00ed | 12567 / 12568 |
| the vertex path trimmed | 8221e76d | 12990 |
| no reads back from write-combining state | 882cee47 | 13462 |
| the shader path's surfaces; the init mark kept a millisecond | 8c417426 | 13538 |
| the kernel's pointer probes: one page, four ranges | 8a291ffa | 14377 |
| sixteen draw slots (two runs) | 0ed403e1 | 14743 / 14731 |
| indexed lists fetched in the application's vertex format | b3530f19 | 15384 |
| DXT lock copies a dword, then a qword, at a time (the stutters) | 2a4c3704, 3eeca05a | 15494 |
| own-format lists past one slot in pieces (twelve grabs) | da735be4 | 15697 |
| a 16-bit index list scanned once for both bounds (twelve grabs) | c6985c6a | 15932 |

## Where the time went

V9XPROF over the 1.8.0 run (score 4363 under the profiler): 59 % of the
main thread's samples in V9XHAL, and of those `v9x_d3d_hsw_wait_slot`
alone was 31.9 % of all samples, `v9x_hsw_idle_now` 4.3 %,
`v9x_d3d_hsw_wait_rcs_polled` 3.7 %: the CPU waiting for the render
engine. During the game tests the HAL's share was 70-85 % of every
10-second window. The GPU is the limit, not the driver's CPU work.

## Every knob that did nothing, and the one that did

Each row is a measurement-only switch in the HAL, armed with
`V9XTRACE -omit:<mask>` (new bits in `intel_hsw_3d.h`, all zero by
default):

| Run | What changed | Score | Fill rate, single / multi (MTexels/s) |
|---|---|---:|---|
| base1 | the 1.7.0-based build the machine had | 4520 | 226.5 / 875.8 |
| mocs-ctl | this branch, every switch off | 4473 | 226.5 / 871.6 |
| mocs-all | L3 cacheability for depth, textures, vertices, state, target; LLC write-back for depth and textures | 4569 | 229.2 / 871.4 |
| rtllc | the target write-back in the LLC | 4523 | |
| allllc | every class in L3 and the LLC | 4620 | |
| ps204 | 3DSTATE_PS's thread limit at GT2's 204, not 64 | 4569 | 230.4 / 881.4 |
| urb256 | 256 VS URB entries, not GT2's minimum 64 | 4509 | |
| omit59 | the flush-variant bits ICACHE, TEXTURE, RT2, ALLOC, LEAD | no score: 3DMark and the Glass98 widget died within a minute | |
| twice | every draw's 3DPRIMITIVE sent twice | 3034 | 115.2 / 443.5 |
| tilex | the target described as X tiled over its linear rows (scrambled picture) | **5829** | **606.0 / 2184.4** |

- The batch's fixed cost is not what holds 3DMark: sending every
  primitive twice halved the fill rates exactly and cost the game tests
  30-40 %, so the GPU's time is in drawing.
- Caching (MOCS), PS threads and URB entries moved nothing outside a
  run's noise.
- A tiled target nearly tripled both fill rates. Gen7's render cache is
  built for tiled surfaces; a linear target is the slow path.

## The change: tiled shadows (`d3d_hsw.c`)

A Haswell render target is drawn into a shadow: an X-tiled copy in
DirectDraw's heap (`v9x_d3d_place_raw`), pitch rounded up to 512 bytes,
rows to 8. The surface's own rows stay linear for every other reader -
the CPU, Blt, GDI, the display - and a state per shadow says which copy
is newer:

- **Draw** (`v9x_d3d_hsw_target_surface`): the target's surface state
  points at the shadow, Tiled Surface set. A shadow whose rows were
  written since is reloaded first (blitter, linear to tiled).
- **Fill** (`eng_hsw.c`): a fill of a surface whose shadow is current goes
  to the shadow (XY_COLOR_BLT, destination tiled): the frame's Direct3D
  clear never touches the rows.
- **Read or write by anything else** (`surface_access`, a new trailing
  engine op): Blt source and destination, the page a Flip shows, Lock
  and Unlock, TEXBLT, the CPU part of a clear, the render interface's
  clear. The shadow's pixels are copied back first (blitter, tiled to
  linear, waited for); a write marks the shadow stale.
- **GDI's again** (FlipToGDISurface, leaving exclusive mode): every
  shadow copied back and given up.
- **Destroyed surface**: its shadow goes back to the heap.

Only on Haswell (not Sandy or Ivy Bridge, which share the file), only
while GDI cannot draw on the screen, only for a target that is not a
texture, Z buffer or system-memory surface, and only once the target's
own DirectDraw object has flipped (the heap is that object's). Anything
else, and any refused copy, draws the rows as before.

| Run | Build | Score | Fill single / multi | Lobby Low / High | Nature |
|---|---|---:|---|---|---:|
| mocs-ctl | before | 4473 | 226.5 / 871.6 | 61.6 / 33.4 | 22.6 |
| tile1 | tiled shadows | **5433** | 601.0 / 2073.4 | 81.7 / 48.8 | 30.9 |

tile1's counters: 34 shadow loads in the whole run, 19,655 copies back
(one a flip), 0 idle timeouts, 0 engine resets, 0 mip trees refused.
Frames grabbed mid-run (Car Chase loading, Lobby) look right. The Flip
bucket grew from 13.0 s to 28.4 s: the copy back at every flip, about
0.8 ms each.

## Presenting from the shadow (9dac4868)

With vsync off, copy-present copies the flipped-to page into the plane's
copy target. A page drawn in a shadow is now copied from the shadow
(XY_SRC_COPY_BLT, source tiled), not first copied back into its rows and
then copied again; a synced flip, the async fallback and a frame grab
still bring the rows up first. The agent's screenshots read the page's
rows, which are now stale during a game; the frame grabs (V9XTRACE
`-grab`) show the frames whole.

| Run | Score | Note |
|---|---:|---|
| tile2 | **5843** | Flip bucket 28.4 s to 7.3 s |
| (repeat) | 5834 | |
| tile3-grab | 5728 | with 12 frame grabs; every frame right |

## Measured and not kept

| Run | What | Score |
|---|---|---:|
| tiley | the shadow walked as Y tiles (scrambled) | 5861 |
| tile-textile | every texture described Y tiled (scrambled) | 5791 |
| tile-twice | every primitive sent twice | 4236 |
| tile5 | the Z clear queued instead of synchronous, and the colour clear drawn on the render engine into the shadow | 5620 (with grabs, against 5728); one Car Chase grab with a doubtful white ground; reverted |

Y tiles and tiled textures are worth nothing measurable here. Sending every
primitive twice now costs the game tests 25-30 %, against 30-40 % before:
the GPU's drawing is no longer most of the frame.

## Eight draw slots

A count at every batch start (`v9x_d3d_hsw_wait_slot`, measuring only)
found the render engine with nothing to run at 1,229,201 of 4,803,314
batch starts (26 %): with one batch queued, the GPU starved whenever the
CPU was slow to build the next.

So the pipe has eight slots (`intel_hsw_pipe.h`), up to seven batches
queued. Slots 0 and 1 keep their areas; slots 2-7 each take a region
after the PS kernel cache (state block, batch, vertices, T&L data), and
the reserve grew from 320 KB to 768 KB (`intel_hsw.h`, `loader.asm`,
`hsw_mmio_probe.asm`; the heap loses 448 KB). Kernels are now addressed
from the reserve's start, which every batch names as its instruction
base (`v9x_intel_hsw_set_instruction_base`), since a slot's state may now
sit above them. The kernel caches already drained the engine before
rewriting a slot, which holds for any depth.

| Run | Score | GPU idle at batch start | CPU waiting (TimeRenderDrain) |
|---|---:|---|---|
| idle (two slots) | 5817 | 26 % | 151.7 s of 287.8 s in Direct3D |
| slots8 | **6297** | 19 % | 122.8 s of 278.5 s |

0 idle timeouts, 0 engine resets. This needs the whole intel-gma set: the
16-bit driver plans the heap around the reserve and the mini-VDD maps it.
## The knobs again, with the bottleneck moved

The switches that moved nothing at 4473 (MOCS, PS threads, URB) were
measured again on the eight-slot build:

| Run | Bits | Score |
|---|---|---:|
| slots8 | none | 6297 |
| s8-knobs | PS 204, URB 256, L3 and LLC for depth, textures, vertices, state | 7093 |
| s8-thr-urb | PS 204, URB 256 | 6730 |
| s8-l3all | L3 for depth, textures, vertices, state | 6564 |
| s8-safe | PS 204, URB 256, L3 for depth, textures, vertices, state (12 grabs) | 6701 |
| tuned | the default below | **6923** |

Haswell now runs with `V9X_HSW_TUNED_HASWELL` OR'd into every mask
(`intel_hsw_3d.h`): GT2's 204 PS threads (Mesa's `max_wm_threads`), 256
VS URB entries (with the four-row wide vertex, 128 KB of URB; the L3
reads `L3CNTLREG2=00080040`, URB 32 ways), and L3 caching for sampled
surfaces, vertices and indices, and the five state bases: what the
engine only reads, and every batch invalidates first. Left out: the depth
buffer and the target, which the GPU writes and the CPU may read after a
drain, and LLC caching, since the CPU writes vertices, state and textures
through the aperture uncached and LLC lines would alias those writes. The
LLC is worth about 2-3 % more (s8-knobs); taking it safely means GTT
entries that say write-back for the memory concerned, not a MOCS
override.
## Cheaper waits and submissions

| Run | Change | Score |
|---|---|---:|
| bltwait | a draw after a blit waits for the blitter alone, not both rings | 6915 |
| clr | the Z clear queued instead of waited for, the colour clear drawn on the render engine | 6867 (reverted) |
| ring | submissions planned against the last HEAD read; no TAIL read-back | 6977 |
| omit19 | the flush-variant bits ICACHE, TEXTURE, ALLOC | no score: two render-engine timeouts, 3DMark died; `reset` recovered the machine |

The first and third are kept: neither costs anything and each saves a
wait or two register reads a batch. The clears were measured again with
seven batches queued and still moved nothing.

## Draws sharing a batch

Every draw was a batch of its own: the whole pipeline set up, then
drained by the end's CS stall. A fixed-function Haswell draw (the list
path and an indexed call that fits one slot) that need not wait for
itself now joins the batch still open in its slot when that batch draws
to the same target, depth and stencil buffers and rectangle
(`v9x_d3d_hsw_join`). Its state goes in a 512-byte block of its own after
the slot's first draw's (binding table, two texture surfaces, samplers,
border colours, blend, CC, depth-stencil), its vertices after the
batch's, and the batch gets only the commands a draw changes
(`v9x_intel_hsw_draw_append`: SF, WM, PS, the five state pointers,
vertex buffer and elements, indices, primitive), which nothing flushes
between, as the T&L segments' draws already did. The batch is submitted
when the render engine has fewer than two batches left to run, so the
GPU is never left waiting on an open batch; when the slot is full or
holds 32 draws; and before anything else takes a slot, waits for the
engine (`eng_hsw.c`'s idle wait, so Flip, Lock and Blt), rewrites a
kernel or destroys a surface. A draw whose kernel would have to be
rewritten never joins.

Slots 2-7 grew to 128 KB each (a 20 KB state area, a 12 KB batch, 64 KB
of vertices, the T&L data) and the reserve to 1088 KB; slots 0 and 1 keep
room for one draw. `V9X_HSW_NO_SHARED_BATCHES` in the measurement mask
turns the sharing off.

| Run | Score | Batches | CPU waiting (TimeRenderDrain) |
|---|---:|---:|---|
| ring (one draw a batch) | 6977 | about 5.5 M | 102 s of 273 s in Direct3D |
| shared-grab (12 grabs) | 7791 | 3.85 M | 44.3 s of 217.5 s |
| shared | **7979** | | |

The ten grabbed frames are whole. One Car Chase High frame is white
across the ground with its HUD washed out: an explosion's full-screen
flash, which the tile5 frame of the same test also showed.
## After sharing

| Run | Change | Score |
|---|---|---:|
| noshared | the same build with `V9X_HSW_NO_SHARED_BATCHES` | 6959 |
| shared-prof | under V9XPROF: the idle wait 12.2 %, synchronous waits 6.3 %, the slot wait 4.4 % | 7686 |
| qflip-grab | the Z clear queued, the colour clear and the vsync-off present drawn on the render engine, and the unsynced flip queued behind the frame instead of drained (12 grabs from the copy target, all whole) | 7796, against 7791 with grabs before; reverted |
| u8 | all eight slots in regions of their own, so every batch can be shared | 8028 |
| rtllc2-grab / rtllc2 | the target write-back in the LLC (measured on every target) | 8060 / 8264 |
| allllc2-grab | and depth, textures, vertices and state too | 8049 |

With batches shared the GPU is the limit again: taking the per-frame
drains away only moved the CPU's wait into the slot wait. Caching the
target in the LLC is worth about 3 %. It is kept only for the shadows
(`v9x_d3d_hsw_target_surface`): only the render engine and the blitter
reach them, and the blitter's copies out of them after a drain read what
the render engine left in the LLC (the grabbed frames, read from the copy
target, are whole). A target the display scans or the CPU reads keeps
its uncached PTE. Depth, textures, vertices and state in the LLC added
nothing.
## SIMD16 pixel shaders

| Run | Change | Score |
|---|---|---:|
| shllc | the shadows' target write-back in the LLC (committed) | 8247 |
| hold4 / hold1 | the shared batch held open for at most 4 / 1 draws' worth of waiting | 8173 / 8295: noise, not kept |
| simd16-grab | the fixed-function pixel kernels dispatched 16 pixels wide (`V9X_HSW_PS_SIMD16`), 12 grabs | 8210 |
| simd16 | the same, the default on Haswell | **8445** |
| life3 | and the shadow lifecycle fixes below | **8455** |

The fixed-function builder (`hsw_eu.c`) emits each SIMD8 instruction at
execution width 16 and remaps its registers: every per-pixel value takes
two GRFs, the payload's barycentrics and the sampler and render-target
messages double their lengths (sample: mlen 4, rlen 8; RT write: mlen 8).
3DSTATE_PS sets the 16-pixel dispatch and its start GRF. Ivy Bridge keeps
SIMD8. The kernel's signature carries the width, so a cached SIMD8 kernel
is never used for a SIMD16 dispatch.
## The release probes

V9XD32, V9XGLP, V9XR3DP, V9XWPRS and V9XFBCMP pass on the SIMD16 build.
V9XGLIDP fails FlipFront and FrontKept when it runs after V9XD32 and
passes on its own after a boot. That is not this branch: the 1.8.0 build
(`builds\base`) fails the same way, and with the shadows off as well.
A log of the HAL's Flip entry showed why: after V9XD32, the Glide
wrapper's `IDirectDrawSurface_Flip` returns DD_OK without DirectDraw
calling the HAL's Flip, so the front buffer stays at offset 0 and reads
black. Left for its own issue.

Looking for it found two lifecycle faults in the shadows, now fixed:

- A flip chain's primary is torn down without a DestroySurface the HAL
  sees, so its page's shadow stayed in the table for the next program.
  The table is now forgotten when a primary is created and at a mode
  change, and a process's own shadows when its DirectDraw object goes
  (`v9x_d3d_hsw_shadow_forget_process`). Forgotten, not freed: the
  heap is rebuilt for the next mode.
- A shadow whose surface no longer has its shape (another surface at the
  offset) is dropped, not resolved over the new one, in `surface_access`
  and the fill redirect.
## Fewer uncached reads a draw

The counters of the simd16 run show the CPU feeding the render engine one
draw at a time: 4.20 M submissions for 4.66 M draws, because a shared
batch is held only while the engine has two batches queued. So the
CPU's cost a draw counts. Every draw read back, uncached, values only
this DLL writes: the kernel slot's signature (four status-page dwords,
twice), the sent sequence (in every wait and at the submission) and the
render ring's TAIL register, about twelve reads a draw. They are now
kept in the DLL's own memory (`d3d_hsw.c`, "What this DLL last wrote"),
forgotten when the initialising batch finds the ring reopened, the page
and TAIL zeroed.

| Run | Change | Score |
|---|---|---:|
| copies | the copies (and the GT clock sampled at every flip) | **8895** |

The GT clock, read from RPSTAT1 at each of the run's 31,969 flips,
averaged 837 MHz against the 1300 MHz requested (RP0, granted at boot):
the GT does not hold its turbo clock through the benchmark.
## The GT's clock: hardware turbo left on

The clock sampled at each flip was bimodal: 15,214 of 32,002 flips at
1300 MHz and 16,645 at about 400, almost none between (run reads2). The
GT used about 8 W on average (`MCH_SECP_NRG_STTS`, 61 µJ units, over the
run's frame time) against the package's 47 W limit (`0x1459A0`), so it was
not power-limited. The RP0 request was never changed (rps1: RPNSWREQ read
at every flip and never found other than RP0). Read at a flip (rps2):

| Register | Value | Meaning (i915) |
|---|---|---|
| RP_CONTROL `0xA024` | `0x00000B92` | turbo enabled, media HW mode, up on busy average, down on idle average |
| RC_CONTROL `0xA090` | `0x88040000` | RC6 enabled under hardware control |
| FORCEWAKE_ACK_HSW `0x130044` | 1 | forcewake held |

The BIOS leaves Haswell's turbo in hardware mode, which ignores the
request and lowers the clock from its own busy/idle averages. This
driver's GT idles between a frame's draws and at every flip, so the
hardware kept taking it to 400 MHz; sampled while batches were queued,
the clock averaged 718 MHz.

| Run | Change | Score |
|---|---|---:|
| rps1 | RPNSWREQ checked and re-requested at every flip | 8899 |
| rps2 | the registers above read at flips, the clock sampled every 1024th submission | 8911 |
| rps3 | RP_CONTROL written 0 (and RP0 requested again) at the first flip | **11061** |
| rpsfix | RP_CONTROL written 0 by the mini-VDD before its RP0 request at engine open | 8546 |
| rpsnorm | RP_CONTROL in normal mode at a flip, RP0 requested again when the clock is below it | 10945 |
| rpsnorm2 | as committed: normal mode from the mini-VDD at engine open, and the flip check | **10938** |

With RP_CONTROL 0 the clock read 1300 MHz at 44,097 of 44,511 flips
(average 1298) and at every sampled submission; the GT drew about 11 W.
But 0 turns the turbo off and freezes the clock where it is: rps3 wrote
it while the GT ran at 1300 MHz, the mini-VDD at engine open while it
idled at 400, and there it stayed (`RenderClock=rp0-not-granted`, a
lower score than with the hardware mode). Normal mode (media mode `10b`,
i915's `GEN6_RP_MEDIA_HW_NORMAL_MODE`, the mode i915 runs Haswell in)
keeps the turbo on and leaves the frequency to the request: 1299 MHz on
average in rpsnorm, the boot request granted again. The mini-VDD sets it
before its request (`loader.asm`, `V9X_HSW_RP_CONTROL`); a flip checks
the mode and the clock in two uncached reads (`hsw_scanout.c`,
`v9x_hsw_rps_hold`): in rpsnorm, the mini-VDD still writing 0, it set
the mode again 17 times and requested RP0 again at 389 flips. Ivy
Bridge and Sandy Bridge are left as they were: not measured.
## With the GT at its clock: the CPU again

At 1300 MHz the GPU keeps up: rpsnorm2 submitted 6.75 M batches, nearly
one a draw, and found a slot full only 56,636 times. V9XPROF over a game
window (prof2, 250-300 s): V9XHAL 52.6 % of samples, `v9x_hsw_idle_now`
10.7 % (the engines' idle wait: Flip, Lock, Blt), the DrawPrimitives2
walk and conversion about 10 %. Over the whole run KERNEL32 took 31.6 %,
in QueryPerformanceCounter's VxD call and in WaitForSingleObject; by
10-second window they fall between the tests (title screens and loading)
and after the score dialog, not inside them.

| Run | Change | Score |
|---|---|---:|
| qpres-grab / qpres2 | the vsync-off present queued behind its frame instead of drained at the Flip (12 grabs whole) | 10517 / 10732 |
| qpres3 | and draws not waiting for a blitter busy only with that copy | 10754; reverted (patch kept as `queued-present.patch`) |
| idx16 | a 16-bit index list validated in one pass for its largest index (`v9x_dp2_draw`), not index by index | **11219** |

The queued present cost the low-detail tests 3-5 % (Car Chase 143.8 to
137.2 fps) while the fill rates rose 2-5 %: not kept.

| Run | Change | Score |
|---|---|---:|
| vb64-grab / vb64c | a draw's batch takes the slot's whole 64 KB vertex area, not 28 KB (`V9X_HSW_PIPE_VERTEX_BYTES`), so fewer large draws go in pieces (12 grabs whole) | 11085 / 11250: inside the noise, not kept (`vertex64k.patch`); it would change Ivy Bridge too |
| asis-grab / asis2 / asisdiag | an indexed list whose vertices already have the pool's layout handed to the engine where they lie, not converted | 10996 / 11254 / 11326: not kept (`asis-pool.patch`) |

asisdiag counted why: of 6.0 M indexed lists only 2.08 M had a 32-byte
stride and 521,000 (9 %) the D3DTLVERTEX layout; the rest are other
vertex formats, so the conversion stays: the two as-is runs (11254,
11326) differ from idx16 (11219) by no more than a run's noise.

The CPU is not held back: a loop of dependent one-cycle steps ran
200 M iterations in about 62 ms against the 2.7 GHz TSC, so the core
runs about 3.2 GHz, in turbo, without a Windows 98 power driver.

| Run | Change | Score |
|---|---|---:|
| omit4 | `-omit:4`, measurement only: no depth stall, depth-cache flush, depth stall before each batch's depth buffer | 11255: the batch's depth fences cost nothing measurable |

prof3 (the idx16 code under V9XPROF, 260-300 s): V9XHAL 53.1 % of the
samples, of which waiting for the GPU (`v9x_hsw_idle_now` 11.7 %,
`v9x_d3d_hsw_wait_slot` 3.4 %, `v9x_d3d_hsw_wait_rcs_polled` 0.9 %)
about 16 %; the vertex conversion and copies (`v9x_dp2_fvf_convert_set`
3.8 %, `v9x_d3d_dp2_compact` 2.6 %, `v9x_d3d_hsw_put_triangles` 2.5 %,
`v9x_d3d_hsw_draw_indexed` 3.0 %, `v9x_d3d_hsw_piece` 2.8 %) the most of
the rest. In the theoretical tests 3DMark itself spends 20-40 % of its
samples in QueryPerformanceCounter; they do not count towards the score.
## Clears queued on the render engine

Every frame drained the GPU three times over: the Flip (the engines'
idle wait), the colour clear (Clear2's DDBLT_COLORFILL, a blitter fill,
which waits for both rings like every blit) and the depth clear (the
render engine's depth fill, which drained both rings first and then
waited for itself). So a queued present alone (qpres, above) only moved
the wait to the clear.

- The depth fill (`v9x_d3d_hsw_depth_fill`) now waits for the blitter
  and its slot only, and is submitted without waiting: it is a draw on
  the render ring, behind the draws before it.
- A colour clear of a Haswell 32-bit or 565 target is a draw too
  (`v9x_d3d_hsw_color_fill`, called from Clear2): the rectangle in the
  clear's colour, into the target's tiled shadow when it has one, with
  no drain. Other formats, and anything it refuses, keep the blitter fill.

| Run | Change | Score |
|---|---|---:|
| zasync | the depth fill queued | 11163 |
| cfill-grab | and the colour clear drawn on the render engine (12 grabs whole) | 11634 |
| cfill2 | the same | **11884** |

With the clears off the drain, the queued present (`queued-present.patch`
above, unchanged) pays: a Flip notes the page and the render sequence its
frame ends with and returns; the blitter copies the frame to the copy
target as soon as the render engine has passed it (at a draw's slot wait,
any wait for the engines, or the next Flip), waiting for the blitter only,
and draws do not wait for a blitter busy only with that copy
(`hsw_scanout.c`, `v9x_hsw_flip_queues`). Not while GDI's cursor is drawn
into flipped pages, not on Ivy Bridge or Sandy Bridge, and not with
`V9X_HSW_NO_QUEUED_FLIPS` in the measurement mask.

| Run | Change | Score |
|---|---|---:|
| qpres4-grab | the queued present over the queued clears (12 grabs whole) | 12020 |
| qpres5 | the same | **12305** |

The counters of joindiag2 split the 6.78 M submissions: 3.04 M draws
joined a shared batch (3.76 M batches opened through it), 1.67 M were the
shader path's own batches (`v9x_d3d_hsw_draw_shader`, which does not
share), 1.15 M were pieces of indexed draws past a batch's 28 KB of
vertices. With the drains gone, the 64 KB batch (`vertex64k.patch`,
measured in the noise before) pays.

| Run | Change | Score |
|---|---|---:|
| hold1b | `-omit:` HOLD_1: the shared batch held while one batch is queued | 12296 |
| joindiag / joindiag2 | counters only | 12384 / 12350 |
| hard1 / hard1b | the queued waits bounded, and a draw's batch the slot's whole 64 KB of vertices (`V9X_HSW_PIPE_VERTEX_BYTES`, 682 TL triangles, the core's batch held to its 512) | **12567 / 12568** |

The machine hung once, at 3DMark's return to its menu after joindiag2,
and rebooted itself 14 minutes later with no record. Two waits the
queued present added spun up to 2^28 times without the engines' timeout;
they now take it, and the mini-VDD's close waits for the blitter too.

## The vertex path, trimmed

prof4 (the 12567 code under V9XPROF, game tests 20-300 s): the GPU waits
had fallen to about 4 % of the samples (`v9x_d3d_hsw_wait_slot` 2.9 %,
`v9x_hsw_idle_now` 1.3 %), so the CPU limits again; the vertex path -
`v9x_d3d_hsw_draw_indexed` 3.3 %, `v9x_d3d_dp2_compact` 2.8 %,
`v9x_dp2_fvf_convert_set` 2.5 %, `v9x_d3d_hsw_put_pool_vertex` 1.8 %,
`v9x_dp2_fvf_texcoords` 1.4 %, `v9x_d3d_dp2_vertex` 1.3 % - was the most
of the HAL's share.

- A draw's pool vertices go to the slot in one call
  (`v9x_d3d_hsw_put_pool_range`), not a call a vertex.
- Their range check is by the floats' bits (magnitude below 4096.0f's,
  which no infinity or NaN has), not by x87 compares.
- `v9x_d3d_dp2_vertex` calls the projection only for a projected stage.
- `v9x_dp2_fvf_texcoords` copies whole dwords when both ends are
  aligned, as `v9x_dp2_fvf_convert_set` already did.

| Run | Change | Score |
|---|---|---:|
| vtx-grab | the first three (12 grabs whole) | 12462 |
| vtx2 | and the texture coordinates | **12990** |

## No reads back from the slot

The slots are write-combining memory, so reading one back is an uncached
read. Several state builders set bits in a state already written there:
the target's surface state (`v9x_intel_hsw_surface_rt_mocs` and the
tiled and LLC bits: four dwords a draw), a mipmapped texture's surface
state (`v9x_intel_hsw_surface_mips`), the depth-stencil state's stencil
ops and the COLOR_CALC_STATE's stencil reference
(`v9x_intel_hsw_cc_stencil_ref`), and the SIMD16 dispatch bit patched
into the PS packet in the batch. They are now built in the DLL's own
memory and copied (`v9x_d3d_hsw_put_words`), and the PS packet is built
with its dispatch bits.

| Run | Change | Score |
|---|---|---:|
| wcrmw-grab | (12 grabs whole) | 13135 |
| wcrmw2 | the same | **13462** |

| Run | Change | Score |
|---|---|---:|
| ps11s-grab | the shader path's texture surface states built locally too (12 grabs spread over the whole run: Car Chase, Dragothic, Lobby, Nature, the theoretical tests - whole) | 13243 |
| mark | and the ring's initialising mark, read at every draw, trusted for a millisecond and forgotten at every scanout reset (DriverInit, after every mode set) | **13538** |

## The kernel's pointer probes

prof6 (the 13538 code under V9XPROF, with 3DMark started under the
profiler: a run that finds 3DMark already open is not profiled, and the
download is then the previous file) put 3.7 % of the game tests' samples
in KERNEL32's IsBadWritePtr. Its caller was the D3D core's handle-table
lookup (`v9x_d3d_handle_slot_ours`), which probed the process's whole
handle block, a page at a time, at every texture handle's lookup. The
block is one VirtualAlloc, there whole or gone whole, so its first page
(mark and stamp) now answers for it. The DrawPrimitives2 probe cache also
kept a single range a slot, so a DirectX 8 program drawing from several
vertex and index buffers in turn probed the whole next buffer at every
change; it now keeps four (`V9X_D3D_PROBE_RANGES`).

| Run | Change | Score |
|---|---|---:|
| prof6 | under V9XPROF | 12751 |
| probes | the handle block's first page; four probed ranges a slot | **14377** |

| Run | Change | Score |
|---|---|---:|
| compact-grab / idxpair | `v9x_d3d_dp2_compact`'s common case inline (no two calls a vertex) and indices stored two to a dword | 14107 (12 grabs spread over the run) / 14398: in the noise against 14377, not kept (`compact-idxpair.patch`) |
| hwcull-grab / hwcull2 | two-unit batches culled by 3DSTATE_SF instead of copied a triangle at a time through the core's cull | 14074 (12 grabs whole) / 14417: in the noise, not kept (`hwcull-two-units.patch`) |
| llc2 / omit8 | measurement: depth and textures in the LLC (`-omit:2560`); the batch's end RT flush left out (`-omit:8`) | 14274 / 14406: neither the caches nor the batch's flush limit the GPU-bound tests |

## Sixteen slots

With batches shared and no drains, the GPU-bound tests (Nature above
all: 15 % of its samples in `v9x_d3d_hsw_wait_slot`) found the queue
full 173,176 times a run. Sixteen slots (`V9X_HSW_PIPE_SLOTS`), each a
128 KB region as before, take the reserve from 1344 KB to 2368 KB
(`intel_hsw.h`, `loader.asm`, `hsw_mmio_probe.asm`, the host tests'
heap plan); the heap gives up the megabyte. The mip trees placed in a run
stayed at 748.

| Run | Change | Score |
|---|---|---:|
| slots16 | sixteen slots (full-queue waits 90,080) | 14743 |
| slots16b | the same | **14731** |

| Run | Change | Score |
|---|---|---:|
| hold4s16 / hold1s16 | `-omit:` HOLD_4 / HOLD_1 on sixteen slots | 14618 / 14706: the threshold of two stays |
| textile2 | `-omit:` TEX_TILE_Y, measurement only (textures described Y tiled, scrambled) | 14623: texture layout does not limit the GPU-bound tests |
| slots32 / slots32b | thirty-two slots, a 4416 KB reserve (experiment) | 14926 / 14905 (full-queue waits 56,094): +1.2 % for two more megabytes of every Haswell's heap - the i5-4570 has 32 MiB stolen - not kept |

## Where 3DMark's own time goes

prof7 by module (3DMark's main thread, game tests 20-300 s): V9XHAL 35.1 %,
D3D8.DLL 18.4 % (the runtime's vertex processing), WINMM.DLL 18.0 %,
KERNEL32 15.5 %, 3DMark's own modules about 8 %. The WINMM samples all lie
in `timeGetTime` (offset 62C0h, the return from its VxDCall to VTDAPI,
04420000h), and KERNEL32's largest share in QueryPerformanceCounter's
VWIN32 call (2ED7Fh): Windows 98's timers, which read the 8254 with port
I/O, slow on this chipset, and which 3DMark calls constantly - about 30 %
of the run's samples, 15 % inside a CPU-bound game window (120-140 s:
WINMM 9.7 %, KERNEL32 7.4 %). That is the platform's cost, outside the
display driver; it bounds what any driver change can do here. The
runtime's caps were checked for work they force on it: MaxVertexIndex
and MaxPrimitiveCount are FFFFh and the guard band is published
(+/- 8191), so the runtime neither splits nor clips for this driver.
## Indexed lists as they lie (b3530f19)

prof8 (13896 under the profiler) put the CPU-bound windows' HAL time in
the vertex path: in 122-140 s `v9x_dp2_fvf_convert_set` 6.1 %,
`v9x_d3d_dp2_compact` 5.5 %, `v9x_d3d_hsw_draw_indexed` 4.9 %,
`v9x_d3d_hsw_put_pool_vertex` 2.9 %, `v9x_dp2_fvf_texcoords`,
`v9x_d3d_dp2_vertex` and `v9x_d3d_dp2_pair` 6.5 % between them - each
vertex converted to the TL layout, compacted into a pool, then copied
again into the slot. The asis experiment had skipped that only for the
9 % of lists already in the TL layout.

An indexed list of pre-transformed vertices now goes to the engine op
`draw_indexed_fvf` (appended to `V9X_D3D_ENGINE_OPS`) when nothing has to
change in the vertex: no projected stage, D3DCOLOR colours, no depth
cut. Haswell copies the index range's vertices as they lie, a dword at a
time, and describes the application's layout in VERTEX_ELEMENTS
(`struct v9x_hsw_fvf`, `v9x_intel_hsw_fvf_source`): diffuse, specular and
each stage's coordinates from their FVF offsets, the TL conversion's
defaults (white, black with alpha 1, zero) where the format has none.
The half-pixel move the copy made on the CPU is SF's viewport transform,
through an identity +0.5 SF_CLIP_VIEWPORT that initialisation writes at
`V9X_HSW_INIT_SF_CLIP_VIEWPORT` in every slot; 3DSTATE_SF is sent with
each appended draw, so such draws share batches with converted ones. A
range past one slot, a vertex outside +/- 4095 or flat shading is
declined and converted as before.

| Run | Change | Score |
|---|---|---:|
| fvf1-grab | one grab | **15384** |
| fvf1-grab2 | twelve grabs over the whole run; pictures checked in every test | 15037 |

## The stutters: DXT locks (2a4c3704, 3eeca05a)

Some tests held a frame for about a second (Car Chase low detail most).
A flip-gap log (temporary: every flip more than 120 ms after the last,
with the Locks, their time and the DXT copies inside it) found one cause
inside the game tests. The Direct3D 8 runtime uploads a test's managed
DXT textures by Lock in its first frames - 300 to 900 locks - and the
HAL's lock of an engine-placed DXT level copies it out of its block tree
and back at Unlock. The tree is in the uncached aperture, and the copy
read it a byte at a time: each read a bus transaction.

| Run | Copy | Car Chase low's first held frame (copying) | Game tests with a frame over 120 ms | Score |
|---|---|---:|---:|---:|
| gapdiag | a byte at a time | 1066 ms (943) | 7 of 7 | |
| dxtcopy-diag | a dword | 287 ms (223) | 7 of 7 | 15473 |
| qcopy-diag | a qword, through the x87's 64-bit integer load and store, the x87 state saved | 180 ms (115) | 3 of 7 | 15510 |
| qcopy | the same, without the log | | | **15494** |

The rest of those frames is not the copy (Car Chase high's first frame
took 611 ms with 97 ms of copying). Not done: skipping the read for a
level nothing has written yet. Its contents are undefined, so that would
be correct, but only if every path that writes a DXT level (Unlock, Blt,
TexBlt, the DDI 9 level and volume paths) clears the mark; one missed
would have Unlock write zeros over the texture. Left for a write-path
audit and a probe that reads each path back.

## After the own-format lists

prof9 (after b3530f19) still had conversion in the CPU-bound windows:
large indexed lists, whose range passed one slot's 64 KB, were declined
and went through the pool's piece path. They are drawn in pieces now by
the same builder, each piece's vertices copied as they lie (da735be4).
prof10 (15122 under the profiler) then put a third of
`v9x_d3d_hsw_draw_indexed_fvf` in its scan for the list's bounds, which
the walker's validation pass had just made for the largest index alone;
that pass now finds both and hands them over while the sink runs
(c6985c6a). The rows below were all run with twelve whole-run grabs, a
few hundred points under a run without.

| Run | Change | Score |
|---|---|---:|
| fvf1-grab2 | own-format indexed lists (b3530f19) | 15037 |
| fvfpieces-grab | and those past one slot in pieces | **15697** |
| fvflist-grab | and plain lists of 32 triangles or more drawn as they lie too, through a 0, 1, 2 ... index sequence | 15615: not kept (`fvf-lists.patch`) |
| idxrange-grab | the bounds from the walker's pass | **15932** |
| rangepieces-grab | pieces cut as runs of triangles whose index range fits a slot, each copied as one span | 15884: not kept (`range-pieces.patch`) |

By test (qcopy, 15494): Car Chase 203.8 / 89.4, Dragothic 169.4 / 90.6,
Lobby 303.4 / 153.9, Nature 102.6 fps. In prof9 every game test but
Nature is CPU-bound: the HAL 20-45 % of its samples, D3D8.DLL's software
T&L 15-30 %, and 3DMark's timer calls (WINMM and KERNEL32) 17-52 %, most
in Lobby's low detail (flips never refused: `FlipStillDrawing` 0, so
those calls are 3DMark's own).

How much of it is the pixels: a measurement-only build drew every 3D
draw into a 64 x 64 drawing rectangle (`tiny`, not kept). 3DMark 2001 SE
rose from about 15500 to 18350, Nature only from 102.6 to 132.4 fps,
Dragothic's high detail from 90.6 to 103.1. The fill and the GPU's pixel
work are under a fifth of every game test; the rest is CPU work - the
HAL, the runtime's software T&L and 3DMark's timers - and per-draw GPU
work. HiZ and the like cannot move the score much; the runtime's T&L
(D3D8.DLL, 15-30 % of each CPU-bound test) is the largest share left that
a driver could take on, through a hardware T&L device.

## The hardware T&L device, measured (not offered)

The October T&L device (`V9X_D3D_TNL_DEVICE_OFFERED`) was turned on, and
offered to DDI 8 too (its caps in D3DCAPS8, object-space DDI 8 draws on
its path with the stream's stride): 3DMark 2001 SE then picks hardware
T&L by itself. Every row below has twelve whole-run grabs; the runtime's
T&L scores 15932 so (16277 / 16219 without grabs).

| Run | Change | Score | CC low / high | Drag. low / high | Lobby low / high | Nature |
|---|---|---:|---|---|---|---:|
| idxrange-grab | the runtime's T&L (reference) | 15932 | | | | |
| tnlon-grab | the October device, each vertex converted and gathered | 10189 | 132.9 / 60.7 | 107.4 / 64.8 | 166.9 / 100.6 | 79.8 |
| rawtnl-grab | indexed lists fetched as they lie (`draw_tnl_fvf`) | 10312 | | | | |
| rawgather-grab | the gather keeps indices into the call's vertices; the raw path's normal check fixed (it declined every lit draw) | 13088 | | 177.7 / 101.9 | 173.7 / 106.8 | 84.9 |
| rawstride-grab | DDI 8's stream stride for the layout | 13098 | | 177.4 / 102.4 | 174.0 / 106.1 | 84.9 |
| vsjoin-grab | T&L draws share batches | 13901 | | 186.4 / 102.1 | 202.8 / 119.3 | 90.3 |
| keycache-grab | key and constants kept while the state is unchanged, reused in the batch | **14113** | | 190.9 / 104.9 | 206.2 / 122.6 | 91.1 |
| tnlstrips-grab | strips handed over as index lists | 14020: not kept | | | | |

With the device, D3D8.DLL fell from 15-30 % of a game test to under 6 %,
and the GPU's own geometry rate doubled (High Polygon Count 5.9 to
14.5 MTriangles/s; Environment Bump 148.6 to 752.8 fps). Dragothic is
faster than on the runtime's T&L (169.4 / 90.6). The rest is slower,
and parts are wrong or missing, so the device stays off:

- draws under a cube map or projected coordinates are refused under T&L
  (DDI 8's fixed-function shader path takes only pre-transformed
  vertices), so objects go missing;
- vertex blending, texture-coordinate generation and texture transforms
  are not done: Lobby's characters are missing or drawn as flat shapes,
  Car Chase's sky is wrong;
- in Lobby the CPU still spends per draw: the gather, the key, the
  copy.

Committed behind the switch: 828d7e8a, 67e0ceba, d0db2396.

## The hardware T&L device made right, then fast (2026-12-18, still not offered)

What was wrong with the device was found by measuring it rather than by
reading 3DMark's frames. Frame grabs land on different frames from run
to run, so they cannot be compared pixel by pixel. V9XTNLP.EXE
(`tools\diag\d3d8_tnl_probe_win32.c`) can: it draws the same scenes on
a DirectX 8 HAL device with software vertex processing (the runtime's
T&L) and on one with hardware vertex processing (this driver's), and
compares them. 35 scenes cover:

- lighting, texture transforms, two stages, every coordinate
  generation mode, projected coordinates, vertex fog, blending,
  near-plane clipping and a pixel shader;
- vertex buffers with a base vertex, strips, fans, many draws a frame,
  meshes spread wider than a batch, and lines and points.

A census of 3DMark's object-space draws (`V9X_D3D_TNL_CENSUS`,
`V9XTNL.LOG`) said what it uses.

What was wrong, in the order it was found:

| Defect | Seen as | Fix |
|---|---|---|
| DirectX 8 hands the world matrix over as 256 (`D3DTS_WORLDMATRIX(0)`); only 1 was kept | Lobby's characters as slabs, objects without their transforms | 256-259, DX7's 4-6 and `TEXTURE0-7` kept (0cf6f78e) |
| Texture transforms and coordinate generation not done | Car Chase's sky, stage-1 maps | Key fields and VS kernel code, host-tested in the EU model (0cf6f78e) |
| Draws under a pixel shader or the stages' own program refused | Nature's water, DOT3 and bump tests missing | CPU path through the reference evaluator (0cf6f78e) |
| The vertex stage's viewport made no half-pixel move | Every T&L picture half a pixel up and left of the runtime's | `draw->centre_offset` in the SF viewport (1337e58e) |
| `D3DTTFF_PROJECTED` dropped by the runtime, which sends it only to a driver claiming `D3DPTEXTURECAPS_PROJECTED` | Projected maps undivided | Claimed with the device (1337e58e) |
| Light indices of 32 and more ignored | Lobby's rooms black | Index-to-slot map (1ca5a10a) |
| Triangles whose corners span more than a batch counted, not drawn | 3DMark's High Polygon Count read 102 MTriangles/s | Spread draws compacted (74dc3d64) |
| Object-space points and lines counted, not drawn | - | The CPU path (dfac7e29, 7571515c) |

Vertex blending is done on the CPU path. The DDI 8 caps claim four
matrices, none indexed. Neither 3DMark nor the probe's other scenes
need it, but the probe's Blend scene passes.

Then the speed. A profile of a T&L run attributed:

- 7 % of samples to the per-triangle gather of strips
  (`v9x_d3d_tnl_raw_triangle`, a divide a corner);
- about 10 % to waits on the render engine, most of them from the
  vertex-kernel cache. It had eight fixed slots, fewer than Lobby has
  keys, and drained the engine at every miss.

Rows with 12 grabs, except where noted:

| Run | Change | Score | Car Chase | Dragothic | Lobby | Nature | High Poly MT/s |
|---|---|---:|---|---|---|---:|---:|
| swproj-grab | runtime's T&L, `PROJECTED` claimed (the same 3DMark workload) | **15804** | 216.3 / 94.4 | 171.3 / 97.7 | 294.5 / 152.1 | 104.9 | 5.9 |
| keycache-grab | the device before this round | 14113 | | 190.9 / 104.9 | 206.2 / 122.6 | 91.1 | |
| texsets1 / cpu1 / cpu2 | world 256, texture sets, CPU path | 13866 / 13712 / 13658 | | | | | |
| tnlfix1-grab | half-pixel viewport, `PROJECTED` claimed | 12269 | | 146.0 / 92.7 | 184.9 / 105.9 | 79.9 | 14.7 |
| noprojcap-grab | the same without `PROJECTED` | 13689 | | | | | |
| lightslot-grab | any light index | 11698 | | 146.8 / 90.5 | 165.8 / 103.5 | 80.0 | 14.5 |
| vsarena-grab | vertex kernels in a 64 KB arena, misses without a drain | 12971 | 186.5 / 87.0 | 145.4 / 90.7 | 202.6 / 123.4 | 80.2 | 14.6 |
| wide-grab | whole draws of any size gathered, wide triangles drawn | 12627 | | 149.6 / 95.8 | 182.2 / 111.5 | 80.2 | 9.2 |
| compact-grab | spread indexed draws compacted | **16248** | 229.8 / 97.2 | 220.0 / 123.1 | 268.3 / 139.6 | 93.5 | 37.6 |
| offered1-clean | the same, points and lines, no grabs | **16729** | | | | | |

The runtime's T&L without `PROJECTED`, clean, is 16219 to 16277, so
the device is now about 3 % faster. It also draws Dragothic's and DOT3's
projected maps, which 3DMark leaves out when the cap is not claimed.

Two rows are lower than they look:

- lightslot-grab is lower because it computes the lights it used to
  drop.
- A build between vsarena and wide (rawdraw2, 15932) dropped every wide
  triangle and is not a result.

The release probes on the offered build match the baseline: V9XD32
PASS (T18 too), V9XGLP PASS, V9XGLIDP FAIL failures=2 (the old two),
V9XR3DP COMPLETE, V9XWPRS PASS, V9XFBCMP PASS. V9XTNLP passes all 35
scenes.

Still behind the runtime's T&L: Lobby (268 / 140 against 295 / 152) and
Nature (93.5 against 104.9).

Not done or not known:

- The CPU path is plain C. It serves Nature's water, the pixel shader
  tests and bump mapping.
- DirectX 7's T&L draws have no CPU path for shaders or blending, and
  claim no blend matrices.
- User clip planes are not claimed.
- Point sprites under T&L are drawn one pixel wide.
- The one all-white frame and one green shape in Lobby, in
  compact-grab's frames, are not checked against the runtime's.

`V9X_D3D_TNL_DEVICE_OFFERED` stays 0 until the decision is made to
offer it.

## The T&L device past the runtime's (2026-12-18, still not offered)

Every run below is a clean one: 3DMark 2001 SE's default benchmark,
no grabs, T&L offered (`V9X_D3D_TNL_DEVICE_OFFERED` 1 in the build,
0 in the commits). The runtime's own T&L scores 16219 to 16277 on the
same machine.

| Run | Commit | What it adds | Score |
|---|---|---|---|
| sprite2-clean | | before this section | 17182 |
| pscen1 | 8a4709d2 | PS 1.x draws on the vertex stage (draw_shader_tnl, wide key) instead of the CPU path | 17283 |
| kslot1 | a89955ec | fixed-function kernels in any slot: 34,000 full drains a run gone | 17839 |
| vre1 | a89955ec | a joined draw reuses vertices its batch already copied | 18147 |
| gat1 | a89955ec | gathered vertices stored a dword at a time | 18536 |
| idx1 | b0819eb0 | index loops as small functions | 18598 |
| hold1 | b0819eb0 | indices two to a dword store; completion read every other draw | 18793 |
| rbench2 | 3b296296 | branchless index range scan | 18971 |
| cbench1 | 252c768d | cube and volume lookups bounded | 19060 |
| hwpt1 | 822c2ac1 | hardware point sprites | 18966 |
| vbsys2 | 02950fdd | driver vertex buffers in the driver's system memory; static ones copied to the GPU once a lock | 20082 |
| vbres1 | ae24a499 | batches as wide as a GPU-held buffer reaches, nothing compacted | 23729 |
| vbres2 | f28d7798 | shader T&L reads GPU-held buffers too | 23718 |
| vbres3 | f28d7798 | no index scan for GPU-held buffers | 24401 |

Losses, not kept:

| Run | What it tried | Score |
|---|---|---|
| rbench3 | the range scan as two chains (registers spilled: 4.2 cycles an index against 3.5) | 18953 |
| cbl1 | branchless compaction | 18904 |
| vbgpu1 / vbgpu2 | driver vertex buffers left to DirectDraw | 1959 / 1732 |
| vbsys1 | vertex buffers moved to system memory by their caps | the runtime refused the buffers |

vbres3 by test, against rawfast-clean (17160) at the start of the day:

| Test | rawfast-clean | vbres3 |
|---|---|---|
| Car Chase Low / High | 248.6 / 104.7 | 420 (vbres1) / 139 (vbres1) |
| Dragothic Low / High | 231.9 / 130.8 | 389.2 / 182.5 |
| Lobby Low / High | 286.6 / 146.4 | 349.8 / 170.1 |
| Nature | 92.6 | 133.9 |
| High Polygon Count, 1 / 8 lights | 38.1 | 117.2 / 86.7 MTriangles/s |
| Pixel Shader | 130.8 | 490.5 |
| DOT3 Bump Mapping | 75.8 | 324.5 |
| Point Sprites | 1.2 MSprites/s | 65.9 MSprites/s |

### What each step found

- **Kernel slots.** A fixed-function kernel's slot was a fixed function
  of its description, and descriptions sharing a slot (stage 1's
  combines and the fog colour are not in the index) took turns, each a
  full drain of the render engine. The drain census
  (`v9x_d3d_hsw_drains`) counted 34,000 in a run, nearly all in Car
  Chase. Now a kernel is looked for in any slot and a miss takes one no
  queued batch uses.
- **The range scan's branches.** A rdtsc census timed the scan at 6.5
  cycles an index on Dragothic, warm or cold: mispredicted compares,
  not memory. Without branches it takes 3.5.
- **The copy's cost.** A one-time benchmark wrote 256 KiB into the
  reserve in 48k cycles, against 116k into cached memory; timed in the
  run, large vertex copies took 0.15 to 1.3 cycles a byte, cold reads
  the larger part. So the copy's cost is reading the application's
  buffers, and only buffers the GPU reads in place could remove it.
- **Point sprites.** Claiming point sizes moved every sized point to the
  CPU path, at 1.1 MSprites/s (13.8 before, one pixel wide). The vertex
  kernel now writes each point's width to its VUE header (`POINT_SIZE`,
  `POINT_SCALE` and a PSIZE input in the key), SBE replaces both units'
  coordinates under POINTSPRITEENABLE, and the list is drawn as the
  hardware's points. V9XTNLP's Sprites scene lights 2176 pixels against
  the runtime's 2216: the hardware's edges at fractional widths.
- **Driver vertex buffers.** The DirectX 8 runtime asks the driver for
  its vertex buffers only when the device claims HWVERTEXBUFFER, the
  execute-buffer callbacks are in DDHALINFO, and `ddCaps.ddsCaps` has
  DDSCAPS_EXECUTEBUFFER; without the last, DirectDraw never called them.
  The trace (V9XEXB.LOG) showed static vertex buffers as
  VERTEXBUFFER | HINTSTATIC, write-only, every lock reaching the driver
  with no range. Declined, DirectDraw put them in the aperture, and
  reading them for the per-draw copy took 81 % of the run (1732).
  Moving them by their caps made the runtime refuse them. The driver
  now allocates every execute buffer from a HEAP_SHARED heap, marked in
  `dwReserved1` and freed at destruction; a static vertex buffer is
  copied whole into DirectDraw's heap at the first T&L draw after a
  lock (up to 12 MiB; one locked eight times is treated as dynamic).
- **Wide batches.** With nothing copied, a batch from a GPU-held buffer
  spans every vertex its 16-bit indices can name in that buffer:
  nothing is compacted, and since vbres3 nothing is scanned.

### Where the time goes now

profres1 (vbres1 under the profiler), game tests 20-300 s: V9XHAL 28 %,
WINMM 27 %, KERNEL32 20 %, D3D8 7 %. The two timer modules, 3DMark's own
calls, are now the largest share. In the HAL nothing is above 3 %: the
range scan (since removed for GPU-held buffers), the completion and
blitter reads, the batch's index passes, the T&L key.

### Not done

- Index buffers stay the runtime's: a batch's indices are widened,
  rebased and stored three times.
- The texture pool is not on the M4800, so the vertex copies come from
  stolen memory; the 12 MiB cap was not reached here (6.5 MiB).
- DirectX 7's vertex buffers go through the same callbacks, untested
  beyond V9XD32.
- `V9X_D3D_TNL_DEVICE_OFFERED` stays 0.

## Not yet done

- The other machines that run `d3d_hsw.c`: Ivy Bridge and Sandy Bridge
  are excluded by `v9x_d3d_hsw_on_haswell`; the i5-4570 has not run it.
- V9XGLIDP after V9XD32 (above), on 1.8.0 as well.
- One run each; the earlier rows show a run's noise is about 2 %.
