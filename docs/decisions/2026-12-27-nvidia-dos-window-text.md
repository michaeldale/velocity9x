# NVIDIA's BIOS writes no text in a DOS window without its CR91

Date: 2026-12-27
Machine: M-Y594FB (remote help, GitHub issue 89), GeForce RTX 3080
`10DE:2216`, desktop 1920x1080x32, the nvidia driver.
Issue: [the DOS window and full-screen DOS](../issues/2026-12-27-rtx3080-dos-window-and-full-screen-dos.md).

**Fixed.** The mini-VDD answers one register read for a windowed DOS box,
and the owner sees every character in its normal colour.

## What was wrong

A command prompt showed `C:\WINDOWS\Deskto` and hid what was typed. The
letters it did show were dark grey (54h), not light grey. `V9XFBCMP` found no
pixel that differed between the shadow and the frame buffer away from the
cursor, so the picture was what Windows had drawn: the text cells themselves
were wrong.

`V9XDTXT.EXE` (`tools/diag/dos_text_check.c`) writes text each way a DOS
program can and reads the cells back. In a window on the RTX 3080:

| Written with | Before | After the fix, and on a VMware guest |
|---|---|---|
| memory at B800h | `M`, colour 1F | the same |
| INT 10h AH=0Eh, `X`, `YZ` | nothing | `XYZ`, 07 |
| INT 10h AH=09h, `NNN` in 1E | nothing | `NNN`, 1E |
| INT 10h AH=08h, read a cell | AX as it came, 084Eh | 1E4Eh |
| DOS, five letters | the first four | five |
| DOS, one letter | nothing | the letter |

Two effects follow. DOS writes a string itself but for the last character,
which goes through INT 10h and was lost. The scroll colour is what AH=08h
returns in AH, and AH came back as the function number, 08h: dark grey.

## Why

Before every text call the BIOS looks the current mode up in a table
(C000:17C5, table at C000:A9CF). The key for a text mode is built from the
BIOS data area's mode and CR91 bits 2:1, the text height: mode 3 matches
only at 2, 400 lines. No match, and the call returns having done nothing.

The main VDD keeps a virtual VGA for a windowed box and has no CR91 in it.
Read by the test program: 0 in the window, 04h in full screen, 05h on the
desktop.

The GT 630's BIOS has the same lookup at C000:1B65 with the same register
and mask, so it is expected to have the fault. That PC has not been tried.

## The fix

`MiniVDD_NvVirtualCrtcIn` in `src/minivdd32/loader.asm`, hooked as
VIRTUALIZE_CRTC_IN: CR91 reads 04h in a virtual VGA, and every other
register is left to the main VDD. Microsoft's S3 mini-VDD answers its own
BIOS's registers through the same hook (98DDK `S3MINI.ASM`). A constant is
enough because the INT 10h guard keeps a windowed box in its 400-line text
mode.

The nvidia family's mini-VDD always has it. The `vbe` family's, which runs
on any card, installs the hook only when the BIOS at C0000h is NVIDIA's: its
image header names the vendor, 10DEh. The BIOS is asked and not PCI, because
the BIOS is what reads CR91.

## Checked

- VMware guest with the nvidia mini-VDD (boot 101): CR91 reads 04h in a
  window, text as before.
- RTX 3080, boot 21: the table's last column, and the owner: "All good now,
  no missing characters. Colors seem normal."
- The same build cured KGEN in full screen, which had been garbled and had
  left the desktop fuzzy: one run, right on screen and after. The link is
  likely, not proven; [the issue](../issues/2026-12-27-rtx3080-dos-window-and-full-screen-dos.md)
  has it.
- The `vbe` package, same day. VMware guest, boot 104: CR91 still reads 0 in
  a window, so the hook stays out on another maker's BIOS, and text is right.
  RTX 3080, boot 23, all three installed files checked by hash: the owner
  says the test's letters "look right" and the MS-DOS prompt is fine "both in
  window and full screen". The report file fetched then equals the nvidia
  run's, and could be that run's, so it is not counted. `vbe` was never
  watched failing on this card before the fix.
- `run-checks` passed, for both builds.

Evidence: `docs/probe/dos-rtx3080-2026-12-27/`, `window-*.txt`.
