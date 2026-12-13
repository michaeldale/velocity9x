# HD 4600: DB3D and DB3D8 sometimes vanish during Direct3D teardown, after their last test passed

Date: 2026-12-13

Machine: the i5-4570 (HD 4600, `8086:0412`), boots 488 to 492, desktop
1024x768x16, `[Velocity9x] VSync=0`. dispbench 381b802 (its own
`run-checks.ps1` passes: 123 reports recheck clean), driven by its
`run-bench.ps1`. The intel-gma set the 1.7.0 checks left (b5fb33fb), with
the HAL swapped between the two builds of
[2026-12-13-haswell-hal-ox.md](../decisions/2026-12-13-haswell-hal-ox.md).

## What happens

DB3D (DirectX 7) or DB3D8 (DirectX 9) runs every test, the last one
(`Test.Cube.Inside.None`) writes `Verified=yes` with every probe passing,
and then the process is gone without the `[Result]` section and its
`Complete=yes`. run-bench records it as `died`, at 46.3-46.5 s against
43.8-44.2 s for a clean DB3D8 run.

DB3D writes `[Result]` only after `gfx->teardown()` and `DestroyWindow`
(`tools/db3d/db3d_win32.c`, the end of `WinMain`), so the process ends in
that teardown: releasing the Direct3D device and DirectDraw, restoring the
display mode. No Windows fault dialog was left on screen and the HAL wrote
no fault record (`C:\V9XDIAG` has none newer than the runs).

## Runs

| Runs | HAL | Tool, depth | Died |
|---|---|---|---|
| the -ox record's baseline pair | baseline | DB3D 16, DB3D8 16, DB3D 32, DB3D8 32 | DB3D 16 at teardown; DB3D8 16 mid-run, in `Test.Clear.Target`; DB3D8 32 at teardown |
| the -ox record's variant pair | -ox | the same four | DB3D8 16 at teardown |
| one rerun | baseline | DB3D8 16 | none |
| four repeats | baseline | DB3D8 16 | the fourth, at teardown |
| five repeats, the NETGEAR window closed before each | baseline | DB3D8 16 | the first, at teardown |

At teardown: 5 of the 17 tool runs that reached the end, on both HALs, at
both depths, through both interfaces. One death was mid-run instead
(`Test.Clear.Target`), seen once.

[2026-11-21-haswell-lock-does-not-wait-for-pending-flip.md](2026-11-21-haswell-lock-does-not-wait-for-pending-flip.md)
saw the same once: a DB3D process that died "after both tests had
written their results, before its end marker", with a clean repeat. On
2026-10-24 a full DB3D and DB3D8 run on this machine completed.

## Hypotheses

- **The NETGEAR utility taking focus: dead as the cause.** Its Smart
  Wizard window was in front of the desktop in the hang screenshot of one
  death, and it made 3DMark 2000 abort its benchmark earlier the same day.
  But a death also came with the window closed before the run and absent
  from the screenshot after it.
- **The `-ox` build: not the cause.** Deaths on both HALs.
- Not tested: whether it is our HAL's teardown (`DestroyContext`,
  `DestroySurface`, the flip chain's release, the mode restore) or the
  DirectX runtime; whether 16-bit DDHAL or the 16-bit driver's mode set
  is where it ends.

## Next

- Run DB3D8 under the agent's `wait-fault -Name DB3D8.EXE` to see whether
  a fault dialog is raised and dismissed, and under V9XPROF's process
  watch for the exit path.
- Trace the HAL's teardown calls (`v9x_trace_push` around DestroyContext,
  DestroySurface and the mode restore) on a run that dies, and compare
  with one that does not.
- Run the same loop on the netbook (GMA 950) to see whether it is
  Haswell's.

Evidence: run-bench reports in the session's scratchpad, not kept: the
hang screenshots show the machine's wireless network name and are not
committed.

## 2026-12-13, later: the netbook too

The GMA 950 netbook (Atom N280), during the
[netbook -ox record](../decisions/2026-12-13-netbook-hal-ox.md): DB3D8 at
16 bpp on the `-ox` variant HAL died the same way, after
`Test.Cube.Inside.None` wrote `Verified=yes`, at 63.7 s against 61.5 s for
the baseline's clean run. DB3D completed on both HALs. So the death is
not Haswell's alone; the title's "HD 4600" is where it was first seen.
