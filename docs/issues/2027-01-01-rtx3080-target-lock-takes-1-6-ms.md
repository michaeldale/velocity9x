# RTX 3080: a lock of the target after a small draw takes 1.65 ms

Date: 2027-01-01. Measured on M-Y594FB (Xeon W3680), 1.14.0, Windows 98 SE, on 2026-12-31 by
dispbench (`05e7114`) at 640x480 at 16 bits. One run.

Status: open. Cause not looked into. No fix tried.

## Measured

`Pipeline.Depth.N`: N calls of 32 triangles of 16 pixels, each its own scene, then a lock of the
target. Calls a second through DirectX 7:

| Calls a lock | RTX 3080 | HD 7570 | HD 5450 (W9QI0DAD) | HD 4600 |
|---|---:|---:|---:|---:|
| 1 | **606** | 31,300 | 29,700 | 4,700 |
| 4 | 2,400 | 55,900 | 54,100 | 16,500 |
| 16 | 9,600 | 66,400 | 68,400 | 44,600 |
| 64 | 34,500 | 69,900 | 73,400 | 78,600 |

A round hardly changes with what was drawn: 1.65 ms with one call, 1.86 ms with 64. With one call
more than 99 % of it is inside the lock, with 64 two thirds.

## Not known

What the time goes on: the wait for the engine, or the copy of the target into the memory the
processor reads (600 KB here). The size was not varied. `v9x_ga102_wait_idle` and
`v9x_ga102_3d_wait` are where to look.

A program that reads the target once a frame loses 1.65 ms of it; one that does so ten times
cannot pass 60 frames a second. No game was measured for it.

## To run it again

```
./scripts/run-bench.ps1 -ConfigId m-y594fb-rtx3080-v9x-vbe -Environment metal -Relay M-Y594FB -Tools DB3D -Db3dDepths 16
```

Evidence: dispbench `docs/results/m-y594fb-rtx3080-v9x-vbe`, run `20261231-150101`.
