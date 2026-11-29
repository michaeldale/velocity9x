# Radeon 9200 SE on Windows 95: Code 24, the mini-VDD does not start

Date: 2026-11-28, updated 2026-11-29. Reporter: vico, VOGONS thread t=112189, reply 322
(page 17). Card: ATI Radeon 9200 SE (RV280, `1002:5964`, claimed by the
`ati` package as an alias of the 9250 row, not validated). OS: Windows
95, version not given. Build: `82112c9c`, the 1.0.0 release. Status:
Code 24 cleared on the reporter's machine by the `WIN40COMPAT` test
build (`bd4f9897`, 2026-11-29); not merged. Two new reports from that
build are open below. Windows 95 is not supported in 1.0 or 1.1
(plan item B14, README "Will it run on Windows 95 or Windows Me?"); this
record is for the release that adds it.

## What is seen

Device Manager shows Code 24 for the display adapter. The same card
"works quite well" on Windows 98 SE, per the reporter. The attached
`V9XDIAG` files
([V9XBOOT.INI](../probe/vico-rv280-win95-2026-11-28/V9XBOOT.INI),
[V9XSYNC.INI](../probe/vico-rv280-win95-2026-11-28/V9XSYNC.INI),
[V9XTRAIL.TXT](../probe/vico-rv280-win95-2026-11-28/V9XTRAIL.TXT)):

- `V9XBOOT.INI`: `Stage=libmain`, `DriverInitCall=1`,
  `DriverInitResult=ok`, and nothing later. The 16-bit driver loads and
  is never asked to enable.
- `V9XSYNC.INI`: `Status=no-op`, `Reason=inventory-missing-or-incomplete`.
  The mode inventory comes from the mini-VDD's VBE collection, so it was
  never built.
- `V9XTRAIL.TXT`: six boots, each reaching only `libmain`.

## What it matches

The 486 VLB Trio64 under Windows 95 4.00.950 showed exactly this in
August: Code 24, `libmain` only, a 4-bpp desktop. Emptying
`Display\0000\DEFAULT\minivdd` and changing nothing else cleared it
(Problem 0, `DN_STARTED` set, `Stage=enable-ok`)
([handover, RESULT section](../handoffs/2026-08-22-vlb-manual-select-handover.md)).
The ati INF names `v9xmini.vxd` in `DEFAULT\minivdd` for every PCI
model, so the same failure is the likely cause here. Not confirmed on
the reporter's machine.

## Why the 486 workaround does not apply

The S3 family reads its aperture from hardware. The ati family has no
`read_aperture` hook: the mini-VDD's 4F9Ch VBE cache is its only source
for the framebuffer address
([family.psd1 Build block](../../packaging/families/ati/family.psd1)).
Without the mini-VDD, Code 24 would likely clear but the enable would
refuse at `fail-hardware-aperture` and fall back to 4-bpp `vga.drv`, as
in [2026-08-26](2026-08-26-ati-package-cannot-enable.md). Inferred from
the code and that record, not run.

## Candidate causes (read from source, not measured)

Nobody has looked at why `v9xmini.vxd` does not start on Windows 95;
the August handover says so too.

1. **The dispatch-table size check.**
   [loader.asm](../../src/minivdd32/loader.asm) `MiniVDD_Dynamic_Init`
   fails init when `VDD_Get_Mini_Dispatch_Table` returns fewer than
   `NBR_MINI_VDD_FUNCTIONS` entries. With the 98 DDK's `MINIVDD.INC`
   that is `NBR_MINI_VDD_FUNCTIONS_40`, 49. The DDK's S3, ATI and Cirrus
   samples make the same check. Comments in `loader.asm` mention an
   older 40-entry table; what the Windows 95 4.00.950 and OSR2 VDDs
   return has never been read. If it is under 49, this check is the
   cause, and lowering it means auditing every function index the init
   fills above the returned count.
2. **A failure before or beside that check**, such as the loader
   rejecting the image. Not looked at.

Also seen while reading, but not a Code 24 cause: the image calls the
Windows 98 VMM AGP services `_GARTReserve`, `_GARTCommit` and
`_GARTFree`, on the Rage 128 ring path only. On Windows 95 those would
fault when called, not stop the devnode starting.

## The logged boot (2026-11-29)

vico posted a logged boot (VOGONS, post 1459778, public domain;
[BOOTLOG.TXT](../probe/vico-rv280-win95-2026-11-28/BOOTLOG.TXT)). Right
after `CONFIGMG`'s device init:

```
[000A2E5C] Dynamic load device  v9xmini.vxd
[000A2E5D] Dynamic load failed  v9xmini.vxd : [000A2E5D] Not a valid device  - possibly corrupt
```

There is no `Dynamic init device V9XMINI` line, so VXDLDR rejected the
file before any of our code ran. That **kills candidate 1**: the
dispatch-table check is in `MiniVDD_Dynamic_Init`, which never ran. The
16-bit side then falls back to `vga.drv` (`LoadFail = DISPLAY.drv`,
`LoadSuccess = vga.drv`), which fits `Stage=libmain` and nothing later.

