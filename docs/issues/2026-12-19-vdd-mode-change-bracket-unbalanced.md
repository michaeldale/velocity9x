# VDD mode-change bracket: POST_MODE_CHANGE and SAVE_DRIVER_STATE sent twice on a live switch, and PRE_MODE_CHANGE left open when the hardware enable fails

Filed 2026-12-19 from a read-only code review (Claude, for Michael). Found by
reading; nothing built or run. Every family.

## Sent twice

On a successful live mode switch, `ReEnable` calls `v9x_build_pdevice`
(`ddi.c:2109`). Its enable path sends `VDD_PRE_MODE_CHANGE` (`ddi.c:1627`),
then `V9xVddReregister` (`ddi.c:1638`). After the re-registration,
`V9xVddReregister` itself sends `VDD_POST_MODE_CHANGE` and
`VDD_SAVE_DRIVER_STATE` (`runtime.asm:3751-3756`).

`ReEnable` then calls `V9xVddPostMode` (`ddi.c:2140`), which sends both again
(`runtime.asm:3776-3781`). The comment above it (`ddi.c:2134-2139`) says this
path never sent `POST_MODE_CHANGE`. It does, inside the re-registration.

This is probably harmless, since the master VDD treats both calls as
idempotent. It is not measured.

## Left open

If `V9xHardwareEnable` fails (`ddi.c:1632-1637`), the function returns with
`VDD_PRE_MODE_CHANGE` sent and no `POST_MODE_CHANGE`. `ReEnable` then reverts
(`ddi.c:2110-2112`), which sends another `PRE` and, only if the old mode comes
back, one `POST` through the re-registration. If both the switch and the
revert fail, or the first `Enable` fails, the master VDD is left believing a
mode change is in progress. The `ddi.c:2135-2139` comment names that state as
the thing to avoid.

## Fix

- Drop the `V9xVddPostMode` call after a successful `v9x_build_pdevice` in
  the live-switch path, or stop `V9xVddReregister` from sending it. Keep the
  same-mode path's single call (`ddi.c:2085`).
- Send `POST_MODE_CHANGE` on the `fail-mode-map` return.

## Fixed (2026-12-21)

Both fixes as above, in `ddi.c` only; `runtime.asm` unchanged:

- `ReEnable`'s live-switch path no longer calls `V9xVddPostMode` after a
  successful `v9x_build_pdevice`: `V9xVddReregister` has already sent
  `VDD_POST_MODE_CHANGE` and `VDD_SAVE_DRIVER_STATE`. The same-mode path
  keeps its one call; it sends no PRE.
- `v9x_build_pdevice` calls `V9xVddPostMode` on its `mode-map` and
  `vdd-register` failure returns. That call does nothing while the driver
  is unregistered, so a failed first `Enable` still leaves its PRE
  unanswered, as before. Windows has no display driver then anyway. A
  failed live switch is now closed before its revert sends the next PRE.

Measured on build `f0942494-dirty` (gate passed; installed by
`run-release-checks.ps1` with `reset`, every probe exit 0, V9XGLIDP and
V9XR3DP unchanged):

| Machine | Boot | V9XMSW /cycle:10 |
|---|---|---|
| 4570, HD 4600 | 565 | PASS 10/10, 1024x768x16 |
| Netbook, GMA 950 | 485 | PASS 10/10, 1024x576x16 |
| t630, Carrizo R7E | 21 | PASS 10/10, 1920x1080x16 |

On the 4570, after those switches, a windowed DOS box (`COMMAND.COM /C VER`)
ran and exited. Another `/cycle:2` then passed on the same boot, with the
desktop ready. The failure returns were not exercised: no machine fails
`V9xHardwareEnable` on demand.

Evidence: [the run's folder](../probe/2026-12-21-vdd-bracket-and-r3d-describe/).
