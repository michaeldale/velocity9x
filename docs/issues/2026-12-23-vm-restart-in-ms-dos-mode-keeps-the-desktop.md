# VMware: Restart in MS-DOS mode leaves the empty desktop on screen

Date: 2026-12-23
Status: **fixed** 2026-12-23 (see the end), for 1.11.0.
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

## Fixed, 2026-12-23

`ddi.c` `v9x_release_hardware` calls `leave_mode`, then does the INT 10h mode
set. `Disable` and the three failed-Enable paths use it. Only the `vm` family
has the hook, so no other driver changes.

VMware Workstation 26.0.1, the driver and HAL of the tree this was committed
from (`f3da656b-dirty`), boots 80 to 82:

- Restart in MS-DOS mode: vmware.log goes from 1024x768 to 720x400, and the
  prompt is there **with its characters**
  ([picture](../probe/vm-msdos-mode-2026-12-23/fixed-msdos-mode.png)). `dir`
  works; `exit` returned to Windows (boot 81). So the cause above is right,
  and the missing characters are the DOS box's alone.
- After that, V9XD32 passes, V9XMSW `/cycle:3` passes, and V9XD32 passes again.
- Shut Down: the closing screen shows (640x400) and the machine powers off.

QEMU 11 `-vga std` never had the fault: MS-DOS mode showed its text with the
driver from before the fix as well (boot 46). With the fix it is the same
(boot 48).

`run-checks.ps1` passes. Not run: the three failed-Enable paths, 26H2, and the
two reporters' machines. The beep is still unexplained.

The whole `c291c6e8` `vm` package was then installed on the VMware guest (boot
83): 6 of 6 probe runs finished, no verdict changed since 1.9.0, and MS-DOS
mode and back worked again (boot 84). Posted on GitHub issue 40 as a test build
(SHA-256 `1b96fc31...`); no answer yet.

## 2026-12-23, later: confirmed by a reporter, and a second test build

ferrellsl ran the `c291c6e8` test build, on VMware 26H2 by their earlier
comment: "you fixed the blank desktop and I get dropped to the DOS prompt as
expected." They later added that `exit` brings Windows back.

- The beep is still there, about a second long, and does not bother them.
  With the prompt showing, it is not from keys pressed at a stuck screen.
  Cause unknown.
- 3DMark 2001 went from about 3400 to 4300 for them, with VMware also
  updated between the two runs, so the gain is not the driver's by this.
- Some 3DMark 2001 tests did not run and gave a "missing hardware error".
  They are not sure whether that is new. Which tests, not said. Our VMware
  26.0.1 guest ran all 17 on 2026-12-16
  ([record](../decisions/2026-12-16-vm-pixel-shaders.md)); checked again
  below.

A second test build, `0abd9dd0`, was posted at the same minute (SHA-256
`38b88616...`). It adds the full-screen DOS box fix
([record](2026-12-15-vm-dos-box-text-without-glyphs.md)). The whole package
was installed on the VMware guest first (boot 86): 6 of 6 probe runs, no
verdict changed since 1.9.0, a full-screen DOS box showed its text with no
key press, and MS-DOS mode and back worked (boot 87). No answer on it yet.

### 3DMark 2001 SE checked here: all 17 tests run

The same day, on the posted `0abd9dd0` package (VMware 26.0.1, 512 MiB,
DirectX 9.0c, boot 87), 3DMark 2001 SE at its defaults (1024x768x32) finished
with a result for all 17 tests, Nature, both bump mapping tests and both pixel
shader tests among them
([details](../probe/vm-3dmark2001-2026-12-23/details-boot87.png), score 11,703,
recorded and not compared). The
[snapshot](../probe/vm-3dmark2001-2026-12-23/V9XSNA-boot87.INI) counts no
refused draw. One picture was looked at, Car Chase, and it was right.

So the missing tests are not a fault this build has here. What differs on the
reporter's machine is not known: which tests, the DirectX version, the memory
given to the VM, and 26H2 itself are all open. Asked on issue 40 the same day,
with this machine's setup and results: Ryzen 7 7700, 64 GB, RTX 4060 (which
VMware uses through Vulkan), hardware version 19, 1 processor, 256 MB of
graphics memory.

### The failing tests are the four Image Quality ones; they draw right on 26.0.1

ferrellsl, later the same day: 3DMark 2001 SE Pro lists 21 tests, and tests
18-21 fail. On 26H2 they "display a handful of frames and then get
scrambled"; one, a Tudor village, was fine on 26H1u1. The reporter suspects
26H2. Their driver changed between the two runs as well (1.10.0, then a test
build), so that is not shown. PC: i9-11980HK, RTX 3080, 64 GB; VM: 512 MB,
DirectX 9.0c.

The unregistered 3DMark run above leaves those four out ("Pro Version Tests:
0 of 4"). Registered with the key UL publishes on its legacy benchmarks page,
the four were run alone on VMware 26.0.1 (26H1u1) with 1.11.0 (`d7914d7c`),
1024x768x32, boot 88. All four completed, and the pictures 3DMark saves are
right in all four:
[frames](../probe/vm-3dmark2001-image-quality-2026-12-23/vmware-26.0.1.jpg).

- Each test draws one still, shown for under a second between loading
  screens, so moving on quickly is normal.
- 3DMark writes the stills to `C:\WINDOWS\TEMP\Quality` as
  `IQ01I_LastI.bmp` to `IQ04I_LastI.bmp`: the reporter's copies would show
  whether the drawing or only the screen is scrambled.

So 1.11.0 does not scramble them on 26H1u1 here. Not run yet: 26H2, whose
installer needs a Broadcom sign-in.
