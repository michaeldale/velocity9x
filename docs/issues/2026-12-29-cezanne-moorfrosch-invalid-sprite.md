# Cezanne: Moorfrosch XXL reports "invalid sprite" after Alt+Tab

Date: 2026-12-29. M-VEYK4N (Ryzen 9 5900HX, `1002:1638`, GitHub issue 27).

Status: open. Captured once with the message up: no driver call in the log
failed. Likely the game's own handling of Alt+Tab; no other card has run it.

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

## 2026-12-29, later: there is no trace, and the message is the game's own

The owner: "I just get this prompt window message spamming. I do not photos
of it", with an offer to take some. Agent 0.21.0, installed that day, lists
`C:\V9XDIAG`: nothing in it is about this game.

Read from the owner's `MF-XXL.exe` (684,032 bytes, CRC32 `9A36962C`), not run:

- "invalid sprite" is a string in the game. One place uses it, 441040h: a
  loop over a list of sprites that calls MessageBoxA once for each entry. So
  the number of windows is the length of that list. What puts a sprite on it
  was not traced.
- The game draws with DirectDraw alone; it imports no Direct3D.
- It compares results with DDERR_SURFACELOST in 16 places and has calls that
  fit `IDirectDrawSurface::Restore`. So it does try to handle lost surfaces,
  which speaks against the guess above that it never restores them.
- It has a message of its own for DirectDraw errors, "DirectX Error (%x) in
  file %s in line %d". The owner has not reported seeing that one.

Next: with the messages on screen, a V9XTRACE snapshot, for what the driver
answered after Alt+Tab.

## 2026-12-29 08:58 UTC: a snapshot with the message on screen

The owner started the game, pressed Alt+Tab and left the message up. Driver,
HAL and V9XTRACE are 1.13.0, `15281c5e8`.
File: [`../probe/cezanne-moorfrosch-2026-12-29/`](../probe/cezanne-moorfrosch-2026-12-29/).

**What the driver was asked, and answered.** The ring holds the last frames
and everything after them:

| Calls | Answer |
|---|---|
| Flip, then two Blts, frame after frame | flips DD_OK, Blts handled |
| FlipToGDISurface, at Alt+Tab | DD_OK |
| DestroySurface, four | DD_OK |
| a new driver object, for the desktop's mode | made |
| one offscreen surface created, locked and unlocked | DD_OK |

One GetDriverInfo GUID was declined, as in every session. No Lock, Blt, Flip
or CreateSurface failed. The ring does not say which program made the last
surface.

**How a sprite gets on the list.** From a disassembly of the game. The list is
filled by 442130h, called from four places. Each follows a DirectDraw call on a
surface that failed: three in the drawing code, for errors other than
DDERR_SURFACELOST, and one at 444180h, where `Restore` failed. The game formats
the error's name there, but the one message seen says only "invalid sprite".
The loop at 441040h runs after each drawn frame, so a game that goes on drawing
while it is switched away can raise the message again and again.

**What follows.** The game's call failed, and the driver's log has no failed
call. So the error most likely came from DirectDraw itself, before the driver
was asked: it refuses to restore a surface while the display is in another mode
than the one the surface was made in. That is inferred; the error code was not
read.

## Still open

- The same steps on another card. The same message there would settle that it
  is the game's.
- The game being slow is another fault, and ours:
  [colour-keyed blits read video memory by the byte](2026-12-29-keyed-blits-read-video-memory-by-the-byte.md).

Answered by the owner at 09:02 UTC: "It's always draws correctly."

The owner also sees the picture scroll from top to bottom by itself, rarely.
By their account it happens on other computers without this driver too.
