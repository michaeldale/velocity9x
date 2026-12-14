# 1366x768 on QEMU's DISPI: XRES only in multiples of 8, so the row pads to 1368 (2026-12-15)

Phase 1 of [docs/plans/vm-family.md](../plans/vm-family.md). Follows
[2026-12-14-vm-phase1-register-modes.md](2026-12-14-vm-phase1-register-modes.md),
where 1366x768 was published but not taken on QEMU `-vga vmware`.
Evidence: [vm-phase1-2026-12-14/](../probe/vm-phase1-2026-12-14/) (the
`xres` and `padded` files).

## Measured: what XRES takes

`V9XVMS` (now with the probe below) on QEMU 11.1 `-vga std`, desktop at
1024x768x16 on DISPI. Each width was written to XRES, read back, and the
saved value written back; QEMU applies XRES only at the next ENABLE, so the
desktop did not change.

| Written | Read back |
| --- | --- |
| 1360 (550h) | 550h, taken |
| 1364 (554h) | 550h, refused |
| 1366 (556h) | 550h, refused |
| 1367 (557h) | 550h, refused |
| 1368 (558h) | 558h, taken |

So QEMU's DISPI takes an XRES only in multiples of 8. This replaces the
"recalled, not checked" guess in the Phase 1 record.

One thing not explained: each refused write read back 550h, the earlier
taken width, although the saved 400h was written back between attempts.
`XResRestored` at the end read 400h. Not needed for the fix; recorded.

## The fix

- `v9x_vm_dispi_scan_width` (`vm_policy.c`, host-tested): the next multiple
  of 8. The DISPI mode set programs XRES and the virtual width with it.
- The 1366 rows' pitch pads to 1368 pixels: 2736 bytes at 16 bpp, 5472 at
  32 bpp. The host test's packed-pitch rule is now "width rounded up to 8
  pixels, times bytes per pixel", which changes no other family's row (all
  their widths are multiples of 8).
- That pitch is whole doublewords at 8 bpp as well (1368), so 1366x768x8
  joins the table (mode 030Eh, after 1280x1024x8). The family now has 43
  modes.
- SVGA II locks the padded pitch and scans 1366: no change to its path.

## Results

QEMU 11.1 `-vga std`, V9XDISP.DRV deployed by WININIT (hash verified):

| Mode | VmSetWidth | VmSetPitch | GDI width | Scanout |
| --- | --- | --- | --- | --- |
| 1366x768x16 | 1368 | 2736 | 1366 | 1368x768 |
| 1366x768x32 | 1368 | 5472 | 1366 | 1368x768 |
| 1366x768x8 | 1368 | 1368 | 1366 | 1368x768 |

In all three screendumps, columns 1366 and 1367 are solid black from top
to bottom (every 8th row sampled), and 1364-1365 carry the desktop's teal
and the taskbar's grey. So the picture is right, with two blank columns at
the right edge.

VMware 26 (SVGA II), same driver:

| Mode | VmSetWidth | VmSetPitch | Host capture |
| --- | --- | --- | --- |
| 1366x768x16 | 1366 | 2736 | 1366x768 |
| 1366x768x32 | 1366 | 5472 | 1366x768 |
| 1366x768x8 | 1366 | 1368 | [1366x768, no skew](../probe/vm-phase1-2026-12-14/vmware-1366x768x8-padded-host.png) |

The 1366x768x8 switch worked on both hosts although the installed registry
predates the row (no `MODES\8\1366,768` key there). A fresh install gets
the key from the INF.

Not re-run here: `-vga vmware`, which takes the same DISPI path.

## Gates

`build-host` (with the scan-width test), `check-tree` and `run-checks`
passed.
