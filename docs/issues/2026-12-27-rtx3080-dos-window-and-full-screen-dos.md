# RTX 3080: a DOS window draws wrongly, and a full-screen DOS program leaves the desktop fuzzy

**Status: the DOS window is fixed, KGEN is open.** Reported by the owner of
M-Y594FB in the remote-help chat, 2026-12-27 (GitHub issue 89).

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

## The DOS window: fixed 2026-12-27

The card's BIOS looks its text mode up by a private register, CR91, that a
windowed DOS box's virtual VGA does not have, and then writes nothing. The
mini-VDD answers that read now. Measured before and after on the card, and
the owner sees every character:
[the record](../decisions/2026-12-27-nvidia-dos-window-text.md).

## Full screen: what is known

- A full-screen text prompt is right, but for the colours carried over from
  the window (fixed with it). The owner calls the desktop after it sharp, and
  its display registers are the ones from before, but for CR22, a read-back
  latch (`docs/probe/dos-rtx3080-2026-12-27/`, `crtc-*.ini`, `heads-*.ini`).
- While KGEN was open the display head's timing was no longer the monitor's
  1920x1080 (2200x1125 at 148.5 MHz) but 640x480 (800x525 at 25.18 MHz), with
  a 738x414 picture scaled into it. A text prompt had left the timing alone.
  If that timing were kept on the way back, a 1920x1080 desktop would be
  scaled down to 640x480, which would look fuzzy. Not shown: that run ended
  in a black screen with a few blue rectangles after KGEN was closed, and a
  hard reset. The register tool was reading the card during it and may have
  caused that.

## First leads

- The window: a `vbe` install on QEMU once drew a DOS box's prompt outside
  its window ([2026-12-15](2026-12-15-vm-dos-box-text-without-glyphs.md),
  "today's vbe"), and it was not followed up. Whether `vbe` on this card
  shows the owner's fault would tell whether it is the nvidia driver's.
- The fuzzy desktop: full-screen DOS sets a VGA mode through the video BIOS.
  A display scaler left set on the way back would blur the picture. The
  registers before and after a full-screen DOS box would show it.

## Next

1. The display registers after KGEN closes, with nothing read while it runs.
