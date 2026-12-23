# Cezanne: the first vertex shader draws after a boot are not drawn

Date: 2026-12-23. M-VEYK4N (Ryzen 9 5900HX, `1002:1638`, GitHub issue 27).

Status: open, cause unknown. Found by a probe; no program is known to show it.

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

## Next

By elimination only: something the CP's or the shaders' first use sets up is
not in place for the first few batches. A log of the CP start with the first
batches' fences, on a first run, would say whether they ran at all.
