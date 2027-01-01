# GeForce GT 630: VSync=2 has no effect

Date: 2027-01-01. Open, set aside by Michael. M-5F8HGW, boots 5 and 6, main 5d41fa418.

With `[Velocity9x] VSync=2` in SYSTEM.INI, 3DMark 2001 SE still held at 59 to 60 fps in the
tests that do so with it on (5400 in all, against 5588).

- V9XHW.INI said `VSync=always-off` once, right after the file was put there.
- A snapshot after the run, and one after a restart with 3DMark open, has `EngineCaps`
  00802017h: without the vsync-off bit, 1000h. `FlipVSyncOverridden` is 0.
- So the setting is lost between the 16-bit driver reading it and the HAL's flip. Both places
  in `dd16.c` that write the word add the bit. Not looked into further.

Until then a score of this card is a score at 60 Hz.
Evidence: [`boot6-vsync-V9XSNAP.INI`](../probe/gf108-pixel-shaders-2-2027-01-01/boot6-vsync-V9XSNAP.INI).
