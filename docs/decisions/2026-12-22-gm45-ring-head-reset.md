# GM45 ring bring-up: HEAD checked after START, the ring stopped first

Date: 2026-12-22

Status: **from a contributor's machine, not measured here.** GitHub PR
77 by sdz (commit `2171ea19`), on a GMA 4500MHD (8086:2A42) under
Windows 98 SE. Reworked here (the commit after it); no G4x machine was
run for this record.

## What was seen

On some boots, Direct3D programs ran and took input, but drew missing or
partial geometry; a reboot could bring them back. The PR gives no
register dump of a bad boot and no count of boots before and after.

## Why the ring

Linux met the same part's quirk in 2009: commit 50aa253d ("i915: Fix up
ring initialization to cover G45 oddities", Keith Packard): writing
RING_START sometimes left RING_HEAD holding START's contents, so the
command parser began fetching from the wrong place. Linux rewrites HEAD
to 0 after START, checks it, and refuses the ring if it is still not 0
after the enable. It applies that to every part of the generation.

## What the mini-VDD does now (`V9xMini_I9xx_Ring_Open`)

For the four G4x rows the family binds (2A42 GM45, 2E22 G45, 2E12 Q45,
2E32 G41; `V9xGm45RingTarget`), from a disabled, empty ring:

1. Refuse if someone else holds MI_MODE's STOP_RINGS; set it (masked
   write) and wait for MODE_IDLE.
2. CTL 0, checked (bit 10 ignored: the contributor read it set while the
   ring is stopped); TAIL 0; START written and read back; HEAD written 0
   and its offset checked.
3. The enable written and checked; STOP released and checked; CTL
   checked exactly; HEAD's offset read 256 times as 0 (the contributor
   saw a stale HEAD appear after the release).
4. Any failed check retries from 1, four times, then gives up with STOP
   released and no ring (Direct3D off for the boot, as any refused ring).

Every other Intel row keeps the plain sequence.

## Not settled

- The contributor's measurements behind bit 10 and the stale HEAD after
  release are not in the PR; a register dump from a bad boot would
  settle which steps are needed.
- G45, Q45 and G41 take the sequence by design, not by measurement.
