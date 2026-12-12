# Direct3D across engines: let the CPU run ahead, send less per draw, fetch vertices in place

Date: 2026-12-13. Status: proposed; nothing coded or measured under this
plan. Four decisions owed (end of file).

## Why

W98NV50 (`C:\everything\W98NV50`, MIT, a single-card Win98 driver for the
GeForce GTS 250) records what made its Direct3D HAL fast, with the
measurements, in `hal32/design.md` sections 7, 16-22 and 26-29 and
`hal32/history.md` ("The CPU-time changes of 2026-11-09"). Read against
our tree on 2026-12-13, most of its levers are not about Tesla. They are
about how a HAL feeds any engine with a command stream, and several of our
engines lack them. This plan collects them in one place, in the shared
core where they can live there, and names which engine plans already
cover the engine-specific half.

Its claims are its own records, not our measurements:

- Seven CPU-time changes together gave 3DMark 2001 SE +13 % on its card:
  handle lookups by hash, single-instruction log output, SSE2 index work,
  constants sent as differences, constants rebuilt only when a state they
  read changed, vertex copies reused within one DrawPrimitives2 call, and
  Flip running one frame ahead with vsync off (its bisection run 4,
  2026-11-10).
- Running ahead with no bound made the picture freeze and jump: in
  3DMark 2001's fill-rate tests the CPU queued tens to hundreds of frames
  inside one refresh and the display took 4-8 new starts a second. A bound
  of two frames ahead of the GPU fixed that at no cost to the score.
- Its remaining costs, kept on purpose (section 27): a fence that drains
  the GPU at every kick (258 kicks a frame in one 3DMark test), DX8 vertex
  buffers copied once per call because the Win98 DX8 runtime never tells
  the driver of a Lock, and a 256 KB pushbuffer.

What our own records already say, for and against:

| Evidence | Points to | Record |
|---|---|---|
| Haswell: letting the render engine run while the next draw is built took Half-Life mwd5 from 60.5 to 79.3 fps | overlap pays | [intel-haswell-pipelined-submission.md](intel-haswell-pipelined-submission.md) |
| G96: 3DMark 2001 SE spends about 20 % of samples polling engine registers and 9.1 % spinning for the retrace at Flip | overlap and flip pacing | [2026-11-28-g96-3dmark2001se-profile.md](../decisions/2026-11-28-g96-3dmark2001se-profile.md) |
| G96: a 3D push ring with a fence lowered polling but not the score, and single tests moved by factors of two both ways | overlap alone, unmeasured spread | [2026-11-28-nvidia-push-ring-not-shipped.md](../decisions/2026-11-28-nvidia-push-ring-not-shipped.md) |
| Gen3: sending repeated state less did not move Half-Life's fps; submission is CPU-bound | state deltas are not free wins | [intel-gen3-batch-cost.md](intel-gen3-batch-cost.md) |
| NV34: 35 % in uncached pushbuffer writes, 13 % in idle polls | words per draw and overlap | [nvidia-nv34-d3d-throughput.md](nvidia-nv34-d3d-throughput.md) |
| Voodoo4: an idle wait and a full state reload every ~12-triangle batch | batch size, overlap, deltas | [3dfx-vsa100-d3d-throughput.md](3dfx-vsa100-d3d-throughput.md) |
| Haswell T&L device slower than the runtime's T&L (3DMark 2000 1558 against 2322), measured at 400 MHz and before write-combining | per-batch cost before T&L | [haswell-d3d-tnl-device-speed.md](haswell-d3d-tnl-device-speed.md) |

## The levers

Each lever: what W98NV50 does, what our tree has (at `1c73f6f9`), and
where the work goes.

### L1. Fewer, larger batches; indexed pools handed whole

- **W98NV50:** one kick per DrawPrimitives2 call. Indices go into the
  pushbuffer two to a word; vertices are fetched as arrays.
- **Ours:** the core already does this for engines that ask.
  `batch_triangles` (at most `V9X_D3D_BATCH_MAX`, 512) and
  `indexed_pool_vertices` (up to `V9X_D3D_DP2_POOL_MAX`, 8,192) with
  `draw_indexed` are set on Haswell (`d3d_hsw.c`) and GCN (`d3d_vi.c`);
  Evergreen sets `batch_triangles`. Gen3 (`d3d_i9xx.c`), NV34, NV50 and
  RS690 leave both at 0, so they get `V9X_D3D_INDEXED_BATCH` (64)
  triangles a call, expanded to three vertices a triangle. NV50's engine
  takes 2,048 triangles a batch (`V9X_D3D_NV50_CHUNK_TRIANGLES`) but is
  never handed more than 64.
