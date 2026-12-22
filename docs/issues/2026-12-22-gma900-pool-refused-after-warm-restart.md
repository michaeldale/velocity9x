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

## On the machine (`5961f989`, 2026-12-22)

The eight files the updater had installed were swapped by a `WININIT.INI`
rename; `V9XMINI.VXD`, `V9XDISP.DRV` and `V9XHAL.DLL` match the package by
SHA-256. Two agent `reboot`s (`ExitWindowsEx(EWX_REBOOT | EWX_FORCE)`):

- Boot 12: `[IntelPool] Result=mapped`
  (`INTELGTT-5961f989-boot12.TXT`). The GTT read before the map held the
  scratch PTE across the whole pool window, so this boot did not test the
  fix: boot 10, the one before, had mapped nothing.
- Boot 13: `Result=mapped` again (`INTELGTT-5961f989-boot13.TXT`), and again
  the window held only the scratch PTE before the map, though boot 12 had
  mapped the pool. This BIOS **did** rewrite the GTT on both agent
  restarts.

So the leftover on boot 10 is not reproduced. The mini-VDD cannot return a
mapped pool to state 0 within a boot (`V9xMini_I9xx_Pool_Map` releases only
from state 1), and boot 10 read `StateBefore=0`, so the entries came from an
earlier boot. The updater restarts with `ExitWindowsEx(EWX_REBOOT)`, the
same call as the agent without `EWX_FORCE`. What made the BIOS skip the
refill between boots 9 and 10 is unknown. The fix does not depend on it.

3DMark 2001 SE, the owner's settings (1024x768x32, Z24, double buffer),
Benchmark: device creation now succeeds, and the run stops one step later
with `P_D3D::allocateMap - CreateTexture ( for a rendertarget) failed :
D3DERR_OUTOFVIDEOMEMORY` (`3dmark2001se-5961f989-boot13-error.log`,
`.png`). Render-target textures go to stolen memory only
(`v9x_d3d_place_pool_wanted`, `d3d_place.c`), and at 1024x768x32 the front
and back buffers take 6 MiB of the 6.1 MiB stolen heap. This is the
32 bpp limit noted in the GMA 3150 record, not this defect. Placing render
targets in the pool would be a design change, not made here. 16 bpp was
not run.

## With render-target textures in the pool (`45829815`, 2026-12-22)

That design change was planned and built
([plan](../plans/gen3-render-targets-in-the-pool.md)), and passed V9XD9
PoolRT9 on the netbook
([record](../decisions/2026-12-22-gen3-render-target-in-the-pool-netbook.md)).
It was installed here by WININIT, with DRV, VxD and HAL hash-matched; one
agent reboot, boot 14, pool `Result=mapped`. The owner had hit the
render-target error again on 5961f989 just before.

3DMark 2001 SE with the owner's settings (1024x768x32, Z24, double buffer,
all 17 tests), run by the agent: **268 3DMarks**, finished at 14:38. Every
test produced a number (`3dmark2001se-45829815-results*.png`):

| Test | Result |
|---|---|
| Car Chase low / high | 4.7 / 2.0 fps |
| Dragothic low / high | 5.1 / 2.7 fps |
| Lobby low / high | 3.2 / 1.4 fps |
| Nature | 0.8 fps |
| Fill rate single / multi | 32.4 / 52.5 MTexels/s |
| High polygon 1 / 8 lights | 0.8 / 0.8 MTriangles/s |
| EMBM / DOT3 | 4.6 / 1.8 fps |
| Vertex shader / pixel shader / advanced PS | 4.9 / 7.6 / 1.6 fps |
| Point sprites | 0.4 MSprites/s |

The driver's counters after the run (`V9XSNA7-45829815-after-3dmark2001.INI`):

- `TargetPoolPlaced=323`, `TargetPoolRefused=0`, `TargetPoolBound=1259`;
  346 `target-in-pool` lines in V9XD7.LOG.
- The Z buffer went to the pool too (`depth-in-pool 00800000`).
- `I9xxDrawsSubmitted=879933`, `I9xxDrawsRefused=89`.
- `Dp2Clear2Refused=28`, `D3dTextureRefusedBounds=16`,
  `DrawsIntoPresented=458`.

These numbers are recorded, not compared. The refusals are not traced.
No frame was grabbed or looked at, so whether the render-to-texture
effects draw right is not shown. 3DMark's score window says "Not enough
tests run for a 3DMark score" in a hidden static, which belongs to its
own layout; the 268 is shown.
