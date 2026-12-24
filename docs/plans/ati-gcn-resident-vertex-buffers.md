# GCN: vertex and index buffers the GPU keeps between draws

Status: steps 1-4 done 2026-12-22 on the Carrizo: route A works
([record](../decisions/2026-12-22-gcn-resident-vb-route-a-works.md)),
route B not built, and vertex-shader and fetch draws read placed
buffers in place
([record](../decisions/2026-12-22-gcn-resident-vb-drawn-in-place.md)).
The span is 64 MiB above the heap, not the 32 MiB from it designed
below. The R7 250 (GCN 1) has it too since 2026-12-24, with a cache sync
at each DrawPrimitives2 call that both chips needed
([record](../decisions/2026-12-24-oland-hardware-vertex-processing.md)).
Next: step 5, the flip wait. Follows
[ati-gcn-hardware-vertex-processing.md](ati-gcn-hardware-vertex-processing.md),
whose step 1 chose a bulk copy per draw until a route to driver memory
was found. Three decisions owed (below).

## Why

Under the GPU vertex path every 3DMark03 draw now reaches the GPU and
its frames match the software path
([record](../decisions/2026-12-22-gcn-hwvp-frame-check-and-profile.md)).
It is still slow. V9XPROF on the t630 (main `8e5e2647`) puts the HAL at
61.5 % of 3DMark03's main thread, and within it:

| Cost | Share | Exists because |
|---|---|---|
| copying vertex streams to the arena | 12.1 % | the buffers live in the runtime's system memory |
| compaction | 9.2 % | each copy is bounded, and wide spans waste it |
| reading indices (range, rebase) | 8.9 % | the copy needs the vertex range |
| flip waits | 12.0 % | a poll with two MMIO reads a pass |

About 30 % of the main thread is the CPU handling vertex and index data
on every draw. The parent plan's rule, "no per-vertex CPU work on the
hardware path", is not met, and cannot be while every draw copies.

**The goal:** a draw's CPU cost does not grow with its vertex or index
count. A buffer the application does not change is copied once; a draw
names it by address.

## What is known

- **The runtime keeps every buffer in its own system memory** (Phase 0,
  runs A-E, [record](../decisions/2026-12-21-gcn-hwvp-phase0-runtime.md)).
  The driver sees a CreateSurfaceEx handle over that memory.
- **The driver is not told when the application writes one.** Run E
  logged `Lock` on every execute-buffer surface; none arrived. DirectDraw
  locks system-memory surfaces itself.
- **The runtime's own route to driver memory was not reached.** Claiming
  `HWVERTEXBUFFER`/`HWINDEXBUFFER` changed nothing (runs A, B).
  Claiming `DDSCAPS_EXECUTEBUFFER` and registering the execute-buffer
  callbacks made `CreateVertexBuffer` succeed and the first `Lock` fail,
  with no callback reached (runs C, D). Where the runtime went instead
  was not found. That is an unfinished measurement, not a closed route.
- **DISCARD works today** because each draw copies at draw time (V9XD9
  `/hwvs` `HwvsFfVbDiscard`, 2026-12-22).
- **Room:** the t630's DirectDraw heap is 128 MiB of carve-out at BAR0
  ([record](../decisions/2026-12-20-carrizo-128-mib-heap.md)); the
  arena and rings are in a separate 4 MiB window.

## The routes

### A. Buffers the driver allocates (the native route)

The runtime asks the driver for each vertex and index buffer, places it
in video memory, and sends `Lock`/`Unlock` to the driver, which then
knows every write; DISCARD becomes a rename the driver does. No copy,
no detection. This is how Windows 2000 drivers work, and how Windows 9x
vendor drivers must have worked.

Unknown: the Windows 9x DX8/9 runtime's conditions for it. Leads:

1. Finish run D: find which call fails at the first `Lock` of an
   execute-buffer surface (the DirectDraw `Lock` of a surface whose
   caps say `EXECUTEBUFFER`, versus `V9xExeBufLock`), with the debug
   runtime and the ddraw-level log.
