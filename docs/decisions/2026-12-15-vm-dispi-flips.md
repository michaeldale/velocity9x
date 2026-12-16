# DirectDraw flips on QEMU's DISPI; VMware keeps DirectDraw's copy; Direct3D on the CPU passes V9XD32

Date: 2026-12-15. Plan: [vm family](../plans/vm-family.md), Phase 3.
Machines:
- QEMU 11.1 `-vga std`: overlay `build\qemu-vm\vm-phase1.qcow2`, agent
  0.20.1, boots 35 and 36, 640x480x16 for the flip test.
- VMware Workstation 26.0.1: agent 0.18.0, boots 22 and 23.

Build: e7666bbf plus this change (dirty); V9XDISP.DRV `3332c6f4...` and
V9XHAL.DLL `3dcff6bc...`, read back from both guests.
Evidence: [`docs/probe/vm-phase3-2026-12-15/`](../probe/vm-phase3-2026-12-15/).

## What changed

- **16-bit driver.** Every vm device now has a `fill_engine_descriptor`.
  It says `VM_DISPI` (new engine type 22) with only
  `V9X_DD_ENGINE_CAP_FLIP` while DISPI is the interface the family drives,
  and NONE otherwise, which is VMware's SVGA II. The manifest declares
  `VM_DISPI`/`FLIP` for all three chips; the descriptor narrows it at run
  time.
- **HAL.** `engines\vm_scanout.c` flips by writing DISPI's `X_OFFSET` and
  `Y_OFFSET`. The values come from `v9x_vm_dispi_start` (`vm_policy.c`,
  host-tested): whole rows to Y, the remainder to X in pixels. An offset
  that is not a whole pixel, or a row past 65535, is declined rather than
  rounded.
  - The retrace is still the VGA status port's.
  - The HAL has no engine ops for type 22, so blits stay on the CPU, as
    before.
- **Why not on VMware.** SVGA II has no display-start register outside
  screen objects. Screen object 2 is offered (FIFO caps `77Fh`), but
  defining screens changes how the whole display is presented, and only
  for true-colour modes. That is left for a later slice.

## QEMU std: the flips are the driver's

V9XDDP on the new build:

- The HAL handled every flip
  ([snapshot](../probe/vm-phase3-2026-12-15/qemu-std-flips-V9XSNAP.INI)):
  `EngineType=22`, `FlipHandled=23` (1 + 20 timed + 2 checked),
  `FlipDeclined=0`, `FlipForcedIdle=0`.
- `V9XDDP /hold` paused on a red page, then a blue one. QEMU screendumps
  taken every 2 s during the run show the scanout on each, a single
  colour over all 640x480
  ([red](../probe/vm-phase3-2026-12-15/qemu-std-flip-red.png),
  [blue](../probe/vm-phase3-2026-12-15/qemu-std-flip-blue.png)). After
  the probe exited, the 1024x768 desktop was back at offset 0.
- `FlipPixelOk=0` is what real flips give. The probe reads the screen
  back through GDI, which sees only the GDI page; the probe's own comment
  says so.

Timing does not show the flips. Twenty flips took 6 ms
([after](../probe/vm-phase3-2026-12-15/qemu-std-flips-V9XDD2.INI)),
against 0 ms before the change
([before](../probe/vm-phase3-2026-12-15/qemu-std-before-V9XDD2.INI)).
`VBlank10Ms=0`: QEMU's VGA status port reports a retrace on every read,
so a flip never waits for one. The QEMU guest's previous driver build
was not checked.

QEMU `-vga vmware` runs the same DISPI path and was not run here; it was on
2026-12-16 ([record](2026-12-16-vm-qemu-recheck.md)), with the same result.

## VMware: flips declined, DirectDraw copies

On VMware the HAL declined every flip, and DirectDraw presented by its
own copy, as before Phase 3
([snapshot](../probe/vm-phase3-2026-12-15/vmware-V9XSNAP.INI)):

- `EngineType=0`, `FlipHandled=0`, `FlipDeclined=23`.
- V9XDDP still completes ([V9XDD2](../probe/vm-phase3-2026-12-15/vmware-V9XDD2.INI)).

The engine block now says VALID with type NONE, where it used to be
empty. No difference showed in either probe.

## Direct3D on the CPU

The software rasteriser is the family's default
(`V9X_D3D_DEFAULT_REQUEST=2`).

- **V9XD32** `Result=PASS`, `Failures=0`, on both:
  - QEMU std, with the stock 98 SE DirectX (D3D7 and D3D8 tests skipped,
    [report](../probe/vm-phase3-2026-12-15/qemu-std-V9XD32.TXT));
  - VMware with DirectX 9.0c, where T16 also passes
    ([report](../probe/vm-phase3-2026-12-15/vmware-V9XD32.TXT)).
- **V9XD9** on VMware gets no device.
  - At 8 bpp that is expected: P8 has no Direct3D 9 device.
  - At 16 bpp CreateDevice returns E_OUTOFMEMORY (`8007000E`,
    [report](../probe/vm-phase3-2026-12-15/vmware-16bpp-V9XD9.TXT)). A
    DDI 5 HAL got the same from the DirectX 8 runtime in
    [2026-12-08-main-merge-checks](2026-12-08-main-merge-checks.md). The
    software HAL's DDI level is the likely reason, by that pattern; not
    traced. Not vm-specific as far as is known.
- **3DMark 2000** was not run. Neither guest has it, and this machine had
  no installer: `Y:\General\Computer\Installers` has no 3DMark or DirectX
  package. QEMU's guest also has only DirectX 6.1, below 3DMark 2000's
  needs.

## Phase 3 against its acceptance

| Item | State |
| --- | --- |
| V9XDDP flip rows taken | QEMU std yes (DISPI); VMware no, declined by design |
| V9XD32 runs | PASS on both |
| V9XD9 runs | runs; no device from the software HAL (above) |
| 3DMark 2000 completes | not run, no installer here |
| VMware flips by screen object 2 | not started |
