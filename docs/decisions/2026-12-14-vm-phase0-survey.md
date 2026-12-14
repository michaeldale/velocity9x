# What the virtual adapters expose: vm family Phase 0 (2026-12-14)

Phase 0 of [docs/plans/vm-family.md](../plans/vm-family.md). One read-mostly
survey, `V9XVMS.EXE` (`tools/diag/vm_survey_win32.c`,
`scripts/build-vm-survey.ps1`), run once per host and adapter. Build
`d1cd7c1e-dirty` (the tool itself was the uncommitted change).

Evidence: [vm-phase0-2026-12-14/](../probe/vm-phase0-2026-12-14/).

Reference headers: Mesa `src/gallium/drivers/svga/include`, revision
`32552010d1e0243948aebd6b6642ba9aeb979004` (2022-11-30), the local copy in
`build/external/audit/mesa`.

## What the tool does

- Scans every PCI bus for display-class functions and records ids, command
  word and BARs.
- For a known virtual id with an I/O BAR, treats the BAR as the SVGA II
  index/value pair: records the initial `SVGA_REG_ID`, negotiates down from
  `SVGA_ID_2`, reads the register file, and with `SVGA_CAP_GBOBJECTS` reads
  all 262 `SVGA3D_DEVCAP_*` values through `SVGA_REG_DEV_CAP`.
- When any virtual id was found, reads the Bochs DISPI registers at
  01CEh/01CFh, probes which ID values the device takes (restored), and
  reads the maxima with `VBE_DISPI_GETCAPS` (the enable register is
  restored; the ENABLED bit is never changed).
- It does not touch the FIFO. The FIFO capability word and the legacy 3D
  caps are written by the host only after a driver has set the FIFO up,
  which needs BAR2 mapped and changes display state. The Phase 1 driver
  logs them instead.

## Machines

| Host | Version | Guest | Adapter id | Agent |
| --- | --- | --- | --- | --- |
| VMware Workstation | 26.0.1 build 25688693, `virtualHW.version = "19"`, `mks.enable3d = "TRUE"` | `build/vmware-win98` | 15AD:0405 at 00:0F.0 | 0.18.0 via 127.0.0.1:9890 |
| QEMU `-vga vmware` | 11.1.0, `-machine pc` | Stage 1 qcow2, `snapshot=on` | 15AD:0405 at 00:02.0 | 0.6.1 via 127.0.0.1:9891 |
| QEMU `-vga std` | 11.1.0, `-machine pc` | same | 1234:1111 at 00:02.0 | same |

VirtualBox is not installed yet; its three adapters are still owed.

**The VMware guest is not clean.** It runs VMware Tools' own Win9x display
driver (`C:\WINDOWS\SYSTEM\VMX_SVGA.DRV`, 19,040 bytes, and
`VMX_SVGA.VXD`), so SVGA mode was already on: `Enable=1`, `ConfigDone=1`,
`GuestId=5003`, 1310x787 at 32 bpp. The survey read a device that another
driver had configured. That does not change the capability registers, but
the Phase 1 tests need our driver installed in place of VMware's. It is also
a reference: what VMware's driver programs can be read back here.

## Results

### SVGA II

| Register | VMware 26 | QEMU 11.1 `vmware` |
| --- | --- | --- |
| Initial / negotiated id | `SVGA_ID_2` / 2 | `SVGA_ID_2` / 2 |
| Capabilities | `FDFFC3E2` | `000000E3` |
| Cap2 | `00006FFF` | `00000000` |
| VRAM / FB size | 16 MiB / 4,132,864 (`003F1000`) | 16 MiB / 16 MiB |
| FIFO (MemSize) | 256 KiB | 64 KiB |
| Max width x height | 2360 x 1773 | 2368 x 1770 |
| MemRegs (FIFO registers) | 291 (`123h`) | 0 |
| GMR max ids / pages | 64 / 65,536 | 0 / 0 |
| ScreenTarget max | 8192 x 8192 | 0 |
| MOB max size | 1 GiB | 0 |
| DevCapSource | register | none |

VMware's capability bits: RECT_COPY, CURSOR, CURSOR_BYPASS, CURSOR_BYPASS_2,
8BIT_EMULATION, ALPHA_CURSOR, 3D, EXTENDED_FIFO, MULTIMON, PITCHLOCK,
IRQMASK, DISPLAY_TOPOLOGY, GMR, TRACES, GMR2, SCREEN_OBJECT_2,
COMMAND_BUFFERS, CMD_BUFFERS_2, GBOBJECTS, CMD_BUFFERS_3, bits 29 and 30
(not named in the pinned header), and CAP2_REGISTER. DEAD1 (bit 25) is
clear.

QEMU's `E3h` is RECT_COPY, CURSOR, CURSOR_BYPASS, CURSOR_BYPASS_2, and
**bit 0**, which the pinned header no longer names. Bit 0 was
`SVGA_CAP_RECT_FILL` in older VMware headers (recalled, not checked against
a copy here). So QEMU may offer a fill command that VMware 26 does not;
Phase 2 must test it before using it.

The plan's guess that `SVGA_CAP_RECT_FILL` might be absent holds for
VMware: there is no fill capability there. Phase 2's fills on VMware are
CPU fills plus an update, or a 3D clear.

