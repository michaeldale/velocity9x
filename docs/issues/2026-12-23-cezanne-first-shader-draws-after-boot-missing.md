# Cezanne: the first vertex shader draws after a boot are not drawn

Date: 2026-12-23. M-VEYK4N (Ryzen 9 5900HX, `1002:1638`, GitHub issue 27).

Status: closed 2026-12-23. Fixed, and confirmed on the machine (end of this
file). Found by a probe; no program is known to show it.

## Measured

V9XD9 `/hwvs`, run as the first Direct3D program after a restart, fails its
first draws and passes everything after them:

| Boot | HAL | Run | HwvsFull | HwvsScale | HwvsCullCw | Other `Hwvs` basics |
|---|---|---|---|---|---|---|
| 311 | with the ring wait | first | black | clear colour | clear colour | pass |
| 311 | the same | second | pass | pass | pass | pass |
| 312 | `d8e91116` | first | black | clear colour | clear colour | pass |
| 313 | with the ring wait | first | black | clear colour | clear colour | pass |

`HwvsFull` reads black, so its clear is missing as well as its draw. In the
next rows the clear is there and the draw is not. HwvsCullCcw, which expects
nothing drawn, passes and proves nothing. It is not caused by the ring wait
([record](../decisions/2026-12-23-gcn-ring-waits-before-sampling.md)), since
boot 312 is without it.

The t630's first run after boot 79 passed all rows.

Evidence: [`../probe/gcn-ring-wait-2026-12-23/`](../probe/gcn-ring-wait-2026-12-23/).

## Cause, by reading

Direct3D's `ready` on this chip was a passive test: the engine valid and
the CP running (`v9x_soc15_cp_ready`, `eng_soc15.c`). The CP starts only in
`v9x_s15_validate`, which a fill, copy or drain calls. Until one of those
came, `V9xHalD3dDrawPrimitives2` refused every batch and returned DD_OK.

The probe creates its declaration and both shaders, sets its states, clears
and draws before anything else. Refused, that batch gives:

- `HwvsFull` black: no clear, no draw. Its readback then starts the engine.
- `HwvsScale` and `HwvsCullCw` clear and not drawn: the runtime does not send
  the shaders again, so every draw with that pair is lost.
- Later rows pass: they make their own shaders, or use none.
- The second run passes: the CP is left running for the session.

The other GCN chips test only that the CP has not failed, and start it at
the first batch, which fits the t630's first run passing.

A Cezanne snapshot taken earlier the same day (HAL `400685c8-dirty`) counts
`Dp2RefusedBuffers=9`; one from the t630 counts 0. That counter also counts
unreadable buffers, and no snapshot was taken after a failing first run.

This killed the earlier ideas: stale shader or constant caches, and state
left by the once-a-session draw tests.

The test dates from `1aea178a` (2026-12-19) and is in v1.10.0. A program
whose first batch arrives before any 2D work can lose its pixel shaders
there too; none has been reported.

## Fix

`v9x_soc15_cp_ready` starts the engine when the CP has not been tried in
this session. No host test: the engine file is not built for the host.
`run-checks.ps1` passed.

## Owed

`/hwvs` as the first Direct3D program after a restart of M-VEYK4N with the
fixed HAL. The machine was offline when this was written.

## Confirmed on the machine, 2026-12-23

Boot 316, HAL `cb8bd03d` (hash checked after the restart), `/hwvs` as the
first Direct3D program: 34 `Hwvs` rows pass and none fail. HwvsFull,
HwvsScale and HwvsCullCw read the drawn colour. The snapshot after it has
`Dp2RefusedBuffers=0`. Evidence:
[`../probe/cezanne-first-batches-2026-12-23/`](../probe/cezanne-first-batches-2026-12-23/).
