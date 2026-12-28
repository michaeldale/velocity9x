# RTX 3080: a DOS window draws wrongly, and a full-screen DOS program leaves the desktop fuzzy

**Status: fixed on the card, all three: the window, KGEN, and the second trip
to full screen (2026-12-28, at the end). KGEN's picture sits off centre in plain
MS-DOS too, which is not the driver's doing.** Reported by the owner of
M-Y594FB in the remote-help chat, 2026-12-27 (GitHub issue 89).

Machine: GeForce RTX 3080 `10DE:2216`, the nvidia driver with frames copied
at the flip and hardware flips in the desktop's own mode, desktop
1920x1080x32.

## What they reported

1. **DOS window.** A command prompt window shows `C:\WINDOWS\Deskto`, the
   last letter missing. Anything typed in it is invisible.
2. **Full-screen DOS.** KGEN, a Genesis emulator, running Ultimate Mortal
   Kombat 3: the display is garbled when it goes full screen. After it
   exits, the desktop stays wrong: "not completely corrupted, more like
   everything is super fuzzy".

They rank both below 3D.

Beside these, in Windows: Mortal Kombat Trilogy works. Mortal Kombat 4 and
Disney's Tarzan run in a window but not full screen; the owner thinks they
want Direct3D or Glide. Not looked at.

## The DOS window: fixed 2026-12-27

The card's BIOS looks its text mode up by a private register, CR91, that a
windowed DOS box's virtual VGA does not have, and then writes nothing. The
mini-VDD answers that read now. Measured before and after on the card, and
the owner sees every character:
[the record](../decisions/2026-12-27-nvidia-dos-window-text.md).

## Full screen: what is known

- A full-screen text prompt is right, but for the colours carried over from
  the window (fixed with it). The owner calls the desktop after it sharp, and
  its display registers are the ones from before, but for CR22, a read-back
  latch (`docs/probe/dos-rtx3080-2026-12-27/`, `crtc-*.ini`, `heads-*.ini`).
- While KGEN was open the display head's timing was no longer the monitor's
  1920x1080 (2200x1125 at 148.5 MHz) but 640x480 (800x525 at 25.18 MHz), with
  a 738x414 picture scaled into it. A text prompt had left the timing alone.
  If that timing were kept on the way back, a 1920x1080 desktop would be
  scaled down to 640x480, which would look fuzzy. Not shown: that run ended
  in a black screen with a few blue rectangles after KGEN was closed, and a
  hard reset. The register tool was reading the card during it and may have
  caused that.

- **With the DOS window fix (boot 21) KGEN is right.** One run, nothing
  reading the card meanwhile. The owner: "it showed normal display this time,
  not garbled", and the desktop after it "was and is sharp and normal". The
  display head is back at the 1920x1080 timing, every register of it as
  before; the CRTC registers too, but for CR20 and CR22; `V9XFBCMP` finds the
  screen equal to the shadow (`*-after-kgen-fixed.ini`).
- Why the same fix cured it is not proven. KGEN starts from a windowed box
  (`RUN.BAT`), so the BIOS text calls it makes there were failing too. Before
  the fix it was wrong on both runs. Its registers during a good run were not
  read, and the fuzzy desktop's never were.

## Not ours: the picture is off centre

In that good run the picture sat too high: "the top (say 5%) part of the
screen was cropped". In MS-DOS mode, without our driver, the owner saw the
"same behavior", described there as shifted to the top left and filling
90-95% of the screen. So the card's BIOS, or KGEN itself, places it.
Nothing was measured in that mode. Left alone.

## First leads, from before any of this

- The window: a `vbe` install on QEMU once drew a DOS box's prompt outside
  its window ([2026-12-15](2026-12-15-vm-dos-box-text-without-glyphs.md),
  "today's vbe"), and it was not followed up. Whether `vbe` on this card
  shows the owner's fault would tell whether it is the nvidia driver's.
- The fuzzy desktop: full-screen DOS sets a VGA mode through the video BIOS.
  A display scaler left set on the way back would blur the picture. The
  registers before and after a full-screen DOS box would show it.

## 2026-12-28: garbled on the second trip to full screen

The owner, on boot 41 (the tree of `a731a36b7`): a command prompt taken full
screen, back to a window and full screen again with Alt+Enter "seems
corrupted while in the full screen". Back in a window, the prompt and the
desktop are right. The first trip is right. Their photo on GitHub issue 89
shows a black screen with the cursor where the prompt ends and one stray
block: the text is there and its letters are not.

### Cause: the font is loaded once and lost on the desktop

`V9XFONT.EXE 2 45 1`, run by the owner on boot 47, reads the VGA font plane
every two seconds across the trips
([readings](../probe/dos-rtx3080-2026-12-27/font-two-trips-before.txt)).
`Letters` counts the characters 21h to 7Eh with any dot set, 94 in all:

| When | Letters | Text, sequencer, graphics registers |
|---|---|---|
| full screen, first trip | 94 | |
| full screen, second trip | 2 | as on the first |
| after INT 10h AX=1104h from the box | 94 | as on the first |

The owner saw the garbled letters become readable at the last step. In the
window between trips the plane reads all ones, before the fix and after.

The held mode set loads the font on the first trip
([2026-12-23](2026-12-15-vm-dos-box-text-without-glyphs.md)) and is used up
by it. The desktop's mode leaves other bytes in the font's memory, and the
main VDD does not put the font back on this card. An HD 4600 (i5-4570) and
the VMware guest hold all 94 on both trips without help.

### Fix

`V9xMini_Nv_Load_Font` in `src/minivdd32/loader.asm`: when a DOS box gets the
screen and no mode set is held for it, the mini-VDD has the BIOS load the ROM
font of the box's text height (AX=1101h, 1102h or 1104h), which leaves the
mode, rows and cursor alone. It runs where the CR91 answer does: the `nvidia`
family, and `vbe` when the BIOS is NVIDIA's.

RTX 3080, boot 48, nine of nine files by hash, the checker's own reload off:
94 letters on both trips
([readings](../probe/dos-rtx3080-2026-12-27/font-two-trips-after.txt)). The
owner, of a command prompt too: "letters are readable at all times and the
desktop is fine afterwards". The VMware guest with the `nvidia` mini-VDD
(boot 107) does two trips as before.

Not checked: 50-line and 8x14 text, any other NVIDIA card, and `vbe` on this
one. A font that a program loads itself is still lost on the way back.
