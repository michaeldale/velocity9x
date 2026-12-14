# The vm family sets its own modes: VMware SVGA II and QEMU DISPI (2026-12-14)

Phase 1 of [docs/plans/vm-family.md](../plans/vm-family.md), first slice.
Build: the working tree after `fc384d64`, packages built `fc384d64-dirty`.
Evidence: [vm-phase1-2026-12-14/](../probe/vm-phase1-2026-12-14/).

## What changed

- **A `vm` family** (`packaging/families/vm/family.psd1`) for VMware SVGA II
  (15AD:0405, also QEMU `-vga vmware` and VirtualBox VMSVGA) and
  VirtualBox's 80EE:BEEF. 42 modes, 640x480 to 1920x1200 at 8, 16 and
  32 bpp, including 1366x768 at 16 and 32 bpp (its 8 bpp scan line,
  1366 bytes, is not whole doublewords). Engine NONE: the CPU draws.
- **`set_mode`** (`include/velocity9x/hw16.h`, under
  `V9X_HW16_SET_MODE`): a family sets the mode from registers instead of
  VBE 4F02h, on Enable and on a DOS box's return. `enable16.c` calls it
  through `v9x_family_set_mode`, which is the old 4F02h call, unchanged,
  in every family without the define.
- **`load_palette`** (same define): an 8 bpp palette through the family's
  own registers before `palette16.c`'s DAC route.
- `src/chipsets/vm/`: `vm_hw16.c` (the table, the probe, both mode sets,
  aperture and memory size, diagnostics), `vm_policy.c` (which interface,
  host-tested in `tests/host/test_vm.c`), `vm_backend.c`.
- `runtime.asm` (`V9X_VM_FAMILY`): the I/O BAR read and 32-bit SVGA II
  register access, which the 8086-compiled C cannot do.

Which interface: DISPI where the adapter decodes it (QEMU), SVGA II
otherwise (VMware). QEMU's SVGA II shows screen changes only through FIFO
updates, which this family does not send yet; its DISPI path is the VGA
core's, with QEMU's own dirty tracking.

**Not done:** QEMU `-vga std` (1234:1111) stays on `vbe`. The plan moves it
here, but `scripts/lib/family.ps1` refuses a family with no chips, and
1234:1111 is `vbe`'s only one. Moving it means letting `vbe` stand on its
`PCI\CC_0300` model alone. That is a separate change.

## Install

Both guests by Device Manager's Have Disk (VMware: Update Driver over
VMware Tools' `VMX_SVGA`; QEMU: the new-hardware wizard). The INF offered
"Velocity9x VMware SVGA II" on both. The VMware driver's class key, before
the install, is in the evidence folder as JSON. Windows made a new class
key, `Display\0001`; `0000` keeps VMware's values.

The "restart now" Yes did not restart VMware's guest (the agent's
`reboot` did). On QEMU, two boots after the install hung in IO.SYS's
real-mode wait for the BIOS tick count: IRQ0 pending and unmasked in the
PIC, never delivered, even after the monitor's `system_reset`. A fresh
QEMU process booted normally. No Velocity9x code runs at that point.

## Results

### VMware Workstation 26 (SVGA II)

`V9XHW.INI` after each `V9XMSW /set`, and `vmrun captureScreen` from the
host (dummy guest credentials are accepted on this Win98 guest):

| Mode | VmSetWidth | VmSetPitch | Result | Host capture |
| --- | --- | --- | --- | --- |
| 1024x768x16 (boot) | 1024 | 2048 | ok | correct |
| 1366x768x16 | 1366 | 2732 | ok | [correct](../probe/vm-phase1-2026-12-14/vmware-1366x768x16-host.png) |
| 1366x768x32 | 1366 | 5464 | ok | 1366x768 |
| 1920x1080x32 | 1920 | 7680 | ok | 1920x1080 |
| 800x600x8 | 800 | 800 | ok | see below |

`VmInterface=svga2`, I/O base 1070h, `SVGA_ID_2`, caps `FDFFC3E2`, 16 MiB.
Boot record: `Stage=enable-ok`, frame buffer E8000000h (`SVGA_REG_FB_START`),
16 MiB mapped. vmware.log: `SWBScreen: Screen 1 Defined: xywh(0, 0, 1024,
768)`.

`SVGA_REG_PITCHLOCK` holds the row's pitch: 1366 x 2 = 2732 and 1366 x 4 =
5464 read back from `BYTES_PER_LINE`, where VMware left to itself rounds
(5248 for 1310 x 4 in Phase 0).

**8 bpp was a quarter as bright** with the palette on the VGA DAC
([before](../probe/vm-phase1-2026-12-14/vmware-800x600x8-dac-dark-host.png)):
SVGA II's 8 bpp mode reads its own 8-bit palette registers
(`SVGA_PALETTE_BASE`), and the DAC's 6-bit values landed there unscaled.
With `load_palette` writing those registers the colours are right
([after](../probe/vm-phase1-2026-12-14/vmware-800x600x8-palette-host.png)).
The before and after were the same boot sequence with only `V9XDISP.DRV`
changed (deployed by WININIT, hash verified).

### QEMU 11.1 `-vga vmware` (DISPI)

`VmInterface=dispi`, DISPI B0C5, SVGA II present (C110h, `SVGA_ID_2`, caps
E3) but not driven. Frame buffer FD000000h from `SVGA_REG_FB_START`.
Monitor `screendump` after each switch:

| Mode | VmSetWidth | VmSetPitch | Scanout |
| --- | --- | --- | --- |
| 1024x768x16 (boot) | 1024 | 2048 | 1024x768 |
| 1920x1080x32 | 1920 | 7680 | [1920x1080, correct](../probe/vm-phase1-2026-12-14/qemu-vmware-1920x1080x32-screendump.png) |
| 800x600x8 | 800 | 800 | [800x600, correct palette](../probe/vm-phase1-2026-12-14/qemu-vmware-800x600x8-screendump.png) |
| 1366x768x16, x32 | - | - | **not taken**: stays on the previous mode |

The 1366 rows are published (`V9XMODES.INI` Row15 and Row23), and the same
driver sets them on VMware. On QEMU the switch does not happen, and
`V9XHW.INI` keeps the previous mode's values, so the Enable that would have
rewritten it did not complete. The likely cause is set_mode's readback
check refusing: QEMU's DISPI is believed to take only an XRES that is a
multiple of 8 (recalled, not checked against QEMU's source here). Not
fixed in this slice. The options are SVGA II on QEMU once the FIFO is
driven (Phase 2), or a DISPI width rounded to 8 with the row widened to
match.

## Gates

- `build-host.ps1`: passed (with `test_vm.c` and the vm table in
  `test_hw16_modes.c`).
- `check-tree.ps1`: passed (9 families).
- `run-checks.ps1`: passed, after the palette hook.

## Not checked

- A full-screen DOS box and its return (the reset path calls `set_mode`).
  DOS programs are not run through the agent on these guests.
- DirectDraw flips: with no engine the HAL writes VGA CRTC display start,
  which SVGA II does not follow and DISPI is not known to. Phase 3.
- VirtualBox (not installed).
