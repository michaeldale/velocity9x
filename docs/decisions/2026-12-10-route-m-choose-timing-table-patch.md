# Route M on ATI: patch the BIOS's timing table (route A)

Date: 2026-12-10. Decision 1 of
[route M on ATI](../plans/display-native-modes-route-m-ati.md), chosen by
Michael on the evidence of
[Phase 0](2026-12-10-route-m-x1300-phase0.md).

## Decided

Route A: write the monitor's own timing over one `StandardVESA_Timing`
entry in the shadowed video BIOS, so the BIOS's own 4F02h sets it. Not B
(the command tables after a carrier mode) and not C (direct CRTC and PLL
programming).

## Why

- Phase 0 showed the X1300's VBE mode set takes its timing from that
  table in shadow RAM: entry 10 is exactly what D1 and PLL1 ran at
  800x600.
- The chipset's shadow can be written by the mechanism the Intel slot
  patch already uses (Intel `8086:29C0`, PAM registers 90h-96h), and the
  mini-VDD's routine already accepts PAM 92h and either half.
- The BIOS keeps its own PLL arithmetic: no divider is computed here.
- The patch is applied by the mini-VDD at each boot from a `SYSTEM.INI`
  record, only while the ROM holds the expected old bytes, and a cold boot
  without the record undoes it.

## What A still has to show

Whether 4F01h reports the new size for the patched internal mode, which
refresh entry the BIOS picks, and whether it validates the table. The
first patch's design in the plan answers these in order, the first two
without setting the mode.
