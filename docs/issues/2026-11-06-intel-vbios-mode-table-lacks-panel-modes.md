# Intel video BIOSes lack the panel's native mode, and nothing adds it

Date: 2026-11-06. Feature gap, found in a feature review. Status: open,
nothing written, nothing measured.

## Gap

The intel-gma family sets modes through the video BIOS, so it offers only
the modes in the BIOS's fixed mode table. Recorded consequences:

- the netbook (945GSE) gets 640x480 and 1024x576, not its panel's size
  (docs/STATUS.md);
- TOMMOHP (GM965) stops at 1024x768, scaled to its 1280x800 panel;
- the GM45 reporter's BIOS has no mode for a 1920x1080 monitor
  (decisions/2026-11-05-gm45-gl40-field-report.md);
- an Acer NAV50 whose BIOS lists no 1024x600 would stay at 800x600
  (decisions/2026-08-28-pineview-vbe-mode-list.md).

The VBE 3.0 CRTC block cannot fix this: it carries no active width or
height (same 2026-08-28 record).

## Feature

Rewrite an unused entry of the BIOS mode table in shadow RAM, before the
mode list is read, with the panel's EDID size (the technique Linux's
`915resolution` uses). Parts: 830 through G4x/GM45 and Pineview, which
covers every Gen3/Gen4 part the family claims. The change lasts until reset,
so it would run at every boot, from the mini-VDD or a boot-time step, with
the policy (which entry, which size, which table layout) in host-testable
C and the shadow-RAM write behind the backend.

Open questions: the table layouts per chipset generation, how to find the
table by content and refuse look-alike bytes, how GM45-era BIOSes store
timings, and whether shadow RAM must be unlocked through the host bridge.

## TOMMOHP's table, read offline (2026-11-12)

From the VBIOS image saved on 2026-10-20 (60,928 bytes, kept outside the
repo in `claude/personal/v9x-testers/tommohp-2026-10-20/vbios/`), with
`915resolution`'s search: three 5-byte entries whose mode numbers are 30h,
32h and 34h. One table, at offset 268h. Each entry is mode, bits per pixel,
a 16-bit offset to a resolution block, and one byte.

- Modes 30h-5Ch (the standard 640x480 to 1280x1024 at 8, 16 and 32 bpp)
  point at blocks 136h-244h of 54 bytes: three 18-byte EDID-style detailed
  timing descriptors each (for example 136h: 25.18 MHz, 640 + 144 blank,
  480).
- Modes 60h-71h (VBE 160h-171h) point at six 26-byte blocks, three modes
  (8, 16, 32 bpp) each: an 8-byte header, then one 18-byte descriptor.
  Header bytes 2-3 are the width and 4-5 the height, little-endian.

| Block | Modes | Header | Descriptor |
|---|---|---|---|
| 129Ah | 60h-62h | 1280x768 | 1024x768, 65.00 MHz |
| 12B4h | 63h-65h | **1280x800** | 1024x768, 65.00 MHz |
| 12CEh-131Ch | 66h-71h | 0x0 | zero |

So the BIOS carries a 1280x800 slot for this panel whose descriptor is a
1024x768 placeholder, which is why VBE describes 160h-165h as 1024x768
(the 2026-10-20 record). Writing the panel's own descriptor (EDID
preferred timing: 71.11 MHz, 1280 + 160, 800 + 23) into block 12B4h
before the mode list is read should make VBE 163h-165h set 1280x800. Not
tried: nothing has been written to shadow RAM, and how the GM965's PAM
registers lock C0000h is not checked.

## Done for the GM965 (2026-11-12)

`5dc632be` plans and applies the patch; on TOMMOHP the BIOS now sets
1280x800 with the fitter off
([`../decisions/2026-11-12-gm965-panel-native-1280x800.md`](../decisions/2026-11-12-gm965-panel-native-1280x800.md)).
The netbook, the GM45 and Pineview are not gated in: each needs its own
BIOS read first. The acceptance below (the netbook) is still open.

## Acceptance

The netbook offers and sets 1024x600 (its panel), recorded with the BIOS
dump before and after, and no change on a machine whose table is not
recognised.

## 1.0 re-read, 2026-11-26

Moved after 1.0: listed in the 1.0 plan's "Not in 1.0". A feature gap,
listed in the 1.0 plan.

## A 945GSE laptop at 1024x768 (GitHub issue 49), 2026-12-12