What in the image the Windows 95 loader refuses is not measured. Read
from the build, the leading candidate:

- **The DDB's SDK version.** `Declare_Virtual_Device` takes
  `DDB_SDK_Version` from `DDK_VERSION`, which the 98 DDK's `VMM.INC`
  sets to `40Ah` unless `WIN40COMPAT` (`400h`) or `WIN31COMPAT` is
  defined. The `V9XMINI.VXD` built from the 1.1.0 tree (`-Family ati`)
  carries `0A 04` there (DDB at file offset `1000h`, the version at
  `1004h`). If Windows 95's loader refuses a DDB
  newer than its VMM's 4.00, this is the cause.
- Less likely, the other DDB field Windows 95 might not accept on a
  dynamically loaded device: `DDB_Req_Device_Number` is `4F9Ch`
  (`V9XMINI_DEVICE_ID`) with a PM API entry. A duplicate id would be a
  different VXDLDR error, not "not a valid device".

The `WIN40COMPAT` build was tried (assembly only, `-Family ati`, not
committed): everything assembles except the Rage 128 AGP ring's
`_GARTReserve`, `_GARTCommit`, `_GARTFree` and `PG_WRITECOMBINED`, which
are Windows 98 VMM services. Those are the only Windows 98 dependencies
in the image's source. Nothing was run on Windows 95.

## To find out

- Load a `WIN40COMPAT` build (the GART path assembled out) on any
  Windows 95 machine and read BOOTLOG.TXT: `Dynamic init device
  V9XMINI` means the DDB version was the cause. The 486 VLB (Windows 95
  4.00.950) is the in-house machine.

  Built 2026-11-29 on branch `win95-minivdd` (`bd4f9897`, GitLab only):
  `build-active-package.ps1 -Win40Compat` for `s3` and `ati`. Both
  packaged `V9XMINI.VXD`s carry SDK version `0400`. The s3 image built
  without packaging differs from the default build in two bytes, the
  version word and one LE header byte; the ati image also drops the AGP
  ring code (17,136 bytes against 17,648). Not loaded anywhere yet.
## The WIN40COMPAT build on the reporter's machine (2026-11-29)

vico installed `velocity9x-1.2.0-bd4f9897-ati-win95test.zip` (ati
package built with `-Win40Compat`, SHA-256 `f9ab5587…df71b1`) on the
same Radeon 9200 SE and Windows 95 and reported on VOGONS: "This time I
was able to install it on Windows 95, and the desktop looks quite good."
No `V9XDIAG` files or BOOTLOG came with it, so `Stage=enable-ok` and a
`Dynamic init device V9XMINI` line are not seen. A working desktop at
more than 4 bpp needs the mini-VDD's VBE cache on ati (see above), so
the mini-VDD loaded.

What that build changed against 1.0.0, for the loader: the DDB's
`DDB_SDK_Version` (`40Ah` to `400h`) and the Rage 128 AGP ring's
`_GARTReserve` / `_GARTCommit` / `_GARTFree` calls assembled out. VxD
service calls are `int 20h` dynalinks patched on first call, not
imports the loader resolves, so the GART calls cannot have made
VXDLDR refuse the file. The SDK version is therefore the cause, by
inference from one machine; not yet seen on the 486 (s3,
4.00.950), which is the second check.

Two new reports from that build, neither investigated:

- **Croc shows artifacts.** Mode, renderer (Direct3D or software) and
  bit depth not given. vico was asked (2026-11-29) for a
  `V9XTRACE -grab:100x10` run, a `V9XTRACE` snapshot after the game,
  and the `C:\V9XDIAG` folder.
- **The PC hard-freezes when a USB flash drive is inserted**, since
  the driver went in. Not known whether it happens on Standard VGA, or
  which USB stack (OSR2.1 USB supplement or third-party) is installed;
  vico was asked both, and for a BOOTLOG.TXT. The mini-VDD virtualizes
  no IRQ (no `VPICD_Virtualize_IRQ` in `src/minivdd32`), so a shared
  interrupt is not an obvious path; nothing measured.

  vico's answer (2026-11-29): on Windows 98 SE with NUSB and
  Velocity9x the freeze does not happen; NUSB does not exist for
  Windows 95. So the freeze is Windows 95 only, with a USB stack not
  yet named. Whether it happens there on Standard VGA is still not
  known.

### Croc and the freeze: vico's files (2026-11-29)

vico sent `C:\V9XDIAG` from a `V9XTRACE -grab:100x10` run of Croc on
the `bd4f9897` build
([files, grabs as PNG](../probe/vico-rv280-win95-croc-2026-11-29/)).
Desktop 1024x768x16, Croc set to Direct3D at 1024x768 per vico;
DirectX 4.08.00.0400 (8.0).

- The driver is healthy on Windows 95: `Stage=enable-ok` on three
  boots, VBE cache built, `Direct3D=hardware-rv280-pio`.
- The grabs are 800x600, not the 1024x768 vico set. Croc ran as
  `CROCD3D.EXE` (one D3D context, 2,349 flips handled).
