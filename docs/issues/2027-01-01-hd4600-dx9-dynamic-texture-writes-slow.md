# HD 4600: writing a dynamic texture through DirectX 9 is 80 times slower than through DirectX 7

Date: 2027-01-01. Measured on the i5-4570 (W9QI5A83), Windows 98 SE, 640x480 at 16 bits, by
dispbench.

Status: open. Cause not found. No fix tried.

## Measured

`TexUpload.Lock`: lock a 256x256 16-bit texture in video memory, write every texel, unlock.
Through DirectX 9 it is in the default pool with dynamic usage.

| Driver | DirectX 7 | DirectX 9 |
|---|---|---|
| 1.11.0, 2026-12-22 | not run | 33 MB/s |
| 1.15 development, 2026-12-31 | 2,587 MB/s | 33 MB/s |
| 1.15 development, 2027-01-01, two runs | 2,591 and 2,577 MB/s | 33 and 33 MB/s |

Through DirectX 9 one texture takes 4 ms. The HAL's time buckets for the engine are zero
meanwhile, so it is the processor's writes.

Other cards on 2026-12-31 write as fast through both: t630 4.8 and 4.7 cycles a byte, GMA 950 4.2
and 4.3, RTX 3080 2.1 and 1.8, HD 7570 2.1 and 2.1. The HD 4600 takes 1.2 and 96.6.

## What it looks like

96.6 cycles a byte is this machine's speed for uncached writes:
[97.15 before write combining](../decisions/2026-10-28-haswell-pat-write-combining.md), 1.23 after.
So the DirectX 9 texture seems to lie at an address that write combining does not cover. Not
checked: which address the lock returns.

## To run it again

```
./scripts/run-bench.ps1 -ConfigId w9qi5a83-hd4600-v9x -Environment metal -EndpointHost <guest> -Tools DB3D,DB3D8 -Db3dDepths 16
```

Evidence: dispbench `docs/results/w9qi5a83-hd4600-v9x`, runs `20261222-091835` and
`20261231-145938`. The runs of 2027-01-01 are not kept there.
