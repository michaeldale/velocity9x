# RTX 3080: where Half-Life's frame time went

2026-12-28, M-Y594FB (GeForce RTX 3080, Windows 98 SE), boots 49 to 51.
Boot 49 runs merged main (`7d81877d8`'s tree, build `merge-1`). Boots 50 and
51 run test builds `fast-1` and `fast-2` of `19c475183` plus this change.
Issue: [first games' faults](../issues/2026-12-28-rtx3080-first-games-faults.md),
item 6.

## Two causes

**The 3D memory was uncached.** Vertices and command words go into a 16 MiB
window at 128 MiB in BAR1, which the mini-VDD maps apart from the frame
buffer. The driver's write-combining covered the frame buffer only
(`PatWrite=ok pages=00001000`), and the BIOS leaves an uncached MTRR over the
whole BAR. So each four bytes were a bus write of their own. The first reading
of the profile, a slow *source* for the vertices, was wrong.

**The CPU showed each frame.** In a converted 16 bpp mode the driver waited
for the engine to finish, about 3 ms a frame, and then converted the picture
to the 32 bpp screen itself, another 2 to 3 ms.

## The change

- `ga102_pages16.c` covers the window with the same PAT entry, only where the
  frame buffer's cover took.
- The graphics engine copies the finished page to system memory, for GDI and
  screenshots, and converts it to the screen, both queued behind the frame's
  drawing. The CPU waits for the frame before, not for this one.
- Not with a cursor to draw, a frame grab armed, GDI's page shown, or outside
  exclusive mode: those go through the CPU as before.

The first build did this for flips only. Half-Life does not flip: it copies a
whole page to the shown one, so on boot 50 the wait and the conversion were
still there. The second build does it for that copy too.

## Measured

The owner's quick save on `c4a3`, 1024x768 at 16 bpp, `V9XPROF.EXE` at about
1 kHz. Shares are of the game's main thread, 80 to 115 s into each run
([table for each build](../probe/ga102-direct3d-2026-12-28/half-life-before-and-after.txt)).

| | Boot 49 | Boot 50, window only | Boot 51, both |
|---|---|---|---|
| Frames a second | 53 to 62 | 64 to 72 | not counted; 71 on the game's own counter |
| Waiting for the engine | about 21 % | 25 to 33 % | 0.2 to 6 % |
| Converting | about 13 % | 17 % | about 0.5 % |
| Copying vertices | about 20 % | under 0.1 % | under 0.1 % |

72 is the game's own limit, so these runs do not show how fast it could go.
The frames of boots 49 and 50 are counted from the runs of conversion in the
profile, which boot 51 no longer has. The wait is a static function and is
read from the external symbol in front of it in the map.

Also on boot 51: 9 of 9 files by hash; V9XD32 passes at 32 bpp and 16 bpp with
Z24; Mortal Kombat 4 through one fight; Tarzan's cutscenes; the desktop comes
back; no engine fault logged.

## Not shown

- **What the monitor shows.** A screenshot reads the copy in system memory,
  not the screen the engine wrote. The owner has been asked to look.
- One Mortal Kombat 4 screenshot after a fight was black. Seven more taken
  over a second fight were right. Taken for the change between rounds, not
  proven.
- Copied frames are still not timed to the refresh, so tearing is possible,
  as before.
- 3DMark 99 and Hitman: Codename 47 were not run on this build.
- The GT 630 has no 3D memory of its own yet. When it gets one, it needs the
  same cover.
