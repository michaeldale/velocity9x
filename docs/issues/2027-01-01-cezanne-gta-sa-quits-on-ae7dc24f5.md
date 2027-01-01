# Cezanne: GTA San Andreas quits half a second after its start on `ae7dc24f5`

Date: 2027-01-01. Status: open, cause unknown. M-VEYK4N, Ryzen 9 5900HX, `1002:1638`.

## Reported

The owner, minutes after `ae7dc24f5` went in over `07b61abbe`: "GTA San Andreas doesn't start". On
`07b61abbe` they had the game's resolution list open the evening before.

## What the files say

- Three starts in `V9XTRAIL.TXT` (00:57:39, 00:57:51, 01:04:33): a mode set, and the desktop's back
  within half a second.
- `V9XD7.LOG`: the game gets its flip chain, its Direct3D context and a 1024x768 depth buffer. No refusal is
  logged. Then it takes everything down.
- `V9XTRACE.INI`: C0000005 in KERNEL32, in a `free` called from `GTA_SA` after its own main function
  returned. That is its clean-up, a consequence and not the cause.

## What is new since `07b61abbe`, none tested

1. DirectDraw's list went from 32 modes to 42. The game keeps its resolution as a place in the list.
   Against it: it still got 1024x768 at 32 bpp.
2. `MaxUserClipPlanes` is 6 on GCN (`b5dd6aac0`).
3. Direct3D's lock of the whole screen gets a copy (`8c0844968`).
4. The fault filter, the shared block's size, and the 16-bit driver's changes.

The quickest test is the HAL of `07b61abbe` or one change at a time on that PC. None of ours has the game.
