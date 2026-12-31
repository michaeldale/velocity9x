# GMA 950: every Direct3D device made and released costs system memory

Date: 2026-12-30. Measured on the GMA 950 netbook (W9QI2BE2), Windows 98 SE,
boot 545, driver 1.14.0 unreleased (`V9XHAL.DLL` CRC32 `ECDF87D4`), dispbench
14bc4d9.

Status: open question: whether the driver keeps it, or Windows' own DirectDraw and
Direct3D.

## Measured

One program makes a device with its surfaces, draws 70 cases, releases everything
and starts again, 50 times. Free physical memory (`GlobalMemoryStatus`) before each
round falls steadily to the end; the figure is the mean of the last 40 rounds.

| Interface | Full screen | Full screen again | In a window | Full screen, third |
|---|---|---|---|---|
| DirectX 7 | 13.8 KB | 13.0 KB | 13.0 KB | 12.9 KB |
| DirectX 8 | 45.2 KB | 45.6 KB | 46.3 KB | 44.0 KB |
| DirectX 9 | 31.0 KB | 33.0 KB | 36.6 KB | 32.9 KB |

(KB of 1,000 bytes, a device.) So it is not the mode change.

When the program ends, not all of it comes back. The machine is left with some 600
to 700 KB less after 50 DirectX 7 or DirectX 8 devices, each time, and about 40 KB
less after 50 of DirectX 9's.

What does not lose anything, on the same run:

- 50 rounds on one device, its textures made and released each round;
- free video memory, in any of these;
- a hundred-odd short programs one after another, beyond some tens of KB in all.

A Windows 11 PC, through DirectX 8 and 9, stops growing after some 60 devices.

## Why it is a question

Nothing says whose memory it is. No vendor's driver has been run on this chip or
another with the same test, and Windows 98's DirectDraw may keep something of its own
for each object. Restarting 3D programs all day would take 14 KB each time by this,
which no owner would notice.

## Next

1. The same on a machine that has its vendor's driver, or on the RAGE 128, where
   dispbench's plan has a scripted swap between ATI's driver and ours.
2. Failing that, count what the HAL allocates and frees between `ContextCreate` and
   `ContextDestroy`, and `DestroyDriver`, over ten devices.

## To run it again

```
./scripts/run-bench.ps1 -ConfigId w9qi2be2-gma950-v9x -Environment metal -EndpointHost <guest> -Life device,rounds
```

Evidence: dispbench `docs/results/w9qi2be2-gma950-v9x/20261230-112351/LIFE`: `[Rounds]`
of `D100` to `D102` (a new device each round) and `R103` to `R105` (one device), and
`Before=` of each step in `DBLIFE.TXT`. The other three columns were run by hand and
not kept.

## 2026-12-31: DirectX 8 and 9 answered by reading, DirectX 7 still open

A night's soak found 3.26 MB lost with each DirectX 9 device that had 1,286 textures.
The driver's own copies of the textures, 2,524 bytes each, are not freed with their
device: [record](2026-12-30-held-texture-copies-outlive-their-device.md). The 45 and 31
KB above would be some 18 and 12 such copies; that was not counted.

DirectX 7 keeps no copies, so its 13 KB, and what does not come back when the program
ends, are not explained by it. The same soak through DirectX 7 lost some 85 KB of
physical memory every ten seconds, about 9 bytes for each texture made, in 10 and 20
minutes alike (driver 1.14.0 build e4467f5d8, boot 552).
