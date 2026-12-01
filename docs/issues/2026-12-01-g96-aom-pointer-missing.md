# GeForce 9500 GT: Age of Mythology's pointer is missing or only sometimes seen

Date: 2026-12-01. Status: driver fix built and measured on M-KCC008,
not yet released: the HAL draws GDI's cursor into flipped pages
([record](../decisions/2026-12-01-flip-cursor.md)). AoM's own setting
is back at its stock `win32Cursor=1` there.

Machine: M-KCC008 (Avon1, GitHub issue 30), GeForce 9500 GT G96
`10DE:0640`, released 1.2.0 `nvidia` package. AoM at 1024x768x16,
full screen. Evidence: `../probe/g96-aom-pointer-2026-12-01/`.

## Reported

By chat, after the sea fix: "can't see mouse", and "mouse can't see or
some times I see it in AoM". On the HD 2500 in the same machine the
owner had no such complaint.

## Cause

AoM picks its cursor from a per-card config in `gfxconfig\`. The 9500
GT's device id is not in `0x10de_nvidia.gfx`, so it gets that file's
`defaultDevice=geforce3.gfx`, which says:

    win32Cursor=1     // DWORD. 0 == d3d cursor.  1 == win32 cursor

With the Windows cursor, the pointer is GDI's. The `nvidia` package has
no hardware cursor (only Gen3's `cursor16.c` does), so the DIB Engine
draws it in software into GDI's buffer. AoM flips its own pages, and
the pointer is in none of them. The HD 2500's Intel config gets
`i845.gfx`, which has `win32Cursor=0`: AoM draws its own pointer into
each frame through Direct3D, which is why the same game shows one there.

This is the mechanism the 2026-11-25 cursor-square work saw from the
other side: the DIB Engine's software cursor is drawn into the GDI
buffer while a game flips other pictures through it
([record](../decisions/2026-11-25-1.0-b6-oland-cursor-square.md)).

## Measured

`aom-grab.ps1`: AoM's menu with the pointer parked at (512,384), over
"Multiplayer", which AoM highlights as hovered. V9XTRACE grabbed six
frames five flips apart (odd, so a two-page chain is sampled on both
pages).

| AoM setting | Pointer in the grabbed frames |
|---|---|
| `win32Cursor=1` (as shipped for this card) | in none of 6 (`win32cursor-1-grabs-zoom.png`) |
| `win32Cursor=0` | AoM's spear in all 6 (`win32cursor-0-grabs-zoom.png`) |

## On the owner's PC

`gfxconfig\geforce3.gfx` now says `win32Cursor=0`, and the original is
beside it as `GEFORCE3.V9X`. No other GeForce card is on that PC, so
the change only affects the 9500 GT.

## A driver fix

Any game that keeps the Windows cursor over a page-flipping full screen
loses it the same way on every package without a hardware cursor. The fix
is a hardware cursor for the NV50 family. On these chips it belongs to the
display engine, which this driver does not drive (modes come from the
VBE, flips from the VGA start address), so it is a project, not a patch.
Not started.
