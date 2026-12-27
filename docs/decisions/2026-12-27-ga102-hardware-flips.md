# The RTX 3080 flips through the VGA display start

Date: 2026-12-27
Machine: M-Y594FB (remote help), GeForce RTX 3080 `10DE:2216`, desktop
1024x768x32. [Plan](../plans/nvidia-ga102-rtx3080.md), Phase 4.

**It works, with the registers the GT218 uses.** No window channel is
needed for flips in the modes the VBE sets.

## The BIOS does not offer it

VBE 4F07 goes through the table at C000:36E6 to C000:7D92, which returns
014Fh, not supported; so does 4F06. The writer at C000:86AB (CR0C, CR0D,
CR35, CR34) and the reader at C000:8689 have no caller and no pointer to
them in the 62,464 bytes read. The int 10h entry still opens the extended
registers with CR3F = 57h (C000:1511).

The head is the BIOS's, scanning out through the VGA path: 6254E8h reads
803h, as 6194E8h does on the GT218
([its record](2026-11-16-gt218-flips-through-vga-crtc.md)).

## The registers move the picture

`V9XGAFL.EXE` (`tools/diag/ga102_start_probe_win32.c`), boot 11, the owner
at the monitor. Each start was held 8 seconds and undone:

| Written | Registers | Expected | Read back |
|---|---|---|---|
| 0C000h dwords | CR0C | up 48 rows | 0C000h |
| 020000h dwords | CR35 | up 128 rows | 020000h |

The owner: "The picture jumped up twice. It was clean. Desktop is normal
again now." The two distances were not measured on the monitor. CR3F read
0, and 3 once 57h was written, as on the GT218. The VGA status port showed
61 retraces in a second. CR34 (starts of 64 MiB and up) was written as 0
only, and nothing in this card's 16 MiB needs more.

## In the driver

The RTX 3080's row claims `FLIP`, and the HAL flips it with the GT218's
function. That applies where the page is in video memory: the mode Windows
started in, or a mode for which the RAM has no room. Every other mode stays a
[copied one](2026-12-27-copied-modes-for-cards-without-flips.md), although
the card could flip there. The CPU reads this card's memory at about 1 us a
dword, and Road Rash was "incredibly low" in frame rate with its frames
there and smooth with them in system memory.

Boot 12, build `flip1` (dirty), `V9XFRNT` in the desktop's own mode,
1024x768x32: 101 of 101 flips handled in 1.675 s, 60.3 a second, so they
are paced by the retrace; none declined, no error from any call of either
grid. The owner saw
both pictures, the second with its white bar, steady, "Nothing shifted and
nothing was missing". That second picture is on the page the flips moved
to, 3 MiB into the memory. Between them the 101 flips themselves showed as
fast flicker, the other page being empty.

The mouse froze for a few seconds after that run, while `V9XBLTX`, which
reads video memory back by the CPU, ran behind the desktop. The same
pictures with nothing after them: 101 flips in 1.659 s and no freeze.

`V9XBLTX` afterwards: 68 fills and copies, no wrong byte.

Evidence: [ga102-hardware-flips-2026-12-27](../probe/ga102-hardware-flips-2026-12-27/).

## Not known

- Whether the start is latched at the retrace or applied at once, which
  would tear. The driver waits for the retrace between flips either way.
- A game in the desktop's own mode: none was run. One that reads its back
  buffer there will be slow.
- The 8 bpp desktop, 800x600 and 1920x1080: not flipped here.
- Any other RTX 3080.

The owner also played Disney's Hercules on boot 11, "Menu and gameplay all
good". The HAL's counters did not change over it (no flip, blit or lock), so
it says nothing about flips.
