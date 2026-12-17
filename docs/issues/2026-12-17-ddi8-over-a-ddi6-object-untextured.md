# Direct3D 8 and 9 programs draw without textures when DirectDraw was opened first

Filed and fixed 2026-12-17. Found by sdz on the HD 4000 (GitHub PR 70), where
Explorer's HTML desktop was the program that opened DirectDraw.
Evidence: [ddi8-over-ddi6-2026-12-17](../probe/ddi8-over-ddi6-2026-12-17/).

## The fault

The runtime keeps one driver object for the whole machine, and the driver fixes
its level when it is made. A program without Direct3D 8 got DDI 6, at which
`CreateSurfaceEx` is not offered. If it was still open when a Direct3D 8 or 9
program started, that program reused the object and the driver raised it to DDI
8. It then named each texture by a handle the driver had never been told about.

## Reproduced

`V9XDDHLD.EXE` (new, `scripts/build-ddraw-hold-probe.ps1`) opens DirectDraw, sets
no mode and waits. V9XD32 was run over it:

| Machine | Build | Not held | Held |
|---|---|---|---|
| Netbook, GMA 950 | `3933f0e8` | pass | stops in T19 at `Push`, `unknown-handle` logged |
| VMware guest | an earlier 1.9.0 build | pass | the same |
| Netbook | fixed | pass, also at `/ddi7` | pass at 32 and 16 bpp |
| VMware guest | fixed | pass | pass |

On the netbook the stop was V9XD32 crashing, with Windows' error box up. That is
the stop M-5TE0RH showed with main
([record](../decisions/2026-12-17-github-prs-70-71-72-ivy-bridge.md)).

## The fix

PR 70 started Ivy Bridge and Sandy Bridge at DDI 7. The rule now covers every
engine that can be raised to DDI 8 (`v9x_d3d_dp2_for_process`): GMA 900, 950 and
3100, GeForce FX, the GT218 and G9x, the newer Radeons on the Oland path, and
VMware. A program listed `=6` in SYSTEM.INI still gets DDI 6.

This also moves their DirectX 6 and 7 programs from DDI 6 to DDI 7. 3DMark
2000's helicopter test drew right on the netbook in frames taken from it.
All probes pass on the netbook and in the VMware guest.

## Not run

- The fix on the GeForce FX, the GT218 and G9x, and the Radeons. They share the
  code above the engine, and nothing more than that is claimed.
- A DirectX 6 game on any of them.
