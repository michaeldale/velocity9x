# Full-screen DOS text shows the cursor but no characters on the vm family (2026-12-15)

**Status: open.** Found during the Phase 1 DOS box round trip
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

## Next

1. The control: current `vbe` on QEMU std (via `PCI\CC_0300`) and s3 on
   86Box, same steps.
2. If only vm shows it: try loading the font from the driver on the switch
   out (INT 10h AX=1114h in the DOS VM is not ours to call; the mini-VDD's
   PreHiResToVGA or a VDD save call is the place to look).
