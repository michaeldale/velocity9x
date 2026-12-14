# A full-screen DOS box on the vm family: SVGA II hid it until the driver let go (2026-12-15)

Phase 1 of [docs/plans/vm-family.md](../plans/vm-family.md): the DOS box
round trip. Evidence: [vm-phase1-2026-12-14/](../probe/vm-phase1-2026-12-14/)
(the `dos` files). Michael allowed DOS programs in the VM guests for this
(2026-12-15).

## Method

`COMMAND.COM /C CHOICE /T:Y,40 Waiting`, started windowed by the agent
(`exec -ShowWindow -Detach`), switched to full screen by clicking the
window's Full Screen toolbar button. The box exits by itself after 40
seconds, which is the return to Windows. Agent-injected Alt+Enter did not
toggle the window, and injected keys did not reach a full-screen box. Host
captures came from `vmrun captureScreen` and QEMU's `screendump`.

A first attempt started `COMMAND.COM` without `-ShowWindow`: an invisible
DOS VM (`WINOA386.MOD`) that nothing could close. It was cleared by a hard
reset.

## VMware 26, SVGA II

**Before the fix:** full screen hid the window from the desktop, but the
host went on showing Windows. vmware.log recorded no screen change
([capture](../probe/vm-phase1-2026-12-14/vmware-dos-fullscreen-before-fix-host.png)).
The driver's INT 2Fh 4001h handler only marks the DIB engine busy, so SVGA
II stayed enabled and the VGA state the VDD restores was never scanned out.

**The fix:** `leave_mode` (`hw16.h`, under `V9X_HW16_SET_MODE`), called from
`sswitch16.c` on 4001h. The vm family writes `SVGA_REG_ENABLE` = 0 (or DISPI
`ENABLE` = 0). The return already calls `set_mode` through the reset path.

**After** (V9XDISP.DRV by WININIT, hash `D07F0938...`):

- vmware.log: `Screen 1 Destroyed 1024x768`, `Screen 0 Defined 720x400`,
  then 26 s later `Screen 0 Destroyed`, `Screen 1 Defined 1024x768`
  ([log lines](../probe/vm-phase1-2026-12-14/vmware-dos-roundtrip-vmware-log.txt)).
- Host captures: 720x400 text while full screen, the desktop at 1024x768
  after the exit
  ([text](../probe/vm-phase1-2026-12-14/vmware-dos-fullscreen-fixed-host.png),
  [back](../probe/vm-phase1-2026-12-14/vmware-dos-return-host.png)). No DOS VM
  left; agent `ScreenWidth` 1024.

## QEMU 11.1 `-vga std`, DISPI

Text mode and the return worked even before the fix: QEMU's VGA core shows
the VDD's text state with DISPI enabled. With `leave_mode` the full-screen
screendump is byte-identical to the one without. After the return a switch
to 800x600x8 worked.

## Open

In text mode both hosts show the cursor but no characters:
[docs/issues/2026-12-15-vm-dos-box-text-without-glyphs.md](../issues/2026-12-15-vm-dos-box-text-without-glyphs.md).
That is not caused by `leave_mode` (QEMU is the same with and without it),
and whether it predates the vm family is not known.

## Gates

`build-host`, `check-tree` and `run-checks` (run before the commit).
