# vm: after a full-screen DOS box the HAL is not told the adapter was disabled, and a 3D engine given up then stays off

Filed 2026-12-19 from a read-only code review (Claude, for Michael). Found by
reading; nothing built or run. Not the same fault as
[the missing glyphs](2026-12-15-vm-dos-box-text-without-glyphs.md).

## The fault, as read

On INT 2Fh 4001h, `leave_mode` writes `SVGA_REG_ENABLE = 0`
(`vm_hw16.c:926-933`). On the way back, `ResetHiResMode` (`ddi.c:2217-2247`)
sets the mode through `set_mode`. If the host has cleared `CONFIG_DONE`,
`v9x_vm_fifo_start` (`vm_hw16.c:518-596`) re-initialises the ring. Each mode
set increments `v9x_vm_mode_count` (`vm_hw16.c:899`).

The HAL rebuilds its guest-backed tables only when the generation in the
`gtt_linear_base` high word changes (`eng_svga.c:340-356`). That word is
written only when `fill_engine_descriptor` runs (`vm_hw16.c:202`,
`dd16.c:658-664`). `ResetHiResMode` does not run it. So after a DOS box the
HAL keeps using the object tables, context and MOBs it set up before.
Whether VMware keeps them across `ENABLE = 0` is not known.

If the host does not drain the FIFO while the adapter is off, a 3D program's
`v9x_svga_wait` gives up after `V9X_SVGA_WAIT_POLLS` (`eng_svga.c:48`,
`:241-248`). `v9x_svga_give_up` then clears `V9X_DD_ENGINE_VALID`
(`eng_svga.c:133-141`). Only `V9xDdCreateDriverObject` sets it again
(`dd16.c:685`, `:701`), and the DOS-box return does not call that. So 3D would
stay off until the next mode change or DirectDraw reset.

## Not known

- What VMware 26 does to `CONFIG_DONE`, the FIFO and guest-backed objects
  when `SVGA_REG_ENABLE` goes to 0 and back.
- Whether any record has run a Direct3D program across a full-screen DOS box
  on vm. None was found in `docs/issues` or the 2026-12-15 decision.

## To do

On VMware 26: start V9XD32 (or a windowed 3D program), go to a full-screen
DOS box and back, then run it again. Record `EngineStatus` and
`idle_timeouts` before and after. If the tables are lost, publish the
generation from `ResetHiResMode` too.
