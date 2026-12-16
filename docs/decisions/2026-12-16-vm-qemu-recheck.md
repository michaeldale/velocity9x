# QEMU after the VMware 3D work: nothing changed, on either adapter

Date: 2026-12-16. Plan: [vm family](../plans/vm-family.md).
Machine: QEMU 11 on the dev PC, the Windows 98 SE release-check guest, 128
MiB, boots 43 and 44. Driver: the vm package at `0c2fd398`. The probes were
built as `6009789b-dirty`, the same source before its commit. Evidence:
[vm-qemu-recheck-2026-12-16](../probe/vm-qemu-recheck-2026-12-16/).

## Question

The SVGA3D engine, its guest-RAM heap and DirectX 8 and 9 went into the vm
family after its last QEMU run (1.8.0). QEMU has no 3D. Its `-vga vmware`
adapter has the same PCI id as VMware's, so the driver must tell the two
apart by what they offer.

## Results

| Check | `-vga std` (1234:1111) | `-vga vmware` (15AD:0405) |
| --- | --- | --- |
| Interface | DISPI | DISPI (SVGA caps `E3h`) |
| 3D, FIFO, RAM pool | off, 0 bytes | off, 0 bytes |
| V9XD32, V9XGLP, V9XGLIDP, V9XWPRS, V9XFBCMP at 16 bpp | PASS | PASS |
| The same at 32 bpp | PASS | not run |
| V9XDDP: flips handled, declined | 23, 0 | 23, 0 |
| Flip pages in QEMU's own screendumps | solid red, solid blue | solid red, solid blue |

- On `-vga std` no verdict changed from 1.8.0's checks
  (`run-release-checks.ps1 -Machine qemustd`).
- Flips on `-vga vmware` had not been run before
  ([the flip record](2026-12-15-vm-dispi-flips.md) left it open). They work.
- `-vga vmware` ran on a throwaway copy of the disk (`snapshot=on`).

## Not known

- DirectX 8 and 9 programs on QEMU: the guest has DirectX 6.1, and there is
  no 3D engine for them to reach.
- 32 bpp on `-vga vmware`, 1366x768 there, and VirtualBox.
