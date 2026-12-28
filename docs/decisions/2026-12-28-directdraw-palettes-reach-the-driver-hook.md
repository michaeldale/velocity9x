# DirectDraw palettes go through the driver's SetPalette

Date: 2026-12-28

Status: measured on one guest. The AVIVO palette built on it has not run on
an X1200 or an X1300.

## Question

`load_palette` (`hw16.h`) loads a 256-colour palette into a family's own
registers from the driver's `SetPalette`. Does a DirectDraw game's palette
come that way, or does DirectDraw write the VGA ports itself? The second
was possible: an old `DDRAW16.DLL` holds a routine that writes 3C8h and
3C9h, and `SetPalette` skips the hardware while the DIB engine's BUSY flag
is set.

## Measurement

VMware Windows 98 SE guest, `vm` package, boot 109. There the hook writes
the SVGA II palette registers, and nothing else in the driver does. A scratch
program set 640x480x8 full screen, gave the primary a palette with eight
known colours at entries 40 to 47, and changed four of them later with
`SetEntries`. It read both tables back through their I/O ports after each
step:

```
0ModeDac=150015 15003F 152A15 152A3F 3F0015 3F003F 3F2A15 3F2A3F
0ModeSvga=9FBF3F BFBF3F DFBF3F FFBF3F 3FDF3F 5FDF3F 7FDF3F 9FDF3F
1SetDac=150015 15003F 152A15 152A3F 3F0015 3F003F 3F2A15 3F2A3F
1SetSvga=FF0000 00FF00 0000FF FFFFFF 800000 008000 000080 808080
2EntriesDac=150015 15003F 152A15 152A3F 3F0015 3F003F 3F2A15 3F2A3F
2EntriesSvga=FFFF00 00FFFF FF00FF C0C0C0 800000 008000 000080 808080
```

Both calls put exactly the program's colours in the SVGA table. The VGA
table did not change.

## Result

- DirectDraw's `SetPalette` and `SetEntries` both reach the hook, so a
  family that has it covers full-screen games as well as the desktop.
- Killed: DirectDraw writing the ports itself, in a linear 8 bpp mode on
  this guest. What uses the port routine in `DDRAW16.DLL` was not traced.
- `vmrun captureScreen` returns an all-black picture at 8 bpp on this
  guest, while the table and the calls are right. It cannot judge a
  256-colour screen.
