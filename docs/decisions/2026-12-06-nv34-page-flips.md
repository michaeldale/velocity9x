# FX 5200 page flips through PCRTC's start address

Date: 2026-12-06
Machine: M-28DFMK, boot 20.
Build: 85a75451 (DRV and HAL renamed in by WININIT; the agent's `reboot`
came back on its own; both hash-match the package).
Plan: [docs/plans/nvidia-nv34.md](../plans/nvidia-nv34.md), Phase 7.
Evidence: [`flips/`](../probe/m-28dfmk-nv34-fx5200-2026-12-06/flips/).

## What the build does

`v9x_nv34_set_display_start` writes PCRTC 600800h, a byte offset into
video memory, as Linux riva_hw.c's SetStartAddress does for every chip
after NV3 and xf86-video-nv's NVAdjustFrame. The row stamps FLIP
(`EngineCaps=00000007`). The vertical blank is the VGA status port's.

## Results

V9XDDP at the 1280x1024x8 desktop (its flip chain runs full screen),
then V9XTRACE and V9XN34MM:

- `Flip20Ms=321`, `FlipMaxMs=18`: twenty flips in 321 ms, about one per
  60 Hz frame, so each waited for a vertical blank.
- V9XTRACE: `FlipHandled=23`, `FlipDeclined=0`, `FlipForcedIdle=0`,
  `EngineIdleTimeouts=0`. `FlipStillDrawing=28330` is the poll count
  while each flip waited for its blank.
- `FlipPixelOk=0`: the known instrument limit. It reads the screen back
  through GDI, which sees its own page and not the scanout once flips are
  real (the RIVA 128, RV280 and SiS 6326 flip records read 0 too).
- PCRTC_START read 0 afterwards: the desktop's start was put back when
  the program left.
- Boot 20 stayed up.

## The owner's report (GitHub 45 and chat, 09:39-09:43Z, on ab444aa0)

"Everything runs fine, except 32bit mode which is laggy." They installed
the Plus! Game Pack and played it, and played Half-Life in software mode.
The 32 bpp lag fits the configuration: no family's GDI arm accelerates
32 bpp (the depth gate), and with write-combining off every pixel the CPU
draws there is an uncached PCI write, twice the bytes of 16 bpp. Not
measured.

## Not measured

- The monitor during the flip chain: whether the scanout follows
  PCRTC_START, and whether it latches at the blank or tears. V9XDDP
  `/hold` holds each colour for 5 s for someone to watch.
- Games that flip.
