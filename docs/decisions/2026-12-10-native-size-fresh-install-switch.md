# The first-logon switch on a fresh Have Disk install: switched once, then left alone

Date: 2026-12-10. Step 6 of [the native-modes plan](../plans/display-native-modes.md),
the test [2026-12-10-native-size-first-logon-switch.md](2026-12-10-native-size-first-logon-switch.md)
left owed. Evidence:
[`../probe/native-size-fresh-install-2026-12-10/`](../probe/native-size-fresh-install-2026-12-10/).

## Setup

A fresh clone of the 86Box reference `Win98SE-Native-S3` (ViRGE/DX on S3's
own driver, never had Velocity9x), `Win98SE-B10-S3e`, by
`docs\probe\1.0-b10-have-disk-ati-matrox-vbe-2026-11-24\new-clone.ps1`
(VHD hash identical to the reference). Its desktop: 1024x768x16. Its
emulated monitor's EDID prefers 800x600. The `s3` package of this tree
(`01ade2c3-dirty`, the same `V9xSyncModes` as `53054d5e`), copied to
`C:\V9XS3` and installed by Have Disk through Device Manager with the
recorded clicks (`have-disk.ps1`, phases open, install, finish;
screenshots 01-11).

## Result

| Step | Boot | Screen | `HKCC\Display\Settings` | `V9xNativeSize` (instance 0001) |
|---|---|---|---|---|
| After Finish, before the restart | 84 | 1024x768, S3's driver | 16 / 1024,768 | absent |
| First boot on Velocity9x, after logon | 85 | **800x600** | 16 / 800,600 | `switched 800x600x16 result=0` |
| User switched live to 1024x768 (V9XMSW), normal restart | 86 | 1024x768 | 16 / 1024,768 | unchanged |

Boot 85: `V9XBOOT.INI` `Stage=enable-ok` with `Surface=... w=800 h=600`
read after the switch; `V9XMODES.INI` `Display=800x600 source=edid
outcome=listed`, `Active=g=800x600x16`; `V9XSYNC.INI` `Instance=0001`,
`Op12=native-size switched 800x600x16 result=0`, `Trap=none`. The
instance had no `V9xSyncGeneration` before that run (fresh) and has
`V9xSyncGeneration=1` after. No dialog appeared (screenshot
`13-first-logon.bmp`).

Boot 86: the desktop stayed at the user's 1024x768; `NativeSize=switched
800x600x16 result=0` is read back, not acted on.

## What this does not show

- A switch to a size the VBE did not list before Velocity9x (route P's or
  route A's): here 800x600 was an ordinary VBE mode.
- A refused switch (`result` other than 0).
- Real hardware.
