# The G33/G31's GMA 3100 (8086:29C2) joins intel-gma on one DOS survey: the 945's descriptor unchanged

Date: 2026-10-26
Machine: no G31/G33 part is in the fleet and nothing below has run on one.
Evidence: one V9XSURV report from an outside submitter, build `8804962d`,
committed unmodified:
[`g31-ich7-gma3100-vgasurv-2026-10-26-8804962d.ini`](../probe/references/g31-ich7-gma3100-vgasurv-2026-10-26-8804962d.ini).

References: Linux 6.6 `intel-gtt.c` (G33 GTT setup), i915's watermark
selection, Mesa gallium `i915_screen.c` (`is_i945` for `PCI_CHIP_G33_G`).

## Which chip it is

The IGD is `8086:29C2` rev 10, an id the G33 and G31 share. The ROM says
"Intel(r)Q33/Q35/G33 Graphics Chip Accelerated VGA BIOS", build 1508 of
06/08/2007, VBT `BEARLAKE-B`. The host bridge is `8086:29C0`
(G33/G31/P35/P31) and the south bridge ICH7 (`27B8` LPC, `27C0` SATA). G33
boards pair with ICH9 and G31 boards with ICH7, so this is most likely a
G31. The driver cannot tell the two apart and does not need to: one id,
one graphics core. CPU signature `000006FD` (Core 2 / Pentium Dual-Core).

## What the survey establishes

| | This board | GMA 950 (945GSE) | GMA 3150 (Pineview) |
|---|---|---|---|
| BAR0 (MMADR) | `FF900000`, 32-bit | 32-bit, 512 KiB | 32-bit |
| BAR1 (I/O) | `F141` | I/O | I/O |
| BAR2 (GMADR) | `D0000008`, 32-bit prefetchable | `D0000008` | 32-bit |
| BAR3 (GTTADR) | `FF700000` | 32-bit | 32-bit |
| GGC (52h) | `0130` | | |
| BSM (5Ch) | `CF800000` | | |
| ASLS (FCh) | `CF3CE010` | | |
| VBE TotalMemory64K | 127 (`0x7F0000`) | `0x7B0000` | `0x7F0000` |

- The BAR layout is the 945's: registers in BAR0, aperture in BAR2, GTT in
  BAR3, all 32-bit. `V9xPciReadIntelGttConfig`'s Gen3 arm accepts every
  one as it stands (BAR2 low bits 000b, 256 MiB aligned; BAR3 256 KiB
  aligned, below `FFFC0000`), so no assembly changes.
- GGC: GMS (bits 7:4) is 3, 8 MiB in the table `intel_gtt16.c` already
  carries; GGMS (bits 9:8) is 1, a 1 MiB GTT. The driver reads the first
  256 KiB, which maps the 256 MiB aperture.
- BSM `CF800000` plus 8 MiB ends at `D0000000`; VBE reports 8 MiB less the
  64 KiB the BIOS keeps, the same `0x7F0000` as Pineview, so the ring
  reserve lands where it does on TOMMO33. Usable RAM in E820 ends at
  `CF600000`; the 2 MiB between is presumably the GTT and TSEG, which the
  survey does not show.
- ASLS points into the ACPI NVS range E820 reports at `CF3C1000`.

## Why the 945's descriptor unchanged

- 3D: Mesa's gallium i915 sets `is_i945` for `PCI_CHIP_G33_G`, so the mip
  layout is the 945's, not the 915's stacked one (`I9XX_MIP_STACKED` stays
  clear).
- Watermarks: i915 programs G33 through `i9xx_update_wm`, which writes
  FW_BLC as on the 945. Only Pineview takes `pnv_update_wm`, so
  `I9XX_NO_FW_BLC` stays clear.
- GTT entries: Linux writes G33's with `i965_write_entry`, which differs
  from the 945's only in physical address bits 35:32. Windows 98 has none
  above 4 GiB.

So `v9x_g33_gma3100_device` uses `v9x_gma950_fill_engine` directly, with
write-combining as the rest of Gen3.

## What else the report shows

- Mode `0103h` (800x600x8) has a pitch of 832, not 800; every other mode's
  pitch is width x bytes per pixel. Not checked here whether the runtime
  VBE scan offers that mode or how it takes its pitch.
- No 24 bpp modes; 1920x1440 at 8 and 16 bpp only. `0160h`-`0168h` and
  `015Ch` are listed with attributes 0, as on the G4x BIOSes.
- EDID: `DdcLevel=00` and 4F15h returned `014F`. Not known whether that is
  the BIOS or the monitor.
- The shadowed ROM is 45 KiB against a PCIR length of 48 KiB, and its
  checksum does not balance; Intel BIOSes trim their shadow after POST.
- `[Chipset]` and `[Aperture]` are empty (no Intel port probe; no
  aperture switch), so nothing here was read from MMIO.

## Field report V9X-XBWAX7, 2026-11-30: 1.1.0 on a G33/G31

