# GeForce 9500 GT: SpongeBob draws five striped copies across the screen

Date: 2026-12-01. Status: the bytes are measured, the cause is not yet
confirmed. An experiment is built and waiting for the machine.

Machine: M-KCC008 (Avon1, GitHub issue 30), GeForce 9500 GT G96
`10DE:0640`, `nvidia` package `37ab3647-dirty`. Game: SpongeBob
SquarePants: Operation Krabby Patty
(`C:\Program Files\THQ\SpongeBob SquarePants\Operation Krabby Patty\SpongeBob.exe`).
It works on the HD 2500 in the same PC, by the owner's report. Evidence:
`../probe/g96-spongebob-2026-12-01/`.

## Reported

The owner's photo of the monitor (`owner-monitor-photo-small.png`)
shows the picture five times across, each copy full height, the whole
screen striped horizontally.

## Measured

`sponge-run.ps1`, V9XTRACE snapshot (`V9XSNA.INI`):

- The game sets 640x480 at 8 bpp, pitch 640 (ModeBpp, ModePitch, and the
  agent's `display` verb).
- It flips two pages, at 0 and 0x4B000 (640 x 480 apart).
- It creates no Direct3D context. Each frame it locks the back buffer,
  writes with the CPU, unlocks and flips (the call ring).

**The grab.** The frame grab now handles 8 bpp, writing each palette
index as grey. Grabs of flipped pages show the same five striped copies
as the photo (`grab0-as-shown-640-pitch.png`). So the bytes in video
memory are laid out wrong; the scanout is not at fault.

**Where the period is.** An autocorrelation of the grab's bytes has its
strongest period at 768 bytes (mean difference 15.2, against 25.9 or
more everywhere else except 1). Read back at a 768-byte pitch, the same
bytes are a clean SpongeBob scene (`grab0-read-at-768-pitch.png`). The
game writes its rows 768 bytes apart into pages that are 640 bytes a
row.

**What it is not.** Read as 640x240x16, 320x480x16 or 320x240x32, the
bytes still show five copies, so it is not a depth mismatch.

## Hypothesis, not yet tested

The 9500 GT's VBIOS lists a 768x480x8 mode (VBE 0x162, pitch 768), and
the driver publishes it to DirectDraw (`V9XMODES-boot10.INI`, Row0a). It
follows 640x480x8 in the list. A game that walks the list for an 8 bpp
mode 480 lines tall and keeps the last match would take 768 as its
pitch, then set 640x480. Intel's lists have no 768x480, which would
explain why the HD 2500 is fine.

The experiment is a build that leaves 768x480 out of DirectDraw's list
only; GDI keeps it. If SpongeBob then draws right, the fix is a policy
on which modes DirectDraw is offered.

Not yet checked: what the game reads, whether it is EnumDisplayModes'
width or lPitch, and why it would keep the last match.

## Waiting

The owner powered the PC down for a thunderstorm at 2026-12-01 12:04 UTC.
