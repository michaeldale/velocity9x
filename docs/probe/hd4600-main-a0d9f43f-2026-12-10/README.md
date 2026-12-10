# HD 4600 on main, before DDI 9 on Haswell (2026-12-10)

The i5-4570 (W9QI5A83, HD 4600 8086:0412, 1024 × 768 × 16), boot 446 to
447. The Oland R7 250 came out on 2026-12-10, so the HD 4600 is the
display again. It arrived on the released 1.5.0 intel-gma set (boot 445:
the installed V9XDISP.DRV and V9XHAL.DLL hash-match the 1.5.0 zip).

Main's code had not run on Haswell since boot 298 (2026-11-23). The shared
core gained the DDI 9 handshake, the shader core, the PS 2.0-3.0 caps
slices and DrawPrimitives2 for every program since then. This run checks
Haswell for regressions from those before step 6 of
[`../../plans/directx9c-shader-model-3.md`](../../plans/directx9c-shader-model-3.md)
starts, and records V9XD9 as the starting point.

## How

- `run-checks.ps1` green at a0d9f43f, clean tree.
- `run-release-checks.ps1 -Machine hd4600` installed the whole intel-gma
  set, 8 of 8 files hash-matched (`release-checks.md`, `hd4600.log`).
  - A first attempt with `-ThreeDMark` stopped before any probe: the
    machine list's start click (369,324) is 3DMark 2000's welcome button
    at 800 × 600, and the desktop is now 1024 × 768. It is (481,408) in
    the list now. 3DMark was then dropped from this run (Michael).
- V9XD9, built at a0d9f43f, run by hand afterwards.

## Results

- **Release probes:** every run exit 0.
  - V9XD32 default, ddi7, ddi6 and ddi5: PASS.
  - V9XGLP, V9XGLIDP, V9XFBCMP and V9XWPRS: PASS. V9XR3DP COMPLETE.
  - V9XWPRS presents: 0.09 / 0.08 ms.
- **V9XSNA:** "NOT-RUN (no report)" in the generated table, as on the
  Oland on 2026-12-07. The snapshot it read (`cards-V9XSNA.INI`) is from
  boot 446, the first attempt's boot, not 447; it shows driver and HAL
  both `1.6.0 a0d9f43f`, `BuildsAgree=1`, `Ok=1`. The same files were
  installed again for 447.
- **V9XD9:** `Result=PASS` with `PixelShaderVersion` 1.1 and
  `VertexShaderVersion` 0.
  - Haswell's engine does not answer DDI 9 (only the GCN and Gen3 engines
    set `ddi9`), so the DX9 runtime builds its device from the DDI 8
    caps.
  - Draw, Line9, Mip9 and Npot9 pass. Point9 is
    `PASS-PARTLY-NOT-CLAIMED`: the sized-point, PSIZE, clamp and sprite
    rows and `Clip9TlZFf` draw wrong, and none of them is claimed here.
  - Every PS, 5f and SM3 row is `SKIP-NOT-CLAIMED`. Alpha9 and PoolZ9
    get `D3DERR_NOTAVAILABLE` (8876086Ah) at CreateDevice and skip.
- **Display size:** `Display=1920x1080 source=edid outcome=listed`. The
  desktop stays 1024 × 768: this is not a fresh install, so the
  first-logon switch does not apply.

## Not covered

- 3DMark 2000 and 2001 SE: not run.
- V9XD7.LOG holds every boot's lines since the Oland round, so per-run
  GetDriverInfo2 counts are not read from it here.
