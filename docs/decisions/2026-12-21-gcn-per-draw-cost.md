# GCN per-draw cost on the t630: where 20-31 us went, and the first cut

Date: 2026-12-21. Machine: HP t630 (R7E Carrizo `1002:9874`, GX-420GI),
Windows 98 SE, DirectX 9.0c, boots 35-37. Follows
[the GPU-side record](2026-12-21-gcn-gpu-side-measured.md), which found a
draw costs the CPU 20 us (1-instruction pixel shader) to 31 us
(64-instruction), and that this, not the GPU, bounds the in-place path.
Evidence: [`docs/probe/gcn-per-draw-cost-2026-12-21/`](../probe/gcn-per-draw-cost-2026-12-21/).

## Method

V9XD9 `/gputime:2` runs its two small-draw tests 40,000 draws each
(one 8x8 quad a draw, a ps_2_0, in place) under V9XPROF. The samples
were resolved to functions, statics included, by three scripts kept with
the evidence:
- `hal_syms.py` places each object's `wdis` labels at its linked address,
  pinned by a public symbol the map gives. `report-profile.ps1`'s
  nearest-public attribution put most of this on the wrong object.
- `pe_near.py` names KERNEL32 addresses from its export table.
- `prof_tl.py` gives a timeline by class.

## Where it went (becf602b)

**KERNEL32 `IsBadWritePtr`, 16-20 %.** `v9x_d3d_handle_slot_ours`
probed the whole surface-handle table (16,384 entries, about half a
MiB), every page of it, on each handle lookup, and a draw makes several.
Only the mark and stamp need probing: the table is one allocation, so a
first page that is this process's and carries the slot's stamp is all of
it.

**Arena copies, 8-16 %.** Every draw copied the pixel shader's code, its
constant table and the fetch VS into the arena. This was 16 % of the
64-instruction draw and 8 % of the 1-instruction one.

**The rest, spread:**
- PM4 building (`pm4_put`, `cp_put`, `pm4_set`, `cp_remember`): about 20 %.
- Constant conversion (`ps20_constants`, `ints`, `bools`, `const_at`):
  about 12 %.
- `ps9_prepare` 7 %, `map_draw` 5 %, the rest under 3 % each.

A first, 2,000-draw profile pointed at VWIN32's Int 21h dispatch
(KERNEL32 `BFF712C5`, the return from `VxDCall 0x002A0010`). Its
timeline put those samples between the tests: the probe writing its
result lines, not the draws. The same run's 30 % in "eg_mc_seq" was
`vi_cp`'s fence read (`mov eax,[eax]` at `B04508AA`), the CPU spinning
in the timed waits.

## The cut (24c89f9f)

- The handle-table probe covers its mark and stamp only.
- Shader code and constant tables copied into the arena are kept for the
  draws after (`v9x_d3d_vi_arena_reuse`):
  - **Code** is known by its source and a code generation, which the 1.x
    and 2.0 caches and the fetch VS slots bump before they rebuild.
  - **A table** is rebuilt every draw, so a host copy of its words is
    compared.
  - **Only within one arena epoch.** `vi_cp` now counts each change of
    the quarter being written (`v9x_vi_cp_vertex_epoch`). A quarter is
    written again after the fence of the first batch submitted after it
    was left. A later batch reading an old copy there would outlive that
    fence, so a copy is never reused after its quarter is left. A copy
    whose own allocation moved the quarter is not kept.

A middle build (d48777e5) compared code word for word too; that compare
was 18 % of a draw, which is why code moved to the generation key.

`v9x_vi_cp_vertex_epoch` is a new external function in the HAL
(declared in `ddhal_internal.h` beside `v9x_vi_cp_vertex_space`).

## Measured

`/gputime`, two runs each; per draw is the submit time over 2,000 draws.

| Build | Small fill, per draw | Small ALU (64 instructions), per draw |
|---|---:|---:|
| becf602b (before, boot 35) | 20.2-20.4 us | 30.4-32.2 us |
| d48777e5 (word compare) | 16.4 us | 25.3-25.5 us |
| 24c89f9f (generation key) | **16.0 us** | **22.3-22.4 us** |

- Every pixel was right in every run.
- V9XD9 passed 158 rows on both new builds.
- The release probes passed on each install.
- The large-draw rows are unchanged (they are GPU-bound).
- Under V9XPROF the 40,000-draw loops ran 24-27 us a draw: the
  profiler's own cost.

After the cut, no single function is over 8.1 % of a draw. The profile
(`after-*-by-function.txt`) is now the state machinery:
- PM4 building: about 20 %.
- Constant conversion: about 15 %.
- The table compare: 7 %.
- `ps9_prepare`: 7 %.
- `map_draw`: 6 %.

## What it leaves

16-22 us a draw is still about ten times what a native driver spends
(recalled, not measured). The rest needs structural changes:
- Re-emit only the state that changed between draws, instead of every
  register each draw.
- Track constants dirty, instead of converting and comparing the whole
  table each draw.
- Keep shader programs resident (the plan's step 7).

## Not covered

- Only the t630. The Cezanne (GFX9) and the Oland (GFX6, whose 1.x path
  also takes the reuse) did not run this build.
- No 3DMark03 frame was checked by eye.

## 3DMark03 on this build (boot 37)

V9XD9 passed first. 3DMark03 ran at 1920x1080x32 with its default
settings, from the menu to its score window in 12 min. There was no
dialog, fault or restart (`3dmark03-score.png`).
- **Score: 399.** Recorded, not compared. It is the first run since
  indexed in-place draws were fixed; the earlier runs were of a driver
  missing those draws.
- The last `dx9-fetch` line counted 503,113 draws in place, 14,648
  declined and 134,453 left to the CPU for depth (`3dmark03-V9XD7.LOG`).
