# Decision 1: guest-backed objects, which draw fixed function on a default VMware guest

Date: 2026-12-15. Plan: [vm family](../plans/vm-family.md), Phase 5a and
Decision 1. Machine: the VMware Workstation 26.0.1 Win98 SE guest
(`build\vmware-win98`, `virtualHW.version = "19"`, no `svga.` setting
changed), agent 0.20.1. Tool: `V9XSV3D.EXE` with `SV3MAP.VXD`. Evidence:
[vm-phase5-2026-12-15/](../probe/vm-phase5-2026-12-15/).

## Decided (Michael, 2026-12-15)

Phase 5 is built on **guest-backed objects**, not on the legacy commands,
which a default guest drops
([record](2026-12-15-vm-legacy-svga3d-executes.md)).

## The open question, and the answer

That record listed fixed function in a guest-backed context as unknown, and
the plan expected this choice to need a shader generator. **It does not.**
The probe sends the same clear, render state, texture state and draw
commands as the legacy run. Only the objects differ:

| | Legacy run | Guest-backed run |
| --- | --- | --- |
| `.vmx` | `svga.enableGBObjects = "FALSE"` | default |
| Surfaces | the host's, by `SURFACE_DEFINE` | a MOB each, `DEFINE_GB_SURFACE` and a bind |
| Pixels in and out | `SURFACE_DMA` through frame buffer memory | written in the MOB, then `UPDATE_GB_SURFACE` or `READBACK_GB_SURFACE` |
| Context | `CONTEXT_DEFINE` | `DEFINE_GB_CONTEXT` bound to a 32 KiB MOB |
| Pictures | right | **byte for byte the legacy run's** |

The four pictures (clear, flat, Gouraud and textured triangle) were the
same 65,536 bytes in both runs, and again in a second guest-backed run on
the same boot, so taking the objects away at the end leaves the host able
to start over. No shader was sent.

## What it takes

- **Five object tables** (MOB, surface, context, shader, screen target), a
  page each here, given to the host by `SET_OTABLE_BASE`. **Corrected later
  the same day: four.** Setting the fifth, screen targets, blanks the
  host's display, which these runs did without it being noticed
  ([record](2026-12-15-vm-3d-surfaces-live-in-ram.md)).
- **MOBs** by physical page number: `PT_0` for one page, `RANGE` for
  contiguous ones. The probe's pages are fixed, zeroed and contiguous,
  from `_PageAllocate`. A pool of textures will not get contiguous pages,
  so the driver also needs the page-list formats (`PT_1`, `PT_2`), which
  were not tried.
- **The command FIFO** carries all of it. Command buffers are offered but
  were not needed.
- **3D is there** when `SVGA_CAP_GBOBJECTS` is set and device cap 0 reads 1.
  The FIFO's 3D version reads 0 on such a guest and says nothing.

## The 16-bit driver now shares the FIFO

Up to 1.8.0 `vm_hw16.c` kept its own copy of `NEXT_CMD`, so any other
writer left it stale and the next pointer shape would have been written
over that writer's commands. `v9x_vm_fifo_reserve` now reads `NEXT_CMD`
before each command and refuses an offset outside the ring.

Run on the guest at boot 31, the new `V9XDISP.DRV` installed (hash equal to
the package's). `V9XSV3D /advance` leaves `NEXT_CMD` where its commands end
instead of going round to where it began. Four runs, Notepad opened and
closed between them to change the pointer shape:

| Between runs | `NEXT_CMD` moved by | In pointer shapes of 2,208 bytes |
| --- | --- | --- |
| 1 and 2 | 30,912 | 14 |
| 2 and 3 | 13,248 | 6 |
| 3 and 4 | 13,248 | 6 |

Every gap is a whole number of 32x32 16 bpp `SVGA_CMD_DEFINE_CURSOR`
commands, so the driver carried on exactly where the probe stopped, the
ring's wrap included. All four runs drew all their pictures, and the
host's capture of the desktop afterwards is clean.

Two writers at once are still not safe: nothing holds them apart yet. The
HAL must hold the Win16 lock while it writes, as it does on the other
families, and whether GDI can call `SetCursor` outside that lock is not
settled.

## Not known

- Depth, blending, fog, 16 bpp targets, more than one texture stage.
- Presentation: a screen target replaces the frame buffer GDI draws in, and
  a readback into video memory costs a copy. Neither was measured.
- Speed, beyond each stage taking 0 to 5 ms with a full sync.
- VirtualBox, and VMware versions other than 26. An older host or hardware
  version without guest-backed objects would need the legacy path, whose
  commands are mostly these; it is not planned.
