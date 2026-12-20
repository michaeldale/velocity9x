# Cezanne: the mouse pointer trails while a video plays

Date: 2026-12-20. Status: open. Machine: M-VEYK4N (GitHub issue 27),
Ryzen 9 5900HX, Cezanne 1002:1638, ati package from 9aa66b64 (boot
247), 1024x768x16 desktop.

## What the owner sees

While Media Player 6.4 (MPLAYER2.EXE) plays a video in a window (chat,
2026-12-20 00:50-00:58 UTC):

- "the mouse behaves strange when the focus is on the mediaplayer. Its
  lagging."
- "its slow/jerky and apears on some other places where i move but
  don't vanish"
- "on the places the cursor apears it's vanish when i move something on
  that place": copies of the pointer stay on the desktop until something
  is drawn over them.
- "when stopping everything works fine".

## What it is not

Not the DirectDraw overlay. The first playback used the overlay (OPP 0's
mux at MPCC1, docs\decisions\2026-12-20-cezanne-dcn21-overlay-
sequence.md). The second, in the same session, did not: mux 0, HUBP1
blanked, and V9XTRACE counted no HAL call (no lock, flip or blit) in 32
seconds of playback. The owner confirmed the pointer was jerky and left
copies during the second playback too.

## Suspected link

The owner's Settlers IV report, "many black artefacts on mouse
movements" and slow
(docs\decisions\2026-12-19-cezanne-dx9-device-first-run.md, owner
reports), and their Settlers IV video (C:\V9XDIAG\settler_iv.mp4 on the
machine, to come on issue 27) look like the same fault. In both, a
program draws continuously through GDI while the pointer moves. The
ati package builds with V9X_SCREEN_SHADOW and V9X_DURABLE_TRAIL
(packaging\families\ati\family.psd1), both of which touch how the
pointer is drawn and removed. Not measured.

## Next

Reproduce with a known GDI load (a video in Media Player without the
overlay is enough on this machine), then read the pointer path's state
(V9XTRACE's cursor counters, and what the 16-bit driver logs on
exclusion) against a run with the shadow or the trail turned off.
