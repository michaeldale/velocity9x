# GDI copies through SVGA_CMD_RECT_COPY are correct and slower than the CPU on VMware

Date: 2026-12-15. Plan: [vm family](../plans/vm-family.md), Phase 2,
second slice. Machine: the VMware Workstation 26.0.1 Win98 SE guest, agent
0.18.0, boots 14 to 16, 1024x768. Code: branch `vm-fifo-copies`
(d9e2660b), **not merged**. Evidence:
[`docs/probe/vm-phase2-2026-12-15/`](../probe/vm-phase2-2026-12-15/).

## What was tried

A vm arm in `gdi_accel.c`'s BitBlt dispatcher:

- **When:** the family reports the FIFO ready and the adapter offers
  `SVGA_CAP_RECT_COPY`. The arm then takes engine type 22 for GDI only;
  the HAL still sees NONE.
- **What:** screen-to-screen SRCCOPY of the visible surface goes to the
  FIFO as `SVGA_CMD_RECT_COPY`, at 8, 16 and 32 bpp. Fills stay on the
  CPU, since VMware has no fill command (Phase 0).
- **Drain:** the BeginAccess drain is a SYNC/BUSY wait.
- **Whole commands only:** the family reserves room for the whole command
  first, so the host never reads half of one
  (`v9x_vm_fifo_room`, host-tested).

## Correct

`V9XGDI /accel` at 1024x768x16 (boot 15,
[V9XACCE.INI](../probe/vm-phase2-2026-12-15/vmware-accel-16bpp-V9XACCE.INI)):

- 500 random operations, among them 99 copies and 32 overlapping copies
  in every direction.
- 20 comparisons against the reference: `Compared=PASS`.
- 131 copies reached the FIFO.

The run's own result was FAIL, `injection-not-consumed`: the arm did not
spend an armed fault injection. The next drain spent it as an idle
timeout and poisoned GDI acceleration for the rest of that boot. So the
first timing run after it measured the CPU and has been discarded. The
branch fixes this by spending the injection at the copy's issue point, as
the Gen3 arm does. `/accel` was not run again on the fixed build.

## Slower

`V9XGDIT 16 32`, one run each, on a fresh boot with no injection armed.
The counters around the run show it was accelerated
([before](../probe/vm-phase2-2026-12-15/vmware-stats-before-gdit.INI),
[after](../probe/vm-phase2-2026-12-15/vmware-stats-after-gdit.INI)):
17,239 copies, as many drains, no timeouts, not poisoned.

| Call | CPU (64190fa2, boot 14) | FIFO copies (boot 16) |
| --- | --- | --- |
| CopyScreen256, 16 bpp | 19 us | 53 us |
| CopyScreen256, 32 bpp | 26 us | 100 us |

Every other call kind was within 1 to 4 us of the CPU run, the noise of
a single run
([CPU](../probe/vm-phase2-2026-12-15/vmware-gdit-cpu-copies.INI),
[FIFO](../probe/vm-phase2-2026-12-15/vmware-gdit-fifo-copies.INI)).

The CPU copy is cheap here: a 256x256x16 copy, 128 KiB read and written,
takes 19 us. The frame buffer is ordinary memory to the host, and traces
add little. A FIFO copy instead pays for the command, a drain before the
next CPU access, and the host's own copy.

Where the host spends its time was not measured. Nor was whether a copy
without a drain after it (several copies in a row) would win.

## Decided

- GDI copies stay on the CPU on VMware. The arm is not merged. A
  disabled arm would be dead code, and an INI switch for it is against
  the dev driver's rule.
- The plan's Phase 2 copy item is closed on VMware with this result.
  QEMU's SVGA II is not driven (it takes DISPI), so this record says
  nothing about it.
- The pointer (cursor bypass 3) is Phase 2's remaining item. DirectDraw
  blits through the FIFO would face the same comparison, so measure one
  before building it.
