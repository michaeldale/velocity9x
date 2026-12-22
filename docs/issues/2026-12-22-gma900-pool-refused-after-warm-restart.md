# The GMA 900 lost its texture pool after a warm restart: the BIOS left the previous boot's pool in the GTT

Filed 2026-12-22. Tom Rossell's Acer (915GM, GMA 900 `8086:2592`, 8 MiB
stolen), remote help `M-NGMX0T`, on released 1.10.0 (`824ab1e6`). Evidence:
[`tommo33-gma900-1.10.0-2026-12-22/`](../probe/tommo33-gma900-1.10.0-2026-12-22/).

## Report

3DMark 2001 SE does not start. At 1024x768, 32 bpp, Z24, double buffer
it stops with `setFullscreen - creating the device failed :
D3DERR_OUTOFVIDEOMEMORY` (`3dmark2001se-error.log`, `.png`). 3DMark reads
8 MB local and no AGP memory.

The owner had updated from 0.19.0 to 1.10.0 with the updater that day: the
agent log shows boots at 12:23, 12:25 and 12:31, each a Windows restart. The
error was on the third.

## Cause

`INTELGTT.TXT` from that boot:

```
[IntelPool]
PhysPages=0003FF67
MappedBytes=04000000
PlanOffset=00800000
PlanBytes=02000000
Result=refused-alloc
Reason=00000005
```

Reason 5 is "entries differ" (`V9xMini_I9xx_Pool_Alloc`, `loader.asm`): the
mini-VDD asks that the GTT entries the pool will take all hold one value, the
scratch PTE. `INTELGTT.BIN`, the whole table read the same boot (not kept in
the tree, 256 KiB):

| Entries | Value |
|---|---|
| 0000h-07BEh | stolen memory, `7F800001` upward |
| 07BFh-07FFh | `7FFBE001` (scratch) |
| 0800h-27FFh | `0306F001` upward by 4 KiB, one unbroken run |
| 2800h-FFFEh | `7FFBE001` (scratch) |
| FFFFh | `7FFBF001` |

Entries 800h to 27FFh are exactly the pool's plan (32 MiB at aperture offset
8 MiB), and they map 32 MiB of system RAM in one run. Everything around them
is the BIOS's scratch page. So an earlier 1.10.0 boot that day mapped the
pool, the Windows restart did not make this BIOS rewrite those entries, and
the next boot's mini-VDD refused what it found: its own previous pool. The
BIOS fills the table at a cold start; whether it does so at every cold start
was not tested.

Without the pool the desktop, back buffer and Z share 7.7 MiB of stolen
memory. A 1024x768x32 front, back and Z24 need 9 MiB, so device creation
fails. With the pool, Gen3 can place the Z buffer there (`d3d_i9xx.c`).

The hypothesis that the BIOS's own DVMT placed the run is not supported: it
would not match the driver's pool plan entry for entry.

## Fix

The uniformity check is dropped for every part on the BAR3 path: the 945GSE,
945GM, 945G, GMA 900 (915GM/G) and, as before, the G33/G31 and Pineview. The
GMA 900 is the 945's design, and any 945-design BIOS that skips the GTT on a
warm restart would refuse the same way. Only the GM965 is still checked.

What protects the entries is unchanged: each is saved first, written, read
back, and put back as found if any does not match. Nothing else on Windows
98 uses them. The check was guarding against an owner that does not exist,
and on this machine it refused the driver's own leftovers.

Not chosen: putting the scratch PTE back at Windows exit. It does not cover a
crash, a power loss or `reset` (CF9h), and the leftover is harmless to the
next boot either way.

No host test: the check is in the mini-VDD and reads the live GTT.

## Not covered

- The fixed build on `M-NGMX0T`: the pool mapped after a warm restart, and
  3DMark 2001 SE at 1024x768x32 with it.
- Whether the netbook's 945GSE BIOS rewrites the GTT on restart. It has
  mapped the pool across many boots, so it seems to, but no capture after a
  warm restart was compared.
- That a cold start alone gets the pool on 1.10.0 here (the owner's
  workaround until the fix ships).
