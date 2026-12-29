# GMA 950: the netbook stops answering in 3DMark03's Game Test 3

Opened 2026-12-29. Machine: the netbook (GMA 950, 945GSE), Windows 98 SE,
boot 530, 3DMark03 at 1024 x 576 x 32, `VSync=2`. Driver: the code of
`0f4495d7c` (main with
[`gen3-dx9-states`](../decisions/2026-12-29-gen3-dx9-states.md) merged),
built before the merge was committed.
Evidence: [`../probe/gen3-3dmark03-merged-2026-12-29/`](../probe/gen3-3dmark03-merged-2026-12-29/).

**Status: open, cause unknown. Seen once in two runs; see the second run
at the end.**

## Seen

- Game Tests 1 and 2 ran through. Game Test 3 drew at least two frames.
- The last good screenshot was at 18:28:58. The next, begun about 11 seconds
  later, never came, and from then on the agent and ping were both silent.
  Other machines on the network answered.
- Michael found a blue screen and power-cycled it. Its text is not recorded.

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

## Second run, the same day (boot 531)

The same installed driver, 3DMark03 with the same settings, no frame grab and
no network traffic from 18:40:30, while Game Test 1 was loading, to 18:48:02.
**Game Tests 1 to 3 ran through**, and it ended at Game Test 4's
out-of-video-memory message, as every earlier driver does.

The agent's log from the first run (`AGENT.LOG`, boot 530) ends at 18:23:08 on
the machine's clock with two downloads opened in the same second,
`V9XGRAB0.BMP` and a screenshot, 1.7 MB each, over the USB wifi adapter. That
is about when it stopped. Two downloads had overlapped earlier on that boot,
between tests, without harm.

Boots 532 and 533, the same evening with later HALs, ran Game Test 3 through
as well, again without traffic: three clean runs.

What this leaves:

- The driver alone does not stop the machine every time. Three clean runs make
  it less likely, and do not clear it.
- The transfers over USB under 3D load are as good a suspect. This machine's
  two earlier stops were `KeBugCheckEx FE`, the USB driver's
  ([issue](2026-11-13-netbook-usb-bugcheck-fe-at-idle.md)).
- The blue screen's text would mostly settle it: `KEBUGCHECKEX` with code
  `fe` is USB, "fatal exception 0E" with an address in `B04xxxxx` is
  Velocity9x's HAL.

Later the same evening the machine stopped at a restart with the USB driver's
`KeBugCheckEx FE`, this time photographed
([issue](2026-11-13-netbook-usb-bugcheck-fe-at-idle.md)). That is a third
stop of that kind here, and makes USB the likelier cause of this one too. It
does not show it: this one's text was not recorded.

## Next

1. The text, if anyone remembers it.
2. Do not download from this machine while a 3D test runs. If it stops
   without traffic, the four state groups one at a time.