2. Read the DX7 and DX8 DDK's Windows 9x rules for D3D buffers
   (`DDHAL_DDEXEBUFCALLBACKS`, `CanCreateD3DBuffer`, the surface caps
   and heap flags a buffer needs).
3. Capture a vendor Windows 9x DX9 driver's caps and callbacks, as the
   W98NV50 work did ([api-coverage-from-w98nv50.md](api-coverage-from-w98nv50.md)):
   which DirectDraw caps, `ddsCaps`, heap flags and callback tables it
   hands DirectDraw. This needs a machine running a vendor driver
   (decision 1).

### B. The runtime's buffers, copied once and checked for writes

Keep the system-memory buffers. Keep a GPU copy of each in the heap,
valid until the application writes the buffer. Then the copy is made
again, only the changed pages, and only when a draw needs it.

It needs to know which pages were written. Candidates, each to be
measured before it is built:

1. **x86 dirty bits, read by the mini-VDD.** The processor sets a page
   table entry's D bit on a write. The VxD reads the buffer's PTEs
   (VMM `_CopyPageTable`) and, after copying, clears them. Clearing
   needs a page table write and a TLB flush the VMM may not offer as a
   service; that is the first thing to find.
2. **Write protection.** Mark the buffer's pages read-only after a
   copy, and take the first write's fault in the VxD
   (`Hook_Invalid_Page_Fault` or equivalent) to mark the page and make
   it writable again. Exact, but a fault on every first write.
3. **Compare, not copy.** Hash or compare the range a draw reads
   against the last copy. Cheaper than a copy to write-combined
   memory, but still per-vertex CPU work: a fallback only.