- **Every texture is missing.** The frames show correct geometry and
  vertex lighting on white, and HUD sprites as plain quads. The
  snapshot says why at the driver: `CountCreateSurface=2` and
  `CountCanCreateSurface=2` (the primary and its back buffer only),
  `TexturePlaced=1`, `DrawsNoHandle=207863` of which
  `NoHandleWithUv=206507`, `TextureHandleSets=315797` with the last
  handle 0. Croc drew with texture coordinates and no texture, and no
  texture surface ever reached the HAL.
- Not known why. The RV280 path lists five texture formats (565,
  1555, 4444, 8888, X8888); the HAL has no palettised (PAL8) format
  anywhere and no alpha-less 555. If Croc only takes one of those it
  would find no match and go untextured. Unchecked: what Croc asks
  for, and whether it textures on Windows 98 SE with the same card,
  which would make this Windows 95 specific.

**Croc on the netbook (2026-11-29).** The full game, `CrocD3D.exe`
(652 KiB, 2000-04-07), from the Level July 2000 cover disc via
discmaster, installed Compact on the GMA 950 (Windows 98 SE, DirectX
4.09.00.0904, this branch's intel-gma set, boot 379; `No FMV`=1 and an
ISO with `ANI2\BALL.AN2` mounted for its CD check). Under "D3D Hardware
Acceleration" at 640x480x16 it quits silently within a frame, three
runs out of three. The trace ring for one run: CanCreateSurface and
CreateSurface for the primary and its back buffer, AddAttachedSurface,
D3dContextCreate, D3dSetRenderTarget, one Blt, one Lock/Unlock, one
Flip, then teardown. No Z buffer, no texture, no draw, and no HAL call
fails. Software mode runs. So on this machine too Croc gives up before
creating any texture; it exits here where vico's Windows 95 run went on
untextured. What it tests and rejects is not known: `CrocD3D.exe` is
BRender with a `d3drend` driver, and nothing the HAL sees says why. The
`PAL8` string in it is a file-chunk tag beside `MAD1`, not a texture
format.

**The USB freeze is not the driver's**: vico reports the PC still
freezes after Velocity9x was uninstalled. Nothing for this record
beyond that.

## One build, not a Windows 95 build (2026-11-29)

Decided against separate Windows 95 packages. On `win95-minivdd`
(`5a2fc86e`) `loader.asm` defines `DDK_VERSION` as `400h` ahead of
`VMM.INC` in every build, and the `-Win40Compat` switch is gone.
Unlike `WIN40COMPAT`, that keeps the Windows 98 VMM declarations, so
the Rage 128 AGP ring stays in the image; its entry now asks
`Get_VMM_Version` and refuses below `040Ah`, before any GART call.
`run-checks` passes on the branch merged with main; all eight
families' packaged `V9XMINI.VXD` carry SDK `0400`, device `4F9Ch`
(DDB at `1000h`, intel-gma's at `1800h`). Not booted on Windows 95 or
Windows 98 yet.

### On Windows 98 (2026-11-29)

`run-release-checks.ps1` on the four machines online and one 86Box guest, build
`a391def1-dirty`
([record and evidence](../probe/win95-single-build-win98-2026-11-29/release-checks.md)):

- Netbook GMA 950 (intel-gma): all 8 files installed, 7 of 7 probe
  runs pass; no verdict changed from 1.1.0.
- M-5CAPM3 X1300 (ati): 8 of 8 installed, every probe passes, so the
  400h mini-VDD loads and serves the ati aperture on Windows 98.
- M-7V636C RIVA 128ZX (nvidia): 8 of 8 installed; V9XGLIDP BlendHalf
  and V9XD32 T21 fail, both as in the 1.1.0 checks.
- M-XP7053 Carrizo (ati): staged, reset, and never checked in again
  (relay last seen 05:36:56Z, the reset). The same restart also moved
  its agent from 0.19.0 to 0.20.1. Cause not known: a boot hang on
  this build, the agent update, or the machine switched off. Its
  owner has not been asked.

- 86Box `Win86SE`, emulated ViRGE/DX (s3), boots 711 to 712
  ([record](../probe/win95-single-build-win98-2026-11-29/86box/release-checks.md)):
  8 of 8 installed; V9XGLIDP FogTable and V9XD32 T21 fail, the same
  two the real ViRGE/DX failed in the 1.0 checks
  ([virgedx-1.0](../probe/virgedx-1.0-2026-11-27/2026-11-27-0.61.0-release-checks.md)).

Not covered: 3dfx, matrox, sis, vbe (A8U4I5 and the Haswell were
offline).

## Still open

- The Carrizo: find out why it did not come back.
- `win95-minivdd` was merged to main on 2026-11-29 without these: the
  remaining families on Windows 98 (3dfx, matrox, sis, vbe) and the 486
  on Windows 95 are still owed, now against main.
- The 486 VLB s3 run of the same build.
- The Windows 95 version (4.00.950, A, B or C): OSR2 updated the VDD.
- The table size the Windows 95 VDD returns, logged by the mini-VDD
  before the check, on any Windows 95 machine (the 486 VLB was offline
  on 2026-11-28).
