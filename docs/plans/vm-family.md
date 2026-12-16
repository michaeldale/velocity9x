# A `vm` family: VMware, VirtualBox and QEMU virtual adapters, 2D to SVGA3D

Date: 2026-12-14. Status: **Phase 0 measured on VMware 26 and QEMU 11
([record](../decisions/2026-12-14-vm-phase0-survey.md)); VirtualBox owed.
Phase 1 first slice done: the `vm` family sets modes through SVGA II on
VMware and DISPI on QEMU `-vga vmware`
([record](../decisions/2026-12-14-vm-phase1-register-modes.md)); QEMU std
moved here, `vbe` names no card
([record](../decisions/2026-12-15-qemu-std-moves-to-vm.md)). Owed in
Phase 1: the blank DOS text
([issue](../issues/2026-12-15-vm-dos-box-text-without-glyphs.md)).
Phase 2 first slice done: the SVGA II FIFO comes up on VMware, and
Decision 2 is taken (traces)
([record](../decisions/2026-12-15-vm-svga-fifo-and-traces.md)). Copies
by `SVGA_CMD_RECT_COPY` were correct but slower than the CPU on VMware,
so they stay on the CPU (branch `vm-fifo-copies`, not merged;
[record](../decisions/2026-12-15-vm-fifo-copies-slower-than-cpu.md)).
The pointer is the host's (cursor bypass 3;
[record](../decisions/2026-12-15-vm-host-cursor-bypass3.md)), so Phase 2
is done on VMware. Phase 3 first slice: flips on DISPI (QEMU) taken by
the driver, VMware's declined to DirectDraw's copy, V9XD32 passes on both
([record](../decisions/2026-12-15-vm-dispi-flips.md)). VMware flips by
screen object 2 were not built: under screen objects a flip is a host copy
and the desktop loses traces
([record](../decisions/2026-12-15-vm-no-screen-object-flips.md)). Owed:
V9XD9's missing device on the software HAL, 3DMark 2000 (needs an
installer). Done:
1366x768 on DISPI
([record](../decisions/2026-12-15-vm-1366-padded-pitch.md)), the DOS box
round trip ([record](../decisions/2026-12-15-vm-dos-box-round-trip.md)). Before
1.8.0 ships: QEMU std on the release checks (its users move to `vm`).
Phase 5 started. Decision 1 is taken: guest-backed objects, which draw
fixed-function triangles on a default VMware 26 guest with no shader
([record](../decisions/2026-12-15-vm-guest-backed-3d-executes.md)); the
legacy commands need a `.vmx` setting
([record](../decisions/2026-12-15-vm-legacy-svga3d-executes.md)). The
HAL's engine draws: Direct3D, OpenGL and Glide probes pass on the VMware
guest and 3DMark 99 MAX completes
([record](../decisions/2026-12-15-vm-svga3d-engine-draws.md)). Owed before a
release: QEMU with the same build.**
Requested in [GitHub issue 40](https://github.com/michaeldale/velocity9x/issues/40).
This plan supersedes the feature records
[no VMware SVGA II support](../issues/2026-11-06-no-vmware-svga-ii-support.md)
and [Bochs DISPI unused](../issues/2026-11-06-bochs-dispi-modes-and-flips-unused.md).
It turns the [SVGA3D review](vm-svga3d-softgpu-review.md) into phases.

## Decided (Michael, 2026-12-14)

- **Scope:** SVGA II 2D first, then the Bochs display interface, then
  host-GPU 3D through SVGA3D, all in this plan.
- **Packaging:** one new `vm` family for every virtual adapter. QEMU's
  `1234:1111` moves to it from `vbe`, which keeps its `PCI\CC_0300`
  fallback.
- **VirtualBox:** Michael installs VirtualBox 7 on the dev machine (it
  needs admin). A Win98 guest is then built in it.
- **VMware guest:** Claude may start, stop and reset the Workstation guest
  (vmrun, headless included) and edit its `.vmx` without asking, as with
  the 86Box guests.

## Adapters and what they speak

| Host | Adapter | PCI id | Interface |
| --- | --- | --- | --- |
| VMware Workstation | SVGA II | `15AD:0405` | SVGA II: index/value I/O ports, FIFO, SVGA3D |
| VirtualBox VMSVGA | SVGA II | `15AD:0405` | SVGA II, VirtualBox's implementation |
| VirtualBox VBoxSVGA | VBoxSVGA | `80EE:BEEF` | SVGA II registers under VirtualBox's id (recalled; Phase 0 confirms) |
| VirtualBox VBoxVGA | VBoxVGA | `80EE:BEEF` | Bochs DISPI (recalled; Phase 0 confirms) |
| QEMU `-vga vmware` | SVGA II | `15AD:0405` | SVGA II, partial (no 3D, no GB objects; measured), plus Bochs DISPI |
| QEMU `-vga std` | Bochs | `1234:1111` | Bochs DISPI: ports `01CEh`/`01CFh` |

VBoxSVGA and VBoxVGA share a PCI id. The family must tell them apart by
the interface it finds, not by the id. That is the same rule as the
"detect by the DISPI ID register" line in the Bochs record.

Everything in the "recalled" rows is from memory and gets measured in
Phase 0 before any code depends on it.

**Reference:** `svga_reg.h` and the SVGA3D headers from Mesa (MIT), local
copy in `build/external/audit/mesa/src/gallium/drivers/svga/include/`.
Pin the revision in the Phase 0 record. Note that `SVGA_CAP_RECT_FILL` is
absent from that header: fills may have no 2D command at all, and Phase 0
must find out.

## Test machines, all on this PC

- **VMware Workstation 26.0.1.**
  - The guest is `build\vmware-win98\win98.vmx` (Win98 SE, 512 MB, IDE,
    vlance NIC).
  - Agent 0.18.0 answers through `start-agent-forward.ps1` on
    127.0.0.1:9890 (moved from 9869 on 14 Dec). Start the guest with
    `vmrun -T ws start ... nogui`, which skips Workstation's UI dialogs.
  - The guest runs VMware Tools' own `VMX_SVGA` display driver. Phase 1
    replaces it.
- **QEMU 11.1** (`C:\Program Files\qemu`).
  - There is an old Win98 qcow2 in `C:\QemuVMs`
    ([handoff](../handoffs/2026-08-25-qemu-win98-fresh-install-current-state.md)).
  - Its agent is 0.6.1 and needs updating.
  - Run it as `-vga vmware` and as `-vga std`, with `-machine pc,acpi=off`
    (QEMU 11 dropped `pc-i440fx-4.2`), agent on 127.0.0.1:9891.
- **VirtualBox 7, once Michael installs it.** One guest, switched between
  VMSVGA, VBoxSVGA and VBoxVGA.

Ports must not collide with 86Box: 9869 is the 86Box convention, so the
VM guests move to their own ports, recorded in the Phase 0 record.

## Phases

### Phase 0: measure each host, read-only

A survey tool, V9XVMS.EXE, run on each guest and adapter. It reads and
writes nothing beyond what it needs to identify the device:

- **SVGA II.**
  - ID negotiation: the highest `SVGA_ID_n` accepted.
  - `SVGA_REG_CAPABILITIES` and `CAP2`.
  - VRAM, FB and FIFO sizes; maximum width and height.
  - FIFO capabilities (`SVGA_FIFO_CAPABILITIES`): cursor bypass 3, screen
    objects, 3D hardware version.
  - With `SVGA_CAP_3D`, the 3D device caps through `SVGA_REG_DEV_CAP`:
    whether DX contexts (VGPU10) exist, the shader models, and whether the
    legacy SVGA3D command set is still accepted.
- **Bochs DISPI.** The ID register value, the maximum resolution, the
  VRAM size, and whether the Y-offset registers move the display.
- **VBoxSVGA vs VBoxVGA.** What the same `80EE:BEEF` id exposes in each
  mode.

The result is a decision record per host, with the INI files. Every later
phase quotes it. Decision 1 is taken here.

### Phase 1: the `vm` family

- Family manifest, INF and package:
  - binds `15AD:0405`, `80EE:BEEF` and `1234:1111`;
  - moves `1234:1111` out of `vbe`;
  - updater release `HardwareIds` follow.
- The updater's `vbe` fallback rule: a card on `vbe` today may move to
  `vm` on update. `v9x_release_family_for` already allows moves off
  `vbe`; check that it allows this one.
- Mode set and desktop:
  - With SVGA II, any resolution up to the host maximum, at 8, 16 and
    32 bpp, from a generated mode list.
  - With DISPI, the same.
  - With neither, VBE modes as today.
  - With SVGA II enabled, screen changes are reported to the host by
    FIFO `SVGA_CMD_UPDATE`. GDI draws on the CPU and the family reports
    dirty rectangles. Decision 2 picks how.
- **Acceptance:** the desktop on VMware, QEMU `vmware` and QEMU `std` at
  two depths, with a size that no VBE list has, such as 1366x768.
  check-tree, build-host and run-checks green.

### Phase 2: SVGA II 2D on the host

- Screen copies by `SVGA_CMD_RECT_COPY` where the capability is
  present, for GDI and DirectDraw. **Measured 2026-12-15: slower than the
  CPU for GDI on VMware (53 against 19 us for 256x256 at 16 bpp), so not
  taken there**; DirectDraw is to be timed before it is built.
- Fills: whatever Phase 0 found. Otherwise CPU fills plus an update.
- A hardware pointer: alpha cursor or cursor bypass 3, from Phase 0.
  **Done 2026-12-15 on VMware:** `SVGA_CMD_DEFINE_CURSOR` with the XOR
  mask at the screen's depth, cursor bypass 3 for the position.
- **Acceptance:** V9XDDP fills and copies pass; the pointer shows without
  a trail; screen updates are timed against Phase 1.

### Phase 3: DirectDraw flips and Direct3D on the CPU

- Flips:
  - SVGA II: by screen objects (`SVGA_CAP_SCREEN_OBJECT_2`) if Phase 0
    shows them, otherwise by an update copy. **2026-12-15: by DirectDraw's
    own copy; screen objects give no flip (record above). Corrected the
    same day: DirectDraw makes no copy
    ([issue](../issues/2026-12-15-declined-flips-show-every-other-frame.md)).**
  - DISPI: by the Y-offset registers.
- Direct3D through the existing software rasteriser, the same as other
  families without a 3D engine.
- **Acceptance:** V9XDDP flip rows taken rather than declined;
  V9XD32 and V9XD9 run; 3DMark 2000 completes (score recorded, not
  compared).

### Phase 4: VirtualBox

- **2026-12-15 (Michael):** `80EE:BEEF` was dropped from the family for
  the first release with it, since nothing had run on VirtualBox; it
  stays on `vbe`'s class fallback. Phase 4 adds it back with its device
  entry, backend id and manifest chip. VMSVGA presents VMware's
  `15AD:0405` and so binds to `vm` already, unmeasured.
- Repeat the Phase 1 to 3 acceptance on VirtualBox's VMSVGA, VBoxSVGA and
  VBoxVGA.
- Record any difference from VMware's SVGA II as host-specific behaviour,
  not as a reason to fork the code (same design, same fix).

### Phase 5: SVGA3D, Direct3D on the host GPU

A new engine under the render interface, like the chip engines. The
Direct3D HAL, OpenGL ICD, Glide and 3DCIF front ends then reach it
unchanged.

- **5a, transport.**
  - Command submission: FIFO 3D commands or command buffers, by Phase 0.
  - Fences.
  - Guest memory regions (GMR or MOB) for textures and vertex data,
    owned by the mini-VDD.
  - Contexts and surfaces created and destroyed.
  - Acceptance: one cleared render target read back. **Met by a probe
    2026-12-15** (V9XSV3D), with a flat, a Gouraud and a textured
    triangle; not yet by the HAL.
  - Done 2026-12-15: `vm_hw16.c` reads `NEXT_CMD` back before each command,
    so a second writer can share the FIFO.
  - Design measured 2026-12-15
    ([record](../decisions/2026-12-15-vm-3d-surfaces-live-in-ram.md)):
    surfaces need copies in RAM, as frame buffer memory cannot back them;
    a frame goes to the screen by a write-back and a CPU copy (2.7 ms at
    1024x768x16); the screen-target table must not be set.
  - Done 2026-12-15: the driver detects 3D (`SVGA_CAP_GBOBJECTS` and device
    cap 0) and the mini-VDD gives it one contiguous block (32 MiB on the
    test guest, `Vm3D=ready`).
  - Done 2026-12-15: the `VM_SVGA3D` engine type, `eng_svga.c` and
    `d3d_svga.c`, which write the FIFO under the Win16 lock.
  - A completed fence does not prove a draw: the host drops commands it
    does not take without a word.
- **5b, a triangle.**
  - Render target, depth buffer, vertex buffer and draw, with the
    fixed-function state commands. No shader generator is needed for them.
  - Surface copies on the GeForce 210 engine's pattern (`d3d_nv50.c`):
    refreshed by `surface_written`, written back by `cpu_access` (in
    `wait_idle` until 2026-12-16).
  - **Done 2026-12-15**, with textures, Z16 and D24S8, stencil, blending,
    fog, colour keys and full-screen flips by a copy. V9XD32, V9XGLP and
    V9XGLIDP pass
    ([record](../decisions/2026-12-15-vm-svga3d-engine-draws.md)).
  - Done 2026-12-15: mipmaps and two texture stages (same record).
  - Done 2026-12-16: 3DMark 2001 SE completes and looks right, after two
    fixes: surfaces written back one at a time, and a texture heap in guest
    RAM ([record](../decisions/2026-12-16-vm-3dmark2001-half-frames.md)).
  - Done 2026-12-16: DirectX 8 pixel shaders, cube maps, bump formats and
    DXT. V9XD32's T19 passes and 3DMark 2001 SE runs all its tests
    ([record](../decisions/2026-12-16-vm-pixel-shaders.md)).
  - Done 2026-12-16: DirectX 9 with pixel shader 3.0 (DDI 9)
    ([record](../decisions/2026-12-16-vm-directx9-shaders.md)).
  - Done 2026-12-16: the Aliens vs. Predator 2 demo, a DirectX 7 game, plays
    ([record](../decisions/2026-12-16-vm-avp2-demo.md)).
  - Done 2026-12-16: 3DMark03 completes
    ([record](../decisions/2026-12-16-vm-3dmark03.md)).
  - Next: a DirectX 8 or 9 game, and flips where there is no engine
    ([issue](../issues/2026-12-15-declined-flips-show-every-other-frame.md)).
- **5c, the Direct3D HAL rows.**
  - V9XD32 and V9XD9 on the host GPU.
  - Then 3DMark 2000 and 2001 SE complete.
- **5d, OpenGL and Glide.** Through the existing front ends: the Quake 3
  demo and a Glide game.
- **5e, VirtualBox's 3D.** Run the same rows on VMSVGA 3D.
- Every 5x step needs Workstation's `mks.enable3d = "TRUE"` (on in the
  test guest since Phase 0). Workstation's 3D needs a host GPU driver, which this
  PC has.

