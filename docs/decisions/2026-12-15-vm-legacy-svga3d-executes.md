# VMware 26 runs the legacy SVGA3D commands, but only with guest-backed objects off

Date: 2026-12-15. Plan: [vm family](../plans/vm-family.md), Phase 5a, and
the measurement Decision 1 waited for. Machine: the VMware Workstation
26.0.1 Win98 SE guest (`build\vmware-win98`, `virtualHW.version = "19"`,
`mks.enable3d = "TRUE"`), agent 0.20.1, boots 28 to 30, on the `vm` driver
already installed there. Tool: `V9XSV3D.EXE` with `SV3MAP.VXD`
(`scripts/build-svga3d-probe.ps1`), build `b0d2569c-dirty` (the probe was
the uncommitted change). Evidence:
[vm-phase5-2026-12-15/](../probe/vm-phase5-2026-12-15/).

## The question

VMware advertises both the legacy SVGA3D command set, which has Direct3D
9's fixed function, and DX contexts with SM 4 and 5 shaders. The
[Phase 0 survey](2026-12-14-vm-phase0-survey.md) could not say whether the
legacy commands are still executed.

## What the probe does

Four stages through the command FIFO, each ended by a fence and a full
sync: a 64x64 A8R8G8B8 render target cleared; a one-colour pre-transformed
triangle; the same triangle with red, green and blue corners; the same
triangle through an 8x8 nearest-filtered texture. No shader is used. Every
stage is read back by `SURFACE_DMA` into off-screen frame buffer memory
that held a guard pattern, so nothing needs a guest memory region yet.

## Measured

| | Default | `svga.enableGBObjects = "FALSE"` | Default again |
| --- | --- | --- | --- |
| Boot | 28 | 29 | 30 |
| FIFO 3D hardware version | 0 | `00020001` | 0 |
| FIFO 3D caps block | empty | filled | empty |
| Fences | complete | complete | complete |
| Pixels written, of 4096 | 0 in every stage | 4096 in every stage | 0 in every stage |
| Result | not executed | executed | not executed |

With the setting off, all four stages are right
([picture](../probe/vm-phase5-2026-12-15/legacy3d-stages.png)):

- the clear is exact;
- the triangle covers 1,176 pixels, the count Direct3D 9's fill rule gives
  for corners (8,8), (56,8), (8,56) with pixel centres on integers. A
  half-pixel centre, as in OpenGL and Direct3D 10, would give 1,128;
- all 1,176 textured pixels are exactly one of the two texels.

**By default the host drops the commands silently.** The fences after them
still complete and nothing is logged, so a driver cannot take a completed
fence as proof of a draw. The FIFO's 3D hardware version is the test: zero
means no legacy 3D.

Announcing the guest's version (`SVGA_FIFO_GUEST_3D_HWVERSION`, then
`CONFIG_DONE` cleared and set) made no difference by default, and was not
needed with the setting off.

## The setting

`svga.enableGBObjects` is a string in `vmware-vmx.exe`, where a Scheme
fragment beside it reads its default from the virtual hardware version
(`hwversion-get-bool "svga.enableGBObjects"`). So a guest made with an
older hardware compatibility may have legacy 3D without any setting.
**Which version changes it was not tested.** The setting is not documented
by VMware as far as we know, and a later release could drop it.

With it off the host also withdraws the DX side: the `.vmx` then recorded
`sm41 = "0"` and `sm5 = "0"`. A machine offers one path or the other.

## What this means for Decision 1

| | Legacy commands | Guest-backed objects |
| --- | --- | --- |
| Works on a default VMware 26 guest | no: one `.vmx` line | yes, by its caps |
| Fixed function | yes, measured | unknown for its D3D9-level contexts; DX contexts need generated SM 4 shaders |
| Guest memory | frame buffer DMA is enough to start | object tables and page lists, owned by the mini-VDD |
| VirtualBox | unmeasured | unmeasured |

**Recommended: legacy first.** The probe already draws what Direct3D 5 to 7
needs, and the cost to a user is one line in the `.vmx`. The driver can
tell which it has from the FIFO's version, so a default guest simply keeps
software Direct3D. **The decision is Michael's and is not taken here.**

**Taken later the same day:** guest-backed objects
([record](2026-12-15-vm-guest-backed-3d-executes.md)). The "unknown" in the
fixed-function row above turned out to be yes, which removes this
recommendation's main reason.

## Found on the way

`vm_hw16.c` keeps its own copy of `NEXT_CMD` (`v9x_vm_fifo_next`). Any other
writer leaves it stale, and the driver's next cursor shape would then be
written over the other's commands. The probe avoids it by filling exactly
one lap of the ring. A HAL that shares this FIFO cannot: the 16-bit driver
must read `NEXT_CMD` back before each command, and both sides must hold
the Win16 lock. That is the first change Phase 5a's transport needs.

## Not known

- Which physical GPU drew. The host's log names its Vulkan renderer, not
  the device; this PC has an RTX 4060 and an AMD integrated GPU.
- Speed. The first draw took 55 ms, which is likely the host compiling its
  pipeline; nothing else was timed.
- Depth, blending, fog, 16 bpp targets, and presenting to the screen.
- Whether the rest of the driver behaves with guest-backed objects off: the
  guest reached its desktop and ran the probe, nothing more.
