# DirectDraw programs are offered few or no large 32 bpp modes

Date: 2027-01-01. Status: fixed in the driver, on branch `eight-bit-modes`.

## Reported

The owner of M-VEYK4N (Cezanne, `1002:1638`), on `07b61abbe`, the first build with that PC's six 256-colour
sizes: "I recognized that I got less resolutions on 32bit to choose. That means in NFS Porsche and GTA SA".

## Cause

The shared block held 32 modes for DirectDraw (`V9X_DD_MODE_COUNT`). With more published,
`v9x_vbe_dd_subset` chose: 640x480, 800x600 and 1024x768 at every depth, then the other 8 and 16 bpp
modes, then the other 32 bpp ones from the smallest up. So the large 32 bpp modes went first, and each 256-colour
size added took one more of their places.

It is not new and not the Cezanne's alone. `DDENUM` on the HD 5450 (W9QI0DAD), whose BIOS has all of its modes at
three depths:

| | 8 bpp | 16 bpp | 32 bpp |
|---|---|---|---|
| Windows | 16 | 16 | 16 |
| DirectDraw, before | 16 | 13 | 3 |
| DirectDraw, after | 16 | 16 | 16 |

GDI was never affected: Display Properties lists the whole table.

That these are the modes the owner misses is inferred. Their PC was offline and its list was not read.

## Fix

The list holds 64, the size of the display driver's own mode table, so nothing has to be chosen; the
code that chose is gone. A copy of the list in the 16-bit driver's data segment is gone too: at 64 it put
intel-gma's `DGROUP` 886 bytes over its budget. DirectDraw is given the shared block's own, as
it already was for the execute-buffer callbacks.

On the HD 5450 with `7f89f9e63`, `DDENUM /set` goes full screen in all 13 of the 32 bpp sizes up to
1600x1200 with a two-page chain, fills, flips and reads the right pixel back. The three larger ones were not
set. The t630 has 12 modes, so it never reached the limit; there an earlier build of the fix
(`768af6d7c`, with the copy) lists all 12 and sets its three. No release check verdict changed on
the HD 5450. `run-checks` passed.

Not tried: a game, any other family's card, and the owner's PC. Some old programs keep modes in
a list of fixed length, and up to 64 may be too many for one; none is known.

## On the reporter's PC (2027-01-01)

M-VEYK4N, `DDENUM`: before, on `07b61abbe`, Windows had 42 modes and DirectDraw 32, with 3 at 32 bpp; the 10
missing were all at 32 bpp, 1280x720 to 2560x1440. With `ae7dc24f5` DirectDraw has all 42, 13 at 32 bpp. That
confirms the cause. The release checks pass there but for the known `/bpp16` run. The
owner has not yet said whether the games list them.

Files: [`../probe/directdraw-mode-list-2027-01-01/`](../probe/directdraw-mode-list-2027-01-01/).
