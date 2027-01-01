# GeForce GT 630 (GF108): back with DirectX 9.0c, the driver as it is

Date: 2027-01-01. Slice 0 of [the plan](../plans/nvidia-gf108-directx9.md). The PC is now
**M-5F8HGW** (was M-WR8B90): its owner reinstalled Windows 98 SE. DirectX 4.09.00.0904.
Evidence: [`docs/probe/gf108-dx90c-baseline-2027-01-01/`](../probe/gf108-dx90c-baseline-2027-01-01/).

**Every test but 3DMark is as on boot 65. 3DMark 2001 SE has not run**, so slice 0 is open:
it is not installed, and its setup asks for an agreement nobody had said yes to.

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

One 3DMark 2001 SE run at its defaults, to compare with 5651 under the 8.1 runtime.
`C:\extras\Tools\3DMARK01.exe` is on the PC. Then slice 3.
