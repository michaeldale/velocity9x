# GeForce GT 630 (GF108): back with DirectX 9.0c, the driver as it is

Date: 2027-01-01. Slice 0 of [the plan](../plans/nvidia-gf108-directx9.md). The PC is now
**M-5F8HGW** (was M-WR8B90): its owner reinstalled Windows 98 SE. DirectX 4.09.00.0904.
Evidence: [`docs/probe/gf108-dx90c-baseline-2027-01-01/`](../probe/gf108-dx90c-baseline-2027-01-01/).

**Every test is as on boot 65, and 3DMark 2001 SE gives 5588, from 5651.** Slice 0's gate is
met; 5588 is the number later slices are held to.

## Run

The PC came with the build posted on GitHub 88 (7d9044766, boot 4), by its files' hashes.
Boot 5 runs GitLab main 5d41fa418, whole set, `build/frozen-gf108-dx9base`.

| Test, boot 5, 1440x900x32 desktop | Result |
|---|---|
| V9XDDP | complete |
| V9XD32 /bpp16 | all rows pass but T26, which finds no DirectX 7 device; the same on 2026-12-31 |
| V9XD32 /bpp32 /z24 | pass, no failures |
| V9XGLP, V9XGLIDP | pass |
| V9XGDI, V9XMSW /cycle:4 | pass |
| V9XD9 | pass; most rows skip, as DirectX 9 is not offered. Pixel shaders 1.3, vertex 1.1 |

No engine fault file. Clocks raised to 810/1620 MHz on boot 4.

### 3DMark 2001 SE, build 330, boot 5

1024x768x32, 24-bit Z, compressed textures, D3D Hardware T&L; one run, two frames grabbed
on the way. No engine timeout, nothing refused.

| Test | Low | High |
|---|---|---|
| Car Chase | 59.6 fps | 42.7 fps |
| Dragothic | 59.7 | 39.1 |
| Lobby | 59.3 | 56.9 |
| Nature | 51.5 | |

Fill 433 and 2,968 MTexels/s; 16.4 and 15.6 MTriangles/s with one and eight lights; the
bump and shader tests 59 to 60 fps. So the screen's 60 Hz holds most of them, and the score
says little of what those could do. 1% under the old score in one run each is not taken for
a difference between the runtimes. The old run has no per-test figures on record.

## The owner's two programs

They wrote that Madagascar and GLview do not work. Both fail on boots 4 and 5 alike.

**Madagascar: no sound device, not the driver.** It faults at 0056A238, in its own code,
reading through a null pointer. The caller (0044AD89 on) fills a format of 48,000 Hz and 16
bits, asks for a stream at 005690D0 and uses the answer unchecked. The PC has no sound
device: Windows' sound class holds only streaming filters, and the board's own audio
(8086:1E20 on this chipset) is not on the PCI bus. The card's HDMI audio (10DE:0BEA) is
there without a driver. That the failed stream is for want of a device is inferred; not
tried with one.

**GLview: stops before it reaches us.** 2.1.1 build 177 ends in its runtime's abort box. V9XGL
writes a log on every attach, and has none from it. The program is built for Windows NT:
it registers, draws and reads the registry through the wide calls Windows 98 only stubs.
Likely the cause, by its imports; not traced.

## Next

Slice 3, pixel shaders 2.0 on the card.
