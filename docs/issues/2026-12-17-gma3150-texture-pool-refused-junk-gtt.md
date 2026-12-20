# The GMA 3150 never got its texture pool: the BIOS leaves the GTT unset past stolen memory

Filed 2026-12-17 from
[GitHub issue 73](https://github.com/michaeldale/velocity9x/issues/73): an Acer
NAV50 (GMA 3150, `8086:A011`, 2 GiB) on 1.9.0 (`911e582a`). **Fixed; the
reporter confirmed it on the chip (test build `80a134c4`, 2026-12-17); merged
to main 2026-12-20.**

## Report

3DMark 2001 SE draws many textures white, and overlays and decals as white
boxes; in Nature one covers most of the screen. Above 640x480x16 it ends with
an out-of-video-memory error.

## Cause

`INTELGTT.TXT` from the reporter's `V9XDIAG`:

```
[IntelPool]
PhysPages=0007F4F9
PlanOffset=00800000
PlanBytes=02000000
Result=refused-alloc
Reason=00000005
```

Reason 5 is "entries differ". Before it takes the 8,192 GTT entries above
stolen memory, the mini-VDD asks that they all hold one value, the scratch PTE
a 945's BIOS fills them with. `INTELGTT.BIN`, the whole table, has 8,186 zeros
there and six strays:

| Entry | Value |
|---|---|
| 8FBh | `20000000` |
| DC8h | `00000001` |
| F17h | `00080000` |
| 117Eh | `00000080` |
| 1614h | `10000000` |
| 1EE7h | `00200000` |

One bit each, with longer runs of `00000000` and `FFFFFFFF` further up. That is
what DRAM holds at power-on: this BIOS writes the entries of stolen memory and
no others. Any one stray refuses the whole pool.

The other GMA 3150 on file does the same. TOMMO33's capture of 2026-10-20
([`INTELGTT.TXT`](../probe/tommo33-pineview-gen3-2026-10-20/INTELGTT.TXT)) has
`FFFFFxxx` strays from entry 7FFh on. It predates the pool on this chip
([2026-12-03](../decisions/2026-12-03-g31-texture-pool.md)), which was enabled
from the G31's run and never run here.

So the NAV50 had 8 MiB for the desktop, Z, back buffers and every texture. The
white is what the same shortage drew on the
[945GM](2026-12-17-gen3-texture-pool-refused-at-512-mib.md) and the
[netbook](2026-11-07-gma950-3dmark2001se-dragothic-sky-white.md). The zip holds
no draw counters from the 3DMark session, so that link is by likeness, not
measured.

## Fix

The check is not asked of Pineview or the G33/G31, the same design: both keep
the GTT in its own block of DRAM (GGC's GGMS field, 1 MiB on the NAV50). Haswell
was already excused for the same reason. What protects the entries is
unchanged: each is saved first, written, read back, and put back as found if
any does not match. Nothing else on Windows 98 uses them.

The other Gen3 chips and the GM965 keep the check. The captures on file from
the 945GSE, 915GV and GM965 all pass it. The GL40's
(`w9qi3dab-gl40-audit-2026-11-08`) would not, but the GM45 has no pool.

No host test: the check is in the mini-VDD and reads the live GTT.

## Not covered

- The pool mapped on a GMA 3150, and 3DMark 2001 SE with it.
- The out-of-memory error above 640x480x16. The pool holds textures only. The
  front, back and Z buffers still share the 8 MiB, less 1 MiB kept for the
  ring, so a large mode at 32 bpp may still not fit.
- `[IntelPool]` should read `Result=mapped` or `kept` on the next report.

## On the chip (test build `80a134c4`)

The reporter, 2026-12-17 and 2026-12-20 (issue 73; files
[V9XDIAG110test.zip](https://github.com/user-attachments/files/36515464/V9XDIAG110test.zip),
read 2026-12-20):

- 3DMark 2001 SE "looks much better. Even the transparency on the leaves works
  properly in Nature now", 1098 at 640x480x16; 3DMark reports 64 MB of video
  memory. `INTELGTT.TXT`: `[IntelPool] PlanBytes=02000000 Result=kept`.
- The demo at 640x480x16 runs to its end. At 32 bpp it stopped with an
  out-of-video-memory error after "Insert Disk 2", as the first point above
  expected: no log of that run was taken (the zip's two snapshots are 1.9.0
  ones from 2026-12-16).
- "The Polaroid photos in the ending credits scroll are flying by much too
  quickly." Not looked into: no snapshot of that run either.