### Phase 6: release

- Add the VMware, QEMU and VirtualBox guests to the release checks
  (`release-machines.psd1`).
- Add an install section for VM users: which adapter to choose in each
  host.
- Reply on issue 40.

## Decisions owed

1. **SVGA3D protocol** (after Phase 0): the legacy SVGA3D command set if
   both VMware 26 and VirtualBox 7 still accept it, since it carries
   D3D9-era fixed function, or VGPU10 (DX contexts, SM4 shaders) if
   legacy is gone or partial on either host. Choosing VGPU10 adds the
   shader generator to 5b. **Taken 2026-12-15 (Michael): guest-backed
   objects**, a third way the two above missed: a default guest takes them,
   and their contexts keep fixed function
   ([record](../decisions/2026-12-15-vm-guest-backed-3d-executes.md)).
   VirtualBox is unmeasured.
2. **How GDI's drawing reaches the host** (Phase 1): an update per GDI
   call, a dirty-rectangle list flushed on a timer, or the screen shadow
   other families use. **Taken 2026-12-15:** `SVGA_REG_TRACES` on where
   the adapter offers it, no updates from GDI; measured on VMware, where
   clearing it stops CPU drawing reaching the host
   ([record](../decisions/2026-12-15-vm-svga-fifo-and-traces.md)).
3. **Whether `vm` should also cover Hyper-V's legacy adapter or other
   hosts.** Out of scope unless asked.

## Not in this plan

- Hosts other than VMware Workstation, VirtualBox and QEMU.
- Shared folders, clipboard and VM tools integration: display driver only.
- Assigning a physical GPU to a VM (see the SVGA3D review).
