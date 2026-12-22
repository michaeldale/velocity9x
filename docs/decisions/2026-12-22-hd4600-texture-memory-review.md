# HD 4600 texture memory: enough for DirectX 7 and 8 games, short for the last DirectX 9 ones

Date: 2026-12-22

Status: **review; nothing built.** Michael asked whether late Windows 98
games need more texture memory than the HD 4600 has.

## What there is

The i5-4570 has 32 MiB of stolen memory (the heap ends at 30.6 MiB) and a
32 MiB pool of system RAM. V9XD32 reads 57 MiB free for textures since the
vertex arena took 4 MiB, 61 before. The screen, depth buffer and render
targets come out of the same total. The machine has 2 GiB of RAM.

## What programs ask for

Published figures. Box requirements are the publisher's classes, not
measurements.

| Program | Asks for |
|---|---|
| UT2004 (2004, Windows 98) | 32 MB card, [64 MB recommended](https://beyondunrealwiki.github.io/pages/unreal-tournament-2004.html) |
| Far Cry (2004, [Windows 98 SE listed](https://technical.city/en/system-requirements/far-cry)) | 64 MB card, 128 MB recommended |
| GTA San Andreas (2005, [listed for 2000/XP](https://www.systemrequirementslab.com/cyri/requirements/grand-theft-auto-san-andreas/10289)) | 64 MB, 128 MB recommended |
| Need for Speed Underground 2 (2004, Windows 98 listed) | 32 MB, [128 MB recommended](https://www.systemrequirementslab.com/requirements/need-for-speed-underground-2/10225) |
| Doom 3 (2004, XP; runs on 98 patched) | [64 MB at least](https://www.tomshardware.com/news/doom-3-video-card-requirements,142.html) |

3DMark03's memory by test, from
[Beyond3D](https://beyond3d.com/content/articles/79):

| Game test | Textures | Vertex and index buffers | Card it wants |
|---|---:|---:|---|
| 1 | 16 MB | 7 MB | 32 MB |
| 2 | 80 MB | 7 MB | 128 MB |
| 3 | 64 MB | 21 MB | 128 MB |
| 4 | 50 MB | 63 MB | not stated |

## What our own runs show

`MipTreeDeclined` with reason 4 is a mip-mapped texture the heap had no
room for.

| Run on the 4570 | Free | Declined | Placed |
|---|---:|---:|---:|
| 3DMark 2001 SE, full (2026-11-19) | 61 MiB | 0 | 1,020 |
| UT2004 demo botmatch (2026-11-19) | 61 MiB | 0 | - |
| 3DMark03 (boot 567, 2026-12-22) | 61 MiB | 40 | 1,554 |
| 3DMark03 (boot 574, 2026-12-22) | 57 MiB | 280 | 4,618 |

One run each, counted from boot, so the last two rows are an indication
only: with 4 MiB less, more textures were refused and about three times as
many were placed. That would fit textures being evicted and reloaded, but
the runs were not made to compare it. What a program does after a refusal
was not looked at, and no late DirectX 9 game has been run here.

## Conclusion

- **DirectX 7 and 8 games: no.** The two heaviest measured never ran out.
- **The last DirectX 9 games: probably.** 3DMark03 runs out today, and
  three of the 2004-2005 titles above recommend 128 MB. That is an
  inference from requirements, not a game seen running out.

**Recommended:** a 96 MiB pool, 88 for textures and 8 for the arena, under
a 128 MiB mapping. That gives about 117 MiB free, a 128 MB card's class,
and lets each slot take a 4 MiB draw, twice today's limit.

- Only on machines with 1 GiB of RAM or more: the pool is locked and lost
  to Windows. Others keep 32 MiB.
- A 128 MiB mapping is already used on the Evergreen, GCN and Carrizo
  rows. The 4570's aperture is 256 MiB.
- **To measure first:** that the mini-VDD can allocate 24,576 fixed pages
  at boot, that the DPMI host maps 128 MiB on this machine, that the
  aperture's entries past 64 MiB are free, and that VMM32 has room left
  for a DOS box and a large program.
- It is a change to the mini-VDD, the 16-bit side and the HAL. The other
  Intel chips share the pool policy and keep 32 MiB until measured.