- **Work:** per engine, set `batch_triangles` to what its push area holds
  and add `draw_indexed` where the chip has an inline index or element
  method (NV50 `VB_ELEMENT_U16`/`U32`; the others to be read). No core
  change is expected; the gate is the core's existing host tests plus
  V9XD32 on the engine.
- **Applies to:** every engine that waits for idle per batch: the fewer
  batches, the fewer waits, even before L2.

### L2. Let the CPU run ahead of the GPU, bounded

Two parts, both shared code once an engine has a fence.

- **L2a, the command stream.** The engine's next batch waits only for
  the slot it reuses, not for the engine to go idle. This is
  engine-specific and already planned per engine (Tesla push ring, NV34,
  Voodoo4, Haswell pipelined submission, GCN's CP chunks). This plan adds
  nothing to those except the counters (L5) and the lesson below.
- **L2b, Flip.** Today `v9x_flip_body` (`ddhal_core.c`) drains the engine
  unless `v9x_scanout_flip_queued()` says the flip is queued in the
  command stream, which only the Rage 128 CCE and GCN do. W98NV50 gets the
  same effect without command-stream flips: Flip records the start, and
  the first driver entry that finds the frame's fence passed writes it
  (its `flip_queued`/`flip_poll`). That needs only a fence and a CPU
  register write, which is what VGA-CRTC flips (NV50, NV34, others) are.
  GCN's `v9x_eg_flip_advance`, called every eighth submission from
  `v9x_present_note_submission`, is the same idea for one family; L2b
  makes it common.
- **The bound.** A Flip first waits for the GPU work of the Flip two
  before it (W98NV50's `FLIP_LEAD` 2). Without it an engine with a deep
  ring queues frames inside one refresh. Whether our not-shipped Tesla
  ring's swings came from this is not known: that build still drained at
  Flip, so its lead was at most one frame. The bound goes in with L2b,
  not after.
- **Vsync.** W98NV50 runs ahead only with vsync off ("latest wins"):
  under vsync the frame is held for the display anyway. Michael plays
  vsync on (`measure-perf-with-vsync-on`), so L2b's gain is mostly in
  removing the CPU's spin for the retrace, not in frame rate; measure it
  with vsync on.

### L3. Send only what changed

- **W98NV50:** constants as word differences against a CPU copy of each
  constant buffer; a render state set to its current value does nothing;
  constants rebuilt only when a state a constant reads changes; texture
  descriptors written once per texture and sampler states from a cache;
  the stream binding kept when unchanged; the program cache compares the
  last program found before hashing (20 % of program lookup time).
- **Ours:** per engine. NV50 sends every batch's whole state and its
  texture tables (`d3d_nv50.c` header). Gen3 tried deltas and they did
  not move Half-Life ([intel-gen3-batch-cost.md](intel-gen3-batch-cost.md)),
  because the CPU, not the GPU, was the limit there.
- **Work:** a shared helper, not a framework: a shadow of the last state
  words an engine emitted, compared before emitting (W98NV50's
  `g3d_cb_update`). Engines adopt it one at a time, each only after L5's
  counters show state words as a real share of its pushbuffer bytes.
- **Rule from Gen3:** a delta is taken only where the counters say words
  or the GPU's state reload are the cost. On a CPU-bound engine the
  compare can cost what it saves.

### L4. Vertices: copy once per call, fetch in place

- **W98NV50:** each DrawPrimitives2 call's vertex range is copied once
  into a video-memory vertex ring (four fenced segments) and fetched by
  the engine with the application's stride and formats; a later draw of
  the same call whose streams lie inside that copy reuses it. Indices are
  scanned on the CPU for the range actually used: applications pass
  MinIndex/NumVertices covering the whole buffer, which copies too much,
  and a narrower range draws spikes.
- **Ours:** the core converts every vertex into `V9X_R3D_VERTEX` and
  engines send it inline or copy it per batch. Haswell has a 64-entry
  vertex cache keyed by pool address. No engine fetches the application's
  own layout.
- **Work:** after L1 and L2, and only on an engine whose profile shows
  vertex conversion or vertex words as the cost. It needs a vertex area
  guarded by the fence of L2a, and a per-engine table from FVF elements to
  the fetch unit's formats, with the convert-and-copy path kept for what
  the table cannot express.
- **DX8 vertex buffers:** W98NV50 confirms what our Haswell T&L plan
  Phase 3 assumed: the Win98 DX8 runtime keeps them in its own system
  memory and never tells the driver of a Lock, so a copy kept across calls
  needs the D3DBuffer (DDHAL_DDEXEBUFCALLBACKS) callbacks. Neither project
  has traced them. That trace stays in the Haswell plan.

### L5. Counters per frame, shared by every engine

- **W98NV50:** its profile prints, per frame: DrawPrimitives2 calls,
  draws, kicks, fence reads, each wait site as count x average µs, and
  bytes of vertices, indices, constants and pushbuffer, plus how often a
  state or binding was kept.
- **Ours:** V9XPROF samples where the CPU is; V9XTRACE and
  `d3d_diagnostics` count some events per engine. Nothing reports kicks,
  waits by site, or pushbuffer bytes per frame the same way on every
  engine, which is why the Tesla ring decision could not tell spread from
  effect.
- **Work:** the counters in `d3d_diagnostics`, written by the core and by
  each engine's submit and wait paths, published in the trace snapshot.
  This is Phase 0 and the measurement for every later phase.

## Phases

Each phase ends with its gate on the named machine; a phase that does
not move its counters stops there, recorded.

### Phase 0: counters (L5)

- In the shared diagnostics: per frame (counted at Flip, or per second
  without flips) DrawPrimitives2 calls, engine batches, triangles a batch,
  pushbuffer bytes, waits by site (begin-of-batch idle, slot reuse, Flip
  drain, retrace spin) as count and total time.
- Each engine's submit and wait paths increment them; an engine not yet
  wired reports zero, not a guess.
- Gate: `build-host.ps1` with a host test of the counter arithmetic;
  V9XD32 on two engines, one waiting per batch (Gen3 or NV50 when fitted)
  and one pipelined (Haswell); a V9XTRACE snapshot shows the counters.

### Phase 1: batch size and indexed pools (L1)

- Engines in order of available hardware: Gen3 (netbook), NV34
  (M-28DFMK, remote, owner consent), RS690 (M-GB8KRE), NV50 when a Tesla
  card is fitted.
- Per engine: `batch_triangles` from its push area, then `draw_indexed`
  if the chip has an element method.
- Gate per engine: V9XD32 PASS at 16 and 32 bpp; Phase 0's counters show
  batches per frame falling; the engine's usual game run recorded.

### Phase 2: Flip without the drain, two frames ahead at most (L2b)

- Common code in `ddhal_core.c`: a Flip on an engine with a fence records
  the target and returns; `v9x_present_note_submission` and the HAL's
  entry write it when the frame's fence has passed; the next Flip waits
  for it first; every Flip first waits for the frame two flips back.
- GCN's `v9x_eg_flip_advance` and the Rage 128's queued flips move onto
  it only if that changes nothing they do (their own gates rerun).
- Needs an engine with a per-batch fence: Haswell first (it has one),
  then each engine as its L2a plan lands.
- Gate: V9XDDP's flip checks and V9XD32 on Haswell; a game run with
  vsync on shows the retrace-spin counter near zero and no frame shown
  late (Lock and GetFlipStatus checks in V9XDDP).

### Phase 3: state deltas where the counters point (L3)

- The shared shadow-and-compare helper with a host test.
- Adopted per engine only where Phase 0 shows state words as a large
  share of pushbuffer bytes on a GPU-bound run.
- Gate: as Phase 1, plus the state-words counter falling.

### Phase 4: vertices in place (L4)

- Only on an engine where Phases 1-3 leave vertex conversion or vertex
  words on top of the profile. Its own sub-plan before code.

## Not in scope

- A ring-0 owner of the GPU (W98NV50's `nv50core.vxd`): discussed
  2026-12-13, not adopted; revisit per family if a channel GPU needs
  several channels, interrupts or hang recovery.
- SSE2 copies: the HAL supports CPUs without SSE2.
- FSAA and its compressed surface kinds; the Z lock converted on the GPU
  (one game).
- Hardware vertex processing for DX8 programs (DDI 8 keeps the runtime's).
- Copying W98NV50 code: its HAL is MinGW, C99 and SSE2 with policy in a
  VxD. Ideas and register facts are taken with attribution; code is
  written to our layering.

## Decisions owed

1. **Measurement.** 3DMark runs are recorded, never compared
   (`no-3dmark-performance-chasing`), except under
   [d3d-core-throughput.md](d3d-core-throughput.md). Is this plan under
   that exception, or are its gates counters plus Half-Life mwd5 only?
2. **Phase 2's lead.** Two frames, as W98NV50, or one, which is what our
   queued GCN and Rage 128 flips give today?
3. **Order.** Phase 1 first on the netbook's Gen3 (always reachable), or
   wait for a machine whose engine waits per batch and has a game
   baseline (NV34, Voodoo4)?
4. **The Tesla ring.** Rerun `nvidia-push-ring` with Phases 0-2 under it
   when a Tesla card is fitted, or drop the branch and rebuild it on L1's
   larger batches?
