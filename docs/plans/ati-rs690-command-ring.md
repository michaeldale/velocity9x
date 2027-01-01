# Radeon X1200 (RS690): Direct3D through a command ring

Date: 2026-12-28. Status: **Phase 1 passed on the t5730's X1200 on 2026-12-28,
read 2026-12-30: the ring works from video memory and sending costs less than a
quarter. By Phase 2's rule, go on.** **Phase 3, the driver, runs on the same PC since
2026-12-31: small triangles cost about half the CPU time, and no picture check
changed. 3DMark 2001 SE goes from 543 to 687 there, by the owner's run of
2027-01-01. No game has been run on it.**

Asked for by the owner of the HP t5730 on
[GitHub 94](../issues/2026-12-28-github-94-t5730-x1200-no-engine.md). The
[X1200 plan](ati-rs690-x1200.md) deferred this ("CP: not needed for any
phase here").

## Why

Direct3D writes each vertex to a chip register, one dword at a time, with a
status read every 16 dwords (`v9x_d3d_rs690_write_run`). With a ring the
CPU writes to memory, which can be write-combined, and the chip's command
processor (CP) fetches from there while the CPU goes on.

What there is to win, from the t5730's 3DMark 2001 SE run at 543 points
(`V9XSNA5.INI` in the reporter's second zip):

| | |
|---|---|
| Triangles in | 58,595,554 |
| Culled by the core | 20,298,929 |
| Cycles in draws (`M64PolicyLast` x 256) | 1.26 x 10^11 |
| At 1 GHz, assumed | 126 s |
| The whole run | at most 487 s, loading included |

So at most about a third more speed over that run, if a ring made sending
free. It will not: the CPU still copies every vertex. The game tests alone
may gain more. Two costs a ring does not touch:

- the application's own CPU work;
- 150,117 texture locks in 2,371 flips, 63 a flip, in a 16 MiB heap.

Phase 1 measures the sending cost both ways before any driver work.

## What the sources settle

| | | Source |
|---|---|---|
| Microcode | `RS690_cp.bin`, 2,048 bytes, 256 pairs, high dword first, big-endian | `r100.c:1123`, `r100_cp_load_microcode` |
| Licence | MIT, "Copyright 2007-2009 Advanced Micro Devices, Inc." | linux-firmware `WHENCE`, read 2026-12-28 |
| Start | Load, `CP_RB_CNTL`, base, pointers to 0, `CP_CSQ_MODE`, `CP_CSQ_CNTL` = 4 << 28 | `r100_cp_init` |
| Stop | `CP_CSQ_MODE`, `CP_CSQ_CNTL`, `SCRATCH_UMSK` = 0 | `r100_cp_disable` |
| Draw | `3D_DRAW_IMMD_2`: `VAP_VF_CNTL`'s value, then the vertices | `radeon_exa_render.c:2420` |
| Fence | A scratch register written from the ring | `r100_ring_test` |
| Bus mastering | On this chip `BUS_CNTL` bit 14 disables it, not bit 6 | `rs400.c:155` |

**Not settled: can the CP fetch from video memory?** Linux puts this
generation's ring in system memory behind the GART. We have no GART here
and would rather not need one, so the ring goes in video memory, at the
address the 3D engine already draws to. If the ring test fails there, the
next step is the GART (`rs400_gart_enable`), which writes the memory
controller, a bigger risk.

**Settled by the run below: yes, it can.**

## Phase 1's run, 2026-12-28

`V9XRING.EXE` (`ab891f9c5`) on the t5730, run by its owner, "without any freezes
or issues" ([`V9XRING.TXT`](../probe/github-94-x1200-ring-2026-12-28/V9XRING.TXT)).

| 2,688 triangles, CPU cycles each at 999 MHz | Registers | Ring |
|---|---|---|
| Sent | 945 | 224 |
| Sent and drawn | 947 | 384 |

- The ring test passes on the first read, with the ring in video memory. No GART
  is needed.
- 49 of 50 surfaces are the same both ways, and so is the timed picture. The
  packets cross the ring's end without a fault.
- The CP stops, and a quad and a 2D fill then work by registers.
- The file ends `Result=FAIL` for one test, `TexBilinearOdd32`, which fails by
  registers too. Its texture starts on a 32-byte boundary, and this chip needs 64
  (fixed in the driver in 1.13.0). It is also the one surface that differs.

**What it may give.** Sending was at most 126 s of a run of at most 487 s. At
224 cycles for 945 that falls to about 30 s, so the run would be about a quarter
faster at best. That is arithmetic from two runs, not a measurement.

## Phases

1. **Test program.** `V9XRING.EXE` (below). Pass: every test that passes
   by registers passes through the ring, the wrap test passes, and the
   engine works by registers again after the CP stops.
2. **Decide on the numbers.** The program reports CPU cycles per triangle
   both ways, with the triangle count and shape the HAL sends. If the ring
   does not at least halve it, stop here and record why.
3. **HAL.** A ring behind `eng_rs690.c`, `rs690_ring.c` doing the packets,
   the 2D engine's fills and copies through it too. Mixing register writes
   with a running CP is what
   [T15](../issues/2026-11-05-rs690-t15-heap-words-zeroed-once.md) warns
   about. If the start or the ring test fails, the driver stays on
   registers, as now. Things the test program does not cover: the ring
   being shared between processes, mode changes, DOS boxes, and flips
   behind queued draws.
4. **The same for the X1300 and X600,** each with its own microcode
   (`R520_cp.bin`, `R300_cp.bin`), once measured on one of them.

## Phase 3's run, 2026-12-31

`893a6351c` on the t5730 (M-V916Z6, boot 14), over remote help. Files in
[`t5730-x1200-ring-driver-2026-12-31/`](../probe/t5730-x1200-ring-driver-2026-12-31/).

What was built (`engines/rs690_cp.c`):

- The ring is 256 KiB off the top of the DirectDraw heap, in the memory the CPU
  can reach. On this PC that is 16 MiB.
- The CP starts at a program's first 3D draw and stops when its Direct3D
  context ends, so a mode set or a DOS box after that finds it off.
- While it runs, 2D fills and copies go through the ring too.
- If the reserve, the start or the ring test fails, the driver writes registers
  as before. A later stall is written to `C:\V9XDIAG\V9XRSCP.TXT`.

`DB3D.EXE` (dispbench) through DirectX 6 at 640x480x16, before (the owner's
test build `4c50ac4ad`, by registers) and after.
CPU cycles, whole batch, so drawing is in it:

| | Before | Ring | |
|---|---|---|---|
| 1-pixel triangles, 512 a call | 2,438 | 1,268 | 1.92x |
| 16-pixel triangles, 1 a call | 3,006 | 1,835 | 1.64x |
| 16-pixel triangles, 4,096 a call | 2,437 | 1,302 | 1.87x |
| A texture change every triangle | 17,214 | 17,668 | 0.97x |
| A texture change every 8 | 4,709 | 3,682 | 1.28x |
| Clear, a pixel | 3.1 | 3.4 | 0.91x |

- The same 115 tests are not verified before and after; most ask for DirectX 7
  to 9 features this PC or this engine does not have.
- V9XD32 passes twice, the OpenGL, Glide, render-interface, windowed-present and
  frame-buffer probes pass. V9XD9 did not run: no DirectX 9 there.
- The full matrix at 1024x768x32 finishes. Since the restart 1,094,317 draws and
  21,984,038 triangles, all of them through the ring (`M64BlendDraws` equals
  `M64Draws`), no timeout, no reset, none refused, and no `V9XRSCP.TXT`.

**What this disputes.** The ring does nothing for a draw whose state changes:
that costs about 17,000 cycles either way. The time is not in sending the state.
A flush and a wait for the 3D engine follow every draw (`build_3d_finish`), and
they are the first suspect; not measured. Clears are 9% slower, cause not looked
for.

**3DMark 2001 SE, 2027-01-01.** The owner installed DirectX 8.1 and ran it on this
driver at the settings of the 543 run, 1024x768x16
([GitHub 94](https://github.com/michaeldale/velocity9x/issues/94), posted 04:10 UTC).
It finished with no freeze and, by their account, no artifacts or stripes: **687,
from 543**, 26.5% more.

| | Low detail | High detail |
|---|---|---|
| Car Chase, fps | 10.8 | 3.5 |
| Dragothic, fps | 10.3 | 3.2 |
| Lobby, fps | 17.9 | 8.2 |

| | |
|---|---|
| Fill rate, single and multi-texture | 165.3 and 163.5 MTexels/s |
| High polygon count, 1 and 8 lights | 0.8 and 0.6 MTriangles/s |
| Vertex shader | 5.8 fps |
| Point sprites | 0.3 MSprites/s |

- One run each. The 543 was scored on `9b78a497e`, so the two builds differ by more
  than the ring: the 64-byte texture starts of `4c50ac4ad` and what main had merged
  by then are in the 687 as well.
- The estimate above, about a quarter faster at best, was for the length of the
  whole run, not for the score, so this does not test it.
- No files came with it: the driver's counters after the run were not read.

**Not done.** No game. A full-screen DOS box,
a mode change while a 3D program runs, and two 3D programs at once were not tried.
M-GB8KRE, the other X1200, is offline, and whether its BIOS turns PCI bus
mastering on is not known; without it the ring test fails and the driver writes
registers. `Direct3D=hardware-rs690-pio` in V9XHW.INI keeps its old name.

## The test program

`V9XRING.EXE`, with `RS3D.VXD` beside it, writes `C:\V9XDIAG\V9XRING.TXT`.
It is `V9XRS3D.EXE`'s source built with `RS_RING_PROGRAM`:

1. The whole existing test suite by registers, then a timed burst of 2,688
   triangles by registers.
2. Bus mastering on, microcode in, CP started, ring test.
3. The suite again, every register write turned into packets by
   `rs690_ring.c`. Each surface is judged by the same models and compared
   with the first pass's.
4. The same burst through the ring, timed, and the two images compared.
5. A quad whose packets run over the ring's end.
6. CP stopped, bus mastering as it was, then a quad and a 2D fill by
   registers.

Rules:

- **The X1200 only**, and only when both CP queues are off at the start.
- A wait that runs out ends the run: the CP is stopped, the state is
  written out, nothing more is sent. The chip is **not** reset. Linux's own
  comment says resetting this CP can lock the computer.
- Each step is flushed to disk before it starts, so a hang names the step.
- Work area: 14 MiB to 16 MiB of video memory. The t5730's BIOS gives the
  CPU a 16 MiB window (`Rs690AperSize=01000000`), and the program used to
  draw just above 16 MiB and to want BAR0 on 64 MiB. It would have refused
  this PC. No DirectDraw program may be running.

## Checked so far, 2026-12-28

- Host test `test_rs690_ring.c`: the init, state, draw and finish lists
  survive the packets, decoded by a second reader.
- The whole program against a simulated chip (scratch code, not kept): a
  register file and a CP that decodes the ring. All 50 surfaces' register
  writes are the same both ways, the wrap crosses the end, no engine
  register is written beside a running CP, and a CP that never starts or
  stops after 30 sends is stopped and reported. The simulation draws no
  pixels and says nothing about the real CP.

## Testing without the chip here

We have no X1200. M-GB8KRE last came online 2026-11-14. The only one in
use is the t5730, on remote help as M-V916Z6 since 2026-12-31 (restart it with
`reset`: Windows' own restart hangs there). A failed CP can hang the PC, so ask first and say so. One run of
Phase 1 answers the open question either way.
