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

## 2026-12-24, later: unplugged at the idle desktop, no stop

Michael corrected the setup: the i5-4570's monitor was connected to the
processor's own HD 4600 output, not to the R7 250. So the card had no
monitor throughout, which is why neither of its connectors sensed one, and
moving the cable cannot have raised a hot-plug event on it. That rules out
the first hypothesis for this machine's Radeon. An event on the HD 4600's
side is still possible.

With the cable pulled at the idle desktop the machine stayed up: boot 609,
27 minutes in, still answering a minute after the check
([snapshot](../probe/monitor-unplug-2026-12-24/V9XSIMM-oland-boot609-unplugged.INI)).
The hot-plug registers read as before. The other registers that differ
between the two snapshots are ones the 3D engine's start and the clocks
change: the first was taken before any 3D ran.

So an idle unplug alone does not stop it. Not tried: plugging back in, and
either during a full-screen 3D program, which is when it stopped. The
stop could also be the new vertex code's and the monitor a coincidence.
The t630 still answers nothing; which output its monitor was on, and
whether it stops again, are not known.

**Deferred by Michael the same day, to be tested later:** on the i5-4570,
plug and unplug the monitor on the HD 4600 output while 3DMark03 runs, and
note the time of each move. On the t630, power it on, note whether it had
frozen or switched off, and which output the monitor uses.

## 2026-12-29: a third Radeon, at the idle desktop

W9QI0DAD (HD 5450, Cedar `1002:68F9`), boot 196, answered its agent after
V9XD9 `/hwvs` had finished, then nothing, ping included, a few minutes
later. Michael had unplugged its monitor about then and thinks that was
the cause. The time of the unplug was not noted, and it was not repeated.
It was restarted by hand (boot 198). This differs from the i5-4570's idle
unplug, which did not stop it, in that the monitor was on the Radeon.

That boot was the first of a build that shades vertices on the card
([plan](../plans/ati-terascale-vertex.md)), and had drawn with it minutes
before, so the build is not ruled out. The unplug at an idle desktop that
has run no 3D, step 1 above, is the test to do on this machine.
