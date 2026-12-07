# FX 5200 on config B with all of BAR1: GDI and DirectDraw on the engine, a 125.7 MiB heap

Date: 2026-12-06
Machine: M-28DFMK, boot 18.
Build: ab444aa0 (`nvidia` package, DRV, VxD, HAL, SETP, GL renamed in by
WININIT; the agent's `reboot` came back on its own; all five hash-match).
Plan: [docs/plans/nvidia-nv34.md](../plans/nvidia-nv34.md), Phases 3, 5 and 6.
Evidence: [`ab444aa0/`](../probe/m-28dfmk-nv34-fx5200-2026-12-06/ab444aa0/).

## What the build is

The configuration [the freeze investigation](2026-12-06-nv34-no-shadow-freezes.md)
settled on: no write-combining range over BAR1 and no screen shadow, so
GDI's fills and copies run on the HAL's channel; and the row now maps all
128 MiB of BAR1, with the top 1 MiB left to instance memory and the push
buffer's 64 KiB reserve just below it at 7EF0000h.

## Results

Boot record: `Stage=enable-ok`, `DpmiMap=08000000:ok` (128 MiB mapped),
`VddReserve ... vram=134217728`, `ScreenShadow=off-chip`; V9XDDH
`Stage=setinfo-ok`.

| Step | Desktop | Result |
|---|---|---|
| V9XGDI `/accel`, first thing after boot | 1024x768x16 | PASS on the engine: 160 fills, 131 copies, 20/20 comparisons, no idle timeout |
| V9XBLTX | 1024x768x16 | PASS, 353 cases, 0 bad bytes inside or outside; 354 of 354 blits on the engine |
| V9XBLTX | 1024x768x32 | PASS, 353 cases, 0 bad bytes; 353 of 353 blits on the engine |
| idle 5 minutes each | 16, 32, 8 bpp | alive after each |
| V9XDDP | 1280x1024x8 | `Result=COMPLETE`; DirectDraw's `GblHalVidMemTotal=0x07DB0000` |

Boot 18 stayed up for the whole run, about 23 minutes, with no engine idle
timeout (V9XTRACE `EngineIdleTimeouts=0`).

- The heap: 07DB0000h = 7EF0000h (the reserve) less 140000h (the
  1280x1024x8 desktop), 125.7 MiB. On the 16 MiB mapping it was under
  15 MiB.
- Every V9XBLTX blit now runs on the engine (268 of 353 at 16 bpp on boot
  6): the copies that went to the CPU before were the overlapping ones,
  which the builder now gives the engine (measured exact in every
  direction by V9XN34WR `/overlap`).
- EngineResets rose by one per mode switch, as on boot 6; still not
  investigated.

## Not measured

- Speed: everything the CPU still draws, and DirectDraw surfaces the
  CPU writes, are now uncached. No benchmark was run.
- The monitor, games, and a long session of real use.
- The unexplained quick restart after boot 16's logon (the freeze record)
  did not recur on boot 18.
