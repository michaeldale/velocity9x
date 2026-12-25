# GCN: with software vertex processing the CPU reads vertices back from video memory

Status: open. Found by profile on the R3E; affects speed, not the picture.

## What was seen

3DMark03's CPU tests on the R3E (M-JJN1ZZ, boot 80), under V9XPROF:

| Window | Largest functions |
|---|---|
| 500-520 s | `v9x_d3d_ps_word` 89 %, `v9x_dp2_draw_number` 8 % |
| 660-680 s | `v9x_d3d_vi_arena_bytes` 43 %, `v9x_vp_index_span` 12 %, `v9x_vp_index_rebase` 11 % |

`v9x_d3d_ps_word` only loads one dword of a vertex. The morning's profile
put this down to "the software vertex path's conversion"; the conversion
functions themselves are under 1 %.

## Cause, as far as it is known

Since `fc5de1e3` the driver places every vertex and index buffer the runtime
asks for in write-combined video memory, which the CPU reads uncached. With
software vertex processing the runtime writes transformed vertices there.
Draws the GPU then reads in place are fast. The others are read back by the
CPU a dword at a time:

- draws converted corner by corner (`d3d_ps.c`), which have no in-place path;
- about 4,700 draws of the in-place path (`vb-fetch`: 302,230 drawn, 297,522
  resident) whose buffers were not used where they lay. The reason is not
  counted. A negative base vertex or indices outside the pool would do it;
  neither has been checked.

That the slow part is the read is inferred from the profile and from the
long point lists, where the same read cost up to 69 ms a draw
([record](../decisions/2026-12-26-gcn-long-point-lists-in-place.md)). It has
not been measured by putting the buffer in cached memory.

3DMark03's score does not count the CPU tests. Programs that use software
vertex processing on a GCN Radeon would see it.

## Ways to fix it

1. Give a buffer cached memory once a CPU path has read it, at its next
   DISCARD lock. It needs no knowledge of the program, and covers both
   cases.
2. Count why the 4,700 are not resident, and draw them in place.
3. Give the converted draws an in-place path.

Evidence: `docs/probe/gcn-long-point-lists-2026-12-26/3dmark03-after-cpu-test-*.txt`.
