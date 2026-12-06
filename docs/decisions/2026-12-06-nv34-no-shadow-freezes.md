# FX 5200 without the screen shadow freezes the machine at 16 and 32 bpp

Date: 2026-12-06
Machine: M-28DFMK, boots 7-13.
Plan: [docs/plans/nvidia-nv34.md](../plans/nvidia-nv34.md), Phase 6.
Evidence: `build/driver-results/m-28dfmk-nv34-gdi-boot7/` and
`build/driver-results/m-28dfmk-nv34-bisect/` (gitignored); the owner's
photo and words on [GitHub 45](https://github.com/michaeldale/velocity9x/issues/45).

## What ran

Boot 7: the Phase 6 build (03602540): GDI fill and copy on the engine
(gdi_accel.c's NV34 arm, on the HAL's channel), the row's screen shadow
off, V9xEngineStart in Run. Installed by WININIT and the agent's `reboot`,
which came back on its own. The boot waited at "Enter Network Password";
the agent cancelled it, V9xEngineStart then wrote `Result=filled`.

## Results

| Boot | Build, shadow, GDI | Desktop | What happened |
|---|---|---|---|
| 7 | 03602540, off, engine | 1280x1024x8 | V9XGDI `/accel` PASS: 160 fills and 131 copies on the engine, overlap included, 20/20 comparisons, fault injection poisoned and fell back |
| 7 | same | 1024x768x16 | froze during V9XGDI (about 15:42 guest time); the owner's photo shows the desktop and V9XGDI's window frozen, no corruption beyond a thin black bar |
| 8 | same | 1024x768x32 | V9XGDI PASS with every GDI operation declined by a depth gate (625 `DeclineDepth`); froze before the next command |
| 9-10 | same, `GdiAccel=0` | 1024x768x16 | `GdiAcceleration=none` confirmed; froze during V9XGDI, then again about 90 s into the next boot with nothing running |
| 12 | same | 1280x1024x8 | a restart not requested from here (16:32); cause unknown |
| 12-13 | 03602540 with the shadow on, `GdiAccel=0` | -- | the agent's `reboot` into it did not come back; the owner powered it on 40 minutes later |
| 13 | same | 1024x768x16 | 3 minutes idle, alive; V9XGDI PASS (16,817 calls, 20/20); alive after |
| 13 | same | 1024x768x32 | 3 minutes idle, alive; V9XGDI PASS (29,110 calls, 20/20); alive after |

The owner, 05:33Z: the computer "is crashing a lot now. Seems to do it
every time I use Notepad."

## What this settles

- The freeze is not the GDI engine arm: it froze with `GdiAccel=0`.
- With the screen shadow back on and nothing else changed, 16 and 32 bpp
  idled and passed V9XGDI on a boot that stayed up through the whole run.
  One clean run, at two depths.
- So the row keeps the shadow at every depth, and the GDI arm, which
  draws into video memory behind a shadow, is off for it (gdi_accel.c
  now enables the arm only for a row without the shadow).

## Write-combining is the trigger

Boot 14: the shadow-off driver again (the Phase 6 row with its shadow
off, built aside, uncommitted), `GdiAccel=0`, and the marker
`C:\V9XDIAG\NOWC.TXT`, which makes enable16.c skip the MTRR: the boot
record says `MtrrWrite=off-marker`, so video memory was uncached (the
BIOS's own WC range, `Mtrr3` at C0000000h, does not cover BAR1).

| Desktop | 3 minutes idle | V9XGDI `/accel` |
|---|---|---|
| 1024x768x16 | alive | PASS, 11,767 calls, 20/20 comparisons |
| 1024x768x32 | alive | PASS, 21,343 calls, 20/20 comparisons |

The boot stayed up through both. The same driver with the WC MTRR froze
at 16 bpp within minutes, idle or under V9XGDI. So on this board, CPU
writes and reads interleaved through a write-combined PCI frame buffer
lock the machine, and uncached they do not (two runs here, one boot).
That answers, for this machine, the question the A8U4I5 Trio64 issue
left open. Evidence: [`no-shadow/`](../probe/m-28dfmk-nv34-fx5200-2026-12-06/no-shadow/).

Two configurations are now known safe on M-28DFMK: the shadow with WC
(boot 13), and no shadow without WC (boot 14). Only the second lets GDI
draw on the engine.

## Config B: no shadow, no write-combining, GDI on the engine

Boots 15-17: a test driver (uncommitted) with the row's `write_combine`
and `screen_shadow` both 0, so no MTRR covers BAR1 (`Mtrr0-7` list none at
D0000000h) and gdi_accel.c's NV34 arm is live
(`GdiAcceleration=gdi-fill-copy-overlap`); the original SYSTEM.INI back
(no `GdiAccel=0`), the NOWC marker deleted. V9xEngineStart wrote
`Result=filled` at logon.

| Boot | Desktop | Idle 3 min | V9XGDI `/accel` |
|---|---|---|---|
| 15 | 1280x1024x8 | alive | PASS on the engine: 160 fills, 131 copies, 20/20, no idle timeout |
| 15 | 1024x768x16 | alive | alive; FAIL `poisoned-before-run`: the 8 bpp run's injected fault poisons GDI for the rest of the boot, so this ran on the CPU (uncached) |
| 15 | 1024x768x32 | alive | alive; FAIL `poisoned-before-run` (and no family accelerates 32 bpp GDI) |
| 17 | 1024x768x16, fresh boot | -- | PASS on the engine: 160 fills, 131 copies, 20/20, no idle timeout; alive after |

One unexplained restart: boot 16 (1024x768x16, requested by `reboot`)
reached the agent at 18:22:00, the logon prompt was cancelled at
18:22:16, and boot 17's agent started at 18:22:54. A requested restart
took 32 s to reach the agent, so boot 17 began about 6 s after logon,
when the Run entries (V9xEngineStart among them) start. No freeze was
seen, the machine came back on its own, and nothing records why. The
owner may have restarted it; not asked.

## What the evidence points at, and what it does not settle

Without the shadow the DIB Engine writes and reads video memory
interleaved (text, the caret, scrolling); with it, reads go to the copy in
system memory and video memory only receives writes. The project has one
record of the same pattern: the A8U4I5 PCI Trio64 behind a Pentium III
chipset locked on "CPU writes to the linear framebuffer followed closely
by CPU reads of the same region", with `GdiAccel=0` too and under
Microsoft's driver
([2026-09-06](../issues/2026-09-06-a8u4i5-trio64-hard-locks-on-framebuffer-readback.md)).
That issue's open question, whether write-combining makes the bus hazard
worse, applies here and was not tested: every boot above had the 16 MiB
WC MTRR at D0000000h (`MtrrWrite=ok`). The marker file
`V9X_DIAG_NOWC_TXT` would test it without a rebuild.

Online, generic searches found SiS 630 freezes worked around by turning
off write-combining (an openSUSE xorg thread, which refused automated
reads), and BIOS "PCI byte-merging" / "read prefetch" settings named in
SiS PCI trouble; none ties CPU reads of a write-combined frame buffer to a
freeze on this chipset.

Not explained: 8 bpp passed a full V9XGDI run without the shadow, and the
16:32 restart at 8 bpp is unexplained. The agent's `reboot` into the
shadow-on test hung (the second such hang across eight agent restarts).

## Next

- GDI on the engine needs the shadow to follow it: each engine fill or
  copy repeated on the shadow in system memory by the CPU, so video memory
  is never read. Not designed.
- Whether write-combining, rather than the reads alone, is the trigger
  (the marker file, shadow off, one test).
