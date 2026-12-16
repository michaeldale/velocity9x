# 3DMark03 on VMware: small holes in the marble elephant's ears

Date: 2026-12-16. Status: open, parked by Michael the same day. Not known to
be a driver fault.
Machine: the VMware Workstation 26 Windows 98 SE guest, boots 56 to 58.
[Record](../decisions/2026-12-16-vm-3dmark03.md).

## Seen

In 3DMark03's Pixel Shader 2.0 test, at 1024x768x32, the elephant's ears
have small dark and light flecks near their edges, as if the far side of a
thin surface showed through
([picture](../probe/vm-3dmark03-2026-12-16/ps20-elephant-boot56.png)). The
rest of the elephant, the rhinoceros and the plinth look right. It is in all
three runs looked at, with 64 and with 96 MiB for 3D.

## Ruled out

- **A 16-bit depth buffer.** The last depth buffer logged is 32 bits a
  pixel, pitch 4096. The elephant test's own was not singled out.
- **Memory.** The same at 64 and 96 MiB.

## Not tested

- **Whether it is normal.** No other driver's picture of this test has been
  seen. The i5-4570 was to be the control, and its frame grabs missed the
  test.
- The test's own shadowing, which could leave such flecks on a thin ear.
- Rounding where the host turns transformed vertices back into clip space.

## Next

A control picture from the 4570. `V9XTRACE -grab:70x10`, armed about 6,400
flips after the run starts, should land in the test: its loading screen
fills flips 6,890 to 7,090 or so. A run made that way was going when this
was parked, so `C:\V9XDIAG\V9XGRAB4.BMP` to `V9XGRAB9.BMP` on that machine
may already hold it. Through `v9xctl`, the argument needs a leading space,
or PowerShell takes it for a parameter.
