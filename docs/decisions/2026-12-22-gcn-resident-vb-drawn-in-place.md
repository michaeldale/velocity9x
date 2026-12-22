# Resident vertex and index buffers: drawn in place on the Carrizo

Date: 2026-12-22

Status: **measured on one machine.** The t630 (W9QI1ED7, GX-420GI,
Radeon R7E 1002:9874), boots 67-69, working tree on main `e8195920` and
then `67cdeb6c` (the gate's package each time, the build named dirty).
Evidence: [`../probe/gcn-resident-vb-2026-12-22/`](../probe/gcn-resident-vb-2026-12-22/).
Steps 2-4 of [the resident-buffer plan](../plans/ati-gcn-resident-vertex-buffers.md);
follows [route A's measurement](2026-12-22-gcn-resident-vb-route-a-works.md).

## What was built

- **The span.** The Carrizo row maps 192 MiB of BAR0 (was 128); the
  16-bit measure takes the top 64 MiB off the heap, which stays 128 MiB.
  The HAL finds the span where the heap ends, and only when the two add
  to the full mapping, so a halved mapping has neither. Boot 69:
  `DpmiMap=0c000000:ok`, `vram=134217728`.
- **The callbacks** (`d3d_vbres.c`). `CreateExecuteBuffer` places each
  video-memory buffer from the pool (`d3d_vbpool.c`), DirectDraw told the
  memory is the driver's (`lpVidMemHeap` null) and the pool id kept in
  `dwReserved1`; a buffer the pool cannot hold goes to the heap and the
  copy path. `LockExecuteBuffer` goes through the pool: DISCARD on a busy
  buffer moves it, NOOVERWRITE and READONLY are in place, anything else
  waits on the CP's fence. BUFFERBLT writes as a plain lock.
- **The claim** (`EXECUTEBUFFER`, the callbacks' flags, the DX9 DevCaps
  bits) only where the engine has buffer ops: the Carrizo. The Cezanne
  shares the draw code and has not run it, so it claims nothing.
- **The draws.** A vertex-shader draw whose streams and indices are all
  placed is drawn from them: each V# at the block plus the stream offset
  and first or base vertex, its records what the buffer holds from
  there, the indices at their block, 16- or 32-bit (`INDEX_TYPE 1`, new
  in `vi_3d.c`), not rebased. The in-place fetch path (pre-transformed
  vertices) does the same, found by where the draw's pointers fall in the
  context's buffers. Point lists keep CPU-made corner indices over
  vertices read in place. A negative base vertex, a stride of 0 or not a
  multiple of 4, and DrawPrimitiveUP streams take the copy path.
- **Stamps.** A draw's buffers are marked with `v9x_vi_cp_fence_next`
  asked after the submission: the group's own fence if it is open, one
  past it if it was closed. Asked before, the draw's own arena space can
  close earlier groups and the stamp would pass before the draw ran. A
  wait on a stamp no fence has been given waits for the last one given.
  A CPU write raises the next batch's cache sync; write-combining and
  HDP are flushed at every kick already.

## Runs

| Boot | Build | V9XD9 full, /hwvs | 3DMark03 | Resident | Not resident | Pool |
|---|---|---|---|---|---|---|
| 67 | VS draws only, 32 MiB span | 158/0, 15/15 | 1645, frames as the control | 871,552 VS draws | 30,428 points, 2,941 indices, 151 streams; 67,876 fetch draws copied | 1,055 placed, 552 refused (space) |
| 68 | + fetch path, points | 158/0, 15/15 | 1698, frames as the control | 977,841 VS, 204,731 of 211,133 fetch | 1,157 points, 3,002 indices, 158 streams | 1,055 placed, 548 refused (space), 4,506 moves |
| 69 | + 64 MiB span above the heap | 158/0, 15/15 | 2691, frames as the control | 1,210,691 VS, 204,599 of 210,999 fetch | 1,160 points (scaled, or past one piece) | 1,659 placed, 0 refused, 4,496 moves, 0 waits |

Scores are recorded, not compared. Main `8e5e2647` scored 473 on boot
64 and the route A measurement branch 44 on boot 66, with the CPU
reading every buffer from write-combined memory.

The frames (`grabs-boot6x.png`, V9XTRACE every 50 flips) show the
loading screens, the transition and game test 1 with its HUD on each
boot, as the software-processing control did (the frame-check record).
They are the first ten grabs of the run only.

## Where the time goes now (boot 69)

`profile-boot69.txt`, exact functions, share of all samples:

- `v9x_eg_scanout_live` 16.3 %, `v9x_eg_flip_pending` 2.9 %: the flip
  wait, plan step 5.
- `v9x_d3d_ps_word` 10.0 %: pixel shader words built per draw.
- KERNEL32 29B30 9.0 %: the wait it was before.
- `v9x_d3d_vi_arena_bytes` 8.4 % (48.6 % on boot 67, 12.0 % on 68): the
  draws still copied, of which the counters name 6,400 fetch draws and
  1,160 point lists; what else copies was not separated.
- `v9x_vp_index_span` and `_rebase` 2.0 % together (9.2 % on 68).

## Not settled

- DX7 applications on the Carrizo now get video-memory vertex buffers
  too (EXECUTEBUFFER is all DirectDraw asks for, boot 65), and the DX7
  paths read them on the CPU from write-combined memory. V9XD32 passes;
  no DX7 game or benchmark has been timed with it.
- A buffer the pool refuses sits in DirectDraw's heap and is read by
  the CPU. None was refused on boot 69.
- Out-of-range indices read zeros through the V#'s bound (decision 3 of
  the plan, taken by default here).
- The Cezanne (GFX9) is not claimed until its owner runs it.
