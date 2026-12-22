# Resident vertex buffers: the runtime hands the driver its buffers (route A)

Date: 2026-12-22

Status: **measured on one machine.** The t630 (W9QI1ED7, GX-420GI,
Radeon R7E 1002:9874), boots 65-66, measurement branch
`gcn-resident-vb-route-a` (`7e6dcc5c`, `b23b6f08`; local, never merged),
cut from main `44bf3427`. Evidence:
[`../probe/gcn-resident-vb-route-a-2026-12-22/`](../probe/gcn-resident-vb-route-a-2026-12-22/).
Step 1 of [the resident-buffer plan](../plans/ati-gcn-resident-vertex-buffers.md).

## Why

The GPU vertex path copies every draw's vertices and indices out of the
runtime's system-memory buffers (12% of the main thread in arena copies,
9% compaction, 9% index reading; the
[profile record](2026-12-22-gcn-hwvp-frame-check-and-profile.md)). The
plan had two routes to buffers the GPU reads in place: A, the runtime
asks the driver to place its buffers in video memory; B, the driver
keeps GPU copies of the system-memory buffers and finds the application's
writes by PTE dirty bits or write protection. Phase 0 (branch
`gcn-hwvp-phase0`, runs A-E) had tried A and got no callback.

## What route A needed

The recipe is the one 2ksbox's Windows 9x pass-through driver uses
(`guest-tools/src/d3dptvid/w9x/`, its doc 19 section 45). Four parts, of
which Phase 0 had two, and one of those wrong:

1. **`DDSCAPS_EXECUTEBUFFER` in the HALINFO's `ddsCaps`.** Without it
   DirectDraw refuses a video-memory buffer before any driver call.
   Phase 0 run C had it.
2. **The execute-buffer callback table as a 16:16 pointer.** Run D gave
   DDRAW16 the table's flat address, as the 32-bit side stores it; the
   other callback tables reach DDRAW16 as far pointers stamped in
   `dd16.c`, and this one must too. The branch points it into the
   shared block (a DGROUP copy, as the other tables have, put intel-gma's
   16-bit `_TEXT` 3 bytes over its 57344-byte budget).
3. **The size from `dwWidth`.** Windows 9x gives a buffer's size in
   `dwWidth` with `DDSD_WIDTH`; NT gives it in `dwLinearSize`. Every
   request measured had `DDSD_WIDTH` (flags `00000005`, or `00200005`
   with what is taken to be `DDSD_FVF` on the vertex buffers).
   `CreateExecuteBuffer` sets the block (`DDHAL_PLEASEALLOC_BLOCKSIZE`,
   size by 1) and DirectDraw places it in the heap.
4. **`D3DDEVCAPS_HWVERTEXBUFFER | D3DDEVCAPS_HWINDEXBUFFER` in the DX9
   DevCaps** (the driver-only bits, `0x06000000`). Boot 65 had parts 1-3
   alone: the DX7 probe's 16 buffers came to the driver in video
   memory, V9XD9's DX9 buffers did not. Boot 66 added the bits, and
   they did.

## What the runtime did with it (boot 66)

From `V9XEXB.LOG` (create: caps, DDSD flags, size, count; lock: flags,
`fpVidMem`, local caps):

- Every request asked for `DDSCAPS_VIDEOMEMORY | EXECUTEBUFFER`
  (`00804000`), most also `WRITEONLY` (`00814000`), and DirectDraw
  placed each in the heap: `fpVidMem` 0x82xxxxxx-0x84xxxxxx, local caps
  gain `LOCALVIDMEM`.
- Each DX9 device creates three 64 KiB vertex buffers and one 4 KiB
  index buffer whatever the application does: taken to be the runtime's
  own buffers for `DrawPrimitiveUP` and `DrawIndexedPrimitiveUP`, which
  so become ordinary streams in video memory too. Not yet confirmed by
  a trace.
- The DX9 locks are `DDLOCK_DISCARDCONTENTS` (`0x2000`) with
  `NOSYSLOCK` and `WAIT`; no `NOOVERWRITE` (`0x1000`) was seen in
  V9XD9. The DX7 probe's are `00000C41`.
- Lock and unlock reach `V9xExeBufLock` / `V9xExeBufUnlock`.

V9XD9 stays 158 PASS / 0 FAIL full and 15 of 15 `/hwvs` with every
buffer in video memory: the existing path reads them through the
aperture with the CPU, as it read system memory. The release probes
pass on both boots (V9XSNA writes no report, as on main's boot 63).

## 3DMark03 (boot 66, 1920x1080x32)

It completed, every test run, 44 3DMarks (`score.png`); main's
`8e5e2647` scored 473 on boot 64. The ten V9XTRACE grabs are all
non-black; they were not looked at frame by frame. The first 400
execute-buffer calls of the process (`V9XEXB-3dmark03.LOG`) are
buffers of 12 bytes to 64 KiB, all `00814000`, locked with DISCARD
(`2841`) and, four times, `NOOVERWRITE` (`1841`).

The score is what this branch was expected to cost, not a result about
route A: the driver still copies each draw's vertices and indices on
the CPU, and they now come from write-combined video memory, which the
CPU reads uncached. The profile (`V9XPROF.TXT`, `profile-functions.txt`,
exact functions by `hal_syms.py`) says so: of all samples,
`v9x_d3d_vi_arena_bytes` 34.2%, `v9x_vp_index_span` 12.6%,
`v9x_d3d_vs9_compact` 12.6%, `v9x_vp_index_rebase` 10.9%, the four
functions that read the buffers, 70% between them (30% of the main
thread in main's boot 64 profile, reading system memory). Route A pays off only once the
GPU reads the buffers in place (plan steps 2-3); until then a
video-memory claim is a large slowdown, so it must not reach main ahead
of the draw by address.

## Route B

Not built. Its first question (can the mini-VDD read and clear a PTE's
D bit, and does the CPU set it again) needs new ring-0 page-table code
that runs on every guest, and route A answers the need without it.
Kept in the plan as the fallback should route A fail on an application.

## What this settles and what it does not

- Route A works on Windows 98 SE with DirectX 9.0c on this machine: the
  runtime asks the driver for video-memory vertex and index buffers,
  and the driver chooses where they go.
- The write tracking route B was for is not needed: the runtime locks
  a buffer to write it, so the driver sees every write window, and
  DISCARD says when the contents may be thrown away (the plan's step 2
  renames on DISCARD instead of waiting on the GPU).
- The claim has to be per engine: every reader of a buffer on the CPU
  (the software vertex path, DX7 T&L, the other families' DP2 paths)
  slows the same way. On this branch `EXECUTEBUFFER` and the callbacks
  go to every family, so DX7 applications on every card would get
  video-memory buffers; the DX9 DevCaps bits only where
  `draw_shader9_vs` exists.
- Not measured: a vendor driver's choices (decision 1 of the plan), how
  `NOOVERWRITE` locks interleave with draws, managed-pool buffers
  (the runtime fills those by `BUFFERBLT` per 2ksbox's notes), and
  whether these claims change anything on an engine without the GPU
  vertex path (the branch claims the DevCaps bits only where
  `draw_shader9_vs` exists, but `EXECUTEBUFFER` and the callbacks for
  every family).
