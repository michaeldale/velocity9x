# QEMU's standard VGA moves from vbe to vm; vbe names no card (2026-12-15)

Phase 1 of [docs/plans/vm-family.md](../plans/vm-family.md), second slice.
Follows [2026-12-14-vm-phase1-register-modes.md](2026-12-14-vm-phase1-register-modes.md).
Evidence: [vm-phase1-2026-12-14/](../probe/vm-phase1-2026-12-14/) (the
`qemu-std` files).

## Why

The plan moves 1234:1111 into `vm` (Michael, 2026-12-14). Asked on
2026-12-15 whether it is worth it, the case was:

- DirectDraw flips on QEMU std. On `vbe`, a flip writes S3-style CRTC
  display-start registers, which QEMU's DISPI is not known to follow (not
  measured). DISPI's Y offset is measured to move the scanout (Phase 0).
  Using it from `vbe` would put QEMU-specific code into the family that
  names no chip; in `vm` it sits beside the DISPI mode set (Phase 3).
- `vbe` becomes only the class-code fallback, which its comments always
  said it was.

The cost: QEMU std users move to `vm` on their next update. That path has
to be on the release checks before 1.8.0 ships.

## What changed

- **`ClassOnly` chips** (`scripts/lib/family.ps1`, documented in
  `docs/specifications/family-manifest.md`). A chip with ids 0000:0000
  that claims no PCI id. It keeps the family's modes, objects, symbols and
  strings, and gets no INF model line, install or registry section,
  backend registry row or release hardware id
  (`Get-V9xFamilyPciChips`, `Get-V9xFamilyPciEntries`). The family must
  have an `Inf.ManualSelect` `CompatibleId`. A family still needs at least
  one chip.
- **`vbe`**: its chip is now `generic`, ClassOnly. The INF's only model is
  the `PCI\CC_0300` line. The 16-bit device entry is 0000:0000, so the PCI
  scan always misses and the family runs as on any unnamed card
  (`pci_match_optional`). The policy backend accepts no id.
- **`vm`**: chip `bochs`, 1234:1111 with SUBSYS 1AF4:1100, DISPI only,
  frame buffer at BAR0. The registry row moved: `1234:1111 ->
  v9x_vm_backend`.
- **Host matrix** (`tests/host/test_family_matrix.c`): a ClassOnly chip
  must resolve to no backend. The mode-layout check skips it, so `vbe`'s
  mode table is no longer layout-checked there.
- **Package text**: INSTALL.TXT step 6 for a family with no PCI chip names
  the class model. The floppy text has the same branch, but it is
  unexercised: the floppy build stops first on the S3 disk being
  2,799,061 bytes, over a 1.44 MB disk, which floppy capacity no longer
  constrains.
- **Updater**: unchanged. `v9x_release_family_for` already moves a card
  off `vbe` when another family's HardwareIds list its id.

## Measured: QEMU 11.1 `-vga std`

The Phase 1 overlay (`build/qemu-vm/vm-phase1.qcow2`), which held the old
Stage 1 `vbe` install on the std devnode.

- Before the update, that devnode's `V9XDISP.DRV` was the first `vm` build
  (the 15AD:0405 install had replaced it). That build named no 1234:1111,
  so Windows reported the display settings wrong and came up at 640x480x4.
- Device Manager, Update Driver, Have Disk on the new package offered
  "Velocity9x QEMU standard VGA". After the install and a cold start
  (shutdown, a new QEMU process): `VendorId=1234 DeviceId=1111`,
  `VmInterface=dispi`, DISPI B0C5, no I/O BAR, 16 MiB,
  `Stage=enable-ok`, `Aperture=m=2 bar=0 pci=1 b=fd000000`.
- `V9XMSW /set` and monitor screendumps:

| Mode | VmSetWidth | VmSetPitch | Scanout |
| --- | --- | --- | --- |
| 1024x768x16 (boot) | 1024 | 2048 | 1024x768 |
| 1280x1024x32 | 1280 | 5120 | [1280x1024, correct](../probe/vm-phase1-2026-12-14/qemu-std-1280x1024x32-screendump.png) |
| 1920x1080x16 | 1920 | 3840 | 1920x1080 |
| 800x600x8 | 800 | 800 | 800x600 |
| 1024x768x16 | 1024 | 2048 | 1024x768 |

## Gates

`build-host`, `check-tree` and `run-checks` passed. `vbe` and `vm`
packages built; the `vbe` INF's Models section is the one `CC_0300` line.

## Not checked

- `vbe` on a real card after the change. Its only difference there is the
  device entry's ids (now 0000:0000, which could not have matched a real
  card anyway) and the INF losing the 1234:1111 line.
- 1366x768 on DISPI (refused on `-vga vmware`, not tried here), a DOS box
  round trip, flips.
