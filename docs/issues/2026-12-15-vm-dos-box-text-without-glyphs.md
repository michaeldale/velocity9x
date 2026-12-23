# Full-screen DOS text shows the cursor but no characters on the vm family (2026-12-15)

**Status: fixed 2026-12-23** (last section). Not vm-specific: today's vbe shows the same (control below). Found during the Phase 1 DOS box round trip
([2026-12-15-vm-dos-box-round-trip.md](../decisions/2026-12-15-vm-dos-box-round-trip.md)).

## What happens

A windowed `COMMAND.COM /C CHOICE /T:Y,40 Waiting` is switched to full
screen by its toolbar button. The host then shows VGA text mode (720x400):
a black screen with the text cursor where the `Waiting[Y,N]?` prompt
ends, and no characters. The cursor is white, so the attribute and palette
path works. What is missing is the glyphs, which come from the VGA font
in plane 2.

- VMware 26, SVGA II, with `leave_mode`:
  [capture](../probe/vm-phase1-2026-12-14/vmware-dos-fullscreen-fixed-host.png).
- QEMU 11.1 `-vga std`, DISPI: the same picture with and without
  `leave_mode` (the two screendumps are byte-identical):
  [capture](../probe/vm-phase1-2026-12-14/qemu-std-dos-fullscreen-screendump.png).

The round trip itself works: the box exits after its timeout, the desktop
comes back at its mode, and a later mode switch works.

## Not known

- Whether this is new with the vm family. The obvious control, the Stage 1
  QEMU snapshot's `vbe` driver, is from August and cannot draw the desktop
  (vertical stripes), so it was no control. A current `vbe` install on QEMU
  std, or the s3 family's 86Box guest, would be.
- The cause. The leading guess: the VDD saves the VGA font when it sees
  the system VM leave text mode through INT 10h, and restores it on the way
  back. The vm family sets its mode by registers, so that save may never
  happen. Not checked against the DDK or traced. Other guesses: our desktop
  overwriting plane 2 (but that would show noise, not blank glyphs), or the
  DOS VM's own virtual font never being loaded while windowed.
- Whether a DOS box started full screen (no windowed stage) shows text.

## 2026-12-15: the control, today's vbe

The same QEMU std devnode (Phase 1 overlay), switched to today's `vbe`
package by Have Disk. Its only model is the `PCI\CC_0300` one, which
Windows ranks below the installed `vm` driver; it warned of that, and was
told to go ahead. After a cold start: `Stage=enable-ok`,
`VendorId=unclaimed`, `PciVendorId=1234`, `PciDeviceId=1111` (the ClassOnly
chip as designed, [V9XHW](../probe/vm-phase1-2026-12-14/V9XHW-qemu-std-vbe-classonly.INI)).
`vbe` sets its modes through VBE 4F02h, not registers.

Same steps, same result: full screen at 720x400 showed the cursor at the end
of the prompt and no characters
([capture](../probe/vm-phase1-2026-12-14/qemu-std-vbe-dos-fullscreen-screendump.png)),
and the box's exit returned the desktop at 1024x768.

**So this is not new with the vm family, and it is not the register mode
set.** The INT 10h guess above is weakened accordingly: `vbe` goes through
4F02h and shows the same.

A second thing `vbe` showed and `vm` did not: in the windowed DOS box, the
prompt `Waiting[Y,N]?` was drawn at the top left of the screen, outside the
box's window, and the window itself stayed black
([capture](../probe/vm-phase1-2026-12-14/qemu-std-vbe-dos-windowed-screendump.png)).
Under `vm` the prompt was inside the window. Not followed up; noted for the
`vbe` owner.

The devnode was put back on `vm` afterwards.

## Next

1. The s3 family on 86Box, the guest where the 2026-11-10 round trip was
   measured, to learn whether real-hardware-style VGA shows glyphs there.
2. Whether a DOS box started full screen (a PIF) shows text.
3. The VDD's font handling in the DDK (`VDD` save/restore of plane 2).

## 2026-12-23: cause and fix

**The letters were late, not lost.** On VMware (`c291c6e8`) a full-screen box
showed no letters
([capture](../probe/dos-box-font-2026-12-23/vmware-old-no-key.png)); one key
press brought them all
([capture](../probe/dos-box-font-2026-12-23/vmware-old-after-a-key.png)).

Cause: our own INT 10h guard in the mini-VDD. While a box is in a window the
guard holds back its text mode set, because the video BIOS would reprogram
the desktop's screen. It ran the held set at the box's first INT 10h in full
screen. That mode set is what loads the text font, so a box that was waiting
and printing nothing never got one. `CHOICE` waits, which is why the first
tests saw no letters at all. The guesses above about the VDD's font save are
not needed to explain it.

Fix (`src/minivdd32/loader.asm`): the mini-VDD now handles
`Set_Device_Focus`. When a VM with a held mode set takes the display focus,
it schedules an event in that VM, and the event runs the set once the VM owns
the screen. If the VM was interrupted inside the video BIOS, or is still in a
window, the set stays held and the first INT 10h runs it as before. The code
is in every package's mini-VDD.

`V9XFONT.EXE` (`scripts/build-dos-font-check.ps1`) waits, then reads the
letter A back from plane 2, without an INT 10h of its own:

| Machine | Before | After |
|---|---|---|
| QEMU std, `vm` | [blank](../probe/dos-box-font-2026-12-23/font-qemu-old.txt) (boot 50) | [A](../probe/dos-box-font-2026-12-23/font-qemu-new.txt) (boot 51) |
| i5-4570, HD 4600, `intel-gma` | [blank](../probe/dos-box-font-2026-12-23/font-hsw-old.txt) (boot 589) | [A](../probe/dos-box-font-2026-12-23/font-hsw-new.txt) (boot 590) |
| VMware 26, `vm` | not run; the captures above | [A](../probe/dos-box-font-2026-12-23/font-vmware-new.txt) (boot 85) |

So the fault was on real hardware too. The box must open in a window for the
check to mean anything: one that opens full screen has its font from the
start. Two i5-4570 runs passed for that reason and were not counted.

Also seen on VMware with the fix: letters with no key press
([capture](../probe/dos-box-font-2026-12-23/vmware-new-no-key.png)), and
again after going back to a window and out once more; a box started full
screen from a PIF shows its text; a mode 13h program draws correctly, both
started in full screen and switched while running
([capture](../probe/dos-box-font-2026-12-23/vmware-new-mode13-switched-while-running.png)).
V9XD32 passes afterwards on VMware and on the i5-4570.

Not checked: any other family or card, Windows 95 and Me, and what the
i5-4570's monitor showed (only its font plane was read).
