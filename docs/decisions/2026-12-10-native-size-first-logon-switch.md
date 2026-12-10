# The first logon after a fresh install switches to the display's own size

Date: 2026-12-10

Step 6 of [the native-modes plan](../plans/display-native-modes.md)
(decided by Michael 2026-12-09: automatically, no dialog). Built and gated;
on a machine only the existing-install path was measured.
Evidence: [`../probe/native-size-switch-2026-12-10/`](../probe/native-size-switch-2026-12-10/).

## What it does

`V9xSyncModes` (`settings_syncmodes.c`), run at every logon, asks
`v9x_native_size_decide` and `v9x_native_size_depth`
(`src\common\native_size.c`, host-tested, written failing first):

- **Once per display instance.** The answer is stored as `V9xNativeSize`
  on the class instance (`existing`, `unoffered`, `already`, or
  `switched WxHxB result=N`) and never revisited, so the user's own
  later choice stands.
- **Fresh installs only.** Fresh means the instance has no
  `V9xSyncGeneration` before this run: no synchroniser run has completed
  there. An instance in use before this build is marked `existing` and
  keeps its mode. A Have Disk over an older Velocity9x on the same
  instance counts as existing.
- **Only an offered size.** The size is `V9XMODES.INI` `Display=` when its
  outcome is `listed` or `route-p`; the depth is the current one when that
  size has it, else 16, else 32, else 8.
- **Live.** `ChangeDisplaySettingsA(..., CDS_UPDATEREGISTRY)`: a size the
  driver refuses leaves the desktop as it was, and the result code is
  recorded. No dialog.
- **Not under vga.drv.** At 4 bpp it writes `NativeSize=deferred-vga` and
  decides at a later logon, after the 16-colour repair.

Why not in the driver: at the GDIINFO query the driver cannot tell a fresh
install's default mode from a mode the owner chose, and the configured
mode always wins there (`v9x_select_requested_mode`).

## Measured on the 86Box clone

`Win98SE-B10-S3b`, `s3` package of this tree (`07f55113-dirty`), EDID
preferring 800x600 (listed). `native-e2e.ps1`:

| Step | Boot | Screen | `V9xNativeSize` | Notes |
|---|---|---|---|---|
| Installed over the existing install | 100 | 800x600 | `existing` | mode untouched, as designed |
| Simulated fresh install | 101 | 640x480 | `existing` | not a fresh install: the agent refused to delete `V9xNativeSize` and `V9xSyncGeneration` ("protected registry key/value"), so this case was not tested |
| User switched live to 640x480 (V9XMSW), restart | 102 | 640x480 | `existing` | the user's choice kept |
| Switched back to 800x600, `reboot` | - | - | - | stuck at "Windows is shutting down" (`shutdown-hang-boot102.png`); 86Box restarted, boot 103 at 800x600 |

The shutdown hang is the one the 86Box guests have shown before
(`docs\issues\README.md`, 2026-11-21 Trio64 and ViRGE/DX guests). Nothing
here changes the shutdown path; it is recorded, not attributed.

## Not measured

- **The switch itself.** A fresh Have Disk install on a new B10 clone
  (the documented route, `docs\probe\1.0-b10-have-disk-ati-matrox-vbe-
  2026-11-24\new-clone.ps1`) is the test that exercises it. The agent's
  guard on the display class key is not to be worked around for it.
- `route-p` on a real panel (the HD 4200 is an existing install).
- A refused switch (result code other than 0).
