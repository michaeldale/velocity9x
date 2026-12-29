# GMA 950: the netbook stops answering in 3DMark03's Game Test 3

Opened 2026-12-29. Machine: the netbook (GMA 950, 945GSE), Windows 98 SE,
boot 530, 3DMark03 at 1024 x 576 x 32, `VSync=2`. Driver: the code of
`0f4495d7c` (main with
[`gen3-dx9-states`](../decisions/2026-12-29-gen3-dx9-states.md) merged),
built before the merge was committed.
Evidence: [`../probe/gen3-3dmark03-merged-2026-12-29/`](../probe/gen3-3dmark03-merged-2026-12-29/).

**Status: open, cause unknown. Seen once.**

## Seen

- Game Tests 1 and 2 ran through. Game Test 3 drew at least two frames.
- The last good screenshot was at 18:28:58. The next, begun about 11 seconds
  later, never came, and from then on the agent and ping were both silent.
  Other machines on the network answered.
- The screen has not been looked at yet, so a hang, a blue screen and a lost
  network adapter are all possible.

Earlier drivers got through Game Test 3 on this machine (boots 495 to 503,
2026-12-22 and 23) and stopped only at Game Test 4's out-of-memory message.

## What was different this time

- Blending, depth bias, sampler states and volumes are claimed and drawn at
  DDI 9. 3DMark03 takes them: it lists "Max Anisotropy: 4", and Game Tests 2
  and 3 now draw their lights
  ([white areas](2026-12-22-gen3-3dmark03-white-areas.md)).
- Main's own changes since 1.13.1 to the shared Direct3D code.
- A frame grab (`V9XTRACE -grab:2x5`) was armed about half a minute before,
  so the driver may have been writing 1.7 MB frames to disk. Game Test 2 was
  not grabbed.
- This machine has also stopped at an idle desktop from its USB network
  adapter, twice ([issue](2026-11-13-netbook-usb-bugcheck-fe-at-idle.md)).

## Next

1. What the screen shows, before the power cycle.
2. Game Test 3 alone, same driver, no grab. If it passes, the grab or chance.
3. If it stops again, the four state groups one at a time.
