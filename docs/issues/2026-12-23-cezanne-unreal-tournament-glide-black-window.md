# Cezanne: the Unreal Tournament demo in 3dfx mode shows a black window

Date: 2026-12-23. M-VEYK4N (Ryzen 9 5900HX, `1002:1638`, GitHub issue 27).

Status: fixed 2026-12-23 and confirmed by the owner. See the end.

## Reported

The owner: "Direct3D works but 3dfx crashes on a black window." The demo is
version 338, with its Glide renderer. The HAL was `f6e0676e`, which could lose
OpenGL and Glide triangles
([issue](2026-12-23-hd4600-opengl-cpu-draws-missing.md)); this run does not
get as far as drawing one.

## What the logs show

[`../probe/cezanne-first-batches-2026-12-23/ut-glide-boot315.txt`](../probe/cezanne-first-batches-2026-12-23/ut-glide-boot315.txt)
holds the lines from our Glide log and the game's.

- The first `grSstWinOpen` (640x480, 3 colour buffers) fails: DescribeEngine
  answers 5 with engine 0. The game retries with 2 buffers, and that opens,
  with engine 13.
- The game sets its state and then draws nothing: no clear, no triangle and
  no buffer swap in the whole run.
- 5.8 s after the open it closes Glide. Its log has "Viewport
  WindowsViewport0: WM_DisplayChange" just before.
- 23 s later it opens Glide again, at once with 3 buffers, and closes it
  2.6 s later the same way.
- The game then exits by its own route (`appRequestExit`), with no fault in
  its log.

So it is not a crash inside the driver as far as these files show.

## Not known

- Whether the game was waiting, or would have drawn given more time.
- Whether the owner pressed a key or switched away, which can also cause a
  display change.
- Whether the display-change message comes from our own mode switch. A real
  Voodoo leaves the desktop mode alone, so a Glide game never sees one there.
- Why the first DescribeEngine fails.

## Owed

The owner's repeat on `cb8bd03d` (boot 316), waiting 30 seconds without
touching anything; asked in the machine's chat.

## Found and fixed (2026-12-23, later)

The repeat on `cb8bd03d` showed the same black window. The GMA 950 netbook
shows it too, so it was never the Cezanne's engine: our Glide 2 library
answered 0 for the screen's width and height, and the game drew into a
viewport of no size. Those calls and the others the game needs are now there.

On the fixed library the owner played the demo: 2,376 frames, 1,935,728
triangles, none refused. "YESSS WORKING."
([record](../decisions/2026-12-23-unreal-tournament-glide.md))
