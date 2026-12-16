# A 512 MiB machine never got the Intel texture pool, and 3DMark 2001 SE drew white

Filed 2026-12-17 from
[GitHub issue 59](https://github.com/michaeldale/velocity9x/issues/59): the
first run on a 945GM (`8086:27A2`), a Fujitsu LifeBook P1620, test build
`c36443e8`. Fixed in source the same day; not run on the reporter's laptop.

## Report

The desktop and pointer are right. Quake 3's demo001 at 640x480 draws
correctly, 11.9 fps. 3DMark 2001 SE runs, with:

- Car Chase: a silver car where it should be red, and no sky;
- Dragothic: the sky flickers;
- Lobby: the main character turns white at times;
- Nature: right at first, then objects turn into white blocks.

## Cause

`INTELGTT.TXT` from that session:

```
[IntelPool]
PhysPages=0001F493
Result=refused-plan
Reason=00000001
```

Reason 1 is "under 512 MiB of RAM". Windows reported 500.6 MiB. The pool's
rule compared what Windows reports with 512 MiB itself, and what it reports is
always less than is fitted, or than `MaxPhysPage` allows. The netbook, capped
at exactly 1 GiB, reads 130 pages under. So no machine with 512 MiB, or capped
to it, could pass. The laptop has 2 GiB; Windows 98 sees 500 MiB of it.

Without the pool it had the 8 MiB the BIOS set aside for the desktop, Z and
every texture. The snapshots agree: `MipTreeDeclined` reached 26,419, last
reason 4 (no room), with 0 draws refused of 4,023,513. Quake 3 failed to create
1,741 textures and threw out 1,735.

The white is the fault
[the netbook showed on 2026-11-07](2026-11-07-gma950-3dmark2001se-dragothic-sky-white.md):
Dragothic's sky was white without the pool and drew with it.

## Fix

The pool now follows the memory Windows reports (Michael, 2026-12-17):

| Reported | Meant for | Pool |
|---|---|---|
| 448 MiB and up | 512 MiB | 32 MiB |
| 224 MiB and up | 256 MiB | 16 MiB |
| over 128 MiB | | 8 MiB |
| 128 MiB or less | | none |

It replaces decision 1 of
[2026-11-12](../decisions/2026-11-12-intel-gen3-texture-pool-decisions.md), and
applies to every chip with the pool, the HD 4600 included. A host test with the
reporter's page count failed before the change.

## On the netbook (GMA 950, `MaxPhysPage` lowered)

| Boot | Driver | Reported | Pool |
|---|---|---|---|
| 436 | before | 511.5 MiB | refused, reason 1 |
| 437 | fixed | 511.5 MiB | 32 MiB, mapped; probes 7 of 7 |
| 438 | fixed | 255.5 MiB | 16 MiB, mapped; probes 7 of 7 |
| 439 | fixed | 191.5 MiB | 8 MiB, mapped; probes 7 of 7 |

The cap is back at 1 GiB (boot 440, 32 MiB mapped). Boot 439 took over two
minutes to answer after its restart, once; it came up without help.

## Not covered

- 3DMark 2001 SE with the fix, anywhere. Whether all four of the reporter's
  faults are this one is for their next run to say. `TwoUnitDeclined` was also
  126,560 there, not looked into: two-texture draws that were not taken whole.
- The HD 4600 with less than 512 MiB.
- How a game fares on a 192 MiB machine with 8 MiB less for Windows.
