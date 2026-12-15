# VMware 3D surfaces live in RAM, are copied to the screen, and must not set the screen-target table

Date: 2026-12-15. Plan: [vm family](../plans/vm-family.md), Phase 5, before
the HAL's engine is written. Machine: the VMware Workstation 26.0.1 Win98 SE
guest, default settings, 1024x768 at 16 bpp, boot 31, agent 0.20.1. Tool:
`V9XSV3D.EXE`, `/vram` and `/present`. Evidence:
[vm-phase5-2026-12-15/](../probe/vm-phase5-2026-12-15/).

[Guest-backed objects draw](2026-12-15-vm-guest-backed-3d-executes.md).
Three questions decided what a driver around them looks like.

## 1. A surface cannot be used where DirectDraw put it

DirectDraw's surfaces are in the adapter's frame buffer memory. `/vram` put
the probe's memory objects (MOBs) over that memory instead of allocated
pages. Nothing was drawn or written back in any stage, and the host's log
gives the reason: `PhysMem_GetPPNListDiscontiguous: 0 non main-mem BPN`.
A MOB must be ordinary guest RAM.

## 2. Copying a finished frame to the screen is affordable

`/present` draws into a target in RAM that has the screen's pitch, has the
host write it back, and copies it to the visible screen with the CPU:

| Per frame, full sync | 256x256 | 1024x768 |
| --- | --- | --- |
| Clear, one triangle, write back | 1.4 ms | 2.1 ms |
| CPU copy to the screen | 0.2 ms | 0.6 ms |

The 1024x768 figures are the mean of 50 frames. `BIND_GB_SURFACE_WITH_PITCH`
is honoured: every word inside the target was written and none beside it.
The host's capture shows the result
([picture](../probe/vm-phase5-2026-12-15/present-on-desktop.png)).

This is a floor, not a game's frame: one triangle, and no textures changing.

## 3. Setting the screen-target object table blanks the display

With the fifth object table (screen targets) set, the host logged its
screen destroyed, and every host capture taken meanwhile was one pixel. The
screen came back when the table was taken away. With only the first four
set, the screen stays and the pictures are the same. The guest cannot see
this happen: its frame buffer reads back as normal throughout.

So the driver sets four tables. Screen targets would be a different way to
present, with the whole desktop in one; they were not tried.

## The engine this gives

The GeForce 210's shape (`d3d_nv50.c`), which keeps tiled copies of linear
surfaces, with the copies in RAM:

- DirectDraw's surfaces stay where they are. Each render target, depth
  buffer and texture in use has a copy: a MOB and a host surface.
- A texture's copy is refreshed when the `surface_written` hook says its
  pixels changed.
- A target is drawn in its copy, and written back and copied to the frame
  buffer before anything reads the original: `wait_idle`, which Flip, Lock
  and Blt pass through.
- **The mini-VDD** allocates one fixed, contiguous block at start-up, when
  contiguous memory is easiest to get, and the HAL hands it out in pages.
  Every MOB is then a `RANGE`, and no page lists are needed. The probe got
  4 MiB contiguous on a running desktop.

## The block and the detection, in the driver (boot 32)

The 16-bit driver asks at its first mode set, which is during Windows'
start, rather than the mini-VDD at `Device_Init` as first planned: by then
it knows whether the host has 3D, and a guest without it gives up nothing.
It asks for an eighth of the machine's RAM, 8 to 32 MiB
(`v9x_vm_pool_bytes`, host-tested), halving on a refusal. On this 512 MiB
guest, from `V9XHW.INI`
([file](../probe/vm-phase5-2026-12-15/V9XHW-pool-boot32.INI)):

| Key | Value |
| --- | --- |
| Vm3D | ready |
| VmRamPages | 130788 |
| VmPoolBytes | 33554432, the first size asked for |
| VmPoolPhysical | `1DB2A000` |

`V9XSV3D /present` still drew its pictures on that boot with the screen
intact. `Vm3D=` otherwise says `no-objects`, `no-device` (3D off in the
virtual machine) or `no-memory`; none of those was run.

**Nothing uses the block yet.** It must not ship before the HAL's engine
does: a guest with 3D on would lose the memory for nothing.

## Not known

- What the block costs a guest with little memory in practice. Under 64 MiB
  of RAM none is asked for.
- Depth buffers, blending, fog, and several textures at once.
- Whether `SVGA_REG_TRACES` picks up the CPU copy cheaply at high frame
  rates; only its result was looked at.
