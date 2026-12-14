# The SVGA II FIFO on VMware, and how GDI's drawing reaches the host (Decision 2)

Date: 2026-12-15. Plan: [vm family](../plans/vm-family.md), Phase 2 first
slice, and Phase 1's Decision 2. Machine: the VMware Workstation 26.0.1
Win98 SE guest (`build\vmware-win98`), agent 0.18.0, boot 12. Build: main
76b0cfb6 plus this change, uncommitted at the time of the run (dirty).
Evidence: [`docs/probe/vm-phase2-2026-12-15/`](../probe/vm-phase2-2026-12-15/).

## What changed

After an SVGA II mode set, `vm_hw16.c` now brings up the command FIFO:

1. Reads `MEM_START`, `MEM_SIZE` and, with `SVGA_CAP_EXTENDED_FIFO`,
   `MEM_REGS`.
2. Chooses MIN and MAX with `v9x_vm_fifo_layout` (`vm_policy.c`,
   host-tested). MIN is the register block rounded up to a page. MAX is the
   FIFO's end or 64 KiB, whichever is less, so one 16-bit selector covers
   it.
3. Maps it with DPMI 0800h (`V9XVMFIFOMAP`, new in `runtime.asm`) and
   describes `V9xEngineSel` over it.
4. Writes MIN, MAX, NEXT_CMD and STOP, then `CONFIG_DONE`.
5. Sets `SVGA_REG_TRACES` where `SVGA_CAP_TRACES` is offered.
6. Sends one full-screen `SVGA_CMD_UPDATE` and a sync. The FIFO counts
   as ready only if STOP has then caught up with NEXT_CMD, which shows the
   host read it.

A later mode set finds the FIFO configured and only drains it. Any failure
is recorded in `VmFifo=` and leaves the mode standing. A failed sync also
clears `CONFIG_DONE`, which hands the screen back to the host's own
tracing.

QEMU is unaffected: `v9x_vm_choose_interface` still picks DISPI there, so
the FIFO code does not run on either QEMU adapter. It was not exercised on
QEMU `-vga vmware`'s SVGA II.

## Measured on VMware 26

From [V9XHW.INI](../probe/vm-phase2-2026-12-15/vmware-boot-V9XHW.INI):

| Key | Value |
| --- | --- |
| VmFifo | ready (first boot) |
| VmFifoPhysical | `FE000000` (BAR2) |
| VmFifoBytes | 262144 |
| VmFifoRegs | 291 |
| VmFifoMin / VmFifoMax | `1000h` / `10000h` |
| VmFifoCaps | `0000077F` |
| VmTraces | 1 |

FIFO capabilities `77Fh` are:

- FENCE, ACCELFRONT, PITCHLOCK, VIDEO, CURSOR_BYPASS_3, ESCAPE and
  RESERVE (bits 0-6);
- GMR2 / 3D_HWVERSION_REVISED, SCREEN_OBJECT_2 and DEAD (bits 8-10).

SCREEN_OBJECT (bit 7) is clear. So the plan's pointer choice is settled:
cursor bypass 3 is offered (Phase 2). Phase 3 flips can use screen objects
2.

The FIFO stayed ready across:

- a switch to 1366x768x32 and back to 1024x768x16 (host captures
  [1366](../probe/vm-phase2-2026-12-15/vmware-traces-4-1366.png) correct,
  pitch 5472);
- a full-screen DOS box, which reached 720x400 text
  ([capture](../probe/vm-phase2-2026-12-15/vmware-traces-7-full.png)) and
  returned to the desktop at 1024x768 when its `CHOICE` timed out.

## Decision 2: traces, measured

The question was how GDI's CPU drawing reaches the host once the FIFO is
on. The options were an update per GDI call, a dirty list flushed on a
timer, or a screen shadow. svga_reg.h says traces stop when the FIFO is
enabled unless `SVGA_REG_TRACES` is set.

`V9XVMS /traces` (new switch) tested that under the running driver:

1. Cleared TRACES for eight seconds while filling a red square at
   (100,100)-(300,300) every half second on the screen DC.
2. Restored TRACES for eight seconds while filling a green one.

Host-side `vmrun captureScreen`, pixel (200,200):

| Capture | Traces | Pixel | |
| --- | --- | --- | --- |
| before | 1 | (255,150,156) | wallpaper |
| +5 s | 0 | (255,150,156) | wallpaper: the red square never reached the host ([capture](../probe/vm-phase2-2026-12-15/vmware-traces-1-off.png)) |
| +13 s | 1 | (0,255,0) | the green square ([capture](../probe/vm-phase2-2026-12-15/vmware-traces-2-on.png)) |
| +21 s | 1 | (255,150,156) | repainted |

The register read back 0 and then 1
([INI](../probe/vm-phase2-2026-12-15/vmware-traces-V9XVMS.INI)).

**Decided:** where `SVGA_CAP_TRACES` is offered, the family keeps traces
on and GDI draws on the CPU with no update calls. That is VMware 26 (caps
`FDFFC3E2`). Hardware commands (copies, later) report their own result,
as `SVGA_CMD_RECT_COPY` does.

An adapter without the cap would need updates of its own:

- QEMU's SVGA II (caps `E3h`) lacks it. It stays on DISPI, where QEMU
  tracks dirty pages itself.
- VirtualBox VMSVGA is unmeasured (Phase 4).

## What this does not show

- The cost of traces against update commands. That was not measured,
  only whether each reaches the host.
- Interrupt-time use of the FIFO. Nothing writes it outside a mode set
  yet; the copies and the pointer will (the next slices).
