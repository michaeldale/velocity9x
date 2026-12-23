# VMware: Restart in MS-DOS mode leaves the empty desktop on screen

Date: 2026-12-23
Status: **open**, reproduced; cause read from the source, no fix built.
Reported on GitHub issue 40 by two people: lord-muad-dib, and ferrellsl on
Workstation 26H1u1 and 26H2 with the 1.10.0 `vm` package.

## Seen

Going to DOS mode "locks the screen": where the text screen should appear,
the desktop stays, without icons or taskbar. ferrellsl also hears a loud beep.

## Reproduced

VMware Workstation 26.0.1 (25688693), Windows 98 SE guest `VM-W98SE`, boot 78,
driver `be5bdc4a`, 1024x768. Shut Down, Restart in MS-DOS mode:

- Windows closes. The host goes on showing the wallpaper at 1024x768
  ([picture](../probe/vm-msdos-mode-2026-12-23/after-restart-in-msdos-mode.jpg)).
  vmware.log has no screen change.
- **It is not a hang.** Typed blind, `md v9xdos` made `C:\WINDOWS\V9XDOS`, and
  `exit` brought Windows back within 10 s (boot 79). Only the picture is
  stuck.

Control, same guest and driver (boot 79): `COMMAND.COM` in a window, then
Alt+Enter. vmware.log has `Screen 1 Destroyed 1024x768`, `Screen 0 Defined
720x400`, and the reverse when the box ends. That text screen shows a cursor
and no characters, which is
[a known, separate fault](2026-12-15-vm-dos-box-text-without-glyphs.md).

## Cause, as read

SVGA II hides the VGA's text screen until `SVGA_REG_ENABLE` is 0. The vm
family clears it in `leave_mode`, and only the DOS box path calls that
(`sswitch16.c`, INT 2Fh 4001h). Restart in MS-DOS mode goes through `Disable`
(`ddi.c`), whose `V9xHardwareDisable` does INT 10h mode 3 and nothing to the
SVGA registers. 1.10.0 has the same code.

This matches the control but is not proven until a fixed driver shows the
text screen.

## Fix to try

Call `leave_mode` in `Disable`, before the INT 10h mode set. `Disable` also
runs for mode changes and shutdown, so check those, and QEMU's DISPI, which
shares the hook.

## Not known

- The beep: the reproduction had no way to hear it. A full keyboard buffer
  beeps, which would fit someone pressing keys at a screen that looks dead.
- Whether characters show in real MS-DOS mode once the text screen appears.
- QEMU: not run.
