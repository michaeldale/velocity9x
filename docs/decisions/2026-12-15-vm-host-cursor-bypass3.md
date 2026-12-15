# The vm family's pointer is the host's: SVGA_CMD_DEFINE_CURSOR and cursor bypass 3 on VMware

Date: 2026-12-15. Plan: [vm family](../plans/vm-family.md), Phase 2, the
pointer. Machine: the VMware Workstation 26.0.1 Win98 SE guest, agent
0.18.0, boots 19 to 21, 1024x768 at 8, 16 and 32 bpp. Build: 67e45130
plus this change (dirty). Evidence:
[`docs/probe/vm-phase2-2026-12-15/`](../probe/vm-phase2-2026-12-15/),
the `vmware-cursor-*` files.

## What changed

- **Entry points.** GDI's SetCursor and MoveCursor go to `vm_hw16.c` in
  the vm family. The plumbing is the Gen3 cursor's: the `dib_thunks.asm`
  thunks, `runtime.asm`'s calls into the DIB Engine, and the hide and
  restore calls in `ddi.c` and `sswitch16.c`. Its gate changed from
  `V9X_INTEL_GMA_FAMILY` to `V9X_HW_CURSOR`, which both families now
  define. The gate passed for every family, including the binary audit
  of the cursor thunks' disabled-state guard.
- **Shape.** The shape goes to the host by `SVGA_CMD_DEFINE_CURSOR`.
- **Position.** It goes through cursor bypass 3: the FIFO's
  `CURSOR_X`/`Y`/`ON` registers, then `CURSOR_COUNT` incremented.
  MoveCursor, which can run at interrupt time, writes only memory.
- **Fallback.** A shape the check refuses goes to the DIB Engine as
  before. Every position goes to the DIB Engine too.
- **Ownership.** The pointer is hidden at Disable and when a full-screen
  DOS box takes the screen. It is defined and shown again afterwards.
- **Whole commands.** The FIFO now writes a whole command or nothing
  (`v9x_vm_fifo_room`, from branch `vm-fifo-copies`). A cursor
  definition is up to 4,256 bytes.
- **Pure policy.** The shape check, the row arithmetic and the mask
  packing are in `vm_policy.c`, with host tests.

## What GDI hands the driver: colour shapes at the screen's depth

The first build took 1-bit shapes only, as the Gen3 cursor does. No
shape was ever taken.

A diagnostics key recording the last CURSORSHAPE header showed why:
`VmCursorShape=20202004` at 32 bpp and `20201004` at 16 bpp. That is
32x32, with 4-byte AND rows and the XOR mask at the screen's own depth
([V9XHW.INI](../probe/vm-phase2-2026-12-15/vmware-cursor-shapes-V9XHW.INI)).
`SVGA_CMD_DEFINE_CURSOR` takes an XOR depth "1 or equal to
BITS_PER_PIXEL" (svga_reg.h), so the shape now goes over as given:

- the AND mask at 1 bit;
- the XOR mask at the shape's depth;
- rows padded to 32 bits, bytes in memory order.

A colour shape left at another depth by a mode change is hidden. It is
not drawn again until GDI sets the next shape, which it did after every
switch here.

## Measured

`vmrun captureScreen` reads the frame buffer, which the host's cursor
never touches. So the pointer was checked in two places:

1. **The frame buffer.** At (500,400) it held the DIB Engine's arrow
   before the change
   ([before](../probe/vm-phase2-2026-12-15/vmware-cursor-fb-before-software.png))
   and nothing after
   ([after](../probe/vm-phase2-2026-12-15/vmware-cursor-fb-after-empty.png)).
   So nothing is drawn into the screen for a trail to come from.
2. **The host's window.** Workstation's UI was opened on the running
   guest and the host screen captured, with the guest pointer placed by
   the agent.

| Case | Host shows |
| --- | --- |
| 16 bpp, arrow at (500,400) | arrow, tip at the hot spot ([16](../probe/vm-phase2-2026-12-15/vmware-cursor-host-arrow-16bpp.png)) |
| 16 bpp, over Notepad's edit area | I-beam drawn inverted over white ([I-beam](../probe/vm-phase2-2026-12-15/vmware-cursor-host-ibeam-16bpp.png)) |
| after switching to 32 bpp | arrow ([32](../probe/vm-phase2-2026-12-15/vmware-cursor-host-arrow-32bpp.png)) |
| full-screen DOS box (CHOICE prompt) | no pointer |
| back from DOS, 32 bpp, (700,600) | I-beam ([after DOS](../probe/vm-phase2-2026-12-15/vmware-cursor-host-ibeam-after-dos-32bpp.png)) |
| after switching to 8 bpp | arrow, black and white from palette indices ([8](../probe/vm-phase2-2026-12-15/vmware-cursor-host-arrow-8bpp.png)) |

The bit and byte order the policy assumed was right at every depth.

## Not checked

- The real mouse. Every position came from the agent's injected moves.
  How the host's own pointer integration (VMware Tools' absolute mouse)
  behaves with it was not looked at.
- An animated cursor, and shapes other than the arrow and I-beam.
- QEMU's SVGA II, which is not driven (it takes DISPI), and VirtualBox.
- Cost: no timing was taken. The software cursor's exclusion work is
  gone for every GDI call, but that was not measured.

## Found in passing

The Gen3 cursor (`cursor16.c`) takes 1-bit shapes only. If the
intel-gma build is handed colour shapes the way this one is, its
overlay never shows. The Gen3 record left the cursor unchecked by eye.
Filed as an
[issue](../issues/2026-12-15-gen3-cursor-may-never-take-a-colour-shape.md);
not measured on Intel.