The first run on the silicon. A V9XTRACE report with no description and
no contact, from a board other than the survey's (BAR0 `FE980000`, not
`FF900000`; subsystem `1019:294F`, rev 02). The updater moved it from
0.60.0 to 1.1.0 `381bbe57` on 2026-11-28, so it had been on the driver
before. Files:
[`2026-11-30-g33-gma3100-v9x-xbwax7/`](../probe/2026-11-30-g33-gma3100-v9x-xbwax7/)
(V9XSNAP.INI as a marked excerpt; the full file stays in the report).

What it shows, at 1280x1024x32, 11.6 minutes after boot:

- Mode set: pipe A on (`PIPEACONF` `80000000`), active 1280x1024 in
  totals 1688x1066, plane stride `1400h`. `INTELMM.TXT` read-back PASS.
- 8 MiB (`0x7F0000`) from VBE, aperture `D0000000` write-combined
  (`MtrrWrite=ok`); the BIOS's own MTRRs cover `7F700000`-`80000000`
  uncached, which is presumably stolen memory and GTT below 2 GiB.
- Engine up: `EngineType=3`, caps `00802614`, ring at the reserve; no
  FIFO or idle timeouts, no resets. `EngineStatusEnable=map-refused` is
  the normal first-enable reading on this family (`intel_hw16.c`).
- GDI copy acceleration and the hardware cursor on.
- DirectDraw opened and closed three times, every GetDriverInfo answered.
  No Direct3D context, no draw, no flip: the 3D half of the descriptor
  is still unmeasured.
- VBE mode `0103h` reports pitch 832 here too.

So the mode set, the ring opening and 2D acceleration hold on G33/G31.
Whether the user saw a fault is not known.

## Release probes on the same machine, 2026-11-30

The board is `M-XE3N3X` (ECS, ICH7, so a G31;
[audit](2026-11-30-audit-m-ac698p-voodoo5-m-xe3n3x-g31.md)).
`run-release-checks.ps1 -Baseline` on the installed 1.1.0, boot 2,
1280x1024x32, probes built at `2664cb32`. Evidence:
[`release-probes-1.1.0/`](../probe/2026-11-30-g33-gma3100-v9x-xbwax7/release-probes-1.1.0/).

| Check | Result |
|---|---|
| V9XD32 default, `/ddi6`, `/ddi5` | PASS, `Failures=0` (T24 stencil skipped: no stencil caps on 1.1.0) |
| V9XGLP | PASS (stencil skipped, `LitResult=differ`, `TnlResult=match`) |
| V9XGLIDP | PASS, 0 failures |
| V9XWPRS | PASS; present 0.39 ms DirectDraw, 0.41 ms OpenGL |
| V9XFBCMP | PASS, 1920-wide surface claimed and correct |
| V9XR3DP | FAIL-NEGOTIATE |

- V9XR3DP's `NegotiateWrongVersion=1`, `Negotiated=0`: the probe is
  from `2664cb32`, after render ABI 9 (stencil, `8c18dbb2`); 1.1.0's
  HAL speaks the older ABI and refuses it. A probe/driver mismatch of
  this baseline run, not a G31 defect. Not rerun with a 1.1.0 probe.
- The snapshot after the run shows no FIFO, idle, ring-space or
  breadcrumb timeouts and no engine resets.
- V9XWPRS reports the OpenGL renderer string as "Velocity9x GMA 950" on
  this part.
- 3DMark 2000 is not installed on the machine; not run.

So on 1.1.0 the G31 passes Direct3D (DDI 5, 6 and 7), OpenGL and Glide
in the probes. Games, flips under load and the watermarks stay
unmeasured, and so does main (stencil) on this part.

## The development build, 2026-11-30 (63d9fb18)

The owner agreed to installs. `run-release-checks.ps1 -Machine g31`
installed 63d9fb18's `intel-gma` package (main with stencil and render
ABI 9, plus RV280-only changes) by WININIT and `reset`, boot 2 to 3, 8
of 8 files hash-checked, the logon dialog cancelled. Evidence:
[`release-probes-63d9fb18/`](../probe/2026-11-30-g33-gma3100-v9x-xbwax7/release-probes-63d9fb18/).

| Check | Result |
|---|---|
| V9XD32 default, `/ddi6` | PASS; T24 (stencil) PASS |
| V9XD32 `/ddi5` | PASS; T24 skipped (no D24S8 at DDI 5, as everywhere) |
| V9XGLP | PASS; stencil skipped at the default format |
| V9XGLP `/format:3` | PASS; stencil PASS, 24-bit depth with 8-bit stencil on the ICD |
| V9XGLIDP | PASS, 0 failures |
| V9XR3DP | COMPLETE (the 1.1.0 negotiate failure was the newer probe) |
| V9XWPRS | PASS, 0.39 / 0.43 ms |
| V9XFBCMP | PASS |

The first stencil on a GMA 3100, in Direct3D and OpenGL. 3DMark 2000 is
not installed here; no game run.

## Not measured

All of it on silicon (2D since answered by V9X-XBWAX7, above): the ring opening at the reserve, blits, flips,
Direct3D, and whether FW_BLC as the 945 programs it suits a desktop pipe
at the BIOS's modes. If a boot fails, the engine status words in
V9XHW.INI and the Intel GTT inventory say which step stopped. The Q35 (`29B2`) and Q33 (`29D2`) are the same core and are not
bound: no survey of either.
