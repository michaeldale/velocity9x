# RTX 3080: a DOS window draws wrongly, and a full-screen DOS program leaves the desktop fuzzy

**Status: open.** Reported by the owner of M-Y594FB in the remote-help chat,
2026-12-27 (GitHub issue 89). Not reproduced or investigated.

Machine: GeForce RTX 3080 `10DE:2216`, the nvidia driver with frames copied
at the flip and hardware flips in the desktop's own mode, desktop
1920x1080x32.

## What they reported

1. **DOS window.** A command prompt window shows `C:\WINDOWS\Deskto`, the
   last letter missing. Anything typed in it is invisible.
2. **Full-screen DOS.** KGEN, a Genesis emulator, running Ultimate Mortal
   Kombat 3: the display is garbled when it goes full screen. After it
   exits, the desktop stays wrong: "not completely corrupted, more like
   everything is super fuzzy".

They rank both below 3D.

Beside these, in Windows: Mortal Kombat Trilogy works. Mortal Kombat 4 and
Disney's Tarzan run in a window but not full screen; the owner thinks they
want Direct3D or Glide. Not looked at.

## Leads, none checked

- The window: a `vbe` install on QEMU once drew a DOS box's prompt outside
  its window ([2026-12-15](2026-12-15-vm-dos-box-text-without-glyphs.md),
  "today's vbe"), and it was not followed up. Whether `vbe` on this card
  shows the owner's fault would tell whether it is the nvidia driver's.
- The fuzzy desktop: full-screen DOS sets a VGA mode through the video BIOS.
  A display scaler left set on the way back would blur the picture. The
  registers before and after a full-screen DOS box would show it.

## Next

1. The DOS window on this machine, with a screenshot.
2. The display registers before and after a full-screen DOS box, with the
   owner watching.
