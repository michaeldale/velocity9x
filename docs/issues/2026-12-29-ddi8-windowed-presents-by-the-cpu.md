# Cards offered DirectX 8: every frame shown in a window was copied by the CPU

**Status: fixed; measured on the RTX 3080 (boot 63) and the HD 4600 (boot
678). No other card has run the fix.** Found 2026-12-29 by the owner of
M-Y594FB, who reported Hitman 2 at "around 1 fps throughout" on the first
driver to offer their GeForce RTX 3080 DirectX 8.

Hitman 2 runs in a 1920x1080 window there and shows its frames by copying them
(Blt), not by flipping.

| Driver | Frames a second | Copies by the card |
|---|---|---|
| `rt8-2`, DirectX 7 offered | 58 (6,711 in 115 s) | all |
| `ps11-3`, DirectX 8 offered | under 1 | none of 51 |
| `present-1`, this fix | 67 (2,361 in 35 s) | all |

## Cause

The flags of the copies differ
([before](../probe/ddi8-windowed-presents-2026-12-29/rtx3080-before.INI),
[after](../probe/ddi8-windowed-presents-2026-12-29/rtx3080-after.INI)):
`01020000` on DirectX 7, `31020000` on DirectX 8. The two new bits are
`DDBLT_PRESENTATION` and `DDBLT_LAST_PRESENTATION`, which the runtime sets on
every copy that shows a frame and passes "only to DX8 or higher drivers"
(`ddraw.h`). `v9x_srccopy_body` took only the flags it knew and answered "not
handled", so DirectDraw locked the back buffer and read 8 MB of video memory
with the CPU for each frame.

**Every card offered DirectX 8 had it.** Snapshots of 2026-11-23 show the same
refused copies for UT2004 in a window on the
[HD 4600](../probe/1.0-b8-fix-hd4600-2026-11-23/after-V9XSNA.INI) (519 of
5,920 copies by the card) and the
[R7 250](../probe/1.0-b8-fix-oland-2026-11-23/after-V9XSNA.INI) (491 of
2,162). Nobody reported it there: the cost is that of reading the card's
memory with the CPU, which is what the RTX 3080 is worst at. Full-screen
programs that flip are not affected.

Ruled out on the way: a flip that never ends (the game does not flip), and our
own waits. The profile puts 60 % of the time in the game's own loop on
`QueryPerformanceCounter`; why it waits there while its frames are late was not
looked into, and it stopped with the fix.

## Fix

`src/common/blt_present.c`: both flags are accepted. The runtime also leaves
it to the driver that no more than three frames wait in the card, so a frame's
last copy first waits for what was drawn before it. A marked copy that lists
several pieces of a partly covered window is left to DirectDraw, as before; none
was seen, the runtime sent one piece a copy.

A chat window lying over Hitman 2 stays whole while the game draws under it.

On the HD 4600, UT2004's demo in a 640x480 window at 1024x768: 4,911 copies in
16.4 seconds, every one marked and every one by the card
([snapshot](../probe/ddi8-windowed-presents-2026-12-29/hd4600-ut2004-after.INI)),
and the picture is right. Its 11 release probe runs pass; none of them shows a
DirectX 8 window, so they say nothing about this path.

## Not covered

- The gain on the HD 4600 and other cards is not measured: the November runs
  counted copies, not frames a second.
- A DirectX 8 or 9 program that shows its frame at another size than it drew
  it still goes to the CPU: no stretched copy is claimed.
