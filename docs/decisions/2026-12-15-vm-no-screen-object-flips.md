# VMware flips through screen object 2 are not flips: not built

Date: 2026-12-15. Plan: [vm family](../plans/vm-family.md), Phase 3.
Evidence: the pinned `svga_reg.h` (Mesa, revision 32552010d1e0), read
before any code. **Nothing was measured;** this records why nothing was
built.

## The question

On VMware's SVGA II, DirectDraw presents by its own copy because the
adapter has no display-start register
([record](2026-12-15-vm-dispi-flips.md)). The plan named screen
object 2 (`SVGA_FIFO_CAP_SCREEN_OBJECT_2`, which VMware 26 offers, FIFO
caps `77Fh`) as the way to flip there.

## What svga_reg.h says

- **The backing store is off limits.** On `SVGAScreenObject`, "Added
  with SVGA_FIFO_CAP_SCREEN_OBJECT_2 are required fields of a
  SVGAGuestPtr that is used to back the screen contents. This memory
  must come from the GFB. The guest is not allowed to access the memory
  and doing so will have undefined results."
- **Pixels reach a screen by blit.** `SVGA_CMD_BLIT_GMRFB_TO_SCREEN` is
  "a guest-to-host blit ... copy a rectangular region of pixels from the
  current GMRFB to one or more Screen Objects", writing the screen's
  "base layer".
- **Screen objects replace the old registers.** They "can be used to
  fully replace the functionality provided by the framebuffer registers".
  The base layer is the host's.
- **True colour only.** Per `SVGA_CMD_UPDATE`'s note, screen objects
  support true-colour formats only, so 8 bpp would keep the legacy path.

## What follows

1. **A flip is a copy.** Moving a screen's backing store to a back
   buffer the guest drew into breaks the access rule above. The sanctioned
   route is a full-frame `BLIT_GMRFB_TO_SCREEN` from the back buffer,
   which is what DirectDraw's present already is, done by the host instead
   of the CPU. Host copies measured slower than CPU copies on this VMware
   ([GDI copies](2026-12-15-vm-fifo-copies-slower-than-cpu.md): 256x256
   at 16 bpp, 53 against 19 us).
2. **The desktop would move too.** With the screen's base layer the
   host's, GDI's CPU drawing reaches the screen only by explicit blits:
   one per GDI change, the per-call update Decision 2 rejected in favour
   of traces ([record](2026-12-15-vm-svga-fifo-and-traces.md)).
3. **The only possible gain is untested.** It would be tear-free
   presentation, if the host applies a blit atomically. Nothing measured
   shows DirectDraw's copy tearing on VMware.

**Correction, later on 2026-12-15:** DirectDraw's present is not a copy.
When the driver declines a flip it exchanges the buffers' addresses and
copies nothing, so VMware showed every other frame
([issue](../issues/2026-12-15-declined-flips-show-every-other-frame.md)).
The SVGA3D engine now copies the frame itself. Point 1 compared a screen
object's blit with a copy that was not being made.

## Decided

VMware flips stay declined: DirectDraw presents by its copy, and screen
objects are not used. Phase 5 (SVGA3D) has its own presentation model
(surfaces and screen targets). If that path is built, it is where
presentation is reconsidered. Revisit before then only if tearing is
seen on VMware.
