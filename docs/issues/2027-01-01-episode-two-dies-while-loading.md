# Half-Life 2: Episode Two dies while loading: the driver keeps a freed surface as its target

Date: 2027-01-01. M-Y594FB (RTX 3080), desktop 1920x1080x32, the game at 1024x768 by the owner's
shortcut (`-steam -game ep2 -appid 420 -dxlevel 90`).

Status: fixed, measured on M-Y594FB (build `held-tgt-1`, boot 173). The fault is in code every DirectX 8
and 9 card shares; no other card has run the fix.

## Reported

The owner: Episode Two gets stuck at the loading screen before its main menu, on a fresh boot too.

## Measured

| Boot | Driver | Before it on that boot | Episode Two |
|---|---|---|---|
| 167 | `ga102-tex-2` | nothing known | menu (started with `-console`) |
| 167 | the same | Episode Two | quits at once, no window |
| 167 | the same | the two above | menu with its 3D scene |
| 167 | the same | F.E.A.R., closed by Alt+F4 | 4 frames, then gone |
| 168 | `nvidia-dither-1` (boot 163's) | F.E.A.R. the same way | 4 frames, then gone |
| 172 | `ga102-tex-2` | nothing | 4 frames, then gone |
| 173 | `held-tgt-1` | nothing | menu with its 3D scene |
| 173 | the same | Episode Two, F.E.A.R. | menu with its 3D scene |

The three that got to 4 frames ended in the 113th DrawPrimitives2 call of the run. The HAL's fault recorder names it
on boot 172: C0000005 in `v9x_surface_offset`, called for the context's target as that call begins
(`v9x_d3d_context_from_handle`, `v9x_d3d_refresh_target`). Boot 168's is in the same function's range. The
target was `004B8D34h`, in the game's own heap, and its global half read 1800h.

## Cause

From DDI 8 on, the driver copies a texture's surface record, since the runtime frees its own
(`v9x_d3d_held_set`), and a render-target texture's copy is then the context's target. When the runtime
retires the handle, `v9x_d3d_held_drop` freed the copy and made the texture records forget it, but not the
contexts. `DestroySurface` does make the contexts forget a target, by the runtime's record, which is never
the copy.

So a program that retires a render-target texture while it is the target has its next call read freed
memory. Whether that faults depends on what the heap put there, which is why it came and went.

## Fix

`v9x_d3d_held_drop` makes the contexts forget the copy too. A context without a target draws nothing until
the next SETRENDERTARGET, as after `DestroySurface`.

## Ruled out on the way

- The copies of one-level textures and the write-combined mapping: boot 168's driver has neither.
- F.E.A.R. before it: boot 172 had nothing before it. An earlier version of this record said otherwise.
- The card or Direct3D being stopped: V9XD9 passed whole right after a failure.

## Not covered

No test program does this; V9XD9 could retire a bound render-target texture, but would fault only when the
heap is reused. On boot 173 the texture pool still held 6 MiB after F.E.A.R. had ended, not looked into.