### SVGA3D device caps (VMware only)

From `SVGA_REG_DEV_CAP`, all 262 in the INI:

| Cap | Value | Meaning |
| --- | --- | --- |
| 3D (0) | 1 | 3D present |
| VERTEX_SHADER_VERSION (4) | 7 | `SVGA3DVSVERSION_30` |
| FRAGMENT_SHADER_VERSION (6) | 13 (`0Dh`) | `SVGA3DPSVERSION_30` |
| MAX_TEXTURE_WIDTH/HEIGHT (19, 20) | 32768 | |
| MAX_VERTEX/FRAGMENT_SHADER_INSTRUCTIONS (27, 28) | 65535 | |
| DXCONTEXT (95) | 1 | VGPU10 DX contexts present |
| SM41 (244) | 1 | |
| SM5 (258) | 1 | |

VMware 26 with a host GPU offers both: the legacy SM 3.0 shader caps and
DX contexts up to SM 5. **Whether the legacy command set is still accepted
is not shown by caps**; only submitting legacy commands (Phase 5a) can
show it. The `vmotion.svga.*` lines Workstation wrote into the `.vmx` at
power-on (`baseCapsLevel = "9"`, `sm5 = "1"`) agree with the register caps.

### Bochs DISPI

| | VMware 26 | QEMU `vmware` | QEMU `std` |
| --- | --- | --- | --- |
| ID at boot | `FFFF` (not decoded) | `B0C5` | `B0C5` |
| Bochs ids taken | - | B0C0-B0C5 | B0C0-B0C5 |
| VirtualBox ids taken | - | none | none |
| VRAM (64 KiB units) | - | `0100h` (16 MiB) | `0100h` (16 MiB) |
| Max via GETCAPS | - | 16000 x 12000 x 32 | 16000 x 12000 x 32 |
| Enabled at survey | - | no (Windows on planar VGA) | `0041h`: 1024x768x16, LFB, our `vbe` driver |
| Virtual width x height | - | - | 1024 x 8192 |

QEMU's SVGA II adapter is built on its VGA core, so it decodes DISPI as
well. VMware's does not. QEMU's 16000 x 12000 maximum is the DISPI
register limit, not what 16 MiB holds.

`std`'s BAR0 is the 16 MiB framebuffer (prefetchable) and BAR2 a 4 KiB
MMIO block (`FEBD0000`); there is no I/O BAR, so the survey did not try
SVGA II on it. Subsystem `1AF4:1100`.

**Y offset moves the scanout on QEMU `std`.** `/pan` wrote Y_OFFSET =
192 (a quarter of 768) for eight seconds; the register read back `00C0`
and was restored to 0. A monitor `screendump` taken inside the window
([before](../probe/vm-phase0-2026-12-14/qemu11-std-before-pan.png),
[during](../probe/vm-phase0-2026-12-14/qemu11-std-during-pan.png)) shows
the desktop moved up 192 lines (the dialog's title bar from y=350 to
y=158) with black below line 576, the VRAM past the desktop. The software
pointer moved with it, being drawn into the framebuffer. So DISPI flips
by Y offset are usable on QEMU (Phase 3).

A first `/pan` run showed nothing: agent 0.6.1's `exec` returns only when
the program exits, so that screendump was taken after the restore. The
second run started the exec in the background and dumped at +4 s.

## What this settles

- SVGA II negotiation reaches `SVGA_ID_2` on both hosts that have it.
- VMware's register-level caps include screen objects 2, GMR2, command
  buffers and guest-backed objects; QEMU's SVGA II has none of them, only
  copies, cursors and possibly fills. The family must run on the QEMU
  subset (FIFO commands, `SVGA_CMD_UPDATE`) and use the rest only where
  its cap bit is set.
- 3D exists only on VMware (so far). QEMU's `vmware` adapter has no 3D.

## Not settled

- Decision 1 (legacy SVGA3D or VGPU10): VMware advertises both. It waits
  for VirtualBox's caps and for a legacy-command test in Phase 5a.
- The FIFO capability word (cursor bypass 3, screen object, reserve) on
  both hosts: read by the Phase 1 driver after it sets the FIFO up.
- Bit 0 of QEMU's capabilities.
- VirtualBox VMSVGA, VBoxSVGA and VBoxVGA: all three rows of the plan's
  "recalled" table are still unmeasured.
- The VMware guest's own driver: Phase 1 installs ours over `VMX_SVGA`,
  so keep a copy of the guest's display class key first.

## Housekeeping

- The VMware guest's agent relay now listens on 127.0.0.1:9890
  (`build/vmware-win98/agent-forward.py`), off the 86Box 9869 convention.
  QEMU forwards 127.0.0.1:9891 and its monitor is on 55591. The VMware
  guest's agent is 0.18.0; the QEMU disk's is still 0.6.1 (snapshot mode
  would discard an update).
- `win98.vmx` now has `mks.enable3d = "TRUE"`; the previous file is kept
  as `win98.vmx.pre-3d`.
- QEMU 11 refuses `pc-i440fx-4.2`; `-machine pc,acpi=off` was used. Each
  boot of the snapshot disk runs ScanDisk and the new-hardware wizard for
  the `vmware` adapter, neither of which blocks the agent.
