# GMA 900 draws from the vertex buffer: probes pass, 3DMark 2001 SE completes

Date: 2026-12-23

Status: **measured on one machine**, M-NGMX0T, an Acer laptop on remote help
(915GM / GMA 900 `8086:2592`, Pentium M 1.5 GHz, Windows 98 SE,
1024x768x32). Its texture pool is the full 32 MiB. Step 7 of
[the vertex buffer plan](../plans/gen3-vertex-buffers.md), the first of its
three chips.
Evidence: [`../probe/gen3-vertex-buffers-gma900-2026-12-23/`](../probe/gen3-vertex-buffers-gma900-2026-12-23/).

Boot 15 runs the whole intel-gma set built from a clean `1d232dc4`; nine of
nine installed files match the package. Boot 14 ran `45829815`, from before
the vertex buffer.

## Probes

- The release-check set exits 0, eight of eight. V9XD32 passes at DDI 5, 6
  and 7. Its T9 goes whole to the engine at DDI 6 and 7 and by the core's
  list path at DDI 5, with the right pixels on both.
- V9XDDP completes.
- V9XD9 fails the same seven rows as the netbook. Over two runs of it 54 draws
  came from the arena and four were declined, 27 and two a run, as there.

## 3DMark 2001 SE

Two full runs at 1024x768x32, low detail: **288** and **284**.

| Counters since boot 15 | After run 1 | After run 2 |
|---|---:|---:|
| Indexed calls sent whole | 165,837 | 327,682 |
| Sent back to the list path | 4,884 | 9,718 |
| of those, for a vertex past the guard band | 4,884 | 9,718 |
| Batches the engine refused | 8 | 12 |
| `BreadcrumbAbandoned` | 0 | 0 |
| `RingSpaceTimeouts` | 0 | 0 |
| `BreadcrumbLagPollsMax` | 34,840,000 | 35,300,000 |

Four of the refused batches are the probes'. The other eight, four a run,
were not looked into.

Twelve frames were grabbed, ten of them in run 2 (`3dmark-frames.png`). None
shows missing or wrong geometry. One is washed out to white, HUD included,
taken for the explosion's flash, and one is black, between tests. They were
not compared with another card's.

## The drain fix matters here too

The [drain that gave up on a busy chip](../issues/2026-12-23-gen3-drain-gives-up-on-a-busy-chip.md)
did so on this machine as well: boot 14's session ends with
`BreadcrumbAbandoned=14` and `RingSpaceTimeouts=20`. That session held more
than one 3DMark run (84 Direct3D contexts), so the count is not per run, and
boot 15 also has the vertex buffer. Which of the two changes ended the ring
timeouts is not known.

The longest wait for one sequence on boot 15 was 35,300,000 polls. At the
measured 261 cycles a poll that is about 6 s at 1.5 GHz, nine times the old
limit, with the chip finishing batches throughout. Which test it was in, and
how many frames were queued at the time, were not recorded.

## Not covered

- GMA 3100 (M-XE3N3X, last seen 2026-12-05) and GMA 3150 (M-BWCR7F, last
  seen 2026-10-20): both offline.
- A game, 3DMark03, and OpenGL or Glide beyond the probes.
- Driver time: no profile was taken.