The mechanics stay in the mini-VDD and the decision in host-tested C
(`mtrr.c`'s pattern): the VxD reads or flips bits and interprets
nothing; which pages to upload is pure arithmetic.

### C. Map the application's pages for the GPU (rejected for now)

Point the GPU's page tables at the system-memory pages themselves: no
copy at all. Rejected because nothing tells the driver when the
application writes a page the GPU has yet to read: a DrawPrimitives2
call returns, and the runtime and application may write the buffer at
once. It would need a wait for the GPU on every call, which costs more
than the copies.

## Steps

1. **Measure, then choose** (decision 2). In one t630 session:
   route A lead 1 (run D's failing call); route B candidate 1 (can the
   VxD read and clear a test page's D bit, and does the CPU set it again
   on the next write); the vendor-driver capture if a machine is
   offered. Record each in `docs/decisions/`, the dead ends included.
2. **The resident buffer pool**, route-neutral, pure and host-tested:
   a buffer per CreateSurfaceEx handle and process, its GPU address in
   the heap, its size, a version; least-recently-drawn eviction when the
   heap is short; a fence per upload so a region the GPU may still read
   is not overwritten (a rename instead, as DISCARD's).
   *Done 2026-12-22* as `src/display32/d3d/d3d_vbpool.c`
   (`tests/host/test_d3d_vbpool.c`), not yet built into the HAL: blocks
   in a span the driver owns, first fit, retired blocks freed when the
   engine's stamp passes; DISCARD on a busy buffer renames, NOOVERWRITE
   writes in place, any other lock waits. No eviction: under route A the
   block is the buffer's only copy, so a create the span cannot hold is
   refused and that buffer is placed as before.
3. **The draw by address.** Each stream's V# names the resident copy:
   base plus the stream offset, the application's stride, records the
   buffer's size. Indices from the resident index buffer, the base
   vertex as the V# base (or `VGT_INDX_OFFSET`). This removes the arena
   copy, the index range and rebase, and compaction for resident draws.
   An index past the buffer reads zeros through the V#'s bound, where
   Direct3D leaves the result undefined (decision 3). Points (indices
   rewritten as vertex x 8 + corner) and DrawPrimitiveUP's per-call
   buffer keep the copy path.
4. **Writes found** by the chosen route: Lock/Unlock (A) or dirty pages
   (B); DISCARD a rename, NOOVERWRITE an append.

   *Route A design for steps 3 and 4, which land together* (a claim
   without the draw by address cost 3DMark03 a factor of ten on the
   measurement branch):
   - **The span.** The top 32 MiB of the 128 MiB BAR0 mapping
     (`carrizo_hw16.c`), taken from DirectDraw's heap, which ends there
     instead: already mapped for the CPU (write-combined, as the heap
     is) and addressed by the GPU as the frame buffer's MC base plus
     the offset. Nothing changes in the mini-VDD. The 128-240 MiB of
     BAR0 that is not mapped stays unused.
   - **Create.** `CreateExecuteBuffer` places a video-memory buffer
     from the pool and answers HANDLED with `fpVidMem` set; a buffer
     the pool refuses goes to DirectDraw's heap by
     `PLEASEALLOC_BLOCKSIZE`, as on the measurement branch, and is drawn
     by the copy path. Destroy and process end go to the pool.
   - **Lock.** `LockExecuteBuffer` asks the pool; READY answers HANDLED
     with `lpSurfData` at the block (a rename's new one), WAIT waits on
     the CP's fence for that stamp and asks again. The CreateSurfaceEx
     entry's memory follows the rename.
   - **Stamps.** The CP's fence sequence (`vi_cp.c`): a draw that reads
     a resident buffer marks it with the sequence its batch will be
     fenced under, and an open batch is closed before a WAIT.
   - **The claim** (`EXECUTEBUFFER`, the callbacks, the DevCaps bits)
     only where the engine has the draw by address; every other family
     keeps system-memory buffers.
   - **Measure** on the t630: V9XD9 158 and `/hwvs`, the frame grabs,
     V9XPROF on 3DMark03 (the four copy functions should leave the
     profile for resident draws). Cezanne (GFX9) shares the path and is
     unmeasured until its owner runs it.
5. **The flip wait.** Independent of the rest (12.0 %): poll one
   register, or cache the scanout check, instead of two MMIO reads a
   pass. Can go first.
   *Measured 2026-12-22, boot 69 (V9XSNA7.INI after 3DMark03):* of
   11,332 flips, 11,301 had a Blt wait on the pending flip
   (`BltFlipWaited`, `v9x_blt_flip_guard`): the frame's clear into the
   buffer being taken off the screen. No draw waited
   (`DrawsFlipWaited` 0). That wait lasts until the GPU has finished the
   last frame (the queued flip's fence) and the controller has taken the
   address at the vertical blank, so it is time the display takes, not
   time the polls take: fewer reads a poll would not end it sooner.
   What would is not waiting on the CPU: the flip's address written by
   the CP after the frame's end-of-pipe fence, and the clear (and any
   draw into the retiring buffer) put behind a GPU-side wait for the
   flip, so the CPU builds the next frame meanwhile. That needs the CP
   to write and poll display controller registers (amdgpu's CP writes
   and polls GMC registers this way; DCE ones are not measured), and
   the clear to run on the CP, or SDMA to poll the same register.
6. **Measure.** V9XPROF on 3DMark03 (the HAL's share and the per-draw
   functions), V9XD9 `/gputime` per-draw cost against index count,
   frame grabs against the software-processing control, V9XD9 158 rows
   and `/hwvs`. Scores recorded, not compared.

## Decisions owed

1. **A vendor-driver machine for the capture** (route A lead 3): which
   card and Windows 9x driver, if any is to be set up.
2. **The route**, after step 1's measurements.
3. **Out-of-range indices**: zeros from the V# bound (cheap) or a CPU
   check per draw (the cost this plan removes). Direct3D leaves it
   undefined.

## Risks

- V9XHAL's statics are shared by every process (memory
  `v9xhal-statics-are-global`): the pool must key by process, as the VP
  state does.
- The heap is shared with textures; eviction must not stall a frame
  that needs both.
- Route B's page-table work runs at ring 0 on every guest; a mistake
  there takes the machine down, not the application. Step 1 measures it
  on the t630 alone, with the `reset` verb in reach.
- GFX9 (Cezanne) has not been measured under the GPU vertex path at all.
