# vm: the FIFO's STOP pointer is used without a range check, so a bad value reads as a near-empty ring

Filed 2026-12-19 from a read-only code review (Claude, for Michael). Found by
reading; nothing built or run. Low priority: it needs a host that writes a bad
`STOP`.

## The fault, as read

`v9x_vm_fifo_room` (`vm_policy.c:119-133`) computes the bytes in use from
`next_cmd` and `stop`, then returns `(max - min) - used - 4`. All values are
unsigned.

Both callers check `NEXT_CMD` against `MIN` and `MAX`, but not `STOP`:

- the HAL, `v9x_svga_room` (`eng_svga.c:150-155`, `:162`);
- the 16-bit driver, `v9x_vm_fifo_reserve` (`vm_hw16.c:465-472`, `:479`).

If `STOP` is below `MIN`, above `MAX`, or not a multiple of 4, `used` can be
larger than `max - min - 4`. The subtraction then wraps to nearly 4 GiB, the
room test passes, and the writer overwrites commands the host has not read.

## Fix

Refuse when `STOP` is outside `[MIN, MAX)` or not dword-aligned, as `NEXT_CMD`
already is, and let the caller give up the same way. Add a host test in
`tests/host/test_vm.c` with `STOP` below `MIN` and above `MAX`. It should fail
before the fix.
