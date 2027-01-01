# Need for Speed Porsche crashes in a race: it reads above the back buffer

Date: 2027-01-01. Status: fixed; the owner raced Auvergne twice without a crash.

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

- **The HAL answering with an address outside video memory**: the mini-VDD mapped the first 32 MiB again with
  64 KiB in front, and the HAL answered with that. A marker shows it did; the program still got DirectDraw's. This
  record had said that such an address is left alone, from the lock of the screen, which has no second mapping.
- **Writing the address into the surface** (`fpAliasedVidMem`): the lock works it out afresh.

## The cure

DirectDraw makes its mapping in shared address space, in the first free range that holds it: with the 32 MiB
there, it began where they ended, and the fault was gone by that alone. So the mini-VDD now looks for that range
(reserve 256 MiB, note the address, give it back) and puts 64 KiB of zeroed memory at its start
(`V9XMINI_FN_HEADROOM`). The 16-bit driver asks for it when it describes its video memory, which is before
DirectDraw maps it. Asked again, the memory moves, unless a mapping stands right behind it.

LOCKGD, twice on each PC, after all the DirectDraw sessions of the release checks:

| | Before | With the cure |
|---|---|---|
| HD 5450 | 2 locks fault | 0; the 64 KiB end at `8B199000`, where the mapping begins |
| t630 | 2 locks fault | 0; the same at `8F4FE000` |

Release checks on both: no verdict changed.

M-VEYK4N runs it since boot 401 (`9cc08aca9`): LOCKGD has no fault there, the 64 KiB end at `83325000`. Its
owner raced Auvergne twice without a crash: "Before I couldn't drive Auvergne to the end." Two races on one
map; the crash came at random places.

Nothing promises that order. Where the mapping lands elsewhere, the game crashes as before and nothing is
worse.

**2027-01-02, on an Intel card**: the i5-4570 (HD 4600) with `273843f47`, after four starts with the same change in
another session's build. LOCKGD: no fault. But what lies in front there is not the 64 KiB. DirectDraw maps every memory
range of a card, and LOCKGD now prints its list (`DDRAWI_DIRECTDRAW_GBL` + 5E4h):

| PC | Right before the view of the frame buffer |
|---|---|
| i5-4570, this start | the register BAR, `F7800000`, 4 MiB at `83116000`, which DirectDraw maps just before |
| t630 | the 64 KiB; the registers are mapped after the frame buffer, elsewhere |
| HD 5450 | the 64 KiB; the same |

So **on that PC the change does not do what it does on the Radeons**: the read lands in the last rows of the
register BAR, and did before the change whenever the two lie so. On Haswell the BAR's upper half should be
the GTT's page table, plain to read; neither that nor a side effect was measured. The place also varies: in
`V9XALIAS`'s runs on the same PC the view began at `940C1000`, `94C56000` and elsewhere, away from the registers, and
what was in front of it then was not looked at. Any card whose registers DirectDraw lists before its frame buffer can
be like this one.

Release checks: no verdict changed, there and on the t630.

Not run: Windows 95, NVIDIA, Matrox, S3, SiS, 3dfx and VMware.

Files: [`../probe/nfs-porsche-veyk4n-2027-01-01/`](../probe/nfs-porsche-veyk4n-2027-01-01/).
