# Two Radeon machines stopped around their monitor being moved

Date: 2026-12-24

Machines: the HP t630 (W9QI1ED7, Radeon R7E `1002:9874`) and the i5-4570
(W9QI5A83, Radeon R7 250 `1002:6610`), both on the `ati` package. Status:
**open, cause unknown.** Not reproduced on purpose yet.

## What happened

Michael's account: the monitor was unplugged from the t630 and connected
to the i5-4570; the t630 was then found offline. The monitor was moved
again, and the i5-4570 crashed.

What the test host saw:

- The t630 answered neither its agent nor a ping that afternoon. When it
  stopped is not known.
- The i5-4570 (boot 608) stopped answering at about 15:03, some 200 seconds
  into 3DMark03, between two frame grabs. It was restarted by hand and
  came back as boot 609. The driver left no fault record for the stop.

That run was also the first of 3DMark03 on a new build (vertex shaders on
GCN 1), so the i5-4570's stop alone does not point at the monitor. The
same build then ran 3DMark03 to the end with the monitor left alone
([record](../decisions/2026-12-24-oland-hardware-vertex-processing.md)).

## What the registers say

`V9XSIMM` (read-only, hot-plug registers added for this) on the i5-4570 at
the idle desktop, boot 609
([snapshot](../probe/monitor-unplug-2026-12-24/V9XSIMM-oland-boot609-before.INI)):

- `DC_HPD1_INT_CONTROL` and `DC_HPD2_INT_CONTROL` are 00010100h: the
  hot-plug interrupt is enabled on two connectors, set to fire on a
  connect. Our driver has no code that writes these registers, so the
  video BIOS is the likely source.
- Neither connector senses a monitor (`DC_HPDn_INT_STATUS` 0).
- `IH_RB_CNTL` is 0 and `IH_CNTL`'s ENABLE_INTR is clear: the card's
  interrupt controller is off. The PCI status word shows no interrupt
  pending, and its interrupt pin is not disabled (command 0007h, line 11).

## Hypotheses, none tested

- A hot-plug event reaches the PC as an interrupt no driver answers, and
  Windows 98 loops on it. The enabled connectors fit; the interrupt
  controller being off speaks against it.
- The display controller stops or changes when the monitor goes, and
  something in the driver waits on it without a limit.
- The machine's own BIOS reacts to the display change, not our driver.

## Next

1. At the idle desktop, no 3D: unplug the monitor, wait, take `V9XSIMM`
   again over the network, plug it back.
2. If that survives, the same during a full-screen 3D program.
3. If it stops, the same under the `vbe` driver, to separate our driver
   from the BIOS.
