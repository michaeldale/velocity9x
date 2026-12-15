# The Gen3 hardware cursor may never take a shape: GDI hands colour shapes

Date: 2026-12-15. Status: **open, not measured on Intel.** Found while
building the vm family's host cursor
([record](../decisions/2026-12-15-vm-host-cursor-bypass3.md)).

## What is known

- **The vm family.** It runs the same display layer (`ddi.c`, the DIB
  Engine). There, every SetCursor shape GDI passed was 32x32 with its
  XOR mask at the screen's depth: `VmCursorShape=20202004` at 32 bpp and
  `20201004` at 16 bpp, on VMware 26.
- **The Gen3 check.** `v9x_i9xx_cursor_check` (`i9xx_cursor.c`) refuses
  any shape whose `bits_pixel` is not 1. Such a shape goes to the DIB
  Engine and the overlay stays off.
- **The Gen3 record.** The
  [PR 32 record](../decisions/2026-11-28-pr32-gen3-gdi-cursor-on-main.md)
  shows `HwCursor=on` and says the cursor was not checked by eye. That
  key says the overlay is configured, not that a shape was taken.

## What is not known

Whether the intel-gma build is handed colour shapes too, and so never
shows its overlay. Possible differences:

- the depth (8 bpp may give 1-bit shapes);
- a capability bit that differs between the families;
- whatever the PR's author saw on their netbook.

## To check

1. On the netbook or another Gen3 machine, record the last shape's header
   as the vm family now does (`VmCursorShape`).
2. Look at the frame buffer under the pointer. A DIB Engine arrow there
   means the overlay is not in use.
3. If colour shapes are what arrive: the overlay takes ARGB, so a colour
   shape with no inverting pixel converts at the mode's depth. 8 bpp
   needs the palette.