[GitHub issue 49](https://github.com/michaeldale/velocity9x/issues/49),
WYTFURNIApl: HP 530, GMA 950 `8086:27AE`, Polish Windows 98 SE,
Velocity9x 1.5.0 (`de13be36`). The owner wants the panel's 1280x800;
Windows offers up to 1024x768. From the `V9XMODES.INI` and `V9XHW.INI`
text in the issue:

- `Edid=v=0103 preferred=1280x800`,
  `Recommendation=1280x800 reason=edid-unpublished`: the panel's EDID
  reaches the driver, and the BIOS lists no 1280x800 mode.
- `Vram=reported=8060928`, the 945's usual stolen size. 1280x800x32
  needs 4 MiB, so memory is not the limit.
- Rows `0160`/`0161` (1024x576x8/16) are baseline rows, hidden as
  `scan-contradicted`: this BIOS did not list them. Nothing in the
  report says whether its table has panel slots (VBE 160h-171h) or
  how they are laid out.
- There is no `VbiosPanel=` line: the patch is gated to the GM965
  (`V9X_PANEL_DEVICE_GM965` in `src\display16\intel_panel16.c`), so it
  never runs on a 945.

No 945 video BIOS image is on file. The netbook (945GSE, HP Mini 110)
cannot supply one: `V9XSURV` is a DOS program and a DOS program run
through the agent there is not safe (the DOS-box return lock). The
next step is the owner's `V9XSURV /rom` report, as for GitHub issue 46.
Then read the table offline, as was done for TOMMOHP and the Acer, before
anything is gated in for the 945.

## The netbook's 945GSE BIOS, read 2026-12-12

The netbook's agent refuses DOS programs (`allow_dos_vm=0`), so V9XSURV
could not run there. A scratch Win32 GUI program copied the shadowed image
from linear C0000h (Windows 9x maps the first megabyte into every Win32
process; read-only, nothing written). Boot 416, 60,416 bytes,
SHA-256 `ff92396e923b7114...`, "Build Number: 1585 PC 14.34 01/08/2008".
The image, the dumper and the scratch table reader are kept outside the
repo in `claude/personal/v9x-testers/w9qi2be2-2026-12-12/vbios/`.

The layout is the GM965's (build 1478):

- One mode table, at 269h (TOMMOHP's: 268h, the Acer's: one byte lower
  in its blocks), 36 five-byte entries.
- Modes 30h-5Ch point at 54-byte blocks of three EDID-style descriptors
  (137h: 640x480 at 25.18, 31.50, 36.00 MHz, up to 245h: 1920x1440).
- Modes 60h-71h (VBE 160h-171h) point at six 26-byte blocks:

| Block | Modes | Header | Descriptor |
|---|---|---|---|
| 126Eh | 60h-62h | `01 0D 00 00 00 00 07 3C` | 1024x576 |
| 1288h-12F0h | 63h-71h | `00 00 00 00 00 00 07 3C` | zero |

The first block is the panel's 1024x576 (the netbook's VBE 160h-162h),
under a header that names no size and has `01 0D` where TOMMOHP's filled
slots have `03 FF`. The other five are blank, the Acer's pattern.

`v9x_vbios_panel_plan`, unchanged, run offline on this image with a
synthetic EDID carrying the Acer's 1280x800 descriptor (a scratch harness
linking `vbios_panel.c` and `edid.c`):

```
code=10 w=1280 h=800
VbiosPanelPatch=1290 91 03 000000000000000000000000000000000000 BC1B00A0502017303020360030BE10000018
VbiosPanelHeader=1288 91 03 000000000000073C 03FF00052003073C
```

So the planner would fill VBE 163h-165h through PAM1's low half, as on
the Acer. What this does not show: that the HP 530's BIOS has this layout
(a different build may not), that the 945's PAM1 is at 91h and opens
C0000h-C3FFFh with bits 1:0 as on the GM965 (not checked against the
945 datasheet), and that the 945 BIOS's mode set honours a filled blank
slot with the panel's timing. The planner is not gated in for `27AE`.
The owner's image is still the check for the first point.

Later the same day `27AE` was gated in and the write measured on the
netbook (boots 417-418): PAM1 bits 1:0 open the slot, VBE 163h-165h come
up as 1024x576, and the desktop is set through them with every probe
passing ([record](../decisions/2026-12-12-945gse-panel-slot-patch.md)).
The second and third points are answered for the panel's own size; a size
the BIOS lacks waits on the HP 530.

Test build for the HP 530: `velocity9x-1.7.0-1f547c10-intel-gma-945-panel-test.zip`
(SHA-256 `873114E3...DDBF55F9`), the intel-gma package at `1f547c10`
with a TESTBUILD.TXT. Posted on the issue
([comment](https://github.com/michaeldale/velocity9x/issues/49#issuecomment-7639282516)),
which also asks for the Standard VGA comparison and Verdana's version
(the Polish letters) and the colour depth (Flying Windows). Not run yet.

## Pineview (GitHub issue 73), 2026-12-17

The NAV50 named at the top has this layout with all six slots blank. The patch
is on for `8086:A011` now, not run on the chip
([record](../decisions/2026-12-17-pineview-panel-slot-patch.md)).

## Haswell and Ivy Bridge desktops (GitHub issue 81), 2026-12-23

An HD 4600 with a 2560x1440 monitor on DVI is offered nothing past 1024x768:
the BIOS passes over a timing above 165 MHz. The driver now plans a
replacement for the BIOS's copy of that timing and a 1440x900 slot
([record](../decisions/2026-12-23-hd4600-vbios-modes.md)). The BIOS changes
are measured on the i5-4570 with hand-made records; the driver's own plan and
a digital output are not run.

Test build `velocity9x-1.12.0-test-1d7dca79-intel-gma.zip` (SHA-256
`d88a33cd...bbd5050d56`) posted on the issue the same day
([comment](https://github.com/michaeldale/velocity9x/issues/81#issuecomment-7986915405)).
That build boots on the i5-4570. The reporter's answer over DVI is owed.
