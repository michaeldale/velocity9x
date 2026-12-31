# Episode Two black but for its HUD: no StretchRect filter was claimed

Date: 2026-12-30. Machines: M-Y594FB, GeForce RTX 3080 (`10DE:2216`), boots 106
to 113; HD 4600 (i5-4570); t630 (GCN). **Status: fixed, in the core every card
shares.**

## Seen

The owner's level in Half-Life 2: Episode Two was black under the HUD
([picture](../probe/source-games-2026-12-30/ep2-black-boot107.png)). Portal's
chambers went the same way once
[their pixel shaders were taken](2026-12-30-portal-pixel-shaders-refused.md): the
pass at fault had been one of the lost ones.

## Cause

The last pass of a frame covers the screen with a copy of it. In a Portal chamber
the screen held the picture before that pass, and the copy was black with full
alpha: cleared once and never written. In 400 such frames no copy of any kind
reached the driver
([log](../probe/source-games-2026-12-30/portal-copies-seen-boot112.txt)).

The runtime had refused them. `StretchRectFilterCaps` was 0, and it answers
8876086C to a StretchRect by D3DTEXF_POINT or LINEAR then, even between rectangles
of one size. V9XD9's `CopyBack9` shows it on the HD 4600 and the t630, so it is so
on every card with DirectX 9.

## Fix

Both filters are claimed. Between rectangles of one size a filter changes nothing,
and the card copies as before. Between others the CPU does it, a linear one by
the four nearest pixels (`d3d_stretch.c`), in 32-bit and R5G6B5; other layouts take
the nearest pixel.

| Row | Before | After |
|---|---|---|
| `CopyBack9` Point, Linear, Grown: HD 4600, t630 | refused | right |
| the same: RTX 3080 | not run | right |

Episode Two
([picture](../probe/source-games-2026-12-30/ep2-boot113.png)) and Portal's chamber
([picture](../probe/source-games-2026-12-30/portal-chamber-boot113.png)) are right
on the RTX 3080 at 1024x768, and Episode Two at the owner's 1920x1080
([picture, made smaller](../probe/source-games-2026-12-30/ep2-1080p-boot113.png)).

## A second fault, found on the way

A copy of the back buffer made after another target was bound came out black on the
HD 4600 (`V9XD9 /flipcopy`, all six frames) and is right now. The page is found as
binding a target finds it (`v9x_d3d_ddi8_drawn_page`), and what the engine drew is
put back first; which of the two cured it was not separated. The t630 was right
before too, and on the RTX 3080 it was not run before. No game is known to need it.

## Not known

- How long a stretched copy takes: the CPU reads video memory for it.
- No game was run on the HD 4600 or the t630.
