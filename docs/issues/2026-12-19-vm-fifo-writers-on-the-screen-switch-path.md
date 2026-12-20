# vm: the 16-bit driver writes the SVGA FIFO from the screen-switch and VDD reset paths, which nothing shows run under the Win16 lock

Filed 2026-12-19 from a read-only code review (Claude, for Michael). Found by
reading; nothing built or run. Follows the open point in
[2026-12-15 vm guest-backed 3D](../decisions/2026-12-15-vm-guest-backed-3d-executes.md)
("Two writers at once are still not safe").

## The fault, as read

`eng_svga.c:16-18` says both FIFO writers run under the Win16 mutex. The HAL
writes at `NEXT_CMD` in `v9x_svga_submit` (`eng_svga.c:192-204`): it reads
`NEXT_CMD`, copies the batch in, then stores the new `NEXT_CMD`.

The 16-bit driver writes the same FIFO with `v9x_vm_fifo_reserve` and
`v9x_vm_fifo_put` (`vm_hw16.c:461-483`) from these paths, besides GDI's
`SetCursor`:

- INT 2Fh 4002h, `V9xScreenSwitch` → `ResetHiResMode` and
  `V9xCursorRestore` (`sswitch16.c:56-61`).
- The master VDD's `ResetHiResMode` callback (`ddi.c:2217-2247`) →
  `V9xHardwareReset` → `set_mode` → `v9x_vm_fifo_start`, which can write
  `SVGA_CMD_UPDATE` or re-initialise `MIN`/`MAX`/`NEXT_CMD`/`STOP`
  (`vm_hw16.c:518-596`), then `V9xCursorRestore` → `v9x_vm_cursor_define`
  (`vm_hw16.c:721-761`).

If either path runs while a Win32 thread is inside `v9x_svga_submit`, both
sides start from the same `NEXT_CMD` and one batch overwrites the other. A
`fifo_start` re-initialisation in that window would also move `NEXT_CMD` under
the HAL's copy.

The same applies to the SVGA register pair: both sides write the index port,
then the value port (`eng_svga.c:108-118`, and `v9x_vm_svga_read`/`write` in
`vm_hw16.c`). The HAL polls `BUSY` in `v9x_svga_room` and `v9x_svga_wait`
(`eng_svga.c:160-166`, `:241-248`). An interleaved index write would make one
side read or write the wrong register.

## Smaller, same cause

`V9xCursorMove` can be called at interrupt time (`vm_hw16.c:652-655`). It
rewrites the bypass fields and increments `CURSOR_COUNT` by read-modify-write
(`vm_hw16.c:708-718`, `:881-892`). Interrupting `V9xCursorSet` or
`V9xCursorHide` in the middle can leave a stale position or visibility for one
update. This is cosmetic.

## Not known

- Whether the Win16 lock is held on INT 2Fh 4002h and on the VDD's
  `ResetHiResMode` callback. `win16lock.c` samples DirectDraw callbacks only.
- Whether a DOS-box return can happen while a Direct3D program is submitting.
  The obvious case is a windowed 3D program running while the user leaves a
  full-screen DOS box.

## To do

- Measure the lock state on both paths (the `win16lock.c` sampler at
  `V9xScreenSwitch` and `ResetHiResMode`).
- Or remove the question: give the FIFO one owner, or take a lock both sides
  honour around `NEXT_CMD` and the index/value pair.
