# Cezanne: Unreal Tournament in 3dfx mode has a flickering border at the top and left

Date: 2026-12-25. Status: **open, reported only.**

Machine: M-VEYK4N (Ryzen Cezanne, GitHub 27), Unreal Tournament demo, with the
Glide 2 library that fixed its black window
([record](2026-12-23-cezanne-unreal-tournament-glide-black-window.md)).

## Seen

The owner by chat, 2026-12-23: a flickering border "on top and on left" in the
start menu, and "it's also inside the game". Everything else draws, and the log
of that session shows no refused triangle.

Not known: how wide the border is, what it shows, the game's size, and whether
it also happens on the GMA 950 netbook, where the same library was run.

## A suspect, by reading only

On GCN at 800x600, draws past the target's right edge spoiled the depth of the
left 32 columns
([record](2026-12-24-github-86-9850-3dmark2001-800x600-flicker.md)). The Cezanne
uses the same draw map and did not have the clip that fixed it. That could
explain a left edge at 800x600; it does not explain a top edge.

## Next

A picture and the size the game runs at, then a run with a build of `e7e8ff84`
or later.
