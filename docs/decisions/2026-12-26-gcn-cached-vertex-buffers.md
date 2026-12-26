# A vertex buffer the CPU has to read lives in cached memory on GCN

Follows the [issue](../issues/2026-12-26-gcn-cpu-reads-placed-vertex-buffers.md):
since `fc5de1e3` every vertex and index buffer the runtime asks for lies in
write-combined video memory. The GPU reads it there, but some draws are the
CPU's to read, and each dword then costs a trip to memory.

## The change

- A buffer a draw has read with the CPU gets cached memory from the process's
  heap at its next DISCARD lock. That lock throws the contents away and hands
  the writer a new address; after any other the runtime may go on writing
  through the old one.
- A buffer a vertex shader draw reads stays in video memory, or goes back
  there at its next DISCARD lock.
- Buffers of a DirectX 7 or older object are in cached memory from the start.
  None of their draws are read in place.
- A buffer in cached memory is copied for the GPU, as a system-memory buffer
  is. It keeps its block of video memory.
- An indexed draw with a negative base vertex may now be read in place. No
  test draws one from a placed buffer, and it was not found to be the reason
  for the 4,708 draws the issue names.
- `V9XD7.LOG` counts why a pixel shader draw was not read in place
  (`vb-fwhy`) and the moves (`vb-cached`).

The policy is `v9x_vbpool_move`, host-tested. All GCN chips share the code;
the Cezanne has not run it.

A buffer written once and never locked with DISCARD again stays where it is,
so a DirectX 9 program that draws such a buffer through a CPU path still
reads it slowly.

## Measured

A new V9XD9 `/hwvs` row, `HwvsVbTl`: 2,048 pre-transformed triangles, filled
and drawn 20 times with a DISCARD lock each, the target checked at five
places.

| Machine | `c2f1ba14` | This change |
|---|---:|---:|
| R3E (Mullins, GCN 2), M-JJN1ZZ | 501 ms | 65 ms |
| R7 250 (Oland, GCN 1), 4570 | 542 ms | 57 ms |
| R7E (Carrizo, GCN 3), t630 | 309 ms | 53 ms |

The same under a ps_1_1 (`HwvsVbTlPs`) was already read in place and stays
under 40 ms. `HwvsVbTlFf` draws the same buffer by GPU vertex work
afterwards, which sends it back to video memory. On all three, V9XD9 158
PASS, `/hwvs` 72 PASS, `/lost` 4 PASS, 0 FAIL. V9XD32 (DirectX 7) passes on
the R7 250 with nine buffers made in cached memory.

3DMark03 on the t630, 1024 x 768, one run each:

| Test | `c2f1ba14` | This change |
|---|---:|---:|
| CPU Test 1 | 0.2 fps | 6.8 fps |
| CPU Test 2 | 1.8 fps | 2.4 fps |

The issue had only inferred that the read was the slow part. This confirms it.

The score does not count the CPU tests. On the R3E it is 1494 before and
after. On the t630 it is 2814 with ten frames grabbed, against 2821 for the
run before this change that also grabbed frames. The before run in the table
grabbed none and scored 2960, so its game tests do not compare. Nothing wrong
was seen in the ten frames, none of which shows a CPU test running.

The R3E's profile: `v9x_d3d_ps_word`, 89 % of the samples in CPU Test 1
before, is 7 % at 460-480 s.

The full local gate (`run-checks.ps1`) passed.

## What it costs

The runtime uses one buffer for draws the GPU could read in place and draws
the CPU reads. Once it is in cached memory, all of them are copied. In the
R3E's run 441,042 of the attempts to read a pixel shader draw in place found
its vertices not in video memory; before, 4,708 draws were not read in place.
The copy (`v9x_d3d_vi_arena_bytes`) is 41 % of the samples at 580-600 s, in
CPU Test 2 by its place in the run. The test is faster all the same.

Copying a buffer into its block once per lock, instead of once per draw,
would remove most of that where a program draws the same vertices more than
once. Not built.

Evidence: `docs/probe/gcn-cached-vertex-buffers-2026-12-26/`.
