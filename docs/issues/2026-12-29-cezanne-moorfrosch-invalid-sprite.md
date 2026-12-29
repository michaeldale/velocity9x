# Cezanne: Moorfrosch XXL reports "invalid sprite" after Alt+Tab

Date: 2026-12-29. M-VEYK4N (Ryzen 9 5900HX, `1002:1638`, GitHub issue 27).

Status: open. Reported only, nothing measured.

## Reported

By the owner in the remote-help chat, 2026-12-29 01:12 UTC, on 1.13.0: "I got
a trace on the moorfrosch issue. after pressing alt + tab i got a window
spamming with 'invalid sprite'".

An earlier report, in
[the list of 25 December](2026-12-25-owner-requests-from-chat.md): the game
is slow, and the owner thinks the CPU draws it. Whether the two are one fault
is not known.

## Looked for

The trace was not found on 2026-12-29:

- `V9XSNAL.TXT` names `V9XSNA7.INI` as the newest snapshot. It is from
  2026-12-28 09:55, before this report, and lists GTA_SA.EXE only.
- The game's folder, `C:\Programme\Phenomedia AG\Moorfrosch XXL`, holds no
  log.
- `C:\V9XDIAG` could not be listed: agent 0.20.1 stops at a non-ASCII file
  name there. The trace may be in it under another name.

## A guess, not tested

Alt+Tab out of a full-screen DirectDraw game loses its surfaces, and the game
must restore them. A game that does not would hold sprites it can no longer
draw. That could be the game's own behaviour on any card.

## Open

- The trace's name and folder, and whether the game is right until Alt+Tab.
  Both asked in chat.
- The same steps on another card, to tell the game's fault from ours.
