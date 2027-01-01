# Need for Speed Porsche crashes in a race: it reads above the back buffer

Date: 2027-01-01. Status: open; cause measured, reproduced without the game on two PCs, not fixed.

## Reported

The owner of M-VEYK4N (Cezanne, `1002:1638`), 1920x1440 at 32 bpp: the game crashes during races, at random
places, mostly on the map Auvergne. "Nothing special happens during the crash."

## The crash

The game catches it itself and ends, so the HAL's recorder never saw it ([record](2027-01-01-crash-recorder-calls-a-dead-filter.md)).
`FIRSTF`, a small debugger that starts the program and is told of every fault first, did:

- C0000005 in the game's `dx7z.dll`, +147C4, its memory copy, reading `8340F7E8`.
- Its caller (+2990) locks the back buffer, WAIT | READONLY | NOSYSLOCK, and copies a rectangle out. The
  arguments on the stack: x 1274, **y -2**, 4 x 4 pixels. Probably the test whether the sun is hidden.
- With a pitch of 7,680 bytes that puts the picture's start at `83412000`.

## The cause, measured with LOCKGD on the HD 5450 and the t630

With NOSYSLOCK, DirectDraw gives the address of a page that is not on screen in a **second mapping of video
memory** of its own ("heap alias" in the DDK's `ddrawi.h`). It starts at the frame buffer's first byte. After a
flip the back buffer can be the page at offset 0.

| Lock of that page | Row -1 | Row -2 |
|---|---|---|
| without NOSYSLOCK, the driver's mapping | reads | reads |
| with NOSYSLOCK, DirectDraw's | reads | **faults** |

(1024x768x32, 4,096 bytes a row.) In front of DirectDraw's mapping is the end of its own heap: one page that
can be read, then reserved ones. So the fault needs more than 4,096 bytes above the picture: row -2 from
2,049 bytes a row on. At 1024x768 in 16 bpp the two rows just fit. Not tried in the game.

The mapping is DirectDraw's for every driver. Whether the game crashes with another vendor's was not tried.

## Killed

- Video memory or main memory running out: 2 GB free at the crash.
- A copy of the picture made by the HAL, the depth buffer, the frame buffer's own mapping: each was
  thought to be the address at some point, and each lies elsewhere.
- **The HAL answering the lock with its own address** (`51aeaa013`, taken out again). A log in the HAL shows it
  answering `82653000`; the program still gets `8B16D000`. DirectDraw translates any address in video
  memory after the HAL's answer.
- **Pages in front of DirectDraw's mapping from ring 3**: `VirtualAlloc` refuses, reserving or only committing.

## What is left

1. **A mapping of the driver's own with room in front, by the mini-VDD**: reserve, a few zero pages, then the
   first pages of video memory. The HAL answers a READONLY lock of such a page with it. DirectDraw leaves an
   address outside its video memory alone: the HAL's copy for Direct3D's screen lock is one, and arrives. Ring 0, in
   the one mini-VDD of every family.
2. The mini-VDD commits the reserved pages at the end of DirectDraw's heap. Less work, but they are
   DirectDraw's.

Files: [`../probe/nfs-porsche-veyk4n-2027-01-01/`](../probe/nfs-porsche-veyk4n-2027-01-01/).
