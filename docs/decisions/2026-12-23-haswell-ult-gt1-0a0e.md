# Haswell GT1 in the low-power parts (8086:0A0E) binds on a DOS survey: the HD 4600's path with GT1's 70 vertex threads

Date: 2026-12-23
Status: **claimed from one DOS survey; run by the reporter on 2026-12-24.** GitHub
issue 80. Their account: 1920x1080x32 desktop and pointer right, 3DMark2001 SE
completes at about 2243. Their `V9XDIAG.ZIP` has not been read.
Machine: none here. The reporter's is a ZOTAC ZBOX CI321 nano (Celeron
2961Y); they offer to test under Windows 98 SE, and do not say whether it
runs on that PC yet.

## The survey

[`zbox-ci321-hsw-ult-gt1-0a0e-vgasurv-2026-12-15-4ad75e89.ini`](../probe/references/zbox-ci321-hsw-ult-gt1-0a0e-vgasurv-2026-12-15-4ad75e89.ini),
V9XSURV build `4ad75e89`, DOS 7.10, query-only, committed unmodified. Beside
the i5-4570 ([2026-10-20](2026-10-20-haswell-stolen-layout.md)):

| | 0A0E (survey) | 0412 (i5-4570) |
|---|---|---|
| Function 0 | `8086:0A0E` rev 0B, class 030000, SUBSYS `B24619DA` | `8086:0412` rev 06 |
| BAR0 (GTTMMADR) | `F7800004`, 64-bit, high dword 0 | 64-bit memory |
| BAR2 (GMADR) | `E000000C`, 64-bit prefetchable, high dword 0 | 64-bit prefetchable |
| BAR4 | I/O `F000` | I/O |
| GGC (50h) | `0209`: 32 MiB stolen, 2 MiB GTT | `0209` |
| BDSM (5Ch) | `DD200001` | `DD200001` |
| VBE | 3.0, 511 x 64 KiB, every LFB at `E0000000` = BAR2 | 3.0, LFB in BAR2 |

VBE lists 15 modes, 640x480 to 1920x1080 at 8, 16 and 32 bpp. The attached
Toshiba TV's EDID prefers 1920x1080 at 148.5 MHz.

One upstream header (libdrm's `intel_chipset.h`) calls `0A0E` reserved;
Linux 6.6's `i915_pciids.h` lists it as "ULX GT1 mobile", and here is a
machine with it. The PRM's configuration table (Vol 4) gives the `0xAxx`
ids at revision 0Bh to the lower-power bin.

## What GT1 changes

Vol 4 gives GT1 one subslice, 10 EUs, 70 threads and a 128 KB URB at most;
the 0412's GT2 has two, 20, 140 and 256 KB. Against what the builders ask
for (Vol 2b; Mesa's `hsw_gt1` agrees on each):

| Word | Asked | GT1's limit | |
|---|---|---|---|
| 3DSTATE_VS maximum threads | 280 | 70 | **over; now 70 on this id** |
| 3DSTATE_PS maximum threads | 64 | 102 | inside |
| VS URB entries | 64 | 32 to 640 | inside |
| Push constants | 8 KB + 8 KB | 16 KB in 1 KB steps | inside |

Running the vertex word unchanged could hang the chip; that was not tried.

## What changed

- `hsw_3d.c`: with GT1 set on Haswell, 3DSTATE_VS DW5 is `22800401h`
  (69 at 31:23) where GT2's is `8B800401h`. The HAL sets GT1 from
  `pci_device == 0A0E`, as it does for the HD 2500.
- `0A0E` is an alias of `hd4600-hsw`: its INF line, marked "not validated",
  its own `V9X_HW16_DEVICE`, and the id in the HAL's identity check, the
  16-bit Gen7 test, the display-origin restore after DOS
  (`intel_scanout16.c`) and the mini-VDD's DOS page limit (`loader.asm`).

Not given to it: the 32 MiB texture pool, which stays gated to the i5-4570's
subsystem, and the panel controls, which are the 0416's.

## Checks

- Host test: the GT1 vertex word failed first (280 threads), passes now;
  the pixel word unchanged under GT1, and GT2's vertex word back when GT1
  is cleared.
- `run-checks.ps1` passes; the built INF names `PCI\VEN_8086&DEV_0A0E`.
- i5-4570 (GT2, `0412`), boot 585, this HAL (SHA-256 `e78dfba4...`), for
  no change there. V9XD32 at DDI 6 and with `/ddi7` passes with no failure,
  and V9XD9 passes all 158 rows; none of these reaches the vertex word (no
  T&L device is given). V9XGLP does, through OpenGL's T&L (247 batches, none
  refused): `Result=PASS`, but `LitResult=differ` (40 of 48) and all 28,196
  T&L pixels differ from the CPU's. The HAL before this change (`0061ef0f`,
  `92475bcd...`, boot 586) gives the same figures, so GT2 is unchanged by
  it. The chip's frame is the right one; the CPU's was empty, an older
  fault filed and fixed in
  [the issue](../issues/2026-12-23-hd4600-opengl-cpu-draws-missing.md).
  Only the HAL was swapped in those runs.
  Reports: `docs/probe/haswell-gt1-control-2026-12-23/`.
- i5-4570, boot 589: the whole `cb8bd03d` package, driver and mini-VDD
  included (9 of 9 files match). `run-release-checks.ps1` finished 9 of 9
  probe runs, with no verdict changed since the 1.9.0 checks.
- That package was posted on issue 80 as a test build on 2026-12-23
  (SHA-256 `9bf05534...`). No result yet.

## Not established

- Anything on a Haswell GT1 or a ULT part: whether it starts, draws or
  flips. The low-power parts carry the PCH in the package; the driver sets
  modes through VBE and flips plane A, and does not program the PCH.
- `1082C0h`, the forcewake behaviour, and the workaround list, which is the
  0412's.
- Windows 98 on that PC: 16 GB of RAM and a SATA controller in AHCI mode
  (class 010601).

`V9XHW.INI` from a first boot (`HeapLayout=chip`,
`EngineStatusEnable=open`), then V9XD32 and V9XD9, would settle the first.
