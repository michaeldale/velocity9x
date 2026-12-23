# GMA 900 (GitHub issue 83): Windows refused the texture pool's 32 MiB, and the driver ran with none

Filed 2026-12-24.

Status: fixed in source; the retry ran on the GMA 950 netbook with the
refusal forced. Not run on the reporter's laptop. Test build posted.

## Report

GitHub issue 83: Dell Latitude D410, 915GM (`8086:2592`), 8 MiB stolen, on
released 1.11.0. 3DMark 2000 at 800x600x32 stops at its bump mapping test,
where `ValidateDevice` answers `DDERR_OUTOFVIDEOMEMORY`. Its `INTELGTT.TXT`
from a cold start:

```
[IntelPool]
PhysPages=0003FD5E
StateBefore=0
PlanOffset=00800000
PlanBytes=02000000
Result=refused-alloc
Reason=00000006
```

## Cause

Reason 6 is the mini-VDD's `_PageAllocate` of 8,192 fixed pages returning
nothing (`V9xMini_I9xx_Pool_Alloc`, `loader.asm`). The driver asked once, for
32 MiB, and went without a pool when refused. All textures then had to fit
in what the screen leaves of 8 MiB.

It is not the
[warm restart fault](2026-12-22-gma900-pool-refused-after-warm-restart.md)
(reason 5), which 1.11.0 fixed.

Why Windows has not 32 MiB of fixed pages to give there is not known. Windows
sees about 1 GiB on it, and the netbook maps the whole pool with the same.

## Fix

On reason 6 the driver halves the request and asks again: 32, 16, 8, then
4 MiB (`v9x_i9xx_pool_halve`, host-tested). Other refusals still end it, as a
smaller size would not answer them. `PlanBytes` in `INTELGTT.TXT` is now the
size reached.

A mode change plans the pool again and finds it already mapped. It would have
published 32 MiB over a smaller pool, so `POOL_INFO` now returns the pages
mapped and the plan is cut to them (`v9x_i9xx_pool_keep`, host-tested).

The code is shared by every Intel chip with a pool.

A pool under 32 MiB has no vertex arena (`i9xx_vbuf.h`), so its draws go
through the batch, as before 1.11.0.

## Measured on the netbook (945GSE, 2026-12-24)

- Trial build, the mini-VDD made to answer reason 6 above 8 MiB: boot 510.
  After the probes' mode changes, `PlanBytes=00800000 Result=kept`. All 7
  probe runs exit 0 with no FAIL row
  ([pool log](../probe/issue-83-gma900-pool-2026-12-24/netbook-trial-INTELGTT.TXT)).
- The real build: boot 511. `PlanBytes=02000000 Result=kept`, all 7 probe runs
  exit 0 with no FAIL row
  ([pool log](../probe/issue-83-gma900-pool-2026-12-24/netbook-final-INTELGTT.TXT)).

## Not covered

- The D410. Which size Windows grants there, if any, and whether 3DMark
  2000's bump mapping test then runs.
- Memory pressure from the pool: a grant that leaves Windows short of fixed
  pages was not looked for.

## Test build posted (2026-12-24)

`velocity9x-1.12.0-test-4761fe3c-intel-gma.zip` (SHA-256
`e37056a0...b481e581`), on the issue
([comment](https://github.com/michaeldale/velocity9x/issues/83#issuecomment-8013195245)). The same
files run on the netbook (boot 512), all 7 probe runs exit 0. The reporter's
answer is owed.
