# Assault Rigs (3DCIF) ends in a black screen: its menus need 400x300 at 16 bpp

Date: 2027-01-01. Status: the black screen is fixed, by the owner of the PC it was reported from; the colours are
open, below.

## Reported

The owner of M-VEYK4N (Cezanne, `1002:1638`): Assault Rigs for 3D Rage "ended with a black screen". `V9XCIF.LOG`
there: two `Init` and `Term`, no frame.

## Cause

On A8U4I5's Rage XL, where the game ran in October, the same log goes on to a third `Init`, for the menus, at
400x300x16 ([record](../decisions/2026-10-16-ati-555-siblings-are-in-the-bios-list.md)). The Cezanne's BIOS lists no
16 bpp mode below 640x480, nor does the t630's. The game has the text "Can't set resolution". Run on the t630 with
the driver before: the same two `Init` and `Term`, then nothing.

## Fix

For the Radeons with DCE 4 to 11 and the Cezanne, 512x384, 400x300, 640x400, 320x240 and 320x200 at 16 bpp are
offered where the BIOS lacks them (`v9x_vbe_small16_rows`). The BIOS sets 640x480x16, and after the mode set the
scaler is given only the row's part of the plane, as the small 256-colour sizes have it
([record](2026-12-31-no-256-colours-on-newer-radeons.md)). The line stays 640x480's: 1,280 bytes on the t630.

| t630, `SMALL16`, the display's own sum | 512x384 | 400x300 | 640x400 | 320x240 | 320x200 |
|---|---|---|---|---|---|
| All four corners shown | yes | yes | yes | yes | yes |
| Anything right of or below the picture shown | no | no | no | no | no |
| White all over equals 640x480's | yes | yes | yes | **no** | **no** |

Why white differs at the two 320 sizes was not looked into.

**Assault Rigs on the t630**: the window is 400x300, and 774,116 triangles were drawn in the first 939 frames, none
refused. Nobody has looked at the monitor; the agent's picture is black, as it was in October, because the game
flips.

## Open: the colours

The owner of M-VEYK4N, with `f2d7dd315`: "this game is now playable", but "The logo from the beginning is still
greened", and when pressing Escape during the game "the letters of the menu has the same color as the background
which make it imposible to read".

Probably 5:5:5 pixels on a 5:6:5 screen, as with Formula 1. Not tested. The game's code has the 5:5:5 masks (03E0h,
7C00h) and none of 5:6:5, and it does not name `Five6Five`, so unlike Formula 1 it cannot be told. What is left is
to show a 5:5:5 plane while it runs. What that needs, by reading: the plane's format on DCE and DCN 2.1, a
5:5:5 render target on GCN, where `d3d_vi_map.c` has none, and a way to know the program. Not started.

Not answered: whether the picture has a border on M-VEYK4N.

## Limits

- **On the HD 5450 (DCE 5 class) the picture is whole but not enlarged**: 400x300 sits in the middle of the
  640x480 picture with a black border, by video capture. Its BIOS has 320x200, 320x240 and 512x384 itself, so only
  400x300 and 640x400 are ours there.
- **M-VEYK4N runs it since 2027-01-01 23:45** (`f2d7dd315`). `SMALL16` there: all five sizes with their four corners,
  nothing right of or below them, but white differs from 640x480's at every one. Rounding in the scaler, or a
  border as on the HD 5450: not told apart. Its owner was asked, and to play the game.
- A game that takes a line to be twice the width would show a sheared picture. None is known.

Files: [`../probe/small-16bpp-sizes-2027-01-01/`](../probe/small-16bpp-sizes-2027-01-01/).
