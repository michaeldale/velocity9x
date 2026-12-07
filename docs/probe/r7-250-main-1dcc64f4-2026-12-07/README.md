# R7 250 on main after the Gen3 3DMark03 work (2026-12-07)

The i5-4570 (W9QI5A83, Radeon R7 250 Oland XT 1002:6610, 1024 × 768 × 32),
boot 415 to 416.

Main gained a lot of shared core work on 2026-12-07:

- the DDI 8/9 format list (A8R8G8B8 for an engine with alpha_targets);
- the Direct3D clear's alpha byte;
- depth validation resolved over stolen memory and the pool;
- the fill path's Z-in-pool bound.

This run checks the Oland for regressions from those, ahead of the next
release. Work on 3DMark03 is paused for that release (Michael).

## How

- `run-release-checks.ps1 -Machine oland` installed the whole ati set,
  8 of 8 files hash-matched (`release-checks.md`, `oland.log`).
  - The packages were built at 21:29 from the code committed at 21:30 as
    1dcc64f4. So the build id the files carry, 97fbca09-dirty, is that
    code: the commit added only records.
- Then V9XD9 was run by hand.

## Results

- **Release probes:** 7 of 7 runs exit 0.
  - V9XD32 at default and bpp16: PASS.
  - V9XGLP, V9XGLIDP, V9XFBCMP and V9XWPRS: PASS. V9XR3DP COMPLETE.
  - V9XWPRS presents: 2.41 / 0.49 ms.
- **V9XSNA:** "NOT-RUN (no report)" in the generated table.
  - The snapshot it read was from before the reset: HAL 4bcfb8e6, boot of
    15:09 guest time.
  - One transport error is in `oland.log.err` (not kept).
  - A snapshot taken by hand afterwards (`V9XTRACE-after-install.ini`)
    shows driver and HAL both 97fbca09-dirty, `BuildsAgree=1`, `Ok=1`.
- **V9XD9:** `Result=PASS`, PS 3.0.
  - Every row passes: Draw, Scissor, Ps20/14/13, Blend9, Depth, Bias9,
    Sampler9, Size9, Stencil9, Volume9, Point9, Line9, Mip9, Npot9,
    Contexts, Vs20Outputs and all eight Sm3 rows.
  - PoolZ9 passes with its depth in the card's own memory.
  - Alpha9 is `SKIP-NOT-CLAIMED`: the Oland does not set alpha_targets.

## Not covered

- 3DMark 2000 and 2001 SE: not run.
- The other release machines.
