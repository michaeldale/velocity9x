# GeForce GT 630 (GF108): page flips paced on the card, and Direct3D by the CPU

Date: 2026-12-28

Status: **Phase 2 of [the plan](../plans/nvidia-gf108-gt630.md) ran: 23 flips
handled, none declined, about 17 ms each. The driver had no Direct3D at all
where the `vbe` package has the CPU's; it has now, and `V9XD32` passes at 16
and 32 bpp.** Nobody has said they saw a flipped picture, which the gate asks
for. No game has run.

Machine: M-WR8B90, `10DE:0F00`, i7-3770, Windows 98 SE, agent 0.20.1, through
the relay. Files in [the probe folder](../probe/gt630-flips-2026-12-28/).

## The silences of 2026-12-27

[The first boot](2026-12-27-gf108-first-boot.md) and a boot of `vbe` 1.12.0
both ended with the PC silent. Since then the owner has replaced the network
adapter with a PCI Wi-Fi card. On `vbe` boot 36 was then up 11.4 hours, 41,153
seconds, and still answering. That fits the network as the cause. It does not
prove it, and the GT 630 driver itself has not yet run for hours.

## Flips: boot 37, build `ff88ac377`

Windows still named the GT 630 package, so its files went in by `WININIT.INI`
renames; all nine match what was sent.

| Key | Value |
|---|---|
| `Stage` | `enable-ok` |
| Framebuffer | BAR1, `E8000000`, 64 MiB, write-combined through the PAT |
| `VideoMemoryBytes` | 1,073,741,824 |
| V9XDDP | `COMPLETE`; `Flip20Ms=347`, `FlipMaxMs=32` |
| `FlipHandled` / `FlipDeclined` / `FlipForcedIdle` | 23 / 0 / 0 |
| `EngineIdleTimeouts`, `EngineFifoTimeouts` | 0, 0 |
| V9XGDI `/auto`; V9XMSW `/cycle:4` | PASS; PASS |

20 flips in 347 ms is 17.4 ms each, the retrace of a 60 Hz mode; the 9500 GT
took 349. `FlipPixelOk` is 0, as on that card and the GeForce 210, where flips
work; it is not evidence either way.

V9XGDI and V9XMSW were the copies already on the PC, from `8bd2aedc`.

## Direct3D

`Direct3DMode=none` on boot 37: this chip's row claims no 3D engine, and the
`nvidia` family's default was the chip's or nothing. So changing from `vbe` to
this driver took Direct3D away from every game.

The family now asks for the CPU's Direct3D by default and the chip's wherever
a row claims one, as the `vm` family does (`V9X_D3D_PREFER_CHIP`). The other
NVIDIA rows that claim an engine keep it. That is by reading the code and the
host tests; none of those cards has run this build.

Boot 38, `54872e348` with that change: `Direct3DMode=software`, and

| Run | Result |
|---|---|
| `V9XD32`, 32 bpp | PASS, 0 failures |
| `V9XD32 /bpp16` | PASS, 0 failures |

The change put the 16-bit driver's `_TEXT` 52 bytes over its budget. Two
copies of one register-window sequence in `nvidia_hw16.c` became one.

## A key the settings page never got

`V9XHW.INI` had no `Direct3DDefault` after boot 38 until a DirectDraw program
ran. `dd16.c` wrote it, and `ddi.c` cleared the section straight after. The
settings page then takes the chip's engine as the default and shows the wrong
choice. The `vm` family has had this since it began to prefer the chip.
`ddi.c` now writes the key itself, after the clear. On boot 39, with that
build, `Direct3DDefault=2` was there before any DirectDraw program ran, and
`V9XD32` passed again at 32 and 16 bpp.

## Not measured

- A person's account of a flipped picture.
- Any game or 3DMark, and hours of use under this driver.
- Full-screen DOS and a DOS window (the fix of 2026-12-27 covers this BIOS by
  reading, not by a run).
