# Hardware vertex processing on the R3E, and a driver that gave up too soon

Date: 2026-12-26

Status: **measured on one chip**, `1002:9854` in M-JJN1ZZ (AMD GX-412HC,
remote help), boots 75-79, the working tree on `56693e39` (builds named
dirty). `1002:9850` (GitHub issue 86) shares the code and has not run it.
Evidence: [`../probe/m-jjn1zz-mullins-hwvp-2026-12-26/`](../probe/m-jjn1zz-mullins-hwvp-2026-12-26/).
Step 4 of [the plan](../plans/ati-mullins-dx9.md), after
[steps 1 to 3](2026-12-26-mullins-directx9.md).

## What was built

The R7 250's fetch and vertex shaders in the same GCN 1 and 2 words, sent
in the Carrizo's packets; vertex buffers read in place from a 64 MiB span
above the heap, so the mapping asked for is 192 MiB instead of 128.

## The driver gave up on a working engine

V9XD9 `/hwvs` draws a 128x128 target 256 layers deep with a long pixel
shader, then samples it, 64 times a frame. On the R3E:

| Boot | Build | `/hwvs` |
|---|---|---|
| 75 | vertex step | the PC stopped inside a mode set (`V9XTRAIL.TXT`: `enable-start` with no `enable-ok`) |
| 76 | the same | 62 of 68, then 0 of 68, 0 of 68 |
| 77 | with the cache bits below | the engine given up; the PC stopped or restarted |
| 79 | with the wait below | 68 of 68, ten runs of ten |

The R7 250 and the Carrizo passed every run of the same source.

Both fault records were written by the wait for the CP's last fence. It
allowed 200000h reads for everything queued, and halted the CP when they
ran out. The fence was then 2 batches short of the last (345Bh of 345Dh)
and 7 short (7Ch of 83h), with the pixel pipeline busy. This chip has two
compute units, and that queue outlasts the budget.

**Fix:** the budget is for reads that see no movement. Any change of the
fence, or of the ring's read pointer in the wait for room, starts it again
(`src/common/stallwait.c`, `tests/host/test_stallwait.c`). Every GCN chip
takes it, and the Cezanne's ring wait. The GMA 950 had the same defect,
fixed on 2026-12-23. The budget itself is unchanged, so one batch longer
than it would still be given up.

The records do not show the fence moving; that the engine was working is
inferred from the same draws finishing when they are waited for.

### Hypotheses the evidence killed

- **A shader cache sync between two draws of a group.** The first record's
  stuck batch had one. The second record's is laid out as every batch
  before it that finished.
- **The cache bits below.** Boot 77 had them and failed the same way.
- **A hang of the vertex and pixel stages on two compute units.** The same
  state finishes on boot 79.

## Cache bits GFX7 does not have

The fence and the shader cache sync set `TC_WB_ACTION_ENA`, which GFX8
added. Linux's `gfx_v7_0_emit_mem_sync` and Mesa's `ac_barrier.c` leave it
out for GFX7. The R3E now gets fence event 00030514h and sync 28C00000h.
The old bits are in released versions; no fault was traced to them.

## Results on the final build

| Test | R3E | R7 250 (4570) | Carrizo (t630) |
|---|---|---|---|
| V9XD9 | 158 PASS, 0 FAIL | 158, 0 | 158, 0 |
| V9XD9 `/hwvs` | 68, 0 (ten runs) | 68, 0 | 68, 0 |
| V9XD9 `/lost` | 4, 0 | 4, 0 | 4, 0 |
| Release probes | 7 of 7, on boot 75's build | 7 of 7 | 7 of 7 |
| 3DMark 2001 SE | completes, 1781 | completes, 5588 | completes, 2120 |
| 3DMark03 | completes, 1393 | not run on this build | not run on this build |

Scores are recorded, not compared. The R3E's runs also wrote ten frames to
disk each. No clear or batch was refused and no wait ran out in either
3DMark there. The final build differs from the committed source in two
comments.

Frames seen and right: Dragothic, Lobby, Nature, the bump-mapping and
ocean shader scenes of 3DMark 2001 SE; Game Tests 1 to 4 of 3DMark03.

## Not known

- Whether the PC's stops on boots 75 and 77 were a mode set over the halted
  engine. The trail fits it for boot 75; nothing recorded the second. The
  owner wrote that the PC "locked up again" and was restarted by hand.
- Whether every restart was a fault. The owner also wrote that they may have
  restarted it once during 3DMark03, whose CPU tests show a black screen for
  a long time while loading. Which boot is not known; it was not boot 79,
  which ran through.
- Whether the owner's earlier stops, or issue 86's, are this.
- Whether the 9850 behaves the same.
- The Cezanne has not run the new wait.
