# GitHub 44: a GeForce G210 (10DE:0A60) stays at 16 colours on the 1.3.0 nvidia package

Date: 2026-12-05. Status: **fixed in source (branch gt218-g210-0a60);
not run on an 0A60.**
[GitHub issue 44](https://github.com/michaeldale/velocity9x/issues/44),
mesterak6271, Velocity9x 1.3.0.

## Seen

With the `nvidia` package installed, Windows 98 took a long time to boot
and stayed at 16 colours and the default resolution. The reporter's
`V9XDIAG` from that boot:

    V9XBOOT.INI  Stage=fail-hardware-present, DriverInitResult=ok
    V9XHW.INI    (empty)
    V9XENG.INI   Result=skipped-no-driver-answer

The same card under the `vbe` package reached `enable-ok`. Its
`V9XHW.INI` says `PciVendorId=10DE`, `PciDeviceId=0A60`. Its VBE is the
GeForce 210's layout: VBE 3.0, 224 x 64 KiB (14 MiB), every mode's
framebuffer at CF000000h. Under Windows XP the card runs on NVIDIA
340.52.

## Why

The package claims the GT218 only as 10DE:0A65, the id of the measured
Gainward board (M-BXMFA8). 0A60 is the same die under the id OEM boards
carry (pci.ids: "GT218 [GeForce G210]"). With no row for 0A60, the
16-bit driver found no claimed hardware and stopped at
`fail-hardware-present`. On the issue, another user replied that staying
at 16 colours is normal and to change the resolution. That is not
right: the driver had not started.

## Fixed (in source)

A `v9x_gt218_g210_device` row for 0A60 with the GeForce 210's hooks
unchanged (`gt218_hw16.c`), in the family's device list and Tesla check
(`nvidia_hw16.c`), the backend's id check (`nvidia_backend.c`,
`nvidia.h`), the manifest (`family.psd1`, so the INF lists
`PCI\VEN_10DE&DEV_0A60`) and the generated backend registry. Nothing
else keys on the PCI id. The mini-VDD maps BAR0 by PMC_BOOT_0's chipset
(A8h), and the HAL engine by chipset.

Gates: check-tree, build-host, run-checks; the built INF carries the new
row.

## Test build (2026-12-06)

`velocity9x-1.4.0-0c920b43-nvidia-g210-test.zip` (SHA-256
`0761F787...E9A9289`): the nvidia package at 0c920b43, INF rows for
0A65 and 0A60, with a TESTBUILD.TXT. Posted on the issue
([comment](https://github.com/michaeldale/velocity9x/issues/44#issuecomment-7445909784)),
which also answers the reply that called 16 colours normal. Not run yet.

## Not known

Whether an 0A60 board's VBIOS sets the start address and modes as the
0A65 board's does (flips, `nv50_crtc.h`). That is probable for the same
die and VBIOS family, but not read. The reporter's first boot will show
it.

## Done when

The reporter's card reaches `enable-ok` on the `nvidia` package and
V9XD32 or a Direct3D game runs.
